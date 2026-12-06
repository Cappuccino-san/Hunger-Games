#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "GA_BlockParry.generated.h"

/**
 * Defensive Block stance & Universal 180 ms Parry Window GAS ability (§2.1 / [M2.03]):
 *  - Immediately opens the 180 ms universal State.ParryWindow (with 0.35 s re-trigger cooldown to prevent spam)
 *  - Activates State.Blocking after 60 ms startup while input is held (mitigates light melee to 0.25x & 0 bleed;
 *    non-parried heavy attacks break block cleanly)
 *  - Successful parry: 0 HP/Poise/Bleed damage, -100% attacker Poise, 1.2 s attacker stagger, +22 defender Stamina,
 *    and 65 ms hit-stop on both combatants
 */
UCLASS()
class CORNUCOPIA_API UGA_BlockParry : public UGameplayAbility
{
	GENERATED_BODY()

public:
	static constexpr float BlockActivationDelaySeconds = 0.060f;
	static constexpr float UniversalParryWindowSeconds = 0.180f;
	static constexpr float ParryRetriggerCooldownSeconds = 0.350f;
	static constexpr float TapParryHoldDurationSeconds = 0.200f;

	UGA_BlockParry();

	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	                                const FGameplayTagContainer* SourceTags = nullptr,
	                                const FGameplayTagContainer* TargetTags = nullptr,
	                                FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	                             const FGameplayAbilityActivationInfo ActivationInfo,
	                             const FGameplayEventData* TriggerEventData) override;

	virtual void InputReleased(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	                           const FGameplayAbilityActivationInfo ActivationInfo) override;

	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	                        const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility,
	                        bool bWasCancelled) override;

	/** Ends an active hold-block cleanly when the player releases RMB. */
	void ReleaseBlockInput();

	/** Returns normalized [0, 1] progress through the 180 ms universal parry window (0 when inactive). */
	float GetParryWindowProgress() const;

private:
	void EnterBlockStance();
	void CloseParryWindow();
	void EndTapParry();

	FTimerHandle BlockStartupTimerHandle;
	FTimerHandle ParryWindowTimerHandle;
	FTimerHandle TapEndTimerHandle;

	double LastParryWindowStartWorldTime = -10.0;
	bool bParryWindowTagApplied = false;
	bool bBlockingTagApplied = false;
	bool bTapParryOnly = false;
};
