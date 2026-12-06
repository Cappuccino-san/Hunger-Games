#include "AI/Tasks/CornucopiaBTTasks.h"
#include "AI/EQS/CornucopiaEQS.h"
#include "AI/TributeAIController.h"
#include "AI/TributeTrustSubsystem.h"
#include "Arena/ArenaGeneratorSubsystem.h"
#include "Arena/CornucopiaGenerator.h"
#include "Arena/LootPickupActor.h"
#include "Arena/PodiumActor.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Character/CraftingComponent.h"
#include "Character/InventoryComponent.h"
#include "Character/TributeCharacter.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Engine/World.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GAS/TributeAttributeSet.h"

namespace
{
struct FBTCombatEngageMemory
{
	float ActionCooldownRemaining = 0.0f;
	float DefensiveCooldownRemaining = 0.0f;
	float BowDrawHoldTimer = 0.0f;
	float DesiredBowDrawSeconds = 0.85f;
	float FlankRequeryTimer = 0.0f;
	FVector CachedFlankLocation = FVector::ZeroVector;
	bool bHasFlankLocation = false;
};

ATributeAIController* ResolveTributeAIController(UBehaviorTreeComponent& OwnerComp)
{
	return Cast<ATributeAIController>(OwnerComp.GetAIOwner());
}

ATributeCharacter* ResolveControlledTribute(UBehaviorTreeComponent& OwnerComp, ATributeAIController*& OutAICon)
{
	OutAICon = ResolveTributeAIController(OwnerComp);
	return OutAICon ? OutAICon->GetControlledTribute() : nullptr;
}
} // namespace

// ============================================================================
// UBTDecorator_TacticalState
// ============================================================================

UBTDecorator_TacticalState::UBTDecorator_TacticalState()
{
	NodeName = TEXT("Check Tactical State");
	bNotifyBecomeRelevant = true;
	bNotifyCeaseRelevant = true;
	FlowAbortMode = EBTFlowAbortMode::Both;
}

FString UBTDecorator_TacticalState::GetStaticDescription() const
{
	const UEnum* EnumPtr = StaticEnum<ETributeAITacticalState>();
	const FString PrimaryStr = EnumPtr ? EnumPtr->GetNameStringByValue(static_cast<int64>(RequiredState)) : TEXT("?");
	if (bAllowSecondaryState)
	{
		const FString SecondaryStr =
		    EnumPtr ? EnumPtr->GetNameStringByValue(static_cast<int64>(SecondaryState)) : TEXT("?");
		return FString::Printf(TEXT("State == %s || %s"), *PrimaryStr, *SecondaryStr);
	}
	return FString::Printf(TEXT("State == %s"), *PrimaryStr);
}

bool UBTDecorator_TacticalState::CalculateRawConditionValue(UBehaviorTreeComponent& OwnerComp,
                                                            uint8* /*NodeMemory*/) const
{
	const UBlackboardComponent* BB = OwnerComp.GetBlackboardComponent();
	if (!BB)
	{
		return false;
	}

	const uint8 RawState = BB->GetValueAsEnum(CornucopiaAIBlackboardKeys::TacticalState);
	const ETributeAITacticalState CurrentState = static_cast<ETributeAITacticalState>(RawState);
	return (CurrentState == RequiredState) || (bAllowSecondaryState && CurrentState == SecondaryState);
}

void UBTDecorator_TacticalState::OnBecomeRelevant(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/)
{
	UBlackboardComponent* BB = OwnerComp.GetBlackboardComponent();
	if (!BB)
	{
		return;
	}

	const FBlackboard::FKey KeyID = BB->GetKeyID(CornucopiaAIBlackboardKeys::TacticalState);
	if (KeyID != FBlackboard::InvalidKey)
	{
		BB->RegisterObserver(KeyID, this,
		                     FOnBlackboardChangeNotification::CreateUObject(
		                         this, &UBTDecorator_TacticalState::OnBlackboardKeyValueChange));
	}
}

void UBTDecorator_TacticalState::OnCeaseRelevant(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/)
{
	if (UBlackboardComponent* BB = OwnerComp.GetBlackboardComponent())
	{
		BB->UnregisterObserversFrom(this);
	}
}

EBlackboardNotificationResult UBTDecorator_TacticalState::OnBlackboardKeyValueChange(
    const UBlackboardComponent& Blackboard, FBlackboard::FKey /*ChangedKeyID*/)
{
	UBehaviorTreeComponent* BTComp = Cast<UBehaviorTreeComponent>(Blackboard.GetBrainComponent());
	if (!BTComp)
	{
		return EBlackboardNotificationResult::RemoveObserver;
	}

	BTComp->RequestExecution(this);
	return EBlackboardNotificationResult::ContinueObserving;
}

// ============================================================================
// UBTService_TributeTacticalEval
// ============================================================================

UBTService_TributeTacticalEval::UBTService_TributeTacticalEval()
{
	NodeName = TEXT("Evaluate Tribute Tactical State");
	Interval = 0.20f;
	RandomDeviation = 0.0f;
	bCallTickOnSearchStart = true;
}

