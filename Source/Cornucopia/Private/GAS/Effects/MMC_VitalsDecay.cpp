#include "GAS/Effects/MMC_VitalsDecay.h"
#include "Character/TributeCharacter.h"
#include "Core/CornucopiaGameState.h"
#include "Core/CornucopiaGameplayTags.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GAS/TributeAttributeSet.h"
#include "GameFramework/CharacterMovementComponent.h"

bool UMMC_VitalsDecay::ResolveVitalsContext(const FGameplayEffectSpec& Spec, UTributeAbilitySystemComponent*& OutASC,
                                            const UTributeAttributeSet*& OutAttrs, ATributeCharacter*& OutTribute,
                                            float& OutPeriodSeconds)
{
	OutASC = nullptr;
	OutAttrs = nullptr;
	OutTribute = nullptr;
	OutPeriodSeconds = FMath::Max(0.01f, Spec.GetPeriod());

	const FGameplayEffectContextHandle& Context = Spec.GetContext();
	OutASC = Cast<UTributeAbilitySystemComponent>(Context.GetInstigatorAbilitySystemComponent());
	if (!OutASC)
	{
		if (AActor* SourceObj = Cast<AActor>(Context.GetSourceObject()))
		{
			if (const IAbilitySystemInterface* ASI = Cast<IAbilitySystemInterface>(SourceObj))
			{
				OutASC = Cast<UTributeAbilitySystemComponent>(ASI->GetAbilitySystemComponent());
			}
		}
	}
	if (!OutASC)
	{
		return false;
	}

	OutAttrs = OutASC->GetSet<UTributeAttributeSet>();
	OutTribute = Cast<ATributeCharacter>(OutASC->GetAvatarActor());
	return OutAttrs != nullptr;
}

bool UMMC_VitalsDecay::IsVitalsDecayPaused(const UTributeAbilitySystemComponent* ASC)
{
	if (!ASC)
	{
		return true;
	}

	return ASC->HasMatchingGameplayTag(CornucopiaTags::State_PodiumLocked) ||
	       ASC->HasMatchingGameplayTag(CornucopiaTags::State_Dead);
}

bool UMMC_VitalsDecay::IsTributeActivelySprinting(const ATributeCharacter* Tribute,
                                                  const UTributeAbilitySystemComponent* ASC)
{
	if (!Tribute || !ASC || IsVitalsDecayPaused(ASC))
	{
		return false;
	}

	if (ASC->HasMatchingGameplayTag(CornucopiaTags::State_Exhausted))
	{
		return false;
	}

	const UCharacterMovementComponent* MoveComp = Tribute->GetCharacterMovement();
	const float Speed2D = MoveComp ? static_cast<float>(MoveComp->Velocity.Size2D()) : 0.0f;
	return Tribute->IsSprinting() && MoveComp && !MoveComp->IsFalling() &&
	       Speed2D > (ATributeCharacter::WalkSpeedCmPerSec * 0.5f);
}

float UMMC_VitalsDecay::ComputeTargetBodyTempC(float BiomeAmbientTempC, float ClothingModC, float FireProximityC)
{
	// Core body temperature homeostasis around 37.0 C shifted by ambient biome climate (11 C Highland -> ~35.0 C;
	// 34 C Scorched Basin -> ~40.1 C Heatstroke) + clothing & fire proximity modifiers.
	const float AmbientOffset = (BiomeAmbientTempC - 20.0f) * 0.22f;
	return FMath::Clamp(UTributeAttributeSet::DefaultBodyTempC + AmbientOffset + ClothingModC + FireProximityC,
	                    UTributeAttributeSet::MinBodyTempC, UTributeAttributeSet::MaxBodyTempC);
}

float UMMC_VitalsDecay::CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const
{
	// Base class returns Hydration decay by default when instantiated directly.
	UTributeAbilitySystemComponent* ASC = nullptr;
	const UTributeAttributeSet* Attrs = nullptr;
	ATributeCharacter* Tribute = nullptr;
	float PeriodSec = 0.25f;
	if (!ResolveVitalsContext(Spec, ASC, Attrs, Tribute, PeriodSec) || IsVitalsDecayPaused(ASC))
	{
		return 0.0f;
	}

	const FVector Loc = Tribute ? Tribute->GetActorLocation() : FVector::ZeroVector;
	const FBiomeEnvironmentSample Env = ASC->SampleBiomeEnvironmentAtLocation(Loc);
	const float SprintMult = IsTributeActivelySprinting(Tribute, ASC) ? 1.5f : 1.0f;
	const float HeatstrokeMult = Attrs->IsHeatstroked() ? 2.0f : 1.0f;
	const float TokenMult = FMath::Clamp(Attrs->GetHydrationDrainRate(), UTributeAttributeSet::MinTokenScalar,
	                                     UTributeAttributeSet::MaxTokenScalar);
	return -BaseHydrationDrainPerSec * Env.HydrationDrainMult * TokenMult * SprintMult * HeatstrokeMult * PeriodSec;
}

