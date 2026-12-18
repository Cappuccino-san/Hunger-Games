#include "GAS/Abilities/GA_RangedBow.h"
#include "AI/TributeAIController.h"
#include "Arena/LootPickupActor.h"
#include "Audio/CornucopiaAudioSubsystem.h"
#include "Camera/CameraComponent.h"
#include "Character/BallisticProjectile.h"
#include "Character/TributeCharacter.h"
#include "Character/InventoryComponent.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaModule.h"
#include "Engine/World.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GAS/TributeAttributeSet.h"

UGA_RangedBow::UGA_RangedBow()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;

	FGameplayTagContainer AssetTags;
	AssetTags.AddTag(CornucopiaTags::Ability_Combat_RangedBow);
	SetAssetTags(AssetTags);

	ActivationOwnedTags.AddTag(CornucopiaTags::State_BowDrawing);

	ActivationBlockedTags.AddTag(CornucopiaTags::State_Dead);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_PodiumLocked);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_ParryStaggered);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_Dodging);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_Attacking);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_BowDrawing);
	ActivationBlockedTags.AddTag(CornucopiaTags::State_Exhausted);

	CancelAbilitiesWithTag.AddTag(CornucopiaTags::Ability_Combat_BlockParry);
}

bool UGA_RangedBow::CanActivateAbility(const FGameplayAbilitySpecHandle Handle,
                                       const FGameplayAbilityActorInfo* ActorInfo,
                                       const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags,
                                       FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags))
	{
		return false;
	}

	const ATributeCharacter* Tribute = ActorInfo ? Cast<ATributeCharacter>(ActorInfo->AvatarActor.Get()) : nullptr;
	if (!Tribute || Tribute->IsDead() || Tribute->IsPodiumLocked() || !Tribute->IsRangedWeaponEquipped())
	{
		return false;
	}

	const FName AmmoId = Tribute->GetRequiredAmmoId();
	if (!AmmoId.IsNone() && Tribute->GetAmmoCount(AmmoId) <= 0)
	{
		return false;
	}

	const UTributeAttributeSet* Attrs = Tribute->GetTributeAttributeSet();
	return Attrs && Attrs->GetStamina() > 2.0f;
}

void UGA_RangedBow::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
                                    const FGameplayAbilityActivationInfo ActivationInfo,
                                    const FGameplayEventData* /*TriggerEventData*/)
{
	ATributeCharacter* Tribute = ActorInfo ? Cast<ATributeCharacter>(ActorInfo->AvatarActor.Get()) : nullptr;
	const UTributeAttributeSet* Attrs = Tribute ? Tribute->GetTributeAttributeSet() : nullptr;
	if (!Tribute || !Attrs || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
		return;
	}

	ActiveWeaponId = Tribute->GetEquippedWeaponId();
	ActiveWeaponRow = Tribute->GetEquippedWeaponRow();
	ActiveArchetype = Tribute->GetEquippedWeaponArchetype();
	ActiveAnimWeaponGroup = Tribute->ResolveAnimWeaponGroup();
	RequiredAmmoId = ATributeCharacter::GetRequiredAmmoIdForRow(ActiveWeaponRow);
	ActiveProfile = ResolveRangedProfile(ActiveWeaponId, ActiveArchetype);

	const float BaseFullDraw = ActiveProfile.FullDrawSeconds;
	// §2.2 Hypothermia penalty (< 35.0 C): -20% bow/sling draw speed
	EffectiveFullDrawSeconds = Attrs->IsHypothermic() ? (BaseFullDraw / HypothermiaDrawSpeedFactor) : BaseFullDraw;

	DrawElapsedSeconds = 0.0f;
	FullDrawHoldSeconds = 0.0f;
	CurrentDrawAlpha = 0.0f;
	PendingStaminaDrainAccumulator = 0.0f;
	bShotReleased = false;
	CachedTrajectoryPreview.Reset();

	Tribute->SetActiveBowAbility(this);
	Tribute->SetCameraMode(ETributeCameraMode::BowADS);
	Tribute->RefreshMovementRotationPolicy();
	Tribute->PlayWeaponDrawMontage(ActiveArchetype, /*bRelease=*/false);
}

