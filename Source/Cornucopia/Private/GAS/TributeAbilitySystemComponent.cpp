#include "GAS/TributeAbilitySystemComponent.h"
#include "Arena/ArenaGeneratorSubsystem.h"
#include "Core/CornucopiaGameState.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaModule.h"
#include "Core/CornucopiaRNGSubsystem.h"
#include "Data/CornucopiaDataRows.h"
#include "Engine/DataTable.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GAS/Effects/ExecCalc_CombatDamage.h"
#include "GAS/Effects/MMC_VitalsDecay.h"
#include "GAS/TributeAttributeSet.h"
#include "GameplayEffect.h"
#include "Misc/PackageName.h"
#include "TimerManager.h"

namespace
{
FBiomeEnvironmentSample MakeDefaultBiomeEnvironment(EBiomeArchetype BiomeType)
{
	FBiomeEnvironmentSample Sample;
	Sample.BiomeType = BiomeType;
	// Fallback values matching Data/Tables/DT_ArenaBiomes.csv verbatim
	switch (BiomeType)
	{
	case EBiomeArchetype::RiverGorge:
		Sample.AmbientTempC = 16.0f;
		Sample.HydrationDrainMult = 0.85f;
		Sample.StandardToxicWaterChance = 0.15f;
		Sample.QuarterQuellToxicWaterChance = 0.75f;
		break;
	case EBiomeArchetype::RockyHighlandRuins:
		Sample.AmbientTempC = 11.0f;
		Sample.HydrationDrainMult = 1.05f;
		Sample.StandardToxicWaterChance = 0.20f;
		Sample.QuarterQuellToxicWaterChance = 0.70f;
		break;
	case EBiomeArchetype::ScorchedBasin:
		Sample.AmbientTempC = 34.0f;
		Sample.HydrationDrainMult = 1.55f;
		Sample.StandardToxicWaterChance = 0.40f;
		Sample.QuarterQuellToxicWaterChance = 0.90f;
		break;
	case EBiomeArchetype::MistyMarsh:
		Sample.AmbientTempC = 19.5f;
		Sample.HydrationDrainMult = 1.10f;
		Sample.StandardToxicWaterChance = 0.35f;
		Sample.QuarterQuellToxicWaterChance = 0.95f;
		break;
	case EBiomeArchetype::DensePineForest:
	default:
		Sample.AmbientTempC = 14.5f;
		Sample.HydrationDrainMult = 0.95f;
		Sample.StandardToxicWaterChance = 0.10f;
		Sample.QuarterQuellToxicWaterChance = 0.65f;
		break;
	}
	return Sample;
}

void AddMMCModifier(UGameplayEffect* Effect, const FGameplayAttribute& Attribute,
                    TSubclassOf<UGameplayModMagnitudeCalculation> CalcClass)
{
	FGameplayModifierInfo ModInfo;
	ModInfo.Attribute = Attribute;
	ModInfo.ModifierOp = EGameplayModOp::Additive;
	FCustomCalculationBasedFloat CustomCalc;
	CustomCalc.CalculationClassMagnitude = CalcClass;
	ModInfo.ModifierMagnitude = FGameplayEffectModifierMagnitude(CustomCalc);
	Effect->Modifiers.Add(ModInfo);
}
} // namespace

UTributeAbilitySystemComponent::UTributeAbilitySystemComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UTributeAbilitySystemComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ExhaustedTimerHandle);
		World->GetTimerManager().ClearTimer(PoiseBrokenTimerHandle);
	}
	StopVitalsDecayEffect();
	ClearActiveTokenEffect();
	Super::EndPlay(EndPlayReason);
}

