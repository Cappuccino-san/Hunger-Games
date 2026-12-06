#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "PodiumActor.generated.h"

class UDynamicMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UNiagaraSystem;
class APodiumActor;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnPodiumLandmineDetonated, APodiumActor*, Podium, AActor*,
                                               ViolatingTribute, FGameplayTag, DamageTag);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnPodiumLockReleased, APodiumActor*, Podium);

/**
 * Tribute Launch Pedestal ("Tribute Block") placed radially around the Cornucopia
 * (24 on a 45 m ring in Standard24; 48 on a staggered 68 m / 75 m dual-arc ring in QuarterQuell48).
 *
 * Visual grammar: low cylindrical dark-stone base with a buried lower skirt (<= -80 cm below lowest
 * perimeter ground sample), beveled Capitol gold top rim, and metallic launch deck facing inward.
 *
 * Gameplay rules (§2.1 / §3 M1 / [M1.03]):
 *  - Pre-match 60.0 s countdown lock with free camera look
 *  - Instant step-off landmine detonation (9999 dmg + Damage.Hazard.Landmine + Niagara blast) if
 *    MatchTime < 0 && Dist2D(TributeLoc, PodiumLoc) > 110.0 cm
 */
UCLASS()
class CORNUCOPIA_API APodiumActor : public AActor
{
	GENERATED_BODY()

public:
	static constexpr float PedestalBaseRadiusCm = 105.0f;
	static constexpr float PedestalRimRadiusCm = 112.0f;
	static constexpr float PedestalTopHeightCm = 34.0f;
	static constexpr float BuriedSkirtDepthCm = 85.0f;
	static constexpr float LandmineStepOffRadiusCm = 110.0f;
	static constexpr float LandmineLethalDamage = 9999.0f;
	static constexpr float MaxAllowedSlopeDegrees = 22.0f;

	APodiumActor();

	virtual void Tick(float DeltaSeconds) override;

	/**
	 * Initializes pedestal index, ring tier (0=single/inner, 1=QuarterQuell outer), inward yaw,
	 * and builds the procedural dark-stone + beveled-gold launch block with buried terrain skirt.
	 */
	void InitializePodium(int32 InPodiumIndex, int32 InRingTier, float InMinPerimeterDeltaZCm,
	                      float InMeasuredSlopeDegrees);

	/** Assigns and locks a tribute actor onto this podium during the 60-second countdown. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Podium")
	void LockTributeToPodium(AActor* TributeActor, int32 TributeId);

	/** Releases countdown movement lock and disarms the step-off landmine at T = 0.0 s. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Podium")
	void ReleasePodiumLock();

	/**
	 * Direct C++ contract (§3 M1): checks whether TributeLoc stepped beyond 110 cm while MatchTime < 0.
	 * Reads MatchTime from ACornucopiaGameState; triggers instant landmine detonation on violation.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Podium")
	bool CheckStepOffViolation(const FVector& TributeLoc);

	/** Deterministic overload accepting an explicit signed MatchTimeSeconds (< 0 during countdown). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Podium")
	bool CheckStepOffViolationAtTime(const FVector& TributeLoc, float MatchTimeSeconds);

	/** Returns exact world-space standing transform centered atop the launch plate facing inward. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Podium")
	FTransform GetTributeSpawnTransform(float TributeCapsuleHalfHeightCm = 92.0f) const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Podium")
	int32 GetPodiumIndex() const { return PodiumIndex; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Podium")
	int32 GetRingTier() const { return RingTier; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Podium")
	int32 GetAssignedTributeId() const { return AssignedTributeId; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Podium")
	AActor* GetAssignedTribute() const { return AssignedTribute.Get(); }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Podium")
	bool IsMovementLocked() const { return bIsMovementLocked; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Podium")
	bool IsLandmineArmed() const { return bLandmineArmed; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Podium")
	bool HasDetonated() const { return bHasDetonated; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Podium")
	float GetMeasuredSlopeDegrees() const { return MeasuredSlopeDegrees; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Podium")
	UDynamicMeshComponent* GetPodiumMeshComponent() const { return PodiumMeshComponent; }

	/** Optional Niagara explosion asset triggered on step-off landmine detonation. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Podium")
	void SetLandmineBlastEffect(UNiagaraSystem* InEffect) { LandmineBlastEffect = InEffect; }

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|Podium")
	FOnPodiumLandmineDetonated OnLandmineDetonated;

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|Podium")
	FOnPodiumLockReleased OnPodiumLockReleased;

private:
	void BuildProceduralPodiumMesh(float MinPerimeterDeltaZCm);
	void ApplyPodiumMaterials();
	void UpdateLaunchPlateStatusColor(const FLinearColor& NewColor);
	void DetonateLandmine(AActor* ViolatingTribute, const FVector& DetonationLocation);
	void ApplyOrRemoveLockedTag(AActor* TributeActor, bool bAddTag) const;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Podium", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Podium", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UDynamicMeshComponent> PodiumMeshComponent;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Podium", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UNiagaraSystem> LandmineBlastEffect;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> ProceduralMaterials;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Podium", meta = (AllowPrivateAccess = "true"))
	int32 PodiumIndex = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Podium", meta = (AllowPrivateAccess = "true"))
	int32 RingTier = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Podium", meta = (AllowPrivateAccess = "true"))
	int32 AssignedTributeId = INDEX_NONE;

	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> AssignedTribute;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Podium", meta = (AllowPrivateAccess = "true"))
	float MeasuredSlopeDegrees = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Podium", meta = (AllowPrivateAccess = "true"))
	bool bIsMovementLocked = true;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Podium", meta = (AllowPrivateAccess = "true"))
	bool bLandmineArmed = true;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Podium", meta = (AllowPrivateAccess = "true"))
	bool bHasDetonated = false;
};
