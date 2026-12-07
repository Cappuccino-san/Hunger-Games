#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Core/CornucopiaTypes.h"
#include "Data/CornucopiaDataRows.h"
#include "ArenaGeneratorSubsystem.generated.h"

class AArenaTerrainChunk;
class UArenaWaypointGraph;
class UDataTable;
class UMaterialInterface;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCornucopiaArenaReady, const FString&, ArenaLayoutHash,
                                             UArenaWaypointGraph*, WaypointGraph);

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FBiomeVoronoiSite
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena")
	FVector2D PositionCm = FVector2D::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena")
	EBiomeArchetype BiomeType = EBiomeArchetype::DensePineForest;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena")
	int32 VertexColorChannel = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena")
	float ElevationMinCm = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena")
	float ElevationMaxCm = 4200.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena")
	float NoiseFrequency = 0.0038f;
};

/**
 * Runtime procedural arena generator (Stage 1 & Stage 5 terrain/nav backbone):
 *  - Builds an 8 x 8 grid of 128 m x 128 m AArenaTerrainChunk actors (1024 m x 1024 m total, 65 x 65 verts/chunk)
 *  - Evaluates domain-warped 2D Voronoi biomes (DT_ArenaBiomes) around a flattened Cornucopia clearing
 *  - Carves seeded sinuous rivers/ravines and radial foot trails via UCornucopiaRNGSubsystem
 *  - Runs 512 x 512 BFS flood-fill from (0,0) and auto-carves spline land-bridges for any disconnected island
 *  - Computes seamless global edge normals across all chunk boundaries and 4-channel RGBA vertex splats
 *  - Builds all 64 FDynamicMesh3 meshes in parallel via ParallelFor and cooks Chaos collision asynchronously
 *  - Strictly gates UArenaWaypointGraph BFS reachability validation behind 64/64 collision-cook completion
 *  - Computes deterministic SHA-256 ArenaLayoutHash
 */
UCLASS()
class CORNUCOPIA_API UArenaGeneratorSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static constexpr int32 ChunksPerAxis = 8;
	static constexpr int32 TotalChunks = ChunksPerAxis * ChunksPerAxis;
	static constexpr float ChunkSizeCm = 12800.0f;       // 128 m per chunk
	static constexpr float ArenaSizeCm = 102400.0f;      // 1024 m x 1024 m total
	static constexpr float ArenaHalfExtentCm = 51200.0f; // [-512 m, +512 m]
	static constexpr int32 VertsPerChunkAxis = 65;       // 64 quads/chunk = 2.0 m spacing
	static constexpr int32 QuadsPerChunkAxis = 64;
	static constexpr float VertexSpacingCm = 200.0f;                              // 2.0 m vertex spacing
	static constexpr int32 GlobalGridDim = ChunksPerAxis * QuadsPerChunkAxis + 1; // 513
	static constexpr int32 MetaGridDim = ChunksPerAxis * QuadsPerChunkAxis;       // 512 (2.0 m/texel)
	static constexpr float WaterTableZCm = -220.0f;
	static constexpr float MaxWalkableSlopeDeg = 38.0f;
	static constexpr float MaxBridgeSlopeDeg = 28.0f;
	static constexpr float MaxWadableWaterDepthCm = 45.0f;

	// UWorldSubsystem / UTickableWorldSubsystem overrides
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override { return bWaitingForCollisionCook; }
	virtual bool IsTickableInEditor() const override { return false; }

	/**
	 * Generates the full 1024 m x 1024 m arena deterministically for (MatchSeed, Mode).
	 * Returns the deterministic 64-character SHA-256 ArenaLayoutHash.
	 * Asynchronous Chaos collision cooking runs immediately; OnArenaReady fires once all 64
	 * chunks finish cooking AND UArenaWaypointGraph BFS reachability validation completes.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Arena")
	FString GenerateArena(int32 MatchSeed, EMatchMode Mode);

	/** Destroys spawned terrain chunks and resets cached grids. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Arena")
	void ClearArena();

	/** Optional override for DT_ArenaBiomes before calling GenerateArena. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Arena")
	void SetBiomeDataTable(UDataTable* InBiomeTable) { BiomeDataTable = InBiomeTable; }

	/** Optional override for the master 4-channel RGBA vertex-splat terrain material. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Arena")
	void SetTerrainMasterMaterial(UMaterialInterface* InMaterial) { TerrainMasterMaterial = InMaterial; }

	/** True only after all 64 chunks finish async Chaos collision cooking AND WaypointGraph BFS passes. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	bool IsArenaReadyForSpawns() const { return bArenaReadyForSpawns; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	bool AreAllChunksCollisionCooked() const { return CookedChunkCount == TotalChunks && TotalChunks > 0; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	int32 GetCookedChunkCount() const { return CookedChunkCount; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	const FString& GetArenaLayoutHash() const { return ArenaLayoutHash; }

	/** Native-only accessor: Blueprint does not support uint32 return values. */
	uint32 GetHeightfieldCRC32() const { return HeightfieldQuantizedCRC32; }

	/** Blueprint-safe accessor exposing the quantized heightfield CRC32 losslessly as int64. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena", meta = (DisplayName = "Get Heightfield CRC32"))
	int64 GetHeightfieldCRC32ForBlueprint() const { return static_cast<int64>(HeightfieldQuantizedCRC32); }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	UArenaWaypointGraph* GetWaypointGraph() const { return WaypointGraph; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	float GetClearingRadiusCm() const { return ActiveClearingRadiusCm; }

	/**
	 * Deterministic local Hermite flattening pad (default 4 m radius, 0 deg slope, above water table)
	 * invoked by Stage 3 podium placement if a podium coordinate fails slope/water validation (§1.4).
	 */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Arena")
	bool FlattenLocalTerrainPad(const FVector2D& CenterWorldXY, float PadRadiusCm = 400.0f);

	/**
	 * Strict spawn gate for podiums, loot anchors, and biome pockets:
	 * returns true ONLY if all 64 chunks have finished collision cooking, UArenaWaypointGraph
	 * confirms BFS reachability from Cornucopia center (0,0), slope <= MaxSlopeDeg, and water depth <= 0.
	 */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	bool IsLocationValidForSpawn(const FVector& WorldLocation, float MaxSlopeDeg = 22.0f,
	                             bool bAllowShallowWater = false) const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	float SampleHeightAtWorldXY(float WorldX, float WorldY) const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	float SampleSlopeDegreesAtWorldXY(float WorldX, float WorldY) const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	float SampleWaterDepthAtWorldXY(float WorldX, float WorldY) const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	EBiomeArchetype SampleBiomeAtWorldXY(float WorldX, float WorldY) const;

	/** Returns true if (WorldX, WorldY) lies within any radial foot trail corridor + ExtraMarginCm. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	bool IsPointNearRadialTrail(float WorldX, float WorldY, float ExtraMarginCm = 350.0f) const;

	const TArray<FBiomeVoronoiSite>& GetVoronoiSites() const { return VoronoiSites; }
	const TArray<TObjectPtr<AArenaTerrainChunk>>& GetTerrainChunks() const { return TerrainChunks; }
	const TArray<uint8>& GetBiomeGrid512() const { return BiomeGrid512; }
	const TArray<uint8>& GetWalkabilityGrid512() const { return WalkabilityGrid512; }
	const TArray<float>& GetWaterDepthGrid512() const { return WaterDepthCm512; }

	/** Fired on the Game Thread once 64/64 chunks complete async Chaos collision cook and WaypointGraph BFS finishes.
	 */
	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|Arena")
	FOnCornucopiaArenaReady OnArenaReady;