void UTributeAbilitySystemComponent::EnsureEffectTemplatesCreated()
{
	if (!VitalsDecayEffectTemplate)
	{
		VitalsDecayEffectTemplate = NewObject<UGameplayEffect>(this, TEXT("GE_TributeVitalsDecay_Runtime"));
		VitalsDecayEffectTemplate->DurationPolicy = EGameplayEffectDurationType::Infinite;
		VitalsDecayEffectTemplate->Period = FScalableFloat(VitalsTickPeriodSeconds);
		VitalsDecayEffectTemplate->bExecutePeriodicEffectOnApplication = false;

		AddMMCModifier(VitalsDecayEffectTemplate, UTributeAttributeSet::GetHydrationAttribute(),
		               UMMC_HydrationDecay::StaticClass());
		AddMMCModifier(VitalsDecayEffectTemplate, UTributeAttributeSet::GetNutritionAttribute(),
		               UMMC_NutritionDecay::StaticClass());
		AddMMCModifier(VitalsDecayEffectTemplate, UTributeAttributeSet::GetBodyTempAttribute(),
		               UMMC_BodyTempDelta::StaticClass());
		AddMMCModifier(VitalsDecayEffectTemplate, UTributeAttributeSet::GetStaminaAttribute(),
		               UMMC_StaminaDelta::StaticClass());
		AddMMCModifier(VitalsDecayEffectTemplate, UTributeAttributeSet::GetPoiseAttribute(),
		               UMMC_PoiseRegen::StaticClass());
		AddMMCModifier(VitalsDecayEffectTemplate, UTributeAttributeSet::GetBleedRateAttribute(),
		               UMMC_BleedDecay::StaticClass());
		AddMMCModifier(VitalsDecayEffectTemplate, UTributeAttributeSet::GetToxicityAttribute(),
		               UMMC_ToxicityClearance::StaticClass());

		FGameplayEffectExecutionDefinition AttritionExec;
		AttritionExec.CalculationClass = UExecCalc_VitalsAttrition::StaticClass();
		VitalsDecayEffectTemplate->Executions.Add(AttritionExec);
	}

	if (!CombatDamageEffectTemplate)
	{
		CombatDamageEffectTemplate = NewObject<UGameplayEffect>(this, TEXT("GE_TributeCombatDamage_Runtime"));
		CombatDamageEffectTemplate->DurationPolicy = EGameplayEffectDurationType::Instant;

		FGameplayEffectExecutionDefinition DamageExec;
		DamageExec.CalculationClass = UExecCalc_CombatDamage::StaticClass();
		CombatDamageEffectTemplate->Executions.Add(DamageExec);
	}

	if (!CachedBiomeTable)
	{
		static const FSoftObjectPath BiomeTablePath(TEXT("/Game/Cornucopia/Data/DT_ArenaBiomes.DT_ArenaBiomes"));
		if (FPackageName::DoesPackageExist(BiomeTablePath.GetLongPackageName()))
		{
			CachedBiomeTable = Cast<UDataTable>(BiomeTablePath.TryLoad());
		}
	}
}

void UTributeAbilitySystemComponent::StartVitalsDecayEffect()
{
	if (ActiveVitalsDecayHandle.IsValid())
	{
		return;
	}

	EnsureEffectTemplatesCreated();
	if (!VitalsDecayEffectTemplate)
	{
		return;
	}

	FGameplayEffectContextHandle ContextHandle = MakeEffectContext();
	ContextHandle.AddSourceObject(GetOwner());
	FGameplayEffectSpec Spec(VitalsDecayEffectTemplate, ContextHandle, 1.0f);
	ActiveVitalsDecayHandle = ApplyGameplayEffectSpecToSelf(Spec);
}

void UTributeAbilitySystemComponent::StopVitalsDecayEffect()
{
	if (ActiveVitalsDecayHandle.IsValid())
	{
		RemoveActiveGameplayEffect(ActiveVitalsDecayHandle);
		ActiveVitalsDecayHandle.Invalidate();
	}
}

bool UTributeAbilitySystemComponent::ApplyDamageViaGAS(float BaseDamage, FGameplayTag DamageTag,
                                                       AActor* InstigatorActor, AActor* CauserActor, float PoiseDamage,
                                                       float BleedApply, float ToxicityApply, FName HitBoneName)
{
	if (HasMatchingGameplayTag(CornucopiaTags::State_Dead))
	{
		return false;
	}

	EnsureEffectTemplatesCreated();
	if (!CombatDamageEffectTemplate)
	{
		return false;
	}

	FGameplayEffectContextHandle ContextHandle = MakeEffectContext();
	ContextHandle.AddInstigator(InstigatorActor ? InstigatorActor : GetOwner(),
	                            CauserActor ? CauserActor : InstigatorActor);

	FGameplayEffectSpec Spec(CombatDamageEffectTemplate, ContextHandle, 1.0f);
	if (DamageTag.IsValid())
	{
		Spec.AddDynamicAssetTag(DamageTag);
	}

	const float BoneMult = UExecCalc_CombatDamage::GetBoneZoneMultiplier(HitBoneName);
	Spec.SetSetByCallerMagnitude(CornucopiaTags::Data_Damage_Base, BaseDamage);
	Spec.SetSetByCallerMagnitude(CornucopiaTags::Data_Damage_Poise, PoiseDamage);
	Spec.SetSetByCallerMagnitude(CornucopiaTags::Data_Damage_Bleed, BleedApply);
	Spec.SetSetByCallerMagnitude(CornucopiaTags::Data_Damage_Toxicity, ToxicityApply);
	Spec.SetSetByCallerMagnitude(CornucopiaTags::Data_Damage_BoneMultiplier, BoneMult);

	ApplyGameplayEffectSpecToSelf(Spec);
	return true;
}

