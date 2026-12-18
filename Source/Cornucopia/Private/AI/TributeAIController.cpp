#include "AI/TributeAIController.h"
#include "AI/EQS/CornucopiaEQS.h"
#include "AI/Tasks/CornucopiaBTTasks.h"
#include "AI/TributeTrustSubsystem.h"
#include "Arena/ArenaGeneratorSubsystem.h"
#include "Arena/ArenaHazardZoneActor.h"
#include "Arena/ArenaWaypointGraph.h"
#include "Arena/CornucopiaGenerator.h"
#include "Arena/LootPickupActor.h"
#include "Arena/PodiumActor.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Bool.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Enum.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Float.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Int.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Name.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Object.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Vector.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BehaviorTree/BlackboardData.h"
#include "BehaviorTree/Composites/BTComposite_Selector.h"
#include "Character/CraftingComponent.h"
#include "Character/InventoryComponent.h"
#include "Character/TributeCharacter.h"
#include "Core/CornucopiaGameState.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaModule.h"
#include "Core/CornucopiaRNGSubsystem.h"
#include "Core/CornucopiaTelemetrySubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GAS/TributeAttributeSet.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/PackageName.h"
#include "Navigation/CrowdFollowingComponent.h"
#include "NavigationSystem.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISenseConfig_Hearing.h"
#include "Perception/AISenseConfig_Sight.h"
#include "Perception/AISense_Hearing.h"
#include "Perception/AISense_Sight.h"

namespace
{
int32 DerivePerTributeAISeed(int32 InMatchSeed, int32 InTributeId)
{
	const uint64 BaseChannelSeed = static_cast<uint64>(
	    static_cast<uint32>(UCornucopiaRNGSubsystem::DeriveChannelSeed(InMatchSeed, ECornucopiaRNGChannel::AI)));
	uint64 Z = BaseChannelSeed + (static_cast<uint64>(static_cast<uint32>(InTributeId + 17)) * 0x9E3779B97F4A7C15ULL);
	Z = (Z ^ (Z >> 30)) * 0xBF58476D1CE4E5B9ULL;
	Z = (Z ^ (Z >> 27)) * 0x94D049BB133111EBULL;
	Z = Z ^ (Z >> 31);
	return static_cast<int32>(Z & 0x7FFFFFFFU);
}

const TCHAR* TacticalStateToString(ETributeAITacticalState State)
{
	switch (State)
	{
	case ETributeAITacticalState::PodiumLocked:
		return TEXT("PodiumLocked");
	case ETributeAITacticalState::OpeningRushLoot:
		return TEXT("OpeningRushLoot");
	case ETributeAITacticalState::OpeningFleePerimeter:
		return TEXT("OpeningFleePerimeter");
	case ETributeAITacticalState::CombatEngage:
		return TEXT("CombatEngage");
	case ETributeAITacticalState::SeekCoverOrFlee:
		return TEXT("SeekCoverOrFlee");
	case ETributeAITacticalState::ConsumeSurvivalItem:
		return TEXT("ConsumeSurvivalItem");
	case ETributeAITacticalState::SeekWaterAndBoil:
		return TEXT("SeekWaterAndBoil");
	case ETributeAITacticalState::FieldCraft:
		return TEXT("FieldCraft");
	case ETributeAITacticalState::ScavengeLoot:
		return TEXT("ScavengeLoot");
	case ETributeAITacticalState::MoveToSafeZone:
		return TEXT("MoveToSafeZone");
	case ETributeAITacticalState::InvestigateNoise:
		return TEXT("InvestigateNoise");
	case ETributeAITacticalState::AmbushHold:
		return TEXT("AmbushHold");
	default:
		return TEXT("Unknown");
	}
}
} // namespace

ATributeAIController::ATributeAIController(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer.SetDefaultSubobjectClass<UCrowdFollowingComponent>(TEXT("PathFollowingComponent")))
{
	PrimaryActorTick.bCanEverTick = true;

	TributePerceptionComponent = CreateDefaultSubobject<UAIPerceptionComponent>(TEXT("TributePerceptionComponent"));
	SetPerceptionComponent(*TributePerceptionComponent);

	SightConfig = CreateDefaultSubobject<UAISenseConfig_Sight>(TEXT("SightConfig"));
	SightConfig->SightRadius = DefaultSightRadiusCm;
	SightConfig->LoseSightRadius = DefaultLoseSightRadiusCm;
	SightConfig->PeripheralVisionAngleDegrees = DefaultPeripheralAngleDeg;
	SightConfig->SetMaxAge(SightMemoryMaxAgeSeconds);
	SightConfig->AutoSuccessRangeFromLastSeenLocation = 450.0f;
	SightConfig->DetectionByAffiliation.bDetectEnemies = true;
	SightConfig->DetectionByAffiliation.bDetectNeutrals = true;
	SightConfig->DetectionByAffiliation.bDetectFriendlies = true;

	HearingConfig = CreateDefaultSubobject<UAISenseConfig_Hearing>(TEXT("HearingConfig"));
	HearingConfig->HearingRange = DefaultHearingRangeCm;
	HearingConfig->SetMaxAge(HearingMemoryMaxAgeSeconds);
	HearingConfig->DetectionByAffiliation.bDetectEnemies = true;
	HearingConfig->DetectionByAffiliation.bDetectNeutrals = true;
	HearingConfig->DetectionByAffiliation.bDetectFriendlies = true;

	TributePerceptionComponent->ConfigureSense(*SightConfig);
	TributePerceptionComponent->ConfigureSense(*HearingConfig);
	TributePerceptionComponent->SetDominantSense(UAISense_Sight::StaticClass());
}

void ATributeAIController::BeginPlay()
{
	Super::BeginPlay();

	if (TributePerceptionComponent)
	{
		TributePerceptionComponent->OnTargetPerceptionUpdated.RemoveDynamic(
		    this, &ATributeAIController::HandleTargetPerceptionUpdated);
		TributePerceptionComponent->OnTargetPerceptionUpdated.AddDynamic(
		    this, &ATributeAIController::HandleTargetPerceptionUpdated);
	}

	BindMatchStateDelegates();
}

void ATributeAIController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ReleaseCurrentLootReservation();
	UnbindMatchStateDelegates();
	Super::EndPlay(EndPlayReason);
}

void ATributeAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	ATributeCharacter* Tribute = Cast<ATributeCharacter>(InPawn);
	if (!IsValid(Tribute))
	{
		return;
	}

	Tribute->SetIsAISimulatedTribute(true);
	Tribute->OnTributeEliminated.RemoveDynamic(this, &ATributeAIController::HandleControlledTributeEliminated);
	Tribute->OnTributeEliminated.AddDynamic(this, &ATributeAIController::HandleControlledTributeEliminated);

	if (ControlledTributeId == INDEX_NONE)
	{
		ControlledTributeId = Tribute->GetTributeId();
	}

	// Resolve deterministic MatchSeed from RNGSubsystem or GameState if InitializeForMatch hasn't run yet
	if (!bPersonalityRolled)
	{
		int32 ResolvedSeed = MatchSeed;
		if (const UWorld* World = GetWorld())
		{
			if (const UGameInstance* GI = World->GetGameInstance())
			{
				if (const UCornucopiaRNGSubsystem* RNG = GI->GetSubsystem<UCornucopiaRNGSubsystem>())
				{
					ResolvedSeed = RNG->GetMatchSeed();
				}
			}
			else if (const ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
			{
				ResolvedSeed = GS->GetMatchSeed();
			}
		}
		RollPersonalityFromSeed(ResolvedSeed, FMath::Max(1, Tribute->GetTributeId()));
	}

	BindMatchStateDelegates();
	SetupBlackboardAndStartBehaviorTree();
	ResetUnstuckWatchdog();
	EvaluateAndSyncTacticalState();
}

void ATributeAIController::OnUnPossess()
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->OnTributeEliminated.RemoveDynamic(this, &ATributeAIController::HandleControlledTributeEliminated);
	}

	ReleaseCurrentLootReservation();
	if (UBrainComponent* Brain = GetBrainComponent())
	{
		Brain->StopLogic(TEXT("UnPossess"));
	}
	Super::OnUnPossess();
}

void ATributeAIController::InitializeForMatch(int32 InMatchSeed, int32 InTributeId)
{
	MatchSeed = InMatchSeed;
	ControlledTributeId = InTributeId;
	RollPersonalityFromSeed(InMatchSeed, InTributeId);

	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		if (Tribute->GetTributeId() == INDEX_NONE)
		{
			Tribute->SetTributeId(InTributeId);
		}
	}

	SyncBlackboardState();
}

float ATributeAIController::RollPersonalityFromSeed(int32 InMatchSeed, int32 InTributeId)
{
	MatchSeed = InMatchSeed;
	ControlledTributeId = InTributeId;

	const int32 DerivedSeed = DerivePerTributeAISeed(InMatchSeed, InTributeId);
	BotRng.Initialize(DerivedSeed);

	RiskTolerance = FMath::Clamp(BotRng.FRand(), 0.0f, 1.0f);
	bWantsCornucopiaRush = (RiskTolerance >= OpeningRushRiskThreshold);
	bPersonalityRolled = true;

	SyncBlackboardState();
	return RiskTolerance;
}

void ATributeAIController::OnSignificanceTierChanged(EAISignificanceTier /*OldTier*/, EAISignificanceTier NewTier)
{
	LastAppliedTier = NewTier;

	UCrowdFollowingComponent* CrowdComp = Cast<UCrowdFollowingComponent>(GetPathFollowingComponent());
	switch (NewTier)
	{
	case EAISignificanceTier::Tier0_Full60Hz:
		if (CrowdComp)
		{
			CrowdComp->SetCrowdSimulationState(ECrowdSimulationState::Enabled);
		}
		if (TributePerceptionComponent)
		{
			TributePerceptionComponent->SetComponentTickEnabled(true);
			TributePerceptionComponent->SetComponentTickInterval(0.0f);
		}
		ResetUnstuckWatchdog();
		break;

	case EAISignificanceTier::Tier1_Throttled10Hz:
		// §1.5 Failure Mode #3: disable Reciprocal Avoidance during Tier-1 transition
		if (CrowdComp)
		{
			CrowdComp->SetCrowdSimulationState(ECrowdSimulationState::Disabled);
		}
		if (TributePerceptionComponent)
		{
			TributePerceptionComponent->SetComponentTickEnabled(true);
			TributePerceptionComponent->SetComponentTickInterval(0.10f);
		}
		ResetUnstuckWatchdog();
		break;

	case EAISignificanceTier::Tier2_AbstractedOffscreen:
	default:
		if (CrowdComp)
		{
			CrowdComp->SetCrowdSimulationState(ECrowdSimulationState::Disabled);
		}
		if (TributePerceptionComponent)
		{
			TributePerceptionComponent->SetComponentTickEnabled(false);
		}
		ReleaseCurrentLootReservation();
		HaltMovement();
		break;
	}
}

float ATributeAIController::ComputeEffectiveNoiseRadiusCm(const ATributeCharacter* Emitter, FName /*NoiseTag*/,
                                                          float BaseRadiusCm)
{
	if (BaseRadiusCm <= 0.0f)
	{
		return 0.0f;
	}

	float EffectiveRadius = BaseRadiusCm;

	if (IsValid(Emitter))
	{
		// Surface noise modulation from cooked arena biome/water metadata
		if (const UWorld* World = Emitter->GetWorld())
		{
			if (const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
			{
				if (!ArenaGen->GetTerrainChunks().IsEmpty())
				{
					const FVector Loc = Emitter->GetActorLocation();
					const float WaterDepth =
					    ArenaGen->SampleWaterDepthAtWorldXY(static_cast<float>(Loc.X), static_cast<float>(Loc.Y));
					if (WaterDepth > 2.0f)
					{
						EffectiveRadius *= 1.35f; // Shallow water splash carries farther
					}
					else
					{
						const EBiomeArchetype Biome =
						    ArenaGen->SampleBiomeAtWorldXY(static_cast<float>(Loc.X), static_cast<float>(Loc.Y));
						switch (Biome)
						{
						case EBiomeArchetype::RockyHighlandRuins:
						case EBiomeArchetype::ScorchedBasin:
							EffectiveRadius *= 1.15f;
							break;
						case EBiomeArchetype::MistyMarsh:
							EffectiveRadius *= 1.10f;
							break;
						case EBiomeArchetype::DensePineForest:
							EffectiveRadius *= 0.95f;
							break;
						default:
							break;
						}
					}
				}
			}
		}

		// Apply bounded [0.85, 1.15] CrouchNoiseRadius token modifier (TOK_PineNeedleBrooch = -15%) when crouched
		if (Emitter->bIsCrouched)
		{
			if (const UTributeAttributeSet* Attrs = Emitter->GetTributeAttributeSet())
			{
				const float TokenNoiseScale =
				    FMath::Clamp(Attrs->GetCrouchNoiseRadius(), UTributeAttributeSet::MinTokenScalar,
				                 UTributeAttributeSet::MaxTokenScalar);
				EffectiveRadius *= TokenNoiseScale;
			}
		}
	}

	return FMath::Max(0.0f, EffectiveRadius);
}

float ATributeAIController::ReportTributeNoiseEvent(ATributeCharacter* Emitter, FName NoiseTag, float BaseRadiusCm,
                                                    float Loudness)
{
	if (!IsValid(Emitter) || Emitter->IsDead() || Emitter->IsPodiumLocked())
	{
		return 0.0f;
	}
	// Tier-2 offscreen bots emit zero live audio/perception noise events (§1.5 #6)
	if (Emitter->IsAISimulatedTribute() &&
	    Emitter->GetAISignificanceTier() == EAISignificanceTier::Tier2_AbstractedOffscreen)
	{
		return 0.0f;
	}

	UWorld* World = Emitter->GetWorld();
	if (!World)
	{
		return 0.0f;
	}

	const float EffectiveRadiusCm = ComputeEffectiveNoiseRadiusCm(Emitter, NoiseTag, BaseRadiusCm);
	if (EffectiveRadiusCm <= KINDA_SMALL_NUMBER)
	{
		return 0.0f;
	}

	UAISense_Hearing::ReportNoiseEvent(World, Emitter->GetActorLocation(), FMath::Clamp(Loudness, 0.1f, 2.0f), Emitter,
	                                   EffectiveRadiusCm, NoiseTag);
	return EffectiveRadiusCm;
}

void ATributeAIController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	ATributeCharacter* Tribute = GetControlledTribute();
	if (!IsValid(Tribute) || Tribute->IsDead())
	{
		ReleaseCurrentLootReservation();
		return;
	}

	const UWorld* World = GetWorld();
	const ACornucopiaGameState* GS = World ? World->GetGameState<ACornucopiaGameState>() : nullptr;
	if (Tribute->IsPodiumLocked() || (GS && GS->GetMatchMode() == EMatchMode::ShowcaseTest))
	{
		// Keep AI tributes safely centered on their launch pedestal during countdown or ShowcaseTest
		HaltMovement();
		return;
	}

	TickPerceptionMemory();
	TickForwardStepObstacleRecovery(DeltaSeconds);
	TickUnstuckWatchdog(DeltaSeconds);
}

