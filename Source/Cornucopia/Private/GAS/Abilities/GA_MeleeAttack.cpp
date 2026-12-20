#include "GAS/Abilities/GA_MeleeAttack.h"
#include "AI/TributeAIController.h"
#include "AI/TributeTrustSubsystem.h"
#include "AbilitySystemInterface.h"
#include "Audio/CornucopiaAudioSubsystem.h"
#include "Character/TributeCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaModule.h"
#include "Engine/World.h"
#include "GAS/Effects/ExecCalc_CombatDamage.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GAS/TributeAttributeSet.h"
#include "TimerManager.h"

UGA_MeleeAttack::UGA_MeleeAttack()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;

	FGameplayTagContainer AssetTags;
	AssetTags.AddTag(CornucopiaTags::Ability_Combat_MeleeLight);
	AssetTags.AddTag(CornucopiaTags::Ability_Combat_MeleeHeavy);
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

bool UGA_MeleeAttack::CanActivateAbility(const FGameplayAbilitySpecHandle Handle,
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

	const UTributeAttributeSet* Attrs = Tribute->GetTributeAttributeSet();
	if (!Attrs || Attrs->GetStamina() <= KINDA_SMALL_NUMBER)
	{
		return false;
	}

	return true;
}

float UGA_MeleeAttack::ResolveWeaponTempoScale(FName WeaponId, ECornucopiaWeaponArchetype Archetype) const
{
	if (WeaponId == FName(TEXT("WPN_CombatKnife")))
	{
		return 0.82f;
	}
	if (WeaponId == FName(TEXT("WPN_Sickle")))
	{
		return 0.86f;
	}
	if (WeaponId == FName(TEXT("WPN_ArenaSword")))
	{
		return 0.90f;
	}
	if (WeaponId == FName(TEXT("WPN_Machete")))
	{
		return 1.04f;
	}
	if (WeaponId == FName(TEXT("WPN_Trident")))
	{
		return 1.08f;
	}
	if (WeaponId == FName(TEXT("WPN_BattleAxe")))
	{
		return 1.18f;
	}
	if (WeaponId == FName(TEXT("WPN_SpikedMace")))
	{
		return 1.22f;
	}
	return ResolveArchetypeTempoScale(Archetype);
}

float UGA_MeleeAttack::ResolveArchetypeTempoScale(ECornucopiaWeaponArchetype Archetype) const
{
	switch (Archetype)
	{
	case ECornucopiaWeaponArchetype::CombatKnife:
		return 0.85f;
	case ECornucopiaWeaponArchetype::Spear:
		return 1.05f;
	case ECornucopiaWeaponArchetype::Hatchet:
		return 1.00f;
	case ECornucopiaWeaponArchetype::Unarmed:
	default:
		return 0.90f;
	}
}

EMeleeSwingDirection UGA_MeleeAttack::ChooseSwingDirection(const ATributeCharacter* Tribute,
                                                           ECornucopiaWeaponArchetype Archetype, bool bHeavy) const
{
	if (Archetype == ECornucopiaWeaponArchetype::Spear)
	{
		return EMeleeSwingDirection::Thrust;
	}
	if (bHeavy)
	{
		return EMeleeSwingDirection::Overhead;
	}

	ATributeCharacter* MutableTribute = const_cast<ATributeCharacter*>(Tribute);
	const int32 ComboIdx = MutableTribute ? MutableTribute->AdvanceMeleeComboIndex() : 0;
	// Natural right-handed forehand RightToLeft on first combo hit (ComboIdx == 0), alternating to LeftToRight.
	return (ComboIdx % 2 == 0) ? EMeleeSwingDirection::RightToLeft : EMeleeSwingDirection::LeftToRight;
}

