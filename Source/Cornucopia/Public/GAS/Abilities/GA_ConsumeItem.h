#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "Data/CornucopiaDataRows.h"
#include "GA_ConsumeItem.generated.h"

/**
 * Non-pausing survival item consumption GAS Ability (§1.1 / §2.2 / [M2.04]):
 *  - Handles water canteens (CONS_WaterPurified, CONS_WaterUntreated with Quarter Quell toxicity roll),
 *    Capitol rations (CONS_RationPack), bandages (MED_Bandage -> restores HP & clears 100% BleedRate),
 *    Sponsor Antidotes (MED_AntidoteVial -> clears Toxicity), and Bitterroot Herb.
 *  - Runs in real time without pausing gameplay; cancels cleanly if sprinting, dodging, or taking damage.
 */
UCLASS()
class CORNUCOPIA_API UGA_ConsumeItem : public UGameplayAbility
{
	GENERATED_BODY()

public:
	static constexpr float DefaultConsumeDurationSeconds = 0.75f;
	static constexpr float BandageConsumeDurationSeconds = 1.15f;

	UGA_ConsumeItem();

	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	                                const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags,
	                                FGameplayTagContainer* OptionalRelevantTags) const override;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	                             const FGameplayAbilityActivationInfo ActivationInfo,
	                             const FGameplayEventData* TriggerEventData) override;

	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	                        const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility,
	                        bool bWasCancelled) override;

	/** Driven by ATributeCharacter::TickCombat for smooth real-time progress & damage/sprint/dodge cancellation. */
	void TickConsume(float DeltaSeconds);

	float GetConsumeProgress() const
	{
		return (TotalConsumeDuration > KINDA_SMALL_NUMBER)
		           ? FMath::Clamp(ConsumeElapsedSeconds / TotalConsumeDuration, 0.0f, 1.0f)
		           : 0.0f;
	}

	float GetRemainingSeconds() const { return FMath::Max(0.0f, TotalConsumeDuration - ConsumeElapsedSeconds); }
	FName GetActiveItemId() const { return ActiveItemId; }
	const FString& GetActiveDisplayName() const { return ActiveItemRow.DisplayName; }

private:
	void CompleteConsumption();

	FName ActiveItemId = NAME_None;
	FItemDataRow ActiveItemRow;
	float TotalConsumeDuration = DefaultConsumeDurationSeconds;
	float ConsumeElapsedSeconds = 0.0f;
	double StartWorldTime = 0.0;
	bool bCompleted = false;
};
