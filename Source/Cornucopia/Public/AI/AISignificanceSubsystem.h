#pragma once

#include "CoreMinimal.h"
#include "Character/InventoryComponent.h"
#include "Core/CornucopiaTypes.h"
#include "GameplayTagContainer.h"
#include "Subsystems/WorldSubsystem.h"
#include "AISignificanceSubsystem.generated.h"

class ATributeCharacter;
class UArenaWaypointGraph;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnTributeAITierChanged, ATributeCharacter*, Tribute,
                                               EAISignificanceTier, OldTier, EAISignificanceTier, NewTier);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FOnGlobalCannonElimination, int32, VictimTributeId, int32,
                                              AttackerTributeId, FVector, DeathLocation, int32, RemainingAliveCount);

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FAISignificanceRecord
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI")
	TWeakObjectPtr<ATributeCharacter> Tribute;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI")
	int32 TributeId = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI")
	EAISignificanceTier CurrentTier = EAISignificanceTier::Tier0_Full60Hz;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI")
	float DistanceToViewerCm = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI")
	int32 CurrentWaypointNodeIndex = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI")
	int32 GoalWaypointNodeIndex = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI")
	int32 CurrentPathStepIndex = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI")
	float OffscreenCombatCooldown = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI")
	float PendingTier2SimTime = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI")
	bool bTierAppliedOnce = false;

	TArray<FVector> PlannedWaypoints;
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FAISignificanceStats
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI")
	int32 TotalRegisteredBots = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI")
	int32 LivingBots = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI")
	int32 Tier0Count = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI")
	int32 Tier1Count = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI")
	int32 Tier2Count = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI")
	int32 TotalHysteresisTransitions = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI")
	int32 TotalWakeGroundSnaps = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI")
	float LastWakeGroundGapCm = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI")
	int32 TotalOffscreenEncounters = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI")
	int32 TotalOffscreenEliminations = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI")
	int32 TotalAftermathLootSpawned = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI")
	float LastUpdateTiersMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI")
	float LastTier2SimMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI")
	FVector LastViewerLocation = FVector::ZeroVector;
};

/**
 * 3-Tier AI Significance & Abstracted Offscreen Simulation Subsystem (§1.5 #2 / §2.4 / [M3.01]):
 *  - Dynamically partitions all living AI tributes (23 in Standard24 / 47 in QuarterQuell48) around the active
 *    player or spectator camera:
 *      * Tier 0 (Full Sim, 60 Hz): Nearest 8 living bots within <= 150 m — full CMC, full SkeletalMesh/PoseSearch
 *        tick, full BT/EQS, active UNavigationInvokerComponent.
 *      * Tier 1 (Reduced Sim, 10 Hz): Ranks 9-18 within <= 150 m (or held < 175 m by hysteresis) — 10 Hz throttled
 *        CMC/AI tick cadence, AnimLOD1 (ForcedLOD=2 + UpdateRateOptimizations), active UNavigationInvokerComponent.
 *      * Tier 2 (Abstracted Offscreen Sim, 1-2 Hz): Remaining bots (> 150 m, up to 29 bots in QuarterQuell48) —
 *        disables CMC, SkeletalMesh, actor, AI brain, and NavInvoker ticks while preserving ATributeCharacter,
 *        UTributeAbilitySystemComponent, UTributeTokenComponent, and UInventoryComponent in memory.
 *  - Boundary hysteresis: promotes Tier 2 -> Tier 1 at <= 150 m, demotes Tier 1 -> Tier 2 at >= 175 m.
 *  - Clean ground-snap wake-up: downward ECC_WorldStatic trace snaps waking bots flush onto cooked terrain.
 *  - Abstracted Tier-2 offscreen simulation at 2 Hz: deterministic UArenaWaypointGraph traversal + deterministic
 *    RNG combat routed through GAS UExecCalc_CombatDamage, triggering real State.Dead, GameMode/GameState
 *    elimination notifications, global cannon/telemetry events, and ground-snapped aftermath loot packs.
 */