void UGA_RangedBow::TickBowDraw(float DeltaSeconds)
{
	if (!IsActive() || bShotReleased)
	{
		return;
	}

	ATributeCharacter* Tribute = Cast<ATributeCharacter>(GetAvatarActorFromActorInfo());
	UTributeAbilitySystemComponent* ASC = Tribute ? Tribute->GetTributeAbilitySystemComponent() : nullptr;
	const UTributeAttributeSet* Attrs = Tribute ? Tribute->GetTributeAttributeSet() : nullptr;
	if (!Tribute || !ASC || !Attrs || Tribute->IsDead())
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, false, true);
		return;
	}

	DrawElapsedSeconds += DeltaSeconds;
	const float RawDrawAlpha = FMath::Clamp((DrawElapsedSeconds - MinDrawTimeSeconds) /
	                                            FMath::Max(0.05f, EffectiveFullDrawSeconds - MinDrawTimeSeconds),
	                                        0.0f, 1.0f);
	CurrentDrawAlpha = FMath::InterpEaseOut(0.0f, 1.0f, RawDrawAlpha, 1.45f);

	if (DrawElapsedSeconds >= EffectiveFullDrawSeconds)
	{
		FullDrawHoldSeconds += DeltaSeconds;
	}

	// §2.1 / [M2.02] Bow draw stamina drain scaled by BowDrawStaminaCost [0.85, 1.15] (TOK_MockingjayPin)
	const float BaseDrainPerSec =
	    (ActiveWeaponRow.StaminaCost > 0.0f)
	        ? ActiveWeaponRow.StaminaCost
	        : ((ActiveAnimWeaponGroup == ECornucopiaAnimWeaponGroup::Sling) ? SlingBaseStaminaDrainPerSec
	                                                                        : BowBaseStaminaDrainPerSec);
	const float TokenBowScale = FMath::Clamp(Attrs->GetBowDrawStaminaCost(), UTributeAttributeSet::MinTokenScalar,
	                                         UTributeAttributeSet::MaxTokenScalar);
	// Ramp drain from 50% while pulling back to 100% while holding full draw (9.0/s for RecurveBow)
	const float TensionFactor = (DrawElapsedSeconds >= EffectiveFullDrawSeconds) ? 1.0f : 0.65f;
	PendingStaminaDrainAccumulator += BaseDrainPerSec * TokenBowScale * TensionFactor * DeltaSeconds;

	if (PendingStaminaDrainAccumulator >= 0.5f)
	{
		const float DrainNow = PendingStaminaDrainAccumulator;
		PendingStaminaDrainAccumulator = 0.0f;
		ASC->ApplyInstantVitalDelta(0.0f, -DrainNow, 0.0f, 0.0f, 0.0f, 0.0f);
	}

	// Compute deterministic shipping-safe ballistic trajectory preview (rendered via Slate HUD in all builds)
	FVector LaunchOrigin = FVector::ZeroVector;
	const FVector LaunchVel = ComputeLaunchOriginAndVelocity(Tribute, CurrentDrawAlpha, LaunchOrigin);
	CachedTrajectoryPreview = ACornucopiaProjectile::ComputeTrajectoryPreviewPoints(
	    LaunchOrigin, LaunchVel, ActiveProfile.GravityScale, 0.055f, 24);

	// Auto-release (or cancel) if stamina is exhausted while holding draw
	if (Attrs->GetStamina() <= KINDA_SMALL_NUMBER || ASC->HasMatchingGameplayTag(CornucopiaTags::State_Exhausted))
	{
		ReleaseShot();
	}
}

