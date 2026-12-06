#include "GAS/Abilities/GA_ThrowWeapon.h"
#include "Camera/CameraComponent.h"
#include "Character/BallisticProjectile.h"
#include "Character/TributeCharacter.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaModule.h"
#include "Engine/World.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GAS/TributeAttributeSet.h"
#include "TimerManager.h"

UGA_ThrowWeapon::UGA_ThrowWeapon()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;

	FGameplayTagContainer AssetTags;
	AssetTags.AddTag(CornucopiaTags::Ability_Combat_ThrowWeapon);
	SetAssetTags(AssetTags);

	ActivationOwnedTags.AddTag(CornucopiaTags::State_Attacking);

	ActivationBlockedTags.AddTag(CornucopiaTags::State_Dead);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_PodiumLocked);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_ParryStaggered);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_Attacking);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_Dodging);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_BowDrawing);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_Exhausted);

	CancelAbilitiesWithTag.AddTag(CornucopiaTags::Ability_Combat_BlockParry);
}

bool UGA_ThrowWeapon::CanActivateAbility(const FGameplayAbilitySpecHandle Handle,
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
	if (!Tribute || Tribute->IsDead() || Tribute->IsPodiumLocked())
	{
		return false;
	}

	const FItemDataRow& WpnRow = Tribute->GetEquippedWeaponRow();
	const bool bHasThrowableWeapon = !Tribute->GetEquippedWeaponId().IsNone() && WpnRow.bThrowable;
	const bool bHasSlingStone = Tribute->GetAmmoCount(FName(TEXT("AMMO_SlingStone"))) > 0;
	if (!bHasThrowableWeapon && !bHasSlingStone)
	{
		return false;
	}

	const UTributeAttributeSet* Attrs = Tribute->GetTributeAttributeSet();
	return Attrs && Attrs->GetStamina() >= 8.0f;
}

void UGA_ThrowWeapon::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
                                      const FGameplayAbilityActorInfo* ActorInfo,
                                      const FGameplayAbilityActivationInfo ActivationInfo,
                                      const FGameplayEventData* /*TriggerEventData*/)
{
	ATributeCharacter* Tribute = ActorInfo ? Cast<ATributeCharacter>(ActorInfo->AvatarActor.Get()) : nullptr;
	UTributeAbilitySystemComponent* ASC = Tribute ? Tribute->GetTributeAbilitySystemComponent() : nullptr;
	UWorld* World = GetWorld();
	if (!Tribute || !ASC || !World)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
		return;
	}

	const FItemDataRow& WpnRow = Tribute->GetEquippedWeaponRow();
	if (!Tribute->GetEquippedWeaponId().IsNone() && WpnRow.bThrowable)
	{
		bThrowingAmmoStone = false;
		ThrownItemId = Tribute->GetEquippedWeaponId();
		ThrownItemRow = WpnRow;
		ThrownArchetype = Tribute->GetEquippedWeaponArchetype();
	}
	else if (Tribute->GetAmmoCount(FName(TEXT("AMMO_SlingStone"))) > 0)
	{
		bThrowingAmmoStone = true;
		ThrownItemId = FName(TEXT("AMMO_SlingStone"));
		FName ResolvedId;
		ATributeCharacter::ResolveItemDataRow(FName(TEXT("WPN_ImprovisedSling")), ResolvedId, ThrownItemRow);
		ThrownArchetype = ECornucopiaWeaponArchetype::ImprovisedSling;
	}
	else
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
		return;
	}

	const float ThrowStamina = FMath::Max(8.0f, ThrownItemRow.StaminaCost);
	if (!ASC->ConsumeStamina(ThrowStamina) || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
		return;
	}

	bProjectileSpawned = false;
	Tribute->NotifyThrowWeaponStarted(ThrowWindupSeconds, ThrowRecoverySeconds);
	Tribute->PlayWeaponThrowMontage(ThrownArchetype);
	ASC->NotifyCombatEngagement();

	World->GetTimerManager().SetTimer(ThrowTimerHandle, this, &UGA_ThrowWeapon::ReleaseThrownProjectile,
	                                  ThrowWindupSeconds, false);
}