void UBTService_TributeTacticalEval::TickNode(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds)
{
	Super::TickNode(OwnerComp, NodeMemory, DeltaSeconds);

	if (ATributeAIController* AICon = ResolveTributeAIController(OwnerComp))
	{
		AICon->EvaluateAndSyncTacticalState();
	}
}

// ============================================================================
// UBTTask_HoldPodium
// ============================================================================

UBTTask_HoldPodium::UBTTask_HoldPodium()
{
	NodeName = TEXT("Hold Podium Countdown");
	bNotifyTick = true;
}

EBTNodeResult::Type UBTTask_HoldPodium::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/)
{
	ATributeAIController* AICon = nullptr;
	ATributeCharacter* Tribute = ResolveControlledTribute(OwnerComp, AICon);
	if (!AICon || !Tribute)
	{
		return EBTNodeResult::Failed;
	}

	AICon->HaltMovement();
	if (!Tribute->IsPodiumLocked())
	{
		return EBTNodeResult::Succeeded;
	}

	return EBTNodeResult::InProgress;
}

void UBTTask_HoldPodium::TickTask(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/, float /*DeltaSeconds*/)
{
	ATributeAIController* AICon = nullptr;
	ATributeCharacter* Tribute = ResolveControlledTribute(OwnerComp, AICon);
	if (!AICon || !Tribute || Tribute->IsDead() || !Tribute->IsPodiumLocked())
	{
		FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
		return;
	}

	AICon->HaltMovement();

	// Keep looking inward toward Cornucopia center (0,0) while safely locked on launch pedestal
	const FVector ToCenter = (FVector::ZeroVector - Tribute->GetActorLocation()).GetSafeNormal2D();
	if (!ToCenter.IsNearlyZero())
	{
		AICon->SetControlRotation(FRotator(0.0f, ToCenter.Rotation().Yaw, 0.0f));
	}
}

// ============================================================================
// UBTTask_EvaluateCornucopiaRush
// ============================================================================

UBTTask_EvaluateCornucopiaRush::UBTTask_EvaluateCornucopiaRush()
{
	NodeName = TEXT("Evaluate Cornucopia Opening Rush");
	bNotifyTick = true;
}

EBTNodeResult::Type UBTTask_EvaluateCornucopiaRush::ExecuteTask(UBehaviorTreeComponent& OwnerComp,
                                                                uint8* /*NodeMemory*/)
{
	ATributeAIController* AICon = nullptr;
	ATributeCharacter* Tribute = ResolveControlledTribute(OwnerComp, AICon);
	if (!AICon || !Tribute || Tribute->IsDead() || Tribute->IsPodiumLocked())
	{
		return EBTNodeResult::Failed;
	}

	if (!AICon->IsOpeningRushActive())
	{
		return EBTNodeResult::Succeeded;
	}

	UBlackboardComponent* BB = OwnerComp.GetBlackboardComponent();
	if (AICon->WantsCornucopiaRush())
	{
		if (!AICon->TryReserveOpeningRushLoot())
		{
			// All Cornucopia loot slots are claimed or saturated (>= 2 bots/item) -> bolt to perimeter cleanly!
			AICon->CompleteOpeningRush();
			if (BB)
			{
				const FVector PerimeterGoal = FCornucopiaEQSEvaluator::FindSafeZoneConvergenceLocation(
				    AICon->GetWorld(), Tribute->GetActorLocation(), AICon->GetCurrentSafeZoneRadiusCm(),
				    AICon->GetBotRng(), /*bPreferOuterPerimeter=*/true);
				BB->SetValueAsVector(CornucopiaAIBlackboardKeys::MoveDestination, PerimeterGoal);
			}
			return EBTNodeResult::Succeeded;
		}
	}
	else if (BB)
	{
		const FVector PerimeterGoal = FCornucopiaEQSEvaluator::FindSafeZoneConvergenceLocation(
		    AICon->GetWorld(), Tribute->GetActorLocation(), AICon->GetCurrentSafeZoneRadiusCm(), AICon->GetBotRng(),
		    /*bPreferOuterPerimeter=*/true);
		BB->SetValueAsVector(CornucopiaAIBlackboardKeys::MoveDestination, PerimeterGoal);
	}

	return EBTNodeResult::InProgress;
}

