#include "GAS/Abilities/GA_BlockParry.h"
#include "AbilitySystemComponent.h"
#include "Character/TributeCharacter.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaModule.h"
#include "Engine/World.h"
#include "TimerManager.h"

UGA_BlockParry::UGA_BlockParry()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;

	FGameplayTagContainer AssetTags;
	AssetTags.AddTag(CornucopiaTags::Ability_Combat_BlockParry);
	SetAssetTags(AssetTags);

	ActivationBlockedTags.AddTag(CornucopiaTags::State_Dead);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_PodiumLocked);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_ParryStaggered);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_Dodging);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_Attacking);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_BowDrawing);
}

bool UGA_BlockParry::CanActivateAbility(const FGameplayAbilitySpecHandle Handle,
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
	return Tribute && !Tribute->IsDead() && !Tribute->IsPodiumLocked();
}

void UGA_BlockParry::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
                                     const FGameplayAbilityActorInfo* ActorInfo,
                                     const FGameplayAbilityActivationInfo ActivationInfo,
                                     const FGameplayEventData* /*TriggerEventData*/)
{
	ATributeCharacter* Tribute = ActorInfo ? Cast<ATributeCharacter>(ActorInfo->AvatarActor.Get()) : nullptr;
	UAbilitySystemComponent* ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
	UWorld* World = GetWorld();
	if (!Tribute || !ASC || !World || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
		return;
	}

	bTapParryOnly = Tribute->ConsumePendingTapParryOnlyFlag();
	bParryWindowTagApplied = false;
	bBlockingTagApplied = false;
	Tribute->SetActiveBlockParryAbility(this);
	Tribute->PlayBlockMontage();

	// §2.1: Universal 180 ms State.ParryWindow (guarded by 0.35 s re-trigger cooldown to prevent spam)
	const double Now = World->GetTimeSeconds();
	if ((Now - LastParryWindowStartWorldTime) >= ParryRetriggerCooldownSeconds)
	{
		LastParryWindowStartWorldTime = Now;
		if (!ASC->HasMatchingGameplayTag(CornucopiaTags::State_ParryWindow))
		{
			ASC->AddLooseGameplayTag(CornucopiaTags::State_ParryWindow);
		}
		bParryWindowTagApplied = true;
		World->GetTimerManager().SetTimer(ParryWindowTimerHandle, this, &UGA_BlockParry::CloseParryWindow,
		                                  UniversalParryWindowSeconds, false);
	}

	if (bTapParryOnly)
	{
		World->GetTimerManager().SetTimer(TapEndTimerHandle, this, &UGA_BlockParry::EndTapParry,
		                                  TapParryHoldDurationSeconds, false);
	}
	else
	{
		// §2.1: 60 ms block activation delay into sustained State.Blocking stance
		World->GetTimerManager().SetTimer(BlockStartupTimerHandle, this, &UGA_BlockParry::EnterBlockStance,
		                                  BlockActivationDelaySeconds, false);
	}
}

float UGA_BlockParry::GetParryWindowProgress() const
{
	if (!bParryWindowTagApplied)
	{
		return 0.0f;
	}
	if (const UWorld* World = GetWorld())
	{
		const float Elapsed = static_cast<float>(World->GetTimeSeconds() - LastParryWindowStartWorldTime);
		return FMath::Clamp(Elapsed / UniversalParryWindowSeconds, 0.0f, 1.0f);
	}
	return 0.0f;
}

void UGA_BlockParry::EnterBlockStance()
{
	if (!IsActive() || bTapParryOnly)
	{
		return;
	}

	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		if (!ASC->HasMatchingGameplayTag(CornucopiaTags::State_Blocking))
		{
			ASC->AddLooseGameplayTag(CornucopiaTags::State_Blocking);
		}
		bBlockingTagApplied = true;
	}

	if (ATributeCharacter* Tribute = Cast<ATributeCharacter>(GetAvatarActorFromActorInfo()))
	{
		Tribute->RefreshMovementRotationPolicy();
	}
}

void UGA_BlockParry::CloseParryWindow()
{
	if (!bParryWindowTagApplied)
	{
		return;
	}
	bParryWindowTagApplied = false;

	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		if (ASC->HasMatchingGameplayTag(CornucopiaTags::State_ParryWindow))
		{
			ASC->RemoveLooseGameplayTag(CornucopiaTags::State_ParryWindow);
		}
	}
}

void UGA_BlockParry::EndTapParry()
{
	if (IsActive())
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, false, false);
	}
}

void UGA_BlockParry::ReleaseBlockInput()
{
	if (IsActive() && !bTapParryOnly)
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, false, false);
	}
}

void UGA_BlockParry::InputReleased(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
                                   const FGameplayAbilityActivationInfo ActivationInfo)
{
	Super::InputReleased(Handle, ActorInfo, ActivationInfo);
	ReleaseBlockInput();
}

void UGA_BlockParry::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
                                const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility,
                                bool bWasCancelled)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(BlockStartupTimerHandle);
		World->GetTimerManager().ClearTimer(ParryWindowTimerHandle);
		World->GetTimerManager().ClearTimer(TapEndTimerHandle);
	}

	if (UAbilitySystemComponent* ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr)
	{
		if (bParryWindowTagApplied && ASC->HasMatchingGameplayTag(CornucopiaTags::State_ParryWindow))
		{
			ASC->RemoveLooseGameplayTag(CornucopiaTags::State_ParryWindow);
		}
		if (bBlockingTagApplied && ASC->HasMatchingGameplayTag(CornucopiaTags::State_Blocking))
		{
			ASC->RemoveLooseGameplayTag(CornucopiaTags::State_Blocking);
		}
	}

	bParryWindowTagApplied = false;
	bBlockingTagApplied = false;

	if (ATributeCharacter* Tribute = ActorInfo ? Cast<ATributeCharacter>(ActorInfo->AvatarActor.Get()) : nullptr)
	{
		Tribute->SetActiveBlockParryAbility(nullptr);
		Tribute->RefreshMovementRotationPolicy();
	}

	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
