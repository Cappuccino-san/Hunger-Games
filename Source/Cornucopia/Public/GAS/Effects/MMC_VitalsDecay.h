#pragma once

#include "CoreMinimal.h"
#include "GameplayEffectExecutionCalculation.h"
#include "GameplayModMagnitudeCalculation.h"
#include "GameplayTagContainer.h"
#include "MMC_VitalsDecay.generated.h"

class ATributeCharacter;
class UTributeAbilitySystemComponent;
class UTributeAttributeSet;

/**
 * Base UGameplayModMagnitudeCalculation for Project Cornucopia survival vitals (§2.2 / [M2.01]).
 * Provides shared biome/encumbrance/sprint evaluation helpers consumed by each per-vital MMC subclass
 * and UExecCalc_VitalsAttrition inside the periodic 0.25 s Vitals Decay GameplayEffect.
 */
UCLASS()
class CORNUCOPIA_API UMMC_VitalsDecay : public UGameplayModMagnitudeCalculation
{
	GENERATED_BODY()

public:
	static constexpr float BaseHydrationDrainPerSec = 0.14f;
	static constexpr float BaseNutritionDrainPerSec = 0.085f;
	static constexpr float BodyTempConvergenceRatePerSec = 0.04f;
	static constexpr float BaseStaminaRegenPerSec = 18.0f;
	static constexpr float BaseSprintStaminaDrainPerSec = 11.0f;
	static constexpr float BasePoiseRegenPerSec = 22.0f;
	static constexpr float BaseBleedNaturalDecayPerSec = 0.05f;
	static constexpr float BaseToxicityClearancePerSec = 0.25f;
	static constexpr float DehydrationDamagePerSec = 1.2f;
	static constexpr float StarvationDamagePerSec = 0.75f;
	static constexpr float ToxicityDamageScalePerPoint = 0.04f;

	virtual float CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const override;

protected:
	static bool ResolveVitalsContext(const FGameplayEffectSpec& Spec, UTributeAbilitySystemComponent*& OutASC,
	                                 const UTributeAttributeSet*& OutAttrs, ATributeCharacter*& OutTribute,
	                                 float& OutPeriodSeconds);

	static bool IsVitalsDecayPaused(const UTributeAbilitySystemComponent* ASC);
	static bool IsTributeActivelySprinting(const ATributeCharacter* Tribute, const UTributeAbilitySystemComponent* ASC);
	static float ComputeTargetBodyTempC(float BiomeAmbientTempC, float ClothingModC, float FireProximityC);
};

UCLASS()
class CORNUCOPIA_API UMMC_HydrationDecay : public UMMC_VitalsDecay
{
	GENERATED_BODY()

public:
	virtual float CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const override;
};

UCLASS()
class CORNUCOPIA_API UMMC_NutritionDecay : public UMMC_VitalsDecay
{
	GENERATED_BODY()

public:
	virtual float CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const override;
};

UCLASS()
class CORNUCOPIA_API UMMC_BodyTempDelta : public UMMC_VitalsDecay
{
	GENERATED_BODY()

public:
	virtual float CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const override;
};

UCLASS()
class CORNUCOPIA_API UMMC_StaminaDelta : public UMMC_VitalsDecay
{
	GENERATED_BODY()

public:
	virtual float CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const override;
};

UCLASS()
class CORNUCOPIA_API UMMC_PoiseRegen : public UMMC_VitalsDecay
{
	GENERATED_BODY()

public:
	virtual float CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const override;
};

UCLASS()
class CORNUCOPIA_API UMMC_BleedDecay : public UMMC_VitalsDecay
{
	GENERATED_BODY()

public:
	virtual float CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const override;
};

UCLASS()
class CORNUCOPIA_API UMMC_ToxicityClearance : public UMMC_VitalsDecay
{
	GENERATED_BODY()

public:
	virtual float CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const override;
};

/**
 * Periodic GAS ExecutionCalculation converting active BleedRate, zero Hydration, zero Nutrition,
 * and Toxicity (> 20) into exact §2.2 survival attrition DPS routed with Damage.Survival.* tags.
 */
UCLASS()
class CORNUCOPIA_API UExecCalc_VitalsAttrition : public UGameplayEffectExecutionCalculation
{
	GENERATED_BODY()

public:
	virtual void Execute_Implementation(const FGameplayEffectCustomExecutionParameters& ExecutionParams,
	                                    FGameplayEffectCustomExecutionOutput& OutExecutionOutput) const override;
};
