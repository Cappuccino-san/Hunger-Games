#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Core/CornucopiaTypes.h"
#include "ArenaWaypointGraph.generated.h"

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FArenaWaypointNode
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena|Navigation")
	int32 NodeIndex = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena|Navigation")
	FIntPoint GridCoord = FIntPoint::ZeroValue;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena|Navigation")
	FVector WorldLocation = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena|Navigation")
	float SlopeDegrees = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena|Navigation")
	float WaterDepthCm = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena|Navigation")
	EBiomeArchetype Biome = EBiomeArchetype::DensePineForest;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena|Navigation")
	bool bWalkable = false;

	/** True only if BFS flood-fill from Cornucopia center (0,0) reached this node post-collision-cook. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena|Navigation")
	bool bReachableFromCenter = false;

	/** 8-connected neighbor node indices that are mutually walkable and slope-safe. */
	TArray<int32> Neighbors;
};

/**
 * Coarse 32 x 32 walkable waypoint graph (32 m spacing over the 1024 m x 1024 m arena)
 * baked strictly AFTER async Chaos terrain collision cooking completes.
 * Used for:
 *   1. Guaranteeing zero biome pockets, loot anchors, or podiums spawn on unreachable NavMesh islands.
 *   2. Tier-2 offscreen AI (>150 m) deterministic pathing at 1-2 Hz.
 */
UCLASS(BlueprintType)
class CORNUCOPIA_API UArenaWaypointGraph : public UObject
{
	GENERATED_BODY()

public:
	static constexpr int32 GraphResolution = 32;
	static constexpr float CellSpacingCm = 3200.0f;      // 32 m per coarse cell (32 * 32 m = 1024 m)
	static constexpr float ArenaHalfExtentCm = 51200.0f; // 512 m half-extent
	static constexpr float MaxWalkableSlopeDegrees = 38.0f;
	static constexpr float MaxWadableWaterDepthCm = 45.0f;

	/**
	 * Builds the 32 x 32 coarse graph by tracing against cooked Chaos terrain collision
	 * (ECC_WorldStatic), verifying slope <= 38 deg & water depth, and running BFS flood-fill
	 * from the Cornucopia center (0,0).
	 * Must only be invoked after all 64 AArenaTerrainChunk actors have completed collision cooking.
	 */
	bool BuildAndValidatePostCollisionCook(UWorld* World, const TArray<float>& HeightfieldCm513,
	                                       const TArray<float>& WaterDepthCm512, const TArray<uint8>& BiomeGrid512,
	                                       float MaxSlopeDeg = MaxWalkableSlopeDegrees,
	                                       float MaxWaterCm = MaxWadableWaterDepthCm);

	/** True once collision-gated bake & BFS flood-fill have completed. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena|Navigation")
	bool IsValidated() const { return bIsValidated; }

	/** Returns true iff the world location maps to a walkable node connected to Cornucopia center (0,0). */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena|Navigation")
	bool IsConnectedToCenter(const FVector& WorldLocation) const;

	/** Returns the nearest BFS-reachable node index to WorldLocation, or INDEX_NONE if unvalidated. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena|Navigation")
	int32 FindNearestReachableNode(const FVector& WorldLocation) const;

	/** Finds a coarse shortest path (BFS/A*) between two world locations across reachable nodes. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Arena|Navigation")
	bool FindPath(const FVector& StartWorld, const FVector& GoalWorld, TArray<FVector>& OutWaypoints) const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena|Navigation")
	int32 GetTotalWalkableNodeCount() const { return TotalWalkableNodes; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena|Navigation")
	int32 GetReachableNodeCount() const { return ReachableNodeCount; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena|Navigation")
	int32 GetUnreachableIslandNodeCount() const { return TotalWalkableNodes - ReachableNodeCount; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena|Navigation")
	int32 GetPhysicsTraceHitCount() const { return PhysicsTraceHitCount; }

	const TArray<FArenaWaypointNode>& GetNodes() const { return Nodes; }

	static FIntPoint WorldToGridCoord(const FVector& WorldLocation);
	static FVector GridCoordToWorldXY(const FIntPoint& Coord);
	static int32 GridCoordToIndex(int32 X, int32 Y) { return Y * GraphResolution + X; }

private:
	UPROPERTY(Transient)
	TArray<FArenaWaypointNode> Nodes;

	int32 CenterNodeIndex = INDEX_NONE;
	int32 TotalWalkableNodes = 0;
	int32 ReachableNodeCount = 0;
	int32 PhysicsTraceHitCount = 0;
	bool bIsValidated = false;
};
