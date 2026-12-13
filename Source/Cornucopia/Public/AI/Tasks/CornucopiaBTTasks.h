#pragma once

#include "CoreMinimal.h"
#include "BehaviorTree/BTDecorator.h"
#include "BehaviorTree/BTService.h"
#include "BehaviorTree/BTTaskNode.h"
#include "AI/TributeAIController.h"
#include "CornucopiaBTTasks.generated.h"

/**
 * Clean C++ Behavior Tree Decorator ([M3.02]): guards a branch by matching ATributeAIController's
 * evaluated ETributeAITacticalState (usable in both runtime C++ BT and authored BT_TributeMain.uasset).
 */
UCLASS()
class CORNUCOPIA_API UBTDecorator_TacticalState : public UBTDecorator
{
	GENERATED_BODY()

public:
	UBTDecorator_TacticalState();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|AI")
	ETributeAITacticalState RequiredState = ETributeAITacticalState::MoveToSafeZone;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|AI")
	bool bAllowSecondaryState = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|AI",
	          meta = (EditCondition = "bAllowSecondaryState"))
	ETributeAITacticalState SecondaryState = ETributeAITacticalState::MoveToSafeZone;

	virtual FString GetStaticDescription() const override;

protected:
	virtual bool CalculateRawConditionValue(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) const override;
	virtual void OnBecomeRelevant(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual void OnCeaseRelevant(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	EBlackboardNotificationResult OnBlackboardKeyValueChange(const UBlackboardComponent& Blackboard,
	                                                         FBlackboard::FKey ChangedKeyID);
};

/**
 * Root Behavior Tree Service ([M3.02]): evaluates perception, vitals, inventory, safe-zone distance, and opening-rush
 * personality on a clean cadence to update Blackboard tactical state & targets.
 */
UCLASS()
class CORNUCOPIA_API UBTService_TributeTacticalEval : public UBTService
{
	GENERATED_BODY()

public:
	static constexpr float Tier0EvalIntervalSeconds = 0.20f;
	static constexpr float Tier1EvalIntervalSeconds = 0.50f;

	UBTService_TributeTacticalEval();

	virtual uint16 GetInstanceMemorySize() const override;

protected:
	virtual void TickNode(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;
};

/**
 * Holds the tribute safely centered on its assigned APodiumActor during the -60 s -> 0 s countdown lock
 * so AI tributes never trigger step-off landmine detonation before T = 0.
 */
UCLASS()
class CORNUCOPIA_API UBTTask_HoldPodium : public UBTTaskNode
{
	GENERATED_BODY()

public:
	UBTTask_HoldPodium();

	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual void TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;
};

/**
 * Opening-rush Cornucopia decision & loot reservation task (§1.1 / §1.5 #3 / [M3.02]):
 *  - Bold tributes (RiskTolerance >= 0.45) reserve an uncontested Cornucopia item (<= 2 bots/item) via
 *    ACornucopiaGenerator, sprint in, collect via UInventoryComponent::PickupWorldLoot(), and immediately re-query
 *    or disengage if claimed/saturated.
 *  - Cautious tributes (RiskTolerance < 0.45) bolt outward to outer biome perimeter waypoints at T = 0.
 */
UCLASS()
class CORNUCOPIA_API UBTTask_EvaluateCornucopiaRush : public UBTTaskNode
{
	GENERATED_BODY()

public:
	UBTTask_EvaluateCornucopiaRush();

	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual void TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;
	virtual EBTNodeResult::Type AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
};

/**
 * General scavenging task: moves to the best unreserved world ALootPickupActor and collects it via
 * UInventoryComponent::PickupWorldLoot() (equipping weapons automatically if unarmed).
 */
UCLASS()
class CORNUCOPIA_API UBTTask_ScavengeLoot : public UBTTaskNode
{
	GENERATED_BODY()

public:
	UBTTask_ScavengeLoot();

	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual void TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;
	virtual EBTNodeResult::Type AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
};

/**
 * Tactical GAS combat execution task ([M3.02]):
 *  - Equips optimal carried weapon for engagement range (Recurve Bow / Sling at range, Knife/Spear/Hatchet close).
 *  - Executes GAS melee light/heavy swings (UGA_MeleeAttack), reactive 180 ms block/parry (UGA_BlockParry),
 *    evasive dodge (UGA_Dodge), and full ballistic bow/sling draw-and-release (UGA_RangedBow).
 */
UCLASS()
class CORNUCOPIA_API UBTTask_CombatEngage : public UBTTaskNode
{
	GENERATED_BODY()

public:
	UBTTask_CombatEngage();

	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual void TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;
	virtual EBTNodeResult::Type AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual uint16 GetInstanceMemorySize() const override;
};

/**
 * Tactical disengage / cover-seeking task when low HP or unarmed against an armed enemy.
 */
UCLASS()
class CORNUCOPIA_API UBTTask_SeekCoverOrFlee : public UBTTaskNode
{
	GENERATED_BODY()

public:
	UBTTask_SeekCoverOrFlee();

	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual void TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;
	virtual EBTNodeResult::Type AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
};

/**
 * Survival item consumption task: halts sprint and activates UGA_ConsumeItem for bandages (bleed/HP),
 * purified water (hydration), rations (nutrition), or antidotes (toxicity).
 */
UCLASS()
class CORNUCOPIA_API UBTTask_ConsumeSurvivalItem : public UBTTaskNode
{
	GENERATED_BODY()

public:
	UBTTask_ConsumeSurvivalItem();

	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual void TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;
	virtual EBTNodeResult::Type AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
};

/**
 * Survival water-seeking & boiling task (§1.1 / [M3.02]): navigates to nearest river/shallow water bank,
 * collects or drinks untreated water, and initiates RCP_BoiledWater when branch + fire source are available.
 */
UCLASS()
class CORNUCOPIA_API UBTTask_SeekWaterAndBoil : public UBTTaskNode
{
	GENERATED_BODY()

public:
	UBTTask_SeekWaterAndBoil();

	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual void TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;
	virtual EBTNodeResult::Type AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
};

/**
 * Non-pausing field crafting task (§1.1 / [M3.02]): halts sprint and executes UCraftingComponent / UGA_FieldCraft
 * for urgent survival/gear recipes (RCP_Bandage, RCP_BoiledWater, RCP_ImprovisedSpear, RCP_Arrows, RCP_HerbAntidote).
 */
UCLASS()
class CORNUCOPIA_API UBTTask_CraftItem : public UBTTaskNode
{
	GENERATED_BODY()

public:
	UBTTask_CraftItem();

	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual void TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;
	virtual EBTNodeResult::Type AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
};

/**
 * Safe-zone convergence & connected biome patrol task (and heard-noise investigation).
 */
UCLASS()
class CORNUCOPIA_API UBTTask_MoveToSafeZone : public UBTTaskNode
{
	GENERATED_BODY()

public:
	UBTTask_MoveToSafeZone();

	virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
	virtual void TickTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;
	virtual EBTNodeResult::Type AbortTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;
};