bool UTributeAbilitySystemComponent::ConsumeStamina(float Amount)
{
	if (Amount <= 0.0f)
	{
		return true;
	}

	const UTributeAttributeSet* Attrs = GetTributeAttributes();
	if (!Attrs || Attrs->GetStamina() < Amount)
	{
		return false;
	}

	NotifyStaminaSpent();

	UGameplayEffect* StaminaGE = NewObject<UGameplayEffect>(GetTransientPackage(), NAME_None, RF_Transient);
	StaminaGE->DurationPolicy = EGameplayEffectDurationType::Instant;
	FGameplayModifierInfo Mod;
	Mod.Attribute = UTributeAttributeSet::GetStaminaAttribute();
	Mod.ModifierOp = EGameplayModOp::Additive;
	Mod.ModifierMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(-Amount));
	StaminaGE->Modifiers.Add(Mod);

	FGameplayEffectContextHandle Context = MakeEffectContext();
	FGameplayEffectSpec Spec(StaminaGE, Context, 1.0f);
	ApplyGameplayEffectSpecToSelf(Spec);
	return true;
}

void UTributeAbilitySystemComponent::ApplyInstantVitalDelta(float HealthDelta, float StaminaDelta, float HydrationDelta,
                                                            float NutritionDelta, float BleedDelta, float ToxicityDelta)
{
	UGameplayEffect* DeltaGE = NewObject<UGameplayEffect>(GetTransientPackage(), NAME_None, RF_Transient);
	DeltaGE->DurationPolicy = EGameplayEffectDurationType::Instant;

	auto AddDelta = [DeltaGE](const FGameplayAttribute& Attr, float Delta)
	{
		if (!FMath::IsNearlyZero(Delta))
		{
			FGameplayModifierInfo Mod;
			Mod.Attribute = Attr;
			Mod.ModifierOp = EGameplayModOp::Additive;
			Mod.ModifierMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(Delta));
			DeltaGE->Modifiers.Add(Mod);
		}
	};

	AddDelta(UTributeAttributeSet::GetHealthAttribute(), HealthDelta);
	AddDelta(UTributeAttributeSet::GetStaminaAttribute(), StaminaDelta);
	AddDelta(UTributeAttributeSet::GetHydrationAttribute(), HydrationDelta);
	AddDelta(UTributeAttributeSet::GetNutritionAttribute(), NutritionDelta);
	AddDelta(UTributeAttributeSet::GetIncomingBleedDeltaAttribute(), BleedDelta);
	AddDelta(UTributeAttributeSet::GetIncomingToxicityDeltaAttribute(), ToxicityDelta);

	if (DeltaGE->Modifiers.IsEmpty())
	{
		return;
	}

	if (StaminaDelta < 0.0f)
	{
		NotifyStaminaSpent();
	}

	FGameplayEffectContextHandle Context = MakeEffectContext();
	FGameplayEffectSpec Spec(DeltaGE, Context, 1.0f);
	ApplyGameplayEffectSpecToSelf(Spec);
}

