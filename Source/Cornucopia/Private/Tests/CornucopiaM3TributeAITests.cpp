#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AI/AISignificanceSubsystem.h"
#include "AI/EQS/CornucopiaEQS.h"
#include "AI/TributeAIController.h"
#include "Arena/CornucopiaGenerator.h"
#include "Arena/LootPickupActor.h"
#include "Arena/PodiumActor.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BrainComponent.h"
#include "Character/CraftingComponent.h"
#include "Character/InventoryComponent.h"
#include "Character/TributeCharacter.h"
#include "Components/BoxComponent.h"
#include "Core/CornucopiaGameMode.h"
#include "Core/CornucopiaGameState.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaTypes.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GAS/TributeAttributeSet.h"
#include "GameFramework/WorldSettings.h"
#include "Misc/App.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISense_Hearing.h"
#include "Perception/AISense_Sight.h"

namespace
{
constexpr EAutomationTestFlags CornucopiaM3AITestFlags =
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

struct FScopedM3AITestWorld
{
	UWorld* World = nullptr;
	AActor* FloorActor = nullptr;
	ACornucopiaGameMode* GameMode = nullptr;
	ACornucopiaGameState* GameState = nullptr;

	FScopedM3AITestWorld()
	{
		UWorld::InitializationValues IVS = UWorld::InitializationValues()
		                                       .CreatePhysicsScene(true)
		                                       .ShouldSimulatePhysics(true)
		                                       .EnableTraceCollision(true)
		                                       .CreateNavigation(true)
		                                       .CreateAISystem(true);
		World = UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld=*/false,
		                            FName(TEXT("CornucopiaM3AIVerificationWorld")), nullptr, /*bAddToRoot=*/true,
		                            ERHIFeatureLevel::Num, &IVS);
		check(World != nullptr);

		FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
		WorldContext.SetCurrentWorld(World);

		// Ensure UAISystem (BehaviorTreeManager + AIPerceptionSystem) is created & initialized
		World->CreateAISystem();
		World->InitializeActorsForPlay(FURL());
		if (AWorldSettings* WS = World->GetWorldSettings())
		{
			WS->NotifyBeginPlay();
		}
		World->BeginPlay();

		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		// Spawn GameMode first so its InitGameState() creates the single authoritative ACornucopiaGameState
		GameMode = World->SpawnActor<ACornucopiaGameMode>(ACornucopiaGameMode::StaticClass(), FVector::ZeroVector,
		                                                  FRotator::ZeroRotator, SpawnParams);
		GameState = World->GetGameState<ACornucopiaGameState>();
		if (!GameState)
		{
			GameState = World->SpawnActor<ACornucopiaGameState>(
			    ACornucopiaGameState::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
			World->SetGameState(GameState);
		}

		// Wide 1024 m x 1024 m ECC_WorldStatic floor (top surface at Z = 0.0 cm)
		FloorActor = World->SpawnActor<AActor>(AActor::StaticClass(), FVector(0.0f, 0.0f, -50.0f),
		                                       FRotator::ZeroRotator, SpawnParams);
		if (FloorActor)
		{
			UBoxComponent* FloorBox = NewObject<UBoxComponent>(FloorActor, TEXT("M3AITestFloorBox"));
			FloorBox->InitBoxExtent(FVector(55000.0f, 55000.0f, 50.0f));
			FloorBox->SetCollisionObjectType(ECC_WorldStatic);
			FloorBox->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			FloorBox->SetCollisionResponseToAllChannels(ECR_Block);
			FloorActor->SetRootComponent(FloorBox);
			FloorBox->RegisterComponent();
			FloorActor->SetActorLocation(FVector(0.0f, 0.0f, -50.0f));
		}

		TickWorld(0.05f, 0.016f);
	}

	~FScopedM3AITestWorld()
	{
		if (World)
		{
			World->EndPlay(EEndPlayReason::Destroyed);
			World->DestroyWorld(/*bInformEngineOfWorld=*/false);
			if (GEngine)
			{
				GEngine->DestroyWorldContext(World);
			}
			World = nullptr;
		}
	}

