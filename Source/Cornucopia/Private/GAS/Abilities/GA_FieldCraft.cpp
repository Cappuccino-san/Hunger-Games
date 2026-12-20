#include "GAS/Abilities/GA_FieldCraft.h"
#include "AI/TributeAIController.h"
#include "Character/InventoryComponent.h"
#include "Character/TributeCharacter.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaModule.h"
#include "Engine/World.h"
#include "GAS/TributeAbilitySystemComponent.h"

UGA_FieldCraft::UGA_FieldCraft()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;

	FGameplayTagContainer AssetTags;
	AssetTags.AddTag(CornucopiaTags::Ability_Survival_FieldCraft);
	SetAssetTags(AssetTags);

	ActivationOwnedTags.AddTag(CornucopiaTags::State_Crafting);

	ActivationBlockedTags.AddTag(CornucopiaTags::State_Dead);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_PodiumLocked);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_ParryStaggered);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_Dodging);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_Attacking);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_BowDrawing);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_Crafting);

	CancelAbilitiesWithTag.AddTag(CornucopiaTags::Ability_Combat_BlockParry);
	CancelAbilitiesWithTag.AddTag(CornucopiaTags::Ability_Survival_ConsumeItem);
}

bool UGA_FieldCraft::CanActivateAbility(const FGameplayAbilitySpecHandle Handle,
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
	const UCraftingComponent* CraftComp = Tribute ? Tribute->GetCraftingComponent() : nullptr;
	if (!Tribute || !CraftComp || Tribute->IsDead() || Tribute->IsPodiumLocked() || Tribute->IsSprinting())
	{
		return false;
	}

	const FName PendingId = CraftComp->PeekPendingRecipeId();
	if (PendingId.IsNone())
	{
		return false;
	}

	FString UnusedReason;
	return CraftComp->CanCraftRecipe(PendingId, UnusedReason);
}

void UGA_FieldCraft::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
                                     const FGameplayAbilityActorInfo* ActorInfo,
                                     const FGameplayAbilityActivationInfo ActivationInfo,
                                     const FGameplayEventData* /*TriggerEventData*/)
{
	ATributeCharacter* Tribute = ActorInfo ? Cast<ATributeCharacter>(ActorInfo->AvatarActor.Get()) : nullptr;
	UCraftingComponent* CraftComp = Tribute ? Tribute->GetCraftingComponent() : nullptr;
	if (!Tribute || !CraftComp)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
		return;
	}

	const FName RecipeId = CraftComp->ConsumePendingRecipeId();
	FString BlockedReason;
	if (!UCraftingComponent::ResolveRecipe(RecipeId, ActiveEntry) ||
	    !CraftComp->CanCraftRecipe(RecipeId, BlockedReason))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
		return;
	}

	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
		return;
	}

	EffectiveDurationSeconds = CraftComp->GetEffectiveCraftDuration(ActiveEntry.RecipeId);
	CraftElapsedSeconds = 0.0f;
	bCompleted = false;
	CancelReason.Reset();
	StartWorldTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;

	Tribute->SetActiveFieldCraftAbility(this);
	CraftComp->NotifyAbilityCraftStarted(this, ActiveEntry, EffectiveDurationSeconds);
	Tribute->SetLastCombatEventSummary(
	    FString::Printf(TEXT("CRAFTING %s (%.1f s)..."), *ActiveEntry.Row.DisplayName, EffectiveDurationSeconds));
	ATributeAIController::ReportTributeNoiseEvent(Tribute, FName(TEXT("FieldCraft")),
	                                              ActiveEntry.Row.NoiseRadiusMeters * 100.0f, 0.85f);

	UE_LOG(LogCornucopia, Log, TEXT("UGA_FieldCraft[%s] started %s | Duration=%.2f s | Noise=%.1f m"),
	       *Tribute->GetName(), *ActiveEntry.RecipeId.ToString(), EffectiveDurationSeconds,
	       ActiveEntry.Row.NoiseRadiusMeters);
}

void UGA_FieldCraft::TickFieldCraft(float DeltaSeconds)
{
	if (!IsActive() || bCompleted)
	{
		return;
	}

	ATributeCharacter* Tribute = Cast<ATributeCharacter>(GetAvatarActorFromActorInfo());
	const UTributeAbilitySystemComponent* ASC = Tribute ? Tribute->GetTributeAbilitySystemComponent() : nullptr;
	UCraftingComponent* CraftComp = Tribute ? Tribute->GetCraftingComponent() : nullptr;
	if (!Tribute || !ASC || !CraftComp || Tribute->IsDead())
	{
		CancelFieldCraft(TEXT("Interrupted"));
		return;
	}

	// Cancel cleanly if tribute sprints, dodges, attacks, blocks, draws bow, or takes combat/hazard damage
	const bool bTookDamage = (ASC->GetLastInterruptingDamageWorldTime() > static_cast<float>(StartWorldTime) + 0.01f);
	if (bTookDamage)
	{
		CancelFieldCraft(TEXT("Took damage"));
		return;
	}
	if (Tribute->IsSprinting())
	{
		CancelFieldCraft(TEXT("Sprinted"));
		return;
	}
	if (Tribute->IsDodging() || Tribute->IsSliding())
	{
		CancelFieldCraft(TEXT("Dodged"));
		return;
	}
	if (Tribute->IsAttacking() || Tribute->IsBlocking() || Tribute->IsBowDrawing())
	{
		CancelFieldCraft(TEXT("Combat action"));
		return;
	}

	// Verify ingredients are still held (e.g. not dropped mid-craft)
	FString BlockedReason;
	if (!CraftComp->CanCraftRecipe(ActiveEntry.RecipeId, BlockedReason))
	{
		CancelFieldCraft(BlockedReason);
		return;
	}

	CraftElapsedSeconds += DeltaSeconds;
	CraftComp->NotifyAbilityCraftTick(CraftElapsedSeconds, EffectiveDurationSeconds);

	if (CraftElapsedSeconds >= EffectiveDurationSeconds)
	{
		CompleteFieldCraft();
	}
}

