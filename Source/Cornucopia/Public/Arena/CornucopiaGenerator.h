#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/CornucopiaTypes.h"
#include "Data/CornucopiaDataRows.h"
#include "CornucopiaGenerator.generated.h"

class ALootPickupActor;
class UArenaWaypointGraph;
class UDataTable;
class UDynamicMeshComponent;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UStaticMesh;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnCornucopiaGenerated, const FString&, ArchetypeRowName, const FString&,
                                               LootManifestHash, int32, SpawnedLootCount);

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FStairEntrywayInfo
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena")
	FVector BottomEntryLocation = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena")
	FVector TopLandingLocation = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena")
	FVector InwardDir2D = FVector::ForwardVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena")
	float StairWidthCm = 280.0f;
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FInteriorPedestalInfo
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena")
	FVector2D CenterWorldXY = FVector2D::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena")
	float TopRadiusCm = 76.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena")
	float FootprintHalfExtentCm = 80.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena")
	float TopWorldZ = 110.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena")
	float YawDegrees = 0.0f;
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FSpireFootprintInfo
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena")
	FVector2D OriginWorldXY = FVector2D::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena")
	FVector2D RadialDir2D = FVector2D(1.0f, 0.0f);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena")
	FVector2D TangentDir2D = FVector2D(0.0f, 1.0f);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena")
	float MinRadialCm = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena")
	float MaxRadialCm = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena")
	float MinTangentCm = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena")
	float MaxTangentCm = 0.0f;
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FSpawnedLootRecord
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Loot")
	int32 SlotIndex = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Loot")
	FName ItemID = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Loot")
	FName LootTier = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Loot")
	int32 Quantity = 1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Loot")
	FVector WorldLocation = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Loot")
	float YawDegrees = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Loot")
	FVector HalfExtentCm = FVector(16.0f, 16.0f, 10.0f);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Loot")
	float GroundSnapGapCm = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Loot")
	TWeakObjectPtr<ALootPickupActor> PickupActor;
};

/**
 * Runtime procedural Cornucopia structure and mode-scaled loot generator (Stage 2 / M1.02):
 *  - Reads DT_CornucopiaArchetypes and DT_Items (with deterministic fallbacks)
 *  - Selects 1 of 5 parameterized Cornucopia archetypes deterministically via UCornucopiaRNGSubsystem
 *    (Cornucopia RNG channel isolated from Loot RNG channel)
 *  - Generates all 5 shelter structures procedurally with UDynamicMeshComponent + cover/pedestal geometry
 *    (batched via ISM when optional static meshes are supplied, or single-draw-call UDynamicMeshComponent)
 *  - Strictly gates generation behind [M1.01] UArenaGeneratorSubsystem 64/64 terrain collision completion
 *  - Spawns mode-scaled distance-tiered ALootPickupActor instances (1.0x = 42 Standard24 / 1.8x = 76 QuarterQuell48)
 *    validated via two-phase ECC_WorldStatic downward surface snap + 4-corner overhang check + overlap/clearance
 *    spiral search (up to 8 deterministic +45 cm offsets), guaranteeing 0 floating (> 5 cm) or intersecting items
 *  - Computes deterministic SHA-256 LootManifestHash and logs telemetry to UCornucopiaTelemetrySubsystem
 *  - Exposes the opening-rush reservation ledger (max 2 tributes per loot slot) for [M3.02] AI
 */
UCLASS()
class CORNUCOPIA_API ACornucopiaGenerator : public AActor
{
	GENERATED_BODY()

public:
	// Interior-only loot ring fractions relative to the active Star Plinth's walkable valley radius:
	//   Center (Gold): deep-plum inner sanctuary beneath the spires (+ recorded interior supply pedestals)
	//   Mid    (Cyan): inner chamber floor ring inside the spire perimeter
	//   Outer  (Copper): open star-plinth perimeter deck & spire-valley alcove bays (strictly outside spire bases)
	static constexpr float CenterRingMinFraction = 0.06f;
	static constexpr float CenterRingMaxFraction = 0.44f;
	static constexpr float MidRingMinFraction = 0.42f;
	static constexpr float MidRingMaxFraction = 0.72f;
	static constexpr float OuterRingMinFraction = 0.68f;
	static constexpr float OuterRingMaxFraction = 0.96f;
	static constexpr float PlinthEdgeSafetyInsetCm = 28.0f;
	static constexpr float DeckTraceStartAbovePlinthCm = 140.0f;
	static constexpr float DeckSurfaceZToleranceCm = 12.0f;
	static constexpr float PedestalSurfaceZToleranceCm = 6.0f;
	static constexpr float SpireExclusionMarginCm = 28.0f;
	static constexpr float PedestalSideExclusionMarginCm = 18.0f;
	static constexpr float MaxAllowedGroundGapCm = 5.0f;
	static constexpr float CornerOverhangToleranceCm = 4.5f;
	static constexpr float LootClearanceMarginCm = 8.0f;
	static constexpr float SpiralStepCm = 45.0f;
	static constexpr int32 MaxSpiralOffsets = 8;
	static constexpr int32 MaxInteriorFallbackAttempts = 24;
	static constexpr int32 MaxFullDeckFallbackAttempts = 64;
	static constexpr int32 MaxReservationsPerItem = 2;