void UBTTask_EvaluateCornucopiaRush::TickTask(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/,
                                              float /*DeltaSeconds*/)
{
	ATributeAIController* AICon = nullptr;
	ATributeCharacter* Tribute = ResolveControlledTribute(OwnerComp, AICon);
	if (!AICon || !Tribute || Tribute->IsDead() || !AICon->IsOpeningRushActive())
	{
		FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
		return;
	}

	if (AICon->WantsCornucopiaRush())
	{
		ALootPickupActor* ReservedLoot = AICon->GetReservedLootActor();
		if (!IsValid(ReservedLoot) || ReservedLoot->IsConsumed())
		{
			// Target was claimed by another tribute -> immediately re-query next unreserved item or disengage!
			AICon->ReleaseCurrentLootReservation();
			if (!AICon->TryReserveOpeningRushLoot())
			{
				AICon->CompleteOpeningRush();
				FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
				return;
			}
			ReservedLoot = AICon->GetReservedLootActor();
		}

		if (!IsValid(ReservedLoot))
		{
			AICon->CompleteOpeningRush();
			FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
			return;
		}

		const float DistCm =
		    static_cast<float>(FVector::Dist2D(Tribute->GetActorLocation(), ReservedLoot->GetActorLocation()));
		if (DistCm <= UInventoryComponent::DefaultInteractRadiusCm)
		{
			if (UInventoryComponent* Inv = Tribute->GetInventoryComponent())
			{
				const bool bWasUnarmed = (Tribute->GetEquippedWeaponArchetype() == ECornucopiaWeaponArchetype::Unarmed);
				const FName PickedId = ReservedLoot->GetItemID();
				const FName PickedCat = ReservedLoot->GetCategory();
				if (Inv->PickupWorldLoot(ReservedLoot))
				{
					if (bWasUnarmed && PickedCat == FName(TEXT("Weapon")))
					{
						Tribute->EquipWeaponById(PickedId, /*bGrantStarterAmmo=*/false);
					}
				}
			}

			AICon->ReleaseCurrentLootReservation();

			// If armed, either grab one quick supply or finish opening rush
			if (Tribute->GetEquippedWeaponArchetype() != ECornucopiaWeaponArchetype::Unarmed &&
			    AICon->GetRiskTolerance() < 0.70f)
			{
				AICon->CompleteOpeningRush();
			}
			FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
			return;
		}

		AICon->NavigateTowardLocation(ReservedLoot->GetActorLocation(), 180.0f, /*bShouldSprint=*/true);
	}
	else
	{
		// Bolt outward away from Cornucopia clearing to outer biomes
		UBlackboardComponent* BB = OwnerComp.GetBlackboardComponent();
		FVector Goal = BB ? BB->GetValueAsVector(CornucopiaAIBlackboardKeys::MoveDestination) : FVector::ZeroVector;
		if (Goal.IsNearlyZero())
		{
			Goal = FCornucopiaEQSEvaluator::FindSafeZoneConvergenceLocation(
			    AICon->GetWorld(), Tribute->GetActorLocation(), AICon->GetCurrentSafeZoneRadiusCm(), AICon->GetBotRng(),
			    /*bPreferOuterPerimeter=*/true);
			if (BB)
			{
				BB->SetValueAsVector(CornucopiaAIBlackboardKeys::MoveDestination, Goal);
			}
		}

		if (AICon->NavigateTowardLocation(Goal, 350.0f, /*bShouldSprint=*/true) ||
		    Tribute->GetActorLocation().Size2D() >= 13500.0f)
		{
			AICon->CompleteOpeningRush();
			FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
		}
	}
}

EBTNodeResult::Type UBTTask_EvaluateCornucopiaRush::AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/)
{
	if (ATributeAIController* AICon = ResolveTributeAIController(OwnerComp))
	{
		AICon->ReleaseCurrentLootReservation();
		AICon->HaltMovement();
	}
	return EBTNodeResult::Aborted;
}

// ============================================================================
// UBTTask_ScavengeLoot
// ============================================================================

UBTTask_ScavengeLoot::UBTTask_ScavengeLoot()
{
	NodeName = TEXT("Scavenge World Loot");
	bNotifyTick = true;
}

EBTNodeResult::Type UBTTask_ScavengeLoot::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/)
{
	ATributeAIController* AICon = nullptr;
	ATributeCharacter* Tribute = ResolveControlledTribute(OwnerComp, AICon);
	if (!AICon || !Tribute || Tribute->IsDead() || Tribute->IsPodiumLocked())
	{
		return EBTNodeResult::Failed;
	}

	ALootPickupActor* TargetLoot = FCornucopiaEQSEvaluator::FindBestLootInRadius(
	    Tribute, 4800.0f, AICon->GetRiskTolerance(), AICon->FindCornucopiaGenerator());
	if (!IsValid(TargetLoot))
	{
		return EBTNodeResult::Failed;
	}

	if (TargetLoot->GetLootSlotIndex() >= 0)
	{
		if (ACornucopiaGenerator* Gen = AICon->FindCornucopiaGenerator())
		{
			const int32 TributeId = FMath::Max(1, Tribute->GetTributeId());
			if (!Gen->TryReserveLootItem(TargetLoot->GetLootSlotIndex(), TributeId))
			{
				return EBTNodeResult::Failed;
			}
		}
	}

	if (UBlackboardComponent* BB = OwnerComp.GetBlackboardComponent())
	{
		BB->SetValueAsObject(CornucopiaAIBlackboardKeys::ReservedLootActor, TargetLoot);
		BB->SetValueAsInt(CornucopiaAIBlackboardKeys::ReservedLootSlotIndex, TargetLoot->GetLootSlotIndex());
	}

	return EBTNodeResult::InProgress;
}