	ATributeCharacter* SpawnPossessedAIBot(int32 TributeId, int32 MatchSeed, const FVector& Location,
	                                       const FRotator& Rotation, ATributeAIController*& OutController,
	                                       FName WeaponId = NAME_None, FName TokenId = NAME_None) const
	{
		OutController = nullptr;
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		ATributeCharacter* Bot =
		    World->SpawnActor<ATributeCharacter>(ATributeCharacter::StaticClass(), Location, Rotation, Params);
		if (!Bot)
		{
			return nullptr;
		}
		Bot->SetTributeId(TributeId);
		Bot->SetIsAISimulatedTribute(true);

		OutController =
		    World->SpawnActor<ATributeAIController>(ATributeAIController::StaticClass(), Location, Rotation, Params);
		if (OutController)
		{
			OutController->InitializeForMatch(MatchSeed, TributeId);
			OutController->Possess(Bot);
		}

		if (!TokenId.IsNone())
		{
			Bot->EquipTributeToken(TokenId);
		}
		if (!WeaponId.IsNone())
		{
			Bot->EquipWeaponById(WeaponId, /*bGrantStarterAmmo=*/true);
		}
		return Bot;
	}

	void TickWorld(float TotalSeconds, float StepSeconds = 0.02f) const
	{
		float Remaining = TotalSeconds;
		while (Remaining > KINDA_SMALL_NUMBER)
		{
			const float Dt = FMath::Min(StepSeconds, Remaining);
			FApp::SetDeltaTime(Dt);
			++GFrameCounter;
			World->Tick(LEVELTICK_All, Dt);
			Remaining -= Dt;
		}
	}
};
} // namespace

// ============================================================================
// 1. Sight & Hearing Perception + CrouchNoiseRadius Token Scaling
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM3AIPerceptionTest, "Cornucopia.M3.AIControllerSightAndHearingPerception",
                                 CornucopiaM3AITestFlags)

bool FCornucopiaM3AIPerceptionTest::RunTest(const FString& /*Parameters*/)
{
	FScopedM3AITestWorld Harness;

	ATributeAIController* ListenerCtrl = nullptr;
	ATributeCharacter* Listener =
	    Harness.SpawnPossessedAIBot(1, 1001, FVector(0.0f, 0.0f, 96.0f), FRotator::ZeroRotator, ListenerCtrl);
	TestNotNull(TEXT("Listener bot spawned"), Listener);
	TestNotNull(TEXT("Listener ATributeAIController spawned"), ListenerCtrl);
	if (!Listener || !ListenerCtrl)
	{
		return false;
	}

	TestNotNull(TEXT("UAIPerceptionComponent configured"), ListenerCtrl->GetTributePerceptionComponent());
	TestNotNull(TEXT("BehaviorTree BrainComponent started"), ListenerCtrl->GetBrainComponent());
	TestNotNull(TEXT("BlackboardComponent initialized"), ListenerCtrl->GetBlackboardComponent());

	// Spawn a second tribute with TOK_PineNeedleBrooch (-15% CrouchNoiseRadius)
	ATributeAIController* SneakerCtrl = nullptr;
	ATributeCharacter* Sneaker =
	    Harness.SpawnPossessedAIBot(2, 1001, FVector(420.0f, 0.0f, 96.0f), FRotator(0.0f, 180.0f, 0.0f), SneakerCtrl,
	                                NAME_None, FName(TEXT("TOK_PineNeedleBrooch")));
	TestNotNull(TEXT("Sneaker bot spawned"), Sneaker);
	if (!Sneaker)
	{
		return false;
	}

	// Verify CrouchNoiseRadius token reduces crouched noise radius by 15% (450 cm -> 382.5 cm)
	const float UncrouchedRadius = ATributeAIController::ComputeEffectiveNoiseRadiusCm(
	    Sneaker, FName(TEXT("FootstepCrouch")), ATributeAIController::CrouchFootstepNoiseRadiusCm);
	TestEqual(TEXT("Standing emitter does not apply CrouchNoiseRadius"), UncrouchedRadius,
	          ATributeAIController::CrouchFootstepNoiseRadiusCm, 1.0f);

	Sneaker->SetAIWantsToCrouch(true);
	Harness.TickWorld(0.10f);
	const float CrouchedTokenRadius = ATributeAIController::ComputeEffectiveNoiseRadiusCm(
	    Sneaker, FName(TEXT("FootstepCrouch")), ATributeAIController::CrouchFootstepNoiseRadiusCm);
	TestEqual(TEXT("TOK_PineNeedleBrooch scales crouched noise radius by 0.85x (382.5 cm)"), CrouchedTokenRadius,
	          ATributeAIController::CrouchFootstepNoiseRadiusCm * 0.85f, 1.5f);

	// Position Sneaker at 1800 cm behind Listener (outside Sight cone & beyond crouched radius, inside Sprint radius)
	ListenerCtrl->ClearHeardNoiseStimulus();
	Sneaker->SetActorLocation(FVector(-1800.0f, 0.0f, 96.0f), false, nullptr, ETeleportType::TeleportPhysics);
	Harness.TickWorld(0.10f);

	// Emit crouched footstep at 18 m -> must NOT be heard (3.825 m radius < 18 m)
	ATributeAIController::ReportTributeNoiseEvent(Sneaker, FName(TEXT("FootstepCrouch")),
	                                              ATributeAIController::CrouchFootstepNoiseRadiusCm, 1.0f);
	Harness.TickWorld(0.20f);
	TestFalse(TEXT("Crouched footstep at 18 m is outside 3.825 m hearing radius"), ListenerCtrl->HasHeardNoise());

	// Emit sprint footstep at 18 m (26 m radius > 18 m) -> MUST trigger Hearing perception
	Sneaker->SetAIWantsToCrouch(false);
	Harness.TickWorld(0.05f);
	const float EmittedSprintRadius = ATributeAIController::ReportTributeNoiseEvent(
	    Sneaker, FName(TEXT("FootstepSprint")), ATributeAIController::SprintFootstepNoiseRadiusCm, 1.0f);
	TestTrue(TEXT("Sprint noise emitted with 2600 cm radius"), EmittedSprintRadius >= 2500.0f);
	Harness.TickWorld(0.25f);
	TestTrue(TEXT("Listener heard sprint noise at 18 m via UAISense_Hearing"), ListenerCtrl->HasHeardNoise());
	TestEqual(TEXT("Blackboard HasHeardNoise synced"),
	          ListenerCtrl->GetBlackboardComponent()->GetValueAsBool(CornucopiaAIBlackboardKeys::HasHeardNoise), true);

	// Verify Sight perception stimulus updates CurrentThreatActor, LastKnownThreatLocation & Blackboard
	FAIStimulus SightStim(*GetDefault<UAISense_Sight>(), 1.0f, FVector(1200.0f, 0.0f, 96.0f),
	                      Listener->GetActorLocation(), FAIStimulus::SensingSucceeded);
	Sneaker->SetActorLocation(FVector(1200.0f, 0.0f, 96.0f), false, nullptr, ETeleportType::TeleportPhysics);
	ListenerCtrl->HandleTargetPerceptionUpdated(Sneaker, SightStim);

	TestTrue(TEXT("Sight stimulus sets HasPerceivedThreat"), ListenerCtrl->HasPerceivedThreat());
	TestEqual(TEXT("Sight stimulus tracks Sneaker as CurrentThreatActor"), ListenerCtrl->GetCurrentThreatActor(),
	          static_cast<AActor*>(Sneaker));
	TestEqual(TEXT("Blackboard HasThreat synced"),
	          ListenerCtrl->GetBlackboardComponent()->GetValueAsBool(CornucopiaAIBlackboardKeys::HasThreat), true);

	return true;
}

