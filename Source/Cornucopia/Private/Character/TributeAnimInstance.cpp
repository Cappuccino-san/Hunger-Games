#include "Character/TributeAnimInstance.h"
#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/Skeleton.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/PackageName.h"
#include "PoseSearch/PoseSearchDatabase.h"

bool FTributeAnimInstanceProxy::Evaluate(FPoseContext& Output)
{
	// If a Blueprint subclass (e.g. GASP PoseSearch AnimBP) provides an AnimGraph root node, let UE evaluate it.
	if (GetRootNode() != nullptr)
	{
		return false;
	}

	UAnimSequenceBase* ActiveSeq = (!bCachedIsPodiumLocked && bCachedHasVelocity && FallbackLocomotionSequence)
	                                   ? FallbackLocomotionSequence.Get()
	                                   : FallbackIdleSequence.Get();
	if (!ActiveSeq || !ActiveSeq->GetSkeleton() || !GetSkeleton() || GetSkeleton() != ActiveSeq->GetSkeleton())
	{
		return false;
	}

	const float SeqLength = FMath::Max(ActiveSeq->GetPlayLength(), 0.01f);
	const float WrappedTime = FMath::Fmod(FMath::Max(0.0f, FallbackEvalTime), SeqLength);
	FAnimationPoseData PoseData(Output);
	ActiveSeq->GetAnimationPose(PoseData, FAnimExtractContext(static_cast<double>(WrappedTime), false));
	return true;
}

UTributeAnimInstance::UTributeAnimInstance() : TributeAnimProxy(this)
{
	TrajectoryGenerationData.RotateTowardsMovementSpeed = 10.0f;
	TrajectoryGenerationData.MaxControllerYawRate = 70.0f;
	TrajectoryGenerationData.BendVelocityTowardsAcceleration = 0.25f;
}

void UTributeAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();

	CachedTribute = Cast<ATributeCharacter>(TryGetPawnOwner());
	CachedMovement = CachedTribute.IsValid() ? CachedTribute->GetCharacterMovement() : nullptr;
	bHasPoseSearchDatabase = (ActivePoseSearchDatabase != nullptr);
	TryBindFallbackSequences();
}

void UTributeAnimInstance::TryBindFallbackSequences()
{
#if WITH_EDITOR
	if (TributeAnimProxy.FallbackIdleSequence && TributeAnimProxy.FallbackLocomotionSequence)
	{
		return;
	}

	const USkeleton* MySkeleton = CurrentSkeleton;
	if (!MySkeleton)
	{
		return;
	}

	auto TryLoadCompatibleSeq = [MySkeleton](const TCHAR* ObjectPath) -> UAnimSequenceBase*
	{
		const FSoftObjectPath SoftPath(ObjectPath);
		const FString PkgName = SoftPath.GetLongPackageName();
		if (PkgName.IsEmpty() || !FPackageName::DoesPackageExist(PkgName))
		{
			return nullptr;
		}
		if (UAnimSequenceBase* Seq = Cast<UAnimSequenceBase>(SoftPath.TryLoad()))
		{
			if (Seq->GetSkeleton() && MySkeleton->IsCompatibleForEditor(Seq->GetSkeleton()))
			{
				return Seq;
			}
		}
		return nullptr;
	};

	if (!TributeAnimProxy.FallbackIdleSequence)
	{
		TributeAnimProxy.FallbackIdleSequence = TryLoadCompatibleSeq(
		    TEXT("/Engine/Tutorial/SubEditors/TutorialAssets/Character/Tutorial_Idle.Tutorial_Idle"));
	}
	if (!TributeAnimProxy.FallbackLocomotionSequence)
	{
		TributeAnimProxy.FallbackLocomotionSequence = TryLoadCompatibleSeq(
		    TEXT("/Engine/Tutorial/SubEditors/TutorialAssets/Character/Tutorial_Walk_Fwd.Tutorial_Walk_Fwd"));
	}
#endif
}

void UTributeAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	if (!CachedTribute.IsValid())
	{
		CachedTribute = Cast<ATributeCharacter>(TryGetPawnOwner());
		CachedMovement = CachedTribute.IsValid() ? CachedTribute->GetCharacterMovement() : nullptr;
	}

	ATributeCharacter* Tribute = CachedTribute.Get();
	UCharacterMovementComponent* MoveComp = CachedMovement.Get();
	if (!Tribute || !MoveComp)
	{
		return;
	}

	if (!TributeAnimProxy.FallbackIdleSequence)
	{
		TryBindFallbackSequences();
	}

	// Gather Game-Thread state safely before NativeThreadSafeUpdateAnimation runs on worker threads
	Velocity = MoveComp->Velocity;
	Velocity2D = FVector(Velocity.X, Velocity.Y, 0.0f);
	const FVector Accel = MoveComp->GetCurrentAcceleration();
	Acceleration2D = FVector(Accel.X, Accel.Y, 0.0f);

	CachedActorRotation = Tribute->GetActorRotation();
	CachedAimRotation = Tribute->GetBaseAimRotation();

	bIsFalling = MoveComp->IsFalling();
	bIsCrouching = Tribute->bIsCrouched;
	bIsSprinting = Tribute->IsSprinting();
	bIsSliding = Tribute->IsSliding();
	bIsMantling = Tribute->IsMantling();
	bIsPodiumLocked = Tribute->IsPodiumLocked();
	bIsDead = Tribute->IsDead();
	EquippedWeaponArchetype = Tribute->GetEquippedWeaponArchetype();
	bIsBlocking = Tribute->IsBlocking();
	bIsParryWindowActive = Tribute->IsParryWindowActive();
	bIsAttacking = Tribute->IsAttacking();
	bIsBowDrawing = Tribute->IsBowDrawing();
	BowDrawAlpha = Tribute->GetBowDrawAlpha();
	bIsDodging = Tribute->IsDodging();
	bIsPoiseBroken = Tribute->IsPoiseBroken();
	bIsParryStaggered = Tribute->IsParryStaggered();
	CurrentGait = Tribute->GetCurrentGait();
	CurrentCameraMode = Tribute->GetCameraMode();
	bHasPoseSearchDatabase = (ActivePoseSearchDatabase != nullptr);

	// Generate UE 5.6 FTransformTrajectory for GASP PoseSearch Motion Matching
	if (DeltaSeconds > SMALL_NUMBER)
	{
		UPoseSearchTrajectoryLibrary::PoseSearchGenerateTransformTrajectory(
		    this, TrajectoryGenerationData, DeltaSeconds, Trajectory, DesiredControllerYawLastUpdate, Trajectory,
		    HistorySamplingInterval, TrajectoryHistoryCount, PredictionSamplingInterval, TrajectoryPredictionCount);
	}
}

void UTributeAnimInstance::NativeThreadSafeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeThreadSafeUpdateAnimation(DeltaSeconds);

	GroundSpeed = static_cast<float>(Velocity2D.Size());
	bHasVelocity = GroundSpeed > 5.0f;
	bHasAcceleration = Acceleration2D.SizeSquared() > 25.0f;

	if (bHasVelocity)
	{
		const FRotator VelRot = Velocity2D.Rotation();
		MovementDirectionAngle = FMath::FindDeltaAngleDegrees(CachedActorRotation.Yaw, VelRot.Yaw);
	}
	else
	{
		MovementDirectionAngle = 0.0f;
	}

	const FRotator DeltaAim = (CachedAimRotation - CachedActorRotation).GetNormalized();
	AimYawOffset = static_cast<float>(DeltaAim.Yaw);
	AimPitch = static_cast<float>(FMath::Clamp(DeltaAim.Pitch, -85.0, 85.0));

	// Advance fallback sequence clock scaled proportionally to locomotion speed
	const float PlayRate = (!bIsPodiumLocked && bHasVelocity) ? FMath::Clamp(GroundSpeed / 220.0f, 0.65f, 2.4f) : 1.0f;
	TributeAnimProxy.FallbackEvalTime += DeltaSeconds * PlayRate;
	TributeAnimProxy.CachedGroundSpeed = GroundSpeed;
	TributeAnimProxy.bCachedHasVelocity = bHasVelocity;
	TributeAnimProxy.bCachedIsPodiumLocked = bIsPodiumLocked;
}