void UGA_MeleeAttack::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
                                      const FGameplayAbilityActorInfo* ActorInfo,
                                      const FGameplayAbilityActivationInfo ActivationInfo,
                                      const FGameplayEventData* TriggerEventData)
{
	ATributeCharacter* Tribute = ActorInfo ? Cast<ATributeCharacter>(ActorInfo->AvatarActor.Get()) : nullptr;
	UTributeAbilitySystemComponent* ASC = Tribute ? Tribute->GetTributeAbilitySystemComponent() : nullptr;
	const UTributeAttributeSet* Attrs = Tribute ? Tribute->GetTributeAttributeSet() : nullptr;
	if (!Tribute || !ASC || !Attrs)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
		return;
	}

	bIsHeavySwing = Tribute->ConsumePendingHeavyAttackFlag();
	if (TriggerEventData && TriggerEventData->EventTag == CornucopiaTags::Damage_Melee_Heavy)
	{
		bIsHeavySwing = true;
	}

	// §2.2: Stamina < 15 cannot Heavy Attack
	if (bIsHeavySwing && Attrs->GetStamina() < UTributeAttributeSet::MinSprintStaminaThreshold)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
		return;
	}

	ActiveWeaponId = Tribute->GetEquippedWeaponId();
	ActiveWeaponRow = Tribute->GetEquippedWeaponRow();
	ActiveArchetype = Tribute->GetEquippedWeaponArchetype();

	// Fallback stats for Unarmed or ranged weapon quick-bash
	if (ActiveWeaponRow.BaseDamage <= 0.0f || ActiveArchetype == ECornucopiaWeaponArchetype::RecurveBow ||
	    ActiveArchetype == ECornucopiaWeaponArchetype::ImprovisedSling)
	{
		ActiveWeaponRow.BaseDamage = 10.0f;
		ActiveWeaponRow.PoiseDamage = 12.0f;
		ActiveWeaponRow.BleedApplyRate = 0.0f;
		ActiveWeaponRow.StaminaCost = 9.0f;
		ActiveWeaponRow.RangeMeters = 1.45f;
	}

	const float StaminaCost = ActiveWeaponRow.StaminaCost * (bIsHeavySwing ? HeavyStaminaCostMultiplier : 1.0f);
	if (bIsHeavySwing)
	{
		if (!ASC->ConsumeStamina(StaminaCost))
		{
			EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
			return;
		}
	}
	else
	{
		// Light attack can spend remaining stamina down to 0 (triggering §2.2 Exhausted if depleted)
		const float SpendAmount = FMath::Min(StaminaCost, Attrs->GetStamina());
		ASC->ApplyInstantVitalDelta(0.0f, -SpendAmount, 0.0f, 0.0f, 0.0f, 0.0f);
	}

	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
		return;
	}

	ActiveSwingDirection = ChooseSwingDirection(Tribute, ActiveArchetype, bIsHeavySwing);
	const float TempoScale = ResolveWeaponTempoScale(ActiveWeaponId, ActiveArchetype);
	WindupDuration = (bIsHeavySwing ? HeavyWindupSeconds : LightWindupSeconds) * TempoScale;
	ActiveDuration = (bIsHeavySwing ? HeavyActiveSeconds : LightActiveSeconds);
	RecoveryDuration = (bIsHeavySwing ? HeavyRecoverySeconds : LightRecoverySeconds) * TempoScale;

	bInActiveWindow = false;
	bHasPreviousSweepSample = false;
	CurrentAttackPhase = EMeleeAttackPhase::Startup;
	PhaseElapsedSeconds = 0.0f;
	ActiveElapsedSeconds = 0.0f;
	TotalSwingElapsedSeconds = 0.0f;
	HitActorsThisSwing.Reset();

	Tribute->SetActiveMeleeAbility(this);
	Tribute->BeginMeleeAimAlignment(WindupDuration + ActiveDuration * 0.65f);
	Tribute->PlayWeaponAttackMontage(ActiveArchetype, bIsHeavySwing);
	ATributeAIController::ReportTributeNoiseEvent(
	    Tribute, bIsHeavySwing ? FName(TEXT("MeleeHeavy")) : FName(TEXT("MeleeLight")),
	    ATributeAIController::MeleeActionNoiseRadiusCm * (bIsHeavySwing ? 1.15f : 0.90f), 1.0f);
	ASC->NotifyCombatEngagement();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(PhaseTimerHandle, this, &UGA_MeleeAttack::EnterActiveSweepWindow,
		                                  WindupDuration, false);
	}
	else
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
	}
}