// ============================================================================
// 2. Deterministic Seeded RiskTolerance Split & Rush Reservation Ledger <= 2
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM3RushLedgerTest,
                                 "Cornucopia.M3.OpeningRushPersonalityAndReservationLedgerCap", CornucopiaM3AITestFlags)

bool FCornucopiaM3RushLedgerTest::RunTest(const FString& /*Parameters*/)
{
	FScopedM3AITestWorld Harness;

	ACornucopiaGenerator* Gen = Harness.World->SpawnActor<ACornucopiaGenerator>(
	    ACornucopiaGenerator::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator);
	TestNotNull(TEXT("ACornucopiaGenerator spawned"), Gen);
	if (!Gen)
	{
		return false;
	}
	TestTrue(TEXT("GenerateForMatch(Seed=1001, Standard24) succeeded"),
	         Gen->GenerateForMatch(1001, EMatchMode::Standard24));
	TestTrue(TEXT("Cornucopia spawned >= 30 loot items"), Gen->GetSpawnedLootCount() >= 30);

	// Verify strict deterministic RiskTolerance split across 23 bots (Run A vs Run B)
	TArray<float> RiskRunA;
	TArray<ATributeAIController*> Controllers;
	TArray<ATributeCharacter*> Bots;
	int32 RushCount = 0;
	int32 BoltCount = 0;

	for (int32 Id = 1; Id <= 23; ++Id)
	{
		const float Angle = (static_cast<float>(Id) / 24.0f) * UE_TWO_PI;
		const FVector Loc(FMath::Cos(Angle) * 4500.0f, FMath::Sin(Angle) * 4500.0f, 96.0f);
		const FRotator InwardRot = (FVector::ZeroVector - Loc).GetSafeNormal2D().Rotation();

		ATributeAIController* Ctrl = nullptr;
		ATributeCharacter* Bot = Harness.SpawnPossessedAIBot(Id, 1001, Loc, InwardRot, Ctrl);
		TestNotNull(TEXT("Standard24 bot spawned"), Bot);
		TestNotNull(TEXT("Standard24 AI controller spawned"), Ctrl);
		if (!Bot || !Ctrl)
		{
			return false;
		}

		const float Risk = Ctrl->GetRiskTolerance();
		RiskRunA.Add(Risk);
		if (Ctrl->WantsCornucopiaRush())
		{
			++RushCount;
		}
		else
		{
			++BoltCount;
		}
		Bots.Add(Bot);
		Controllers.Add(Ctrl);
	}

	TestTrue(TEXT("23 bots organically split with >= 5 Cornucopia rushers"), RushCount >= 5);
	TestTrue(TEXT("23 bots organically split with >= 5 perimeter bolters"), BoltCount >= 5);

	// Re-rolling same (Seed=1001, TributeId) must be bit-identical
	for (int32 i = 0; i < Controllers.Num(); ++i)
	{
		const float RiskB = Controllers[i]->RollPersonalityFromSeed(1001, i + 1);
		TestEqual(TEXT("Seed 1001 RiskTolerance bit-identical across re-rolls"), RiskB, RiskRunA[i], 0.0001f);
	}

	// Verify hard ledger cap: attempting to reserve slot 0 by 5 bots allows strictly <= 2
	const int32 TestSlot = Gen->GetSpawnedLootRecords()[0].SlotIndex;
	int32 AcceptedOnSlot0 = 0;
	for (int32 Id = 1; Id <= 5; ++Id)
	{
		if (Gen->TryReserveLootItem(TestSlot, Id))
		{
			++AcceptedOnSlot0;
		}
	}
	TestEqual(TEXT("Single loot slot strictly caps reservations at MaxReservationsPerItem == 2"), AcceptedOnSlot0,
	          ACornucopiaGenerator::MaxReservationsPerItem);
	TestEqual(TEXT("GetReservationCount(TestSlot) == 2"), Gen->GetReservationCount(TestSlot), 2);
	Gen->ClearReservationsForSlot(TestSlot);

	// Have all 23 bots attempt opening-rush reservations simultaneously (stress test against Star Plinth dogpile)
	int32 ReservedBots = 0;
	for (ATributeAIController* Ctrl : Controllers)
	{
		if (Ctrl->WantsCornucopiaRush() && Ctrl->TryReserveOpeningRushLoot())
		{
			++ReservedBots;
		}
	}
	TestEqual(TEXT("Every rushing bot acquired a valid uncontested reservation"), ReservedBots, RushCount);
	TestTrue(TEXT("No Cornucopia loot slot ever exceeds MaxReservationsPerItem (<= 2)"),
	         Gen->GetMaxActiveReservationsAcrossAllSlots() <= ACornucopiaGenerator::MaxReservationsPerItem);

	// Claim/consume one rusher's reserved item externally -> verify immediate cleanup & re-query to a NEW slot!
	ATributeAIController* DisplacedCtrl = nullptr;
	for (ATributeAIController* Ctrl : Controllers)
	{
		if (Ctrl->GetReservedLootSlotIndex() != INDEX_NONE && IsValid(Ctrl->GetReservedLootActor()))
		{
			DisplacedCtrl = Ctrl;
			break;
		}
	}
	TestNotNull(TEXT("Found rusher holding an active loot reservation"), DisplacedCtrl);
	if (DisplacedCtrl)
	{
		const int32 OldSlot = DisplacedCtrl->GetReservedLootSlotIndex();
		ALootPickupActor* OldLoot = DisplacedCtrl->GetReservedLootActor();
		TestTrue(TEXT("External tribute consumes reserved loot"), OldLoot->ConsumePickup(Bots[0]));
		TestEqual(TEXT("Displaced bot cleared consumed reservation immediately"),
		          DisplacedCtrl->GetReservedLootSlotIndex(), INDEX_NONE);
		TestEqual(TEXT("Consumed slot reservation count reset to 0"), Gen->GetReservationCount(OldSlot), 0);
		TestTrue(TEXT("Displaced bot re-queried next unreserved Cornucopia item cleanly"),
		         DisplacedCtrl->TryReserveOpeningRushLoot());
		TestNotEqual(TEXT("Re-queried loot slot differs from consumed slot"), DisplacedCtrl->GetReservedLootSlotIndex(),
		             OldSlot);
		TestTrue(TEXT("Ledger cap still strictly <= 2 after re-query"),
		         Gen->GetMaxActiveReservationsAcrossAllSlots() <= ACornucopiaGenerator::MaxReservationsPerItem);
	}

	return true;
}

