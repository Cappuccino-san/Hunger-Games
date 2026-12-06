#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemComponent.h"
#include "AttributeSet.h"
#include "GameplayTagContainer.h"
#include "TributeAttributeSet.generated.h"

#define CORNUCOPIA_ATTRIBUTE_ACCESSORS(ClassName, PropertyName)                                                        \
	GAMEPLAYATTRIBUTE_PROPERTY_GETTER(ClassName, PropertyName)                                                         \
	GAMEPLAYATTRIBUTE_VALUE_GETTER(PropertyName)                                                                       \
	GAMEPLAYATTRIBUTE_VALUE_SETTER(PropertyName)                                                                       \
	GAMEPLAYATTRIBUTE_VALUE_INITTER(PropertyName)

DECLARE_MULTICAST_DELEGATE_FourParams(FOnTributeOutOfHealth, AActor* /*Instigator*/, AActor* /*Causer*/,
                                      const FGameplayTag& /*DamageSourceTag*/, float /*LethalDamage*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnTributePoiseBroken, AActor* /*Instigator*/);
DECLARE_MULTICAST_DELEGATE(FOnTributeExhausted);

/**
 * Authoritative GAS AttributeSet for all Tributes (§2.2 / §1.5 #5 / [M2.01]):
 *  - 9 Primary Vitals & Combat Attributes:
 *    Health [0, 100], Stamina [0, 100], Hydration [0, 100], Nutrition [0, 100],
 *    BodyTemp [32, 42 deg C], Poise [0, 100], BleedRate [0, 15], Toxicity [0, 100], Encumbrance [0, 30 kg]
 *  - 8 Token-Targetable Scalar Modifiers strictly clamped within [0.85, 1.15] (DT_TributeTokens.csv)
 *  - 4 Meta-Attributes (IncomingDamage, IncomingPoiseDamage, IncomingBleedDelta, IncomingToxicityDelta)
 */
UCLASS()
class CORNUCOPIA_API UTributeAttributeSet : public UAttributeSet
{
	GENERATED_BODY()

public:
	// §2.2 Hard Bounds & Thresholds
	static constexpr float MinBodyTempC = 32.0f;
	static constexpr float DefaultBodyTempC = 37.0f;
	static constexpr float MaxBodyTempC = 42.0f;
	static constexpr float HypothermiaThresholdC = 35.0f;
	static constexpr float HeatstrokeThresholdC = 39.5f;

	static constexpr float MaxBleedRateValue = 15.0f;
	static constexpr float MaxToxicityValue = 100.0f;
	static constexpr float IntoxicatedThreshold = 20.0f;
	static constexpr float MaxEncumbranceKg = 30.0f;

	static constexpr float LowHydrationThreshold = 30.0f;
	static constexpr float LowNutritionThreshold = 25.0f;
	static constexpr float MinSprintStaminaThreshold = 15.0f;

	// §1.5 Failure Mode #5: Strict [0.85, 1.15] scalar clamp on all Tribute Token modifier attributes
	static constexpr float MinTokenScalar = 0.85f;
	static constexpr float MaxTokenScalar = 1.15f;

	UTributeAttributeSet();

