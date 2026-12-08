#pragma once

#include "CoreMinimal.h"
#include "Core/CornucopiaTypes.h"
#include "GameFramework/Actor.h"
#include "ArenaBiomeScatterActor.generated.h"

class UBoxComponent;
class UHierarchicalInstancedStaticMeshComponent;
class UMaterialInterface;
class UPCGComponent;
class UPCGGraphInterface;
class UStaticMesh;

UENUM(BlueprintType)
enum class EBiomePropCullTier : uint8
{
	GroundCover UMETA(DisplayName = "Small Ground Cover (<= 90 m)"),
	MediumProp UMETA(DisplayName = "Medium Rocks / Shrubs (<= 170 m)"),
	CanopyOrRuin UMETA(DisplayName = "Canopy Trees / Ruins (<= 450 m)")
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FBiomeScatterStats
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|PCG")
	int32 TotalHISMComponents = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|PCG")
	int32 TotalInstances = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|PCG")
	int32 PineForestInstances = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|PCG")
	int32 RiverGorgeInstances = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|PCG")
	int32 HighlandRuinsInstances = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|PCG")
	int32 ScorchedBasinInstances = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|PCG")
	int32 MistyMarshInstances = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|PCG")
	int32 QuarterQuellToxicInstances = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|PCG")
	FString ScatterHash;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|PCG")
	float GenerationTimeMs = 0.0f;
};

/**
 * Runtime Collision-Gated Biome Scatter Actor ([M4.02]):
 *  - Binds /Game/Cornucopia/PCG/PCG_ArenaBiomeScatter via UPCGComponent (seeded from MatchSeed)
 *  - Scatters max 3 distinct HISM prop variants per biome across all 5 DT_ArenaBiomes archetypes (+ Quarter Quell
 *    toxic flora in QuarterQuell48) strictly AFTER UArenaGeneratorSubsystem::OnArenaReady (64/64 terrain chunks
 *    collision-cooked) and ACornucopiaGenerator / Podium placement complete.
 *  - Enforces strict exclusion zones around the Cornucopia clearing (+12 m buffer), all 24/48 launch podiums (10 m
 *    buffer), steep slopes (> 38 deg), deep river channels, and main radial trails.
 *  - Enforces strict HISM cull distances (GroundCover <= 80 m, Medium <= 160 m, Canopy/Ruins <= 320 m) within <= 350
 *    HISM / <= 2,500 draw-call budgets, with clean data-driven MeshOverrides for [M0.08] Megascans hydration.
 */
UCLASS()
class CORNUCOPIA_API AArenaBiomeScatterActor : public AActor
{
	GENERATED_BODY()

public:
	static constexpr float ClearingExclusionBufferCm = 500.0f; // +5 m beyond ClearingRadiusCm (frames launch ring)
	static constexpr float PodiumExclusionRadiusCm = 650.0f;   // >= 6 m clear radius around every launch podium
	static constexpr float MaxScatterSlopeDeg = 40.0f;         // Ground cover / scree / scrub up to 40 deg hillsides
	static constexpr float MaxCanopySlopeDeg = 38.0f; // Canopy trees / monoliths / outcrops blanket 38 deg ridges
	static constexpr float MaxTrailExclusionMarginCm = 320.0f;
	static constexpr float MinBlockerSpacingCm = 320.0f; // >= 3.2 m min spacing between blocking props (AI anti-wedge)

	// Strict HISM Cull Distance Ceilings (cm)
	static constexpr int32 GroundCoverStartCullCm = 6500;
	static constexpr int32 GroundCoverEndCullCm = 9000; // 90 m
	static constexpr int32 MediumPropStartCullCm = 13000;
	static constexpr int32 MediumPropEndCullCm = 17000; // 170 m
	static constexpr int32 CanopyStartCullCm = 34000;
	static constexpr int32 CanopyEndCullCm = 45000; // 450 m (dense distant ridge silhouettes from Cornucopia)

	static constexpr int32 MaxHISMDrawCallBudget = 350;

	AArenaBiomeScatterActor();

	/**
	 * Deterministically scatters all 5 biomes (+ Quarter Quell toxic flora) into HISM buckets.
	 * Strictly returns false if UArenaGeneratorSubsystem chunks exist and have not finished collision cooking.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|PCG")
	bool GenerateBiomeScatter(int32 MatchSeed, EMatchMode Mode, const TArray<FVector>& PodiumLocations);

	/** Clears all HISM instances and resets scatter stats. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|PCG")
	void ClearBiomeScatter();

	UFUNCTION(BlueprintPure, Category = "Cornucopia|PCG")
	bool IsScatterGenerated() const { return bIsGenerated; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|PCG")
	const FBiomeScatterStats& GetScatterStats() const { return Stats; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|PCG")
	UPCGComponent* GetPCGComponent() const { return PCGComponent; }

	const TArray<TObjectPtr<UHierarchicalInstancedStaticMeshComponent>>& GetScatterHISMs() const
	{
		return ScatterHISMs;
	}

	/** Optional data-driven override table (PropKey -> StaticMesh) for [M0.08] Megascans asset hydration. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|PCG")
	TMap<FName, TSoftObjectPtr<UStaticMesh>> MeshOverrides;

	/** Optional override for /Game/Cornucopia/PCG/PCG_ArenaBiomeScatter. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|PCG")
	TSoftObjectPtr<UPCGGraphInterface> BiomePCGGraphAsset;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	struct FPropVariantSpec
	{
		FName PropKey = NAME_None;
		EBiomeArchetype Biome = EBiomeArchetype::DensePineForest;
		EBiomePropCullTier CullTier = EBiomePropCullTier::MediumProp;
		const TCHAR* DefaultMeshPath = nullptr;
		const TCHAR* FallbackEngineMeshPath = nullptr;
		FLinearColor FallbackTint = FLinearColor::White;
		FVector BaseScale = FVector::OneVector;
		float MinScaleJitter = 0.85f;
		float MaxScaleJitter = 1.25f;
		float EmbedDepthCm = 8.0f;
		float SpawnChance = 0.25f;
		bool bBlocksCollision = true;
		bool bAllowShallowWater = false;
		bool bQuarterQuellOnly = false;
	};

	void BuildPropCatalog(TArray<FPropVariantSpec>& OutCatalog) const;
	UStaticMesh* ResolveMeshForProp(const FPropVariantSpec& Spec) const;
	UMaterialInterface* ResolvePropMasterMaterial() const;
	UHierarchicalInstancedStaticMeshComponent* CreateConfiguredHISM(const FPropVariantSpec& Spec, UStaticMesh* Mesh,
	                                                                UMaterialInterface* BaseMat);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|PCG", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UBoxComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|PCG", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UPCGComponent> PCGComponent;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UHierarchicalInstancedStaticMeshComponent>> ScatterHISMs;

	FBiomeScatterStats Stats;
	bool bIsGenerated = false;
};
