#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HazardToxicFogActor.generated.h"

class UDynamicMeshComponent;
class UMaterialInstanceDynamic;
class USceneComponent;

/**
 * Creeping low-lying toxic fog bank (GM_ToxicFog) (§1.1 / [M3.04]):
 *  - Expands smoothly from 45% to 100% EffectRadiusMeters over the first 12 s while creeping across low ground.
 *  - Applies periodic GAS Damage.Hazard.ToxicFog + Toxicity buildup (+6.0 Toxicity/s, triggering State.Intoxicated)
 *    + State.InHazard to all living tributes (player, Tier 0/1, and Tier 2 offscreen) inside the fog radius.
 */
UCLASS()
class CORNUCOPIA_API AHazardToxicFogActor : public AActor
{
	GENERATED_BODY()

public:
	static constexpr float DamageTickIntervalSeconds = 0.50f;
	static constexpr float ToxicityPerSecond = 6.0f;
	static constexpr float TelegraphDurationSeconds = 8.0f;
	static constexpr float ExpansionDurationSeconds = 14.0f;
	static constexpr float InitialRadiusFraction = 0.15f;

	AHazardToxicFogActor();

	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Gamemaker")
	void InitializeFogBank(float InDurationSeconds, float InMaxRadiusMeters, float InDamagePerSecond,
	                       const FVector& InCreepDirection2D);

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Gamemaker")
	int32 ApplyFogPulse(float DeltaSeconds);

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	float GetCurrentRadiusCm() const { return CurrentRadiusMeters * 100.0f; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	float GetMaxRadiusMeters() const { return MaxRadiusMeters; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	float GetMaxRadiusCm() const { return MaxRadiusMeters * 100.0f; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	bool IsTelegraphing() const { return bInitialized && ElapsedSeconds < TelegraphDurationSeconds; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	float GetTelegraphRemainingSeconds() const { return FMath::Max(0.0f, TelegraphDurationSeconds - ElapsedSeconds); }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	float GetRemainingDurationSeconds() const { return FMath::Max(0.0f, DurationSeconds - ElapsedSeconds); }

private:
	void BuildProceduralFogMesh();
	void ClearAllOverlaps();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Gamemaker",
	          meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USceneComponent> RootScene;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Gamemaker",
	          meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UDynamicMeshComponent> FogCanopyMesh;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> FogMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> FogCoreMaterial;

	float DurationSeconds = 70.0f;
	float ElapsedSeconds = 0.0f;
	float MaxRadiusMeters = 80.0f;
	float CurrentRadiusMeters = 36.0f;
	float DamagePerSecond = 8.5f;
	float CreepSpeedCmPerSec = 145.0f;
	FVector CreepDirection2D = FVector::ForwardVector;
	bool bInitialized = false;
	float PulseAccumulator = 0.0f;
};