	virtual void PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue) override;
	virtual void PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const override;
	virtual void PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data) override;

	/** Resolves a DT_TributeTokens.csv TargetAttribute name into its corresponding FGameplayAttribute. */
	static FGameplayAttribute FindTokenTargetAttributeByName(FName AttributeName);

	/** Returns true if Attribute is one of the 8 Tribute Token scalar modifiers strictly clamped to [0.85, 1.15]. */
	static bool IsTokenScalarAttribute(const FGameplayAttribute& Attribute);

	/** Effective MaxStamina factoring §2.2 Nutrition < 25 (-15% MaxStamina) threshold penalty. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Attributes")
	float GetEffectiveMaxStamina() const;

	/** Normalized encumbrance [0, 1] = Encumbrance / MaxEncumbrance (30 kg). */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Attributes")
	float GetEncumbranceRatio() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Attributes")
	bool IsHypothermic() const { return GetBodyTemp() < HypothermiaThresholdC; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Attributes")
	bool IsHeatstroked() const { return GetBodyTemp() > HeatstrokeThresholdC; }

	// =========================================================================
	// Primary Vitals & Combat Attributes (§2.2)
	// =========================================================================
	UPROPERTY(BlueprintReadOnly, Category = "Cornucopia|Attributes|Vitals")
	FGameplayAttributeData Health;
	CORNUCOPIA_ATTRIBUTE_ACCESSORS(UTributeAttributeSet, Health)

	UPROPERTY(BlueprintReadOnly, Category = "Cornucopia|Attributes|Vitals")
	FGameplayAttributeData MaxHealth;
	CORNUCOPIA_ATTRIBUTE_ACCESSORS(UTributeAttributeSet, MaxHealth)

	UPROPERTY(BlueprintReadOnly, Category = "Cornucopia|Attributes|Vitals")
	FGameplayAttributeData Stamina;
	CORNUCOPIA_ATTRIBUTE_ACCESSORS(UTributeAttributeSet, Stamina)

	UPROPERTY(BlueprintReadOnly, Category = "Cornucopia|Attributes|Vitals")
	FGameplayAttributeData MaxStamina;
	CORNUCOPIA_ATTRIBUTE_ACCESSORS(UTributeAttributeSet, MaxStamina)

	UPROPERTY(BlueprintReadOnly, Category = "Cornucopia|Attributes|Vitals")
	FGameplayAttributeData Hydration;
	CORNUCOPIA_ATTRIBUTE_ACCESSORS(UTributeAttributeSet, Hydration)

	UPROPERTY(BlueprintReadOnly, Category = "Cornucopia|Attributes|Vitals")
	FGameplayAttributeData MaxHydration;
	CORNUCOPIA_ATTRIBUTE_ACCESSORS(UTributeAttributeSet, MaxHydration)

	UPROPERTY(BlueprintReadOnly, Category = "Cornucopia|Attributes|Vitals")
	FGameplayAttributeData Nutrition;
	CORNUCOPIA_ATTRIBUTE_ACCESSORS(UTributeAttributeSet, Nutrition)

	UPROPERTY(BlueprintReadOnly, Category = "Cornucopia|Attributes|Vitals")
	FGameplayAttributeData MaxNutrition;
	CORNUCOPIA_ATTRIBUTE_ACCESSORS(UTributeAttributeSet, MaxNutrition)

	UPROPERTY(BlueprintReadOnly, Category = "Cornucopia|Attributes|Vitals")
	FGameplayAttributeData BodyTemp;
	CORNUCOPIA_ATTRIBUTE_ACCESSORS(UTributeAttributeSet, BodyTemp)

	UPROPERTY(BlueprintReadOnly, Category = "Cornucopia|Attributes|Combat")
	FGameplayAttributeData Poise;
	CORNUCOPIA_ATTRIBUTE_ACCESSORS(UTributeAttributeSet, Poise)

	UPROPERTY(BlueprintReadOnly, Category = "Cornucopia|Attributes|Combat")
	FGameplayAttributeData MaxPoise;
	CORNUCOPIA_ATTRIBUTE_ACCESSORS(UTributeAttributeSet, MaxPoise)

	UPROPERTY(BlueprintReadOnly, Category = "Cornucopia|Attributes|Status")
	FGameplayAttributeData BleedRate;
	CORNUCOPIA_ATTRIBUTE_ACCESSORS(UTributeAttributeSet, BleedRate)

	UPROPERTY(BlueprintReadOnly, Category = "Cornucopia|Attributes|Status")
	FGameplayAttributeData Toxicity;
	CORNUCOPIA_ATTRIBUTE_ACCESSORS(UTributeAttributeSet, Toxicity)

	UPROPERTY(BlueprintReadOnly, Category = "Cornucopia|Attributes|Inventory")
	FGameplayAttributeData Encumbrance;
	CORNUCOPIA_ATTRIBUTE_ACCESSORS(UTributeAttributeSet, Encumbrance)

	UPROPERTY(BlueprintReadOnly, Category = "Cornucopia|Attributes|Inventory")
	FGameplayAttributeData MaxEncumbrance;
	CORNUCOPIA_ATTRIBUTE_ACCESSORS(UTributeAttributeSet, MaxEncumbrance)

	// =========================================================================
	// Token-Targetable Scalar Modifiers (strictly clamped to [0.85, 1.15])
	// =========================================================================
	UPROPERTY(BlueprintReadOnly, Category = "Cornucopia|Attributes|Modifiers")
	FGameplayAttributeData BowDrawStaminaCost;
	CORNUCOPIA_ATTRIBUTE_ACCESSORS(UTributeAttributeSet, BowDrawStaminaCost)

	UPROPERTY(BlueprintReadOnly, Category = "Cornucopia|Attributes|Modifiers")
	FGameplayAttributeData SprintStaminaCost;
	CORNUCOPIA_ATTRIBUTE_ACCESSORS(UTributeAttributeSet, SprintStaminaCost)

	UPROPERTY(BlueprintReadOnly, Category = "Cornucopia|Attributes|Modifiers")
	FGameplayAttributeData IncomingBleedRate;
	CORNUCOPIA_ATTRIBUTE_ACCESSORS(UTributeAttributeSet, IncomingBleedRate)

	UPROPERTY(BlueprintReadOnly, Category = "Cornucopia|Attributes|Modifiers")
	FGameplayAttributeData CraftDurationScale;
	CORNUCOPIA_ATTRIBUTE_ACCESSORS(UTributeAttributeSet, CraftDurationScale)

	UPROPERTY(BlueprintReadOnly, Category = "Cornucopia|Attributes|Modifiers")
	FGameplayAttributeData HydrationDrainRate;
	CORNUCOPIA_ATTRIBUTE_ACCESSORS(UTributeAttributeSet, HydrationDrainRate)

	UPROPERTY(BlueprintReadOnly, Category = "Cornucopia|Attributes|Modifiers")
	FGameplayAttributeData CrouchNoiseRadius;
	CORNUCOPIA_ATTRIBUTE_ACCESSORS(UTributeAttributeSet, CrouchNoiseRadius)

	UPROPERTY(BlueprintReadOnly, Category = "Cornucopia|Attributes|Modifiers")
	FGameplayAttributeData PoiseRegenRate;
	CORNUCOPIA_ATTRIBUTE_ACCESSORS(UTributeAttributeSet, PoiseRegenRate)

	UPROPERTY(BlueprintReadOnly, Category = "Cornucopia|Attributes|Modifiers")
	FGameplayAttributeData IncomingToxicityRate;
	CORNUCOPIA_ATTRIBUTE_ACCESSORS(UTributeAttributeSet, IncomingToxicityRate)

	// =========================================================================
	// Meta-Attributes (Instant Execution Channels — Reset to 0 After Consume)
	// =========================================================================
	UPROPERTY(BlueprintReadOnly, Category = "Cornucopia|Attributes|Meta")
	FGameplayAttributeData IncomingDamage;
	CORNUCOPIA_ATTRIBUTE_ACCESSORS(UTributeAttributeSet, IncomingDamage)

	UPROPERTY(BlueprintReadOnly, Category = "Cornucopia|Attributes|Meta")
	FGameplayAttributeData IncomingPoiseDamage;
	CORNUCOPIA_ATTRIBUTE_ACCESSORS(UTributeAttributeSet, IncomingPoiseDamage)

	UPROPERTY(BlueprintReadOnly, Category = "Cornucopia|Attributes|Meta")
	FGameplayAttributeData IncomingBleedDelta;
	CORNUCOPIA_ATTRIBUTE_ACCESSORS(UTributeAttributeSet, IncomingBleedDelta)

	UPROPERTY(BlueprintReadOnly, Category = "Cornucopia|Attributes|Meta")
	FGameplayAttributeData IncomingToxicityDelta;
	CORNUCOPIA_ATTRIBUTE_ACCESSORS(UTributeAttributeSet, IncomingToxicityDelta)

	// =========================================================================
	// Native Events
	// =========================================================================
	mutable FOnTributeOutOfHealth OnOutOfHealth;
	mutable FOnTributePoiseBroken OnPoiseBroken;
	mutable FOnTributeExhausted OnExhausted;

private:
	void ClampAttributeValue(const FGameplayAttribute& Attribute, float& NewValue) const;
	void SyncStatusTags(UAbilitySystemComponent* ASC) const;
	static FGameplayTag ExtractPrimaryDamageTag(const FGameplayEffectModCallbackData& Data);

	bool bOutOfHealthBroadcasted = false;
};
