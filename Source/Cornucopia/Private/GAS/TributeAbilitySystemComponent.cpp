#include "GAS/TributeAbilitySystemComponent.h"
#include "AI/TributeTrustSubsystem.h"
#include "Arena/ArenaGeneratorSubsystem.h"
#include "Character/TributeCharacter.h"
#include "Core/CornucopiaGameState.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaModule.h"
#include "Core/CornucopiaRNGSubsystem.h"
#include "Data/CornucopiaDataRows.h"
#include "Engine/DataTable.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GAS/Abilities/GA_BlockParry.h"
#include "GAS/Abilities/GA_ConsumeItem.h"
#include "GAS/Abilities/GA_Dodge.h"
#include "GAS/Abilities/GA_FieldCraft.h"
#include "GAS/Abilities/GA_MeleeAttack.h"
#include "GAS/Abilities/GA_RangedBow.h"
#include "GAS/Abilities/GA_ThrowWeapon.h"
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

} // namespace

UTributeAbilitySystemComponent::UTributeAbilitySystemComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UTributeAbilitySystemComponent::TickComponent(float DeltaTime, ELevelTick TickType,
                                                   FActorComponentTickFunction* ThisTickFunction)
{
	if (bPendingStaggeredVitalsStart)
	{
		TickPendingVitalsDecayStart();
	}
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
}

void UTributeAbilitySystemComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(VitalsStaggerTimerHandle);
		World->GetTimerManager().ClearTimer(ExhaustedTimerHandle);
		World->GetTimerManager().ClearTimer(PoiseBrokenTimerHandle);
		World->GetTimerManager().ClearTimer(ParryStaggerTimerHandle);
		World->GetTimerManager().ClearTimer(SnaredTimerHandle);
		World->GetTimerManager().ClearTimer(InCombatTimerHandle);
	}
	StopVitalsDecayEffect();
	ClearActiveTokenEffect();
	Super::EndPlay(EndPlayReason);
}

void UTributeAbilitySystemComponent::GrantDefaultCombatAbilities()
{
	if (bDefaultCombatAbilitiesGranted)
	{
		return;
	}
	bDefaultCombatAbilitiesGranted = true;

	const TSubclassOf<UGameplayAbility> CombatAbilities[] = {
	    UGA_MeleeAttack::StaticClass(), UGA_BlockParry::StaticClass(), UGA_RangedBow::StaticClass(),
	    UGA_ThrowWeapon::StaticClass(), UGA_Dodge::StaticClass(),      UGA_FieldCraft::StaticClass(),
	    UGA_ConsumeItem::StaticClass(),
	};

	for (const TSubclassOf<UGameplayAbility>& AbilityClass : CombatAbilities)
	{
		if (AbilityClass)
		{
			GiveAbility(FGameplayAbilitySpec(AbilityClass, /*Level=*/1, INDEX_NONE, GetOwner()));
		}
	}
}

