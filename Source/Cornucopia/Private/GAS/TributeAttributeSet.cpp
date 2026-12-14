#include "GAS/TributeAttributeSet.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaModule.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GameplayEffectExtension.h"

UTributeAttributeSet::UTributeAttributeSet()
{
	InitMaxHealth(100.0f);
	InitHealth(100.0f);

	InitMaxStamina(100.0f);
	InitStamina(100.0f);

	InitMaxHydration(100.0f);
	InitHydration(100.0f);

	InitMaxNutrition(100.0f);
	InitNutrition(100.0f);

	InitBodyTemp(DefaultBodyTempC);

	InitMaxPoise(100.0f);
	InitPoise(100.0f);

	InitBleedRate(0.0f);
	InitToxicity(0.0f);

	InitMaxEncumbrance(MaxEncumbranceKg);
	InitEncumbrance(0.0f);

	// Token-targetable scalar baselines (1.0 = neutral, strictly clamped to [0.85, 1.15])
	InitBowDrawStaminaCost(1.0f);
	InitSprintStaminaCost(1.0f);
	InitIncomingBleedRate(1.0f);
	InitCraftDurationScale(1.0f);
	InitHydrationDrainRate(1.0f);
	InitCrouchNoiseRadius(1.0f);
	InitPoiseRegenRate(1.0f);
	InitIncomingToxicityRate(1.0f);

	InitIncomingDamage(0.0f);
	InitIncomingPoiseDamage(0.0f);
	InitIncomingBleedDelta(0.0f);
	InitIncomingToxicityDelta(0.0f);
}

float UTributeAttributeSet::GetEffectiveMaxStamina() const
{
	const float BaseMax = FMath::Max(1.0f, GetMaxStamina());
	return (GetNutrition() < LowNutritionThreshold) ? (BaseMax * 0.85f) : BaseMax;
}

float UTributeAttributeSet::GetEncumbranceRatio() const
{
	const float MaxEnc = FMath::Max(0.01f, GetMaxEncumbrance());
	return FMath::Clamp(GetEncumbrance() / MaxEnc, 0.0f, 1.0f);
}

FGameplayAttribute UTributeAttributeSet::FindTokenTargetAttributeByName(FName AttributeName)
{
	if (AttributeName == FName(TEXT("BowDrawStaminaCost")))
	{
		return GetBowDrawStaminaCostAttribute();
	}
	if (AttributeName == FName(TEXT("SprintStaminaCost")))
	{
		return GetSprintStaminaCostAttribute();
	}
	if (AttributeName == FName(TEXT("IncomingBleedRate")))
	{
		return GetIncomingBleedRateAttribute();
	}
	if (AttributeName == FName(TEXT("CraftDurationScale")))
	{
		return GetCraftDurationScaleAttribute();
	}
	if (AttributeName == FName(TEXT("HydrationDrainRate")))
	{
		return GetHydrationDrainRateAttribute();
	}
	if (AttributeName == FName(TEXT("CrouchNoiseRadius")))
	{
		return GetCrouchNoiseRadiusAttribute();
	}
	if (AttributeName == FName(TEXT("PoiseRegenRate")))
	{
		return GetPoiseRegenRateAttribute();
	}
	if (AttributeName == FName(TEXT("IncomingToxicityRate")))
	{
		return GetIncomingToxicityRateAttribute();
	}
	return FGameplayAttribute();
}

bool UTributeAttributeSet::IsTokenScalarAttribute(const FGameplayAttribute& Attribute)
{
	return Attribute == GetBowDrawStaminaCostAttribute() || Attribute == GetSprintStaminaCostAttribute() ||
	       Attribute == GetIncomingBleedRateAttribute() || Attribute == GetCraftDurationScaleAttribute() ||
	       Attribute == GetHydrationDrainRateAttribute() || Attribute == GetCrouchNoiseRadiusAttribute() ||
	       Attribute == GetPoiseRegenRateAttribute() || Attribute == GetIncomingToxicityRateAttribute();
}