void UGA_MeleeAttack::EnterActiveSweepWindow()
{
	ATributeCharacter* Tribute = Cast<ATributeCharacter>(GetAvatarActorFromActorInfo());
	if (!Tribute || Tribute->IsDead() || !IsActive())
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, false, true);
		return;
	}

	bInActiveWindow = true;
	CurrentAttackPhase = EMeleeAttackPhase::Active;
	PhaseElapsedSeconds = 0.0f;
	ActiveElapsedSeconds = 0.0f;
	Tribute->FinalizeMeleeAimAlignment();
	ComputeCurrentWeaponSegment(Tribute, 0.0f, PrevWeaponBase, PrevWeaponTip);
	bHasPreviousSweepSample = true;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(PhaseTimerHandle, this, &UGA_MeleeAttack::ExitActiveSweepWindow,
		                                  ActiveDuration, false);
	}
}

void UGA_MeleeAttack::ExitActiveSweepWindow()
{
	bInActiveWindow = false;
	bHasPreviousSweepSample = false;
	CurrentAttackPhase = EMeleeAttackPhase::Recovery;
	PhaseElapsedSeconds = 0.0f;

	if (!IsActive())
	{
		return;
	}

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(PhaseTimerHandle, this, &UGA_MeleeAttack::FinishAttackRecovery,
		                                  RecoveryDuration, false);
	}
	else
	{
		FinishAttackRecovery();
	}
}

void UGA_MeleeAttack::FinishAttackRecovery()
{
	if (IsActive())
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, false, false);
	}
}

void UGA_MeleeAttack::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
                                 const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility,
                                 bool bWasCancelled)
{
	bInActiveWindow = false;
	bHasPreviousSweepSample = false;
	CurrentAttackPhase = EMeleeAttackPhase::None;
	PhaseElapsedSeconds = 0.0f;

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(PhaseTimerHandle);
	}

	if (ATributeCharacter* Tribute = ActorInfo ? Cast<ATributeCharacter>(ActorInfo->AvatarActor.Get()) : nullptr)
	{
		Tribute->SetActiveMeleeAbility(nullptr);
	}

	HitActorsThisSwing.Reset();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

float UGA_MeleeAttack::GetCurrentPhaseAlpha() const
{
	float PhaseDuration = 0.01f;
	switch (CurrentAttackPhase)
	{
	case EMeleeAttackPhase::Startup:
		PhaseDuration = FMath::Max(0.01f, WindupDuration);
		break;
	case EMeleeAttackPhase::Active:
		PhaseDuration = FMath::Max(0.01f, ActiveDuration);
		break;
	case EMeleeAttackPhase::Recovery:
		PhaseDuration = FMath::Max(0.01f, RecoveryDuration);
		break;
	case EMeleeAttackPhase::None:
	default:
		return 0.0f;
	}
	return FMath::Clamp(PhaseElapsedSeconds / PhaseDuration, 0.0f, 1.0f);
}

float UGA_MeleeAttack::GetNormalizedSwingProgress() const
{
	const float Total = FMath::Max(0.01f, WindupDuration + ActiveDuration + RecoveryDuration);
	return FMath::Clamp(TotalSwingElapsedSeconds / Total, 0.0f, 1.0f);
}

void UGA_MeleeAttack::TickActiveSwing(float DeltaSeconds)
{
	TotalSwingElapsedSeconds += DeltaSeconds;
	PhaseElapsedSeconds += DeltaSeconds;

	if (!bInActiveWindow || !IsActive())
	{
		return;
	}

	ATributeCharacter* Tribute = Cast<ATributeCharacter>(GetAvatarActorFromActorInfo());
	if (!Tribute || Tribute->IsDead())
	{
		return;
	}

	ActiveElapsedSeconds += DeltaSeconds;
	const float ActiveAlpha = FMath::Clamp(ActiveElapsedSeconds / FMath::Max(0.01f, ActiveDuration), 0.0f, 1.0f);

	FVector CurrBase = FVector::ZeroVector;
	FVector CurrTip = FVector::ZeroVector;
	ComputeCurrentWeaponSegment(Tribute, ActiveAlpha, CurrBase, CurrTip);

	if (!bHasPreviousSweepSample)
	{
		PrevWeaponBase = CurrBase;
		PrevWeaponTip = CurrTip;
		bHasPreviousSweepSample = true;
	}

	ProcessSubSteppedSweep(Tribute, CurrBase, CurrTip);

	PrevWeaponBase = CurrBase;
	PrevWeaponTip = CurrTip;
}