void ATributeAIController::HandleTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus)
{
	ATributeCharacter* SelfTribute = GetControlledTribute();
	if (!IsValid(SelfTribute) || SelfTribute->IsDead() || !IsValid(Actor) || Actor == SelfTribute)
	{
		return;
	}

	const ATributeCharacter* OtherTribute = Cast<ATributeCharacter>(Actor);
	if (!IsValid(OtherTribute) || OtherTribute->IsDead() || OtherTribute->IsTrainingDummy())
	{
		return;
	}

	const UWorld* World = GetWorld();
	if (const ACornucopiaGameState* GS = World ? World->GetGameState<ACornucopiaGameState>() : nullptr)
	{
		if (GS->GetMatchMode() == EMatchMode::ShowcaseTest)
		{
			CurrentThreatActor.Reset();
			bHasPerceivedThreat = false;
			return;
		}
	}
	// [M3.03] Consult UTributeTrustSubsystem before selecting targets: never target active allies!
	UTributeTrustSubsystem* TrustSub = World ? World->GetSubsystem<UTributeTrustSubsystem>() : nullptr;
	if (TrustSub && TrustSub->AreActorsAllied(SelfTribute, OtherTribute))
	{
		if (CurrentThreatActor.Get() == Actor)
		{
			CurrentThreatActor.Reset();
			bHasPerceivedThreat = false;
			SyncBlackboardState();
		}
		return;
	}

	const double Now = World ? World->GetTimeSeconds() : 0.0;
	const FAISenseID SightSenseID = UAISense::GetSenseID<UAISense_Sight>();
	const FAISenseID HearingSenseID = UAISense::GetSenseID<UAISense_Hearing>();

	if (Stimulus.Type == SightSenseID)
	{
		if (Stimulus.WasSuccessfullySensed())
		{
			// Prioritize nearest visible threat if multiple tributes are in sight
			const AActor* ExistingThreat = CurrentThreatActor.Get();
			const bool bSwitchThreat =
			    !IsValid(ExistingThreat) || ExistingThreat == Actor ||
			    (Cast<ATributeCharacter>(ExistingThreat) && Cast<ATributeCharacter>(ExistingThreat)->IsDead()) ||
			    FVector::DistSquared2D(SelfTribute->GetActorLocation(), Actor->GetActorLocation()) <
			        FVector::DistSquared2D(SelfTribute->GetActorLocation(), ExistingThreat->GetActorLocation());

			if (bSwitchThreat)
			{
				CurrentThreatActor = Actor;
				LastKnownThreatLocation = Actor->GetActorLocation();
				LastThreatSeenWorldTime = Now;
				bHasPerceivedThreat = true;

				// Broadcast shared target callout to active alliance packmates
				if (TrustSub && TrustSub->GetPackIdForTribute(SelfTribute->GetTributeId()) != INDEX_NONE)
				{
					TrustSub->ReportAllyTargetCallout(SelfTribute->GetTributeId(), OtherTribute->GetTributeId());
				}
			}
		}
		else if (CurrentThreatActor.Get() == Actor)
		{
			// Remember last known position briefly before forgetting
			LastKnownThreatLocation = Stimulus.StimulusLocation;
		}
	}
	else if (Stimulus.Type == HearingSenseID)
	{
		if (Stimulus.WasSuccessfullySensed())
		{
			LastHeardNoiseLocation = Stimulus.StimulusLocation;
			LastHeardNoiseTag = Stimulus.Tag;
			LastNoiseHeardWorldTime = Now;
			bHasHeardNoise = true;

			// Close-range loud combat/sprint noise (< 14 m) immediately alerts threat awareness if no visual threat
			const float NoiseDistCm =
			    static_cast<float>(FVector::Dist2D(SelfTribute->GetActorLocation(), Stimulus.StimulusLocation));
			if (!bHasPerceivedThreat && NoiseDistCm <= 1400.0f)
			{
				CurrentThreatActor = Actor;
				LastKnownThreatLocation = Stimulus.StimulusLocation;
				LastThreatSeenWorldTime = Now;
				bHasPerceivedThreat = true;
			}
		}
	}

	SyncBlackboardState();
}

void ATributeAIController::TickPerceptionMemory()
{
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	const ATributeCharacter* SelfTribute = GetControlledTribute();
	const UTributeTrustSubsystem* TrustSub = World ? World->GetSubsystem<UTributeTrustSubsystem>() : nullptr;

	if (bHasPerceivedThreat)
	{
		const ATributeCharacter* ThreatTribute = Cast<ATributeCharacter>(CurrentThreatActor.Get());
		const bool bNowAllied = TrustSub && IsValid(SelfTribute) && IsValid(ThreatTribute) &&
		                        TrustSub->AreActorsAllied(SelfTribute, ThreatTribute);
		if (!IsValid(ThreatTribute) || ThreatTribute->IsDead() || bNowAllied ||
		    (Now - LastThreatSeenWorldTime) > SightMemoryMaxAgeSeconds)
		{
			CurrentThreatActor.Reset();
			bHasPerceivedThreat = false;
		}
		else if (TributePerceptionComponent)
		{
			// Keep LastKnownThreatLocation fresh while target remains actively sensed
			FActorPerceptionBlueprintInfo Info;
			if (TributePerceptionComponent->GetActorsPerception(const_cast<ATributeCharacter*>(ThreatTribute), Info))
			{
				for (const FAIStimulus& Stim : Info.LastSensedStimuli)
				{
					if (Stim.Type == UAISense::GetSenseID<UAISense_Sight>() && Stim.WasSuccessfullySensed())
					{
						LastKnownThreatLocation = ThreatTribute->GetActorLocation();
						LastThreatSeenWorldTime = Now;
						break;
					}
				}
			}
		}
	}

	if (bHasHeardNoise && (Now - LastNoiseHeardWorldTime) > HearingMemoryMaxAgeSeconds)
	{
		bHasHeardNoise = false;
		LastHeardNoiseTag = NAME_None;
	}
}

bool ATributeAIController::TryReserveOpeningRushLoot()
{
	ATributeCharacter* Tribute = GetControlledTribute();
	ACornucopiaGenerator* Gen = FindCornucopiaGenerator();
	if (!IsValid(Tribute) || !IsValid(Gen))
	{
		return false;
	}

	const int32 TributeId = (ControlledTributeId >= 0) ? ControlledTributeId : FMath::Max(1, Tribute->GetTributeId());

	// If we already hold a valid, unconsumed reservation, keep it!
	if (ReservedLootSlotIndex != INDEX_NONE)
	{
		ALootPickupActor* CurrentActor = ReservedLootActor.Get();
		if (IsValid(CurrentActor) && !CurrentActor->IsConsumed())
		{
			return true;
		}
		ReleaseCurrentLootReservation();
	}

	const bool bNeedsWeapon = (Tribute->GetEquippedWeaponArchetype() == ECornucopiaWeaponArchetype::Unarmed);
	const UInventoryComponent* Inv = Tribute->GetInventoryComponent();
	const bool bNeedsConsumable =
	    !Inv || (!Inv->HasItem(FName(TEXT("MED_Bandage")), 1) && !Inv->HasItem(FName(TEXT("CONS_WaterPurified")), 1));

	int32 NewSlotIndex = INDEX_NONE;
	ALootPickupActor* NewLootActor = nullptr;
	if (Gen->TryReserveBestAvailableLoot(TributeId, Tribute->GetActorLocation(), RiskTolerance, bNeedsWeapon,
	                                     bNeedsConsumable, NewSlotIndex, NewLootActor))
	{
		ReservedLootSlotIndex = NewSlotIndex;
		ReservedLootActor = NewLootActor;
		if (IsValid(NewLootActor))
		{
			NewLootActor->OnLootConsumed.RemoveDynamic(this, &ATributeAIController::HandleReservedLootConsumed);
			NewLootActor->OnLootConsumed.AddDynamic(this, &ATributeAIController::HandleReservedLootConsumed);
		}
		SyncBlackboardState();
		return true;
	}

	return false;
}

void ATributeAIController::ReleaseCurrentLootReservation()
{
	if (ALootPickupActor* CurrentActor = ReservedLootActor.Get())
	{
		CurrentActor->OnLootConsumed.RemoveDynamic(this, &ATributeAIController::HandleReservedLootConsumed);
	}

	if (ReservedLootSlotIndex != INDEX_NONE)
	{
		if (ACornucopiaGenerator* Gen = FindCornucopiaGenerator())
		{
			const int32 TributeId =
			    (ControlledTributeId >= 0)
			        ? ControlledTributeId
			        : (GetControlledTribute() ? GetControlledTribute()->GetTributeId() : INDEX_NONE);
			if (TributeId >= 0)
			{
				Gen->ReleaseLootReservation(ReservedLootSlotIndex, TributeId);
			}
		}
	}

	ReservedLootSlotIndex = INDEX_NONE;
	ReservedLootActor.Reset();
	SyncBlackboardState();
}

void ATributeAIController::HandleReservedLootConsumed(ALootPickupActor* PickupActor, AActor* CollectorActor)
{
	ATributeCharacter* SelfTribute = GetControlledTribute();
	if (PickupActor == ReservedLootActor.Get())
	{
		if (CollectorActor == SelfTribute)
		{
			++RushItemsCollected;
		}
		ReleaseCurrentLootReservation();
	}
}

void ATributeAIController::CompleteOpeningRush()
{
	bOpeningRushActive = false;
	ReleaseCurrentLootReservation();
	SyncBlackboardState();
}

void ATributeAIController::ClearHeardNoiseStimulus()
{
	bHasHeardNoise = false;
	LastHeardNoiseTag = NAME_None;
	SyncBlackboardState();
}

void ATributeAIController::ClearThreatIfActor(AActor* Actor)
{
	if (Actor && CurrentThreatActor.Get() == Actor)
	{
		CurrentThreatActor.Reset();
		bHasPerceivedThreat = false;
		ClearFocus(EAIFocusPriority::Gameplay);
		SyncBlackboardState();
	}
}

void ATributeAIController::ReceiveAllyTargetCallout(ATributeCharacter* SharedThreat)
{
	ATributeCharacter* SelfTribute = GetControlledTribute();
	if (!IsValid(SelfTribute) || SelfTribute->IsDead() || SelfTribute->IsPodiumLocked() || !IsValid(SharedThreat) ||
	    SharedThreat == SelfTribute || SharedThreat->IsDead())
	{
		return;
	}

	const UWorld* World = GetWorld();
	if (const UTributeTrustSubsystem* TrustSub = World ? World->GetSubsystem<UTributeTrustSubsystem>() : nullptr)
	{
		if (TrustSub->AreActorsAllied(SelfTribute, SharedThreat))
		{
			return;
		}
	}

	// Adopt packmate's shared enemy callout if we have no closer active visual threat
	const float DistToSharedSq =
	    static_cast<float>(FVector::DistSquared2D(SelfTribute->GetActorLocation(), SharedThreat->GetActorLocation()));
	if (DistToSharedSq > (4800.0f * 4800.0f))
	{
		return;
	}

	const AActor* Existing = CurrentThreatActor.Get();
	const bool bShouldAdopt =
	    !bHasPerceivedThreat || !IsValid(Existing) ||
	    (Cast<ATributeCharacter>(Existing) && Cast<ATributeCharacter>(Existing)->IsDead()) ||
	    DistToSharedSq <
	        static_cast<float>(FVector::DistSquared2D(SelfTribute->GetActorLocation(), Existing->GetActorLocation()));

	if (bShouldAdopt)
	{
		CurrentThreatActor = SharedThreat;
		LastKnownThreatLocation = SharedThreat->GetActorLocation();
		LastThreatSeenWorldTime = World ? World->GetTimeSeconds() : 0.0;
		bHasPerceivedThreat = true;
		SyncBlackboardState();
	}
}

