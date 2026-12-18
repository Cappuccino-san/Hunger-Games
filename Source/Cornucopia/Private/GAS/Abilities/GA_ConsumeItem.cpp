#include "GAS/Abilities/GA_ConsumeItem.h"
#include "Character/InventoryComponent.h"
#include "Character/TributeCharacter.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaModule.h"
#include "Engine/World.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GAS/TributeAttributeSet.h"

UGA_ConsumeItem::UGA_ConsumeItem()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;

	FGameplayTagContainer AssetTags;
	AssetTags.AddTag(CornucopiaTags::Ability_Survival_ConsumeItem);
	SetAssetTags(AssetTags);

	ActivationOwnedTags.AddTag(CornucopiaTags::State_Consuming);

	ActivationBlockedTags.AddTag(CornucopiaTags::State_Dead);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_PodiumLocked);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_ParryStaggered);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_Dodging);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_Attacking);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_BowDrawing);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_Consuming);

	CancelAbilitiesWithTag.AddTag(CornucopiaTags::Ability_Combat_BlockParry);
	CancelAbilitiesWithTag.AddTag(CornucopiaTags::Ability_Survival_FieldCraft);
}

bool UGA_ConsumeItem::CanActivateAbility(const FGameplayAbilitySpecHandle Handle,
                                         const FGameplayAbilityActorInfo* ActorInfo,
                                         const FGameplayTagContainer* SourceTags,
                                         const FGameplayTagContainer* TargetTags,
                                         FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags))
	{
		return false;
	}

	const ATributeCharacter* Tribute = ActorInfo ? Cast<ATributeCharacter>(ActorInfo->AvatarActor.Get()) : nullptr;
	const UInventoryComponent* Inv = Tribute ? Tribute->GetInventoryComponent() : nullptr;
	if (!Tribute || !Inv || Tribute->IsDead() || Tribute->IsPodiumLocked())
	{
		return false;
	}

	const FName PendingId = Tribute->PeekPendingConsumeItemId();
	if (PendingId.IsNone())
	{
		return false;
	}

	FName CanonicalId;
	FItemDataRow Row;
	if (!UInventoryComponent::ResolveItemRow(PendingId, CanonicalId, Row))
	{
		return false;
	}

	return UInventoryComponent::IsConsumableItem(CanonicalId, Row) && Inv->HasItem(CanonicalId, 1);
}

void UGA_ConsumeItem::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
                                      const FGameplayAbilityActorInfo* ActorInfo,
                                      const FGameplayAbilityActivationInfo ActivationInfo,
                                      const FGameplayEventData* /*TriggerEventData*/)
{
	ATributeCharacter* Tribute = ActorInfo ? Cast<ATributeCharacter>(ActorInfo->AvatarActor.Get()) : nullptr;
	UInventoryComponent* Inv = Tribute ? Tribute->GetInventoryComponent() : nullptr;
	if (!Tribute || !Inv)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
		return;
	}

	const FName QueryId = Tribute->ConsumePendingConsumeItemId();
	FName CanonicalId;
	FItemDataRow Row;
	if (!UInventoryComponent::ResolveItemRow(QueryId, CanonicalId, Row) ||
	    !UInventoryComponent::IsConsumableItem(CanonicalId, Row) || !Inv->HasItem(CanonicalId, 1))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
		return;
	}

	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
		return;
	}

	ActiveItemId = CanonicalId;
	ActiveItemRow = Row;
	TotalConsumeDuration =
	    (CanonicalId == FName(TEXT("MED_Bandage"))) ? BandageConsumeDurationSeconds : DefaultConsumeDurationSeconds;
	ConsumeElapsedSeconds = 0.0f;
	bCompleted = false;
	StartWorldTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;

	Tribute->SetActiveConsumeAbility(this);
	Tribute->SetLastCombatEventSummary(
	    FString::Printf(TEXT("USING %s (%.1f s)..."), *ActiveItemRow.DisplayName, TotalConsumeDuration));
}