void UTributeAttributeSet::PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue)
{
	Super::PreAttributeChange(Attribute, NewValue);
	ClampAttributeValue(Attribute, NewValue);
}

void UTributeAttributeSet::PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const
{
	Super::PreAttributeBaseChange(Attribute, NewValue);
	ClampAttributeValue(Attribute, NewValue);
}

void UTributeAttributeSet::ClampAttributeValue(const FGameplayAttribute& Attribute, float& NewValue) const
{
	if (Attribute == GetHealthAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.0f, FMath::Max(1.0f, GetMaxHealth()));
	}
	else if (Attribute == GetMaxHealthAttribute())
	{
		NewValue = FMath::Max(1.0f, NewValue);
	}
	else if (Attribute == GetStaminaAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.0f, GetEffectiveMaxStamina());
	}
	else if (Attribute == GetMaxStaminaAttribute())
	{
		NewValue = FMath::Max(1.0f, NewValue);
	}
	else if (Attribute == GetHydrationAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.0f, FMath::Max(1.0f, GetMaxHydration()));
	}
	else if (Attribute == GetNutritionAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.0f, FMath::Max(1.0f, GetMaxNutrition()));
	}
	else if (Attribute == GetBodyTempAttribute())
	{
		NewValue = FMath::Clamp(NewValue, MinBodyTempC, MaxBodyTempC);
	}
	else if (Attribute == GetPoiseAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.0f, FMath::Max(1.0f, GetMaxPoise()));
	}
	else if (Attribute == GetBleedRateAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.0f, MaxBleedRateValue);
	}
	else if (Attribute == GetToxicityAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.0f, MaxToxicityValue);
	}
	else if (Attribute == GetEncumbranceAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.0f, FMath::Max(1.0f, GetMaxEncumbrance()));
	}
	else if (IsTokenScalarAttribute(Attribute))
	{
		// §1.5 Failure Mode #5: strictly clamp every token scalar attribute inside [0.85, 1.15]
		NewValue = FMath::Clamp(NewValue, MinTokenScalar, MaxTokenScalar);
	}
}

FGameplayTag UTributeAttributeSet::ExtractPrimaryDamageTag(const FGameplayEffectModCallbackData& Data)
{
	FGameplayTagContainer AllTags;
	Data.EffectSpec.GetAllAssetTags(AllTags);
	Data.EffectSpec.GetAllGrantedTags(AllTags);

	static const FGameplayTag DamageRoot = FGameplayTag::RequestGameplayTag(FName(TEXT("Damage")), false);
	if (DamageRoot.IsValid())
	{
		for (const FGameplayTag& Tag : AllTags)
		{
			if (Tag.MatchesTag(DamageRoot))
			{
				return Tag;
			}
		}
	}
	return FGameplayTag();
}

void UTributeAttributeSet::SyncStatusTags(UAbilitySystemComponent* ASC) const
{
	if (!ASC)
	{
		return;
	}

	auto SetLooseTagState = [ASC](const FGameplayTag& Tag, bool bShouldHave)
	{
		const bool bHas = ASC->HasMatchingGameplayTag(Tag);
		if (bShouldHave && !bHas)
		{
			ASC->AddLooseGameplayTag(Tag);
		}
		else if (!bShouldHave && bHas)
		{
			ASC->RemoveLooseGameplayTag(Tag);
		}
	};

	SetLooseTagState(CornucopiaTags::State_Bleeding, GetBleedRate() > KINDA_SMALL_NUMBER);
	SetLooseTagState(CornucopiaTags::State_Intoxicated, GetToxicity() > IntoxicatedThreshold);
}

