#include "AI/AISignificanceSubsystem.h"
#include "AI/TributeAIController.h"
#include "AI/TributeTrustSubsystem.h"
#include "AIController.h"
#include "Arena/ArenaGeneratorSubsystem.h"
#include "Arena/ArenaHazardZoneActor.h"
#include "Arena/ArenaWaypointGraph.h"
#include "Arena/PodiumActor.h"
#include "BrainComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Character/InventoryComponent.h"
#include "Character/TributeCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/CornucopiaGameMode.h"
#include "Core/CornucopiaGameState.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaModule.h"
#include "Core/CornucopiaRNGSubsystem.h"
#include "Core/CornucopiaTelemetrySubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GAS/TributeAttributeSet.h"
#include "GAS/TributeTokenComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationInvokerComponent.h"
#include "NavigationSystem.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

DECLARE_CYCLE_STAT(TEXT("AISignificance Tick"), STAT_CornucopiaAISignificanceTick, STATGROUP_Game);

namespace
{
const TCHAR* AISignificanceTierToString(EAISignificanceTier Tier)
{
	switch (Tier)
	{
	case EAISignificanceTier::Tier0_Full60Hz:
		return TEXT("Tier0_60Hz");
	case EAISignificanceTier::Tier1_Throttled10Hz:
		return TEXT("Tier1_10Hz");
	case EAISignificanceTier::Tier2_AbstractedOffscreen:
	default:
		return TEXT("Tier2_Offscreen");
	}
}
} // namespace

void UAISignificanceSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	TrackedBots.Reset();
	PendingAftermathLootQueue.Reset();
	CachedStats = FAISignificanceStats{};
	Tier2SliceCursor = 0;
	Tier2BotStepBudget = 0.0f;
	Tier2SimAccumulator = 0.0f;
	bAIRNGInitialized = false;
	bExecutingOffscreenStrike = false;
	SeededMatchSeed = INDEX_NONE;
	bHasViewerLocationOverride = false;
}

void UAISignificanceSubsystem::Deinitialize()
{
	TrackedBots.Reset();
	PendingAftermathLootQueue.Reset();
	Super::Deinitialize();
}

TStatId UAISignificanceSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UAISignificanceSubsystem, STATGROUP_Tickables);
}

void UAISignificanceSubsystem::InitializeAIRNG(int32 MatchSeed)
{
	SeededMatchSeed = MatchSeed;
	const int32 DerivedAISeed = UCornucopiaRNGSubsystem::DeriveChannelSeed(MatchSeed, ECornucopiaRNGChannel::AI);
	OffscreenAIRng.Initialize(DerivedAISeed);
	bAIRNGInitialized = true;
}