FBiomeEnvironmentSample UTributeAbilitySystemComponent::SampleBiomeEnvironmentAtLocation(
    const FVector& WorldLocation) const
{
	EBiomeArchetype BiomeType = EBiomeArchetype::DensePineForest;
	if (const UWorld* World = GetWorld())
	{
		if (const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
		{
			BiomeType = ArenaGen->SampleBiomeAtWorldXY(static_cast<float>(WorldLocation.X),
			                                           static_cast<float>(WorldLocation.Y));
		}
	}

	if (CachedBiomeTable)
	{
		TArray<FArenaBiomeRow*> Rows;
		CachedBiomeTable->GetAllRows<FArenaBiomeRow>(TEXT("SampleBiomeEnvironment"), Rows);
		for (const FArenaBiomeRow* Row : Rows)
		{
			if (Row && Row->BiomeType == BiomeType)
			{
				FBiomeEnvironmentSample Sample;
				Sample.BiomeType = Row->BiomeType;
				Sample.AmbientTempC = Row->AmbientTempC;
				Sample.HydrationDrainMult = Row->HydrationDrainMult;
				Sample.StandardToxicWaterChance = Row->StandardToxicWaterChance;
				Sample.QuarterQuellToxicWaterChance = Row->QuarterQuellToxicWaterChance;
				return Sample;
			}
		}
	}

	return MakeDefaultBiomeEnvironment(BiomeType);
}

FWaterConsumptionResult UTributeAbilitySystemComponent::ConsumeUntreatedWater(const FVector& WorldLocation)
{
	EnsureEffectTemplatesCreated();

	FWaterConsumptionResult Result;
	const FBiomeEnvironmentSample Env = SampleBiomeEnvironmentAtLocation(WorldLocation);
	Result.BiomeType = Env.BiomeType;

	bool bIsQuarterQuell = false;
	if (const UWorld* World = GetWorld())
	{
		if (const ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
		{
			bIsQuarterQuell = (GS->GetMatchMode() == EMatchMode::QuarterQuell48);
		}
	}

	Result.ToxicityRollChance = bIsQuarterQuell ? Env.QuarterQuellToxicWaterChance : Env.StandardToxicWaterChance;

	// Deterministic roll via UCornucopiaRNGSubsystem (Gamemaker/environment stream) when available
	float Roll = FMath::FRand();
	if (const UWorld* World = GetWorld())
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (UCornucopiaRNGSubsystem* RNG = GI->GetSubsystem<UCornucopiaRNGSubsystem>())
			{
				Roll = RNG->GetStream(ECornucopiaRNGChannel::Gamemaker).FRand();
			}
		}
	}

	Result.bWasToxic = (Roll < Result.ToxicityRollChance);
	Result.AppliedHydrationDelta = UntreatedWaterHydrationRestore;

	const float BeforeToxicity = GetTributeAttributes() ? GetTributeAttributes()->GetToxicity() : 0.0f;
	ApplyInstantVitalDelta(0.0f, 0.0f, UntreatedWaterHydrationRestore, 0.0f, 0.0f,
	                       Result.bWasToxic ? UntreatedWaterToxicitySpike : 0.0f);
	const float AfterToxicity = GetTributeAttributes() ? GetTributeAttributes()->GetToxicity() : BeforeToxicity;
	Result.AppliedToxicityDelta = FMath::Max(0.0f, AfterToxicity - BeforeToxicity);

	UE_LOG(LogCornucopia, Log,
	       TEXT("ConsumeUntreatedWater | Mode=%s | Biome=%d | Chance=%.0f%% | Roll=%.3f | Toxic=%s | +Hyd=%.1f | "
	            "+Tox=%.1f (Total=%.1f)"),
	       bIsQuarterQuell ? TEXT("QuarterQuell48") : TEXT("Standard24"), static_cast<int32>(Result.BiomeType),
	       Result.ToxicityRollChance * 100.0f, Roll, Result.bWasToxic ? TEXT("YES") : TEXT("NO"),
	       Result.AppliedHydrationDelta, Result.AppliedToxicityDelta, AfterToxicity);

	return Result;
}

int32 UTributeAbilitySystemComponent::GetEquippedTokenTagCount() const
{
	static const FGameplayTag TokenRoot = FGameplayTag::RequestGameplayTag(FName(TEXT("Token")), false);
	if (!TokenRoot.IsValid())
	{
		return 0;
	}

	FGameplayTagContainer OwnedTags;
	GetOwnedGameplayTags(OwnedTags);

	int32 Count = 0;
	for (const FGameplayTag& Tag : OwnedTags)
	{
		if (Tag.MatchesTag(TokenRoot))
		{
			++Count;
		}
	}
	return Count;
}

int32 UTributeAbilitySystemComponent::GetActiveTokenStackCount() const
{
	if (!ActiveTokenEffectHandle.IsValid())
	{
		return 0;
	}
	return GetCurrentStackCount(ActiveTokenEffectHandle);
}