void UBTTask_ScavengeLoot::TickTask(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/, float /*DeltaSeconds*/)
{
	ATributeAIController* AICon = nullptr;
	ATributeCharacter* Tribute = ResolveControlledTribute(OwnerComp, AICon);
	UBlackboardComponent* BB = OwnerComp.GetBlackboardComponent();
	if (!AICon || !Tribute || !BB || Tribute->IsDead())
	{
		FinishLatentTask(OwnerComp, EBTNodeResult::Failed);
		return;
	}

	ALootPickupActor* TargetLoot =
	    Cast<ALootPickupActor>(BB->GetValueAsObject(CornucopiaAIBlackboardKeys::ReservedLootActor));
	if (!IsValid(TargetLoot) || TargetLoot->IsConsumed())
	{
		AICon->ReleaseCurrentLootReservation();
		FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
		return;
	}

	const float DistCm =
	    static_cast<float>(FVector::Dist2D(Tribute->GetActorLocation(), TargetLoot->GetActorLocation()));
	if (DistCm <= UInventoryComponent::DefaultInteractRadiusCm)
	{
		if (UInventoryComponent* Inv = Tribute->GetInventoryComponent())
		{
			const bool bWasUnarmed = (Tribute->GetEquippedWeaponArchetype() == ECornucopiaWeaponArchetype::Unarmed);
			const FName PickedId = TargetLoot->GetItemID();
			const FName PickedCat = TargetLoot->GetCategory();
			if (Inv->PickupWorldLoot(TargetLoot) && bWasUnarmed && PickedCat == FName(TEXT("Weapon")))
			{
				Tribute->EquipWeaponById(PickedId, /*bGrantStarterAmmo=*/false);
			}
		}
		AICon->ReleaseCurrentLootReservation();
		FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
		return;
	}

	const bool bSprint = (Tribute->GetEquippedWeaponArchetype() == ECornucopiaWeaponArchetype::Unarmed);
	AICon->NavigateTowardLocation(TargetLoot->GetActorLocation(), 180.0f, bSprint);
}

EBTNodeResult::Type UBTTask_ScavengeLoot::AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/)
{
	if (ATributeAIController* AICon = ResolveTributeAIController(OwnerComp))
	{
		AICon->ReleaseCurrentLootReservation();
		AICon->HaltMovement();
	}
	return EBTNodeResult::Aborted;
}

// ============================================================================
// UBTTask_CombatEngage
// ============================================================================

UBTTask_CombatEngage::UBTTask_CombatEngage()
{
	NodeName = TEXT("Engage Enemy via GAS Combat");
	bNotifyTick = true;
}

uint16 UBTTask_CombatEngage::GetInstanceMemorySize() const
{
	return sizeof(FBTCombatEngageMemory);
}

EBTNodeResult::Type UBTTask_CombatEngage::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
	ATributeAIController* AICon = nullptr;
	ATributeCharacter* Tribute = ResolveControlledTribute(OwnerComp, AICon);
	if (!AICon || !Tribute || Tribute->IsDead() || Tribute->IsPodiumLocked())
	{
		return EBTNodeResult::Failed;
	}

	AActor* Enemy = AICon->GetCurrentThreatActor();
	if (!IsValid(Enemy))
	{
		return EBTNodeResult::Failed;
	}

	if (const UWorld* World = Tribute->GetWorld())
	{
		if (const UTributeTrustSubsystem* TrustSub = World->GetSubsystem<UTributeTrustSubsystem>())
		{
			if (TrustSub->AreActorsAllied(Tribute, Enemy))
			{
				AICon->ClearThreatIfActor(Enemy);
				return EBTNodeResult::Failed;
			}
		}
	}

	FBTCombatEngageMemory* Mem = reinterpret_cast<FBTCombatEngageMemory*>(NodeMemory);
	Mem->ActionCooldownRemaining = 0.0f;
	Mem->DefensiveCooldownRemaining = 0.0f;
	Mem->BowDrawHoldTimer = 0.0f;
	Mem->DesiredBowDrawSeconds = 0.80f;
	Mem->FlankRequeryTimer = 0.0f;
	Mem->bHasFlankLocation = false;

	AICon->SetFocus(Enemy);
	return EBTNodeResult::InProgress;
}