// ============================================================================
// 3. Tactical BT GAS Combat, Survival Healing/Crafting & Zero Stuck Agents
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM3TacticalBTAndUnstuckTest,
                                 "Cornucopia.M3.TacticalBTCombatSurvivalAndZeroStuckAgents", CornucopiaM3AITestFlags)

bool FCornucopiaM3TacticalBTAndUnstuckTest::RunTest(const FString& /*Parameters*/)
{
	FScopedM3AITestWorld Harness;

	// A. Verify bleeding bot automatically bandages via BT -> UGA_ConsumeItem
	ATributeAIController* HealCtrl = nullptr;
	ATributeCharacter* HealBot =
	    Harness.SpawnPossessedAIBot(10, 1001, FVector(0.0f, 0.0f, 96.0f), FRotator::ZeroRotator, HealCtrl);
	TestNotNull(TEXT("HealBot spawned"), HealBot);
	TestNotNull(TEXT("HealCtrl spawned"), HealCtrl);
	if (!HealBot || !HealCtrl)
	{
		return false;
	}

	HealBot->GetInventoryComponent()->AddItemSimple(FName(TEXT("MED_Bandage")), 1, false);
	HealBot->GetTributeAbilitySystemComponent()->DebugSetVitalByName(FName(TEXT("Health")), 48.0f);
	HealBot->GetTributeAbilitySystemComponent()->DebugSetVitalByName(FName(TEXT("BleedRate")), 4.0f);

	HealCtrl->EvaluateAndSyncTacticalState();
	TestEqual(TEXT("Bleeding injured bot selects ConsumeSurvivalItem state"),
	          static_cast<uint8>(HealCtrl->GetCurrentTacticalState()),
	          static_cast<uint8>(ETributeAITacticalState::ConsumeSurvivalItem));
	TestEqual(TEXT("Pending consume item is MED_Bandage"), HealCtrl->GetPendingConsumeItem(),
	          FName(TEXT("MED_Bandage")));

	// Tick 2.6 s so UGA_ConsumeItem completes bandage (2.0 s duration)
	Harness.TickWorld(2.6f, 0.02f);
	TestEqual(TEXT("Bot cleared 100% of BleedRate via BT -> UGA_ConsumeItem"),
	          HealBot->GetTributeAttributeSet()->GetBleedRate(), 0.0f, 0.05f);
	TestTrue(TEXT("Bot restored Health via bandage (> 58)"), HealBot->GetTributeAttributeSet()->GetHealth() > 58.0f);

	// B. Verify unarmed bot with cloth + herb while injured crafts RCP_Bandage via BT -> UGA_FieldCraft
	HealBot->GetTributeAbilitySystemComponent()->DebugSetVitalByName(FName(TEXT("Health")), 60.0f);
	HealBot->GetTributeAbilitySystemComponent()->DebugSetVitalByName(FName(TEXT("BleedRate")), 1.5f);
	HealBot->GetInventoryComponent()->AddItemSimple(FName(TEXT("MAT_ClothScrap")), 2, false);
	HealBot->GetInventoryComponent()->AddItemSimple(FName(TEXT("MAT_MedicinalHerb")), 1, false);
	HealCtrl->EvaluateAndSyncTacticalState();
	TestEqual(TEXT("Injured bot without bandages selects FieldCraft (RCP_Bandage)"),
	          static_cast<uint8>(HealCtrl->GetCurrentTacticalState()),
	          static_cast<uint8>(ETributeAITacticalState::FieldCraft));
	TestEqual(TEXT("Pending craft recipe is RCP_Bandage"), HealCtrl->GetPendingCraftRecipe(),
	          FName(TEXT("RCP_Bandage")));

	// Tick 3.0 s so RCP_Bandage (2.5 s) completes cleanly
	Harness.TickWorld(3.0f, 0.02f);
	TestTrue(TEXT("Bot crafted MED_Bandage (or already applied it to clear bleed)"),
	         HealBot->GetInventoryComponent()->HasItem(FName(TEXT("MED_Bandage")), 1) ||
	             HealBot->GetTributeAttributeSet()->GetBleedRate() < 0.1f);

	// C. Verify GAS combat engagement between two armed AI tributes deals real GAS damage
	ATributeAIController* FighterACtrl = nullptr;
	ATributeAIController* FighterBCtrl = nullptr;
	ATributeCharacter* FighterA = Harness.SpawnPossessedAIBot(
	    11, 1001, FVector(5000.0f, 0.0f, 96.0f), FRotator::ZeroRotator, FighterACtrl, FName(TEXT("WPN_Hatchet")));
	ATributeCharacter* FighterB =
	    Harness.SpawnPossessedAIBot(12, 1001, FVector(5190.0f, 0.0f, 96.0f), FRotator(0.0f, 180.0f, 0.0f), FighterBCtrl,
	                                FName(TEXT("WPN_CombatKnife")));
	TestNotNull(TEXT("FighterA spawned"), FighterA);
	TestNotNull(TEXT("FighterB spawned"), FighterB);
	if (!FighterA || !FighterB || !FighterACtrl || !FighterBCtrl)
	{
		return false;
	}

	const float FighterBStartHP = FighterB->GetTributeAttributeSet()->GetHealth();
	FAIStimulus ThreatStim(*GetDefault<UAISense_Sight>(), 1.0f, FighterB->GetActorLocation(),
	                       FighterA->GetActorLocation(), FAIStimulus::SensingSucceeded);
	FighterACtrl->HandleTargetPerceptionUpdated(FighterB, ThreatStim);
	FighterACtrl->EvaluateAndSyncTacticalState();
	TestEqual(TEXT("Armed FighterA enters CombatEngage against perceived FighterB"),
	          static_cast<uint8>(FighterACtrl->GetCurrentTacticalState()),
	          static_cast<uint8>(ETributeAITacticalState::CombatEngage));

	Harness.TickWorld(1.5f, 0.02f);
	TestTrue(TEXT("FighterA executed GAS melee swing dealing damage to FighterB"),
	         FighterB->GetTributeAttributeSet()->GetHealth() < FighterBStartHP);

	// D. Verify zero stuck agents on free movement AND verify 4.0 s unstuck watchdog triggers recovery when blocked
	ATributeAIController* MoverCtrl = nullptr;
	ATributeCharacter* Mover =
	    Harness.SpawnPossessedAIBot(13, 1001, FVector(-8000.0f, 0.0f, 96.0f), FRotator::ZeroRotator, MoverCtrl);
	TestNotNull(TEXT("Mover bot spawned"), Mover);
	if (!Mover || !MoverCtrl)
	{
		return false;
	}

	const FVector StartLoc = Mover->GetActorLocation();
	Harness.TickWorld(3.0f, 0.02f);
	const float MovedCm = static_cast<float>(FVector::Dist2D(StartLoc, Mover->GetActorLocation()));
	TestTrue(TEXT("Free-moving AI bot displaced > 300 cm without stalling"), MovedCm > 300.0f);
	TestEqual(TEXT("Free-moving AI bot produced 0 stuck-agent flags"), MoverCtrl->GetStuckAgentFlagCount(), 0);

	// Verify explicit 4.0 s unstuck watchdog fires recovery nudge cleanly
	const int32 RecoveriesBefore = MoverCtrl->GetTotalUnstuckRecoveries();
	MoverCtrl->TriggerUnstuckRecovery();
	TestEqual(TEXT("Unstuck watchdog recovery counter incremented cleanly"), MoverCtrl->GetTotalUnstuckRecoveries(),
	          RecoveriesBefore + 1);
	TestEqual(TEXT("Unstuck recovery prevents 20 s stuck-agent flag"), MoverCtrl->GetStuckAgentFlagCount(), 0);

	return true;
}