void ATributeAIController::HandleBetrayedByAlly(ATributeCharacter* Betrayer)
{
	ATributeCharacter* SelfTribute = GetControlledTribute();
	if (!IsValid(SelfTribute) || SelfTribute->IsDead() || !IsValid(Betrayer) || Betrayer == SelfTribute ||
	    Betrayer->IsDead())
	{
		return;
	}

	const UWorld* World = GetWorld();
	CurrentThreatActor = Betrayer;
	LastKnownThreatLocation = Betrayer->GetActorLocation();
	LastThreatSeenWorldTime = World ? World->GetTimeSeconds() : 0.0;
	bHasPerceivedThreat = true;
	CompleteOpeningRush();
	EvaluateAndSyncTacticalState();
}

bool ATributeAIController::EnsureBestWeaponEquippedForDistance(float DistanceToEnemyCm)
{
	ATributeCharacter* Tribute = GetControlledTribute();
	UInventoryComponent* Inv = Tribute ? Tribute->GetInventoryComponent() : nullptr;
	if (!Tribute || !Inv)
	{
		return false;
	}

	const bool bPreferRanged = (DistanceToEnemyCm >= 950.0f);
	FName BestWeaponId = Tribute->GetEquippedWeaponId();
	float BestScore = -1.0f;

	auto ScoreWeapon = [&](FName ItemId, const FItemDataRow& Row) -> float
	{
		if (Row.Category != FName(TEXT("Weapon")))
		{
			return -1.0f;
		}
		const ECornucopiaWeaponArchetype Arch = ATributeCharacter::ResolveArchetypeFromName(Row.WeaponArchetype);
		const bool bIsRanged =
		    (Arch == ECornucopiaWeaponArchetype::RecurveBow || Arch == ECornucopiaWeaponArchetype::ImprovisedSling);
		if (bIsRanged)
		{
			const FName AmmoId = ATributeCharacter::GetRequiredAmmoIdForRow(Row);
			if (Tribute->GetAmmoCount(AmmoId) <= 0)
			{
				return -1.0f; // Out of ammo — switch to melee!
			}
			return bPreferRanged ? (Row.BaseDamage * 1.45f + 25.0f) : (Row.BaseDamage * 0.45f);
		}
		return bPreferRanged ? (Row.BaseDamage * 0.70f) : (Row.BaseDamage + Row.PoiseDamage * 0.25f + 20.0f);
	};

	if (!BestWeaponId.IsNone())
	{
		BestScore = ScoreWeapon(BestWeaponId, Tribute->GetEquippedWeaponRow());
	}

	for (const FInventoryItemSlot& Slot : Inv->GetAllItems())
	{
		if (Slot.Quantity <= 0)
		{
			continue;
		}
		const float CandidateScore = ScoreWeapon(Slot.ItemId, Slot.ItemRow);
		if (CandidateScore > BestScore + 4.0f)
		{
			BestScore = CandidateScore;
			BestWeaponId = Slot.ItemId;
		}
	}

	if (!BestWeaponId.IsNone() && BestWeaponId != Tribute->GetEquippedWeaponId() && BestScore > 0.0f)
	{
		Tribute->EquipWeaponById(BestWeaponId, /*bGrantStarterAmmo=*/false);
	}

	return Tribute->GetEquippedWeaponArchetype() != ECornucopiaWeaponArchetype::Unarmed;
}

FName ATributeAIController::SelectUrgentConsumableItem(const ATributeCharacter* Tribute) const
{
	if (!IsValid(Tribute))
	{
		return NAME_None;
	}

	const UTributeAttributeSet* Attrs = Tribute->GetTributeAttributeSet();
	const UInventoryComponent* Inv = Tribute->GetInventoryComponent();
	if (!Attrs || !Inv)
	{
		return NAME_None;
	}

	// Priority 1: Active Bleeding or low HP -> Bandage
	if ((Attrs->GetBleedRate() > 0.25f || Attrs->GetHealth() < 55.0f) && Inv->HasItem(FName(TEXT("MED_Bandage")), 1))
	{
		return FName(TEXT("MED_Bandage"));
	}

	// Priority 2: High Toxicity -> Antidote or Medicinal Herb
	if (Attrs->GetToxicity() > 25.0f)
	{
		if (Inv->HasItem(FName(TEXT("MED_AntidoteVial")), 1))
		{
			return FName(TEXT("MED_AntidoteVial"));
		}
		if (Inv->HasItem(FName(TEXT("MAT_MedicinalHerb")), 1))
		{
			return FName(TEXT("MAT_MedicinalHerb"));
		}
	}

	// Priority 3: Dehydration -> Purified Water (prefer boiling untreated water before drinking raw)
	if (Attrs->GetHydration() < 48.0f && Inv->HasItem(FName(TEXT("CONS_WaterPurified")), 1))
	{
		return FName(TEXT("CONS_WaterPurified"));
	}

	// Priority 4: Starvation -> Rations
	if (Attrs->GetNutrition() < 40.0f && Inv->HasItem(FName(TEXT("CONS_RationPack")), 1))
	{
		return FName(TEXT("CONS_RationPack"));
	}

	// Priority 5: Emergency untreated water if critically dehydrated (< 18) and cannot boil
	if (Attrs->GetHydration() < 18.0f && Inv->HasItem(FName(TEXT("CONS_WaterUntreated")), 1))
	{
		return FName(TEXT("CONS_WaterUntreated"));
	}

	return NAME_None;
}

FName ATributeAIController::SelectDesiredCraftRecipe(const ATributeCharacter* Tribute) const
{
	if (!IsValid(Tribute))
	{
		return NAME_None;
	}

	const UTributeAttributeSet* Attrs = Tribute->GetTributeAttributeSet();
	const UInventoryComponent* Inv = Tribute->GetInventoryComponent();
	const UCraftingComponent* CraftComp = Tribute->GetCraftingComponent();
	if (!Attrs || !Inv || !CraftComp)
	{
		return NAME_None;
	}

	FString BlockedReason;

	// 1. Craft Bandage if bleeding or hurt and out of bandages
	if ((Attrs->GetBleedRate() > 0.25f || Attrs->GetHealth() < 75.0f) && !Inv->HasItem(FName(TEXT("MED_Bandage")), 1) &&
	    CraftComp->CanCraftRecipe(FName(TEXT("RCP_Bandage")), BlockedReason))
	{
		return FName(TEXT("RCP_Bandage"));
	}

	// 2. Boil Untreated Water when carrying untreated water + wood + fire source
	if (Inv->HasItem(FName(TEXT("CONS_WaterUntreated")), 1) &&
	    CraftComp->CanCraftRecipe(FName(TEXT("RCP_BoiledWater")), BlockedReason))
	{
		return FName(TEXT("RCP_BoiledWater"));
	}

	// 3. Craft Herb Antidote if intoxicated
	if (Attrs->GetToxicity() > 20.0f && !Inv->HasItem(FName(TEXT("MED_AntidoteVial")), 1) &&
	    CraftComp->CanCraftRecipe(FName(TEXT("RCP_HerbAntidote")), BlockedReason))
	{
		return FName(TEXT("RCP_HerbAntidote"));
	}

	// 4. Craft Improvised Spear if unarmed
	if (Tribute->GetEquippedWeaponArchetype() == ECornucopiaWeaponArchetype::Unarmed &&
	    CraftComp->CanCraftRecipe(FName(TEXT("RCP_ImprovisedSpear")), BlockedReason))
	{
		return FName(TEXT("RCP_ImprovisedSpear"));
	}

	// 5. Craft Broadhead Arrows if holding Recurve Bow and low on arrows
	if (Tribute->GetEquippedWeaponArchetype() == ECornucopiaWeaponArchetype::RecurveBow &&
	    Tribute->GetAmmoCount(FName(TEXT("AMMO_Arrow"))) < 4 &&
	    CraftComp->CanCraftRecipe(FName(TEXT("RCP_Arrows")), BlockedReason))
	{
		return FName(TEXT("RCP_Arrows"));
	}

	return NAME_None;
}

