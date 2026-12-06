#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "GA_Dodge.generated.h"

/**
 * Directional combat evade / dodge GAS ability with invulnerability frames ([M2.03]):
 *  - Grants State.Dodging i-frames for 240 ms (evades melee & ballistic damage in UExecCalc_CombatDamage)
 *  - Applies a crisp 760 cm/s horizontal dodge impulse in current movement/camera direction over 0.40 s
 *  - Consumes 16.0 Stamina (blocked while State.Exhausted or Stamina < 16) with 0.55 s cooldown
 */
UCLASS()
class CORNUCOPIA_API UGA_Dodge : public UGameplayAbility
{
	GENERATED_BODY()

public:
	static constexpr float DodgeTotalDurationSeconds = 0.40f;
	static constexpr float DodgeIFrameDurationSeconds = 0.24f;
	static constexpr float DodgeCooldownSeconds = 0.55f;
	static constexpr float DodgeStaminaCost = 16.0f;
	static constexpr float DodgeSpeedCmPerSec = 760.0f;

	UGA_Dodge();

	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	                                const FGameplayTagContainer* SourceTags = nullptr,
	                                const FGameplayTagContainer* TargetTags = nullptr,
	                                FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	                             const FGameplayAbilityActivationInfo ActivationInfo,
	                             const FGameplayEventData* TriggerEventData) override;

	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	                        const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility,
	                        bool bWasCancelled) override;

	void TickDodge(float DeltaSeconds);

private:
	void EndIFrames();
	void FinishDodge();

	FTimerHandle IFrameTimerHandle;
	FTimerHandle DodgeEndTimerHandle;

	FVector DodgeDirection = FVector::ForwardVector;
	float DodgeElapsedSeconds = 0.0f;
	double LastDodgeWorldTime = -10.0;
	bool bIFrameTagActive = false;
};
