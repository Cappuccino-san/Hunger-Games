#pragma once

#include "CoreMinimal.h"
#include "GameplayEffectExecutionCalculation.h"
#include "ExecCalc_CombatDamage.generated.h"

/**
 * Authoritative GAS ExecutionCalculation for all combat, ballistic, hazard, and survival damage
 * (§1.1 / §2.1 / §2.2 / [M2.01]):
 *  - Bone hit-zone multipliers: Head 2.2x, Torso 1.0x, Limbs 0.70x
 *  - State.PoiseBroken vulnerability: 1.5x incoming melee damage
 *  - State.ParryWindow universal parry mitigation: 0 HP damage on melee
 *  - State.Blocking mitigation: 0.25x light melee HP damage; heavy melee breaks non-parried block
 *  - Outputs IncomingDamage, IncomingPoiseDamage, IncomingBleedDelta, IncomingToxicityDelta
 */
UCLASS()
class CORNUCOPIA_API UExecCalc_CombatDamage : public UGameplayEffectExecutionCalculation
{
	GENERATED_BODY()

public:
	static constexpr float HeadBoneMultiplier = 2.2f;
	static constexpr float TorsoBoneMultiplier = 1.0f;
	static constexpr float LimbBoneMultiplier = 0.70f;
	static constexpr float PoiseBrokenMeleeMultiplier = 1.5f;
	static constexpr float LightBlockDamageMultiplier = 0.25f;

	UExecCalc_CombatDamage();

	virtual void Execute_Implementation(const FGameplayEffectCustomExecutionParameters& ExecutionParams,
	                                    FGameplayEffectCustomExecutionOutput& OutExecutionOutput) const override;

	/** Resolves a skeletal bone name into §2.1 bone-zone damage multiplier (Head 2.2x / Torso 1.0x / Limbs 0.70x). */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Combat")
	static float GetBoneZoneMultiplier(FName HitBoneName);
};
