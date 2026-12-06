#include "GAS/Effects/ExecCalc_CombatDamage.h"
#include "AbilitySystemComponent.h"
#include "Core/CornucopiaGameplayTags.h"
#include "GAS/TributeAttributeSet.h"

struct FCornucopiaDamageStatics
{
	DECLARE_ATTRIBUTE_CAPTUREDEF(IncomingBleedRate);
	DECLARE_ATTRIBUTE_CAPTUREDEF(IncomingToxicityRate);

	FCornucopiaDamageStatics()
	{
		DEFINE_ATTRIBUTE_CAPTUREDEF(UTributeAttributeSet, IncomingBleedRate, Target, false);
		DEFINE_ATTRIBUTE_CAPTUREDEF(UTributeAttributeSet, IncomingToxicityRate, Target, false);
	}
};

static const FCornucopiaDamageStatics& CornucopiaDamageStatics()
{
	static FCornucopiaDamageStatics Statics;
	return Statics;
}

UExecCalc_CombatDamage::UExecCalc_CombatDamage()
{
	RelevantAttributesToCapture.Add(CornucopiaDamageStatics().IncomingBleedRateDef);
	RelevantAttributesToCapture.Add(CornucopiaDamageStatics().IncomingToxicityRateDef);
}

float UExecCalc_CombatDamage::GetBoneZoneMultiplier(FName HitBoneName)
{
	if (HitBoneName.IsNone())
	{
		return TorsoBoneMultiplier;
	}

	const FString BoneLower = HitBoneName.ToString().ToLower();
	if (BoneLower.Contains(TEXT("head")) || BoneLower.Contains(TEXT("neck")))
	{
		return HeadBoneMultiplier;
	}
	if (BoneLower.Contains(TEXT("arm")) || BoneLower.Contains(TEXT("hand")) || BoneLower.Contains(TEXT("clavicle")) ||
	    BoneLower.Contains(TEXT("thigh")) || BoneLower.Contains(TEXT("calf")) || BoneLower.Contains(TEXT("foot")) ||
	    BoneLower.Contains(TEXT("leg")) || BoneLower.Contains(TEXT("ball")))
	{
		return LimbBoneMultiplier;
	}
	return TorsoBoneMultiplier;
}

void UExecCalc_CombatDamage::Execute_Implementation(const FGameplayEffectCustomExecutionParameters& ExecutionParams,
                                                    FGameplayEffectCustomExecutionOutput& OutExecutionOutput) const
{
	const FGameplayEffectSpec& Spec = ExecutionParams.GetOwningSpec();
	UAbilitySystemComponent* TargetASC = ExecutionParams.GetTargetAbilitySystemComponent();
	if (!TargetASC || TargetASC->HasMatchingGameplayTag(CornucopiaTags::State_Dead))
	{
		return;
	}

	FGameplayTagContainer AssetTags;
	Spec.GetAllAssetTags(AssetTags);

	const bool bIsMeleeLight = AssetTags.HasTag(CornucopiaTags::Damage_Melee_Light);
	const bool bIsMeleeHeavy = AssetTags.HasTag(CornucopiaTags::Damage_Melee_Heavy);
	const bool bIsMelee = bIsMeleeLight || bIsMeleeHeavy;

	float BaseDamage = FMath::Max(0.0f, Spec.GetSetByCallerMagnitude(CornucopiaTags::Data_Damage_Base, false, 0.0f));
	float PoiseDamage = FMath::Max(0.0f, Spec.GetSetByCallerMagnitude(CornucopiaTags::Data_Damage_Poise, false, 0.0f));
	float BleedApply = FMath::Max(0.0f, Spec.GetSetByCallerMagnitude(CornucopiaTags::Data_Damage_Bleed, false, 0.0f));
	float ToxicityApply =
	    FMath::Max(0.0f, Spec.GetSetByCallerMagnitude(CornucopiaTags::Data_Damage_Toxicity, false, 0.0f));
	const float BoneMultiplier =
	    FMath::Clamp(Spec.GetSetByCallerMagnitude(CornucopiaTags::Data_Damage_BoneMultiplier, false, 1.0f), 0.5f, 2.5f);

	// 1. Universal 180 ms Parry Window (§2.1): 0 HP/Bleed/Poise damage on melee hits
	if (bIsMelee && TargetASC->HasMatchingGameplayTag(CornucopiaTags::State_ParryWindow))
	{
		BaseDamage = 0.0f;
		PoiseDamage = 0.0f;
		BleedApply = 0.0f;
	}
	else
	{
		// 2. Apply bone-zone multiplier (Head 2.2x, Torso 1.0x, Limbs 0.70x)
		BaseDamage *= BoneMultiplier;

		// 3. State.Blocking mitigation (light melee mitigated; heavy melee breaks non-parried block per §2.1)
		if (bIsMeleeLight && TargetASC->HasMatchingGameplayTag(CornucopiaTags::State_Blocking))
		{
			BaseDamage *= LightBlockDamageMultiplier;
			BleedApply = 0.0f;
		}

		// 4. State.PoiseBroken vulnerability (§2.2): 1.5x incoming melee damage
		if (bIsMelee && TargetASC->HasMatchingGameplayTag(CornucopiaTags::State_PoiseBroken))
		{
			BaseDamage *= PoiseBrokenMeleeMultiplier;
		}
	}

	if (BaseDamage > 0.0f)
	{
		OutExecutionOutput.AddOutputModifier(FGameplayModifierEvaluatedData(
		    UTributeAttributeSet::GetIncomingDamageAttribute(), EGameplayModOp::Additive, BaseDamage));
	}

	if (PoiseDamage > 0.0f)
	{
		OutExecutionOutput.AddOutputModifier(FGameplayModifierEvaluatedData(
		    UTributeAttributeSet::GetIncomingPoiseDamageAttribute(), EGameplayModOp::Additive, PoiseDamage));
	}

	if (BleedApply > 0.0f)
	{
		// Token scalar scaling is also enforced & clamped in UTributeAttributeSet::PostGameplayEffectExecute
		OutExecutionOutput.AddOutputModifier(FGameplayModifierEvaluatedData(
		    UTributeAttributeSet::GetIncomingBleedDeltaAttribute(), EGameplayModOp::Additive, BleedApply));
	}

	if (ToxicityApply > 0.0f)
	{
		OutExecutionOutput.AddOutputModifier(FGameplayModifierEvaluatedData(
		    UTributeAttributeSet::GetIncomingToxicityDeltaAttribute(), EGameplayModOp::Additive, ToxicityApply));
	}
}