	ACornucopiaGenerator();

	/**
	 * Deterministic entry point for match generation:
	 * Selects 1 of 5 archetypes from DT_CornucopiaArchetypes using ECornucopiaRNGChannel::Cornucopia,
	 * then calls GenerateStructure. If [M1.01] UArenaGeneratorSubsystem terrain collision is still cooking,
	 * defers execution automatically to UArenaGeneratorSubsystem::OnArenaReady.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Arena")
	bool GenerateForMatch(int32 MatchSeed, EMatchMode Mode);

	/**
	 * Direct C++ contract (§3 M1): builds the specified Cornucopia archetype shelter, cover/pedestals,
	 * and mode-scaled ground-snapped loot rings, then computes and logs LootManifestHash.
	 * Returns false if [M1.01] terrain chunks exist and have not finished Chaos collision cooking.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Arena")
	bool GenerateStructure(const FCornucopiaArchetypeRow& ArchetypeRow, EMatchMode Mode);

	/** Destroys spawned ALootPickupActor instances, clears procedural meshes, and resets reservation ledger. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Arena")
	void ClearGeneratedCornucopia();

	/** Optional DataTable overrides prior to generation. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Arena")
	void SetArchetypesDataTable(UDataTable* InTable) { ArchetypesDataTable = InTable; }

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Arena")
	void SetItemsDataTable(UDataTable* InTable) { ItemsDataTable = InTable; }

	/** Optional material overrides for procedural DynamicMesh components. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Arena")
	void SetStructureMaterial(UMaterialInterface* InMaterial) { StructureMaterial = InMaterial; }

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Arena")
	void SetCoverMaterial(UMaterialInterface* InMaterial) { CoverMaterial = InMaterial; }

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Arena")
	void SetLootVisualMaterial(UMaterialInterface* InMaterial) { LootVisualMaterial = InMaterial; }

	/** Optional static meshes to enable HISM/ISM batching for cover blocks and pedestals. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Arena")
	void SetCoverStaticMesh(UStaticMesh* InMesh) { CoverStaticMesh = InMesh; }

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Arena")
	void SetPedestalStaticMesh(UStaticMesh* InMesh) { PedestalStaticMesh = InMesh; }

	/** Opening-rush reservation ledger (Failure Mode #3: max 2 bots per loot item). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Loot")
	bool TryReserveLootItem(int32 LootSlotIndex, int32 TributeId);

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Loot")
	void ReleaseLootReservation(int32 LootSlotIndex, int32 TributeId);

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Loot")
	void ReleaseAllReservationsForTribute(int32 TributeId);

	/** Releases all reservations held on a slot (invoked automatically when the pickup is consumed). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Loot")
	void ClearReservationsForSlot(int32 LootSlotIndex);

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Loot")
	int32 GetReservationCount(int32 LootSlotIndex) const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Loot")
	int32 GetMaxActiveReservationsAcrossAllSlots() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Loot")
	ALootPickupActor* FindLootActorBySlotIndex(int32 LootSlotIndex) const;

	/**
	 * Queries and atomically reserves the best available unconsumed Cornucopia loot slot (< MaxReservationsPerItem)
	 * for TributeId, scoring weapons/consumables/distance/risk deterministically without deadlocking the Star Plinth.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Loot")
	bool TryReserveBestAvailableLoot(int32 TributeId, const FVector& BotLocation, float RiskTolerance,
	                                 bool bNeedsWeapon, bool bNeedsConsumable, int32& OutSlotIndex,
	                                 ALootPickupActor*& OutLootActor);

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	bool IsGenerated() const { return bIsGenerated; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	bool IsWaitingForArenaReady() const { return bPendingArenaReady; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	const FString& GetSelectedArchetypeRowName() const { return SelectedArchetypeRowName; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	ECornucopiaArchetype GetSelectedArchetype() const { return ActiveArchetypeRow.Archetype; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	const FCornucopiaArchetypeRow& GetActiveArchetypeRow() const { return ActiveArchetypeRow; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Loot")
	const FString& GetLootManifestHash() const { return LootManifestHash; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Loot")
	int32 GetTargetLootSlotCount() const { return TargetLootSlotCount; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Loot")
	int32 GetSpawnedLootCount() const { return SpawnedLootRecords.Num(); }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Loot")
	int32 GetDroppedLootSlotCount() const { return DroppedLootSlotCount; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Loot")
	float GetMaxVerifiedGroundGapCm() const { return MaxVerifiedGroundGapCm; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	UDynamicMeshComponent* GetStructureMeshComponent() const { return StructureMeshComponent; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	UDynamicMeshComponent* GetCoverAndPedestalsMeshComponent() const { return CoverAndPedestalsMeshComponent; }

	const TArray<TObjectPtr<ALootPickupActor>>& GetSpawnedLootActors() const { return SpawnedLootActors; }
	const TArray<FSpawnedLootRecord>& GetSpawnedLootRecords() const { return SpawnedLootRecords; }
	const TArray<FStairEntrywayInfo>& GetStairEntryways() const { return StairEntryways; }
	const TArray<FInteriorPedestalInfo>& GetInteriorPedestals() const { return InteriorPedestals; }
	const TArray<FSpireFootprintInfo>& GetSpireFootprints() const { return SpireFootprints; }

	/** Returns true if WorldXY lies inside any recorded spire/petal/buttress horizontal footprint (expanded by margin).
	 */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	bool IsPointInsideAnySpireFootprint(const FVector2D& WorldXY, float ExtraMarginCm = 0.0f) const;