UGA_RangedBow::FRangedWeaponProfile UGA_RangedBow::ResolveRangedProfile(FName WeaponId,
                                                                        ECornucopiaWeaponArchetype Archetype)
{
	FRangedWeaponProfile Profile;
	if (WeaponId == FName(TEXT("WPN_Blowgun")))
	{
		// Stealth: near-silent breath puff, fast flat dart, short wind-up.
		Profile.FullDrawSeconds = 0.45f;
		Profile.MinSpeedCmPerSec = 5200.0f;
		Profile.FullSpeedCmPerSec = 6800.0f;
		Profile.GravityScale = 0.12f;
		Profile.NoiseRadiusCm = 150.0f;
		Profile.NoiseLoudness = 0.15f;
		Profile.bRecoverable = false;
		Profile.bPlayLoudReleaseAudio = false;
	}
	else if (WeaponId == FName(TEXT("WPN_Slingshot")))
	{
		// Hardwood forked slingshot: faster charge + higher velocity than the braided WPN_ImprovisedSling.
		Profile.FullDrawSeconds = 0.55f;
		Profile.MinSpeedCmPerSec = 2200.0f;
		Profile.FullSpeedCmPerSec = 4200.0f;
		Profile.bRecoverable = false;
	}
	else if (Archetype == ECornucopiaWeaponArchetype::ImprovisedSling)
	{
		Profile.FullDrawSeconds = SlingFullDrawTimeSeconds;
		Profile.MinSpeedCmPerSec = SlingMinSpeedCmPerSec;
		Profile.FullSpeedCmPerSec = SlingFullSpeedCmPerSec;
		Profile.bRecoverable = false;
	}
	return Profile;
}

FVector UGA_RangedBow::ComputeLaunchOriginAndVelocityForTribute(const ATributeCharacter* Tribute,
                                                                ECornucopiaWeaponArchetype Archetype, float DrawAlpha,
                                                                FVector& OutLaunchOrigin, FName WeaponId)
{
	if (!Tribute)
	{
		OutLaunchOrigin = FVector::ZeroVector;
		return FVector::ForwardVector * BowMinSpeedCmPerSec;
	}

	const FRangedWeaponProfile Profile = ResolveRangedProfile(WeaponId, Archetype);
	const float MinSpeed = Profile.MinSpeedCmPerSec;
	const float FullSpeed = Profile.FullSpeedCmPerSec;
	const float LaunchSpeed = FMath::Lerp(MinSpeed, FullSpeed, FMath::Clamp(DrawAlpha, 0.0f, 1.0f));

	const FRotator AimRot = Tribute->GetBaseAimRotation();
	const FVector AimForward = AimRot.Vector();
	const FVector AimRight = FRotationMatrix(AimRot).GetUnitAxis(EAxis::Y);

	OutLaunchOrigin = Tribute->GetActorLocation() + FVector(0.0f, 0.0f, 54.0f) + AimForward * 38.0f + AimRight * 12.0f;

	// Converge projectile cleanly onto the 3P OTS camera center crosshair hit point for human players;
	// AI tributes aim directly via GetBaseAimRotation() (Controller ControlRotation / FocalPoint).
	FVector AimDirection = AimForward;
	if (Tribute->IsPlayerControlled())
	{
		if (const UCameraComponent* Cam = Tribute->GetFollowCamera())
		{
			const FVector CamStart = Cam->GetComponentLocation();
			const FVector CamForward = Cam->GetForwardVector();
			const FVector CamEnd = CamStart + CamForward * 15000.0f;

			FCollisionQueryParams Params(SCENE_QUERY_STAT(CornucopiaBowCrosshair), false, Tribute);
			FCollisionObjectQueryParams ObjParams;
			ObjParams.AddObjectTypesToQuery(ECC_Pawn);
			ObjParams.AddObjectTypesToQuery(ECC_PhysicsBody);
			ObjParams.AddObjectTypesToQuery(ECC_WorldStatic);
			ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);

			FVector TargetPoint = CamEnd;
			if (const UWorld* World = Tribute->GetWorld())
			{
				TArray<FHitResult> CamHits;
				if (World->LineTraceMultiByObjectType(CamHits, CamStart, CamEnd, ObjParams, Params))
				{
					CamHits.Sort([](const FHitResult& A, const FHitResult& B) { return A.Distance < B.Distance; });
					for (const FHitResult& CamHit : CamHits)
					{
						const AActor* HitActor = CamHit.GetActor();
						if (!HitActor || HitActor == Tribute || Cast<ALootPickupActor>(HitActor) != nullptr ||
						    Cast<ACornucopiaProjectile>(HitActor) != nullptr)
						{
							continue;
						}
						// Require target point to be genuinely in front of the muzzle plane (avoids backward
						// convergence)
						const float ForwardDistFromMuzzle =
						    static_cast<float>(FVector::DotProduct(CamHit.ImpactPoint - OutLaunchOrigin, CamForward));
						if (ForwardDistFromMuzzle > 40.0f)
						{
							TargetPoint = CamHit.ImpactPoint;
							break;
						}
					}
				}
			}
			AimDirection = (TargetPoint - OutLaunchOrigin).GetSafeNormal();
		}
	}

	return AimDirection * LaunchSpeed;
}