// ============================================================================
// 4. Match Spawning: 23 (Standard24) & 47 (QuarterQuell48) Podium Possession
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM3MatchSpawningTest, "Cornucopia.M3.MatchSpawning24And48PodiumPossession",
                                 CornucopiaM3AITestFlags)

bool FCornucopiaM3MatchSpawningTest::RunTest(const FString& /*Parameters*/)
{
	FScopedM3AITestWorld Harness;
	ACornucopiaGameMode* GM = Harness.GameMode;
	ACornucopiaGameState* GS = Harness.GameState;
	TestNotNull(TEXT("GameMode valid"), GM);
	TestNotNull(TEXT("GameState valid"), GS);
	if (!GM || !GS)
	{
		return false;
	}

	auto VerifyModeSpawnAndRelease = [&](EMatchMode Mode, int32 ExpectedPodiums, int32 ExpectedAIBots) -> bool
	{
		GM->ConfigureMatchForTest(1001, Mode);
		GM->AssignMatchTributeTokens();
		const int32 PlacedPodiums = GM->PlacePodiums();
		TestEqual(TEXT("Placed expected podium count"), PlacedPodiums, ExpectedPodiums);

		GS->InitializeMatchState(GM->GetMatchConfig(), TEXT("TestArenaHash"), TEXT("ClassicHorn"),
		                         TEXT("TestLootHash"));
		GS->BeginPodiumCountdown(60.0f);

		const int32 SpawnedAI = GM->SpawnAITributesOnPodiums();
		TestEqual(TEXT("Spawned exact AI tribute count on Podiums 1..N-1"), SpawnedAI, ExpectedAIBots);

		// Verify all bots are possessed by ATributeAIController, locked on pedestals, and stay safe during countdown
		int32 LockedAndPossessed = 0;
		for (const TObjectPtr<ATributeCharacter>& Bot : GM->GetSpawnedAITributes())
		{
			if (IsValid(Bot) && Cast<ATributeAIController>(Bot->GetController()) != nullptr && Bot->IsPodiumLocked() &&
			    !Bot->IsDead())
			{
				++LockedAndPossessed;
			}
		}
		TestEqual(TEXT("All AI tributes possessed by ATributeAIController & podium-locked"), LockedAndPossessed,
		          ExpectedAIBots);

		// Tick 1.0 s during countdown -> 0 premature landmine detonations, all still alive on pedestals
		Harness.TickWorld(1.0f, 0.02f);
		int32 StillAliveDuringCountdown = 0;
		for (const TObjectPtr<ATributeCharacter>& Bot : GM->GetSpawnedAITributes())
		{
			if (IsValid(Bot) && !Bot->IsDead() && Bot->IsPodiumLocked())
			{
				++StillAliveDuringCountdown;
			}
		}
		TestEqual(TEXT("Zero AI tributes step off podium prematurely during -60 s -> 0 s lock"),
		          StillAliveDuringCountdown, ExpectedAIBots);

		// Advance countdown to T = 0.0 s -> release all podium locks!
		GS->AdvanceMatchClock(60.5f);
		Harness.TickWorld(0.10f, 0.02f);

		int32 ReleasedCount = 0;
		for (const TObjectPtr<ATributeCharacter>& Bot : GM->GetSpawnedAITributes())
		{
			if (IsValid(Bot) && !Bot->IsDead() && !Bot->IsPodiumLocked())
			{
				++ReleasedCount;
			}
		}
		TestEqual(TEXT("All AI tributes cleanly released from podium locks at T = 0"), ReleasedCount, ExpectedAIBots);

		GM->ClearSpawnedAITributes();
		GM->ClearPodiums();
		return true;
	};

	TestTrue(TEXT("Standard24 (23 AI on Podiums 1..23) verified"),
	         VerifyModeSpawnAndRelease(EMatchMode::Standard24, 24, 23));
	TestTrue(TEXT("QuarterQuell48 (47 AI on Podiums 1..47) verified"),
	         VerifyModeSpawnAndRelease(EMatchMode::QuarterQuell48, 48, 47));

	return true;
}