float UMMC_HydrationDecay::CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const
{
	return Super::CalculateBaseMagnitude_Implementation(Spec);
}

float UMMC_NutritionDecay::CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const
{
	UTributeAbilitySystemComponent* ASC = nullptr;
	const UTributeAttributeSet* Attrs = nullptr;
	ATributeCharacter* Tribute = nullptr;
	float PeriodSec = 0.25f;
	if (!ResolveVitalsContext(Spec, ASC, Attrs, Tribute, PeriodSec) || IsVitalsDecayPaused(ASC))
	{
		return 0.0f;
	}

	// §2.2: -0.085 * (1 + 0.35 * IsSprinting)
	const float SprintMult = IsTributeActivelySprinting(Tribute, ASC) ? 1.35f : 1.0f;
	return -BaseNutritionDrainPerSec * SprintMult * PeriodSec;
}

float UMMC_BodyTempDelta::CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const
{
	UTributeAbilitySystemComponent* ASC = nullptr;
	const UTributeAttributeSet* Attrs = nullptr;
	ATributeCharacter* Tribute = nullptr;
	float PeriodSec = 0.25f;
	if (!ResolveVitalsContext(Spec, ASC, Attrs, Tribute, PeriodSec) || IsVitalsDecayPaused(ASC))
	{
		return 0.0f;
	}

	const FVector Loc = Tribute ? Tribute->GetActorLocation() : FVector::ZeroVector;
	const FBiomeEnvironmentSample Env = ASC->SampleBiomeEnvironmentAtLocation(Loc);
	const float TargetTempC =
	    ComputeTargetBodyTempC(Env.AmbientTempC, ASC->GetClothingThermalModC(), ASC->GetFireProximityThermalModC());
	const float CurrentTempC = Attrs->GetBodyTemp();
	const float MaxStepC = BodyTempConvergenceRatePerSec * PeriodSec;
	const float DiffC = TargetTempC - CurrentTempC;

	if (FMath::Abs(DiffC) <= MaxStepC)
	{
		return DiffC;
	}
	return FMath::Sign(DiffC) * MaxStepC;
}

float UMMC_StaminaDelta::CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const
{
	UTributeAbilitySystemComponent* ASC = nullptr;
	const UTributeAttributeSet* Attrs = nullptr;
	ATributeCharacter* Tribute = nullptr;
	float PeriodSec = 0.25f;
	if (!ResolveVitalsContext(Spec, ASC, Attrs, Tribute, PeriodSec) || IsVitalsDecayPaused(ASC))
	{
		return 0.0f;
	}

	if (IsTributeActivelySprinting(Tribute, ASC))
	{
		ASC->NotifyStaminaSpent();
		const float TokenSprintMult = FMath::Clamp(Attrs->GetSprintStaminaCost(), UTributeAttributeSet::MinTokenScalar,
		                                           UTributeAttributeSet::MaxTokenScalar);
		return -BaseSprintStaminaDrainPerSec * TokenSprintMult * PeriodSec;
	}

	if (!ASC->IsStaminaRegenDelayElapsed())
	{
		return 0.0f;
	}

	// §2.2: +18.0 * HydrationFactor * EncumbranceFactor (Hydration < 30 => -30% regen)
	const float HydrationFactor = (Attrs->GetHydration() < UTributeAttributeSet::LowHydrationThreshold) ? 0.70f : 1.0f;
	const float EncRatio = Attrs->GetEncumbranceRatio();
	const float EncumbranceFactor = (EncRatio >= 1.0f) ? 0.65f : (EncRatio > 0.75f ? 0.85f : 1.0f);
	return BaseStaminaRegenPerSec * HydrationFactor * EncumbranceFactor * PeriodSec;
}