void UTributeAttributeSet::PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data)
{
	Super::PostGameplayEffectExecute(Data);

	UAbilitySystemComponent* TargetASC = &Data.Target;
	UTributeAbilitySystemComponent* TributeASC = Cast<UTributeAbilitySystemComponent>(TargetASC);

	const FGameplayEffectContextHandle& Context = Data.EffectSpec.GetContext();
	AActor* InstigatorActor = Context.GetOriginalInstigator();
	AActor* CauserActor = Context.GetEffectCauser();

	const FGameplayAttribute& ModifiedAttr = Data.EvaluatedData.Attribute;
	bool bStatusTagAttributeChanged = false;

	// 1. Consume IncomingDamage meta-attribute
	if (ModifiedAttr == GetIncomingDamageAttribute())
	{
		const FGameplayTag DamageTag = ExtractPrimaryDamageTag(Data);
		const float DamageApplied = GetIncomingDamage();
		SetIncomingDamage(0.0f);

		if (DamageApplied > 0.0f && !bOutOfHealthBroadcasted)
		{
			const float NewHealth = FMath::Clamp(GetHealth() - DamageApplied, 0.0f, GetMaxHealth());
			SetHealth(NewHealth);

			if (TributeASC)
			{
				TributeASC->NotifyDamageTaken(DamageApplied, DamageTag);
			}

			if (NewHealth <= 0.0f)
			{
				bOutOfHealthBroadcasted = true;
				if (TargetASC)
				{
					TargetASC->RemoveLooseGameplayTag(CornucopiaTags::State_PodiumLocked);
					TargetASC->AddLooseGameplayTag(CornucopiaTags::State_Dead);
				}
				OnOutOfHealth.Broadcast(InstigatorActor, CauserActor, DamageTag, DamageApplied);
			}
		}
	}
	// 2. Direct Health modification
	else if (ModifiedAttr == GetHealthAttribute())
	{
		const float ClampedHealth = FMath::Clamp(GetHealth(), 0.0f, GetMaxHealth());
		SetHealth(ClampedHealth);

		if (ClampedHealth <= 0.0f && !bOutOfHealthBroadcasted)
		{
			const FGameplayTag DamageTag = ExtractPrimaryDamageTag(Data);
			bOutOfHealthBroadcasted = true;
			if (TargetASC)
			{
				TargetASC->RemoveLooseGameplayTag(CornucopiaTags::State_PodiumLocked);
				TargetASC->AddLooseGameplayTag(CornucopiaTags::State_Dead);
			}
			OnOutOfHealth.Broadcast(InstigatorActor, CauserActor, DamageTag, 0.0f);
		}
	}
	// 3. Consume IncomingPoiseDamage meta-attribute
	else if (ModifiedAttr == GetIncomingPoiseDamageAttribute())
	{
		const float PoiseDmg = GetIncomingPoiseDamage();
		SetIncomingPoiseDamage(0.0f);

		if (PoiseDmg > 0.0f && !bOutOfHealthBroadcasted)
		{
			const float NewPoise = FMath::Clamp(GetPoise() - PoiseDmg, 0.0f, GetMaxPoise());
			SetPoise(NewPoise);

			if (TributeASC)
			{
				TributeASC->NotifyPoiseHit();
			}

			if (NewPoise <= 0.0f)
			{
				if (TributeASC)
				{
					TributeASC->TriggerPoiseBrokenState();
				}
				OnPoiseBroken.Broadcast(InstigatorActor);
			}
		}
	}
	// 4. Consume IncomingBleedDelta meta-attribute (clamped by IncomingBleedRate [0.85, 1.15])
	else if (ModifiedAttr == GetIncomingBleedDeltaAttribute())
	{
		bStatusTagAttributeChanged = true;
		const float BleedDelta = GetIncomingBleedDelta();
		SetIncomingBleedDelta(0.0f);

		if (!FMath::IsNearlyZero(BleedDelta))
		{
			const float Scale =
			    (BleedDelta > 0.0f) ? FMath::Clamp(GetIncomingBleedRate(), MinTokenScalar, MaxTokenScalar) : 1.0f;
			SetBleedRate(FMath::Clamp(GetBleedRate() + BleedDelta * Scale, 0.0f, MaxBleedRateValue));
			if (BleedDelta > 0.0f && TributeASC)
			{
				TributeASC->NotifyBleedApplied();
			}
		}
	}
	// 5. Consume IncomingToxicityDelta meta-attribute (clamped by IncomingToxicityRate [0.85, 1.15])
	else if (ModifiedAttr == GetIncomingToxicityDeltaAttribute())
	{
		bStatusTagAttributeChanged = true;
		const float ToxDelta = GetIncomingToxicityDelta();
		SetIncomingToxicityDelta(0.0f);

		if (!FMath::IsNearlyZero(ToxDelta))
		{
			const float Scale =
			    (ToxDelta > 0.0f) ? FMath::Clamp(GetIncomingToxicityRate(), MinTokenScalar, MaxTokenScalar) : 1.0f;
			SetToxicity(FMath::Clamp(GetToxicity() + ToxDelta * Scale, 0.0f, MaxToxicityValue));
		}
	}
	// 6. Clamp primary vitals & detect Stamina exhaustion (0 -> 2.0 s State.Exhausted per §2.2)
	else if (ModifiedAttr == GetStaminaAttribute())
	{
		const float ClampedStamina = FMath::Clamp(GetStamina(), 0.0f, GetEffectiveMaxStamina());
		SetStamina(ClampedStamina);

		if (ClampedStamina <= 0.0f && Data.EvaluatedData.Magnitude < 0.0f)
		{
			if (TributeASC)
			{
				TributeASC->TriggerExhaustedState();
			}
			OnExhausted.Broadcast();
		}
	}
	else if (ModifiedAttr == GetHydrationAttribute())
	{
		SetHydration(FMath::Clamp(GetHydration(), 0.0f, GetMaxHydration()));
	}
	else if (ModifiedAttr == GetNutritionAttribute())
	{
		SetNutrition(FMath::Clamp(GetNutrition(), 0.0f, GetMaxNutrition()));
		// Enforce -15% effective MaxStamina cap immediately if Nutrition crossed below 25
		if (GetStamina() > GetEffectiveMaxStamina())
		{
			SetStamina(GetEffectiveMaxStamina());
		}
	}
	else if (ModifiedAttr == GetBodyTempAttribute())
	{
		SetBodyTemp(FMath::Clamp(GetBodyTemp(), MinBodyTempC, MaxBodyTempC));
	}
	else if (ModifiedAttr == GetPoiseAttribute())
	{
		SetPoise(FMath::Clamp(GetPoise(), 0.0f, GetMaxPoise()));
	}
	else if (ModifiedAttr == GetBleedRateAttribute())
	{
		bStatusTagAttributeChanged = true;
		SetBleedRate(FMath::Clamp(GetBleedRate(), 0.0f, MaxBleedRateValue));
	}
	else if (ModifiedAttr == GetToxicityAttribute())
	{
		bStatusTagAttributeChanged = true;
		SetToxicity(FMath::Clamp(GetToxicity(), 0.0f, MaxToxicityValue));
	}
	else if (ModifiedAttr == GetEncumbranceAttribute())
	{
		SetEncumbrance(FMath::Clamp(GetEncumbrance(), 0.0f, GetMaxEncumbrance()));
	}
	else if (IsTokenScalarAttribute(ModifiedAttr))
	{
		// §1.5 Failure Mode #5: enforce strict [0.85, 1.15] scalar modifier bounds even for instant/override GEs
		const float CurrentVal = ModifiedAttr.GetNumericValue(this);
		const float ClampedVal = FMath::Clamp(CurrentVal, MinTokenScalar, MaxTokenScalar);
		if (!FMath::IsNearlyEqual(CurrentVal, ClampedVal))
		{
			if (FGameplayAttributeData* AttrData = ModifiedAttr.GetGameplayAttributeData(this))
			{
				AttrData->SetBaseValue(ClampedVal);
				AttrData->SetCurrentValue(ClampedVal);
			}
		}
	}

	if (bStatusTagAttributeChanged)
	{
		SyncStatusTags(TargetASC);
	}
}