void UAISignificanceSubsystem::EnsureAIRNGInitialized()
{
	int32 TargetSeed = 1001;
	if (const UWorld* World = GetWorld())
	{
		if (const UGameInstance* GI = World->GetGameInstance())
		{
			if (const UCornucopiaRNGSubsystem* RNG = GI->GetSubsystem<UCornucopiaRNGSubsystem>())
			{
				TargetSeed = RNG->GetMatchSeed();
			}
		}
		else if (const ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
		{
			TargetSeed = GS->GetMatchSeed();
		}
	}

	if (!bAIRNGInitialized || SeededMatchSeed != TargetSeed)
	{
		InitializeAIRNG(TargetSeed);
	}
}

void UAISignificanceSubsystem::SetViewerLocationOverride(const FVector& OverrideLocation)
{
	bHasViewerLocationOverride = true;
	ViewerLocationOverride = OverrideLocation;
}

void UAISignificanceSubsystem::ClearViewerLocationOverride()
{
	bHasViewerLocationOverride = false;
}

FVector UAISignificanceSubsystem::ResolveActiveViewerLocation() const
{
	if (bHasViewerLocationOverride)
	{
		return ViewerLocationOverride;
	}

	const UWorld* World = GetWorld();
	if (!World)
	{
		return FVector::ZeroVector;
	}

	if (const APlayerController* PC = World->GetFirstPlayerController())
	{
		if (const APlayerCameraManager* CamMgr = PC->PlayerCameraManager)
		{
			return CamMgr->GetCameraLocation();
		}
		if (const APawn* Pawn = PC->GetPawn())
		{
			return Pawn->GetActorLocation();
		}
		return PC->GetFocalLocation();
	}

	return FVector::ZeroVector;
}

void UAISignificanceSubsystem::RegisterAITribute(ATributeCharacter* Tribute)
{
	if (!IsValid(Tribute) || Tribute->IsPlayerControlled() || Tribute->IsTrainingDummy())
	{
		return;
	}

	for (FAISignificanceRecord& Existing : TrackedBots)
	{
		if (Existing.Tribute.Get() == Tribute)
		{
			Existing.TributeId = Tribute->GetTributeId();
			return;
		}
	}

	Tribute->SetIsAISimulatedTribute(true);

	FAISignificanceRecord NewRec;
	NewRec.Tribute = Tribute;
	NewRec.TributeId = Tribute->GetTributeId();
	NewRec.CurrentTier = EAISignificanceTier::Tier0_Full60Hz;
	NewRec.bTierAppliedOnce = false;
	TrackedBots.Add(MoveTemp(NewRec));
	CachedStats.TotalRegisteredBots = TrackedBots.Num();
}

void UAISignificanceSubsystem::UnregisterAITribute(ATributeCharacter* Tribute)
{
	if (!Tribute)
	{
		return;
	}

	TrackedBots.RemoveAll([Tribute](const FAISignificanceRecord& Rec)
	                      { return !Rec.Tribute.IsValid() || Rec.Tribute.Get() == Tribute; });
	CachedStats.TotalRegisteredBots = TrackedBots.Num();
}

void UAISignificanceSubsystem::ClearAllTrackedBots(bool bDestroyActors)
{
	if (bDestroyActors)
	{
		TArray<ATributeCharacter*> ToDestroy;
		ToDestroy.Reserve(TrackedBots.Num());
		for (const FAISignificanceRecord& Rec : TrackedBots)
		{
			if (ATributeCharacter* Bot = Rec.Tribute.Get())
			{
				ToDestroy.Add(Bot);
			}
		}
		TrackedBots.Reset();
		for (ATributeCharacter* Bot : ToDestroy)
		{
			if (IsValid(Bot))
			{
				Bot->Destroy();
			}
		}
	}
	else
	{
		TrackedBots.Reset();
	}

	CachedStats = FAISignificanceStats{};
	PendingAftermathLootQueue.Reset();
	Tier2SliceCursor = 0;
	Tier2BotStepBudget = 0.0f;
	Tier2SimAccumulator = 0.0f;
	bExecutingOffscreenStrike = false;
}

void UAISignificanceSubsystem::Tick(float DeltaTime)
{
	SCOPE_CYCLE_COUNTER(STAT_CornucopiaAISignificanceTick);
	TRACE_CPUPROFILER_EVENT_SCOPE(Cornucopia_AISignificance_Tick);

	if (TrackedBots.IsEmpty())
	{
		return;
	}

	if (const UWorld* World = GetWorld())
	{
		if (const ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
		{
			if (GS->GetMatchMode() == EMatchMode::ShowcaseTest)
			{
				return;
			}
		}
	}

	const FVector ViewerLoc = ResolveActiveViewerLocation();
	UpdateTiers(ViewerLoc, DeltaTime);
}

void UAISignificanceSubsystem::UpdateTiers(const FVector& ViewerLocation, float DeltaTime)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(Cornucopia_AISignificance_UpdateTiers);
	const double StartSec = FPlatformTime::Seconds();
	EnsureAIRNGInitialized();

	// Prune invalid weak pointers cleanly
	TrackedBots.RemoveAll([](const FAISignificanceRecord& Rec) { return !Rec.Tribute.IsValid(); });

	CachedStats.LastViewerLocation = ViewerLocation;
	CachedStats.TotalRegisteredBots = TrackedBots.Num();

	TArray<int32> LivingIndices;
	LivingIndices.Reserve(TrackedBots.Num());

	for (int32 i = 0; i < TrackedBots.Num(); ++i)
	{
		FAISignificanceRecord& Rec = TrackedBots[i];
		ATributeCharacter* Bot = Rec.Tribute.Get();
		if (!IsValid(Bot) || Bot->IsPlayerControlled())
		{
			continue;
		}

		Rec.TributeId = Bot->GetTributeId();
		Rec.DistanceToViewerCm = static_cast<float>(FVector::Dist2D(ViewerLocation, Bot->GetActorLocation()));

		if (UTributeAbilitySystemComponent* BotASC = Bot->GetTributeAbilitySystemComponent())
		{
			if (BotASC->IsPendingVitalsDecayStart())
			{
				BotASC->TickPendingVitalsDecayStart();
			}
		}

		if (Bot->IsDead())
		{
			continue;
		}

		LivingIndices.Add(i);
	}

	// Sort deterministically by 2D distance ascending, tie-breaking by TributeId ascending
	LivingIndices.Sort(
	    [this](int32 IdxA, int32 IdxB)
	    {
		    const FAISignificanceRecord& A = TrackedBots[IdxA];
		    const FAISignificanceRecord& B = TrackedBots[IdxB];
		    if (!FMath::IsNearlyEqual(A.DistanceToViewerCm, B.DistanceToViewerCm, 1.0f))
		    {
			    return A.DistanceToViewerCm < B.DistanceToViewerCm;
		    }
		    return A.TributeId < B.TributeId;
	    });

	int32 Tier0Assigned = 0;
	int32 Tier1Assigned = 0;
	int32 Tier2Assigned = 0;

	for (const int32 RecIdx : LivingIndices)
	{
		FAISignificanceRecord& Rec = TrackedBots[RecIdx];
		const EAISignificanceTier PrevTier = Rec.CurrentTier;
		const float DistCm = Rec.DistanceToViewerCm;

		// Boundary Hysteresis:
		//  - Tier 2 -> Tier 1/0 promotion requires Dist <= 150 m (Tier1PromoteDistanceCm)
		//  - Tier 1 -> Tier 2 demotion waits until Dist >= 175 m (Tier1DemoteDistanceCm)
		const bool bWithinPromoteDist = (DistCm <= Tier1PromoteDistanceCm);
		const bool bWithinHysteresisHold = Rec.bTierAppliedOnce &&
		                                   (PrevTier != EAISignificanceTier::Tier2_AbstractedOffscreen) &&
		                                   (DistCm < Tier1DemoteDistanceCm);

		EAISignificanceTier DesiredTier = EAISignificanceTier::Tier2_AbstractedOffscreen;
		if (bWithinPromoteDist && Tier0Assigned < MaxTier0Bots)
		{
			DesiredTier = EAISignificanceTier::Tier0_Full60Hz;
			++Tier0Assigned;
		}
		else if ((bWithinPromoteDist || bWithinHysteresisHold) && Tier1Assigned < MaxTier1Bots)
		{
			DesiredTier = EAISignificanceTier::Tier1_Throttled10Hz;
			++Tier1Assigned;
		}
		else
		{
			DesiredTier = EAISignificanceTier::Tier2_AbstractedOffscreen;
			++Tier2Assigned;
		}

		const bool bChanged = (!Rec.bTierAppliedOnce) || (DesiredTier != PrevTier);
		if (bChanged)
		{
			ApplyTierToTribute(Rec, DesiredTier, /*bForceApply=*/!Rec.bTierAppliedOnce);
		}
	}

	CachedStats.LivingBots = LivingIndices.Num();
	CachedStats.Tier0Count = Tier0Assigned;
	CachedStats.Tier1Count = Tier1Assigned;
	CachedStats.Tier2Count = Tier2Assigned;
	CachedStats.LastUpdateTiersMs = static_cast<float>((FPlatformTime::Seconds() - StartSec) * 1000.0);

	// Advance abstracted Tier-2 offscreen simulation via round-robin time-slicing (5 bots/frame) and
	// rate-limited aftermath loot spawning (<= 1 actor/frame) to eliminate 0.50 s CPU bursts.
	if (DeltaTime > SMALL_NUMBER && (Tier2Assigned > 0 || !PendingAftermathLootQueue.IsEmpty()))
	{
		StepTier2OffscreenSlice(DeltaTime);
	}
	else if (Tier2Assigned == 0 && PendingAftermathLootQueue.IsEmpty())
	{
		CachedStats.LastTier2SimMs = 0.0f;
	}
}

void UAISignificanceSubsystem::ApplyTierToTribute(FAISignificanceRecord& Record, EAISignificanceTier NewTier,
                                                  bool bForceApply)
{
	ATributeCharacter* Bot = Record.Tribute.Get();
	if (!IsValid(Bot))
	{
		return;
	}

	const EAISignificanceTier OldTier = Record.CurrentTier;
	const bool bWasAppliedBefore = Record.bTierAppliedOnce;
	const bool bWakingFromTier2 = bWasAppliedBefore && (OldTier == EAISignificanceTier::Tier2_AbstractedOffscreen) &&
	                              (NewTier != EAISignificanceTier::Tier2_AbstractedOffscreen);

	if (bWakingFromTier2 && !Bot->IsDead())
	{
		float MeasuredGapCm = 0.0f;
		GroundSnapTributeToTerrain(Bot, MeasuredGapCm);
		++CachedStats.TotalWakeGroundSnaps;
		CachedStats.LastWakeGroundGapCm = MeasuredGapCm;
	}

	UCharacterMovementComponent* MoveComp = Bot->GetCharacterMovement();
	USkeletalMeshComponent* SkelMesh = Bot->GetMesh();
	UCapsuleComponent* Capsule = Bot->GetCapsuleComponent();
	UNavigationInvokerComponent* NavInvoker = Bot->GetNavigationInvoker();
	UTributeAbilitySystemComponent* TributeASC = Bot->GetTributeAbilitySystemComponent();
	AAIController* AICon = Cast<AAIController>(Bot->GetController());

	switch (NewTier)
	{
	case EAISignificanceTier::Tier0_Full60Hz:
		Bot->SetActorTickEnabled(true);
		Bot->SetActorTickInterval(Tier0TickIntervalSeconds);

		if (Capsule)
		{
			Capsule->SetGenerateOverlapEvents(true);
		}

		if (TributeASC)
		{
			TributeASC->SetComponentTickEnabled(true);
		}

		if (MoveComp)
		{
			MoveComp->SetComponentTickEnabled(true);
			MoveComp->SetComponentTickInterval(Tier0TickIntervalSeconds);
			MoveComp->bEnablePhysicsInteraction = true;
			MoveComp->GravityScale = ATributeCharacter::DefaultGravityScale;
			if (!Bot->IsDead() && !Bot->IsPodiumLocked() &&
			    (MoveComp->MovementMode == MOVE_None || MoveComp->MovementMode == MOVE_NavWalking))
			{
				MoveComp->SetMovementMode(MOVE_Walking);
			}
		}

		if (SkelMesh)
		{
			SkelMesh->bPauseAnims = false;
			SkelMesh->bNoSkeletonUpdate = false;
			SkelMesh->SetComponentTickEnabled(true);
			SkelMesh->SetComponentTickInterval(Tier0TickIntervalSeconds);
			SkelMesh->OverrideMinLOD(0);
			SkelMesh->SetForcedLOD(0); // Full LOD0 / auto detail
			SkelMesh->bEnableUpdateRateOptimizations = false;
			SkelMesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
			if (FAnimUpdateRateParameters* URO = SkelMesh->AnimUpdateRateParams)
			{
				URO->bShouldUseLodMap = false;
				URO->LODToFrameSkipMap.Reset();
				URO->bInterpolateSkippedFrames = false;
			}
		}

		if (NavInvoker)
		{
			NavInvoker->SetGenerationRadii(ATributeCharacter::NavInvokerGenerationRadiusCm,
			                               ATributeCharacter::NavInvokerRemovalRadiusCm);
			NavInvoker->Activate(false);
			NavInvoker->SetComponentTickEnabled(true);
		}

		if (AICon)
		{
			AICon->SetActorTickEnabled(true);
			AICon->SetActorTickInterval(Tier0TickIntervalSeconds);
			if (UPathFollowingComponent* PFComp = AICon->GetPathFollowingComponent())
			{
				PFComp->SetComponentTickEnabled(true);
				PFComp->SetComponentTickInterval(Tier0TickIntervalSeconds);
			}
			if (UBrainComponent* Brain = AICon->GetBrainComponent())
			{
				Brain->SetComponentTickEnabled(true);
				Brain->SetComponentTickInterval(Tier0TickIntervalSeconds);
				Brain->ResumeLogic(TEXT("Tier0_Full60Hz"));
			}
		}
		break;

	case EAISignificanceTier::Tier1_Throttled10Hz:
		Bot->SetActorTickEnabled(true);
		Bot->SetActorTickInterval(Tier1TickIntervalSeconds);

		if (Capsule)
		{
			Capsule->SetGenerateOverlapEvents(true);
		}

		if (TributeASC)
		{
			TributeASC->SetComponentTickEnabled(true);
		}

		if (MoveComp)
		{
			MoveComp->SetComponentTickEnabled(true);
			MoveComp->SetComponentTickInterval(Tier1TickIntervalSeconds);
			MoveComp->bEnablePhysicsInteraction = false;
			MoveComp->GravityScale = ATributeCharacter::DefaultGravityScale;
			if (!Bot->IsDead() && !Bot->IsPodiumLocked())
			{
				// Prefer lightweight MOVE_NavWalking when a RecastNavMesh is built; otherwise clean MOVE_Walking at 10
				// Hz
				bool bHasNavData = false;
				if (const UWorld* World = GetWorld())
				{
					if (const UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
					{
						bHasNavData = (NavSys->GetDefaultNavDataInstance() != nullptr);
					}
				}
				if (MoveComp->MovementMode == MOVE_None || MoveComp->MovementMode == MOVE_Walking)
				{
					MoveComp->SetMovementMode(bHasNavData ? MOVE_NavWalking : MOVE_Walking);
				}
			}
		}

		if (SkelMesh)
		{
			SkelMesh->bPauseAnims = false;
			SkelMesh->bNoSkeletonUpdate = false;
			SkelMesh->SetComponentTickEnabled(true);
			SkelMesh->SetComponentTickInterval(Tier1TickIntervalSeconds);
			SkelMesh->OverrideMinLOD(1); // Enforce AnimLOD1 floor regardless of screen size
			SkelMesh->SetForcedLOD(2);   // AnimLOD1 (1-based ForcedLOD: 0=Auto, 1=LOD0, 2=LOD1; UE clamps to NumLODs)
			SkelMesh->bEnableUpdateRateOptimizations = true;
			SkelMesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
			if (FAnimUpdateRateParameters* URO = SkelMesh->AnimUpdateRateParams)
			{
				URO->bShouldUseLodMap = true;
				URO->LODToFrameSkipMap.Reset();
				URO->LODToFrameSkipMap.Add(0, 2); // Eval every 3rd frame even on single-LOD fallback meshes
				URO->LODToFrameSkipMap.Add(1, 3); // Eval every 4th frame at AnimLOD1
				URO->LODToFrameSkipMap.Add(2, 4);
				URO->LODToFrameSkipMap.Add(3, 5);
				URO->bInterpolateSkippedFrames = true;
				URO->MaxEvalRateForInterpolation = 4;
				URO->BaseNonRenderedUpdateRate = 8;
				const int32 BucketCount = static_cast<int32>(EUpdateRateShiftBucket::ShiftBucketMax);
				if (BucketCount > 0)
				{
					URO->ShiftBucket = static_cast<EUpdateRateShiftBucket>(FMath::Abs(Record.TributeId) % BucketCount);
				}
			}
		}

		if (NavInvoker)
		{
			NavInvoker->SetGenerationRadii(ATributeCharacter::NavInvokerGenerationRadiusCm,
			                               ATributeCharacter::NavInvokerRemovalRadiusCm);
			NavInvoker->Activate(false);
			NavInvoker->SetComponentTickEnabled(true);
		}

		if (AICon)
		{
			AICon->SetActorTickEnabled(true);
			AICon->SetActorTickInterval(Tier1TickIntervalSeconds);
			if (UPathFollowingComponent* PFComp = AICon->GetPathFollowingComponent())
			{
				PFComp->SetComponentTickEnabled(true);
				PFComp->SetComponentTickInterval(Tier1TickIntervalSeconds);
			}
			if (UBrainComponent* Brain = AICon->GetBrainComponent())
			{
				Brain->SetComponentTickEnabled(true);
				Brain->SetComponentTickInterval(Tier1TickIntervalSeconds);
				Brain->ResumeLogic(TEXT("Tier1_Throttled10Hz"));
			}
		}
		break;

	case EAISignificanceTier::Tier2_AbstractedOffscreen:
	default:
		// Disable heavy movement/animation/AI/NavInvoker/overlap ticks while keeping ATributeCharacter,
		// UTributeAbilitySystemComponent, UTributeTokenComponent, and UInventoryComponent alive in memory.
		if (MoveComp)
		{
			MoveComp->StopMovementImmediately();
			MoveComp->SetMovementMode(MOVE_None);
			MoveComp->SetComponentTickEnabled(false);
		}

		if (Capsule)
		{
			Capsule->SetGenerateOverlapEvents(false);
		}

		if (TributeASC)
		{
			// Periodic GE_VitalsDecay runs via FTimerManager, so ASC component tick is unnecessary offscreen.
			TributeASC->SetComponentTickEnabled(false);
		}

		if (SkelMesh)
		{
			SkelMesh->bPauseAnims = true;
			SkelMesh->bNoSkeletonUpdate = true;
			SkelMesh->SetGenerateOverlapEvents(false);
			SkelMesh->SetComponentTickEnabled(false);
			SkelMesh->OverrideMinLOD(1);
			SkelMesh->SetForcedLOD(2);
			SkelMesh->bEnableUpdateRateOptimizations = true;
			SkelMesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
		}

		if (NavInvoker)
		{
			NavInvoker->Deactivate();
			NavInvoker->SetComponentTickEnabled(false);
		}

		if (AICon)
		{
			AICon->StopMovement();
			AICon->SetActorTickEnabled(false);
			if (UPathFollowingComponent* PFComp = AICon->GetPathFollowingComponent())
			{
				PFComp->SetComponentTickEnabled(false);
			}
			if (UBrainComponent* Brain = AICon->GetBrainComponent())
			{
				Brain->PauseLogic(TEXT("Tier2_AbstractedOffscreen"));
				Brain->SetComponentTickEnabled(false);
			}
		}

		Bot->SetActorTickEnabled(false);
		break;
	}

	Record.CurrentTier = NewTier;
	Record.bTierAppliedOnce = true;
	Bot->SetAISignificanceTier(NewTier);

	if (ATributeAIController* TributeAICon = Cast<ATributeAIController>(AICon))
	{
		TributeAICon->OnSignificanceTierChanged(OldTier, NewTier);
	}

	if (bWasAppliedBefore && OldTier != NewTier)
	{
		++CachedStats.TotalHysteresisTransitions;
		OnTributeTierChanged.Broadcast(Bot, OldTier, NewTier);
		UE_LOG(LogCornucopia, Verbose,
		       TEXT("UAISignificanceSubsystem: Tribute[%d] %s -> %s (Dist=%.1f m, WakeGroundSnap=%s)"),
		       Record.TributeId, AISignificanceTierToString(OldTier), AISignificanceTierToString(NewTier),
		       Record.DistanceToViewerCm * 0.01f, bWakingFromTier2 ? TEXT("YES") : TEXT("NO"));
	}
	else if (bForceApply)
	{
		UE_LOG(LogCornucopia, Verbose, TEXT("UAISignificanceSubsystem: Tribute[%d] initialized at %s (Dist=%.1f m)"),
		       Record.TributeId, AISignificanceTierToString(NewTier), Record.DistanceToViewerCm * 0.01f);
	}
}

bool UAISignificanceSubsystem::GroundSnapTributeToTerrain(ATributeCharacter* Tribute, float& OutMeasuredGapCm) const
{
	OutMeasuredGapCm = 0.0f;
	if (!IsValid(Tribute))
	{
		return false;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	const FVector CurrentLoc = Tribute->GetActorLocation();
	const UCapsuleComponent* Capsule = Tribute->GetCapsuleComponent();
	const float HalfHeight =
	    Capsule ? Capsule->GetScaledCapsuleHalfHeight() : ATributeCharacter::DefaultCapsuleHalfHeightCm;

	float FallbackSurfaceZ = static_cast<float>(CurrentLoc.Z) - HalfHeight;
	if (const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
	{
		if (!ArenaGen->GetTerrainChunks().IsEmpty())
		{
			FallbackSurfaceZ =
			    ArenaGen->SampleHeightAtWorldXY(static_cast<float>(CurrentLoc.X), static_cast<float>(CurrentLoc.Y));
		}
	}

	FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(CornucopiaTier2WakeGroundSnap), /*bTraceComplex=*/true);
	TraceParams.AddIgnoredActor(Tribute);
	TraceParams.bReturnPhysicalMaterial = false;

	const FVector TraceStart(CurrentLoc.X, CurrentLoc.Y, FallbackSurfaceZ + 4000.0f);
	const FVector TraceEnd(CurrentLoc.X, CurrentLoc.Y, FallbackSurfaceZ - 4000.0f);

	FHitResult GroundHit;
	bool bHitWorldStatic = false;
	float SurfaceZ = FallbackSurfaceZ;
	if (World->LineTraceSingleByChannel(GroundHit, TraceStart, TraceEnd, ECC_WorldStatic, TraceParams) &&
	    !GroundHit.bStartPenetrating)
	{
		SurfaceZ = static_cast<float>(GroundHit.ImpactPoint.Z);
		bHitWorldStatic = true;
	}

	const FVector SnappedLoc(CurrentLoc.X, CurrentLoc.Y, SurfaceZ + HalfHeight + WakeGroundClearanceCm);
	Tribute->SetActorLocation(SnappedLoc, /*bSweep=*/false, nullptr, ETeleportType::TeleportPhysics);

	// Verify post-snap capsule bottom clearance above SurfaceZ
	const float CapsuleBottomZ = static_cast<float>(Tribute->GetActorLocation().Z) - HalfHeight;
	OutMeasuredGapCm = FMath::Abs(CapsuleBottomZ - SurfaceZ);
	return bHitWorldStatic;
}

float UAISignificanceSubsystem::ResolveCurrentSafeZoneRadiusCm() const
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

	// Mirror §2.3 collapse curve radii by active zone phase so Tier-2 bots converge inward naturally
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

FVector UAISignificanceSubsystem::ResolveCurrentSafeZoneCenter() const
{
	if (const AArenaHazardZoneActor* Zone = AArenaHazardZoneActor::FindActiveHazardZone(GetWorld()))
	{
		return Zone->GetCurrentSafeCenter();
	}
	return FVector::ZeroVector;
}

int32 UAISignificanceSubsystem::PickDeterministicWaypointGoal(const UArenaWaypointGraph* WaypointGraph,
                                                              int32 CurrentNodeIdx, const FVector& SafeZoneCenter,
                                                              float SafeZoneRadiusCm)
{
	if (!WaypointGraph || !WaypointGraph->IsValidated())
	{
		return INDEX_NONE;
	}

	const TArray<FArenaWaypointNode>& Nodes = WaypointGraph->GetNodes();
	if (Nodes.IsEmpty())
	{
		return INDEX_NONE;
	}

	TArray<int32> Candidates;
	Candidates.Reserve(128);

	const float SafeZoneSq = SafeZoneRadiusCm * SafeZoneRadiusCm;
	for (const FArenaWaypointNode& Node : Nodes)
	{
		if (!Node.bReachableFromCenter || Node.NodeIndex == CurrentNodeIdx)
		{
			continue;
		}

		const float DistSqFromCenter = static_cast<float>(FVector::DistSquared2D(Node.WorldLocation, SafeZoneCenter));
		if (DistSqFromCenter <= SafeZoneSq)
		{
			Candidates.Add(Node.NodeIndex);
		}
	}

	if (Candidates.IsEmpty())
	{
		// Fallback to any reachable node nearest live safe zone center
		return WaypointGraph->FindNearestReachableNode(SafeZoneCenter);
	}

	const int32 PickIdx = OffscreenAIRng.RandRange(0, Candidates.Num() - 1);
	return Candidates[PickIdx];
}

void UAISignificanceSubsystem::ForceStepTier2OffscreenSim(float StepSeconds)
{
	EnsureAIRNGInitialized();
	StepTier2OffscreenSimulation(FMath::Max(0.05f, StepSeconds));
	DrainPendingAftermathLootQueue(MAX_int32);
}

void UAISignificanceSubsystem::StepTier2OffscreenSlice(float DeltaTime)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(Cornucopia_AISignificance_Tier2Slice);
	const double StartSec = FPlatformTime::Seconds();

	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const float ClampedDt = FMath::Min(DeltaTime, 0.25f);

	// 1. Drain at most <= 1 queued offscreen aftermath loot actor per frame
	DrainPendingAftermathLootQueue(MaxAftermathLootSpawnsPerFrame);

	// 2. Collect all living, unlocked Tier-2 bots in deterministic TributeId order & accumulate elapsed time
	TArray<int32> Tier2Indices;
	Tier2Indices.Reserve(TrackedBots.Num());
	for (int32 i = 0; i < TrackedBots.Num(); ++i)
	{
		FAISignificanceRecord& Rec = TrackedBots[i];
		const ATributeCharacter* Bot = Rec.Tribute.Get();
		if (!IsValid(Bot) || Bot->IsDead() || Bot->IsPodiumLocked())
		{
			continue;
		}
		if (Rec.CurrentTier == EAISignificanceTier::Tier2_AbstractedOffscreen)
		{
			Rec.PendingTier2SimTime = FMath::Min(Rec.PendingTier2SimTime + ClampedDt, 1.0f);
			Tier2Indices.Add(i);
		}
	}

	if (Tier2Indices.IsEmpty())
	{
		CachedStats.LastTier2SimMs = static_cast<float>((FPlatformTime::Seconds() - StartSec) * 1000.0);
		return;
	}

	Tier2Indices.Sort([this](int32 A, int32 B) { return TrackedBots[A].TributeId < TrackedBots[B].TributeId; });

	// 3. Fractional 2 Hz budget: distributes all living Tier-2 bots evenly across the 0.50 s period
	//    (e.g. 30 bots at 60 FPS -> ~1 bot/frame, capped <= Tier2BotsPerSlice) so per-bot cadence stays 2 Hz
	//    while eliminating 0.50 s burst spikes.
	const int32 NumTier2 = Tier2Indices.Num();
	Tier2BotStepBudget += static_cast<float>(NumTier2) * (ClampedDt / Tier2SimStepSeconds);
	const int32 DesiredSteps = FMath::FloorToInt(Tier2BotStepBudget);
	const int32 SliceCount = FMath::Clamp(DesiredSteps, 0, FMath::Min(Tier2BotsPerSlice, NumTier2));
	if (SliceCount <= 0)
	{
		CachedStats.LastTier2SimMs = static_cast<float>((FPlatformTime::Seconds() - StartSec) * 1000.0);
		return;
	}
	Tier2BotStepBudget =
	    FMath::Clamp(Tier2BotStepBudget - static_cast<float>(SliceCount), 0.0f, static_cast<float>(Tier2BotsPerSlice));

	const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>();
	const UArenaWaypointGraph* WaypointGraph = ArenaGen ? ArenaGen->GetWaypointGraph() : nullptr;
	const float SafeZoneRadiusCm = ResolveCurrentSafeZoneRadiusCm();

	if (Tier2SliceCursor >= NumTier2 || Tier2SliceCursor < 0)
	{
		Tier2SliceCursor = 0;
	}

	TArray<int32> SlicedIndices;
	SlicedIndices.Reserve(SliceCount);

	for (int32 s = 0; s < SliceCount; ++s)
	{
		const int32 Idx = Tier2Indices[(Tier2SliceCursor + s) % NumTier2];
		FAISignificanceRecord& Rec = TrackedBots[Idx];
		const float BotStepSec = FMath::Max(Rec.PendingTier2SimTime, ClampedDt);
		Rec.PendingTier2SimTime = 0.0f;

		if (Rec.OffscreenCombatCooldown > 0.0f)
		{
			Rec.OffscreenCombatCooldown = FMath::Max(0.0f, Rec.OffscreenCombatCooldown - BotStepSec);
		}

		StepTier2BotGraphMovement(Rec, WaypointGraph, SafeZoneRadiusCm, BotStepSec);
		SlicedIndices.Add(Idx);
	}

	Tier2SliceCursor = (Tier2SliceCursor + SliceCount) % NumTier2;

	// 4. Resolve deterministic Tier-2 offscreen combat for this frame's slice (capped <= MaxTier2EncountersPerFrame)
	ResolveTier2OffscreenCombatForSubset(SlicedIndices, Tier2Indices, MaxTier2EncountersPerFrame);

	CachedStats.LastTier2SimMs = static_cast<float>((FPlatformTime::Seconds() - StartSec) * 1000.0);
}

void UAISignificanceSubsystem::StepTier2OffscreenSimulation(float StepSeconds)
{
	const double StartSec = FPlatformTime::Seconds();

	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>();
	const UArenaWaypointGraph* WaypointGraph = ArenaGen ? ArenaGen->GetWaypointGraph() : nullptr;
	const float SafeZoneRadiusCm = ResolveCurrentSafeZoneRadiusCm();

	// Collect living Tier-2 indices in deterministic TributeId order
	TArray<int32> Tier2Indices;
	Tier2Indices.Reserve(TrackedBots.Num());
	for (int32 i = 0; i < TrackedBots.Num(); ++i)
	{
		FAISignificanceRecord& Rec = TrackedBots[i];
		const ATributeCharacter* Bot = Rec.Tribute.Get();
		if (!IsValid(Bot) || Bot->IsDead() || Bot->IsPodiumLocked())
		{
			continue;
		}
		if (Rec.CurrentTier == EAISignificanceTier::Tier2_AbstractedOffscreen)
		{
			Tier2Indices.Add(i);
		}
	}

	Tier2Indices.Sort([this](int32 A, int32 B) { return TrackedBots[A].TributeId < TrackedBots[B].TributeId; });

	// 1. Step deterministic UArenaWaypointGraph traversal for every living Tier-2 bot
	for (const int32 Idx : Tier2Indices)
	{
		FAISignificanceRecord& Rec = TrackedBots[Idx];
		if (Rec.OffscreenCombatCooldown > 0.0f)
		{
			Rec.OffscreenCombatCooldown = FMath::Max(0.0f, Rec.OffscreenCombatCooldown - StepSeconds);
		}
		StepTier2BotGraphMovement(Rec, WaypointGraph, SafeZoneRadiusCm, StepSeconds);
	}

	// 2. Resolve deterministic Tier-2 vs. Tier-2 encounters routed through GAS combat damage
	ResolveTier2OffscreenCombat(StepSeconds);

	CachedStats.LastTier2SimMs = static_cast<float>((FPlatformTime::Seconds() - StartSec) * 1000.0);
}

void UAISignificanceSubsystem::StepTier2BotGraphMovement(FAISignificanceRecord& Record,
                                                         const UArenaWaypointGraph* WaypointGraph,
                                                         float SafeZoneRadiusCm, float StepSeconds)
{
	ATributeCharacter* Bot = Record.Tribute.Get();
	if (!IsValid(Bot) || Bot->IsDead() || Bot->IsPodiumLocked())
	{
		return;
	}

	const FVector CurrentLoc = Bot->GetActorLocation();
	const UCapsuleComponent* Capsule = Bot->GetCapsuleComponent();
	const float HalfHeight =
	    Capsule ? Capsule->GetScaledCapsuleHalfHeight() : ATributeCharacter::DefaultCapsuleHalfHeightCm;

	// Scale offscreen travel speed by GAS Encumbrance ratio (§2.1: -15% >75%, -35% at 100%)
	const float EncRatio = Bot->GetEncumbranceRatio();
	const float EncMult = (EncRatio >= 1.0f) ? 0.65f : ((EncRatio > 0.75f) ? 0.85f : 1.0f);
	const float StepDistanceCm = Tier2TravelSpeedCmPerSec * EncMult * StepSeconds;

	const UWorld* World = GetWorld();
	const UArenaGeneratorSubsystem* ArenaGen = World ? World->GetSubsystem<UArenaGeneratorSubsystem>() : nullptr;

	if (WaypointGraph && WaypointGraph->IsValidated())
	{
		// Re-plan path if empty, completed, or current goal now lies outside the shrinking safe zone
		const FVector SafeCenter = ResolveCurrentSafeZoneCenter();
		bool bNeedsNewGoal =
		    Record.PlannedWaypoints.IsEmpty() || !Record.PlannedWaypoints.IsValidIndex(Record.CurrentPathStepIndex);
		if (!bNeedsNewGoal && WaypointGraph->GetNodes().IsValidIndex(Record.GoalWaypointNodeIndex))
		{
			const FVector& GoalLoc = WaypointGraph->GetNodes()[Record.GoalWaypointNodeIndex].WorldLocation;
			if (FVector::Dist2D(GoalLoc, SafeCenter) > SafeZoneRadiusCm * 1.05f)
			{
				bNeedsNewGoal = true;
			}
		}

		if (bNeedsNewGoal || Record.CurrentWaypointNodeIndex == INDEX_NONE)
		{
			const int32 NearestNode = WaypointGraph->FindNearestReachableNode(CurrentLoc);
			if (NearestNode != INDEX_NONE)
			{
				Record.CurrentWaypointNodeIndex = NearestNode;
			}
		}

		if (bNeedsNewGoal)
		{
			const int32 GoalIdx = PickDeterministicWaypointGoal(WaypointGraph, Record.CurrentWaypointNodeIndex,
			                                                    SafeCenter, SafeZoneRadiusCm);
			if (GoalIdx != INDEX_NONE && WaypointGraph->GetNodes().IsValidIndex(GoalIdx))
			{
				Record.GoalWaypointNodeIndex = GoalIdx;
				Record.PlannedWaypoints.Reset();
				Record.CurrentPathStepIndex = 0;

				const FVector GoalWorld = WaypointGraph->GetNodes()[GoalIdx].WorldLocation;
				if (WaypointGraph->FindPath(CurrentLoc, GoalWorld, Record.PlannedWaypoints))
				{
					// Skip index 0 if we are already standing on it
					if (Record.PlannedWaypoints.Num() > 1 &&
					    FVector::Dist2D(CurrentLoc, Record.PlannedWaypoints[0]) < 400.0f)
					{
						Record.CurrentPathStepIndex = 1;
					}
				}
			}
		}

		if (Record.PlannedWaypoints.IsValidIndex(Record.CurrentPathStepIndex))
		{
			FVector NewLoc = CurrentLoc;
			float RemainingStep = StepDistanceCm;
			FVector TravelDir2D = Bot->GetActorForwardVector().GetSafeNormal2D();

			while (RemainingStep > 1.0f && Record.PlannedWaypoints.IsValidIndex(Record.CurrentPathStepIndex))
			{
				const FVector WaypointPos = Record.PlannedWaypoints[Record.CurrentPathStepIndex];
				const FVector Delta2D(WaypointPos.X - NewLoc.X, WaypointPos.Y - NewLoc.Y, 0.0f);
				const float DistToWp = static_cast<float>(Delta2D.Size());

				if (DistToWp <= RemainingStep)
				{
					NewLoc.X = WaypointPos.X;
					NewLoc.Y = WaypointPos.Y;
					NewLoc.Z = WaypointPos.Z + HalfHeight + WakeGroundClearanceCm;
					if (DistToWp > KINDA_SMALL_NUMBER)
					{
						TravelDir2D = Delta2D / DistToWp;
					}
					RemainingStep -= DistToWp;
					++Record.CurrentPathStepIndex;
				}
				else
				{
					TravelDir2D = Delta2D / DistToWp;
					NewLoc.X += TravelDir2D.X * RemainingStep;
					NewLoc.Y += TravelDir2D.Y * RemainingStep;
					const float SurfaceZ =
					    (ArenaGen && !ArenaGen->GetTerrainChunks().IsEmpty())
					        ? ArenaGen->SampleHeightAtWorldXY(static_cast<float>(NewLoc.X),
					                                          static_cast<float>(NewLoc.Y))
					        : static_cast<float>(FMath::Lerp(CurrentLoc.Z - HalfHeight, WaypointPos.Z,
					                                         FMath::Clamp(RemainingStep / DistToWp, 0.0f, 1.0f)));
					NewLoc.Z = SurfaceZ + HalfHeight + WakeGroundClearanceCm;
					RemainingStep = 0.0f;
				}
			}

			const FRotator TravelRot = TravelDir2D.IsNearlyZero() ? Bot->GetActorRotation() : TravelDir2D.Rotation();
			Bot->SetActorLocationAndRotation(NewLoc, FRotator(0.0f, TravelRot.Yaw, 0.0f), false, nullptr,
			                                 ETeleportType::TeleportPhysics);
			if (!Record.PlannedWaypoints.IsValidIndex(Record.CurrentPathStepIndex))
			{
				Record.CurrentWaypointNodeIndex = Record.GoalWaypointNodeIndex;
			}
			return;
		}
	}

	// Lightweight fallback when no cooked WaypointGraph is present (e.g., isolated headless test worlds):
	// deterministically step toward safe-zone interior so Tier-2 bots still patrol & converge.
	if (Record.PlannedWaypoints.IsEmpty() || !Record.PlannedWaypoints.IsValidIndex(Record.CurrentPathStepIndex))
	{
		const float RandAngle = OffscreenAIRng.FRandRange(0.0f, UE_TWO_PI);
		const float TargetR = OffscreenAIRng.FRandRange(
		    Tier1DemoteDistanceCm + 1500.0f, FMath::Max(Tier1DemoteDistanceCm + 3000.0f, SafeZoneRadiusCm * 0.85f));
		const FVector FallbackGoal(FMath::Cos(RandAngle) * TargetR, FMath::Sin(RandAngle) * TargetR, CurrentLoc.Z);
		Record.PlannedWaypoints.Reset();
		Record.PlannedWaypoints.Add(FallbackGoal);
		Record.CurrentPathStepIndex = 0;
	}

	const FVector Goal = Record.PlannedWaypoints[Record.CurrentPathStepIndex];
	const FVector Delta2D(Goal.X - CurrentLoc.X, Goal.Y - CurrentLoc.Y, 0.0f);
	const float Dist2D = static_cast<float>(Delta2D.Size());
	if (Dist2D <= StepDistanceCm)
	{
		Bot->SetActorLocation(FVector(Goal.X, Goal.Y, CurrentLoc.Z), false, nullptr, ETeleportType::TeleportPhysics);
		++Record.CurrentPathStepIndex;
	}
	else if (Dist2D > KINDA_SMALL_NUMBER)
	{
		const FVector Dir = Delta2D / Dist2D;
		const FVector NextLoc(CurrentLoc.X + Dir.X * StepDistanceCm, CurrentLoc.Y + Dir.Y * StepDistanceCm,
		                      CurrentLoc.Z);
		Bot->SetActorLocationAndRotation(NextLoc, FRotator(0.0f, Dir.Rotation().Yaw, 0.0f), false, nullptr,
		                                 ETeleportType::TeleportPhysics);
	}
}

float UAISignificanceSubsystem::ComputeOffscreenCombatRating(const ATributeCharacter* Tribute) const
{
	if (!IsValid(Tribute) || Tribute->IsDead())
	{
		return 0.0f;
	}

	// Base weapon DPS / threat rating from DT_Items
	float WeaponPower = 12.0f; // Unarmed baseline
	const ECornucopiaWeaponArchetype Arch = Tribute->GetEquippedWeaponArchetype();
	if (Arch != ECornucopiaWeaponArchetype::Unarmed)
	{
		const FItemDataRow& WpnRow = Tribute->GetEquippedWeaponRow();
		WeaponPower = FMath::Max(12.0f, WpnRow.BaseDamage + WpnRow.BleedApplyRate * 2.5f + WpnRow.PoiseDamage * 0.15f);
		if (Tribute->IsRangedWeaponEquipped())
		{
			const FName AmmoId = Tribute->GetRequiredAmmoId();
			if (Tribute->GetAmmoCount(AmmoId) > 0)
			{
				WeaponPower *= 1.15f;
			}
			else
			{
				WeaponPower = 12.0f; // Out of ammo -> improvised bash
			}
		}
	}

	// Vitals & condition scaling from UTributeAttributeSet
	float VitalsFactor = 1.0f;
	float TokenFactor = 1.0f;
	if (const UTributeAttributeSet* Attrs = Tribute->GetTributeAttributeSet())
	{
		const float HealthRatio =
		    FMath::Clamp(Attrs->GetHealth() / FMath::Max(1.0f, Attrs->GetMaxHealth()), 0.1f, 1.0f);
		const float StaminaRatio =
		    FMath::Clamp(Attrs->GetStamina() / FMath::Max(1.0f, Attrs->GetMaxStamina()), 0.25f, 1.0f);
		VitalsFactor = 0.55f + 0.30f * HealthRatio + 0.15f * StaminaRatio;
		if (Attrs->GetToxicity() > 20.0f)
		{
			VitalsFactor *= 0.88f;
		}
		if (Attrs->GetBleedRate() > 0.0f)
		{
			VitalsFactor *= 0.92f;
		}

		// Bounded Tribute Token edge (5%-15% passive GEs reflected cleanly in offscreen rolls)
		const float BleedResistEdge = 1.0f - Attrs->GetIncomingBleedRate(); // positive if < 1.0
		const float PoiseRegenEdge = Attrs->GetPoiseRegenRate() - 1.0f;     // positive if > 1.0
		const float SprintStamEdge = 1.0f - Attrs->GetSprintStaminaCost();  // positive if < 1.0
		const float BowStamEdge = 1.0f - Attrs->GetBowDrawStaminaCost();    // positive if < 1.0
		const float CombinedTokenEdge =
		    FMath::Clamp((BleedResistEdge + PoiseRegenEdge + SprintStamEdge + BowStamEdge) * 0.5f, -0.15f, 0.15f);
		TokenFactor = 1.0f + CombinedTokenEdge;
	}

	return WeaponPower * VitalsFactor * TokenFactor;
}

void UAISignificanceSubsystem::ResolveTier2OffscreenCombatForSubset(const TArray<int32>& SliceIndices,
                                                                    const TArray<int32>& AllTier2Indices,
                                                                    int32 MaxEncounters)
{
	if (SliceIndices.IsEmpty() || AllTier2Indices.Num() < 2 || MaxEncounters <= 0)
	{
		return;
	}

	TSet<int32> EngagedThisStep;
	const float EncounterRadiusSq = Tier2EncounterRadiusCm * Tier2EncounterRadiusCm;
	const UWorld* World = GetWorld();
	UTributeTrustSubsystem* TrustSub = World ? World->GetSubsystem<UTributeTrustSubsystem>() : nullptr;
	int32 EncountersResolved = 0;

	for (const int32 IdxA : SliceIndices)
	{
		if (EncountersResolved >= MaxEncounters)
		{
			break;
		}
		if (!TrackedBots.IsValidIndex(IdxA) || EngagedThisStep.Contains(IdxA))
		{
			continue;
		}

		const FAISignificanceRecord& RecA = TrackedBots[IdxA];
		ATributeCharacter* BotA = RecA.Tribute.Get();
		if (!IsValid(BotA) || BotA->IsDead() || BotA->IsPodiumLocked() || RecA.OffscreenCombatCooldown > 0.0f)
		{
			continue;
		}

		int32 BestOpponentIdx = INDEX_NONE;
		float BestDistSq = EncounterRadiusSq;
		const FVector LocA = BotA->GetActorLocation();

		for (const int32 IdxB : AllTier2Indices)
		{
			if (IdxB == IdxA || !TrackedBots.IsValidIndex(IdxB) || EngagedThisStep.Contains(IdxB))
			{
				continue;
			}

			const FAISignificanceRecord& RecB = TrackedBots[IdxB];
			if (RecB.OffscreenCombatCooldown > 0.0f)
			{
				continue;
			}

			const ATributeCharacter* BotB = RecB.Tribute.Get();
			if (!IsValid(BotB) || BotB->IsDead() || BotB->IsPodiumLocked())
			{
				continue;
			}

			if (TrustSub && TrustSub->AreTributesAllied(BotA->GetTributeId(), BotB->GetTributeId()))
			{
				continue;
			}

			const float DistSq = static_cast<float>(FVector::DistSquared2D(LocA, BotB->GetActorLocation()));
			if (DistSq <= BestDistSq)
			{
				BestDistSq = DistSq;
				BestOpponentIdx = IdxB;
			}
		}

		if (BestOpponentIdx == INDEX_NONE)
		{
			continue;
		}

		ATributeCharacter* BotB = TrackedBots[BestOpponentIdx].Tribute.Get();
		if (!IsValid(BotB) || BotB->IsDead())
		{
			continue;
		}

		EngagedThisStep.Add(IdxA);
		EngagedThisStep.Add(BestOpponentIdx);
		++EncountersResolved;
		++CachedStats.TotalOffscreenEncounters;

		const float RatingA = ComputeOffscreenCombatRating(BotA) * OffscreenAIRng.FRandRange(0.75f, 1.25f);
		const float RatingB = ComputeOffscreenCombatRating(BotB) * OffscreenAIRng.FRandRange(0.75f, 1.25f);

		ATributeCharacter* FirstAttacker = (RatingA >= RatingB) ? BotA : BotB;
		ATributeCharacter* FirstDefender = (RatingA >= RatingB) ? BotB : BotA;

		ExecuteOffscreenStrike(FirstAttacker, FirstDefender);

		if (IsValid(FirstDefender) && !FirstDefender->IsDead() && IsValid(FirstAttacker) && !FirstAttacker->IsDead())
		{
			ExecuteOffscreenStrike(FirstDefender, FirstAttacker);
		}

		if (TrackedBots.IsValidIndex(IdxA))
		{
			TrackedBots[IdxA].OffscreenCombatCooldown = Tier2CombatCooldownSeconds;
		}
		if (TrackedBots.IsValidIndex(BestOpponentIdx))
		{
			TrackedBots[BestOpponentIdx].OffscreenCombatCooldown = Tier2CombatCooldownSeconds;
		}
	}
}

void UAISignificanceSubsystem::ResolveTier2OffscreenCombat(float /*StepSeconds*/)
{
	TArray<int32> EligibleTier2;
	EligibleTier2.Reserve(TrackedBots.Num());

	for (int32 i = 0; i < TrackedBots.Num(); ++i)
	{
		const FAISignificanceRecord& Rec = TrackedBots[i];
		const ATributeCharacter* Bot = Rec.Tribute.Get();
		if (!IsValid(Bot) || Bot->IsDead() || Bot->IsPodiumLocked())
		{
			continue;
		}
		if (Rec.CurrentTier == EAISignificanceTier::Tier2_AbstractedOffscreen && Rec.OffscreenCombatCooldown <= 0.0f)
		{
			EligibleTier2.Add(i);
		}
	}

	if (EligibleTier2.Num() < 2)
	{
		return;
	}

	EligibleTier2.Sort([this](int32 A, int32 B) { return TrackedBots[A].TributeId < TrackedBots[B].TributeId; });

	TSet<int32> EngagedThisStep;
	const float EncounterRadiusSq = Tier2EncounterRadiusCm * Tier2EncounterRadiusCm;
	const UWorld* World = GetWorld();
	UTributeTrustSubsystem* TrustSub = World ? World->GetSubsystem<UTributeTrustSubsystem>() : nullptr;

	for (int32 a = 0; a < EligibleTier2.Num(); ++a)
	{
		const int32 IdxA = EligibleTier2[a];
		if (EngagedThisStep.Contains(IdxA))
		{
			continue;
		}

		ATributeCharacter* BotA = TrackedBots[IdxA].Tribute.Get();
		if (!IsValid(BotA) || BotA->IsDead())
		{
			continue;
		}

		// Find nearest unengaged Tier-2 opponent within encounter radius
		int32 BestOpponentIdx = INDEX_NONE;
		float BestDistSq = EncounterRadiusSq;
		const FVector LocA = BotA->GetActorLocation();

		for (int32 b = a + 1; b < EligibleTier2.Num(); ++b)
		{
			const int32 IdxB = EligibleTier2[b];
			if (EngagedThisStep.Contains(IdxB))
			{
				continue;
			}

			const ATributeCharacter* BotB = TrackedBots[IdxB].Tribute.Get();
			if (!IsValid(BotB) || BotB->IsDead())
			{
				continue;
			}

			// [M3.03] Consult UTributeTrustSubsystem: allied Tier-2 bots never engage each other in offscreen combat
			if (TrustSub && TrustSub->AreTributesAllied(BotA->GetTributeId(), BotB->GetTributeId()))
			{
				continue;
			}

			const float DistSq = static_cast<float>(FVector::DistSquared2D(LocA, BotB->GetActorLocation()));
			if (DistSq <= BestDistSq)
			{
				BestDistSq = DistSq;
				BestOpponentIdx = IdxB;
			}
		}

		if (BestOpponentIdx == INDEX_NONE)
		{
			continue;
		}

		ATributeCharacter* BotB = TrackedBots[BestOpponentIdx].Tribute.Get();
		if (!IsValid(BotB) || BotB->IsDead())
		{
			continue;
		}

		EngagedThisStep.Add(IdxA);
		EngagedThisStep.Add(BestOpponentIdx);
		++CachedStats.TotalOffscreenEncounters;

		// Deterministic initiative & combat power roll
		const float RatingA = ComputeOffscreenCombatRating(BotA) * OffscreenAIRng.FRandRange(0.75f, 1.25f);
		const float RatingB = ComputeOffscreenCombatRating(BotB) * OffscreenAIRng.FRandRange(0.75f, 1.25f);

		ATributeCharacter* FirstAttacker = (RatingA >= RatingB) ? BotA : BotB;
		ATributeCharacter* FirstDefender = (RatingA >= RatingB) ? BotB : BotA;

		ExecuteOffscreenStrike(FirstAttacker, FirstDefender);

		// If defender survived the opening exchange, resolve deterministic counter-strike
		if (IsValid(FirstDefender) && !FirstDefender->IsDead() && IsValid(FirstAttacker) && !FirstAttacker->IsDead())
		{
			ExecuteOffscreenStrike(FirstDefender, FirstAttacker);
		}

		// Apply encounter cooldown to survivors
		if (TrackedBots.IsValidIndex(IdxA))
		{
			TrackedBots[IdxA].OffscreenCombatCooldown = Tier2CombatCooldownSeconds;
		}
		if (TrackedBots.IsValidIndex(BestOpponentIdx))
		{
			TrackedBots[BestOpponentIdx].OffscreenCombatCooldown = Tier2CombatCooldownSeconds;
		}
	}
}

void UAISignificanceSubsystem::ExecuteOffscreenStrike(ATributeCharacter* Attacker, ATributeCharacter* Defender)
{
	if (!IsValid(Attacker) || !IsValid(Defender) || Attacker->IsDead() || Defender->IsDead())
	{
		return;
	}

	if (const UWorld* World = GetWorld())
	{
		if (const UTributeTrustSubsystem* TrustSub = World->GetSubsystem<UTributeTrustSubsystem>())
		{
			if (TrustSub->AreTributesAllied(Attacker->GetTributeId(), Defender->GetTributeId()))
			{
				return;
			}
		}
	}

	UTributeAbilitySystemComponent* DefenderASC = Defender->GetTributeAbilitySystemComponent();
	if (!DefenderASC)
	{
		return;
	}

	const ECornucopiaWeaponArchetype Arch = Attacker->GetEquippedWeaponArchetype();
	const FItemDataRow& WpnRow = Attacker->GetEquippedWeaponRow();

	float BaseDamage = 12.0f;
	float PoiseDamage = 14.0f;
	float BleedRate = 0.0f;
	FGameplayTag DamageTag = CornucopiaTags::Damage_Melee_Light;

	if (Arch != ECornucopiaWeaponArchetype::Unarmed && WpnRow.BaseDamage > 0.0f)
	{
		BaseDamage = WpnRow.BaseDamage;
		PoiseDamage = WpnRow.PoiseDamage;
		BleedRate = WpnRow.BleedApplyRate;

		if (Attacker->IsRangedWeaponEquipped())
		{
			const FName AmmoId = Attacker->GetRequiredAmmoId();
			if (Attacker->ConsumeAmmo(AmmoId, 1))
			{
				DamageTag = CornucopiaTags::Damage_Ballistic_Arrow;
			}
			else
			{
				BaseDamage = 10.0f;
				PoiseDamage = 12.0f;
				BleedRate = 0.0f;
				DamageTag = CornucopiaTags::Damage_Melee_Light;
			}
		}
		else
		{
			const bool bHeavyRoll = (OffscreenAIRng.FRand() < 0.28f);
			if (bHeavyRoll)
			{
				BaseDamage *= 1.45f;
				PoiseDamage *= 1.80f;
				DamageTag = CornucopiaTags::Damage_Melee_Heavy;
			}
		}
	}

	// Deterministic RNG hit-quality & hit-zone roll routed through GAS UExecCalc_CombatDamage
	const float RollScalar = OffscreenAIRng.FRandRange(0.75f, 1.25f);
	const float ZoneRoll = OffscreenAIRng.FRand();
	FName HitBone = FName(TEXT("spine_02")); // 1.0x torso
	if (ZoneRoll < 0.14f)
	{
		HitBone = FName(TEXT("head")); // 2.2x head
	}
	else if (ZoneRoll > 0.75f)
	{
		HitBone = FName(TEXT("thigh_r")); // 0.70x limb
	}

	bExecutingOffscreenStrike = true;
	const FCombatDamageResult Res = DefenderASC->ApplyCombatDamageViaGAS(
	    BaseDamage * RollScalar, DamageTag, Attacker, Attacker, PoiseDamage * RollScalar, BleedRate, 0.0f, HitBone);
	bExecutingOffscreenStrike = false;

	if (Res.bWasLethal || Defender->IsDead())
	{
		HandleOffscreenElimination(Attacker, Defender, DamageTag);
	}
}

int32 UAISignificanceSubsystem::EnqueueAftermathLoot(ATributeCharacter* Victim, const FVector& DeathLocation,
                                                     int32 MaxDroppedActors)
{
	if (!IsValid(Victim) || MaxDroppedActors <= 0)
	{
		return 0;
	}

	UInventoryComponent* VictimInv = Victim->GetInventoryComponent();
	if (!VictimInv)
	{
		return 0;
	}

	TArray<FInventoryItemSlot> Drops;
	if (!VictimInv->ExtractAftermathLootDrops(MaxDroppedActors, Drops))
	{
		return 0;
	}

	for (int32 i = 0; i < Drops.Num(); ++i)
	{
		FPendingAftermathLootDrop Entry;
		Entry.DeathLocation = DeathLocation;
		Entry.ItemSlot = Drops[i];
		Entry.DropIndex = i;
		Entry.TotalDrops = Drops.Num();
		Entry.IgnoredVictim = Victim;
		PendingAftermathLootQueue.Add(MoveTemp(Entry));
	}

	return Drops.Num();
}

int32 UAISignificanceSubsystem::DrainPendingAftermathLootQueue(int32 MaxSpawns)
{
	UWorld* World = GetWorld();
	if (!World || PendingAftermathLootQueue.IsEmpty() || MaxSpawns <= 0)
	{
		return 0;
	}

	int32 Spawned = 0;
	while (Spawned < MaxSpawns && !PendingAftermathLootQueue.IsEmpty())
	{
		FPendingAftermathLootDrop NextDrop = MoveTemp(PendingAftermathLootQueue[0]);
		PendingAftermathLootQueue.RemoveAt(0);

		if (UInventoryComponent::SpawnSingleAftermathLootDrop(World, NextDrop.DeathLocation, NextDrop.ItemSlot,
		                                                      NextDrop.DropIndex, NextDrop.TotalDrops,
		                                                      NextDrop.IgnoredVictim.Get()))
		{
			++Spawned;
			++CachedStats.TotalAftermathLootSpawned;
		}
	}

	return Spawned;
}

void UAISignificanceSubsystem::HandleOffscreenElimination(ATributeCharacter* Attacker, ATributeCharacter* Victim,
                                                          const FGameplayTag& DamageTag)
{
	if (!IsValid(Victim))
	{
		return;
	}

	++CachedStats.TotalOffscreenEliminations;
	const FVector DeathLoc = Victim->GetActorLocation();
	const int32 VictimId = Victim->GetTributeId();
	const int32 AttackerId = IsValid(Attacker) ? Attacker->GetTributeId() : INDEX_NONE;

	// Allow victorious Tier-2 bot to scavenge a strictly stronger weapon before dropping remaining aftermath loot
	if (IsValid(Attacker) && !Attacker->IsDead())
	{
		const FName VictimWeaponId = Victim->GetEquippedWeaponId();
		if (!VictimWeaponId.IsNone() &&
		    Victim->GetEquippedWeaponRow().BaseDamage > Attacker->GetEquippedWeaponRow().BaseDamage + 2.0f)
		{
			if (UInventoryComponent* VictimInv = Victim->GetInventoryComponent())
			{
				VictimInv->RemoveItem(VictimWeaponId, 1);
			}
			Attacker->EquipWeaponById(VictimWeaponId, /*bGrantStarterAmmo=*/false);
		}
	}

	// Queue ground-snapped aftermath drops so live frames spawn <= 1 ALootPickupActor per frame (no burst hitch)
	const int32 QueuedCount = EnqueueAftermathLoot(Victim, DeathLoc, /*MaxDroppedActors=*/3);

	int32 RemainingAlive = CachedStats.LivingBots;
	if (const UWorld* World = GetWorld())
	{
		if (const ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
		{
			RemainingAlive = GS->GetAliveTributeCount();
		}
	}

	const FString TagStr = DamageTag.IsValid() ? DamageTag.ToString() : TEXT("Damage.Offscreen");
	UE_LOG(LogCornucopia, Warning,
	       TEXT("[CANNON] Offscreen Tier-2 Elimination: Victim=%d killed by Attacker=%d (%s) at (%.0f, %.0f, %.0f) | "
	            "AftermathLootQueued=%d | Alive=%d"),
	       VictimId, AttackerId, *TagStr, DeathLoc.X, DeathLoc.Y, DeathLoc.Z, QueuedCount, RemainingAlive);

	OnGlobalCannonElimination.Broadcast(VictimId, AttackerId, DeathLoc, RemainingAlive);
}

int32 UAISignificanceSubsystem::SpawnBotTributes(int32 BotCount, bool bDistributeAcrossArena)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return 0;
	}

	EnsureAIRNGInitialized();

	ACornucopiaGameMode* GM = World->GetAuthGameMode<ACornucopiaGameMode>();
	const ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>();
	const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>();
	const UArenaWaypointGraph* WaypointGraph = ArenaGen ? ArenaGen->GetWaypointGraph() : nullptr;

	int32 TargetBotCount = BotCount;
	if (TargetBotCount <= 0)
	{
		if (GM)
		{
			TargetBotCount = FMath::Max(1, GM->GetMatchConfig().GetTotalTributeCount() - 1);
		}
		else if (GS)
		{
			TargetBotCount = FMath::Max(1, GS->GetTotalTributeCount() - 1);
		}
		else
		{
			TargetBotCount = 23;
		}
	}

	const bool bCountdownLocked = (GS != nullptr && GS->IsPodiumCountdownActive());
	const FVector ViewerLoc = ResolveActiveViewerLocation();

	// Collect reachable waypoint nodes if scattering across the arena
	TArray<int32> NearNodes; // 20 - 110 m (Tier 0)
	TArray<int32> MidNodes;  // 110 - 145 m (Tier 1)
	TArray<int32> FarNodes;  // 185 - 460 m (Tier 2)
	if (WaypointGraph && WaypointGraph->IsValidated())
	{
		for (const FArenaWaypointNode& Node : WaypointGraph->GetNodes())
		{
			if (!Node.bReachableFromCenter)
			{
				continue;
			}
			const float DistCm = static_cast<float>(FVector::Dist2D(ViewerLoc, Node.WorldLocation));
			if (DistCm >= 2000.0f && DistCm <= 10500.0f)
			{
				NearNodes.Add(Node.NodeIndex);
			}
			else if (DistCm > 10500.0f && DistCm <= 14500.0f)
			{
				MidNodes.Add(Node.NodeIndex);
			}
			else if (DistCm >= 18500.0f && DistCm <= 46000.0f)
			{
				FarNodes.Add(Node.NodeIndex);
			}
		}
	}

	static const FName StarterWeapons[] = {
	    FName(TEXT("WPN_CombatKnife")), FName(TEXT("WPN_HuntingSpear")), FName(TEXT("WPN_Hatchet")),
	    FName(TEXT("WPN_Machete")),     FName(TEXT("WPN_RecurveBow")),   FName(TEXT("WPN_ImprovisedSling")),
	};

	const TArray<FNamedTributeTokenEntry> AllTokens = UTributeTokenComponent::GetAvailableTokens();

	// Determine starting TributeId above any already-registered bots
	int32 NextTributeId = 1;
	for (const FAISignificanceRecord& Rec : TrackedBots)
	{
		NextTributeId = FMath::Max(NextTributeId, Rec.TributeId + 1);
	}

	UClass* BotClass = GM && GM->DefaultPawnClass && GM->DefaultPawnClass->IsChildOf(ATributeCharacter::StaticClass())
	                       ? GM->DefaultPawnClass.Get()
	                       : ATributeCharacter::StaticClass();

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

	int32 SpawnedCount = 0;
	for (int32 i = 0; i < TargetBotCount; ++i)
	{
		const int32 TributeId = NextTributeId++;
		FVector SpawnLoc = ViewerLoc;
		FRotator SpawnRot = FRotator::ZeroRotator;
		APodiumActor* TargetPodium = nullptr;

		if (bCountdownLocked && GM)
		{
			TargetPodium = GM->GetPodiumForTribute(TributeId);
		}

		if (IsValid(TargetPodium))
		{
			const FTransform PodiumXform =
			    TargetPodium->GetTributeSpawnTransform(ATributeCharacter::DefaultCapsuleHalfHeightCm);
			SpawnLoc = PodiumXform.GetLocation();
			SpawnRot = PodiumXform.GetRotation().Rotator();
		}
		else if (bDistributeAcrossArena)
		{
			// Distribute deterministically across Tier-0 (first 8), Tier-1 (next 10), and Tier-2 (remaining) rings
			const TArray<int32>* Bucket = nullptr;
			float FallbackMinR = 2400.0f;
			float FallbackMaxR = 9500.0f;

			if (i < MaxTier0Bots)
			{
				Bucket = !NearNodes.IsEmpty() ? &NearNodes : nullptr;
				FallbackMinR = 2400.0f;
				FallbackMaxR = 9500.0f;
			}
			else if (i < MaxTier0Bots + MaxTier1Bots)
			{
				Bucket = !MidNodes.IsEmpty() ? &MidNodes : nullptr;
				FallbackMinR = 11000.0f;
				FallbackMaxR = 14200.0f;
			}
			else
			{
				Bucket = !FarNodes.IsEmpty() ? &FarNodes : nullptr;
				FallbackMinR = 19500.0f;
				FallbackMaxR = 42000.0f;
			}

			if (Bucket && WaypointGraph)
			{
				const int32 NodeIdx = (*Bucket)[OffscreenAIRng.RandRange(0, Bucket->Num() - 1)];
				const FVector NodeLoc = WaypointGraph->GetNodes()[NodeIdx].WorldLocation;
				const float JitterAngle = OffscreenAIRng.FRandRange(0.0f, UE_TWO_PI);
				const float JitterR = OffscreenAIRng.FRandRange(120.0f, 850.0f);
				SpawnLoc = FVector(NodeLoc.X + FMath::Cos(JitterAngle) * JitterR,
				                   NodeLoc.Y + FMath::Sin(JitterAngle) * JitterR,
				                   NodeLoc.Z + ATributeCharacter::DefaultCapsuleHalfHeightCm + WakeGroundClearanceCm);
			}
			else
			{
				const float Angle =
				    (static_cast<float>(i) / static_cast<float>(FMath::Max(1, TargetBotCount))) * UE_TWO_PI +
				    OffscreenAIRng.FRandRange(-0.15f, 0.15f);
				const float Radius = OffscreenAIRng.FRandRange(FallbackMinR, FallbackMaxR);
				const float WX = static_cast<float>(ViewerLoc.X) + FMath::Cos(Angle) * Radius;
				const float WY = static_cast<float>(ViewerLoc.Y) + FMath::Sin(Angle) * Radius;
				const float SurfaceZ =
				    (ArenaGen && !ArenaGen->GetTerrainChunks().IsEmpty())
				        ? ArenaGen->SampleHeightAtWorldXY(WX, WY)
				        : static_cast<float>(ViewerLoc.Z) - ATributeCharacter::DefaultCapsuleHalfHeightCm;
				SpawnLoc =
				    FVector(WX, WY, SurfaceZ + ATributeCharacter::DefaultCapsuleHalfHeightCm + WakeGroundClearanceCm);
			}
			SpawnRot = FRotator(0.0f, OffscreenAIRng.FRandRange(0.0f, 360.0f), 0.0f);
		}

		ATributeCharacter* Bot = World->SpawnActor<ATributeCharacter>(BotClass, SpawnLoc, SpawnRot, SpawnParams);
		if (!IsValid(Bot))
		{
			continue;
		}

		Bot->SetTributeId(TributeId);
		Bot->SetIsAISimulatedTribute(true);

		// Possess with ATributeAIController and roll deterministic match personality ([M3.02])
		if (!IsValid(Bot->GetController()))
		{
			FActorSpawnParameters CtrlParams;
			CtrlParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			if (ATributeAIController* BotController = World->SpawnActor<ATributeAIController>(
			        ATributeAIController::StaticClass(), SpawnLoc, SpawnRot, CtrlParams))
			{
				const int32 ActiveSeed = GM ? GM->GetMatchConfig().MatchSeed : SeededMatchSeed;
				BotController->InitializeForMatch(ActiveSeed, TributeId);
				BotController->Possess(Bot);
			}
		}

		if (IsValid(TargetPodium))
		{
			Bot->AssignToPodium(TargetPodium, TributeId);
		}
		else
		{
			float MeasuredGapCm = 0.0f;
			GroundSnapTributeToTerrain(Bot, MeasuredGapCm);
		}

		// Assign deterministic token (from GameMode's match table when available, else seeded AI roll)
		FName AssignedToken = GM ? GM->GetAssignedTokenForTribute(TributeId) : NAME_None;
		if (AssignedToken.IsNone() && !AllTokens.IsEmpty())
		{
			AssignedToken = AllTokens[OffscreenAIRng.RandRange(0, AllTokens.Num() - 1)].TokenId;
		}
		if (!AssignedToken.IsNone())
		{
			Bot->EquipTributeToken(AssignedToken);
		}

		// Equip a deterministic starter weapon & survival supply so Tier-2 offscreen combat & aftermath drops work
		const FName StarterWpn = StarterWeapons[OffscreenAIRng.RandRange(0, UE_ARRAY_COUNT(StarterWeapons) - 1)];
		Bot->EquipWeaponById(StarterWpn, /*bGrantStarterAmmo=*/true);
		if (UInventoryComponent* Inv = Bot->GetInventoryComponent())
		{
			Inv->AddItemSimple(FName(TEXT("MED_Bandage")), 1, false);
			Inv->AddItemSimple(FName(TEXT("CONS_RationPack")), 1, false);
		}

		RegisterAITribute(Bot);
		++SpawnedCount;
	}

	// Immediately partition into Tier 0 / Tier 1 / Tier 2
	UpdateTiers(ViewerLoc, 0.0f);

	UE_LOG(LogCornucopia, Log, TEXT("UAISignificanceSubsystem::SpawnBotTributes spawned %d bots -> %s"), SpawnedCount,
	       *FormatTierSummary());
	return SpawnedCount;
}

EAISignificanceTier UAISignificanceSubsystem::GetTributeTier(const ATributeCharacter* Tribute) const
{
	if (!Tribute)
	{
		return EAISignificanceTier::Tier2_AbstractedOffscreen;
	}

	for (const FAISignificanceRecord& Rec : TrackedBots)
	{
		if (Rec.Tribute.Get() == Tribute)
		{
			return Rec.CurrentTier;
		}
	}
	return Tribute->GetAISignificanceTier();
}

FString UAISignificanceSubsystem::FormatTierSummary() const
{
	return FString::Printf(
	    TEXT("Bots=%d (Alive=%d) | T0=%d/%d (60Hz) | T1=%d/%d (10Hz) | T2=%d (Offscreen 2Hz) | "
	         "Transitions=%d | WakeSnaps=%d (LastGap=%.2f cm) | OffscreenFights=%d | OffscreenKills=%d | "
	         "AftermathLoot=%d | Update=%.3f ms | T2Sim=%.3f ms"),
	    CachedStats.TotalRegisteredBots, CachedStats.LivingBots, CachedStats.Tier0Count, MaxTier0Bots,
	    CachedStats.Tier1Count, MaxTier1Bots, CachedStats.Tier2Count, CachedStats.TotalHysteresisTransitions,
	    CachedStats.TotalWakeGroundSnaps, CachedStats.LastWakeGroundGapCm, CachedStats.TotalOffscreenEncounters,
	    CachedStats.TotalOffscreenEliminations, CachedStats.TotalAftermathLootSpawned, CachedStats.LastUpdateTiersMs,
	    CachedStats.LastTier2SimMs);
}