ETributeAITacticalState ATributeAIController::EvaluateAndSyncTacticalState()
{
	ATributeCharacter* Tribute = GetControlledTribute();
	if (!IsValid(Tribute) || Tribute->IsDead())
	{
		CurrentTacticalState = ETributeAITacticalState::PodiumLocked;
		SyncBlackboardState();
		return CurrentTacticalState;
	}

	const UWorld* World = GetWorld();
	const ACornucopiaGameState* GS = World ? World->GetGameState<ACornucopiaGameState>() : nullptr;
	if (Tribute->IsPodiumLocked() || (GS && GS->GetMatchMode() == EMatchMode::ShowcaseTest))
	{
		CurrentThreatActor.Reset();
		bHasPerceivedThreat = false;
		CurrentTacticalState = ETributeAITacticalState::PodiumLocked;
		SyncBlackboardState();
		return CurrentTacticalState;
	}

	TickPerceptionMemory();
	const UTributeTrustSubsystem* TrustSub = World ? World->GetSubsystem<UTributeTrustSubsystem>() : nullptr;

	// Adopt packmate's shared enemy callout when we have no active threat
	if (!bHasPerceivedThreat && TrustSub)
	{
		if (ATributeCharacter* PackTarget = TrustSub->GetPackSharedTargetActor(Tribute->GetTributeId()))
		{
			ReceiveAllyTargetCallout(PackTarget);
		}
	}

	const UTributeAttributeSet* Attrs = Tribute->GetTributeAttributeSet();
	const float HealthRatio =
	    Attrs ? FMath::Clamp(Attrs->GetHealth() / FMath::Max(1.0f, Attrs->GetMaxHealth()), 0.0f, 1.0f) : 1.0f;
	const float HydrationRatio =
	    Attrs ? FMath::Clamp(Attrs->GetHydration() / FMath::Max(1.0f, Attrs->GetMaxHydration()), 0.0f, 1.0f) : 1.0f;
	const float BleedRate = Attrs ? Attrs->GetBleedRate() : 0.0f;
	const float SafeZoneR = GetCurrentSafeZoneRadiusCm();
	const FVector SafeZoneCenter = GetCurrentSafeZoneCenter();
	const float DistFromCenter = static_cast<float>(FVector::Dist2D(Tribute->GetActorLocation(), SafeZoneCenter));
	const bool bOutsideSafeZone = (DistFromCenter > SafeZoneR * 0.90f);

	const AActor* Threat = CurrentThreatActor.Get();
	const bool bThreatIsAlly = TrustSub && IsValid(Threat) && TrustSub->AreActorsAllied(Tribute, Threat);
	if (bThreatIsAlly)
	{
		CurrentThreatActor.Reset();
		bHasPerceivedThreat = false;
		Threat = nullptr;
	}
	const bool bHasLivingThreat = bHasPerceivedThreat && IsValid(Threat) &&
	                              (!Cast<ATributeCharacter>(Threat) || !Cast<ATributeCharacter>(Threat)->IsDead());
	const float ThreatDistCm =
	    bHasLivingThreat ? static_cast<float>(FVector::Dist2D(Tribute->GetActorLocation(), Threat->GetActorLocation()))
	                     : TNumericLimits<float>::Max();
	const bool bEnemyVeryClose = bHasLivingThreat && (ThreatDistCm <= 550.0f);
	const bool bHasWeapon = (Tribute->GetEquippedWeaponArchetype() != ECornucopiaWeaponArchetype::Unarmed);

	// Auto-expire opening rush after window or once tribute is armed + collected supplies
	if (bOpeningRushActive)
	{
		const bool bTimeExpired = (GS != nullptr && GS->GetMatchClockSeconds() > OpeningRushWindowSeconds);
		if (bTimeExpired || (bHasWeapon && RushItemsCollected >= 2))
		{
			CompleteOpeningRush();
		}
	}

	PendingConsumeItem = SelectUrgentConsumableItem(Tribute);
	PendingCraftRecipe = SelectDesiredCraftRecipe(Tribute);

	// Priority 1: Opening Rush at T = 0 (organic split between Cornucopia bloodbath vs. perimeter bolt)
	if (bOpeningRushActive)
	{
		if (bWantsCornucopiaRush)
		{
			// If low HP during bloodbath and not fearless, disengage immediately to perimeter
			if (HealthRatio < 0.38f && RiskTolerance < 0.85f)
			{
				CompleteOpeningRush();
				CurrentTacticalState = ETributeAITacticalState::SeekCoverOrFlee;
			}
			else if (bHasWeapon && bHasLivingThreat && ThreatDistCm <= 950.0f)
			{
				CurrentTacticalState = ETributeAITacticalState::CombatEngage;
			}
			else
			{
				CurrentTacticalState = ETributeAITacticalState::OpeningRushLoot;
			}
		}
		else
		{
			// Cautious tributes bolt outward away from Cornucopia clearing
			if (DistFromCenter >= 13500.0f)
			{
				CompleteOpeningRush();
				CurrentTacticalState = ETributeAITacticalState::MoveToSafeZone;
			}
			else
			{
				CurrentTacticalState = ETributeAITacticalState::OpeningFleePerimeter;
			}
		}

		SyncBlackboardState();
		return CurrentTacticalState;
	}

	// Priority 2: Urgent survival consumption (bandage bleed, drink water, antidote) when not in immediate melee range
	if (!PendingConsumeItem.IsNone() && !bEnemyVeryClose)
	{
		CurrentTacticalState = ETributeAITacticalState::ConsumeSurvivalItem;
		SyncBlackboardState();
		return CurrentTacticalState;
	}

	// Priority 3: Seek cover / flee when critically low HP or unarmed vs. armed enemy
	const ATributeCharacter* ThreatTribute = Cast<ATributeCharacter>(Threat);
	const bool bEnemyArmed =
	    ThreatTribute && (ThreatTribute->GetEquippedWeaponArchetype() != ECornucopiaWeaponArchetype::Unarmed);
	const bool bShouldFlee = bHasLivingThreat && ((HealthRatio < 0.32f && RiskTolerance < 0.80f) ||
	                                              (!bHasWeapon && bEnemyArmed && RiskTolerance < 0.65f) ||
	                                              (BleedRate > 3.5f && HealthRatio < 0.55f && RiskTolerance < 0.65f));
	if (bShouldFlee)
	{
		CurrentTacticalState = ETributeAITacticalState::SeekCoverOrFlee;
		SyncBlackboardState();
		return CurrentTacticalState;
	}

	// Priority 4: Move inward urgently when outside the collapsing safe zone
	if (bOutsideSafeZone && !bEnemyVeryClose)
	{
		CurrentTacticalState = ETributeAITacticalState::MoveToSafeZone;
		SyncBlackboardState();
		return CurrentTacticalState;
	}

	// Priority 5: Tactical Combat Engagement when threat is perceived within combat distance
	const float MaxEngageRangeCm = Tribute->IsRangedWeaponEquipped() ? 4500.0f : 2600.0f;
	if (bHasLivingThreat && ThreatDistCm <= MaxEngageRangeCm)
	{
		CurrentTacticalState = ETributeAITacticalState::CombatEngage;
		SyncBlackboardState();
		return CurrentTacticalState;
	}

	// Priority 6: Non-pausing Field Crafting when safely out of close threat range
	if (!PendingCraftRecipe.IsNone() && (!bHasLivingThreat || ThreatDistCm > 2000.0f))
	{
		CurrentTacticalState = ETributeAITacticalState::FieldCraft;
		SyncBlackboardState();
		return CurrentTacticalState;
	}

	// Priority 7: Seek Water & Boil when dehydrated and carrying no purified water
	if (HydrationRatio < 0.45f)
	{
		const UInventoryComponent* Inv = Tribute->GetInventoryComponent();
		if (!Inv || !Inv->HasItem(FName(TEXT("CONS_WaterPurified")), 1))
		{
			FVector WaterLoc;
			if (FCornucopiaEQSEvaluator::FindNearestWaterBankLocation(World, Tribute->GetActorLocation(), SafeZoneR,
			                                                          WaterLoc))
			{
				CurrentTacticalState = ETributeAITacticalState::SeekWaterAndBoil;
				SyncBlackboardState();
				return CurrentTacticalState;
			}
		}
	}

	// Priority 8: Scavenge nearby unreserved world loot if unarmed or low on supplies
	const UInventoryComponent* Inv = Tribute->GetInventoryComponent();
	const bool bWantsLoot = !bHasWeapon || !Inv || Inv->GetAllItems().Num() < 3;
	if (bWantsLoot)
	{
		if (ALootPickupActor* BestLoot = FCornucopiaEQSEvaluator::FindBestLootInRadius(Tribute, 4800.0f, RiskTolerance,
		                                                                               FindCornucopiaGenerator()))
		{
			if (IsValid(BestLoot))
			{
				CurrentTacticalState = ETributeAITacticalState::ScavengeLoot;
				SyncBlackboardState();
				return CurrentTacticalState;
			}
		}
	}

	// Priority 9: Investigate heard noise if bold enough
	if (bHasHeardNoise && RiskTolerance >= 0.35f)
	{
		CurrentTacticalState = ETributeAITacticalState::InvestigateNoise;
		SyncBlackboardState();
		return CurrentTacticalState;
	}

	// Priority 10: Converge / patrol inside the active safe zone
	CurrentTacticalState = ETributeAITacticalState::MoveToSafeZone;
	SyncBlackboardState();
	return CurrentTacticalState;
}

bool ATributeAIController::NavigateTowardLocation(const FVector& Destination, float AcceptanceRadiusCm,
                                                  bool bShouldSprint)
{
	ATributeCharacter* Tribute = GetControlledTribute();
	if (!IsValid(Tribute) || Tribute->IsDead() || Tribute->IsPodiumLocked())
	{
		return false;
	}

	const FVector CurrentLoc = Tribute->GetActorLocation();
	const float Dist2D = static_cast<float>(FVector::Dist2D(CurrentLoc, Destination));
	if (Dist2D <= AcceptanceRadiusCm)
	{
		HaltMovement();
		return true;
	}

	ActiveMoveDestination = Destination;
	bHasActiveMoveDestination = true;

	// Cornucopia Star-Plinth 2-Stage Stair Climb: when a bot outside/below the plinth targets loot on the plinth deck,
	// commit to BottomEntryLocation -> TopLandingLocation (until BotZ >= DeckZ - 25 cm and inside the plinth) before
	// steering straight to the loot, preventing diagonal cut-ins into stair cheeks or plinth walls.
	FVector EffectiveDestination = Destination;
	bool bStairChainActive = false;
	if (const ACornucopiaGenerator* Gen = FindCornucopiaGenerator(); Gen && Gen->IsGenerated())
	{
		const float DeckZ = Gen->GetPlinthDeckWorldZ();
		const float FootZ = static_cast<float>(CurrentLoc.Z) - ATributeCharacter::DefaultCapsuleHalfHeightCm;
		const bool bBotOnDeck = Gen->IsLocationOnWalkablePlinth(CurrentLoc) && (FootZ >= DeckZ - 25.0f);
		const bool bDestOnPlinth =
		    Gen->IsLocationOnWalkablePlinth(Destination) ||
		    (Destination.Z >= DeckZ - 25.0f &&
		     FVector::Dist2D(Destination, Gen->GetActorLocation()) <= Gen->GetPlinthOuterRadiusCm() + 45.0f);

		if (bBotOnDeck || !bDestOnPlinth)
		{
			StairClimbStage = 0;
		}
		else
		{
			bStairChainActive = true;
			if (StairClimbStage == 0)
			{
				FStairEntrywayInfo Entryway;
				if (Gen->FindNearestStairEntryway(CurrentLoc, Entryway))
				{
					CommittedEntryway = Entryway;
					StairClimbStage = 1;
				}
				else
				{
					bStairChainActive = false;
				}
			}
			if (StairClimbStage == 1)
			{
				if (FVector::Dist2D(CurrentLoc, CommittedEntryway.BottomEntryLocation) <= 240.0f)
				{
					StairClimbStage = 2;
				}
				else
				{
					EffectiveDestination = CommittedEntryway.BottomEntryLocation;
				}
			}
			if (StairClimbStage == 2)
			{
				EffectiveDestination = CommittedEntryway.TopLandingLocation;
			}
		}
	}

	// De-gridlock: relax crowd avoidance/separation on stair runs so multiple rushing bots flow smoothly up the steps.
	if (UCrowdFollowingComponent* CrowdComp = Cast<UCrowdFollowingComponent>(GetPathFollowingComponent()))
	{
		if (bStairChainActive != bCrowdAvoidanceRelaxed)
		{
			CrowdComp->SetCrowdSeparation(!bStairChainActive);
			CrowdComp->SetCrowdObstacleAvoidance(!bStairChainActive);
			bCrowdAvoidanceRelaxed = bStairChainActive;
		}
	}

	UWorld* NavWorld = GetWorld();
	const double NowSec = NavWorld ? NavWorld->GetTimeSeconds() : 0.0;

	// If committed to a lateral flank detour around a cover box, follow it decisively until cleared or expired
	// so the bot never immediately turns back into the same flat obstacle face.
	if (NavWorld && NowSec < FlankDetourUntilWorldTime)
	{
		if (FVector::Dist2D(CurrentLoc, FlankDetourLocation) <= 105.0f)
		{
			FlankDetourUntilWorldTime = -100.0;
		}
		else
		{
			const FVector RawFlankDir = (FlankDetourLocation - CurrentLoc).GetSafeNormal2D();
			const FVector SteerDir = ComputeObstacleAvoidanceDirection(Tribute, RawFlankDir, 180.0f);
			if (!SteerDir.IsNearlyZero())
			{
				Tribute->AddMovementInput(SteerDir, 1.0f);
				SetControlRotation(FRotator(0.0f, SteerDir.Rotation().Yaw, 0.0f));
			}
			return false;
		}
	}

	// Prefer RecastNavMesh MoveToLocation when NavData covers the bot; fall back cleanly to direct ground-snapped
	// steering (BottomEntry -> TopLanding -> Loot chain + whisker obstacle avoidance) when MoveToLocation fails/stalls.
	bool bUsedNavMesh = false;
	const bool bForceDirectSteer = NavWorld && (NowSec < DirectSteerUntilWorldTime);
	if (NavWorld && !bForceDirectSteer)
	{
		if (UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(NavWorld))
		{
			FNavLocation ProjectedStart;
			FNavLocation ProjectedGoal;
			const FVector QueryExtent(300.0f, 300.0f, 400.0f);
			if (NavSys->GetDefaultNavDataInstance() != nullptr &&
			    NavSys->ProjectPointToNavigation(CurrentLoc, ProjectedStart, QueryExtent) &&
			    NavSys->ProjectPointToNavigation(EffectiveDestination, ProjectedGoal, QueryExtent))
			{
				const double Now = NavWorld->GetTimeSeconds();
				const bool bGoalMoved = FVector::DistSquared2D(LastIssuedMoveGoal, ProjectedGoal.Location) > 22500.0f;
				const bool bNotMoving = (GetMoveStatus() != EPathFollowingStatus::Moving);
				if (bGoalMoved || bNotMoving || (Now - LastMoveRequestWorldTime) > 1.25)
				{
					const float StageAcceptance = bStairChainActive ? 90.0f : AcceptanceRadiusCm;
					const EPathFollowingRequestResult::Type ReqResult =
					    MoveToLocation(ProjectedGoal.Location, StageAcceptance, /*bStopOnOverlap=*/true,
					                   /*bUsePathfinding=*/true, /*bProjectDestinationToNavigation=*/true,
					                   /*bCanStrafe=*/false);
					if (ReqResult == EPathFollowingRequestResult::RequestSuccessful ||
					    ReqResult == EPathFollowingRequestResult::AlreadyAtGoal)
					{
						LastIssuedMoveGoal = ProjectedGoal.Location;
						LastMoveRequestWorldTime = Now;
						bUsedNavMesh = true;
					}
					else
					{
						// MoveToLocation Failed (partial/no path): drive direct steering for the next 1.5 s.
						DirectSteerUntilWorldTime = Now + 1.5;
					}
				}
				else
				{
					bUsedNavMesh = true;
				}
			}
		}
	}

	if (!bUsedNavMesh)
	{
		// Seamless coarse WaypointGraph or direct steering fallback (guarantees smooth movement without NavMesh lag)
		FVector SteerTarget = EffectiveDestination;
		if (const UWorld* World = GetWorld())
		{
			if (const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
			{
				if (const UArenaWaypointGraph* Graph = ArenaGen->GetWaypointGraph())
				{
					if (Graph->IsValidated() && Dist2D > 3500.0f)
					{
						const bool bNeedReplan = FallbackWaypointPath.IsEmpty() ||
						                         !FallbackWaypointPath.IsValidIndex(FallbackWaypointIndex) ||
						                         FVector::DistSquared2D(FallbackWaypointPath.Last(),
						                                                EffectiveDestination) > (4500.0f * 4500.0f);
						if (bNeedReplan)
						{
							FallbackWaypointPath.Reset();
							FallbackWaypointIndex = 0;
							Graph->FindPath(CurrentLoc, EffectiveDestination, FallbackWaypointPath);
							if (FallbackWaypointPath.Num() > 1 &&
							    FVector::Dist2D(CurrentLoc, FallbackWaypointPath[0]) < 600.0f)
							{
								FallbackWaypointIndex = 1;
							}
						}

						while (FallbackWaypointPath.IsValidIndex(FallbackWaypointIndex) &&
						       FVector::Dist2D(CurrentLoc, FallbackWaypointPath[FallbackWaypointIndex]) < 450.0f)
						{
							++FallbackWaypointIndex;
						}

						if (FallbackWaypointPath.IsValidIndex(FallbackWaypointIndex))
						{
							SteerTarget = FallbackWaypointPath[FallbackWaypointIndex];
						}
					}
				}
			}
		}

		const FVector RawMoveDir = (SteerTarget - CurrentLoc).GetSafeNormal2D();
		if (!RawMoveDir.IsNearlyZero())
		{
			const FVector MoveDir = ComputeObstacleAvoidanceDirection(Tribute, RawMoveDir, 220.0f);
			Tribute->AddMovementInput(MoveDir, 1.0f);
			const FRotator DesiredYaw(0.0f, MoveDir.Rotation().Yaw, 0.0f);
			SetControlRotation(DesiredYaw);
		}
	}

	return false;
}

void ATributeAIController::HaltMovement()
{
	StopMovement();
	bHasActiveMoveDestination = false;
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->SetAIWantsToSprint(false);
	}
}