	/** Finds the recorded interior supply pedestal whose top surface contains WorldXY (with optional edge inset). */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	bool FindInteriorPedestalAtXY(const FVector2D& WorldXY, float InsetCm, FInteriorPedestalInfo& OutPedestal) const;

	/** Finds the nearest Cornucopia stair entryway centerline from FromWorldLocation for AI plinth routing. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	bool FindNearestStairEntryway(const FVector& FromWorldLocation, FStairEntrywayInfo& OutEntryway) const;

	/** Returns true if WorldLocation lies atop the Star Plinth walkable deck polygon (within deck Z band). */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	bool IsLocationOnWalkablePlinth(const FVector& WorldLocation) const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	float GetPlinthDeckWorldZ() const { return ActivePlinthBounds.PlinthDeckWorldZ; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	float GetPlinthOuterRadiusCm() const { return ActivePlinthBounds.OuterPointRadiusCm; }

	/** Clamps/projects WorldLocation onto the nearest walkable plinth deck floor point (for pedestal-top loot). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Arena")
	FVector ProjectToWalkablePlinthDeck(const FVector& WorldLocation) const;

	/** Forces Recast NavMesh octree update + dirty area rebuild across the full Cornucopia bounding box. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Arena")
	void ForceNavMeshConnectivityRebuild();

	/** Deterministically computes the scaled loot slot count for a given archetype row and match mode. */
	static void ComputeModeScaledRingCounts(const FCornucopiaArchetypeRow& ArchetypeRow, EMatchMode Mode,
	                                        int32& OutCenterCount, int32& OutMidCount, int32& OutOuterCount);

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|Arena")
	FOnCornucopiaGenerated OnCornucopiaGenerated;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	struct FNamedArchetypeEntry
	{
		FName RowName = NAME_None;
		FCornucopiaArchetypeRow Row;
	};

	struct FNamedItemEntry
	{
		FName ItemID = NAME_None;
		FItemDataRow Row;
	};

	struct FCoverBoxPlacement
	{
		FVector CenterLocal = FVector::ZeroVector;
		FVector HalfExtent = FVector(60.0f, 60.0f, 50.0f);
		float YawDegrees = 0.0f;
		FVector4f Color = FVector4f(0.42f, 0.40f, 0.36f, 1.0f);
		int32 MaterialSlot = 4;
		bool bIsPedestal = false;
	};

	struct FWalkablePlinthBounds
	{
		TArray<FVector2D> WalkablePolyWorldXY;
		float ValleyRadiusCm = 800.0f;
		float OuterPointRadiusCm = 1150.0f;
		float PlinthDeckWorldZ = 72.0f;
		float MinAllowedLootWorldZ = 50.0f;
		float MaxAllowedLootWorldZ = 182.0f;
	};

	UFUNCTION()
	void HandleArenaReady(const FString& ArenaLayoutHash, UArenaWaypointGraph* WaypointGraph);

	UFUNCTION()
	void HandleSpawnedLootConsumed(ALootPickupActor* PickupActor, AActor* CollectorActor);

	void UnbindFromArenaReady();
	bool IsTerrainCollisionReadyGateSatisfied() const;
	float SampleTerrainHeightOrZero(float WorldX, float WorldY) const;
	bool TraceTerrainGroundZ(float WorldX, float WorldY, float FallbackZ, float& OutGroundZ) const;
	float SampleMinGroundZOverFootprint(const FVector2D& CenterWorldXY, float HalfExtentX, float HalfExtentY,
	                                    float YawDeg, float FallbackZ) const;
	void ApplyProceduralMaterialsToMesh(UDynamicMeshComponent* MeshComp, UMaterialInterface* OverrideMaterial);
	void EnsureDataTablesLoaded();
	void LoadArchetypeEntries(TArray<FNamedArchetypeEntry>& OutEntries) const;
	void LoadItemEntries(TArray<FNamedItemEntry>& OutEntries) const;
	FNamedArchetypeEntry SelectArchetypeDeterministic(const TArray<FNamedArchetypeEntry>& Entries,
	                                                  FRandomStream& CornucopiaRng) const;

	void BuildProceduralArchetypeGeometry(const FCornucopiaArchetypeRow& ArchetypeRow, EMatchMode Mode,
	                                      float StructureYawDeg, FRandomStream& CornucopiaRng,
	                                      TArray<FVector2D>& OutPedestalAnchorsWorldXY);

	void PopulateLootRings(const FCornucopiaArchetypeRow& ArchetypeRow, EMatchMode Mode,
	                       const TArray<FVector2D>& PedestalAnchorsWorldXY, FRandomStream& LootRng);

	const FNamedItemEntry* RollWeightedItem(const TArray<const FNamedItemEntry*>& Pool, FRandomStream& LootRng) const;
	int32 RollItemQuantity(const FItemDataRow& ItemRow, FRandomStream& LootRng) const;

	bool TryFindValidGroundSnappedTransform(const FVector2D& InitialCandidateXY, float RingMinRadiusCm,
	                                        float RingMaxRadiusCm, const FVector& ItemHalfExtentCm, float DesiredYawDeg,
	                                        bool bAllowPedestal, FRandomStream& LootRng, FVector& OutSnappedLocation,
	                                        float& OutGroundSnapGapCm) const;

	bool EvaluateSingleGroundSnapCandidate(const FVector2D& CandidateXY, const FVector& ItemHalfExtentCm,
	                                       float DesiredYawDeg, bool bAllowPedestal, FVector& OutSnappedLocation,
	                                       float& OutGroundSnapGapCm) const;

	bool IsPointInsideWalkablePlinth(const FVector2D& WorldXY) const;
	bool IsItemFootprintInsidePedestalTop(const FVector2D& CandidateXY, const FVector& ItemHalfExtentCm,
	                                      float DesiredYawDeg, const FInteriorPedestalInfo& Pedestal,
	                                      float EdgeInsetCm = 3.0f) const;
	bool IsPointNearAnyInteriorPedestal(const FVector2D& WorldXY, float ExtraMarginCm) const;
	bool OverlapsExistingLoot(const FVector& CandidateCenter, const FVector& CandidateHalfExtentCm) const;
	FString ComputeLootManifestHash() const;
	void PushManifestToTelemetry() const;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UDynamicMeshComponent> StructureMeshComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UDynamicMeshComponent> CoverAndPedestalsMeshComponent;

	/** Invisible flush collision-only smooth stair ramp slopes (<= 32 deg) for snag-free NavMesh & CMC climbing. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UDynamicMeshComponent> StairRampCollisionComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInstancedStaticMeshComponent> CoverISMComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UInstancedStaticMeshComponent> PedestalISMComponent;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Data", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UDataTable> ArchetypesDataTable;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Data", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UDataTable> ItemsDataTable;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Visuals", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UMaterialInterface> StructureMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Visuals", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UMaterialInterface> CoverMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Visuals", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UMaterialInterface> LootVisualMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Visuals", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UStaticMesh> CoverStaticMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Visuals", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UStaticMesh> PedestalStaticMesh;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> ProceduralMaterials;

	UPROPERTY(Transient)
	TArray<TObjectPtr<ALootPickupActor>> SpawnedLootActors;

	UPROPERTY(Transient)
	TArray<FSpawnedLootRecord> SpawnedLootRecords;

	TMap<int32, TArray<int32>> LootReservationsBySlot;
	TArray<FStairEntrywayInfo> StairEntryways;
	TArray<FInteriorPedestalInfo> InteriorPedestals;
	TArray<FSpireFootprintInfo> SpireFootprints;

	FWalkablePlinthBounds ActivePlinthBounds;
	FCornucopiaArchetypeRow ActiveArchetypeRow;
	FString SelectedArchetypeRowName;
	FString LootManifestHash;
	int32 ActiveMatchSeed = 1001;
	EMatchMode ActiveMatchMode = EMatchMode::Standard24;
	float ActiveStructureYawDeg = 0.0f;
	int32 TargetLootSlotCount = 0;
	int32 DroppedLootSlotCount = 0;
	float MaxVerifiedGroundGapCm = 0.0f;
	bool bIsGenerated = false;

	bool bPendingArenaReady = false;
	bool bExplicitRowNameAssigned = false;
	int32 PendingMatchSeed = 1001;
	EMatchMode PendingMatchMode = EMatchMode::Standard24;
};