float UMMC_PoiseRegen::CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const
{
	UTributeAbilitySystemComponent* ASC = nullptr;
	const UTributeAttributeSet* Attrs = nullptr;
	ATributeCharacter* Tribute = nullptr;
	float PeriodSec = 0.25f;
	if (!ResolveVitalsContext(Spec, ASC, Attrs, Tribute, PeriodSec) || IsVitalsDecayPaused(ASC))
	{
		return 0.0f;
	}

	if (ASC->HasMatchingGameplayTag(CornucopiaTags::State_PoiseBroken) || !ASC->IsPoiseRegenDelayElapsed())
	{
		return 0.0f;
	}

	// §2.2: +22.0 / s * PoiseRegenRate after 2.5 s without taking a hit
	const float TokenPoiseMult = FMath::Clamp(Attrs->GetPoiseRegenRate(), UTributeAttributeSet::MinTokenScalar,
	                                          UTributeAttributeSet::MaxTokenScalar);
	return BasePoiseRegenPerSec * TokenPoiseMult * PeriodSec;
}

float UMMC_BleedDecay::CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const
{
	UTributeAbilitySystemComponent* ASC = nullptr;
	const UTributeAttributeSet* Attrs = nullptr;
	ATributeCharacter* Tribute = nullptr;
	float PeriodSec = 0.25f;
	if (!ResolveVitalsContext(Spec, ASC, Attrs, Tribute, PeriodSec) || IsVitalsDecayPaused(ASC))
	{
		return 0.0f;
	}

	if (Attrs->GetBleedRate() <= KINDA_SMALL_NUMBER)
	{
		return 0.0f;
	}

	// §2.2: natural bleed decay -0.05 / s unless bandaged
	return -BaseBleedNaturalDecayPerSec * PeriodSec;
}

float UMMC_ToxicityClearance::CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const
{
	UTributeAbilitySystemComponent* ASC = nullptr;
	const UTributeAttributeSet* Attrs = nullptr;
	ATributeCharacter* Tribute = nullptr;
	float PeriodSec = 0.25f;
	if (!ResolveVitalsContext(Spec, ASC, Attrs, Tribute, PeriodSec) || IsVitalsDecayPaused(ASC))
	{
		return 0.0f;
	}

	if (Attrs->GetToxicity() <= KINDA_SMALL_NUMBER)
	{
		return 0.0f;
	}

	// §2.2: natural toxicity clearance -0.25 / s
	return -BaseToxicityClearancePerSec * PeriodSec;
}