void UGA_FieldCraft::CancelFieldCraft(const FString& Reason)
{
	if (!IsActive() || bCompleted)
	{
		return;
	}

	CancelReason = Reason.IsEmpty() ? TEXT("Cancelled") : Reason;
	if (ATributeCharacter* Tribute = Cast<ATributeCharacter>(GetAvatarActorFromActorInfo()))
	{
		Tribute->SetLastCombatEventSummary(
		    FString::Printf(TEXT("CRAFT CANCELLED: %s (%s)"), *ActiveEntry.Row.DisplayName, *CancelReason));
	}

	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, false, true);
}

void UGA_FieldCraft::CompleteFieldCraft()
{
	bCompleted = true;

	ATributeCharacter* Tribute = Cast<ATributeCharacter>(GetAvatarActorFromActorInfo());
	UInventoryComponent* Inv = Tribute ? Tribute->GetInventoryComponent() : nullptr;
	UCraftingComponent* CraftComp = Tribute ? Tribute->GetCraftingComponent() : nullptr;
	if (!Tribute || !Inv || !CraftComp)
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, false, true);
		return;
	}

	// Atomically verify and consume ingredients
	const bool bHasIng1 = ActiveEntry.Row.Ingredient1Id.IsNone() || ActiveEntry.Row.Ingredient1Count <= 0 ||
	                      Inv->HasItem(ActiveEntry.Row.Ingredient1Id, ActiveEntry.Row.Ingredient1Count);
	const bool bHasIng2 = ActiveEntry.Row.Ingredient2Id.IsNone() || ActiveEntry.Row.Ingredient2Count <= 0 ||
	                      Inv->HasItem(ActiveEntry.Row.Ingredient2Id, ActiveEntry.Row.Ingredient2Count);
	if (!bHasIng1 || !bHasIng2)
	{
		CancelFieldCraft(TEXT("Missing ingredients"));
		return;
	}

	if (!ActiveEntry.Row.Ingredient1Id.IsNone() && ActiveEntry.Row.Ingredient1Count > 0)
	{
		Inv->RemoveItem(ActiveEntry.Row.Ingredient1Id, ActiveEntry.Row.Ingredient1Count);
	}
	if (!ActiveEntry.Row.Ingredient2Id.IsNone() && ActiveEntry.Row.Ingredient2Count > 0)
	{
		Inv->RemoveItem(ActiveEntry.Row.Ingredient2Id, ActiveEntry.Row.Ingredient2Count);
	}

	int32 AddedQty = 0;
	Inv->AddItem(ActiveEntry.Row.OutputItemId, FMath::Max(1, ActiveEntry.Row.OutputQuantity), AddedQty,
	             /*bAutoAssignQuickSlot=*/true, /*bAutoEquipIfUnarmed=*/true, /*bIgnoreWeightLimit=*/true);

	CraftComp->NotifyAbilityCraftCompleted(ActiveEntry);

	const FString DoneMsg = FString::Printf(TEXT("CRAFTED %s x%d (Noise=%.0fm)"), *ActiveEntry.Row.DisplayName,
	                                        AddedQty, ActiveEntry.Row.NoiseRadiusMeters);
	Tribute->SetLastCombatEventSummary(DoneMsg);
	UE_LOG(LogCornucopia, Log, TEXT("UGA_FieldCraft[%s] %s"), *Tribute->GetName(), *DoneMsg);

	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, false, false);
}

void UGA_FieldCraft::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
                                const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility,
                                bool bWasCancelled)
{
	if (ATributeCharacter* Tribute = ActorInfo ? Cast<ATributeCharacter>(ActorInfo->AvatarActor.Get()) : nullptr)
	{
		Tribute->SetActiveFieldCraftAbility(nullptr);
		if (!bCompleted)
		{
			if (UCraftingComponent* CraftComp = Tribute->GetCraftingComponent())
			{
				CraftComp->NotifyAbilityCraftCancelled(CancelReason.IsEmpty() ? TEXT("Interrupted") : CancelReason);
			}
		}
	}

	CraftElapsedSeconds = 0.0f;
	bCompleted = false;
	CancelReason.Reset();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