void UGA_ConsumeItem::TickConsume(float DeltaSeconds)
{
	if (!IsActive() || bCompleted)
	{
		return;
	}

	ATributeCharacter* Tribute = Cast<ATributeCharacter>(GetAvatarActorFromActorInfo());
	const UTributeAbilitySystemComponent* ASC = Tribute ? Tribute->GetTributeAbilitySystemComponent() : nullptr;
	const UInventoryComponent* Inv = Tribute ? Tribute->GetInventoryComponent() : nullptr;
	if (!Tribute || !ASC || !Inv || Tribute->IsDead() || !Inv->HasItem(ActiveItemId, 1))
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, false, true);
		return;
	}

	// Cancel cleanly on sprint, dodge, or taking combat/hazard damage (passive bleed/toxicity DOTs do not block
	// healing)
	const bool bTookDamage = (ASC->GetLastInterruptingDamageWorldTime() > static_cast<float>(StartWorldTime) + 0.01f);
	if (Tribute->IsSprinting() || Tribute->IsDodging() || bTookDamage)
	{
		Tribute->SetLastCombatEventSummary(FString::Printf(
		    TEXT("CANCELLED %s (%s)"), *ActiveItemRow.DisplayName,
		    bTookDamage ? TEXT("took damage") : (Tribute->IsDodging() ? TEXT("dodged") : TEXT("sprint"))));
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, false, true);
		return;
	}

	ConsumeElapsedSeconds += DeltaSeconds;
	if (ConsumeElapsedSeconds >= TotalConsumeDuration)
	{
		CompleteConsumption();
	}
}

void UGA_ConsumeItem::CompleteConsumption()
{
	bCompleted = true;

	ATributeCharacter* Tribute = Cast<ATributeCharacter>(GetAvatarActorFromActorInfo());
	UTributeAbilitySystemComponent* ASC = Tribute ? Tribute->GetTributeAbilitySystemComponent() : nullptr;
	UInventoryComponent* Inv = Tribute ? Tribute->GetInventoryComponent() : nullptr;
	if (!Tribute || !ASC || !Inv || !Inv->RemoveItem(ActiveItemId, 1))
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, false, true);
		return;
	}

	if (ActiveItemId == FName(TEXT("CONS_WaterUntreated")))
	{
		// §2.2 Quarter Quell / Standard 24 biome-weighted untreated-water toxicity roll
		const FWaterConsumptionResult Res = Tribute->ConsumeUntreatedWater();
		Tribute->SetLastCombatEventSummary(
		    FString::Printf(TEXT("DRANK %s | +%.0f HYD%s"), *ActiveItemRow.DisplayName, Res.AppliedHydrationDelta,
		                    Res.bWasToxic ? TEXT(" | CONTAMINATED (+35 TOX!)") : TEXT(" (Clean)")));
	}
	else if (ActiveItemId == FName(TEXT("MED_Bandage")))
	{
		// §2.2 Bandage clears 100% of BleedRate and restores +22 HP
		ASC->ApplyInstantVitalDelta(ActiveItemRow.RestoreHealth, 0.0f, ActiveItemRow.RestoreHydration,
		                            ActiveItemRow.RestoreNutrition, -UTributeAttributeSet::MaxBleedRateValue,
		                            ActiveItemRow.ToxicityDelta);
		Tribute->SetLastCombatEventSummary(
		    FString::Printf(TEXT("BANDAGED | +%.0f HP | BLEED CLEARED"), ActiveItemRow.RestoreHealth));
	}
	else
	{
		ASC->ApplyInstantVitalDelta(ActiveItemRow.RestoreHealth, 0.0f, ActiveItemRow.RestoreHydration,
		                            ActiveItemRow.RestoreNutrition, 0.0f, ActiveItemRow.ToxicityDelta);
		Tribute->SetLastCombatEventSummary(
		    FString::Printf(TEXT("CONSUMED %s | HP%+.0f HYD%+.0f NUT%+.0f TOX%+.0f"), *ActiveItemRow.DisplayName,
		                    ActiveItemRow.RestoreHealth, ActiveItemRow.RestoreHydration, ActiveItemRow.RestoreNutrition,
		                    ActiveItemRow.ToxicityDelta));
	}

	UE_LOG(LogCornucopia, Log, TEXT("UGA_ConsumeItem[%s] completed %s"), *Tribute->GetName(), *ActiveItemId.ToString());
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, false, false);
}

void UGA_ConsumeItem::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
                                 const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility,
                                 bool bWasCancelled)
{
	if (ATributeCharacter* Tribute = ActorInfo ? Cast<ATributeCharacter>(ActorInfo->AvatarActor.Get()) : nullptr)
	{
		Tribute->SetActiveConsumeAbility(nullptr);
	}

	ActiveItemId = NAME_None;
	ConsumeElapsedSeconds = 0.0f;
	bCompleted = false;
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
