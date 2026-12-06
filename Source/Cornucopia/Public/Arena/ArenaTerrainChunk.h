#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "ArenaTerrainChunk.generated.h"

class UBodySetup;
class UDynamicMeshComponent;
class UMaterialInterface;

/**
 * Single 128 m x 128 m terrain chunk (65 x 65 vertices, 2.0 m spacing)
 * backed by UDynamicMeshComponent with 4-channel RGBA vertex biome splats
 * and asynchronous Chaos complex-as-simple collision cooking.
 */
UCLASS()
class CORNUCOPIA_API AArenaTerrainChunk : public AActor
{
	GENERATED_BODY()

public:
	AArenaTerrainChunk();

	/** Grid coordinate within the 8x8 arena chunk grid ([0..7], [0..7]). */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	FIntPoint GetChunkCoord() const { return ChunkCoord; }

	/** Underlying dynamic mesh component for rendering and Chaos collision. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	UDynamicMeshComponent* GetDynamicMeshComponent() const { return DynamicMeshComponent; }

	/**
	 * Assigns a pre-built GeometryCore FDynamicMesh3 to this chunk, applies the optional
	 * master terrain material, and kicks off async Chaos complex-as-simple collision cooking.
	 */
	void InitializeChunkMesh(const FIntPoint& InChunkCoord, UE::Geometry::FDynamicMesh3&& InMesh,
	                         UMaterialInterface* InTerrainMaterial = nullptr);

	/**
	 * Polls whether the most recently requested Chaos complex-as-simple collision cook
	 * has completed and created a live physics state on the Game Thread.
	 */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	bool IsCollisionCooked() const;

	/** Refreshes cached collision-cook completion state; returns true on transition to cooked. */
	bool PollCollisionCookCompletion();

	/** Returns true once collision cook has been requested for the current mesh. */
	bool IsCollisionCookPending() const { return bCollisionCookRequested && !bCollisionCooked; }

private:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UDynamicMeshComponent> DynamicMeshComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena", meta = (AllowPrivateAccess = "true"))
	FIntPoint ChunkCoord = FIntPoint::ZeroValue;

	UPROPERTY(Transient)
	TWeakObjectPtr<UBodySetup> PreviousBodySetup;

	bool bCollisionCookRequested = false;
	bool bCollisionCooked = false;
};