void UExecCalc_VitalsAttrition::Execute_Implementation(const FGameplayEffectCustomExecutionParameters& ExecutionParams,
                                                       FGameplayEffectCustomExecutionOutput& OutExecutionOutput) const
{
	UTributeAbilitySystemComponent* TargetASC =
	    Cast<UTributeAbilitySystemComponent>(ExecutionParams.GetTargetAbilitySystemComponent());
	if (!TargetASC || TargetASC->HasMatchingGameplayTag(CornucopiaTags::State_PodiumLocked) ||
	    TargetASC->HasMatchingGameplayTag(CornucopiaTags::State_Dead))
	{
		return;
	}

	const UTributeAttributeSet* Attrs = TargetASC->GetSet<UTributeAttributeSet>();
	if (!Attrs)
	{
		return;
	}

	const float PeriodSec = FMath::Max(0.01f, ExecutionParams.GetOwningSpec().GetPeriod());
	const ATributeCharacter* Tribute = Cast<ATributeCharacter>(TargetASC->GetAvatarActor());
	const UWorld* World = TargetASC->GetWorld();
	const ACornucopiaGameState* GS = World ? World->GetGameState<ACornucopiaGameState>() : nullptr;
	const bool bShowcasePlayerProtected =
	    (GS && GS->GetMatchMode() == EMatchMode::ShowcaseTest && Tribute && !Tribute->IsAISimulatedTribute());
	const UCharacterMovementComponent* MoveComp = Tribute ? Tribute->GetCharacterMovement() : nullptr;
	const float Speed2D = MoveComp ? static_cast<float>(MoveComp->Velocity.Size2D()) : 0.0f;
	const bool bIsSprinting = Tribute && !TargetASC->HasMatchingGameplayTag(CornucopiaTags::State_Exhausted) &&
	                          Tribute->IsSprinting() && MoveComp && !MoveComp->IsFalling() &&
	                          Speed2D > (ATributeCharacter::WalkSpeedCmPerSec * 0.5f);

	// Sample biome once per periodic tick (O(1) cached table lookup)
	const FVector Loc = Tribute ? Tribute->GetActorLocation() : FVector::ZeroVector;
	const FBiomeEnvironmentSample Env = TargetASC->SampleBiomeEnvironmentAtLocation(Loc);

	auto EmitDelta = [&OutExecutionOutput](const FGameplayAttribute& Attr, float Delta)
	{
		if (!FMath::IsNearlyZero(Delta))
		{
			OutExecutionOutput.AddOutputModifier(FGameplayModifierEvaluatedData(Attr, EGameplayModOp::Additive, Delta));
		}
	};

	// 1. Hydration decay (§2.2) — paused for player in ShowcaseTest
	const float CurrentHydration = Attrs->GetHydration();
	if (!bShowcasePlayerProtected && CurrentHydration > 0.0f)
	{
		const float HydSprintMult = bIsSprinting ? 1.5f : 1.0f;
		const float HeatstrokeMult = Attrs->IsHeatstroked() ? 2.0f : 1.0f;
		const float TokenHydMult = FMath::Clamp(Attrs->GetHydrationDrainRate(), UTributeAttributeSet::MinTokenScalar,
		                                        UTributeAttributeSet::MaxTokenScalar);
		const float HydDelta = -UMMC_VitalsDecay::BaseHydrationDrainPerSec * Env.HydrationDrainMult * TokenHydMult *
		                       HydSprintMult * HeatstrokeMult * PeriodSec;
		EmitDelta(UTributeAttributeSet::GetHydrationAttribute(), HydDelta);
	}

	// 2. Nutrition decay (§2.2: -0.085 * (1 + 0.35 * IsSprinting)) — paused for player in ShowcaseTest
	const float CurrentNutrition = Attrs->GetNutrition();
	if (!bShowcasePlayerProtected && CurrentNutrition > 0.0f)
	{
		const float NutSprintMult = bIsSprinting ? 1.35f : 1.0f;
		const float NutDelta = -UMMC_VitalsDecay::BaseNutritionDrainPerSec * NutSprintMult * PeriodSec;
		EmitDelta(UTributeAttributeSet::GetNutritionAttribute(), NutDelta);
	}

	// 3. BodyTemp convergence toward ambient biome + clothing + fire warmth
	{
		const float AmbientOffset = (Env.AmbientTempC - 20.0f) * 0.22f;
		const float TargetTempC =
		    FMath::Clamp(UTributeAttributeSet::DefaultBodyTempC + AmbientOffset + TargetASC->GetClothingThermalModC() +
		                     TargetASC->GetFireProximityThermalModC(),
		                 UTributeAttributeSet::MinBodyTempC, UTributeAttributeSet::MaxBodyTempC);
		const float CurrentTempC = Attrs->GetBodyTemp();
		const float MaxStepC = UMMC_VitalsDecay::BodyTempConvergenceRatePerSec * PeriodSec;
		const float DiffC = TargetTempC - CurrentTempC;
		if (!FMath::IsNearlyZero(DiffC, 1e-4f))
		{
			const float TempDelta = (FMath::Abs(DiffC) <= MaxStepC) ? DiffC : (FMath::Sign(DiffC) * MaxStepC);
			EmitDelta(UTributeAttributeSet::GetBodyTempAttribute(), TempDelta);
		}
	}

	// 4. Stamina drain (sprinting) or regen after 1.2 s delay (skip write if already at EffectiveMaxStamina)
	if (bIsSprinting)
	{
		TargetASC->NotifyStaminaSpent();
		const float TokenSprintMult = FMath::Clamp(Attrs->GetSprintStaminaCost(), UTributeAttributeSet::MinTokenScalar,
		                                           UTributeAttributeSet::MaxTokenScalar);
		const float StamDelta = -UMMC_VitalsDecay::BaseSprintStaminaDrainPerSec * TokenSprintMult * PeriodSec;
		EmitDelta(UTributeAttributeSet::GetStaminaAttribute(), StamDelta);
	}
	else if (TargetASC->IsStaminaRegenDelayElapsed())
	{
		const float EffectiveMaxStam = Attrs->GetEffectiveMaxStamina();
		if (Attrs->GetStamina() < EffectiveMaxStam - KINDA_SMALL_NUMBER)
		{
			const float HydrationFactor =
			    (CurrentHydration < UTributeAttributeSet::LowHydrationThreshold) ? 0.70f : 1.0f;
			const float EncRatio = Attrs->GetEncumbranceRatio();
			const float EncumbranceFactor = (EncRatio >= 1.0f) ? 0.65f : (EncRatio > 0.75f ? 0.85f : 1.0f);
			const float StamDelta =
			    UMMC_VitalsDecay::BaseStaminaRegenPerSec * HydrationFactor * EncumbranceFactor * PeriodSec;
			EmitDelta(UTributeAttributeSet::GetStaminaAttribute(), StamDelta);
		}
	}

	// 5. Poise regen (+22/s * PoiseRegenRate after 2.5 s delay; skip write when already at MaxPoise)
	if (!TargetASC->HasMatchingGameplayTag(CornucopiaTags::State_PoiseBroken) &&
	    TargetASC->IsPoiseRegenDelayElapsed() && Attrs->GetPoise() < Attrs->GetMaxPoise() - KINDA_SMALL_NUMBER)
	{
		const float TokenPoiseMult = FMath::Clamp(Attrs->GetPoiseRegenRate(), UTributeAttributeSet::MinTokenScalar,
		                                          UTributeAttributeSet::MaxTokenScalar);
		const float PoiseDelta = UMMC_VitalsDecay::BasePoiseRegenPerSec * TokenPoiseMult * PeriodSec;
		EmitDelta(UTributeAttributeSet::GetPoiseAttribute(), PoiseDelta);
	}

	// 6. Natural BleedRate decay (-0.05/s)
	const float CurrentBleed = Attrs->GetBleedRate();
	if (CurrentBleed > KINDA_SMALL_NUMBER)
	{
		EmitDelta(UTributeAttributeSet::GetBleedRateAttribute(),
		          -UMMC_VitalsDecay::BaseBleedNaturalDecayPerSec * PeriodSec);
	}

	// 7. Natural Toxicity clearance (-0.25/s)
	const float CurrentToxicity = Attrs->GetToxicity();
	if (CurrentToxicity > KINDA_SMALL_NUMBER)
	{
		EmitDelta(UTributeAttributeSet::GetToxicityAttribute(),
		          -UMMC_VitalsDecay::BaseToxicityClearancePerSec * PeriodSec);
	}

	if (bShowcasePlayerProtected)
	{
		return;
	}

	// 8. §2.2 Survival Attrition DPS channels:
	const float BleedDPS = FMath::Max(0.0f, CurrentBleed);
	const float DehydrationDPS =
	    (CurrentHydration <= KINDA_SMALL_NUMBER) ? UMMC_VitalsDecay::DehydrationDamagePerSec : 0.0f;
	const float StarvationDPS =
	    (CurrentNutrition <= KINDA_SMALL_NUMBER) ? UMMC_VitalsDecay::StarvationDamagePerSec : 0.0f;
	const float ToxicityDPS = (CurrentToxicity > UTributeAttributeSet::IntoxicatedThreshold)
	                              ? (CurrentToxicity * UMMC_VitalsDecay::ToxicityDamageScalePerPoint)
	                              : 0.0f;

	const float TotalDPS = BleedDPS + DehydrationDPS + StarvationDPS + ToxicityDPS;
	if (TotalDPS <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	// Select the dominant Damage.Survival.* tag so lethal telemetry records exact survival cause
	FGameplayTag DominantTag = CornucopiaTags::Damage_Survival_Bleed;
	float DominantDPS = BleedDPS;
	if (DehydrationDPS > DominantDPS)
	{
		DominantDPS = DehydrationDPS;
		DominantTag = CornucopiaTags::Damage_Survival_Dehydration;
	}
	if (StarvationDPS > DominantDPS)
	{
		DominantDPS = StarvationDPS;
		DominantTag = CornucopiaTags::Damage_Survival_Starvation;
	}
	if (ToxicityDPS > DominantDPS)
	{
		DominantTag = CornucopiaTags::Damage_Survival_Toxicity;
	}

	// Route survival attrition through ApplyDamageViaGAS so DominantTag is attached as the Damage.Survival.* asset tag
	const float TotalTickDamage = TotalDPS * PeriodSec;
	TargetASC->ApplyDamageViaGAS(TotalTickDamage, DominantTag, TargetASC->GetOwner(), TargetASC->GetOwner());
}