private:
	struct FRiverSplinePath
	{
		TArray<FVector2D> PointsCm;
		float HalfWidthCm = 700.0f;
		float CarveDepthCm = 520.0f;
	};

	struct FTrailSplinePath
	{
		TArray<FVector2D> PointsCm;
		float HalfWidthCm = 240.0f;
	};

	void LoadBiomeDefinitions(TArray<FArenaBiomeRow>& OutBiomes) const;
	void GenerateVoronoiSites(const TArray<FArenaBiomeRow>& AvailableBiomes, FRandomStream& BiomeRng);
	void GenerateRiversAndTrails(FRandomStream& TerrainRng);
	void EvaluateBaseHeightfieldAndBiomes(FRandomStream& TerrainRng);
	void CarveRiversAndTrails();
	void ApplyCentralClearingFlatten();
	void RebuildWalkabilityAndWaterMetadata();
	int32 RunWalkabilityFloodFillAndBridgeIslands();
	void CarveLandBridgeSegment(const FIntPoint& StartCell, const FIntPoint& EndCell);
	void ComputeGlobalStitchedNormals();
	void BuildAndSpawnAllChunks();
	FString ComputeArenaLayoutHash(int32 MatchSeed, EMatchMode Mode);
	void FinalizePostCollisionCook();

	UPROPERTY(Transient)
	TObjectPtr<UDataTable> BiomeDataTable;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> TerrainMasterMaterial;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AArenaTerrainChunk>> TerrainChunks;

	UPROPERTY(Transient)
	TObjectPtr<UArenaWaypointGraph> WaypointGraph;

	UPROPERTY(Transient)
	TArray<FBiomeVoronoiSite> VoronoiSites;

	TArray<FRiverSplinePath> RiverPaths;
	TArray<FTrailSplinePath> TrailPaths;

	// 513 x 513 global vertex arrays (guarantees bit-identical positions, normals, and splats across chunk borders)
	TArray<float> GlobalHeightCm513;
	TArray<FVector3f> GlobalNormals513;
	TArray<FVector4f> GlobalSplatRGBA513;

	// 512 x 512 per-cell metadata (2.0 m / texel) for PCG masks, walkability, and water depth
	TArray<uint8> BiomeGrid512;
	TArray<float> WaterDepthCm512;
	TArray<float> SlopeDeg512;
	TArray<uint8> WalkabilityGrid512; // bit 0: walkable, bit 1: connected to center, bit 2: land-bridge carved

	int32 ActiveMatchSeed = 1001;
	EMatchMode ActiveMatchMode = EMatchMode::Standard24;
	float ActiveClearingRadiusCm = 6500.0f;
	float ActiveClearingApronCm = 3000.0f;
	uint32 HeightfieldQuantizedCRC32 = 0;
	FString ArenaLayoutHash;

	double GenerationStartTimeSec = 0.0;
	int32 CookedChunkCount = 0;
	bool bWaitingForCollisionCook = false;
	bool bArenaReadyForSpawns = false;
};