void UBTTask_CombatEngage::TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds)
{
	ATributeAIController* AICon = nullptr;
	ATributeCharacter* Tribute = ResolveControlledTribute(OwnerComp, AICon);
	if (!AICon || !Tribute || Tribute->IsDead())
	{
		FinishLatentTask(OwnerComp, EBTNodeResult::Failed);
		return;
	}

	AActor* Enemy = AICon->GetCurrentThreatActor();
	const ATributeCharacter* EnemyTribute = Cast<ATributeCharacter>(Enemy);
	bool bEnemyIsAlly = false;
	if (IsValid(Enemy))
	{
		if (const UWorld* World = Tribute->GetWorld())
		{
			if (const UTributeTrustSubsystem* TrustSub = World->GetSubsystem<UTributeTrustSubsystem>())
			{
				bEnemyIsAlly = TrustSub->AreActorsAllied(Tribute, Enemy);
			}
		}
	}
	if (!IsValid(Enemy) || (EnemyTribute && EnemyTribute->IsDead()) || bEnemyIsAlly)
	{
		if (bEnemyIsAlly)
		{
			AICon->ClearThreatIfActor(Enemy);
		}
		AICon->ClearFocus(EAIFocusPriority::Gameplay);
		Tribute->ReleaseBowDraw();
		Tribute->ReleaseBlockParry();
		FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
		return;
	}

	FBTCombatEngageMemory* Mem = reinterpret_cast<FBTCombatEngageMemory*>(NodeMemory);
	Mem->ActionCooldownRemaining = FMath::Max(0.0f, Mem->ActionCooldownRemaining - DeltaSeconds);
	Mem->DefensiveCooldownRemaining = FMath::Max(0.0f, Mem->DefensiveCooldownRemaining - DeltaSeconds);
	Mem->FlankRequeryTimer = FMath::Max(0.0f, Mem->FlankRequeryTimer - DeltaSeconds);

	const FVector MyLoc = Tribute->GetActorLocation();
	const FVector EnemyLoc = Enemy->GetActorLocation();
	const float DistCm = static_cast<float>(FVector::Dist2D(MyLoc, EnemyLoc));

	// Equip best carried weapon for the active engagement distance
	AICon->EnsureBestWeaponEquippedForDistance(DistCm);

	// Aim smoothly toward enemy chest (with slight vertical lead for ballistic gravity when using bow/sling)
	FVector AimPoint = EnemyLoc + FVector(0.0f, 0.0f, 38.0f);
	if (Tribute->IsRangedWeaponEquipped())
	{
		const float FlightTimeEst = DistCm / 6200.0f;
		AimPoint.Z += 0.5f * 980.0f * FlightTimeEst * FlightTimeEst;
		AimPoint += Enemy->GetVelocity() * FMath::Min(FlightTimeEst * 0.65f, 0.45f);
	}
	const FVector AimVec = (AimPoint - (MyLoc + FVector(0.0f, 0.0f, 54.0f))).GetSafeNormal();
	if (!AimVec.IsNearlyZero())
	{
		AICon->SetControlRotation(AimVec.Rotation());
	}
	AICon->SetFocus(Enemy);

	// 1. Reactive Block / 180 ms Parry or Dodge when enemy is swinging in close range
	if (EnemyTribute && EnemyTribute->IsAttacking() && DistCm <= 320.0f && Mem->DefensiveCooldownRemaining <= 0.0f &&
	    !Tribute->IsAttacking() && !Tribute->IsDodging())
	{
		const float DefRoll = AICon->GetBotRng().FRand();
		if (DefRoll < 0.42f && Tribute->RequestBlockParry(/*bTapParryOnly=*/true))
		{
			Mem->DefensiveCooldownRemaining = 0.85f;
			return;
		}
		else if (DefRoll < 0.68f && Tribute->RequestDodge())
		{
			Mem->DefensiveCooldownRemaining = 1.15f;
			return;
		}
	}

	// 2. Ranged Bow / Sling execution via UGA_RangedBow
	if (Tribute->IsRangedWeaponEquipped() && DistCm >= 750.0f && DistCm <= 4500.0f)
	{
		const FName AmmoId = ATributeCharacter::GetRequiredAmmoIdForArchetype(Tribute->GetEquippedWeaponArchetype());
		if (Tribute->GetAmmoCount(AmmoId) > 0)
		{
			if (Tribute->IsBowDrawing())
			{
				AICon->HaltMovement();
				Mem->BowDrawHoldTimer += DeltaSeconds;
				if (Mem->BowDrawHoldTimer >= Mem->DesiredBowDrawSeconds || Tribute->GetBowDrawAlpha() >= 0.88f)
				{
					Tribute->ReleaseBowDraw();
					Mem->BowDrawHoldTimer = 0.0f;
					Mem->ActionCooldownRemaining = AICon->GetBotRng().FRandRange(0.45f, 0.85f);
				}
				return;
			}
			else if (Mem->ActionCooldownRemaining <= 0.0f && Tribute->GetLocomotionStamina() > 18.0f)
			{
				if (Tribute->RequestBowDraw())
				{
					AICon->HaltMovement();
					Mem->BowDrawHoldTimer = 0.0f;
					Mem->DesiredBowDrawSeconds = FMath::Clamp(0.55f + (DistCm / 4000.0f) * 0.55f, 0.55f, 1.15f);
					return;
				}
			}

			// Strafe / flank between ranged shots
			if (!Mem->bHasFlankLocation || Mem->FlankRequeryTimer <= 0.0f)
			{
				Mem->CachedFlankLocation = FCornucopiaEQSEvaluator::FindBestFlankLocation(
				    Tribute, EnemyLoc, FMath::Clamp(DistCm, 1400.0f, 2400.0f), AICon->GetCurrentSafeZoneRadiusCm(),
				    AICon->GetBotRng());
				Mem->bHasFlankLocation = true;
				Mem->FlankRequeryTimer = 1.8f;
			}
			AICon->NavigateTowardLocation(Mem->CachedFlankLocation, 180.0f, /*bShouldSprint=*/false);
			return;
		}
	}

	// Release draw cleanly if enemy rushed inside close range
	if (Tribute->IsBowDrawing())
	{
		Tribute->ReleaseBowDraw();
	}

	// 3. Melee Combat execution via UGA_MeleeAttack (Light / Heavy swings)
	const float WeaponReachCm = FMath::Clamp(Tribute->GetEquippedWeaponRow().RangeMeters * 100.0f, 165.0f, 280.0f);
	if (DistCm <= WeaponReachCm + 45.0f)
	{
		// Face enemy squarely before swinging
		const FVector ToEnemy2D = (EnemyLoc - MyLoc).GetSafeNormal2D();
		if (!ToEnemy2D.IsNearlyZero())
		{
			Tribute->SetActorRotation(FRotator(0.0f, ToEnemy2D.Rotation().Yaw, 0.0f));
		}
		AICon->HaltMovement();

		if (Mem->ActionCooldownRemaining <= 0.0f && !Tribute->IsAttacking() && !Tribute->IsBlocking())
		{
			const bool bEnemyBlocking = EnemyTribute && EnemyTribute->IsBlocking();
			const bool bUseHeavy =
			    (bEnemyBlocking || AICon->GetBotRng().FRand() < 0.28f) && Tribute->GetLocomotionStamina() >= 28.0f;
			if (Tribute->RequestMeleeAttack(bUseHeavy))
			{
				Mem->ActionCooldownRemaining = bUseHeavy ? 0.95f : 0.58f;
			}
		}
		return;
	}

	// 4. Close distance / flank toward melee engagement range
	const bool bShouldSprint = (DistCm > 550.0f) && (Tribute->GetLocomotionStamina() > 26.0f);
	if (DistCm > 450.0f && DistCm < 1100.0f && Mem->FlankRequeryTimer <= 0.0f)
	{
		Mem->CachedFlankLocation = FCornucopiaEQSEvaluator::FindBestFlankLocation(
		    Tribute, EnemyLoc, WeaponReachCm * 0.85f, AICon->GetCurrentSafeZoneRadiusCm(), AICon->GetBotRng());
		Mem->bHasFlankLocation = true;
		Mem->FlankRequeryTimer = 1.2f;
	}

	const FVector ApproachGoal = (DistCm <= 450.0f || !Mem->bHasFlankLocation) ? EnemyLoc : Mem->CachedFlankLocation;
	AICon->NavigateTowardLocation(ApproachGoal, FMath::Max(110.0f, WeaponReachCm * 0.72f), bShouldSprint);
}

