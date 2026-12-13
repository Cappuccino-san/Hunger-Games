#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SponsorParachuteActor.generated.h"

class ALootPickupActor;
class UDynamicMeshComponent;
class UMaterialInstanceDynamic;
class USceneComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnSponsorDropLanded, ASponsorParachuteActor*, DropActor, FVector,
                                             LandingLocation);

/**
 * Silver Parachute Sponsor Drop (GM_SponsorDrop) (§1.1 / [M3.04]):
 *  - Descends smoothly from high skyward altitude under a silver parachute canopy with a tall glowing beacon column.
 *  - Emits an audible/AI-hearing sponsor chime upon deployment & touchdown so nearby tributes converge to contest it.
 *  - On touchdown, collapses canopy and spawns 2-3 high-value ground-snapped ALootPickupActor supplies
 * deterministically.
 */
UCLASS()
class CORNUCOPIA_API ASponsorParachuteActor : public AActor
{
	GENERATED_BODY()

public:
	static constexpr float DropStartAltitudeCm = 7200.0f; // 72 m overhead
	static constexpr float DescentSpeedCmPerSec = 420.0f;
	static constexpr float ChimeHearingRadiusCm = 14000.0f; // 140 m audible / AI hearing chime

	ASponsorParachuteActor();

	virtual void Tick(float DeltaSeconds) override;

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Gamemaker")
	void InitializeSponsorDrop(const FVector& InTargetGroundLocation, int32 InDropSeed,
	                           float InPostLandBeaconDurationSeconds = 45.0f);

	/** Immediately finishes descent and spawns contested loot supplies (used by headless verification). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Gamemaker")
	int32 ForceTouchdownAndSpawnSupplies();

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	bool HasLanded() const { return bHasLanded; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	float GetEstimatedSecondsToLanding() const
	{
		if (bHasLanded)
		{
			return 0.0f;
		}
		const float AltRem = FMath::Max(0.0f, static_cast<float>(GetActorLocation().Z - TargetGroundLocation.Z));
		return AltRem / FMath::Max(1.0f, DescentSpeedCmPerSec);
	}

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	FVector GetTargetGroundLocation() const { return TargetGroundLocation; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	int32 GetSpawnedSupplyCount() const { return SpawnedSupplies.Num(); }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	bool HasEmittedSponsorChime() const { return bSponsorChimeEmitted; }

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|Gamemaker")
	FOnSponsorDropLanded OnSponsorDropLanded;

private:
	void BuildVisualComponents();
	void EmitSponsorChime(const FVector& Location);
	void CompleteTouchdown();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Gamemaker",
	          meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USceneComponent> RootScene;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Gamemaker",
	          meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UDynamicMeshComponent> CanisterMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Gamemaker",
	          meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UDynamicMeshComponent> ParachuteMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Gamemaker",
	          meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UDynamicMeshComponent> SkyBeaconMesh;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> SolidMaterials;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BeaconMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BeaconCoreMaterial;

	UPROPERTY(Transient)
	TArray<TWeakObjectPtr<ALootPickupActor>> SpawnedSupplies;

	FVector TargetGroundLocation = FVector::ZeroVector;
	int32 DropSeed = 1001;
	float PostLandBeaconDurationSeconds = 45.0f;
	float ElapsedSeconds = 0.0f;
	float TimeSinceLandedSeconds = 0.0f;
	bool bInitialized = false;
	bool bHasLanded = false;
	bool bSponsorChimeEmitted = false;
};
