#pragma once

#include "CoreMinimal.h"
#include "Core/CornucopiaTypes.h"
#include "Data/CornucopiaDataRows.h"
#include "GameFramework/Actor.h"
#include "ArenaHazardZoneActor.generated.h"

class UDynamicMeshComponent;
class UMaterialInstanceDynamic;
class USceneComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnZonePhaseChanged, int32, NewPhaseIndex, float, CurrentRadiusMeters,
                                               float, EdgeDamagePerSecond);

/**
 * Authoritative shrinking lethal perimeter & Quarter Quell toxic edge (§1.1 / §2.3 / [M3.04]):
 *  - Loads all 6 mode-specific collapse phases from DT_ZonePhases.csv (with UDataTable + verbatim C++ fallback)
 *    for both Standard24 and QuarterQuell48, collapsing monotonically to 0.0 m at exactly 1080.0 s (18 min hard cap).
 *  - Deterministically selects a walkable, center-connected final ring center via an isolated seeded sub-stream and
 *    smoothly nests CurrentCenterXY from (0,0) -> FinalRingCenterXY as radius shrinks.
 *  - Applies periodic GAS Damage.Hazard.Zone + State.InHazard (+ subtle Quarter Quell toxic edge build-up) to every
 *    living tribute outside the safe radius — including Player, Tier-0/1 AI, and Tier-2 offscreen AI.
 *  - Renders a translucent procedural vertical storm boundary curtain in PIE with zero blocking collision.
 */
UCLASS()
class CORNUCOPIA_API AArenaHazardZoneActor : public AActor
{
	GENERATED_BODY()

public:
	static constexpr float HardMatchCapSeconds = 1080.0f;
	static constexpr float InitialArenaRadiusMeters = 512.0f;
	static constexpr float HazardDamageTickIntervalSeconds = 0.50f;
	static constexpr float QuarterQuellEdgeToxicityPerSecond = 1.50f;
	static constexpr float PodiumDurationOffsetSeconds = 60.0f;

	AArenaHazardZoneActor();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	/** Loads all zone phase rows for InMode (UDataTable -> CSV -> verbatim C++ fallback), sorted by PhaseIndex. */
	static TArray<FZonePhaseRow> LoadZonePhasesForMode(EMatchMode InMode);

	/** Finds the active AArenaHazardZoneActor in World (fast lookup via GameState or TActorIterator). */
	static AArenaHazardZoneActor* FindActiveHazardZone(const UWorld* World);

	/** Initializes collapse curve, deterministic final ring center, and translucent PIE boundary wall. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Zone")
	void InitializeForMatch(int32 InMatchSeed, EMatchMode InMode);

	/**
	 * Evaluates phase index, current safe radius (m), current center, and edge DPS at an explicit zone timeline
	 * timestamp [0..1080+ s] (where 0..60 s = Phase 0 Podium, 60..1080 s = Active collapse).
	 */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Zone")
	void EvaluateZoneAtTime(float ZoneTimeSeconds, bool bLogTransitions = true);

	/** Forces the zone directly to the start of TargetPhaseIndex [0..5] (PIE console command & tests). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Zone")
	bool ForceZonePhase(int32 TargetPhaseIndex);

	/** Applies one immediate hazard DPS pulse (DeltaSeconds) to all living tributes outside the safe radius. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Zone")
	int32 ApplyHazardDamagePulse(float DeltaSeconds);

	// --- Live Spatial Queries (AI, EQS, Tier-2 Sim, HUD) ---
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Zone")
	bool IsLocationInsideSafeZone(const FVector& WorldLocation, float MarginCm = 0.0f) const;

	/** Signed 2D distance to the safe zone perimeter in meters (< 0 = safely inside, > 0 = outside in hazard). */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Zone")
	float GetSignedDistanceOutsideSafeZoneMeters(const FVector& WorldLocation) const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Zone")
	FVector GetCurrentSafeCenter() const { return CurrentSafeCenter; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Zone")
	FVector GetFinalRingCenter() const { return FinalRingCenter; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Zone")
	float GetCurrentSafeRadiusMeters() const { return CurrentSafeRadiusMeters; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Zone")
	float GetCurrentSafeRadiusCm() const { return CurrentSafeRadiusMeters * 100.0f; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Zone")
	float GetCurrentEdgeDPS() const { return CurrentEdgeDPS; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Zone")
	int32 GetCurrentPhaseIndex() const { return CurrentPhaseIndex; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Zone")
	float GetCurrentZoneTimeSeconds() const { return CurrentZoneTimeSeconds; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Zone")
	float GetPhaseTimeRemainingSeconds() const { return PhaseTimeRemainingSeconds; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Zone")
	float GetCurrentPhaseEndRadiusMeters() const { return CurrentPhaseEndRadiusMeters; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Zone")
	EMatchMode GetMatchMode() const { return MatchMode; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Zone")
	const TArray<FZonePhaseRow>& GetLoadedPhases() const { return ZonePhases; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Zone")
	FString FormatZoneSummary() const;

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|Zone")
	FOnZonePhaseChanged OnZonePhaseChanged;

private:
	void SelectDeterministicFinalRingCenter(int32 InMatchSeed);
	void BuildProceduralBoundaryWallMesh();
	void UpdateBoundaryWallTransform();
	void ClearAllHazardOverlaps();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Zone", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USceneComponent> RootScene;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Zone", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UDynamicMeshComponent> HazardWallMesh;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> HazardWallMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> HazardGroundRingMaterial;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Zone", meta = (AllowPrivateAccess = "true"))
	EMatchMode MatchMode = EMatchMode::Standard24;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Zone", meta = (AllowPrivateAccess = "true"))
	int32 MatchSeed = 1001;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Zone", meta = (AllowPrivateAccess = "true"))
	TArray<FZonePhaseRow> ZonePhases;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Zone", meta = (AllowPrivateAccess = "true"))
	FVector CurrentSafeCenter = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Zone", meta = (AllowPrivateAccess = "true"))
	FVector FinalRingCenter = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Zone", meta = (AllowPrivateAccess = "true"))
	int32 CurrentPhaseIndex = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Zone", meta = (AllowPrivateAccess = "true"))
	float CurrentZoneTimeSeconds = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Zone", meta = (AllowPrivateAccess = "true"))
	float CurrentSafeRadiusMeters = InitialArenaRadiusMeters;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Zone", meta = (AllowPrivateAccess = "true"))
	float CurrentPhaseEndRadiusMeters = InitialArenaRadiusMeters;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Zone", meta = (AllowPrivateAccess = "true"))
	float CurrentEdgeDPS = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Zone", meta = (AllowPrivateAccess = "true"))
	float PhaseTimeRemainingSeconds = 60.0f;

	bool bInitialized = false;
	bool bUsingManualTimeOverride = false;
	float ManualTimeOverrideSeconds = 0.0f;
	float DamagePulseAccumulator = 0.0f;
	int32 LastLoggedPhaseIndex = INDEX_NONE;
};
