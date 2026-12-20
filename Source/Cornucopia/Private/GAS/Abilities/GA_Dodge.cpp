#include "GAS/Abilities/GA_Dodge.h"
#include "Character/TributeCharacter.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Engine/World.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GAS/TributeAttributeSet.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"

UGA_Dodge::UGA_Dodge()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;

	FGameplayTagContainer AssetTags;
	AssetTags.AddTag(CornucopiaTags::Ability_Combat_Dodge);
	SetAssetTags(AssetTags);

	ActivationBlockedTags.AddTag(CornucopiaTags::State_Dead);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_PodiumLocked);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_ParryStaggered);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_Dodging);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_Exhausted);

	CancelAbilitiesWithTag.AddTag(CornucopiaTags::Ability_Combat_BlockParry);
	CancelAbilitiesWithTag.AddTag(CornucopiaTags::Ability_Combat_RangedBow);
}

bool UGA_Dodge::CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
                                   const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags,
                                   FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags))
	{
		return false;
	}

	const ATributeCharacter* Tribute = ActorInfo ? Cast<ATributeCharacter>(ActorInfo->AvatarActor.Get()) : nullptr;
	const UWorld* World = GetWorld();
	if (!Tribute || !World || Tribute->IsDead() || Tribute->IsPodiumLocked() || Tribute->IsMantling())
	{
		return false;
	}

	if ((World->GetTimeSeconds() - LastDodgeWorldTime) < DodgeCooldownSeconds)
	{
		return false;
	}

	const UCharacterMovementComponent* MoveComp = Tribute->GetCharacterMovement();
	if (!MoveComp || MoveComp->IsFalling())
	{
		return false;
	}

	const UTributeAttributeSet* Attrs = Tribute->GetTributeAttributeSet();
	return Attrs && Attrs->GetStamina() >= DodgeStaminaCost;
}

void UGA_Dodge::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
                                const FGameplayAbilityActivationInfo ActivationInfo,
                                const FGameplayEventData* /*TriggerEventData*/)
{
	ATributeCharacter* Tribute = ActorInfo ? Cast<ATributeCharacter>(ActorInfo->AvatarActor.Get()) : nullptr;
	UTributeAbilitySystemComponent* ASC = Tribute ? Tribute->GetTributeAbilitySystemComponent() : nullptr;
	UWorld* World = GetWorld();
	if (!Tribute || !ASC || !World || !ASC->ConsumeStamina(DodgeStaminaCost) ||
	    !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
		return;
	}

	LastDodgeWorldTime = World->GetTimeSeconds();
	DodgeElapsedSeconds = 0.0f;

	// Resolve dodge vector from active movement input or back-step/forward facing
	const UCharacterMovementComponent* MoveComp = Tribute->GetCharacterMovement();
	DodgeDirection = MoveComp ? MoveComp->GetCurrentAcceleration().GetSafeNormal2D() : FVector::ZeroVector;
	if (DodgeDirection.IsNearlyZero() && MoveComp)
	{
		DodgeDirection = MoveComp->Velocity.GetSafeNormal2D();
	}
	if (DodgeDirection.IsNearlyZero())
	{
		DodgeDirection = Tribute->GetActorForwardVector().GetSafeNormal2D();
	}

	if (!ASC->HasMatchingGameplayTag(CornucopiaTags::State_Dodging))
	{
		ASC->AddLooseGameplayTag(CornucopiaTags::State_Dodging);
	}
	bIFrameTagActive = true;

	Tribute->SetActiveDodgeAbility(this);
	Tribute->PlayDodgeMontage();
	Tribute->SetLastCombatEventSummary(FString::Printf(TEXT("DODGE (%.0f ms i-frames, -%.0f STA)"),
	                                                   DodgeIFrameDurationSeconds * 1000.0f, DodgeStaminaCost));

	if (UCharacterMovementComponent* MutableMove = Tribute->GetCharacterMovement())
	{
		MutableMove->Velocity = FVector(DodgeDirection.X * DodgeSpeedCmPerSec, DodgeDirection.Y * DodgeSpeedCmPerSec,
		                                MutableMove->Velocity.Z);
	}

	World->GetTimerManager().SetTimer(IFrameTimerHandle, this, &UGA_Dodge::EndIFrames, DodgeIFrameDurationSeconds,
	                                  false);
	World->GetTimerManager().SetTimer(DodgeEndTimerHandle, this, &UGA_Dodge::FinishDodge, DodgeTotalDurationSeconds,
	                                  false);
}

void UGA_Dodge::TickDodge(float DeltaSeconds)
{
	if (!IsActive())
	{
		return;
	}

	ATributeCharacter* Tribute = Cast<ATributeCharacter>(GetAvatarActorFromActorInfo());
	UCharacterMovementComponent* MoveComp = Tribute ? Tribute->GetCharacterMovement() : nullptr;
	if (!Tribute || !MoveComp)
	{
		return;
	}

	DodgeElapsedSeconds += DeltaSeconds;
	const float Alpha = FMath::Clamp(DodgeElapsedSeconds / DodgeTotalDurationSeconds, 0.0f, 1.0f);
	const float CurrentSpeed = FMath::Lerp(DodgeSpeedCmPerSec, ATributeCharacter::WalkSpeedCmPerSec, Alpha * Alpha);
	MoveComp->Velocity =
	    FVector(DodgeDirection.X * CurrentSpeed, DodgeDirection.Y * CurrentSpeed, MoveComp->Velocity.Z);
}

void UGA_Dodge::EndIFrames()
{
	if (!bIFrameTagActive)
	{
		return;
	}
	bIFrameTagActive = false;

	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		if (ASC->HasMatchingGameplayTag(CornucopiaTags::State_Dodging))
		{
			ASC->RemoveLooseGameplayTag(CornucopiaTags::State_Dodging);
		}
	}
}

void UGA_Dodge::FinishDodge()
{
	if (IsActive())
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, false, false);
	}
}

void UGA_Dodge::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
                           const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility,
                           bool bWasCancelled)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(IFrameTimerHandle);
		World->GetTimerManager().ClearTimer(DodgeEndTimerHandle);
	}

	EndIFrames();

	if (ATributeCharacter* Tribute = ActorInfo ? Cast<ATributeCharacter>(ActorInfo->AvatarActor.Get()) : nullptr)
	{
		Tribute->SetActiveDodgeAbility(nullptr);
	}

	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