void UGA_MeleeAttack::ComputeCurrentWeaponSegment(ATributeCharacter* Tribute, float ActiveAlpha, FVector& OutBase,
                                                  FVector& OutTip) const
{
	// 1. If the skeletal mesh defines explicit authored weapon_base / weapon_tip sockets, sample them directly.
	if (const USkeletalMeshComponent* SkelMesh = Tribute->GetMesh())
	{
		if (SkelMesh->DoesSocketExist(FName(TEXT("weapon_base"))) &&
		    SkelMesh->DoesSocketExist(FName(TEXT("weapon_tip"))))
		{
			OutBase = SkelMesh->GetSocketLocation(FName(TEXT("weapon_base")));
			OutTip = SkelMesh->GetSocketLocation(FName(TEXT("weapon_tip")));
			return;
		}
	}

	// 2. Otherwise synthesize an authoritative directional swing arc from the tribute's shoulder/hand & reach.
	const FRotator AimYaw(0.0f, Tribute->GetActorRotation().Yaw, 0.0f);
	const FVector Forward = AimYaw.Vector();
	const FVector Right = FRotationMatrix(AimYaw).GetUnitAxis(EAxis::Y);
	const FVector Up = FVector::UpVector;

	const float ReachCm = FMath::Clamp(ActiveWeaponRow.RangeMeters * 100.0f, 130.0f, 310.0f);
	const FVector ShoulderOrigin = Tribute->GetActorLocation() + Up * 34.0f + Right * 16.0f + Forward * 12.0f;

	FVector SwingDir = Forward;
	float BaseExtend = 12.0f;
	float TipExtend = ReachCm;
	const float CurvedAlpha = FMath::InterpEaseInOut(0.0f, 1.0f, FMath::Clamp(ActiveAlpha, 0.0f, 1.0f), 2.2f);

	switch (ActiveSwingDirection)
	{
	case EMeleeSwingDirection::Thrust:
	{
		// Forward spear thrust extending sharply out and peaking at alpha = 0.75, converged cleanly through the
		// crosshair centerline (supporting subtle terrain slope pitch for player aim).
		const float ThrustFactor = FMath::Sin(CurvedAlpha * PI * 0.85f);
		const float AimPitchDeg =
		    Tribute->IsPlayerControlled()
		        ? FMath::Clamp(static_cast<float>(FRotator::NormalizeAxis(Tribute->GetBaseAimRotation().Pitch)), -28.0f,
		                       28.0f)
		        : 0.0f;
		const float AimPitchRad = FMath::DegreesToRadians(AimPitchDeg);
		const FVector AimCenterDir = (Forward * FMath::Cos(AimPitchRad) + Up * FMath::Sin(AimPitchRad)).GetSafeNormal();
		const FVector CrosshairTarget =
		    Tribute->GetActorLocation() + Up * 34.0f + AimCenterDir * FMath::Max(ReachCm, 220.0f);
		SwingDir = (CrosshairTarget - ShoulderOrigin).GetSafeNormal();
		if (SwingDir.IsNearlyZero())
		{
			SwingDir = AimCenterDir;
		}
		BaseExtend = 10.0f + 22.0f * ThrustFactor;
		TipExtend = FMath::Lerp(ReachCm * 0.45f, ReachCm, ThrustFactor);
		break;
	}
	case EMeleeSwingDirection::Overhead:
	{
		// Top-down heavy cleave (+55 deg -> -35 deg pitch)
		const float PitchDeg = FMath::Lerp(55.0f, -35.0f, CurvedAlpha);
		SwingDir = (Forward * FMath::Cos(FMath::DegreesToRadians(PitchDeg)) +
		            Up * FMath::Sin(FMath::DegreesToRadians(PitchDeg)))
		               .GetSafeNormal();
		break;
	}
	case EMeleeSwingDirection::RightToLeft:
	{
		// Horizontal cleave from +62 deg right to -62 deg left
		const float YawDeg = FMath::Lerp(62.0f, -62.0f, CurvedAlpha);
		SwingDir = Forward.RotateAngleAxis(YawDeg, Up).GetSafeNormal();
		break;
	}
	case EMeleeSwingDirection::LeftToRight:
	default:
	{
		// Horizontal cleave from -62 deg left to +62 deg right
		const float YawDeg = FMath::Lerp(-62.0f, 62.0f, CurvedAlpha);
		SwingDir = Forward.RotateAngleAxis(YawDeg, Up).GetSafeNormal();
		break;
	}
	}

	OutBase = ShoulderOrigin + SwingDir * BaseExtend;
	OutTip = ShoulderOrigin + SwingDir * TipExtend;
}