bool ATributeAIController::TryPickupReservedLoot(ALootPickupActor* Loot)
{
	ATributeCharacter* Tribute = GetControlledTribute();
	if (!IsValid(Tribute) || Tribute->IsDead() || !IsValid(Loot) || Loot->IsConsumed())
	{
		return false;
	}

	// Practical reach: <= 220 cm XY and <= 150 cm Z (covers pedestal-top loot while standing on the deck).
	const FVector Delta = Loot->GetActorLocation() - Tribute->GetActorLocation();
	if (Delta.Size2D() > PickupReachXYCm || FMath::Abs(Delta.Z) > PickupReachZCm)
	{
		return false;
	}

	UInventoryComponent* Inv = Tribute->GetInventoryComponent();
	if (!Inv)
	{
		return false;
	}

	const bool bWasUnarmed = (Tribute->GetEquippedWeaponArchetype() == ECornucopiaWeaponArchetype::Unarmed);
	const FName PickedId = Loot->GetItemID();
	const FName PickedCat = Loot->GetCategory();
	if (!Inv->PickupWorldLoot(Loot))
	{
		return false;
	}
	if (bWasUnarmed && PickedCat == FName(TEXT("Weapon")))
	{
		Tribute->EquipWeaponById(PickedId, /*bGrantStarterAmmo=*/false);
	}
	++TotalLootPickups;
	return true;
}

