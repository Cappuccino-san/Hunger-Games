#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "Core/CornucopiaTypes.h"
#include "Data/CornucopiaDataRows.h"
#include "GA_MeleeAttack.generated.h"

class ATributeCharacter;

/**
 * Directional melee attack GAS ability supporting Light & Heavy swings across all melee archetypes
 * (§2.1 / [M2.03]):
 *  - Light Attack: 180 ms Windup / 120 ms Active / 260 ms Recovery, 30 ms hit-stop (0.08 time dilation)
 *  - Heavy Attack: 420 ms Windup / 160 ms Active / 440 ms Recovery, 1.75x HP dmg, 2.2x Poise dmg,
 *    breaks non-parried block, 45 ms hit-stop (requires Stamina >= 15 per §2.2)
 *  - 6 sub-steps/frame socket melee sweep (weapon_base -> weapon_tip) eliminating high-speed swing tunneling
 *  - Routes every hit through UExecCalc_CombatDamage with bone-zone multipliers, poise break, and bleed stacks
 *  - Triggers 65 ms parry hit-stop + 1.2 s attacker stagger when striking a target in State.ParryWindow
 */
UCLASS()
class CORNUCOPIA_API UGA_MeleeAttack : public UGameplayAbility
{
	GENERATED_BODY()

public:
	// §2.1 Exact Melee Combat Timings
	static constexpr float LightWindupSeconds = 0.180f;
	static constexpr float LightActiveSeconds = 0.120f;
	static constexpr float LightRecoverySeconds = 0.260f;

	static constexpr float HeavyWindupSeconds = 0.420f;
	static constexpr float HeavyActiveSeconds = 0.160f;
	static constexpr float HeavyRecoverySeconds = 0.440f;

	static constexpr float HeavyDamageMultiplier = 1.75f;
	static constexpr float HeavyPoiseMultiplier = 2.20f;
	static constexpr float HeavyBleedMultiplier = 1.25f;
	static constexpr float HeavyStaminaCostMultiplier = 1.50f;

	static constexpr float LightHitStopSeconds = 0.030f;
	static constexpr float HeavyHitStopSeconds = 0.045f;
	static constexpr float ParryHitStopSeconds = 0.065f;
	static constexpr float KillHitStopSeconds = 0.080f;

	static constexpr int32 SubStepsPerFrame = 6;

	UGA_MeleeAttack();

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

	/** Driven every frame during the active swing window by ATributeCharacter::TickCombat to run 6-substep sweeps. */
	void TickActiveSwing(float DeltaSeconds);

	bool IsInActiveSweepWindow() const { return bInActiveWindow; }
	bool IsCurrentAttackHeavy() const { return bIsHeavySwing; }
	EMeleeSwingDirection GetCurrentSwingDirection() const { return ActiveSwingDirection; }
	EMeleeAttackPhase GetCurrentAttackPhase() const { return CurrentAttackPhase; }
	float GetCurrentPhaseAlpha() const;
	float GetNormalizedSwingProgress() const;

private:
	void EnterActiveSweepWindow();
	void ExitActiveSweepWindow();
	void FinishAttackRecovery();
	void ComputeCurrentWeaponSegment(ATributeCharacter* Tribute, float ActiveAlpha, FVector& OutBase,
	                                 FVector& OutTip) const;
	void ProcessSubSteppedSweep(ATributeCharacter* Tribute, const FVector& CurrBase, const FVector& CurrTip);
	void ApplyHitToTarget(ATributeCharacter* Attacker, AActor* TargetActor, const FHitResult& HitResult);
	float ResolveWeaponTempoScale(FName WeaponId, ECornucopiaWeaponArchetype Archetype) const;
	float ResolveArchetypeTempoScale(ECornucopiaWeaponArchetype Archetype) const;
	EMeleeSwingDirection ChooseSwingDirection(const ATributeCharacter* Tribute, ECornucopiaWeaponArchetype Archetype,
	                                          bool bHeavy) const;

	FTimerHandle PhaseTimerHandle;

	FItemDataRow ActiveWeaponRow;
	FName ActiveWeaponId = NAME_None;
	ECornucopiaWeaponArchetype ActiveArchetype = ECornucopiaWeaponArchetype::Unarmed;
	EMeleeSwingDirection ActiveSwingDirection = EMeleeSwingDirection::RightToLeft;
	EMeleeAttackPhase CurrentAttackPhase = EMeleeAttackPhase::None;

	bool bIsHeavySwing = false;
	bool bInActiveWindow = false;
	bool bHasPreviousSweepSample = false;

	float WindupDuration = LightWindupSeconds;
	float ActiveDuration = LightActiveSeconds;
	float RecoveryDuration = LightRecoverySeconds;
	float PhaseElapsedSeconds = 0.0f;
	float ActiveElapsedSeconds = 0.0f;
	float TotalSwingElapsedSeconds = 0.0f;

	FVector PrevWeaponBase = FVector::ZeroVector;
	FVector PrevWeaponTip = FVector::ZeroVector;

	TSet<TWeakObjectPtr<AActor>> HitActorsThisSwing;
};