EBTNodeResult::Type UBTTask_CombatEngage::AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/)
{
	ATributeAIController* AICon = nullptr;
	if (ATributeCharacter* Tribute = ResolveControlledTribute(OwnerComp, AICon))
	{
		Tribute->ReleaseBowDraw();
		Tribute->ReleaseBlockParry();
	}
	if (AICon)
	{
		AICon->ClearFocus(EAIFocusPriority::Gameplay);
		AICon->HaltMovement();
	}
	return EBTNodeResult::Aborted;
}

// ============================================================================
// UBTTask_SeekCoverOrFlee
// ============================================================================

UBTTask_SeekCoverOrFlee::UBTTask_SeekCoverOrFlee()
{
	NodeName = TEXT("Seek Cover Or Flee");
	bNotifyTick = true;
}

EBTNodeResult::Type UBTTask_SeekCoverOrFlee::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/)
{
	ATributeAIController* AICon = nullptr;
	ATributeCharacter* Tribute = ResolveControlledTribute(OwnerComp, AICon);
	if (!AICon || !Tribute || Tribute->IsDead() || Tribute->IsPodiumLocked())
	{
		return EBTNodeResult::Failed;
	}

	const FVector ThreatLoc = AICon->HasPerceivedThreat() ? AICon->GetLastKnownThreatLocation() : FVector::ZeroVector;
	const FVector CoverLoc = FCornucopiaEQSEvaluator::FindBestCoverOrFleeLocation(
	    Tribute, ThreatLoc, AICon->GetCurrentSafeZoneRadiusCm(), AICon->GetBotRng());

	if (UBlackboardComponent* BB = OwnerComp.GetBlackboardComponent())
	{
		BB->SetValueAsVector(CornucopiaAIBlackboardKeys::MoveDestination, CoverLoc);
	}
	AICon->ClearFocus(EAIFocusPriority::Gameplay);
	return EBTNodeResult::InProgress;
}

void UBTTask_SeekCoverOrFlee::TickTask(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/, float /*DeltaSeconds*/)
{
	ATributeAIController* AICon = nullptr;
	ATributeCharacter* Tribute = ResolveControlledTribute(OwnerComp, AICon);
	UBlackboardComponent* BB = OwnerComp.GetBlackboardComponent();
	if (!AICon || !Tribute || !BB || Tribute->IsDead())
	{
		FinishLatentTask(OwnerComp, EBTNodeResult::Failed);
		return;
	}

	const FVector CoverGoal = BB->GetValueAsVector(CornucopiaAIBlackboardKeys::MoveDestination);
	if (AICon->NavigateTowardLocation(CoverGoal, 240.0f, /*bShouldSprint=*/true))
	{
		FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
	}
}

EBTNodeResult::Type UBTTask_SeekCoverOrFlee::AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/)
{
	if (ATributeAIController* AICon = ResolveTributeAIController(OwnerComp))
	{
		AICon->HaltMovement();
	}
	return EBTNodeResult::Aborted;
}

// ============================================================================
// UBTTask_ConsumeSurvivalItem
// ============================================================================

UBTTask_ConsumeSurvivalItem::UBTTask_ConsumeSurvivalItem()
{
	NodeName = TEXT("Consume Survival Item (Bandage/Water/Ration)");
	bNotifyTick = true;
}

