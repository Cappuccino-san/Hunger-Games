#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "Animation/TrajectoryTypes.h"
#include "Character/TributeCharacter.h"
#include "PoseSearch/PoseSearchTrajectoryLibrary.h"
#include "TributeAnimInstance.generated.h"

class UAnimSequenceBase;
class UCharacterMovementComponent;
class UPoseSearchDatabase;
class UTributeAnimInstance;

/**
 * Smoothed procedural upper-body & posture targets evaluated in Component Space when external
 * GASP / authored combat montages are not yet hydrated ([M2.03b]).
 */
USTRUCT()
struct CORNUCOPIA_API FTributeProceduralPoseState
{
	GENERATED_BODY()

	// Character-space (X=Forward, Y=Right, Z=Up) desired unit vectors for limbs
	FVector UpperArmRDir = FVector(0.06f, 0.22f, -0.97f);
	FVector LowerArmRDir = FVector(0.26f, 0.04f, -0.96f);
	FVector HandRForwardDir = FVector::ZeroVector; // Optional explicit hand_r -X aim axis (Zero = follow forearm)
	FVector HandRThumbUp = FVector(0.35f, -0.35f, 0.87f);

	FVector UpperArmLDir = FVector(0.06f, -0.22f, -0.97f);
	FVector LowerArmLDir = FVector(0.26f, -0.04f, -0.96f);
	FVector HandLThumbUp = FVector(0.35f, 0.35f, 0.87f);

	// Spine & head Component-Space angular offsets (degrees: +Pitch = lean forward, +Yaw = twist right, +Roll = tilt
	// left)
	float SpinePitchDeg = 0.0f;
	float SpineYawDeg = 0.0f;
	float SpineRollDeg = 0.0f;
	float HeadPitchDeg = 0.0f;
	float HeadYawDeg = 0.0f;

	// Clavicle shrug/reach offsets (degrees)
	float ClavicleRReachDeg = 0.0f;
	float ClavicleLReachDeg = 0.0f;

	// Grounded locomotion posture alphas
	float CrouchAlpha = 0.0f;
	float SlideAlpha = 0.0f;
	float AirAlpha = 0.0f;
};

/**
 * AnimInstanceProxy that delegates to Blueprint AnimGraphs (e.g. GASP PoseSearch Motion Matching)
 * whenever a root graph node exists, honors active FTributeWeaponMontages via DefaultSlot evaluation,
 * and applies clean Component-Space procedural weapon stances, melee swings, block/180 ms parry,
 * recoil stagger, bow draw/release, and crouch/slide/jump posture when external assets are not hydrated.
 */
USTRUCT()
struct CORNUCOPIA_API FTributeAnimInstanceProxy : public FAnimInstanceProxy
{
	GENERATED_BODY()

	FTributeAnimInstanceProxy() = default;
	explicit FTributeAnimInstanceProxy(UAnimInstance* InAnimInstance) : FAnimInstanceProxy(InAnimInstance) {}

	virtual void Initialize(UAnimInstance* InAnimInstance) override;
	virtual bool Evaluate(FPoseContext& Output) override;

	void UpdateProceduralPoseTargets(float DeltaSeconds);

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> FallbackIdleSequence;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> FallbackLocomotionSequence;

	float FallbackEvalTime = 0.0f;
	float LocomotionSwingClock = 0.0f;
	float IdleBreathClock = 0.0f;
	float SlingSpinClock = 0.0f;

	float CachedGroundSpeed = 0.0f;
	float CachedAimPitch = 0.0f;
	float CachedAimYawOffset = 0.0f;
	float CachedBowDrawAlpha = 0.0f;
	float CachedBowReleaseAlpha = 0.0f;
	float CachedMeleePhaseAlpha = 0.0f;
	float CachedParryWindowAlpha = 0.0f;
	float CachedThrowProgress = 0.0f;

	ETributeGait CachedGait = ETributeGait::Idle;
	ECornucopiaWeaponArchetype CachedWeaponArchetype = ECornucopiaWeaponArchetype::Unarmed;
	EMeleeAttackPhase CachedMeleePhase = EMeleeAttackPhase::None;
	EMeleeSwingDirection CachedSwingDirection = EMeleeSwingDirection::RightToLeft;

	bool bCachedHasVelocity = false;
	bool bCachedIsPodiumLocked = false;
	bool bCachedIsDead = false;
	bool bCachedIsCrouching = false;
	bool bCachedIsSprinting = false;
	bool bCachedIsSliding = false;
	bool bCachedIsMantling = false;
	bool bCachedIsFalling = false;
	bool bCachedIsBlocking = false;
	bool bCachedIsParryWindowActive = false;
	bool bCachedIsAttacking = false;
	bool bCachedIsHeavyAttack = false;
	bool bCachedIsBowDrawing = false;
	bool bCachedIsDodging = false;
	bool bCachedIsPoiseBroken = false;
	bool bCachedIsParryStaggered = false;
	bool bCachedIsThrowing = false;
	bool bCachedHasActiveMontage = false;