bool UTributeAbilitySystemComponent::RegisterActiveTokenEffect(FActiveGameplayEffectHandle Handle,
                                                               FGameplayTag TokenTag)
{
	const int32 AppliedStackCount = Handle.IsValid() ? GetCurrentStackCount(Handle) : 0;

	// §1.5 Failure Mode #5: strictly prevent duplicate Tribute Token stacking (max 1 active Token.* effect & stack ==
	// 1)
	if (!ensureMsgf(Handle.IsValid() && !ActiveTokenEffectHandle.IsValid() && GetEquippedTokenTagCount() <= 1 &&
	                    AppliedStackCount <= 1,
	                TEXT("Duplicate Tribute Token application blocked on %s (existing=%s, attempted=%s, stacks=%d, "
	                     "tokenTags=%d)"),
	                *GetNameSafe(GetOwner()), *ActiveTokenTag.ToString(), *TokenTag.ToString(), AppliedStackCount,
	                GetEquippedTokenTagCount()))
	{
		if (Handle.IsValid())
		{
			RemoveActiveGameplayEffect(Handle);
		}
		return false;
	}

	ActiveTokenEffectHandle = Handle;
	ActiveTokenTag = TokenTag;
	return true;
}

void UTributeAbilitySystemComponent::ClearActiveTokenEffect()
{
	if (ActiveTokenEffectHandle.IsValid())
	{
		RemoveActiveGameplayEffect(ActiveTokenEffectHandle);
		ActiveTokenEffectHandle.Invalidate();
	}
	if (ActiveTokenTag.IsValid() && HasMatchingGameplayTag(ActiveTokenTag))
	{
		RemoveLooseGameplayTag(ActiveTokenTag);
	}
	ActiveTokenTag = FGameplayTag();
}

void UTributeAbilitySystemComponent::NotifyStaminaSpent()
{
	if (const UWorld* World = GetWorld())
	{
		LastStaminaSpendWorldTime = World->GetTimeSeconds();
	}
}

void UTributeAbilitySystemComponent::NotifyPoiseHit()
{
	if (const UWorld* World = GetWorld())
	{
		LastPoiseHitWorldTime = World->GetTimeSeconds();
	}
}

void UTributeAbilitySystemComponent::NotifyDamageTaken(float /*DamageAmount*/, const FGameplayTag& /*DamageTag*/)
{
	if (const UWorld* World = GetWorld())
	{
		LastDamageWorldTime = World->GetTimeSeconds();
	}
}

bool UTributeAbilitySystemComponent::IsStaminaRegenDelayElapsed() const
{
	const UWorld* World = GetWorld();
	return !World || (World->GetTimeSeconds() - LastStaminaSpendWorldTime) >= StaminaRegenDelaySeconds;
}

bool UTributeAbilitySystemComponent::IsPoiseRegenDelayElapsed() const
{
	const UWorld* World = GetWorld();
	return !World || (World->GetTimeSeconds() - LastPoiseHitWorldTime) >= PoiseRegenDelaySeconds;
}

void UTributeAbilitySystemComponent::TriggerExhaustedState()
{
	if (!HasMatchingGameplayTag(CornucopiaTags::State_Exhausted))
	{
		AddLooseGameplayTag(CornucopiaTags::State_Exhausted);
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ExhaustedTimerHandle);
		World->GetTimerManager().SetTimer(ExhaustedTimerHandle, this,
		                                  &UTributeAbilitySystemComponent::ClearExhaustedState,
		                                  ExhaustedDurationSeconds, false);
	}
}

void UTributeAbilitySystemComponent::ClearExhaustedState()
{
	if (HasMatchingGameplayTag(CornucopiaTags::State_Exhausted))
	{
		RemoveLooseGameplayTag(CornucopiaTags::State_Exhausted);
	}
}

void UTributeAbilitySystemComponent::TriggerPoiseBrokenState()
{
	if (!HasMatchingGameplayTag(CornucopiaTags::State_PoiseBroken))
	{
		AddLooseGameplayTag(CornucopiaTags::State_PoiseBroken);
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PoiseBrokenTimerHandle);
		World->GetTimerManager().SetTimer(PoiseBrokenTimerHandle, this,
		                                  &UTributeAbilitySystemComponent::ClearPoiseBrokenState,
		                                  PoiseBrokenDurationSeconds, false);
	}
}