EBTNodeResult::Type UBTTask_ConsumeSurvivalItem::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/)
{
	ATributeAIController* AICon = nullptr;
	ATributeCharacter* Tribute = ResolveControlledTribute(OwnerComp, AICon);
	if (!AICon || !Tribute || Tribute->IsDead() || Tribute->IsPodiumLocked())
	{
		return EBTNodeResult::Failed;
	}

	const FName ItemToUse = AICon->GetPendingConsumeItem();
	if (ItemToUse.IsNone())
	{
		return EBTNodeResult::Failed;
	}

	// Stop sprinting so UGA_ConsumeItem is never self-cancelled by sprint!
	AICon->HaltMovement();
	Tribute->SetAIWantsToSprint(false);

	if (Tribute->IsConsuming())
	{
		return EBTNodeResult::InProgress;
	}

	if (!Tribute->RequestConsumeItem(ItemToUse))
	{
		return EBTNodeResult::Failed;
	}

	return EBTNodeResult::InProgress;
}

void UBTTask_ConsumeSurvivalItem::TickTask(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/,
                                           float /*DeltaSeconds*/)
{
	ATributeAIController* AICon = nullptr;
	ATributeCharacter* Tribute = ResolveControlledTribute(OwnerComp, AICon);
	if (!AICon || !Tribute || Tribute->IsDead())
	{
		FinishLatentTask(OwnerComp, EBTNodeResult::Failed);
		return;
	}

	Tribute->SetAIWantsToSprint(false);
	if (!Tribute->IsConsuming())
	{
		FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
	}
}

EBTNodeResult::Type UBTTask_ConsumeSurvivalItem::AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/)
{
	if (ATributeAIController* AICon = ResolveTributeAIController(OwnerComp))
	{
		AICon->HaltMovement();
	}
	return EBTNodeResult::Aborted;
}

// ============================================================================
// UBTTask_SeekWaterAndBoil
// ============================================================================

UBTTask_SeekWaterAndBoil::UBTTask_SeekWaterAndBoil()
{
	NodeName = TEXT("Seek Water Bank & Boil");
	bNotifyTick = true;
}

EBTNodeResult::Type UBTTask_SeekWaterAndBoil::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/)
{
	ATributeAIController* AICon = nullptr;
	ATributeCharacter* Tribute = ResolveControlledTribute(OwnerComp, AICon);
	if (!AICon || !Tribute || Tribute->IsDead() || Tribute->IsPodiumLocked())
	{
		return EBTNodeResult::Failed;
	}

	FVector WaterLoc;
	if (!FCornucopiaEQSEvaluator::FindNearestWaterBankLocation(AICon->GetWorld(), Tribute->GetActorLocation(),
	                                                           AICon->GetCurrentSafeZoneRadiusCm(), WaterLoc))
	{
		return EBTNodeResult::Failed;
	}

	if (UBlackboardComponent* BB = OwnerComp.GetBlackboardComponent())
	{
		BB->SetValueAsVector(CornucopiaAIBlackboardKeys::MoveDestination, WaterLoc);
	}
	return EBTNodeResult::InProgress;
}

void UBTTask_SeekWaterAndBoil::TickTask(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/,
                                        float /*DeltaSeconds*/)
{
	ATributeAIController* AICon = nullptr;
	ATributeCharacter* Tribute = ResolveControlledTribute(OwnerComp, AICon);
	UBlackboardComponent* BB = OwnerComp.GetBlackboardComponent();
	if (!AICon || !Tribute || !BB || Tribute->IsDead())
	{
		FinishLatentTask(OwnerComp, EBTNodeResult::Failed);
		return;
	}

	const FVector WaterGoal = BB->GetValueAsVector(CornucopiaAIBlackboardKeys::MoveDestination);
	if (AICon->NavigateTowardLocation(WaterGoal, 280.0f, /*bShouldSprint=*/false))
	{
		// At river bank: collect untreated water to boil if fire + branch available, else drink directly
		UInventoryComponent* Inv = Tribute->GetInventoryComponent();
		UCraftingComponent* Craft = Tribute->GetCraftingComponent();
		if (Inv && Craft && Craft->HasAvailableFireSource() && Inv->HasItem(FName(TEXT("MAT_HardwoodBranch")), 1))
		{
			Inv->AddItemSimple(FName(TEXT("CONS_WaterUntreated")), 1, false);
			Tribute->RequestFieldCraft(FName(TEXT("RCP_BoiledWater")));
		}
		else
		{
			Tribute->ConsumeUntreatedWater();
		}
		FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
	}
}

EBTNodeResult::Type UBTTask_SeekWaterAndBoil::AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/)
{
	if (ATributeAIController* AICon = ResolveTributeAIController(OwnerComp))
	{
		AICon->HaltMovement();
	}
	return EBTNodeResult::Aborted;
}

// ============================================================================
// UBTTask_CraftItem
// ============================================================================

UBTTask_CraftItem::UBTTask_CraftItem()
{
	NodeName = TEXT("Field Craft Survival Item");
	bNotifyTick = true;
}