void UTributeAbilitySystemComponent::EnsureEffectTemplatesCreated()
{
	if (!VitalsDecayEffectTemplate)
	{
		VitalsDecayEffectTemplate = NewObject<UGameplayEffect>(this, TEXT("GE_TributeVitalsDecay_Runtime"));
		VitalsDecayEffectTemplate->DurationPolicy = EGameplayEffectDurationType::Infinite;
		VitalsDecayEffectTemplate->Period = FScalableFloat(VitalsTickPeriodSeconds);
		VitalsDecayEffectTemplate->bExecutePeriodicEffectOnApplication = false;

		// Single consolidated GAS ExecutionCalculation applies all 7 §2.2 survival vital deltas + attrition DPS
		// in one ProcessEvent (eliminating 7x redundant MMC BlueprintNativeEvent + PostGameplayEffectExecute overhead).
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

	if (!bBiomeSamplesCached)
	{
		for (int32 Idx = 0; Idx < 5; ++Idx)
		{
			CachedBiomeSamples[Idx] = MakeDefaultBiomeEnvironment(static_cast<EBiomeArchetype>(Idx));
		}
		if (CachedBiomeTable)
		{
			TArray<FArenaBiomeRow*> Rows;
			CachedBiomeTable->GetAllRows<FArenaBiomeRow>(TEXT("CacheBiomeEnvironment"), Rows);
			for (const FArenaBiomeRow* Row : Rows)
			{
				if (Row)
				{
					const int32 BiomeIdx = static_cast<int32>(Row->BiomeType);
					if (BiomeIdx >= 0 && BiomeIdx < 5)
					{
						FBiomeEnvironmentSample& Sample = CachedBiomeSamples[BiomeIdx];
						Sample.BiomeType = Row->BiomeType;
						Sample.AmbientTempC = Row->AmbientTempC;
						Sample.HydrationDrainMult = Row->HydrationDrainMult;
						Sample.StandardToxicWaterChance = Row->StandardToxicWaterChance;
						Sample.QuarterQuellToxicWaterChance = Row->QuarterQuellToxicWaterChance;
					}
				}
			}
		}
		bBiomeSamplesCached = true;
	}
}

float UTributeAbilitySystemComponent::ComputeVitalsStaggerDelaySeconds(int32 InTributeId)
{
	if (InTributeId <= 0)
	{
		return 0.0f;
	}

	const int32 Slot = InTributeId % VitalsStaggerSlotCount;
	if (Slot <= 0)
	{
		return 0.0f;
	}

	return (static_cast<float>(Slot) / static_cast<float>(VitalsStaggerSlotCount)) * VitalsTickPeriodSeconds;
}

void UTributeAbilitySystemComponent::ApplyVitalsDecayEffectNow()
{
	if (ActiveVitalsDecayHandle.IsValid() || HasMatchingGameplayTag(CornucopiaTags::State_Dead))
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

void UTributeAbilitySystemComponent::TickPendingVitalsDecayStart()
{
	if (!bPendingStaggeredVitalsStart)
	{
		return;
	}

	if (HasMatchingGameplayTag(CornucopiaTags::State_Dead))
	{
		bPendingStaggeredVitalsStart = false;
		return;
	}

	if (GFrameCounter >= PendingVitalsStartFrame)
	{
		bPendingStaggeredVitalsStart = false;
		ApplyVitalsDecayEffectNow();
	}
}

void UTributeAbilitySystemComponent::StartVitalsDecayEffect()
{
	bVitalsDecayRequested = true;
	if (ActiveVitalsDecayHandle.IsValid() || bPendingStaggeredVitalsStart)
	{
		return;
	}

	int32 OwnerTributeId = INDEX_NONE;
	if (const ATributeCharacter* Tribute = Cast<ATributeCharacter>(GetAvatarActor()))
	{
		OwnerTributeId = Tribute->GetTributeId();
	}

	AppliedVitalsStaggerTributeId = OwnerTributeId;

	if (OwnerTributeId > 0)
	{
		// Frame-counter stagger guarantees 48 tributes spread strictly across 15 distinct frames even after
		// a multi-second map-load / terrain-scatter frame (unlike wall-time SetTimer which collapses in one tick).
		const uint64 FrameSlot = static_cast<uint64>(OwnerTributeId % VitalsStaggerFrameSpan);
		PendingVitalsStartFrame = GFrameCounter + 2ULL + FrameSlot;
		bPendingStaggeredVitalsStart = true;
		return;
	}

	ApplyVitalsDecayEffectNow();
}

void UTributeAbilitySystemComponent::ApplyVitalsDecayStaggerForTributeId(int32 InTributeId)
{
	if (InTributeId <= 0 || AppliedVitalsStaggerTributeId == InTributeId ||
	    HasMatchingGameplayTag(CornucopiaTags::State_Dead))
	{
		return;
	}

	const bool bWasActiveOrPending =
	    bVitalsDecayRequested || bPendingStaggeredVitalsStart || ActiveVitalsDecayHandle.IsValid();
	AppliedVitalsStaggerTributeId = InTributeId;
	if (!bWasActiveOrPending)
	{
		return;
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(VitalsStaggerTimerHandle);
	}
	if (ActiveVitalsDecayHandle.IsValid())
	{
		RemoveActiveGameplayEffect(ActiveVitalsDecayHandle);
		ActiveVitalsDecayHandle.Invalidate();
	}

	const uint64 FrameSlot = static_cast<uint64>(InTributeId % VitalsStaggerFrameSpan);
	PendingVitalsStartFrame = GFrameCounter + 2ULL + FrameSlot;
	bPendingStaggeredVitalsStart = true;
}

void UTributeAbilitySystemComponent::StopVitalsDecayEffect()
{
	bVitalsDecayRequested = false;
	bPendingStaggeredVitalsStart = false;
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(VitalsStaggerTimerHandle);
	}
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
	const FCombatDamageResult Res = ApplyCombatDamageViaGAS(BaseDamage, DamageTag, InstigatorActor, CauserActor,
	                                                        PoiseDamage, BleedApply, ToxicityApply, HitBoneName);
	return Res.bApplied;
}

FCombatDamageResult UTributeAbilitySystemComponent::ApplyCombatDamageViaGAS(float BaseDamage, FGameplayTag DamageTag,
                                                                            AActor* InstigatorActor,
                                                                            AActor* CauserActor, float PoiseDamage,
                                                                            float BleedApply, float ToxicityApply,
                                                                            FName HitBoneName)
{
	FCombatDamageResult Result;
	Result.HitBoneName = HitBoneName;
	Result.BoneMultiplier = UExecCalc_CombatDamage::GetBoneZoneMultiplier(HitBoneName);

	if (HasMatchingGameplayTag(CornucopiaTags::State_Dead))
	{
		return Result;
	}

	EnsureEffectTemplatesCreated();
	if (!CombatDamageEffectTemplate)
	{
		return Result;
	}

	const bool bIsMeleeLight = (DamageTag == CornucopiaTags::Damage_Melee_Light);
	const bool bIsMeleeHeavy = (DamageTag == CornucopiaTags::Damage_Melee_Heavy);
	const bool bIsMelee = bIsMeleeLight || bIsMeleeHeavy;
	const bool bIsBallistic =
	    (DamageTag == CornucopiaTags::Damage_Ballistic_Arrow) || (DamageTag == CornucopiaTags::Damage_Ballistic_Thrown);

	const UTributeAttributeSet* Attrs = GetTributeAttributes();
	const float HealthBefore = Attrs ? Attrs->GetHealth() : 0.0f;
	const bool bWasPoiseBrokenBefore = HasMatchingGameplayTag(CornucopiaTags::State_PoiseBroken);
	const bool bWasDodging = HasMatchingGameplayTag(CornucopiaTags::State_Dodging);
	const bool bWasParryWindow = HasMatchingGameplayTag(CornucopiaTags::State_ParryWindow);
	const bool bWasBlocking = HasMatchingGameplayTag(CornucopiaTags::State_Blocking);

	FGameplayEffectContextHandle ContextHandle = MakeEffectContext();
	ContextHandle.AddInstigator(InstigatorActor ? InstigatorActor : GetOwner(),
	                            CauserActor ? CauserActor : InstigatorActor);

	FGameplayEffectSpec Spec(CombatDamageEffectTemplate, ContextHandle, 1.0f);
	if (DamageTag.IsValid())
	{
		Spec.AddDynamicAssetTag(DamageTag);
	}

	Spec.SetSetByCallerMagnitude(CornucopiaTags::Data_Damage_Base, BaseDamage);
	Spec.SetSetByCallerMagnitude(CornucopiaTags::Data_Damage_Poise, PoiseDamage);
	Spec.SetSetByCallerMagnitude(CornucopiaTags::Data_Damage_Bleed, BleedApply);
	Spec.SetSetByCallerMagnitude(CornucopiaTags::Data_Damage_Toxicity, ToxicityApply);
	Spec.SetSetByCallerMagnitude(CornucopiaTags::Data_Damage_BoneMultiplier, Result.BoneMultiplier);

	ApplyGameplayEffectSpecToSelf(Spec);
	Result.bApplied = true;

	const float HealthAfter = Attrs ? Attrs->GetHealth() : 0.0f;
	Result.FinalHealthDamage = FMath::Max(0.0f, HealthBefore - HealthAfter);
	Result.bWasLethal = HasMatchingGameplayTag(CornucopiaTags::State_Dead);
	Result.bCausedPoiseBreak = !bWasPoiseBrokenBefore && HasMatchingGameplayTag(CornucopiaTags::State_PoiseBroken);

	if ((bIsMelee || bIsBallistic) && bWasDodging)
	{
		Result.bWasDodged = true;
	}
	else if (bIsMelee && bWasParryWindow)
	{
		Result.bWasParried = true;
		HandleSuccessfulParryAgainst(InstigatorActor);
	}
	else if (bIsMeleeHeavy && bWasBlocking)
	{
		Result.bBrokeBlock = true;
		BreakActiveBlock();
	}
	else if (bIsMeleeLight && bWasBlocking)
	{
		Result.bWasBlocked = true;
	}

	if (bIsMelee || bIsBallistic)
	{
		NotifyCombatEngagement();
		if (ATributeCharacter* AttackerChar = Cast<ATributeCharacter>(InstigatorActor))
		{
			if (UTributeAbilitySystemComponent* AttackerASC = AttackerChar->GetTributeAbilitySystemComponent())
			{
				AttackerASC->NotifyCombatEngagement();
			}
		}

		if (!Result.bWasDodged && !Result.bWasParried && !Result.bWasBlocked && !Result.bWasLethal &&
		    Result.FinalHealthDamage > 0.0f)
		{
			if (ATributeCharacter* VictimChar = Cast<ATributeCharacter>(GetAvatarActor()))
			{
				VictimChar->PlayHitReactMontage();
				VictimChar->SpawnBloodBurstAtGround();
			}
		}

		// [M3.03] Immediate betrayal on ally combat damage (severs trust to -1.0 & shatters alliance)
		if (!Result.bWasDodged && !Result.bWasParried && Result.FinalHealthDamage > 0.0f)
		{
			const ATributeCharacter* AttackerChar = Cast<ATributeCharacter>(InstigatorActor);
			const ATributeCharacter* VictimChar = Cast<ATributeCharacter>(GetAvatarActor());
			if (IsValid(AttackerChar) && IsValid(VictimChar) && AttackerChar != VictimChar &&
			    !AttackerChar->IsTrainingDummy() && !VictimChar->IsTrainingDummy())
			{
				if (UWorld* World = GetWorld())
				{
					if (UTributeTrustSubsystem* TrustSub = World->GetSubsystem<UTributeTrustSubsystem>())
					{
						TrustSub->NotifyCombatDamage(AttackerChar->GetTributeId(), VictimChar->GetTributeId(),
						                             Result.FinalHealthDamage);
					}
				}
			}
		}
	}

	return Result;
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

	if (bBiomeSamplesCached)
	{
		const int32 BiomeIdx = static_cast<int32>(BiomeType);
		if (BiomeIdx >= 0 && BiomeIdx < 5)
		{
			return CachedBiomeSamples[BiomeIdx];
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

void UTributeAbilitySystemComponent::NotifyDamageTaken(float /*DamageAmount*/, const FGameplayTag& DamageTag)
{
	if (const UWorld* World = GetWorld())
	{
		const double Now = World->GetTimeSeconds();
		LastDamageWorldTime = Now;

		// Passive survival DOTs (bleed, toxicity, dehydration, starvation) and perimeter zone edge ticks must not
		// cancel emergency bandaging/antidote consumption.
		const bool bIsPassiveSurvivalDot = (DamageTag == CornucopiaTags::Damage_Survival_Bleed) ||
		                                   (DamageTag == CornucopiaTags::Damage_Survival_Dehydration) ||
		                                   (DamageTag == CornucopiaTags::Damage_Survival_Starvation) ||
		                                   (DamageTag == CornucopiaTags::Damage_Survival_Toxicity) ||
		                                   (DamageTag == CornucopiaTags::Damage_Hazard_Zone);
		if (!bIsPassiveSurvivalDot)
		{
			LastInterruptingDamageWorldTime = Now;
		}
	}
}

void UTributeAbilitySystemComponent::NotifyBleedApplied()
{
	if (const UWorld* World = GetWorld())
	{
		LastBleedAppliedWorldTime = World->GetTimeSeconds();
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

void UTributeAbilitySystemComponent::TriggerParryStaggerState(float DurationSeconds)
{
	const float ClampedDuration = FMath::Max(0.1f, DurationSeconds);

	// §2.1 Successful parry: -100% attacker Poise + 1.2 s stagger + cancel active offense
	if (UTributeAttributeSet* MutableAttrs = const_cast<UTributeAttributeSet*>(GetTributeAttributes()))
	{
		MutableAttrs->SetPoise(0.0f);
	}
	NotifyPoiseHit();
	TriggerPoiseBrokenState();

	FGameplayTagContainer CancelTags;
	CancelTags.AddTag(CornucopiaTags::Ability_Combat_MeleeLight);
	CancelTags.AddTag(CornucopiaTags::Ability_Combat_MeleeHeavy);
	CancelTags.AddTag(CornucopiaTags::Ability_Combat_RangedBow);
	CancelTags.AddTag(CornucopiaTags::Ability_Combat_ThrowWeapon);
	CancelAbilities(&CancelTags);

	if (!HasMatchingGameplayTag(CornucopiaTags::State_ParryStaggered))
	{
		AddLooseGameplayTag(CornucopiaTags::State_ParryStaggered);
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ParryStaggerTimerHandle);
		World->GetTimerManager().SetTimer(ParryStaggerTimerHandle, this,
		                                  &UTributeAbilitySystemComponent::ClearParryStaggerState, ClampedDuration,
		                                  false);
	}

	if (ATributeCharacter* StaggeredChar = Cast<ATributeCharacter>(GetAvatarActor()))
	{
		StaggeredChar->PlayParryStaggerMontage();
		StaggeredChar->SetLastCombatEventSummary(
		    FString::Printf(TEXT("PARRY STAGGERED (%.2f s, Poise -> 0)"), ClampedDuration));
	}
}

void UTributeAbilitySystemComponent::ClearParryStaggerState()
{
	if (HasMatchingGameplayTag(CornucopiaTags::State_ParryStaggered))
	{
		RemoveLooseGameplayTag(CornucopiaTags::State_ParryStaggered);
	}
}

void UTributeAbilitySystemComponent::TriggerSnaredState(float DurationSeconds)
{
	const float ClampedDuration = FMath::Max(0.25f, DurationSeconds);
	if (!HasMatchingGameplayTag(CornucopiaTags::State_Snared))
	{
		AddLooseGameplayTag(CornucopiaTags::State_Snared);
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(SnaredTimerHandle);
		World->GetTimerManager().SetTimer(SnaredTimerHandle, this, &UTributeAbilitySystemComponent::ClearSnaredState,
		                                  ClampedDuration, false);
	}
}

void UTributeAbilitySystemComponent::ClearSnaredState()
{
	if (HasMatchingGameplayTag(CornucopiaTags::State_Snared))
	{
		RemoveLooseGameplayTag(CornucopiaTags::State_Snared);
	}
}

void UTributeAbilitySystemComponent::HandleSuccessfulParryAgainst(AActor* ParriedAttacker)
{
	// 1. Defender stamina restore (+22 Stamina & clear Exhausted)
	if (HasMatchingGameplayTag(CornucopiaTags::State_Exhausted))
	{
		ClearExhaustedState();
	}
	ApplyInstantVitalDelta(0.0f, ParryStaminaRestoreAmount, 0.0f, 0.0f, 0.0f, 0.0f);

	ATributeCharacter* DefenderChar = Cast<ATributeCharacter>(GetAvatarActor());
	ATributeCharacter* AttackerChar = Cast<ATributeCharacter>(ParriedAttacker);

	// 2. Attacker poise break (-100% Poise) + 1.2 s stagger
	if (AttackerChar)
	{
		if (UTributeAbilitySystemComponent* AttackerASC = AttackerChar->GetTributeAbilitySystemComponent())
		{
			AttackerASC->TriggerParryStaggerState(ParryStaggerDurationSeconds);
		}
		AttackerChar->TriggerCombatHitStop(UGA_MeleeAttack::ParryHitStopSeconds);
	}

	// 3. §2.1 65 ms Parry hit-stop (0.08 local time dilation) on defender too
	if (DefenderChar)
	{
		DefenderChar->TriggerCombatHitStop(UGA_MeleeAttack::ParryHitStopSeconds);
		const FString Msg =
		    FString::Printf(TEXT("PARRIED %s! (0 dmg, +%.0f STA, %.1f s stagger, 65 ms hit-stop)"),
		                    *GetNameSafe(ParriedAttacker), ParryStaminaRestoreAmount, ParryStaggerDurationSeconds);
		DefenderChar->SetLastCombatEventSummary(Msg);
	}

	UE_LOG(LogCornucopia, Log,
	       TEXT("PARRY SUCCESS | Defender=%s | Attacker=%s | +%.0f STA | Attacker Poise->0 & %.1f s Stagger"),
	       *GetNameSafe(GetAvatarActor()), *GetNameSafe(ParriedAttacker), ParryStaminaRestoreAmount,
	       ParryStaggerDurationSeconds);
}

void UTributeAbilitySystemComponent::BreakActiveBlock()
{
	FGameplayTagContainer BlockTags;
	BlockTags.AddTag(CornucopiaTags::Ability_Combat_BlockParry);
	CancelAbilities(&BlockTags);

	if (HasMatchingGameplayTag(CornucopiaTags::State_Blocking))
	{
		RemoveLooseGameplayTag(CornucopiaTags::State_Blocking);
	}
	if (HasMatchingGameplayTag(CornucopiaTags::State_ParryWindow))
	{
		RemoveLooseGameplayTag(CornucopiaTags::State_ParryWindow);
	}

	if (ATributeCharacter* VictimChar = Cast<ATributeCharacter>(GetAvatarActor()))
	{
		VictimChar->SetLastCombatEventSummary(TEXT("GUARD BROKEN by Heavy Attack!"));
	}
}

void UTributeAbilitySystemComponent::NotifyCombatEngagement()
{
	if (HasMatchingGameplayTag(CornucopiaTags::State_Dead))
	{
		return;
	}

	if (!HasMatchingGameplayTag(CornucopiaTags::State_InCombat))
	{
		AddLooseGameplayTag(CornucopiaTags::State_InCombat);
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(InCombatTimerHandle);
		World->GetTimerManager().SetTimer(InCombatTimerHandle, this,
		                                  &UTributeAbilitySystemComponent::ClearInCombatState, InCombatDurationSeconds,
		                                  false);
	}
}

void UTributeAbilitySystemComponent::ClearInCombatState()
{
	if (HasMatchingGameplayTag(CornucopiaTags::State_InCombat))
	{
		RemoveLooseGameplayTag(CornucopiaTags::State_InCombat);
	}
}

void UTributeAbilitySystemComponent::SetThermalModifiers(float InClothingModC, float InFireProximityC)
{
	ClothingThermalModC = InClothingModC;
	FireProximityThermalModC = InFireProximityC;
}

void UTributeAbilitySystemComponent::SetHazardSourceOverlap(UObject* HazardSource, bool bIsOverlapping)
{
	for (auto It = ActiveHazardSources.CreateIterator(); It; ++It)
	{
		if (!It->IsValid())
		{
			It.RemoveCurrent();
		}
	}

	if (IsValid(HazardSource))
	{
		if (bIsOverlapping)
		{
			ActiveHazardSources.Add(HazardSource);
		}
		else
		{
			ActiveHazardSources.Remove(HazardSource);
		}
	}

	const bool bShouldHaveTag = !ActiveHazardSources.IsEmpty();
	const bool bHasTag = HasMatchingGameplayTag(CornucopiaTags::State_InHazard);
	if (bShouldHaveTag && !bHasTag)
	{
		AddLooseGameplayTag(CornucopiaTags::State_InHazard);
	}
	else if (!bShouldHaveTag && bHasTag)
	{
		RemoveLooseGameplayTag(CornucopiaTags::State_InHazard);
	}
}

bool UTributeAbilitySystemComponent::IsInAnyHazard() const
{
	return HasMatchingGameplayTag(CornucopiaTags::State_InHazard);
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