void UGA_MeleeAttack::ProcessSubSteppedSweep(ATributeCharacter* Tribute, const FVector& CurrBase,
                                             const FVector& CurrTip)
{
	UWorld* World = GetWorld();
	if (!World || !Tribute)
	{
		return;
	}

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CornucopiaMeleeSubStepSweep), /*bTraceComplex=*/false, Tribute);
	QueryParams.bReturnPhysicalMaterial = false;

	FCollisionObjectQueryParams ObjectParams;
	ObjectParams.AddObjectTypesToQuery(ECC_Pawn);
	ObjectParams.AddObjectTypesToQuery(ECC_PhysicsBody);

	const float SweepRadiusCm = (ActiveArchetype == ECornucopiaWeaponArchetype::Spear) ? 14.0f : 18.0f;
	const FCollisionShape SphereShape = FCollisionShape::MakeSphere(SweepRadiusCm);

	// §2.1: 6 sub-steps per frame interpolating weapon base & tip between previous and current frame
	FVector LastSubTip = PrevWeaponTip;
	for (int32 Step = 1; Step <= SubStepsPerFrame; ++Step)
	{
		const float Alpha = static_cast<float>(Step) / static_cast<float>(SubStepsPerFrame);
		const FVector SubBase = FMath::Lerp(PrevWeaponBase, CurrBase, Alpha);
		const FVector SubTip = FMath::Lerp(PrevWeaponTip, CurrTip, Alpha);

		TArray<FHitResult> StepHits;
		// Sweep along weapon blade length [SubBase -> SubTip]
		World->SweepMultiByObjectType(StepHits, SubBase, SubTip, FQuat::Identity, ObjectParams, SphereShape,
		                              QueryParams);

		// Also sweep weapon tip arc [LastSubTip -> SubTip] to close any angular gap at peak swing speed
		TArray<FHitResult> ArcHits;
		World->SweepMultiByObjectType(ArcHits, LastSubTip, SubTip, FQuat::Identity, ObjectParams, SphereShape,
		                              QueryParams);
		StepHits.Append(ArcHits);

		LastSubTip = SubTip;

		for (const FHitResult& Hit : StepHits)
		{
			AActor* HitActor = Hit.GetActor();
			if (!HitActor || HitActor == Tribute || HitActorsThisSwing.Contains(HitActor))
			{
				continue;
			}

			// [M3.03] Friendly-fire suppression for allied AI combatants fighting side-by-side
			if (const UTributeTrustSubsystem* TrustSub = World->GetSubsystem<UTributeTrustSubsystem>())
			{
				if (TrustSub->ShouldSuppressFriendlyFire(Tribute, HitActor))
				{
					continue;
				}
			}

			// Verify victim has GAS or is a tribute
			if (Cast<IAbilitySystemInterface>(HitActor) != nullptr)
			{
				HitActorsThisSwing.Add(HitActor);
				ApplyHitToTarget(Tribute, HitActor, Hit);

				// If this strike got parried, our ability was cancelled immediately — abort remaining sub-steps.
				if (!IsActive())
				{
					return;
				}
			}
		}
	}
}