FVector UGA_RangedBow::ComputeLaunchOriginAndVelocity(const ATributeCharacter* Tribute, float DrawAlpha,
                                                      FVector& OutLaunchOrigin) const
{
	return ComputeLaunchOriginAndVelocityForTribute(Tribute, ActiveArchetype, DrawAlpha, OutLaunchOrigin,
	                                                ActiveWeaponId);
}

void UGA_RangedBow::FireBallisticProjectile(ATributeCharacter* Tribute)
{
	UWorld* World = GetWorld();
	if (!World || !Tribute)
	{
		return;
	}

	if (!RequiredAmmoId.IsNone() && !Tribute->ConsumeAmmo(RequiredAmmoId, 1))
	{
		return;
	}

	FVector LaunchOrigin = FVector::ZeroVector;
	const FVector LaunchVelocity = ComputeLaunchOriginAndVelocity(Tribute, CurrentDrawAlpha, LaunchOrigin);

	const bool bIsBlowgun = (ActiveWeaponId == FName(TEXT("WPN_Blowgun")));
	const float EffectiveMinDrawScale = bIsBlowgun ? 0.85f : MinDrawDamageScale;
	const float DamageScale = FMath::Lerp(EffectiveMinDrawScale, 1.0f, CurrentDrawAlpha);
	const bool bIsBow = (ActiveArchetype == ECornucopiaWeaponArchetype::RecurveBow);

	FCornucopiaProjectileLaunchParams Params;
	Params.SourceItemId = RequiredAmmoId.IsNone() ? ActiveWeaponId : RequiredAmmoId;
	Params.WeaponArchetype = ActiveArchetype;
	Params.DamageTag = bIsBow ? CornucopiaTags::Damage_Ballistic_Arrow : CornucopiaTags::Damage_Ballistic_Thrown;
	Params.LaunchVelocity = LaunchVelocity;
	Params.GravityScale = ActiveProfile.GravityScale;
	Params.BaseDamage = ActiveWeaponRow.BaseDamage * DamageScale;
	Params.PoiseDamage = ActiveWeaponRow.PoiseDamage * DamageScale;
	Params.BleedApplyRate = ActiveWeaponRow.BleedApplyRate * DamageScale;
	Params.bRecoverable = bIsBow && ActiveProfile.bRecoverable; // Arrows recoverable; stones/darts are not

	// Poison darts (AMMO_PoisonDart) apply GAS Toxicity buildup on hit; MED_AntidoteVial is the counterplay.
	if (!RequiredAmmoId.IsNone())
	{
		FName CanonicalAmmoId;
		FItemDataRow AmmoRow;
		if (UInventoryComponent::ResolveItemRow(RequiredAmmoId, CanonicalAmmoId, AmmoRow) &&
		    AmmoRow.Category == FName(TEXT("Ammo")) && AmmoRow.ToxicityDelta > 0.0f)
		{
			Params.ToxicityApply = AmmoRow.ToxicityDelta;
		}
	}
	Params.InstigatorActor = Tribute;
	Params.DamageCauserActor = Tribute;

	const FTransform SpawnXform(LaunchVelocity.Rotation(), LaunchOrigin);
	ACornucopiaProjectile* Proj =
	    World->SpawnActorDeferred<ACornucopiaProjectile>(ACornucopiaProjectile::StaticClass(), SpawnXform, Tribute,
	                                                     Tribute, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Proj)
	{
		Proj->InitializeProjectile(Params);
		Proj->FinishSpawning(SpawnXform);
	}

	Tribute->PlayWeaponDrawMontage(ActiveArchetype, /*bRelease=*/true);
	Tribute->NotifyBowShotReleased();

	float ReleaseRecoil = 0.55f;
	switch (ActiveAnimWeaponGroup)
	{
	case ECornucopiaAnimWeaponGroup::Blowgun:
		ReleaseRecoil = 0.22f;
		break;
	case ECornucopiaAnimWeaponGroup::Slingshot:
		ReleaseRecoil = 0.38f;
		break;
	case ECornucopiaAnimWeaponGroup::Sling:
		ReleaseRecoil = 0.48f;
		break;
	case ECornucopiaAnimWeaponGroup::RecurveBow:
	default:
		ReleaseRecoil = 0.55f;
		break;
	}
	Tribute->NotifyCombatRecoil(ReleaseRecoil);
	if (ActiveProfile.bPlayLoudReleaseAudio)
	{
		if (UCornucopiaAudioSubsystem* AudioSub = World->GetSubsystem<UCornucopiaAudioSubsystem>())
		{
			AudioSub->PlayBowRelease(LaunchOrigin, Tribute, ActiveArchetype);
		}
	}
	// UAISense_Hearing report (stealth blowgun emits a tiny radius / loudness)
	ATributeAIController::ReportTributeNoiseEvent(
	    Tribute, ActiveWeaponId == FName(TEXT("WPN_Blowgun")) ? FName(TEXT("BlowgunShot")) : FName(TEXT("BowShot")),
	    ActiveProfile.NoiseRadiusCm, ActiveProfile.NoiseLoudness);
	if (UTributeAbilitySystemComponent* ASC = Tribute->GetTributeAbilitySystemComponent())
	{
		ASC->NotifyCombatEngagement();
	}

	const FString Summary = FString::Printf(
	    TEXT("LOOSED %s | Draw=%.0f%% | Speed=%.0f cm/s | BaseDmg=%.1f | AmmoLeft=%d"), *ActiveWeaponId.ToString(),
	    CurrentDrawAlpha * 100.0f, LaunchVelocity.Size(), Params.BaseDamage, Tribute->GetAmmoCount(RequiredAmmoId));
	Tribute->SetLastCombatEventSummary(Summary);
	UE_LOG(LogCornucopia, Log, TEXT("GA_RangedBow: %s"), *Summary);
}

