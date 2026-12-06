#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "Character/CraftingComponent.h"
#include "GA_FieldCraft.generated.h"

/**
 * Non-pausing Real-Time Field Crafting GAS Ability (§1.1 / §2.5 / [M2.04]):
 *  - Grants State.Crafting while active; never pauses gameplay so the tribute remains vulnerable and mobile.
 *  - Duration scaled by UTributeAttributeSet::CraftDurationScale (e.g. TOK_WovenCord -15%).
 *  - Cancels cleanly without consuming ingredients if the tribute sprints, dodges, attacks, blocks, or takes damage.
 *  - On completion, atomically consumes ingredients and grants OutputItemId x OutputQuantity via UInventoryComponent.
 */
UCLASS()
class CORNUCOPIA_API UGA_FieldCraft : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UGA_FieldCraft();

	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	                                const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags,
	                                FGameplayTagContainer* OptionalRelevantTags) const override;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	                             const FGameplayAbilityActivationInfo ActivationInfo,
	                             const FGameplayEventData* TriggerEventData) override;

	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	                        const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility,
	                        bool bWasCancelled) override;

	/** Driven each frame by ATributeCharacter::TickCombat for real-time progress & sprint/dodge/damage cancel checks.
	 */
	void TickFieldCraft(float DeltaSeconds);

	/** Cancels the craft cleanly with an explicit reason string. */
	void CancelFieldCraft(const FString& Reason);

private:
	void CompleteFieldCraft();

	FNamedCraftRecipeEntry ActiveEntry;
	float EffectiveDurationSeconds = 3.0f;
	float CraftElapsedSeconds = 0.0f;
	double StartWorldTime = 0.0;
	bool bCompleted = false;
	FString CancelReason;
};