void UGA_MeleeAttack::ApplyHitToTarget(ATributeCharacter* Attacker, AActor* TargetActor, const FHitResult& HitResult)
{
	if (!Attacker || !TargetActor)
	{
		return;
	}

	const IAbilitySystemInterface* TargetASI = Cast<IAbilitySystemInterface>(TargetActor);
	UTributeAbilitySystemComponent* TargetASC =
	    TargetASI ? Cast<UTributeAbilitySystemComponent>(TargetASI->GetAbilitySystemComponent()) : nullptr;
	if (!TargetASC)
	{
		return;
	}

	const float DamageToApply = ActiveWeaponRow.BaseDamage * (bIsHeavySwing ? HeavyDamageMultiplier : 1.0f);
	const float PoiseToApply = ActiveWeaponRow.PoiseDamage * (bIsHeavySwing ? HeavyPoiseMultiplier : 1.0f);
	const float BleedToApply = ActiveWeaponRow.BleedApplyRate * (bIsHeavySwing ? HeavyBleedMultiplier : 1.0f);
	const FGameplayTag DamageTag =
	    bIsHeavySwing ? CornucopiaTags::Damage_Melee_Heavy : CornucopiaTags::Damage_Melee_Light;
	const FName HitBone = UExecCalc_CombatDamage::ResolveHitBoneName(HitResult, TargetActor);

	const FCombatDamageResult Res = TargetASC->ApplyCombatDamageViaGAS(DamageToApply, DamageTag, Attacker, Attacker,
	                                                                   PoiseToApply, BleedToApply, 0.0f, HitBone);

	ATributeCharacter* VictimTribute = Cast<ATributeCharacter>(TargetActor);

	if (Res.bWasDodged)
	{
		Attacker->SetLastCombatEventSummary(FString::Printf(TEXT("MELEE %s DODGED by %s (i-frames)"),
		                                                    bIsHeavySwing ? TEXT("HEAVY") : TEXT("LIGHT"),
		                                                    *TargetActor->GetName()));
		return;
	}

	const FVector ImpactLoc =
	    HitResult.ImpactPoint.IsNearlyZero() ? TargetActor->GetActorLocation() : FVector(HitResult.ImpactPoint);

	if (Res.bWasParried)
	{
		// Parry handler already applied 65 ms hit-stop, attacker poise->0, 1.2 s stagger, and defender stamina restore.
		Attacker->NotifyCombatRecoil(1.0f);
		if (VictimTribute && !VictimTribute->IsDead())
		{
			VictimTribute->NotifyCombatRecoil(0.45f);
		}
		if (UCornucopiaAudioSubsystem* AudioSub =
		        GetWorld() ? GetWorld()->GetSubsystem<UCornucopiaAudioSubsystem>() : nullptr)
		{
			AudioSub->PlayWeaponImpact(ImpactLoc, Attacker, ActiveArchetype, /*bHeavyOrLethal=*/true);
		}
		return;
	}

	if (UCornucopiaAudioSubsystem* AudioSub =
	        GetWorld() ? GetWorld()->GetSubsystem<UCornucopiaAudioSubsystem>() : nullptr)
	{
		AudioSub->PlayWeaponImpact(ImpactLoc, Attacker, ActiveArchetype, bIsHeavySwing || Res.bWasLethal);
	}

	// §2.1 Hit-Stop: Light 30 ms, Heavy 45 ms, Kill 80 ms (local 0.08 time dilation on attacker & victim only)
	float HitStopSec = bIsHeavySwing ? HeavyHitStopSeconds : LightHitStopSeconds;
	if (Res.bWasLethal)
	{
		HitStopSec = KillHitStopSeconds;
	}

	Attacker->TriggerCombatHitStop(HitStopSec);
	Attacker->NotifyCombatRecoil(Res.bWasBlocked ? 0.65f : (bIsHeavySwing ? 0.55f : 0.35f));
	if (VictimTribute && !VictimTribute->IsDead())
	{
		VictimTribute->TriggerCombatHitStop(HitStopSec);
		VictimTribute->NotifyCombatRecoil(Res.bWasBlocked ? 0.50f : (bIsHeavySwing ? 0.90f : 0.65f));
	}

	const FString OutcomeLabel =
	    Res.bWasLethal
	        ? TEXT("KILL")
	        : (Res.bBrokeBlock
	               ? TEXT("GUARD BREAK")
	               : (Res.bCausedPoiseBreak ? TEXT("POISE BREAK") : (Res.bWasBlocked ? TEXT("BLOCKED") : TEXT("HIT"))));

	const FString Summary = FString::Printf(TEXT("%s %s [%s] -> %s | Bone=%s (%.2fx) | HP=-%.1f | HitStop=%.0f ms"),
	                                        bIsHeavySwing ? TEXT("HEAVY") : TEXT("LIGHT"), *OutcomeLabel,
	                                        *ActiveWeaponId.ToString(), *TargetActor->GetName(), *HitBone.ToString(),
	                                        Res.BoneMultiplier, Res.FinalHealthDamage, HitStopSec * 1000.0f);

	Attacker->SetLastCombatEventSummary(Summary);
	UE_LOG(LogCornucopia, Log, TEXT("GA_MeleeAttack: %s"), *Summary);
}
