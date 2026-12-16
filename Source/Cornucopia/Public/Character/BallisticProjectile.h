#pragma once

#include "CoreMinimal.h"
#include "Core/CornucopiaTypes.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "BallisticProjectile.generated.h"

class ATributeCharacter;
class UDynamicMeshComponent;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class USphereComponent;
class UPrimitiveComponent;

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FCornucopiaProjectileLaunchParams
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Ballistics")
	FName SourceItemId = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Ballistics")
	ECornucopiaWeaponArchetype WeaponArchetype = ECornucopiaWeaponArchetype::RecurveBow;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Ballistics")
	FGameplayTag DamageTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Ballistics")
	FVector LaunchVelocity = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Ballistics")
	float GravityScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Ballistics")
	float BaseDamage = 44.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Ballistics")
	float PoiseDamage = 22.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Ballistics")
	float BleedApplyRate = 2.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Ballistics")
	bool bRecoverable = true;

	/** GAS Toxicity buildup applied to the victim on hit (poison darts). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Ballistics")
	float ToxicityApply = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Ballistics")
	TObjectPtr<AActor> InstigatorActor = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Ballistics")
	TObjectPtr<AActor> DamageCauserActor = nullptr;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnProjectileImpact, ACornucopiaProjectile*, Projectile, AActor*,
                                               HitActor, FName, HitBoneName);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnProjectileRecovered, ACornucopiaProjectile*, Projectile,
                                             ATributeCharacter*, Collector);

/**
 * Deterministic ballistic projectile for Recurve Bow arrows, thrown Spears/Knives, and Sling Stones
 * (§1.1 / §2.1 / [M2.03]):
 *  - Analytic kinematic gravity-drop integration (1.0x g = -980 cm/s^2) with anti-tunnel sub-step sweeps
 *  - Accurate bone-zone hit detection (Head 2.2x, Torso 1.0x, Limbs 0.70x) routed through UExecCalc_CombatDamage
 *  - World & corpse embedding with 100% recoverability for arrows, spears, and combat knives
 *  - Procedural silhouette geometry per projectile archetype (zero missing external asset dependencies)
 */
UCLASS()
class CORNUCOPIA_API ACornucopiaProjectile : public AActor
{
	GENERATED_BODY()

public:
	static constexpr float StandardGravityCmPerSec2 = 980.0f;
	static constexpr float DefaultMaxFlightSeconds = 8.0f;
	static constexpr float DefaultStuckLifespanSeconds = 180.0f;
	static constexpr float NonRecoverableImpactLifespanSeconds = 2.5f;
	static constexpr float RecoveryOverlapRadiusCm = 95.0f;
	static constexpr float RecoveryArmDelaySeconds = 0.35f;
	static constexpr float FlightSweepRadiusCm = 8.0f;
	static constexpr int32 FlightSubStepsPerTick = 4;

	ACornucopiaProjectile();

	virtual void Tick(float DeltaSeconds) override;

	/** Initializes ballistic flight parameters, visual silhouette, and collision ignores. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Ballistics")
	void InitializeProjectile(const FCornucopiaProjectileLaunchParams& InParams);

	/** Recovers this stuck arrow/spear/knife into Collector's ammo/weapon state (100% recoverable). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Ballistics")
	bool TryRecoverByTribute(ATributeCharacter* Collector);

	/** Deterministic ballistic arc preview matching Tick() kinematics verbatim. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Ballistics")
	static TArray<FVector> ComputeTrajectoryPreviewPoints(const FVector& StartLocation, const FVector& LaunchVelocity,
	                                                      float GravityScale = 1.0f, float TimeStepSeconds = 0.08f,
	                                                      int32 NumSteps = 22);

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Ballistics")
	bool IsStuck() const { return bIsStuck; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Ballistics")
	bool IsRecoverable() const { return bRecoverable && bIsStuck && !bWasRecovered; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Ballistics")
	FName GetSourceItemId() const { return SourceItemId; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Ballistics")
	float GetToxicityApply() const { return ToxicityApply; }

	/** True when a cooked /Game/Cornucopia/Weapons/SM_* static mesh replaced the procedural silhouette. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Ballistics")
	bool IsUsingCookedMesh() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Ballistics")
	ECornucopiaWeaponArchetype GetWeaponArchetype() const { return WeaponArchetype; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Ballistics")
	FVector GetCurrentVelocity() const { return CurrentVelocity; }

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|Ballistics")
	FOnProjectileImpact OnProjectileImpact;

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|Ballistics")
	FOnProjectileRecovered OnProjectileRecovered;

private:
	void BuildProceduralProjectileVisual();
	void HandleHit(const FHitResult& HitResult, const FVector& SegmentVelocity);
	void StickIntoHitTarget(const FHitResult& HitResult, const FVector& SegmentVelocity);

	UFUNCTION()
	void HandleRecoveryOverlapBegin(UPrimitiveComponent* OverlappedComp, AActor* OtherActor,
	                                UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep,
	                                const FHitResult& SweepResult);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Ballistics",
	          meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USphereComponent> RecoverySphere;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Ballistics",
	          meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UDynamicMeshComponent> ProjectileMesh;

	/** Cooked Blender mesh (/Game/Cornucopia/Weapons/SM_*); when present the procedural ProjectileMesh is hidden. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Ballistics",
	          meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UStaticMeshComponent> ProjectileStaticMesh;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> ProceduralMaterials;

	FName SourceItemId = NAME_None;
	ECornucopiaWeaponArchetype WeaponArchetype = ECornucopiaWeaponArchetype::RecurveBow;
	FGameplayTag DamageTag;

	FVector CurrentVelocity = FVector::ZeroVector;
	float GravityScale = 1.0f;
	float BaseDamage = 44.0f;
	float PoiseDamage = 22.0f;
	float BleedApplyRate = 2.2f;
	float ToxicityApply = 0.0f;
	bool bRecoverable = true;

	TWeakObjectPtr<AActor> ShooterActor;
	TWeakObjectPtr<AActor> CauserActor;

	float FlightElapsedSeconds = 0.0f;
	double StuckWorldTime = -10.0;
	bool bInitialized = false;
	bool bIsStuck = false;
	bool bWasRecovered = false;
};

using ABallisticProjectile = ACornucopiaProjectile;