void UGA_ThrowWeapon::ReleaseThrownProjectile()
{
	ATributeCharacter* Tribute = Cast<ATributeCharacter>(GetAvatarActorFromActorInfo());
	UWorld* World = GetWorld();
	if (!Tribute || !World || Tribute->IsDead() || !IsActive() || bProjectileSpawned)
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, false, true);
		return;
	}
	bProjectileSpawned = true;

	// §2.1 Thrown speeds: Spear 3400 cm/s, Knife 4200 cm/s, Rock 3000 cm/s
	float LaunchSpeed = RockThrowSpeedCmPerSec;
	float DamageMult = 1.0f;
	bool bRecoverable = false;

	if (bThrowingAmmoStone)
	{
		if (!Tribute->ConsumeAmmo(FName(TEXT("AMMO_SlingStone")), 1))
		{
			EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, false, true);
			return;
		}
		LaunchSpeed = RockThrowSpeedCmPerSec;
		bRecoverable = false;
	}
	else
	{
		if (ThrownArchetype == ECornucopiaWeaponArchetype::Spear)
		{
			LaunchSpeed = SpearThrowSpeedCmPerSec;
			DamageMult = ThrownSpearDamageMultiplier;
		}
		else if (ThrownArchetype == ECornucopiaWeaponArchetype::CombatKnife)
		{
			LaunchSpeed = KnifeThrowSpeedCmPerSec;
			DamageMult = ThrownKnifeDamageMultiplier;
		}
		bRecoverable = ThrownItemRow.bRecoverable;
		// Remove thrown Spear / Knife from hand until recovered where it lands/sticks
		Tribute->UnequipWeapon();
	}

	const FRotator AimRot = Tribute->GetBaseAimRotation();
	const FVector AimForward = AimRot.Vector();
	const FVector AimRight = FRotationMatrix(AimRot).GetUnitAxis(EAxis::Y);
	const FVector LaunchOrigin =
	    Tribute->GetActorLocation() + FVector(0.0f, 0.0f, 56.0f) + AimForward * 46.0f + AimRight * 18.0f;

	FVector LaunchDir = AimForward;
	if (const UCameraComponent* Cam = Tribute->GetFollowCamera())
	{
		const FVector CamStart = Cam->GetComponentLocation();
		const FVector CamEnd = CamStart + Cam->GetForwardVector() * 12000.0f;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(CornucopiaThrowCrosshair), false, Tribute);
		FHitResult CamHit;
		FVector TargetPoint = CamEnd;
		if (World->LineTraceSingleByChannel(CamHit, CamStart, CamEnd, ECC_Visibility, Params) &&
		    CamHit.Distance > 140.0f)
		{
			TargetPoint = CamHit.ImpactPoint;
		}
		LaunchDir = (TargetPoint - LaunchOrigin).GetSafeNormal();
	}

	FCornucopiaProjectileLaunchParams Params;
	Params.SourceItemId = ThrownItemId;
	Params.WeaponArchetype = ThrownArchetype;
	Params.DamageTag = CornucopiaTags::Damage_Ballistic_Thrown;
	Params.LaunchVelocity = LaunchDir * LaunchSpeed;
	Params.GravityScale = 1.0f;
	Params.BaseDamage = ThrownItemRow.BaseDamage * DamageMult;
	Params.PoiseDamage = ThrownItemRow.PoiseDamage * DamageMult;
	Params.BleedApplyRate = ThrownItemRow.BleedApplyRate;
	Params.bRecoverable = bRecoverable;
	Params.InstigatorActor = Tribute;
	Params.DamageCauserActor = Tribute;

	const FTransform SpawnXform(Params.LaunchVelocity.Rotation(), LaunchOrigin);
	ACornucopiaProjectile* Proj =
	    World->SpawnActorDeferred<ACornucopiaProjectile>(ACornucopiaProjectile::StaticClass(), SpawnXform, Tribute,
	                                                     Tribute, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Proj)
	{
		Proj->InitializeProjectile(Params);
		Proj->FinishSpawning(SpawnXform);
	}

	const FString Summary =
	    FString::Printf(TEXT("THREW %s | Speed=%.0f cm/s | BaseDmg=%.1f | Recoverable=%s"), *ThrownItemId.ToString(),
	                    LaunchSpeed, Params.BaseDamage, bRecoverable ? TEXT("YES") : TEXT("NO"));
	Tribute->SetLastCombatEventSummary(Summary);
	UE_LOG(LogCornucopia, Log, TEXT("GA_ThrowWeapon: %s"), *Summary);

	World->GetTimerManager().SetTimer(ThrowTimerHandle, this, &UGA_ThrowWeapon::FinishThrowRecovery,
	                                  ThrowRecoverySeconds, false);
}

void UGA_ThrowWeapon::FinishThrowRecovery()
{
	if (IsActive())
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, false, false);
	}
}

void UGA_ThrowWeapon::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
                                 const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility,
                                 bool bWasCancelled)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ThrowTimerHandle);
	}
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
