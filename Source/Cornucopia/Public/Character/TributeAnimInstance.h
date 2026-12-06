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
 * AnimInstanceProxy that delegates to Blueprint AnimGraphs (e.g. GASP PoseSearch Motion Matching)
 * whenever a root graph node exists, and falls back to clean C++ idle/locomotion sequence evaluation
 * when running directly on C++ UTributeAnimInstance before external GASP content is hydrated.
 */
USTRUCT()
struct CORNUCOPIA_API FTributeAnimInstanceProxy : public FAnimInstanceProxy
{
	GENERATED_BODY()

	FTributeAnimInstanceProxy() = default;
	explicit FTributeAnimInstanceProxy(UAnimInstance* InAnimInstance) : FAnimInstanceProxy(InAnimInstance) {}

	virtual bool Evaluate(FPoseContext& Output) override;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> FallbackIdleSequence;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> FallbackLocomotionSequence;

	float FallbackEvalTime = 0.0f;
	float CachedGroundSpeed = 0.0f;
	bool bCachedHasVelocity = false;
	bool bCachedIsPodiumLocked = false;
};

/**
 * C++ UAnimInstance base for Project Cornucopia ([M1.04] GASP / PoseSearch Motion Matching):
 *  - Generates UE 5.6 FTransformTrajectory history + prediction every frame via
 *    UPoseSearchTrajectoryLibrary::PoseSearchGenerateTransformTrajectory
 *  - Exposes thread-safe locomotion, gait, camera-mode, aiming, mantle, and State.PodiumLocked properties
 *  - Supports optional UPoseSearchDatabase wiring once Content/External/GASP/ is hydrated, while providing
 *    an animated C++ fallback proxy with zero missing references when external GASP content is absent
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
	bool bIsBlocking = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	bool bIsParryWindowActive = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	bool bIsAttacking = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	bool bIsBowDrawing = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	float BowDrawAlpha = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	bool bIsDodging = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	bool bIsPoiseBroken = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Combat")
	bool bIsParryStaggered = false;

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
