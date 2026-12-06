#include "GAS/Effects/ExecCalc_CombatDamage.h"
#include "AbilitySystemComponent.h"
#include "Components/CapsuleComponent.h"
#include "Core/CornucopiaGameplayTags.h"
#include "GAS/TributeAttributeSet.h"
#include "GameFramework/Character.h"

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

FName UExecCalc_CombatDamage::ResolveHitBoneName(const FHitResult& HitResult, const AActor* VictimActor)
{
	if (!HitResult.BoneName.IsNone())
	{
		return HitResult.BoneName;
	}

	const ACharacter* VictimChar = Cast<ACharacter>(VictimActor);
	const UCapsuleComponent* Capsule = VictimChar ? VictimChar->GetCapsuleComponent() : nullptr;
	if (!VictimChar || !Capsule)
	{
		return FName(TEXT("spine_02"));
	}

	const float HalfHeight = FMath::Max(1.0f, Capsule->GetScaledCapsuleHalfHeight());
	const float FeetZ = static_cast<float>(VictimChar->GetActorLocation().Z) - HalfHeight;
	const float FullHeight = HalfHeight * 2.0f;
	const float HeightRatio =
	    FMath::Clamp((static_cast<float>(HitResult.ImpactPoint.Z) - FeetZ) / FullHeight, 0.0f, 1.0f);

	// Top 22% = head/neck (2.2x), middle 40% = torso (1.0x), lower 38% = legs/limbs (0.70x)
	if (HeightRatio >= 0.78f)
	{
		return FName(TEXT("head"));
	}
	if (HeightRatio < 0.38f)
	{
		return FName(TEXT("thigh_r"));
	}

	// Lateral arm check for torso-height peripheral hits
	const FVector LocalHit = VictimChar->GetActorTransform().InverseTransformPosition(HitResult.ImpactPoint);
	if (FMath::Abs(LocalHit.Y) > Capsule->GetScaledCapsuleRadius() * 0.68f)
	{
		return (LocalHit.Y >= 0.0f) ? FName(TEXT("upperarm_r")) : FName(TEXT("upperarm_l"));
	}

	return FName(TEXT("spine_02"));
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
	const bool bIsBallistic = AssetTags.HasTag(CornucopiaTags::Damage_Ballistic_Arrow) ||
	                          AssetTags.HasTag(CornucopiaTags::Damage_Ballistic_Thrown);

	float BaseDamage = FMath::Max(0.0f, Spec.GetSetByCallerMagnitude(CornucopiaTags::Data_Damage_Base, false, 0.0f));
	float PoiseDamage = FMath::Max(0.0f, Spec.GetSetByCallerMagnitude(CornucopiaTags::Data_Damage_Poise, false, 0.0f));
	float BleedApply = FMath::Max(0.0f, Spec.GetSetByCallerMagnitude(CornucopiaTags::Data_Damage_Bleed, false, 0.0f));
	float ToxicityApply =
	    FMath::Max(0.0f, Spec.GetSetByCallerMagnitude(CornucopiaTags::Data_Damage_Toxicity, false, 0.0f));
	const float BoneMultiplier =
	    FMath::Clamp(Spec.GetSetByCallerMagnitude(CornucopiaTags::Data_Damage_BoneMultiplier, false, 1.0f), 0.5f, 2.5f);

	// 0. Active Dodge i-frames: evade melee & ballistic strikes completely
	if ((bIsMelee || bIsBallistic) && TargetASC->HasMatchingGameplayTag(CornucopiaTags::State_Dodging))
	{
		BaseDamage = 0.0f;
		PoiseDamage = 0.0f;
		BleedApply = 0.0f;
	}
	// 1. Universal 180 ms Parry Window (§2.1): 0 HP/Bleed/Poise damage on melee hits
	else if (bIsMelee && TargetASC->HasMatchingGameplayTag(CornucopiaTags::State_ParryWindow))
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
			PoiseDamage *= LightBlockPoiseMultiplier;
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