void UTributeAbilitySystemComponent::ClearPoiseBrokenState()
{
	if (HasMatchingGameplayTag(CornucopiaTags::State_PoiseBroken))
	{
		RemoveLooseGameplayTag(CornucopiaTags::State_PoiseBroken);
	}
}

void UTributeAbilitySystemComponent::SetThermalModifiers(float InClothingModC, float InFireProximityC)
{
	ClothingThermalModC = InClothingModC;
	FireProximityThermalModC = InFireProximityC;
}

const UTributeAttributeSet* UTributeAbilitySystemComponent::GetTributeAttributes() const
{
	return GetSet<UTributeAttributeSet>();
}

bool UTributeAbilitySystemComponent::DebugSetVitalByName(FName VitalName, float NewValue)
{
	FGameplayAttribute TargetAttr;
	if (VitalName == FName(TEXT("Health")))
	{
		TargetAttr = UTributeAttributeSet::GetHealthAttribute();
	}
	else if (VitalName == FName(TEXT("Stamina")))
	{
		TargetAttr = UTributeAttributeSet::GetStaminaAttribute();
	}
	else if (VitalName == FName(TEXT("Hydration")) || VitalName == FName(TEXT("Thirst")))
	{
		TargetAttr = UTributeAttributeSet::GetHydrationAttribute();
	}
	else if (VitalName == FName(TEXT("Nutrition")) || VitalName == FName(TEXT("Hunger")))
	{
		TargetAttr = UTributeAttributeSet::GetNutritionAttribute();
	}
	else if (VitalName == FName(TEXT("BodyTemp")))
	{
		TargetAttr = UTributeAttributeSet::GetBodyTempAttribute();
	}
	else if (VitalName == FName(TEXT("Poise")))
	{
		TargetAttr = UTributeAttributeSet::GetPoiseAttribute();
	}
	else if (VitalName == FName(TEXT("BleedRate")) || VitalName == FName(TEXT("Bleed")))
	{
		TargetAttr = UTributeAttributeSet::GetBleedRateAttribute();
	}
	else if (VitalName == FName(TEXT("Toxicity")))
	{
		TargetAttr = UTributeAttributeSet::GetToxicityAttribute();
	}
	else if (VitalName == FName(TEXT("Encumbrance")))
	{
		TargetAttr = UTributeAttributeSet::GetEncumbranceAttribute();
	}
	else
	{
		return false;
	}

	UGameplayEffect* OverrideGE = NewObject<UGameplayEffect>(GetTransientPackage(), NAME_None, RF_Transient);
	OverrideGE->DurationPolicy = EGameplayEffectDurationType::Instant;
	FGameplayModifierInfo Mod;
	Mod.Attribute = TargetAttr;
	Mod.ModifierOp = EGameplayModOp::Override;
	Mod.ModifierMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(NewValue));
	OverrideGE->Modifiers.Add(Mod);

	FGameplayEffectContextHandle Context = MakeEffectContext();
	FGameplayEffectSpec Spec(OverrideGE, Context, 1.0f);
	ApplyGameplayEffectSpecToSelf(Spec);
	return true;
}

FString UTributeAbilitySystemComponent::FormatVitalsSummary() const
{
	const UTributeAttributeSet* Attrs = GetTributeAttributes();
	if (!Attrs)
	{
		return TEXT("Vitals: <uninitialized>");
	}

	FGameplayTagContainer OwnedTags;
	GetOwnedGameplayTags(OwnedTags);

	return FString::Printf(
	    TEXT("HP=%.1f/%.0f | STA=%.1f/%.0f | HYD=%.1f | NUT=%.1f | TEMP=%.2fC | POISE=%.1f | BLD=%.2f | TOX=%.1f | "
	         "ENC=%.1f/%.0fkg | Tags=%s"),
	    Attrs->GetHealth(), Attrs->GetMaxHealth(), Attrs->GetStamina(), Attrs->GetEffectiveMaxStamina(),
	    Attrs->GetHydration(), Attrs->GetNutrition(), Attrs->GetBodyTemp(), Attrs->GetPoise(), Attrs->GetBleedRate(),
	    Attrs->GetToxicity(), Attrs->GetEncumbrance(), Attrs->GetMaxEncumbrance(), *OwnedTags.ToStringSimple());
}
