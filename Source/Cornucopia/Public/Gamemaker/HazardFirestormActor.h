#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HazardFirestormActor.generated.h"

class UDynamicMeshComponent;
class UMaterialInstanceDynamic;
class UPointLightComponent;
class USceneComponent;

/**
 * Localized rolling inferno (GM_Firestorm) & corrosive rain squall (GM_AcidSquall) Gamemaker hazard (§1.1 / [M3.04]):
 *  - Slowly rolls across a targeted tribute cluster along a deterministic seeded heading inside the safe zone.
 *  - Applies periodic GAS Damage.Hazard.Firestorm (or Damage.Hazard.AcidSquall + Toxicity) + State.InHazard to every
 *    living tribute (player, Tier 0/1, and Tier 2 offscreen) within EffectRadiusMeters.
 *  - Renders translucent glowing ember/rain columns in PIE with zero blocking collision.
 */
UCLASS()
class CORNUCOPIA_API AHazardFirestormActor : public AActor
{
	GENERATED_BODY()

public:
	static constexpr float DamageTickIntervalSeconds = 0.50f;
	static constexpr float TelegraphDurationSeconds = 8.0f;
	static constexpr float ExpansionDurationSeconds = 14.0f;
	static constexpr float InitialRadiusFraction = 0.15f;

	AHazardFirestormActor();

	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Configures duration, radius, DPS, drift velocity, and Firestorm vs. AcidSquall flavor. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Gamemaker")
	void InitializeHazard(float InDurationSeconds, float InEffectRadiusMeters, float InDamagePerSecond,
	                      const FVector& InDriftDirection2D, bool bInIsAcidSquall = false);

	/** Applies one immediate damage pulse to all living tributes inside the active radius. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Gamemaker")
	int32 ApplyHazardPulse(float DeltaSeconds);

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	float GetEffectRadiusCm() const { return CurrentRadiusMeters * 100.0f; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	float GetMaxRadiusCm() const { return EffectRadiusMeters * 100.0f; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	float GetMaxRadiusMeters() const { return EffectRadiusMeters; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	bool IsTelegraphing() const { return bInitialized && ElapsedSeconds < TelegraphDurationSeconds; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	float GetTelegraphRemainingSeconds() const { return FMath::Max(0.0f, TelegraphDurationSeconds - ElapsedSeconds); }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	float GetRemainingDurationSeconds() const { return FMath::Max(0.0f, DurationSeconds - ElapsedSeconds); }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	bool IsAcidSquall() const { return bIsAcidSquall; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	int32 GetTotalDamagePulsesApplied() const { return TotalDamagePulsesApplied; }

private:
	void BuildProceduralVisuals();
	void ClearAllOverlaps();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Gamemaker",
	          meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USceneComponent> RootScene;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Gamemaker",
	          meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UDynamicMeshComponent> HazardVolumeMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Gamemaker",
	          meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UPointLightComponent> HazardPointLight;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> HazardMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> EmberColumnMaterial;

	float DurationSeconds = 55.0f;
	float ElapsedSeconds = 0.0f;
	float EffectRadiusMeters = 65.0f;
	float CurrentRadiusMeters = 9.75f;
	float DamagePerSecond = 14.0f;
	float DriftSpeedCmPerSec = 260.0f;
	FVector DriftDirection2D = FVector::ForwardVector;
	bool bIsAcidSquall = false;
	bool bInitialized = false;
	float PulseAccumulator = 0.0f;
	float NoiseEmitAccumulator = 0.0f;
	int32 TotalDamagePulsesApplied = 0;
};