UCLASS()
class CORNUCOPIA_API UAISignificanceSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// §1.5 #2 & §2.4 Strict 48-Tribute AI LOD Budgets
	static constexpr int32 MaxTier0Bots = 8;
	static constexpr int32 MaxTier1Bots = 10;
	static constexpr float Tier1PromoteDistanceCm = 15000.0f; // 150 m
	static constexpr float Tier1DemoteDistanceCm = 17500.0f;  // 175 m (25 m hysteresis deadband)

	static constexpr float Tier0TickIntervalSeconds = 0.0f;  // 60 Hz (every frame)
	static constexpr float Tier1TickIntervalSeconds = 0.10f; // 10 Hz
	static constexpr float Tier2SimStepSeconds = 0.50f;      // 2 Hz deterministic offscreen step
	static constexpr int32 Tier2BotsPerSlice = 3;          // Cap round-robin Tier-2 bots/frame (fractional 2 Hz budget)
	static constexpr int32 MaxTier2EncountersPerFrame = 1; // Cap offscreen combat resolutions per frame
	static constexpr int32 MaxAftermathLootSpawnsPerFrame = 1; // Strictly <= 1 offscreen aftermath loot actor/frame

	static constexpr float Tier2TravelSpeedCmPerSec = 380.0f;
	static constexpr float Tier2EncounterRadiusCm = 4800.0f; // 48 m (~1.5 coarse graph cells)
	static constexpr float Tier2CombatCooldownSeconds = 1.75f;
	static constexpr float WakeGroundClearanceCm = 2.0f;

	// UWorldSubsystem / UTickableWorldSubsystem overrides
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override { return TrackedBots.Num() > 0; }
	virtual bool IsTickableInEditor() const override { return false; }

	/** Registers an AI tribute for 3-tier distance LOD & Tier-2 offscreen simulation. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI")
	void RegisterAITribute(ATributeCharacter* Tribute);

	/** Unregisters an AI tribute cleanly (called automatically on EndPlay). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI")
	void UnregisterAITribute(ATributeCharacter* Tribute);

	/** Destroys all subsystem-spawned test/match bots and resets bookkeeping. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI")
	void ClearAllTrackedBots(bool bDestroyActors = false);

	/**
	 * Core §3 M3 C++ contract:
	 * Ranks all living registered bots by 2D distance to ViewerLocation, enforces 8 Tier-0 / 10 Tier-1 / rest Tier-2
	 * with 150 m / 175 m hysteresis + ground-snap wake-up, and ticks Tier-2 offscreen graph traversal & RNG combat.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI")
	void UpdateTiers(const FVector& ViewerLocation, float DeltaTime);

	/** Explicitly seeds the subsystem's isolated AI RNG stream (defaults to UCornucopiaRNGSubsystem MatchSeed). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI")
	void InitializeAIRNG(int32 MatchSeed);

	/** Optional viewer override for headless tests / spectator testing. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI")
	void SetViewerLocationOverride(const FVector& OverrideLocation);

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI")
	void ClearViewerLocationOverride();

	/** Spawns Count AI tributes (default 23 or 47 from MatchMode if Count <= 0) for PIE or headless verification. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI")
	int32 SpawnBotTributes(int32 BotCount = 0, bool bDistributeAcrossArena = true);

	/** Forces one immediate deterministic Tier-2 offscreen simulation step (graph traversal + RNG combat). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI")
	void ForceStepTier2OffscreenSim(float StepSeconds = 0.50f);

	/** Queues a fallen Tier-2 tribute's aftermath loot drops for rate-limited (<= 1 actor/frame) spawning. */
	int32 EnqueueAftermathLoot(ATributeCharacter* Victim, const FVector& DeathLocation, int32 MaxDroppedActors = 3);

	/** True while ExecuteOffscreenStrike is running so HandleOutOfHealth defers aftermath drops to scavenge-first flow.
	 */
	bool IsExecutingOffscreenStrike() const { return bExecutingOffscreenStrike; }

	/** Ground-snaps a waking tribute cleanly onto cooked ECC_WorldStatic terrain (zero floating / subterranean clip).
	 */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI")
	bool GroundSnapTributeToTerrain(ATributeCharacter* Tribute, float& OutMeasuredGapCm) const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI")
	EAISignificanceTier GetTributeTier(const ATributeCharacter* Tribute) const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI")
	const FAISignificanceStats& GetStats() const { return CachedStats; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI")
	FString FormatTierSummary() const;

	const TArray<FAISignificanceRecord>& GetTrackedRecords() const { return TrackedBots; }

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|AI")
	FOnTributeAITierChanged OnTributeTierChanged;

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|AI")
	FOnGlobalCannonElimination OnGlobalCannonElimination;

private:
	struct FPendingAftermathLootDrop
	{
		FVector DeathLocation = FVector::ZeroVector;
		FInventoryItemSlot ItemSlot;
		int32 DropIndex = 0;
		int32 TotalDrops = 1;
		TWeakObjectPtr<AActor> IgnoredVictim;
	};

	FVector ResolveActiveViewerLocation() const;
	void EnsureAIRNGInitialized();
	void ApplyTierToTribute(FAISignificanceRecord& Record, EAISignificanceTier NewTier, bool bForceApply);
	void StepTier2OffscreenSimulation(float StepSeconds);
	void StepTier2OffscreenSlice(float DeltaTime);
	void StepTier2BotGraphMovement(FAISignificanceRecord& Record, const UArenaWaypointGraph* WaypointGraph,
	                               float SafeZoneRadiusCm, float StepSeconds);
	void ResolveTier2OffscreenCombat(float StepSeconds);
	void ResolveTier2OffscreenCombatForSubset(const TArray<int32>& SliceIndices, const TArray<int32>& AllTier2Indices,
	                                          int32 MaxEncounters);
	int32 DrainPendingAftermathLootQueue(int32 MaxSpawns);
	float ComputeOffscreenCombatRating(const ATributeCharacter* Tribute) const;
	void ExecuteOffscreenStrike(ATributeCharacter* Attacker, ATributeCharacter* Defender);
	void HandleOffscreenElimination(ATributeCharacter* Attacker, ATributeCharacter* Victim,
	                                const FGameplayTag& DamageTag);
	float ResolveCurrentSafeZoneRadiusCm() const;
	FVector ResolveCurrentSafeZoneCenter() const;
	int32 PickDeterministicWaypointGoal(const UArenaWaypointGraph* WaypointGraph, int32 CurrentNodeIdx,
	                                    const FVector& SafeZoneCenter, float SafeZoneRadiusCm);

	UPROPERTY(Transient)
	TArray<FAISignificanceRecord> TrackedBots;

	TArray<FPendingAftermathLootDrop> PendingAftermathLootQueue;

	FAISignificanceStats CachedStats;
	FRandomStream OffscreenAIRng;
	int32 SeededMatchSeed = INDEX_NONE;
	bool bAIRNGInitialized = false;
	bool bExecutingOffscreenStrike = false;

	int32 Tier2SliceCursor = 0;
	float Tier2BotStepBudget = 0.0f;
	float Tier2SimAccumulator = 0.0f;
	bool bHasViewerLocationOverride = false;
	FVector ViewerLocationOverride = FVector::ZeroVector;
};