	FTributeProceduralPoseState CurrentPoseState;

private:
	void ApplyProceduralPoseOverrides(FPoseContext& Output, float ProceduralWeight) const;
};

/**
 * C++ UAnimInstance base for Project Cornucopia ([M1.04] / [M2.03b] GASP / PoseSearch Motion Matching):
 *  - Generates UE 5.6 FTransformTrajectory history + prediction every frame via
 *    UPoseSearchTrajectoryLibrary::PoseSearchGenerateTransformTrajectory
 *  - Exposes thread-safe locomotion, gait, camera-mode, aiming, mantle, and combat properties
 *  - Supports optional UPoseSearchDatabase & FTributeWeaponMontages overrides once external content is hydrated,
 *    while providing clean Component-Space procedural weapon stances & combat animations when unhydrated
 */
UCLASS()
class CORNUCOPIA_API UTributeAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	UTributeAnimInstance();

	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
	virtual void NativeThreadSafeUpdateAnimation(float DeltaSeconds) override;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Animation", meta = (BlueprintThreadSafe))
	bool HasPoseSearchDatabase() const { return bHasPoseSearchDatabase; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Animation", meta = (BlueprintThreadSafe))
	bool HasFallbackAnimationSequences() const
	{
		return TributeAnimProxy.FallbackIdleSequence != nullptr &&
		       TributeAnimProxy.FallbackLocomotionSequence != nullptr;
	}

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Animation", meta = (BlueprintThreadSafe))
	const FTransformTrajectory& GetTrajectory() const { return Trajectory; }

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override { return &TributeAnimProxy; }
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override {}

	/** Optional GASP PoseSearch database (assigned in AnimBP or after local GASP hydration). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|PoseSearch")
	TObjectPtr<UPoseSearchDatabase> ActivePoseSearchDatabase;

	/** UE 5.6 PoseSearch trajectory generation parameters for CMC ground prediction. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|PoseSearch")
	FPoseSearchTrajectoryData TrajectoryGenerationData;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|PoseSearch")
	float HistorySamplingInterval = 0.04f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|PoseSearch")
	int32 TrajectoryHistoryCount = 10;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|PoseSearch")
	float PredictionSamplingInterval = 0.2f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|PoseSearch")
	int32 TrajectoryPredictionCount = 8;

	// --- Thread-Safe Read-Only State Exposed to GASP Motion Matching / Fallback AnimBP Graphs ---
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|PoseSearch")
	FTransformTrajectory Trajectory;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|PoseSearch")
	bool bHasPoseSearchDatabase = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Locomotion")
	FVector Velocity = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Locomotion")
	FVector Velocity2D = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Locomotion")
	FVector Acceleration2D = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Locomotion")
	float GroundSpeed = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Locomotion")
	float MovementDirectionAngle = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Aiming")
	float AimYawOffset = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Aiming")
	float AimPitch = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Locomotion")
	ETributeGait CurrentGait = ETributeGait::Idle;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Camera")
	ETributeCameraMode CurrentCameraMode = ETributeCameraMode::Explore;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Locomotion")
	bool bIsStrafeOriented = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Locomotion")
	bool bHasVelocity = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Locomotion")
	bool bHasAcceleration = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Locomotion")
	bool bIsFalling = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Locomotion")
	bool bIsCrouching = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Locomotion")
	bool bIsSprinting = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Locomotion")
	bool bIsSliding = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Locomotion")
	bool bIsMantling = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|State")
	bool bIsPodiumLocked = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|State")
	bool bIsDead = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	ECornucopiaWeaponArchetype EquippedWeaponArchetype = ECornucopiaWeaponArchetype::Unarmed;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	EMeleeAttackPhase MeleeAttackPhase = EMeleeAttackPhase::None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	float MeleeAttackPhaseAlpha = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	EMeleeSwingDirection MeleeSwingDirection = EMeleeSwingDirection::RightToLeft;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	bool bIsHeavyAttack = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	bool bIsBlocking = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	bool bIsParryWindowActive = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	float ParryWindowAlpha = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	bool bIsAttacking = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	bool bIsBowDrawing = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	float BowDrawAlpha = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	float BowReleaseAlpha = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	bool bIsThrowingWeapon = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	float ThrowAnimationProgress = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	bool bIsDodging = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	bool bIsPoiseBroken = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	bool bIsParryStaggered = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	bool bHasActiveMontage = false;

private:
	void TryBindFallbackSequences();

	UPROPERTY(Transient)
	FTributeAnimInstanceProxy TributeAnimProxy;

	UPROPERTY(Transient)
	TWeakObjectPtr<ATributeCharacter> CachedTribute;

	UPROPERTY(Transient)
	TWeakObjectPtr<UCharacterMovementComponent> CachedMovement;

	FRotator CachedActorRotation = FRotator::ZeroRotator;
	FRotator CachedAimRotation = FRotator::ZeroRotator;
	float DesiredControllerYawLastUpdate = 0.0f;
};