EBTNodeResult::Type UBTTask_CraftItem::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/)
{
	ATributeAIController* AICon = nullptr;
	ATributeCharacter* Tribute = ResolveControlledTribute(OwnerComp, AICon);
	if (!AICon || !Tribute || Tribute->IsDead() || Tribute->IsPodiumLocked())
	{
		return EBTNodeResult::Failed;
	}

	const FName RecipeId = AICon->GetPendingCraftRecipe();
	if (RecipeId.IsNone())
	{
		return EBTNodeResult::Failed;
	}

	// Halt sprint so UGA_FieldCraft runs cleanly to completion without self-cancelling
	AICon->HaltMovement();
	Tribute->SetAIWantsToSprint(false);

	if (Tribute->IsCrafting())
	{
		return EBTNodeResult::InProgress;
	}

	if (!Tribute->RequestFieldCraft(RecipeId))
	{
		return EBTNodeResult::Failed;
	}

	return EBTNodeResult::InProgress;
}

void UBTTask_CraftItem::TickTask(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/, float /*DeltaSeconds*/)
{
	ATributeAIController* AICon = nullptr;
	ATributeCharacter* Tribute = ResolveControlledTribute(OwnerComp, AICon);
	if (!AICon || !Tribute || Tribute->IsDead())
	{
		FinishLatentTask(OwnerComp, EBTNodeResult::Failed);
		return;
	}

	Tribute->SetAIWantsToSprint(false);
	if (!Tribute->IsCrafting())
	{
		// Auto-equip freshly crafted Improvised Spear if unarmed
		if (Tribute->GetEquippedWeaponArchetype() == ECornucopiaWeaponArchetype::Unarmed)
		{
			if (const UInventoryComponent* Inv = Tribute->GetInventoryComponent())
			{
				if (Inv->HasItem(FName(TEXT("WPN_ImprovisedSpear")), 1))
				{
					Tribute->EquipWeaponById(FName(TEXT("WPN_ImprovisedSpear")), false);
				}
			}
		}
		FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
	}
}

EBTNodeResult::Type UBTTask_CraftItem::AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/)
{
	ATributeAIController* AICon = nullptr;
	if (ATributeCharacter* Tribute = ResolveControlledTribute(OwnerComp, AICon))
	{
		if (UCraftingComponent* Craft = Tribute->GetCraftingComponent())
		{
			Craft->CancelCrafting(TEXT("BTAborted"));
		}
	}
	return EBTNodeResult::Aborted;
}

// ============================================================================
// UBTTask_MoveToSafeZone
// ============================================================================

UBTTask_MoveToSafeZone::UBTTask_MoveToSafeZone()
{
	NodeName = TEXT("Move To Safe Zone / Investigate Noise");
	bNotifyTick = true;
}

EBTNodeResult::Type UBTTask_MoveToSafeZone::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/)
{
	ATributeAIController* AICon = nullptr;
	ATributeCharacter* Tribute = ResolveControlledTribute(OwnerComp, AICon);
	if (!AICon || !Tribute || Tribute->IsDead() || Tribute->IsPodiumLocked())
	{
		return EBTNodeResult::Failed;
	}

	FVector Goal = FVector::ZeroVector;
	if (AICon->GetCurrentTacticalState() == ETributeAITacticalState::InvestigateNoise && AICon->HasHeardNoise())
	{
		Goal = AICon->GetLastHeardNoiseLocation();
	}
	else
	{
		Goal = FCornucopiaEQSEvaluator::FindSafeZoneConvergenceLocation(
		    AICon->GetWorld(), Tribute->GetActorLocation(), AICon->GetCurrentSafeZoneRadiusCm(), AICon->GetBotRng(),
		    /*bPreferOuterPerimeter=*/false);
	}

	if (UBlackboardComponent* BB = OwnerComp.GetBlackboardComponent())
	{
		BB->SetValueAsVector(CornucopiaAIBlackboardKeys::MoveDestination, Goal);
	}

	return EBTNodeResult::InProgress;
}

void UBTTask_MoveToSafeZone::TickTask(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/, float /*DeltaSeconds*/)
{
	ATributeAIController* AICon = nullptr;
	ATributeCharacter* Tribute = ResolveControlledTribute(OwnerComp, AICon);
	UBlackboardComponent* BB = OwnerComp.GetBlackboardComponent();
	if (!AICon || !Tribute || !BB || Tribute->IsDead())
	{
		FinishLatentTask(OwnerComp, EBTNodeResult::Failed);
		return;
	}

	const FVector Goal = BB->GetValueAsVector(CornucopiaAIBlackboardKeys::MoveDestination);
	const bool bOutsideZone = BB->GetValueAsBool(CornucopiaAIBlackboardKeys::OutsideSafeZone);

	if (AICon->NavigateTowardLocation(Goal, 300.0f, /*bShouldSprint=*/bOutsideZone))
	{
		if (AICon->GetCurrentTacticalState() == ETributeAITacticalState::InvestigateNoise)
		{
			AICon->ClearHeardNoiseStimulus();
		}
		FinishLatentTask(OwnerComp, EBTNodeResult::Succeeded);
	}
}

EBTNodeResult::Type UBTTask_MoveToSafeZone::AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* /*NodeMemory*/)
{
	if (ATributeAIController* AICon = ResolveTributeAIController(OwnerComp))
	{
		AICon->HaltMovement();
	}
	return EBTNodeResult::Aborted;
}