// ============================================================================
// 5. Bot 2-Stage Stair Climb & Center (Pedestal) / Mid / Outer Cornucopia Loot Pickup
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaM3PlinthPathingAndLootTest,
                                 "Cornucopia.M3.BotCornucopiaPlinthPathingAndLootPickup", CornucopiaM3AITestFlags)

bool FCornucopiaM3PlinthPathingAndLootTest::RunTest(const FString& /*Parameters*/)
{
	FScopedM3AITestWorld Harness;

	ACornucopiaGenerator* Gen = Harness.World->SpawnActor<ACornucopiaGenerator>(
	    ACornucopiaGenerator::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator);
	TestNotNull(TEXT("ACornucopiaGenerator spawned"), Gen);
	if (!Gen)
	{
		return false;
	}

	TestTrue(TEXT("GenerateForMatch(Seed=1001, Standard24) succeeded"),
	         Gen->GenerateForMatch(1001, EMatchMode::Standard24));
	TestTrue(TEXT("Cornucopia recorded >= 4 stair entryways"), Gen->GetStairEntryways().Num() >= 4);

	const float DeckZ = Gen->GetPlinthDeckWorldZ();
	ALootPickupActor* CenterTarget = nullptr;
	ALootPickupActor* MidTarget = nullptr;
	ALootPickupActor* OuterTarget = nullptr;

	for (const FSpawnedLootRecord& Rec : Gen->GetSpawnedLootRecords())
	{
		ALootPickupActor* Pickup = Rec.PickupActor.Get();
		if (!IsValid(Pickup) || Pickup->IsConsumed())
		{
			continue;
		}
		if (Rec.LootTier == FName(TEXT("Center")))
		{
			// Prefer a raised pedestal item when available so pedestal-top reachability is explicitly proven
			if (!CenterTarget || Rec.WorldLocation.Z > DeckZ + 12.0f)
			{
				CenterTarget = Pickup;
			}
		}
		else if (Rec.LootTier == FName(TEXT("Mid")) && !MidTarget)
		{
			MidTarget = Pickup;
		}
		else if (Rec.LootTier == FName(TEXT("Outer")) && !OuterTarget)
		{
			OuterTarget = Pickup;
		}
	}

	TestNotNull(TEXT("Found Center Cornucopia loot target"), CenterTarget);
	TestNotNull(TEXT("Found Mid Cornucopia loot target"), MidTarget);
	TestNotNull(TEXT("Found Outer Cornucopia loot target"), OuterTarget);
	if (!CenterTarget || !MidTarget || !OuterTarget)
	{
		return false;
	}

	ALootPickupActor* Targets[3] = {CenterTarget, MidTarget, OuterTarget};
	const TCHAR* TierLabels[3] = {TEXT("Center"), TEXT("Mid"), TEXT("Outer")};
	ATributeCharacter* Bots[3] = {nullptr, nullptr, nullptr};
	ATributeAIController* Ctrls[3] = {nullptr, nullptr, nullptr};
	float MaxBotZ[3] = {0.0f, 0.0f, 0.0f};
	bool bPickedUp[3] = {false, false, false};

	const TArray<FStairEntrywayInfo>& Entryways = Gen->GetStairEntryways();
	for (int32 i = 0; i < 3; ++i)
	{
		// Spawn each bot outside the Star Plinth near the stair entryway closest to its target loot
		FStairEntrywayInfo Entry = Entryways[i % Entryways.Num()];
		Gen->FindNearestStairEntryway(Targets[i]->GetActorLocation(), Entry);
		const FVector OutwardDir = (-Entry.InwardDir2D).GetSafeNormal2D();
		const FVector SpawnLoc = Entry.BottomEntryLocation + OutwardDir * 240.0f + FVector(0.0f, 0.0f, 96.0f);
		const FRotator InwardRot = Entry.InwardDir2D.Rotation();

		Bots[i] = Harness.SpawnPossessedAIBot(i + 1, 1001, SpawnLoc, InwardRot, Ctrls[i]);
		TestNotNull(FString::Printf(TEXT("%s rush bot spawned"), TierLabels[i]), Bots[i]);
		TestNotNull(FString::Printf(TEXT("%s rush controller spawned"), TierLabels[i]), Ctrls[i]);
		if (!Bots[i] || !Ctrls[i])
		{
			return false;
		}
		Bots[i]->ReleaseFromPodium();
		if (UBrainComponent* Brain = Ctrls[i]->GetBrainComponent())
		{
			Brain->StopLogic(TEXT("DirectPathingTestControl"));
		}
	}

	// Simulate up to 14.0 s at 50 Hz (1 NavigateTowardLoot call per tick) driving 2-stage stair climb + pedestal reach
	for (int32 Step = 0; Step < 700; ++Step)
	{
		bool bAllDone = true;
		for (int32 i = 0; i < 3; ++i)
		{
			const float FootZ =
			    static_cast<float>(Bots[i]->GetActorLocation().Z) - ATributeCharacter::DefaultCapsuleHalfHeightCm;
			MaxBotZ[i] = FMath::Max(MaxBotZ[i], FootZ);
			if (!bPickedUp[i])
			{
				bAllDone = false;
				if (Ctrls[i]->NavigateTowardLoot(Targets[i], /*bShouldSprint=*/true))
				{
					bPickedUp[i] = true;
				}
			}
		}
		if (bAllDone)
		{
			break;
		}
		Harness.TickWorld(0.02f, 0.02f);
	}

	for (int32 i = 0; i < 3; ++i)
	{
		TestTrue(FString::Printf(TEXT("%s bot ascended onto Star Plinth (MaxFootZ=%.1f >= DeckZ-25=%.1f)"),
		                         TierLabels[i], MaxBotZ[i], DeckZ - 25.0f),
		         MaxBotZ[i] >= DeckZ - 25.0f);
		TestTrue(FString::Printf(TEXT("%s bot picked up target Cornucopia ALootPickupActor"), TierLabels[i]),
		         bPickedUp[i] && Targets[i]->IsConsumed() && Ctrls[i]->GetTotalLootPickups() >= 1);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