FVector ATributeAIController::ComputeLootApproachPoint(const ALootPickupActor* Loot) const
{
	if (!IsValid(Loot))
	{
		return FVector::ZeroVector;
	}
	FVector Goal = Loot->GetActorLocation();
	const ACornucopiaGenerator* Gen = FindCornucopiaGenerator();
	if (!Gen || !Gen->IsGenerated())
	{
		return Goal;
	}

	const float DeckZ = Gen->GetPlinthDeckWorldZ();
	const bool bOnPlinthFootprint = Gen->IsLocationOnWalkablePlinth(Goal) ||
	                                (FVector::Dist2D(Goal, Gen->GetActorLocation()) <= Gen->GetPlinthOuterRadiusCm());
	if (!bOnPlinthFootprint)
	{
		return Goal;
	}

	// For loot resting on raised interior supply pedestals or near spire alcoves, step 130 cm off the pedestal center
	// onto the walkable plinth deck floor (and project onto NavMesh when present) so the bot never tries to stand
	// inside the blocking pedestal geometry.
	const bool bElevated = Goal.Z > DeckZ + 12.0f;
	if (bElevated)
	{
		FVector Away = FVector::ZeroVector;
		if (const ATributeCharacter* Self = GetControlledTribute())
		{
			Away = (Self->GetActorLocation() - Goal).GetSafeNormal2D();
		}
		if (Away.IsNearlyZero())
		{
			Away = (Gen->GetActorLocation() - Goal).GetSafeNormal2D();
		}
		if (Away.IsNearlyZero())
		{
			Away = FVector::ForwardVector;
		}
		Goal = FVector(Goal.X + Away.X * 130.0f, Goal.Y + Away.Y * 130.0f, DeckZ);
	}
	Goal = Gen->ProjectToWalkablePlinthDeck(Goal);

	if (const UWorld* World = GetWorld())
	{
		if (const UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
		{
			FNavLocation Projected;
			if (NavSys->ProjectPointToNavigation(Goal, Projected, FVector(120.0f, 120.0f, 90.0f)))
			{
				Goal = Projected.Location;
			}
		}
	}
	return Goal;
}

bool ATributeAIController::NavigateTowardLoot(ALootPickupActor* Loot, bool bShouldSprint)
{
	if (!IsValid(Loot))
	{
		return false;
	}
	if (TryPickupReservedLoot(Loot))
	{
		return true;
	}
	const FVector Goal = ComputeLootApproachPoint(Loot);
	NavigateTowardLocation(Goal, 90.0f, bShouldSprint);
	return false;
}

void ATributeAIController::ResetUnstuckWatchdog()
{
	if (const ATributeCharacter* Tribute = GetControlledTribute())
	{
		UnstuckAnchorLocation = Tribute->GetActorLocation();
		LongStuckAnchorLocation = UnstuckAnchorLocation;
		bUnstuckAnchorInitialized = true;
	}
	else
	{
		bUnstuckAnchorInitialized = false;
	}
	UnstuckElapsedSeconds = 0.0f;
	LongStuckElapsedSeconds = 0.0f;
	ConsecutiveUnstuckRecoveries = 0;
	FlankDetourUntilWorldTime = -100.0;
}

FVector ATributeAIController::ComputeObstacleAvoidanceDirection(const ATributeCharacter* Tribute,
                                                                const FVector& DesiredDir2D, float ProbeDistanceCm)
{
	if (!IsValid(Tribute) || DesiredDir2D.IsNearlyZero())
	{
		return DesiredDir2D;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return DesiredDir2D;
	}

	const FVector ActorLoc = Tribute->GetActorLocation();
	const FVector ProbeOrigin = ActorLoc + FVector(0.0f, 0.0f, 12.0f);
	const float FootZ = static_cast<float>(ActorLoc.Z) - ATributeCharacter::DefaultCapsuleHalfHeightCm;
	const UCharacterMovementComponent* MoveComp = Tribute->GetCharacterMovement();
	const float WalkableFloorZ = MoveComp ? FMath::Max(0.72f, MoveComp->GetWalkableFloorZ()) : 0.72f;

	FCollisionQueryParams Params(SCENE_QUERY_STAT(CornucopiaAIWhiskerProbe), /*bTraceComplex=*/false);
	Params.AddIgnoredActor(Tribute);

	auto ProbeRay = [&](const FVector& Dir2D, float DistCm, FHitResult& OutHit) -> bool
	{
		if (World->LineTraceSingleByChannel(OutHit, ProbeOrigin, ProbeOrigin + Dir2D * DistCm, ECC_WorldStatic, Params))
		{
			// Treat walls and unclimbable steep hills (normal Z < WalkableFloorZ) as blocked.
			if (OutHit.ImpactNormal.Z < WalkableFloorZ)
			{
				return true;
			}
		}
		// Ground-slope lookahead: detect steep unclimbable hills or cliff rises before running up/down them.
		const float AheadDist = FMath::Min(DistCm, 180.0f);
		const FVector AheadXY = ActorLoc + Dir2D * AheadDist;
		FHitResult GroundHit;
		if (World->LineTraceSingleByChannel(GroundHit, FVector(AheadXY.X, AheadXY.Y, ActorLoc.Z + 220.0f),
		                                    FVector(AheadXY.X, AheadXY.Y, ActorLoc.Z - 260.0f), ECC_WorldStatic,
		                                    Params))
		{
			const float RiseCm = static_cast<float>(GroundHit.ImpactPoint.Z) - FootZ;
			if (GroundHit.ImpactNormal.Z < WalkableFloorZ || RiseCm > 130.0f)
			{
				OutHit = GroundHit;
				OutHit.Distance = AheadDist * 0.55f;
				return true;
			}
		}
		return false;
	};

	const FVector Right2D = FVector::CrossProduct(FVector::UpVector, DesiredDir2D).GetSafeNormal2D();
	const FVector Left30 = DesiredDir2D.RotateAngleAxis(-30.0f, FVector::UpVector).GetSafeNormal2D();
	const FVector Right30 = DesiredDir2D.RotateAngleAxis(30.0f, FVector::UpVector).GetSafeNormal2D();
	const FVector Left60 = DesiredDir2D.RotateAngleAxis(-60.0f, FVector::UpVector).GetSafeNormal2D();
	const FVector Right60 = DesiredDir2D.RotateAngleAxis(60.0f, FVector::UpVector).GetSafeNormal2D();

	FHitResult FwdHit;
	const bool bFwdBlocked = ProbeRay(DesiredDir2D, ProbeDistanceCm, FwdHit);

	FHitResult L30Hit, R30Hit;
	const bool bL30Blocked = ProbeRay(Left30, ProbeDistanceCm * 0.85f, L30Hit);
	const bool bR30Blocked = ProbeRay(Right30, ProbeDistanceCm * 0.85f, R30Hit);

	if (!bFwdBlocked)
	{
		// Gentle corner-clearance nudge if grazing an obstacle edge or steep bank on one side.
		if (bL30Blocked && !bR30Blocked && L30Hit.Distance < 120.0f)
		{
			return (DesiredDir2D + Right2D * 0.60f).GetSafeNormal2D();
		}
		if (bR30Blocked && !bL30Blocked && R30Hit.Distance < 120.0f)
		{
			return (DesiredDir2D - Right2D * 0.60f).GetSafeNormal2D();
		}
		return DesiredDir2D;
	}

	// Forward ray hit a blocking cover box, wall, or unclimbable hill: evaluate wide whisker clearance.
	FHitResult L60Hit, R60Hit;
	const bool bL60Blocked = ProbeRay(Left60, ProbeDistanceCm * 0.95f, L60Hit);
	const bool bR60Blocked = ProbeRay(Right60, ProbeDistanceCm * 0.95f, R60Hit);

	if (bL60Blocked && bR60Blocked)
	{
		// Wide concave wall / hill bowl: probe 90 and 120 deg escape bearings so we turn out decisively.
		const float EscapeAngles[4] = {-90.0f, 90.0f, -125.0f, 125.0f};
		for (float Ang : EscapeAngles)
		{
			const FVector CandDir = DesiredDir2D.RotateAngleAxis(Ang, FVector::UpVector).GetSafeNormal2D();
			FHitResult CandHit;
			if (!ProbeRay(CandDir, ProbeDistanceCm, CandHit))
			{
				LastFlankSideSign = (Ang >= 0.0f) ? 1.0f : -1.0f;
				if (World->GetTimeSeconds() >= FlankDetourUntilWorldTime)
				{
					FlankDetourLocation = ActorLoc + CandDir * 520.0f;
					FlankDetourUntilWorldTime = World->GetTimeSeconds() + 2.2;
					DirectSteerUntilWorldTime = FMath::Max(DirectSteerUntilWorldTime, FlankDetourUntilWorldTime);
					StopMovement();
				}
				return CandDir;
			}
		}
	}

	const float LeftScore =
	    (bL30Blocked ? L30Hit.Distance : ProbeDistanceCm) + (bL60Blocked ? L60Hit.Distance : ProbeDistanceCm);
	const float RightScore =
	    (bR30Blocked ? R30Hit.Distance : ProbeDistanceCm) + (bR60Blocked ? R60Hit.Distance : ProbeDistanceCm);

	float ChosenSign = LastFlankSideSign;
	if (FMath::Abs(RightScore - LeftScore) > 30.0f)
	{
		ChosenSign = (RightScore >= LeftScore) ? 1.0f : -1.0f;
	}
	LastFlankSideSign = ChosenSign;

	// Slide cleanly along the obstacle / hill contour tangent toward the clearer side.
	const FVector WallNormal2D = FVector(FwdHit.ImpactNormal.X, FwdHit.ImpactNormal.Y, 0.0f).GetSafeNormal();
	FVector Tangent2D = FVector::CrossProduct(FVector::UpVector, WallNormal2D).GetSafeNormal2D();
	if (FVector::DotProduct(Tangent2D, Right2D * ChosenSign) < 0.0f)
	{
		Tangent2D = -Tangent2D;
	}
	if (Tangent2D.IsNearlyZero())
	{
		Tangent2D = Right2D * ChosenSign;
	}

	if (FwdHit.Distance < 140.0f && World->GetTimeSeconds() >= FlankDetourUntilWorldTime)
	{
		CommitLateralFlankAroundObstacle(Tribute, DesiredDir2D, FwdHit, 1.35f);
	}

	return (Tangent2D * 0.90f + DesiredDir2D * 0.15f).GetSafeNormal2D();
}

bool ATributeAIController::CommitLateralFlankAroundObstacle(const ATributeCharacter* Tribute,
                                                            const FVector& DesiredDir2D, const FHitResult& BlockingHit,
                                                            float CommitDurationSeconds)
{
	UWorld* World = GetWorld();
	if (!World || !IsValid(Tribute) || DesiredDir2D.IsNearlyZero())
	{
		return false;
	}

	const FVector CurrentLoc = Tribute->GetActorLocation();
	const FVector ProbeOrigin = CurrentLoc + FVector(0.0f, 0.0f, 12.0f);
	const FVector WallNormal2D = FVector(BlockingHit.ImpactNormal.X, BlockingHit.ImpactNormal.Y, 0.0f).GetSafeNormal();
	FVector TangentRight = FVector::CrossProduct(FVector::UpVector, WallNormal2D).GetSafeNormal2D();
	if (TangentRight.IsNearlyZero())
	{
		TangentRight = FVector::CrossProduct(FVector::UpVector, DesiredDir2D).GetSafeNormal2D();
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(CornucopiaAIFlankProbe), /*bTraceComplex=*/false);
	Params.AddIgnoredActor(Tribute);

	auto MeasureSideClearance = [&](const FVector& SideDir) -> float
	{
		FHitResult SideHit;
		const float SideClear = World->LineTraceSingleByChannel(SideHit, ProbeOrigin, ProbeOrigin + SideDir * 320.0f,
		                                                        ECC_WorldStatic, Params) &&
		                                (SideHit.ImpactNormal.Z <= 0.65f)
		                            ? SideHit.Distance
		                            : 320.0f;
		// Also probe forward from the candidate corner to verify we actually clear the box edge.
		const FVector CornerPt = ProbeOrigin + SideDir * FMath::Min(SideClear * 0.85f, 240.0f);
		FHitResult CornerFwdHit;
		const float FwdClear = World->LineTraceSingleByChannel(CornerFwdHit, CornerPt, CornerPt + DesiredDir2D * 220.0f,
		                                                       ECC_WorldStatic, Params) &&
		                               (CornerFwdHit.ImpactNormal.Z <= 0.65f)
		                           ? CornerFwdHit.Distance
		                           : 220.0f;
		return SideClear + FwdClear * 1.25f;
	};

	const float PosScore = MeasureSideClearance(TangentRight);
	const float NegScore = MeasureSideClearance(-TangentRight);
	const FVector Right2D = FVector::CrossProduct(FVector::UpVector, DesiredDir2D).GetSafeNormal2D();
	const bool bPickPos = (FMath::Abs(PosScore - NegScore) > 35.0f)
	                          ? (PosScore >= NegScore)
	                          : (FVector::DotProduct(TangentRight, Right2D * LastFlankSideSign) >= 0.0f);
	const FVector ChosenTangent = bPickPos ? TangentRight : -TangentRight;
	LastFlankSideSign = (FVector::DotProduct(ChosenTangent, Right2D) >= 0.0f) ? 1.0f : -1.0f;

	FlankDetourLocation = CurrentLoc + ChosenTangent * 260.0f + DesiredDir2D * 110.0f;
	const double Now = World->GetTimeSeconds();
	FlankDetourUntilWorldTime = Now + FMath::Clamp(CommitDurationSeconds, 0.5f, 2.5f);
	DirectSteerUntilWorldTime = FMath::Max(DirectSteerUntilWorldTime, FlankDetourUntilWorldTime);
	StopMovement();
	return true;
}

void ATributeAIController::TickForwardStepObstacleRecovery(float DeltaSeconds)
{
	if (StepRecoveryCooldownRemaining > 0.0f)
	{
		StepRecoveryCooldownRemaining = FMath::Max(0.0f, StepRecoveryCooldownRemaining - DeltaSeconds);
	}

	ATributeCharacter* Tribute = GetControlledTribute();
	UCharacterMovementComponent* MoveComp = Tribute ? Tribute->GetCharacterMovement() : nullptr;
	if (!IsValid(Tribute) || !MoveComp || Tribute->IsDead() || Tribute->IsPodiumLocked() ||
	    !bHasActiveMoveDestination || DeltaSeconds <= 0.0f)
	{
		ForwardBlockageElapsed = 0.0f;
		return;
	}

	const bool bStationaryIntent = (CurrentTacticalState == ETributeAITacticalState::PodiumLocked) ||
	                               (CurrentTacticalState == ETributeAITacticalState::AmbushHold) ||
	                               (CurrentTacticalState == ETributeAITacticalState::ConsumeSurvivalItem) ||
	                               (CurrentTacticalState == ETributeAITacticalState::FieldCraft) ||
	                               Tribute->IsConsuming() || Tribute->IsCrafting() || Tribute->IsAttacking() ||
	                               Tribute->IsBowDrawing() || Tribute->IsParryStaggered();
	if (bStationaryIntent || !MoveComp->IsMovingOnGround())
	{
		ForwardBlockageElapsed = 0.0f;
		return;
	}

	const FVector CurrentLoc = Tribute->GetActorLocation();
	const FVector DesiredDir2D = (ActiveMoveDestination - CurrentLoc).GetSafeNormal2D();
	if (DesiredDir2D.IsNearlyZero() || FVector::Dist2D(CurrentLoc, ActiveMoveDestination) < 120.0f)
	{
		ForwardBlockageElapsed = 0.0f;
		return;
	}

	const float Speed2D = static_cast<float>(MoveComp->Velocity.Size2D());
	if (Speed2D < 85.0f)
	{
		ForwardBlockageElapsed += DeltaSeconds;
	}
	else
	{
		ForwardBlockageElapsed = FMath::Max(0.0f, ForwardBlockageElapsed - DeltaSeconds * 2.0f);
	}

	if (StepRecoveryCooldownRemaining > 0.0f || ForwardBlockageElapsed < 0.35f)
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	if (ForwardBlockageElapsed >= 0.85f)
	{
		DirectSteerUntilWorldTime = World->GetTimeSeconds() + 2.5;
		StopMovement();
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(CornucopiaAIStepProbe), /*bTraceComplex=*/true);
	Params.AddIgnoredActor(Tribute);

	// Probe low shin/step height vs. chest/head clearance directly ahead along desired movement direction.
	const FVector LowStart = CurrentLoc + FVector(0.0f, 0.0f, -44.0f);
	const FVector LowEnd = LowStart + DesiredDir2D * 90.0f;
	const FVector HighStart = CurrentLoc + FVector(0.0f, 0.0f, 38.0f);
	const FVector HighEnd = HighStart + DesiredDir2D * 100.0f;

	FHitResult LowHit;
	FHitResult HighHit;
	const bool bLowBlocked = World->LineTraceSingleByChannel(LowHit, LowStart, LowEnd, ECC_WorldStatic, Params);
	const bool bHighBlocked = World->LineTraceSingleByChannel(HighHit, HighStart, HighEnd, ECC_WorldStatic, Params);

	if (bLowBlocked)
	{
		if (bHighBlocked && HighHit.ImpactNormal.Z <= 0.65f)
		{
			// Tall blocking cover box or wall ahead: commit to a decisive lateral flank around the box edge
			// instead of jumping head-first into a flat wall.
			CommitLateralFlankAroundObstacle(Tribute, DesiredDir2D, HighHit, 1.35f);
		}
		else
		{
			bool bRecovered = false;
			if (!bHighBlocked)
			{
				bRecovered = Tribute->TryStartMantle();
			}
			if (!bRecovered)
			{
				Tribute->Jump();
			}
		}
		StepRecoveryCooldownRemaining = 0.85f;
		ForwardBlockageElapsed = 0.0f;
	}
}

void ATributeAIController::TickUnstuckWatchdog(float DeltaSeconds)
{
	ATributeCharacter* Tribute = GetControlledTribute();
	if (!IsValid(Tribute) || Tribute->IsDead() || Tribute->IsPodiumLocked() || DeltaSeconds <= 0.0f)
	{
		return;
	}

	// Stationary intentional states (ambush, healing, crafting, active close melee duel) do not trip stuck watchdog
	const bool bStationaryIntent = (CurrentTacticalState == ETributeAITacticalState::PodiumLocked) ||
	                               (CurrentTacticalState == ETributeAITacticalState::AmbushHold) ||
	                               (CurrentTacticalState == ETributeAITacticalState::ConsumeSurvivalItem) ||
	                               (CurrentTacticalState == ETributeAITacticalState::FieldCraft) ||
	                               Tribute->IsConsuming() || Tribute->IsCrafting() || Tribute->IsAttacking() ||
	                               Tribute->IsBowDrawing() || Tribute->IsParryStaggered();

	if (bStationaryIntent || !bHasActiveMoveDestination)
	{
		ResetUnstuckWatchdog();
		return;
	}

	const FVector CurrentLoc = Tribute->GetActorLocation();
	if (!bUnstuckAnchorInitialized)
	{
		UnstuckAnchorLocation = CurrentLoc;
		LongStuckAnchorLocation = CurrentLoc;
		bUnstuckAnchorInitialized = true;
		return;
	}

	// Detect up-and-down hill oscillation: sliding on an unclimbable slope must NOT reset the stuck watchdog.
	const UCharacterMovementComponent* MoveComp = Tribute->GetCharacterMovement();
	const float WalkableZ = MoveComp ? FMath::Max(0.72f, MoveComp->GetWalkableFloorZ()) : 0.72f;
	const bool bOnSteepSlope = (MoveComp && MoveComp->CurrentFloor.bBlockingHit &&
	                            MoveComp->CurrentFloor.HitResult.ImpactNormal.Z < WalkableZ);

	// Reset timers whenever the bot makes real walkable progress >= 1.0 m (100 cm)
	if (!bOnSteepSlope && FVector::Dist2D(CurrentLoc, UnstuckAnchorLocation) >= UnstuckProgressThresholdCm)
	{
		UnstuckAnchorLocation = CurrentLoc;
		UnstuckElapsedSeconds = 0.0f;
		ConsecutiveUnstuckRecoveries = 0;
	}
	else
	{
		UnstuckElapsedSeconds += bOnSteepSlope ? (DeltaSeconds * 2.0f) : DeltaSeconds;
		if (UnstuckElapsedSeconds >= UnstuckRecoveryWindowSeconds)
		{
			TriggerUnstuckRecovery();
		}
	}

	if (FVector::Dist2D(CurrentLoc, LongStuckAnchorLocation) >= UnstuckProgressThresholdCm)
	{
		LongStuckAnchorLocation = CurrentLoc;
		LongStuckElapsedSeconds = 0.0f;
	}
	else
	{
		LongStuckElapsedSeconds += DeltaSeconds;
		if (LongStuckElapsedSeconds >= StuckFlagWindowSeconds)
		{
			++StuckAgentFlagCount;
			const float DispMeters = static_cast<float>(FVector::Dist2D(CurrentLoc, LongStuckAnchorLocation)) * 0.01f;
			if (UWorld* World = GetWorld())
			{
				if (UCornucopiaTelemetrySubsystem* Telemetry = World->GetSubsystem<UCornucopiaTelemetrySubsystem>())
				{
					FStuckAgentTelemetryRecord Rec;
					if (const ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
					{
						Rec.MatchTimestampSeconds = GS->GetMatchClockSeconds();
					}
					Rec.TributeId = Tribute->GetTributeId();
					Rec.DisplacementMeters = DispMeters;
					Rec.WorldLocation = CurrentLoc;
					Telemetry->RecordStuckAgentFlag(Rec);
				}
			}
			UE_LOG(LogCornucopia, Warning, TEXT("ATributeAIController[%d] STUCK AGENT FLAG (%.2f m over %.1f s) at %s"),
			       Tribute->GetTributeId(), DispMeters, LongStuckElapsedSeconds, *CurrentLoc.ToCompactString());
			LongStuckAnchorLocation = CurrentLoc;
			LongStuckElapsedSeconds = 0.0f;
		}
	}
}

void ATributeAIController::TriggerUnstuckRecovery()
{
	ATributeCharacter* Tribute = GetControlledTribute();
	if (!IsValid(Tribute) || Tribute->IsDead() || Tribute->IsPodiumLocked())
	{
		return;
	}

	++TotalUnstuckRecoveries;
	++ConsecutiveUnstuckRecoveries;

	// Clear stalled path and drop any unreachable Cornucopia loot reservation so we never deadlock on the Star Plinth
	StopMovement();
	FallbackWaypointPath.Reset();
	FallbackWaypointIndex = 0;
	if (ReservedLootSlotIndex != INDEX_NONE)
	{
		ReleaseCurrentLootReservation();
	}

	// Deterministic lateral flank + upward nudge impulse per §1.5 Failure Mode #3.
	// Probe left/right clearance so a bot blocked by a cover box commits decisively around the clearer bounding edge.
	const FVector RightDir = Tribute->GetActorRightVector().GetSafeNormal2D();
	const FVector ForwardDir = Tribute->GetActorForwardVector().GetSafeNormal2D();
	float SideSign = ((TotalUnstuckRecoveries + FMath::Max(0, Tribute->GetTributeId())) % 2 == 0) ? 1.0f : -1.0f;
	FVector EscapeDir = (RightDir * SideSign * 0.85f - ForwardDir * 0.35f).GetSafeNormal2D();
	if (UWorld* World = GetWorld())
	{
		const FVector ActorLoc = Tribute->GetActorLocation();
		const FVector ProbeStart = ActorLoc + FVector(0.0f, 0.0f, 12.0f);
		const UCharacterMovementComponent* MoveComp = Tribute->GetCharacterMovement();
		const float WalkableZ = MoveComp ? FMath::Max(0.72f, MoveComp->GetWalkableFloorZ()) : 0.72f;
		FCollisionQueryParams FlankParams(SCENE_QUERY_STAT(CornucopiaAIUnstuckFlank), /*bTraceComplex=*/false);
		FlankParams.AddIgnoredActor(Tribute);

		// Probe 8 bearings (preferring lateral & downhill walkable ground) so a bot stuck on a hill or wall
		// commits decisively to a genuinely climbable/clear direction instead of running back into the slope.
		const float CandidateAngles[8] = {90.0f, -90.0f, 135.0f, -135.0f, 60.0f, -60.0f, 180.0f, 30.0f};
		float BestScore = -1e6f;
		for (float Ang : CandidateAngles)
		{
			const FVector Dir = ForwardDir.RotateAngleAxis(Ang, FVector::UpVector).GetSafeNormal2D();
			FHitResult WallHit;
			const bool bWallHit = World->LineTraceSingleByChannel(WallHit, ProbeStart, ProbeStart + Dir * 420.0f,
			                                                      ECC_WorldStatic, FlankParams) &&
			                      (WallHit.ImpactNormal.Z < WalkableZ);
			const float ClearDist = bWallHit ? WallHit.Distance : 420.0f;
			FHitResult FloorHit;
			const FVector SampleXY = ActorLoc + Dir * FMath::Min(ClearDist * 0.75f, 260.0f);
			float FloorBonus = 0.0f;
			if (World->LineTraceSingleByChannel(FloorHit, FVector(SampleXY.X, SampleXY.Y, ActorLoc.Z + 220.0f),
			                                    FVector(SampleXY.X, SampleXY.Y, ActorLoc.Z - 320.0f), ECC_WorldStatic,
			                                    FlankParams))
			{
				const bool bWalkable = (FloorHit.ImpactNormal.Z >= WalkableZ);
				const float DeltaZ = static_cast<float>(FloorHit.ImpactPoint.Z - ActorLoc.Z);
				// Strongly prefer walkable flat/downhill ground over steep uphill slopes.
				FloorBonus = bWalkable ? (300.0f - FMath::Max(0.0f, DeltaZ) * 1.5f) : -400.0f;
			}
			const float Score = ClearDist + FloorBonus;
			if (Score > BestScore)
			{
				BestScore = Score;
				EscapeDir = Dir;
				SideSign = (FVector::DotProduct(Dir, RightDir) >= 0.0f) ? 1.0f : -1.0f;
			}
		}
		LastFlankSideSign = SideSign;
		FlankDetourLocation = ActorLoc + EscapeDir * 560.0f;
		FlankDetourUntilWorldTime = World->GetTimeSeconds() + 2.35;
		DirectSteerUntilWorldTime = FMath::Max(DirectSteerUntilWorldTime, FlankDetourUntilWorldTime);
		// Drop the blocked destination so the bot picks a fresh reachable route once it clears the hill/wall.
		bHasActiveMoveDestination = false;
	}

	Tribute->LaunchCharacter(EscapeDir * 320.0f + FVector(0.0f, 0.0f, 160.0f), /*bXYOverride=*/true,
	                         /*bZOverride=*/false);
	Tribute->AddMovementInput(EscapeDir, 1.0f);

	if (ConsecutiveUnstuckRecoveries >= 2)
	{
		Tribute->TryStartMantle();
	}

	// Stage-3 geometry-wedge escape (8 s = 2 consecutive failed lateral/mantle nudges):
	// if physically wedged inside modular Cornucopia cover or a steep terrain crease, relocate cleanly to a
	// validated walkable UArenaWaypointGraph node >= 3.0 m away (preferring safe-zone direction) and ground-snap
	// via ECC_WorldStatic well before the 20 s stuck gate.
	if (ConsecutiveUnstuckRecoveries >= 2)
	{
		if (UWorld* World = GetWorld())
		{
			const FVector CurrentLoc = Tribute->GetActorLocation();
			const FVector SafeCenter = GetCurrentSafeZoneCenter();
			FVector EscapeLoc = CurrentLoc + EscapeDir * 450.0f;
			bool bFoundWalkableNode = false;

			if (const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
			{
				if (const UArenaWaypointGraph* Graph = ArenaGen->GetWaypointGraph())
				{
					const TArray<FArenaWaypointNode>& Nodes = Graph->GetNodes();
					const int32 NearestIdx = Graph->FindNearestReachableNode(CurrentLoc);
					if (Nodes.IsValidIndex(NearestIdx))
					{
						// Prefer a walkable neighbor >= 3.0 m away moving toward SafeCenter so we fully clear the wedge
						float BestScore = TNumericLimits<float>::Max();
						for (const int32 NeighborIdx : Nodes[NearestIdx].Neighbors)
						{
							if (!Nodes.IsValidIndex(NeighborIdx))
							{
								continue;
							}
							const FVector& CandLoc = Nodes[NeighborIdx].WorldLocation;
							if (FVector::Dist2D(CandLoc, CurrentLoc) < 300.0f)
							{
								continue;
							}
							const float Score = static_cast<float>(FVector::Dist2D(CandLoc, SafeCenter));
							if (Score < BestScore)
							{
								BestScore = Score;
								EscapeLoc = CandLoc;
								bFoundWalkableNode = true;
							}
						}
						if (!bFoundWalkableNode &&
						    FVector::Dist2D(Nodes[NearestIdx].WorldLocation, CurrentLoc) >= 300.0f)
						{
							EscapeLoc = Nodes[NearestIdx].WorldLocation;
							bFoundWalkableNode = true;
						}
					}
				}
			}

			// Ground-snap onto cooked ECC_WorldStatic terrain
			FCollisionQueryParams SnapParams(SCENE_QUERY_STAT(CornucopiaAIUnstuckSnap), /*bTraceComplex=*/true);
			SnapParams.AddIgnoredActor(Tribute);
			FHitResult GroundHit;
			if (World->LineTraceSingleByChannel(GroundHit, FVector(EscapeLoc.X, EscapeLoc.Y, EscapeLoc.Z + 3500.0f),
			                                    FVector(EscapeLoc.X, EscapeLoc.Y, EscapeLoc.Z - 3500.0f),
			                                    ECC_WorldStatic, SnapParams) &&
			    !GroundHit.bStartPenetrating)
			{
				EscapeLoc.Z = GroundHit.ImpactPoint.Z + ATributeCharacter::DefaultCapsuleHalfHeightCm + 6.0f;
			}
			else
			{
				EscapeLoc.Z += ATributeCharacter::DefaultCapsuleHalfHeightCm + 12.0f;
			}

			Tribute->SetActorLocation(EscapeLoc, /*bSweep=*/false, nullptr, ETeleportType::TeleportPhysics);
			ConsecutiveUnstuckRecoveries = 0;
		}
	}

	// Re-query a fresh reachable destination via EQS/WaypointGraph
	ActiveMoveDestination = FCornucopiaEQSEvaluator::FindSafeZoneConvergenceLocation(
	    GetWorld(), Tribute->GetActorLocation(), GetCurrentSafeZoneRadiusCm(), BotRng,
	    /*bPreferOuterPerimeter=*/false);
	if (UBlackboardComponent* BB = GetBlackboardComponent())
	{
		BB->SetValueAsVector(CornucopiaAIBlackboardKeys::MoveDestination, ActiveMoveDestination);
	}

	UnstuckAnchorLocation = Tribute->GetActorLocation();
	UnstuckElapsedSeconds = 0.0f;

	UE_LOG(LogCornucopia, Verbose,
	       TEXT("ATributeAIController[%d] Unstuck recovery #%d triggered -> lateral nudge + new goal %s"),
	       Tribute->GetTributeId(), TotalUnstuckRecoveries, *ActiveMoveDestination.ToCompactString());
}

float ATributeAIController::GetCurrentSafeZoneRadiusCm() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 42000.0f;
	}
	if (const AArenaHazardZoneActor* Zone = AArenaHazardZoneActor::FindActiveHazardZone(World))
	{
		return Zone->GetCurrentSafeRadiusCm();
	}
	if (const ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
	{
		const bool bQuarterQuell = (GS->GetMatchMode() == EMatchMode::QuarterQuell48);
		switch (GS->GetActiveZonePhaseIndex())
		{
		case 0:
			return 46000.0f;
		case 1:
			return bQuarterQuell ? 38000.0f : 42000.0f;
		case 2:
			return bQuarterQuell ? 23000.0f : 28000.0f;
		case 3:
			return bQuarterQuell ? 12000.0f : 15000.0f;
		case 4:
			return bQuarterQuell ? 4500.0f : 5500.0f;
		default:
			return 2500.0f;
		}
	}
	return 42000.0f;
}

FVector ATributeAIController::GetCurrentSafeZoneCenter() const
{
	if (const AArenaHazardZoneActor* Zone = AArenaHazardZoneActor::FindActiveHazardZone(GetWorld()))
	{
		return Zone->GetCurrentSafeCenter();
	}
	return FVector::ZeroVector;
}

ATributeCharacter* ATributeAIController::GetControlledTribute() const
{
	return Cast<ATributeCharacter>(GetPawn());
}

ACornucopiaGenerator* ATributeAIController::FindCornucopiaGenerator() const
{
	if (CachedCornucopiaGenerator.IsValid())
	{
		return CachedCornucopiaGenerator.Get();
	}
	if (UWorld* World = GetWorld())
	{
		for (TActorIterator<ACornucopiaGenerator> It(World); It; ++It)
		{
			if (IsValid(*It))
			{
				const_cast<ATributeAIController*>(this)->CachedCornucopiaGenerator = *It;
				return *It;
			}
		}
	}
	return nullptr;
}

FString ATributeAIController::GetBotArchetypeLabel() const
{
	if (RiskTolerance >= 0.72f)
	{
		return TEXT("CareerRush");
	}
	if (RiskTolerance >= OpeningRushRiskThreshold)
	{
		return TEXT("Opportunist");
	}
	return TEXT("PerimeterSurvivor");
}

FString ATributeAIController::FormatAIDebugSummary() const
{
	const ATributeCharacter* Tribute = GetControlledTribute();
	const int32 Id = Tribute ? Tribute->GetTributeId() : ControlledTributeId;
	int32 PackId = INDEX_NONE;
	if (const UWorld* World = GetWorld())
	{
		if (const UTributeTrustSubsystem* TrustSub = World->GetSubsystem<UTributeTrustSubsystem>())
		{
			PackId = TrustSub->GetPackIdForTribute(Id);
		}
	}
	return FString::Printf(
	    TEXT("Bot[%d] %s (Risk=%.2f) | Pack=%d | State=%s | Threat=%s | Noise=%s | ResSlot=%d | Wpn=%s | Unstuck=%d | "
	         "Flags=%d"),
	    Id, *GetBotArchetypeLabel(), RiskTolerance, PackId, TacticalStateToString(CurrentTacticalState),
	    bHasPerceivedThreat ? TEXT("YES") : TEXT("NO"), bHasHeardNoise ? TEXT("YES") : TEXT("NO"),
	    ReservedLootSlotIndex, Tribute ? *Tribute->GetEquippedWeaponId().ToString() : TEXT("None"),
	    TotalUnstuckRecoveries, StuckAgentFlagCount);
}

void ATributeAIController::BindMatchStateDelegates()
{
	if (bDelegatesBound)
	{
		return;
	}

	if (UWorld* World = GetWorld())
	{
		if (ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
		{
			GS->OnPodiumCountdownReleased.RemoveDynamic(this, &ATributeAIController::HandlePodiumCountdownReleased);
			GS->OnPodiumCountdownReleased.AddDynamic(this, &ATributeAIController::HandlePodiumCountdownReleased);
			bDelegatesBound = true;
		}
	}
}

void ATributeAIController::UnbindMatchStateDelegates()
{
	if (!bDelegatesBound)
	{
		return;
	}

	if (UWorld* World = GetWorld())
	{
		if (ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
		{
			GS->OnPodiumCountdownReleased.RemoveDynamic(this, &ATributeAIController::HandlePodiumCountdownReleased);
		}
	}
	bDelegatesBound = false;
}

void ATributeAIController::HandlePodiumCountdownReleased()
{
	bOpeningRushActive = true;
	RushItemsCollected = 0;
	ResetUnstuckWatchdog();
	EvaluateAndSyncTacticalState();

	UE_LOG(LogCornucopia, Verbose, TEXT("ATributeAIController[%d] T=0 horn released! Risk=%.2f (%s) -> %s"),
	       ControlledTributeId, RiskTolerance, *GetBotArchetypeLabel(),
	       bWantsCornucopiaRush ? TEXT("RUSH CORNUCOPIA") : TEXT("BOLT OUTER PERIMETER"));
}

void ATributeAIController::HandleControlledTributeEliminated(ATributeCharacter* /*EliminatedTribute*/)
{
	ReleaseCurrentLootReservation();
	HaltMovement();
	if (UBrainComponent* Brain = GetBrainComponent())
	{
		Brain->StopLogic(TEXT("TributeEliminated"));
	}
}

UBlackboardData* ATributeAIController::BuildRuntimeBlackboardData()
{
	if (IsValid(RuntimeBlackboardData))
	{
		return RuntimeBlackboardData;
	}

	UBlackboardData* BBData = NewObject<UBlackboardData>(this, TEXT("BB_TributeRuntime"));

	auto AddKey = [BBData](FName Name, UBlackboardKeyType* KeyType)
	{
		FBlackboardEntry Entry;
		Entry.EntryName = Name;
		Entry.KeyType = KeyType;
		BBData->Keys.Add(Entry);
	};

	UBlackboardKeyType_Enum* TacticalStateKey = NewObject<UBlackboardKeyType_Enum>(BBData);
	TacticalStateKey->EnumType = StaticEnum<ETributeAITacticalState>();
	TacticalStateKey->bIsEnumNameValid = true;
	AddKey(CornucopiaAIBlackboardKeys::TacticalState, TacticalStateKey);

	UBlackboardKeyType_Object* EnemyKey = NewObject<UBlackboardKeyType_Object>(BBData);
	EnemyKey->BaseClass = AActor::StaticClass();
	AddKey(CornucopiaAIBlackboardKeys::TargetEnemy, EnemyKey);

	AddKey(CornucopiaAIBlackboardKeys::LastKnownThreatLocation, NewObject<UBlackboardKeyType_Vector>(BBData));
	AddKey(CornucopiaAIBlackboardKeys::HasThreat, NewObject<UBlackboardKeyType_Bool>(BBData));
	AddKey(CornucopiaAIBlackboardKeys::LastHeardNoiseLocation, NewObject<UBlackboardKeyType_Vector>(BBData));
	AddKey(CornucopiaAIBlackboardKeys::HasHeardNoise, NewObject<UBlackboardKeyType_Bool>(BBData));

	UBlackboardKeyType_Object* LootKey = NewObject<UBlackboardKeyType_Object>(BBData);
	LootKey->BaseClass = ALootPickupActor::StaticClass();
	AddKey(CornucopiaAIBlackboardKeys::ReservedLootActor, LootKey);

	AddKey(CornucopiaAIBlackboardKeys::ReservedLootSlotIndex, NewObject<UBlackboardKeyType_Int>(BBData));
	AddKey(CornucopiaAIBlackboardKeys::MoveDestination, NewObject<UBlackboardKeyType_Vector>(BBData));
	AddKey(CornucopiaAIBlackboardKeys::IsPodiumLocked, NewObject<UBlackboardKeyType_Bool>(BBData));
	AddKey(CornucopiaAIBlackboardKeys::IsOpeningRushActive, NewObject<UBlackboardKeyType_Bool>(BBData));
	AddKey(CornucopiaAIBlackboardKeys::WantsCornucopiaRush, NewObject<UBlackboardKeyType_Bool>(BBData));
	AddKey(CornucopiaAIBlackboardKeys::RiskTolerance, NewObject<UBlackboardKeyType_Float>(BBData));
	AddKey(CornucopiaAIBlackboardKeys::HealthRatio, NewObject<UBlackboardKeyType_Float>(BBData));
	AddKey(CornucopiaAIBlackboardKeys::HydrationRatio, NewObject<UBlackboardKeyType_Float>(BBData));
	AddKey(CornucopiaAIBlackboardKeys::BleedRate, NewObject<UBlackboardKeyType_Float>(BBData));
	AddKey(CornucopiaAIBlackboardKeys::OutsideSafeZone, NewObject<UBlackboardKeyType_Bool>(BBData));
	AddKey(CornucopiaAIBlackboardKeys::PendingCraftRecipe, NewObject<UBlackboardKeyType_Name>(BBData));
	AddKey(CornucopiaAIBlackboardKeys::PendingConsumeItem, NewObject<UBlackboardKeyType_Name>(BBData));
	AddKey(CornucopiaAIBlackboardKeys::HasWeapon, NewObject<UBlackboardKeyType_Bool>(BBData));

	RuntimeBlackboardData = BBData;
	return RuntimeBlackboardData;
}

UBehaviorTree* ATributeAIController::BuildRuntimeBehaviorTree(UBlackboardData* InBlackboardData)
{
	if (IsValid(RuntimeBehaviorTree))
	{
		return RuntimeBehaviorTree;
	}

	UBehaviorTree* BT = NewObject<UBehaviorTree>(this, TEXT("BT_TributeRuntime"));
	BT->BlackboardAsset = InBlackboardData;

	UBTComposite_Selector* RootSelector = NewObject<UBTComposite_Selector>(BT, TEXT("RootSelector"));
	RootSelector->Services.Add(NewObject<UBTService_TributeTacticalEval>(BT, TEXT("Service_TacticalEval")));

	auto AddStateBranch = [&](UBTTaskNode* TaskNode, ETributeAITacticalState PrimaryState, bool bHasSecondary = false,
	                          ETributeAITacticalState SecondaryState = ETributeAITacticalState::MoveToSafeZone)
	{
		FBTCompositeChild& Child = RootSelector->Children.AddDefaulted_GetRef();
		Child.ChildTask = TaskNode;

		UBTDecorator_TacticalState* Dec = NewObject<UBTDecorator_TacticalState>(BT);
		Dec->RequiredState = PrimaryState;
		Dec->bAllowSecondaryState = bHasSecondary;
		Dec->SecondaryState = SecondaryState;
		Child.Decorators.Add(Dec);
	};

	AddStateBranch(NewObject<UBTTask_HoldPodium>(BT, TEXT("Task_HoldPodium")), ETributeAITacticalState::PodiumLocked);
	AddStateBranch(NewObject<UBTTask_EvaluateCornucopiaRush>(BT, TEXT("Task_OpeningRush")),
	               ETributeAITacticalState::OpeningRushLoot, /*bHasSecondary=*/true,
	               ETributeAITacticalState::OpeningFleePerimeter);
	AddStateBranch(NewObject<UBTTask_ConsumeSurvivalItem>(BT, TEXT("Task_ConsumeItem")),
	               ETributeAITacticalState::ConsumeSurvivalItem);
	AddStateBranch(NewObject<UBTTask_SeekCoverOrFlee>(BT, TEXT("Task_SeekCoverOrFlee")),
	               ETributeAITacticalState::SeekCoverOrFlee);
	AddStateBranch(NewObject<UBTTask_CombatEngage>(BT, TEXT("Task_CombatEngage")),
	               ETributeAITacticalState::CombatEngage);
	AddStateBranch(NewObject<UBTTask_CraftItem>(BT, TEXT("Task_FieldCraft")), ETributeAITacticalState::FieldCraft);
	AddStateBranch(NewObject<UBTTask_SeekWaterAndBoil>(BT, TEXT("Task_SeekWaterAndBoil")),
	               ETributeAITacticalState::SeekWaterAndBoil);
	AddStateBranch(NewObject<UBTTask_ScavengeLoot>(BT, TEXT("Task_ScavengeLoot")),
	               ETributeAITacticalState::ScavengeLoot);

	// Fallback branch: MoveToSafeZone / InvestigateNoise / Patrol (no decorator needed as final Selector fallback)
	FBTCompositeChild& FallbackChild = RootSelector->Children.AddDefaulted_GetRef();
	FallbackChild.ChildTask = NewObject<UBTTask_MoveToSafeZone>(BT, TEXT("Task_MoveToSafeZone"));

	BT->RootNode = RootSelector;
	RuntimeBehaviorTree = BT;
	return RuntimeBehaviorTree;
}

void ATributeAIController::SetupBlackboardAndStartBehaviorTree()
{
	UBehaviorTree* TargetBT = DefaultBehaviorTreeAsset;

	// Load authored /Game/Cornucopia/AI/BT_TributeMain when present and valid; otherwise build runtime C++ BT
	if (!IsValid(TargetBT))
	{
		static const FSoftObjectPath AuthoredBTPath(TEXT("/Game/Cornucopia/AI/BT_TributeMain.BT_TributeMain"));
		const FString PkgName = AuthoredBTPath.GetLongPackageName();
		if (!PkgName.IsEmpty() && FPackageName::DoesPackageExist(PkgName))
		{
			if (UBehaviorTree* LoadedBT = Cast<UBehaviorTree>(AuthoredBTPath.TryLoad()))
			{
				if (IsValid(LoadedBT->RootNode) && IsValid(LoadedBT->BlackboardAsset))
				{
					TargetBT = LoadedBT;
				}
			}
		}
	}

	if (!IsValid(TargetBT))
	{
		UBlackboardData* BBData = BuildRuntimeBlackboardData();
		TargetBT = BuildRuntimeBehaviorTree(BBData);
	}

	if (IsValid(TargetBT) && IsValid(TargetBT->BlackboardAsset))
	{
		UBlackboardComponent* BBComp = nullptr;
		if (UseBlackboard(TargetBT->BlackboardAsset, BBComp))
		{
			SyncBlackboardState();
			bBehaviorTreeStarted = RunBehaviorTree(TargetBT);
		}
	}
}

void ATributeAIController::SyncBlackboardState()
{
	UBlackboardComponent* BB = GetBlackboardComponent();
	if (!BB)
	{
		return;
	}

	const ATributeCharacter* Tribute = GetControlledTribute();
	const UTributeAttributeSet* Attrs = Tribute ? Tribute->GetTributeAttributeSet() : nullptr;

	const float HealthRatio =
	    Attrs ? FMath::Clamp(Attrs->GetHealth() / FMath::Max(1.0f, Attrs->GetMaxHealth()), 0.0f, 1.0f) : 1.0f;
	const float HydrationRatio =
	    Attrs ? FMath::Clamp(Attrs->GetHydration() / FMath::Max(1.0f, Attrs->GetMaxHydration()), 0.0f, 1.0f) : 1.0f;
	const float Bleed = Attrs ? Attrs->GetBleedRate() : 0.0f;
	const bool bLocked = Tribute ? Tribute->IsPodiumLocked() : true;
	const bool bArmed = Tribute && (Tribute->GetEquippedWeaponArchetype() != ECornucopiaWeaponArchetype::Unarmed);
	const bool bOutsideZone =
	    Tribute && (static_cast<float>(FVector::Dist2D(Tribute->GetActorLocation(), GetCurrentSafeZoneCenter())) >
	                GetCurrentSafeZoneRadiusCm() * 0.90f);

	BB->SetValueAsEnum(CornucopiaAIBlackboardKeys::TacticalState, static_cast<uint8>(CurrentTacticalState));
	BB->SetValueAsObject(CornucopiaAIBlackboardKeys::TargetEnemy, CurrentThreatActor.Get());
	BB->SetValueAsVector(CornucopiaAIBlackboardKeys::LastKnownThreatLocation, LastKnownThreatLocation);
	BB->SetValueAsBool(CornucopiaAIBlackboardKeys::HasThreat, bHasPerceivedThreat);
	BB->SetValueAsVector(CornucopiaAIBlackboardKeys::LastHeardNoiseLocation, LastHeardNoiseLocation);
	BB->SetValueAsBool(CornucopiaAIBlackboardKeys::HasHeardNoise, bHasHeardNoise);
	BB->SetValueAsObject(CornucopiaAIBlackboardKeys::ReservedLootActor, ReservedLootActor.Get());
	BB->SetValueAsInt(CornucopiaAIBlackboardKeys::ReservedLootSlotIndex, ReservedLootSlotIndex);
	BB->SetValueAsBool(CornucopiaAIBlackboardKeys::IsPodiumLocked, bLocked);
	BB->SetValueAsBool(CornucopiaAIBlackboardKeys::IsOpeningRushActive, bOpeningRushActive);
	BB->SetValueAsBool(CornucopiaAIBlackboardKeys::WantsCornucopiaRush, bWantsCornucopiaRush);
	BB->SetValueAsFloat(CornucopiaAIBlackboardKeys::RiskTolerance, RiskTolerance);
	BB->SetValueAsFloat(CornucopiaAIBlackboardKeys::HealthRatio, HealthRatio);
	BB->SetValueAsFloat(CornucopiaAIBlackboardKeys::HydrationRatio, HydrationRatio);
	BB->SetValueAsFloat(CornucopiaAIBlackboardKeys::BleedRate, Bleed);
	BB->SetValueAsBool(CornucopiaAIBlackboardKeys::OutsideSafeZone, bOutsideZone);
	BB->SetValueAsName(CornucopiaAIBlackboardKeys::PendingCraftRecipe, PendingCraftRecipe);
	BB->SetValueAsName(CornucopiaAIBlackboardKeys::PendingConsumeItem, PendingConsumeItem);
	BB->SetValueAsBool(CornucopiaAIBlackboardKeys::HasWeapon, bArmed);
}