void UGA_RangedBow::ReleaseShot()
{
	if (!IsActive() || bShotReleased)
	{
		return;
	}
	bShotReleased = true;

	ATributeCharacter* Tribute = Cast<ATributeCharacter>(GetAvatarActorFromActorInfo());
	// If already aiming with RMB, even a quick LMB click fires; holding LMB charges full power.
	if (Tribute && (DrawElapsedSeconds >= MinDrawTimeSeconds || Tribute->IsAiming()))
	{
		FireBallisticProjectile(Tribute);
	}

	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, false, false);
}

void UGA_RangedBow::InputReleased(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
                                  const FGameplayAbilityActivationInfo ActivationInfo)
{
	Super::InputReleased(Handle, ActorInfo, ActivationInfo);
	ReleaseShot();
}

ERangedAnimState UGA_RangedBow::GetRangedAnimState() const
{
	if (bShotReleased)
	{
		return ERangedAnimState::ReleaseSnap;
	}
	if (!IsActive())
	{
		return ERangedAnimState::Idle;
	}
	if (DrawElapsedSeconds >= EffectiveFullDrawSeconds || CurrentDrawAlpha >= 0.98f)
	{
		return ERangedAnimState::HoldOrAim;
	}
	return ERangedAnimState::DrawOrRaise;
}

void UGA_RangedBow::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
                               const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility,
                               bool bWasCancelled)
{
	if (ATributeCharacter* Tribute = ActorInfo ? Cast<ATributeCharacter>(ActorInfo->AvatarActor.Get()) : nullptr)
	{
		Tribute->SetActiveBowAbility(nullptr);
		// Restore Combat/Explore camera when draw ends, unless RMB ADS is still held.
		Tribute->RestoreCameraAfterRangedDraw();
		Tribute->RefreshMovementRotationPolicy();
	}

	CachedTrajectoryPreview.Reset();
	CurrentDrawAlpha = 0.0f;
	DrawElapsedSeconds = 0.0f;
	FullDrawHoldSeconds = 0.0f;
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
