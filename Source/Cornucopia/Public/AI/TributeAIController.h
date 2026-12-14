#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "Arena/CornucopiaGenerator.h"
#include "Core/CornucopiaTypes.h"
#include "Perception/AIPerceptionTypes.h"
#include "TributeAIController.generated.h"

class ACornucopiaGenerator;
class ALootPickupActor;
class ATributeCharacter;
class UAIPerceptionComponent;
class UAISenseConfig_Hearing;
class UAISenseConfig_Sight;
class UBehaviorTree;
class UBlackboardData;

UENUM(BlueprintType)
enum class ETributeAITacticalState : uint8
{
	PodiumLocked UMETA(DisplayName = "Podium Locked"),
	OpeningRushLoot UMETA(DisplayName = "Opening Rush Loot"),
	OpeningFleePerimeter UMETA(DisplayName = "Opening Flee Perimeter"),
	CombatEngage UMETA(DisplayName = "Combat Engage"),
	SeekCoverOrFlee UMETA(DisplayName = "Seek Cover / Flee"),
	ConsumeSurvivalItem UMETA(DisplayName = "Consume Survival Item"),
	SeekWaterAndBoil UMETA(DisplayName = "Seek Water & Boil"),
	FieldCraft UMETA(DisplayName = "Field Craft"),
	ScavengeLoot UMETA(DisplayName = "Scavenge Loot"),
	MoveToSafeZone UMETA(DisplayName = "Move To Safe Zone"),
	InvestigateNoise UMETA(DisplayName = "Investigate Noise"),
	AmbushHold UMETA(DisplayName = "Ambush Hold")
};

namespace CornucopiaAIBlackboardKeys
{
inline const FName TacticalState(TEXT("TacticalState"));
inline const FName TargetEnemy(TEXT("TargetEnemy"));
inline const FName LastKnownThreatLocation(TEXT("LastKnownThreatLocation"));
inline const FName HasThreat(TEXT("HasThreat"));
inline const FName LastHeardNoiseLocation(TEXT("LastHeardNoiseLocation"));
inline const FName HasHeardNoise(TEXT("HasHeardNoise"));
inline const FName ReservedLootActor(TEXT("ReservedLootActor"));
inline const FName ReservedLootSlotIndex(TEXT("ReservedLootSlotIndex"));
inline const FName MoveDestination(TEXT("MoveDestination"));
inline const FName IsPodiumLocked(TEXT("IsPodiumLocked"));
inline const FName IsOpeningRushActive(TEXT("IsOpeningRushActive"));
inline const FName WantsCornucopiaRush(TEXT("WantsCornucopiaRush"));
inline const FName RiskTolerance(TEXT("RiskTolerance"));
inline const FName HealthRatio(TEXT("HealthRatio"));
inline const FName HydrationRatio(TEXT("HydrationRatio"));
inline const FName BleedRate(TEXT("BleedRate"));
inline const FName OutsideSafeZone(TEXT("OutsideSafeZone"));
inline const FName PendingCraftRecipe(TEXT("PendingCraftRecipe"));
inline const FName PendingConsumeItem(TEXT("PendingConsumeItem"));
inline const FName HasWeapon(TEXT("HasWeapon"));
} // namespace CornucopiaAIBlackboardKeys

/**
 * Authoritative AIController for all 23 (Standard24) / 47 (QuarterQuell48) AI Tributes (§1.1 / §1.5 #3 / [M3.02]):
 *  - Configures UAIPerceptionComponent with UAISenseConfig_Sight + UAISenseConfig_Hearing (tied to surface/action
 *    noise radii scaled by UTributeAttributeSet::CrouchNoiseRadius token modifiers).
 *  - Performs deterministic seeded RiskTolerance personality rolls via ECornucopiaRNGChannel::AI so at T = 0
 *    (OnPodiumCountdownReleased), bots split organically between rushing the Cornucopia bloodbath and bolting to
 *    outer biomes.
 *  - Integrates with ACornucopiaGenerator's opening-rush reservation ledger (MaxReservationsPerItem = 2) so 23/47
 *    bots never dogpile a single item or deadlock on the Star Plinth.
 *  - Runs a C++ Behavior Tree (loading /Game/Cornucopia/AI/BT_TributeMain when present or constructing the identical
 *    runtime C++ BT graph) fully compatible with UAISignificanceSubsystem Tier-0 (60 Hz) / Tier-1 (10 Hz) / Tier-2
 *    paused brain & UCrowdFollowingComponent toggle.
 *  - Enforces a 2-stage unstuck watchdog: detects < 1.0 m displacement over 4.0 s to inject lateral impulse + EQS/
 *    waypoint re-query, guaranteeing 0 stuck-agent telemetry flags (< 1.0 m over 20.0 s) outside ambush/craft states.
 */
UCLASS()
class CORNUCOPIA_API ATributeAIController : public AAIController
{
	GENERATED_BODY()

public:
	// Perception constants
	static constexpr float DefaultSightRadiusCm = 4800.0f;     // 48 m
	static constexpr float DefaultLoseSightRadiusCm = 5800.0f; // 58 m
	static constexpr float DefaultPeripheralAngleDeg = 78.0f;  // 156 deg total cone
	static constexpr float DefaultHearingRangeCm = 3600.0f;    // 36 m max hearing range
	static constexpr float SightMemoryMaxAgeSeconds = 8.0f;
	static constexpr float HearingMemoryMaxAgeSeconds = 10.0f;

	// Surface / Action Base Noise Radii (cm)
	static constexpr float CrouchFootstepNoiseRadiusCm = 450.0f;
	static constexpr float WalkFootstepNoiseRadiusCm = 900.0f;
	static constexpr float JogFootstepNoiseRadiusCm = 1600.0f;
	static constexpr float SprintFootstepNoiseRadiusCm = 2600.0f;
	static constexpr float MeleeActionNoiseRadiusCm = 2200.0f;
	static constexpr float RangedActionNoiseRadiusCm = 1800.0f;

	// Opening-rush & personality constants
	static constexpr float OpeningRushRiskThreshold = 0.45f;
	static constexpr float OpeningRushWindowSeconds = 28.0f;

	// Unstuck watchdog constants (§1.5 Failure Mode #3 & Gate 3)
	static constexpr float UnstuckProgressThresholdCm = 100.0f; // 1.0 m
	static constexpr float UnstuckRecoveryWindowSeconds = 4.0f; // 4.0 s recovery watchdog
	static constexpr float StuckFlagWindowSeconds = 20.0f;      // 20.0 s telemetry gate

	ATributeAIController(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void Tick(float DeltaSeconds) override;

	/** Initializes deterministic seeded personality (ECornucopiaRNGChannel::AI + TributeId) and match state hooks. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI")
	void InitializeForMatch(int32 InMatchSeed, int32 InTributeId);

	/** Deterministic seeded RiskTolerance [0..1] roll derived solely from ECornucopiaRNGChannel::AI & TributeId. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI")
	float RollPersonalityFromSeed(int32 InMatchSeed, int32 InTributeId);

	/** Called by UAISignificanceSubsystem on Tier-0 / Tier-1 / Tier-2 transitions. */
	void OnSignificanceTierChanged(EAISignificanceTier OldTier, EAISignificanceTier NewTier);

	/**
	 * Computes effective hearing radius (cm) for a tribute action factoring biome/water surface noise and
	 * UTributeAttributeSet::CrouchNoiseRadius [0.85, 1.15] (TOK_PineNeedleBrooch).
	 */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI|Perception")
	static float ComputeEffectiveNoiseRadiusCm(const ATributeCharacter* Emitter, FName NoiseTag, float BaseRadiusCm);

	/** Reports an AI hearing noise event for Emitter scaled by biome/water surface & CrouchNoiseRadius token. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI|Perception")
	static float ReportTributeNoiseEvent(ATributeCharacter* Emitter, FName NoiseTag, float BaseRadiusCm,
	                                     float Loudness = 1.0f);

	// --- Cornucopia Opening-Rush Reservation Ledger Integration ---
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI|Loot")
	bool TryReserveOpeningRushLoot();

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI|Loot")
	void ReleaseCurrentLootReservation();

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI|Loot")
	int32 GetReservedLootSlotIndex() const { return ReservedLootSlotIndex; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI|Loot")
	ALootPickupActor* GetReservedLootActor() const { return ReservedLootActor.Get(); }

	// --- Tactical Evaluation & Navigation Helpers (invoked by C++ BT Tasks/Service) ---
	/** Refreshes Blackboard keys, expires stale stimuli, and evaluates the optimal ETributeAITacticalState. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI")
	ETributeAITacticalState EvaluateAndSyncTacticalState();

	/** Moves possessed tribute toward Destination via NavMesh MoveToLocation with seamless WaypointGraph/direct
	 * fallback. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI|Navigation")
	bool NavigateTowardLocation(const FVector& Destination, float AcceptanceRadiusCm = 110.0f,
	                            bool bShouldSprint = false);

	/** Stops movement and resets sprint intent cleanly. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI|Navigation")
	void HaltMovement();

	/** Practical pickup reach (<= 220 cm XY, <= 150 cm Z). Picks up Loot via inventory when in reach. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI|Loot")
	bool TryPickupReservedLoot(ALootPickupActor* Loot);

	/** Walkable deck approach point for loot (projects pedestal-top loot off the blocking pedestal onto the deck). */
	FVector ComputeLootApproachPoint(const ALootPickupActor* Loot) const;

	/** Picks up Loot if in reach, else navigates (2-stage stair climb + deck projection). Returns true if picked up. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI|Loot")
	bool NavigateTowardLoot(ALootPickupActor* Loot, bool bShouldSprint);

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI|Loot")
	int32 GetTotalLootPickups() const { return TotalLootPickups; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI|Navigation")
	int32 GetStairClimbStage() const { return StairClimbStage; }

	static constexpr float PickupReachXYCm = 220.0f;
	static constexpr float PickupReachZCm = 150.0f;

	/** Resets unstuck watchdog anchor (called on Tier-2 wake-up, podium release, or explicit state transitions). */
	void ResetUnstuckWatchdog();

	/** Injects a single deterministic unstuck recovery nudge + EQS/waypoint re-query (public for verification). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI|Navigation")
	void TriggerUnstuckRecovery();

	/** Resolves current match safe zone radius (cm) from AArenaHazardZoneActor (or §2.3 fallback). */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI")
	float GetCurrentSafeZoneRadiusCm() const;

	/** Resolves current match safe zone center from AArenaHazardZoneActor (or origin fallback). */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI")
	FVector GetCurrentSafeZoneCenter() const;

	/** Deterministic per-bot RNG helper (never touches shared terrain/loot/token streams). */
	FRandomStream& GetBotRng() { return BotRng; }

	// --- State & Diagnostics Getters ---
	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI")
	ATributeCharacter* GetControlledTribute() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI")
	ACornucopiaGenerator* FindCornucopiaGenerator() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI")
	UAIPerceptionComponent* GetTributePerceptionComponent() const { return TributePerceptionComponent; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI")
	float GetRiskTolerance() const { return RiskTolerance; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI")
	bool WantsCornucopiaRush() const { return bWantsCornucopiaRush; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI")
	bool IsOpeningRushActive() const { return bOpeningRushActive; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI")
	ETributeAITacticalState GetCurrentTacticalState() const { return CurrentTacticalState; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI")
	AActor* GetCurrentThreatActor() const { return CurrentThreatActor.Get(); }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI")
	FVector GetLastKnownThreatLocation() const { return LastKnownThreatLocation; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI")
	bool HasPerceivedThreat() const { return bHasPerceivedThreat; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI")
	FVector GetLastHeardNoiseLocation() const { return LastHeardNoiseLocation; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI")
	bool HasHeardNoise() const { return bHasHeardNoise; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI")
	FName GetLastHeardNoiseTag() const { return LastHeardNoiseTag; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI")
	int32 GetTotalUnstuckRecoveries() const { return TotalUnstuckRecoveries; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI")
	int32 GetStuckAgentFlagCount() const { return StuckAgentFlagCount; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI")
	FName GetPendingCraftRecipe() const { return PendingCraftRecipe; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI")
	FName GetPendingConsumeItem() const { return PendingConsumeItem; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI")
	FString GetBotArchetypeLabel() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI")
	FString FormatAIDebugSummary() const;

	/** Explicitly marks a noise location as investigated and clears the stimulus flag. */
	void ClearHeardNoiseStimulus();

	/** Clears CurrentThreatActor if it matches Actor (e.g., after forming an alliance truce). */
	void ClearThreatIfActor(AActor* Actor);

	/** Receives a shared enemy target callout from an active alliance packmate ([M3.03]). */
	void ReceiveAllyTargetCallout(ATributeCharacter* SharedThreat);

	/** Immediately locks onto a betrayer after ally damage or endgame betrayal dissolution ([M3.03]). */
	void HandleBetrayedByAlly(ATributeCharacter* Betrayer);

	/** Clears the opening rush flag (e.g., when armed and disengaging or when the plinth is empty). */
	void CompleteOpeningRush();

	/** Returns true if a weapon is currently equipped or available in inventory (and equips best weapon if needed). */
	bool EnsureBestWeaponEquippedForDistance(float DistanceToEnemyCm);

	/** Selects the best consumable item in inventory given current vitals (returns NAME_None if none needed). */
	FName SelectUrgentConsumableItem(const ATributeCharacter* Tribute) const;

	/** Selects the highest-priority craftable recipe given current vitals/gear (returns NAME_None if none needed). */
	FName SelectDesiredCraftRecipe(const ATributeCharacter* Tribute) const;

	/** Directly injects a sight/hearing stimulus (also wired to UAIPerceptionComponent::OnTargetPerceptionUpdated). */
	UFUNCTION()
	void HandleTargetPerceptionUpdated(AActor* Actor, FAIStimulus Stimulus);

protected:
	/** Optional BehaviorTree asset override (defaults to /Game/Cornucopia/AI/BT_TributeMain or runtime C++ BT). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|AI")
	TObjectPtr<UBehaviorTree> DefaultBehaviorTreeAsset;

private:
	void SetupBlackboardAndStartBehaviorTree();
	UBehaviorTree* BuildRuntimeBehaviorTree(UBlackboardData* InBlackboardData);
	UBlackboardData* BuildRuntimeBlackboardData();
	void SyncBlackboardState();
	void TickPerceptionMemory();
	void TickUnstuckWatchdog(float DeltaSeconds);
	void TickForwardStepObstacleRecovery(float DeltaSeconds);
	FVector ComputeObstacleAvoidanceDirection(const ATributeCharacter* Tribute, const FVector& DesiredDir2D,
	                                          float ProbeDistanceCm = 220.0f);
	bool CommitLateralFlankAroundObstacle(const ATributeCharacter* Tribute, const FVector& DesiredDir2D,
	                                      const FHitResult& BlockingHit, float CommitDurationSeconds = 1.35f);
	void BindMatchStateDelegates();
	void UnbindMatchStateDelegates();

	UFUNCTION()
	void HandlePodiumCountdownReleased();

	UFUNCTION()
	void HandleControlledTributeEliminated(ATributeCharacter* EliminatedTribute);

	UFUNCTION()
	void HandleReservedLootConsumed(ALootPickupActor* PickupActor, AActor* CollectorActor);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI|Perception",
	          meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UAIPerceptionComponent> TributePerceptionComponent;

	UPROPERTY(Transient)
	TObjectPtr<UAISenseConfig_Sight> SightConfig;

	UPROPERTY(Transient)
	TObjectPtr<UAISenseConfig_Hearing> HearingConfig;

	UPROPERTY(Transient)
	TObjectPtr<UBlackboardData> RuntimeBlackboardData;

	UPROPERTY(Transient)
	TObjectPtr<UBehaviorTree> RuntimeBehaviorTree;

	UPROPERTY(Transient)
	TWeakObjectPtr<ACornucopiaGenerator> CachedCornucopiaGenerator;

	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> CurrentThreatActor;

	UPROPERTY(Transient)
	TWeakObjectPtr<ALootPickupActor> ReservedLootActor;

	// Deterministic per-bot personality & RNG state
	FRandomStream BotRng;
	int32 MatchSeed = 1001;
	int32 ControlledTributeId = INDEX_NONE;
	bool bPersonalityRolled = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI", meta = (AllowPrivateAccess = "true"))
	float RiskTolerance = 0.5f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI", meta = (AllowPrivateAccess = "true"))
	bool bWantsCornucopiaRush = true;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI", meta = (AllowPrivateAccess = "true"))
	bool bOpeningRushActive = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI", meta = (AllowPrivateAccess = "true"))
	ETributeAITacticalState CurrentTacticalState = ETributeAITacticalState::PodiumLocked;

	// Perception memory
	FVector LastKnownThreatLocation = FVector::ZeroVector;
	double LastThreatSeenWorldTime = -100.0;
	bool bHasPerceivedThreat = false;

	FVector LastHeardNoiseLocation = FVector::ZeroVector;
	FName LastHeardNoiseTag = NAME_None;
	double LastNoiseHeardWorldTime = -100.0;
	bool bHasHeardNoise = false;

	// Reservation ledger tracking
	int32 ReservedLootSlotIndex = INDEX_NONE;
	int32 RushItemsCollected = 0;

	// Pending tactical selections
	FName PendingCraftRecipe = NAME_None;
	FName PendingConsumeItem = NAME_None;
	FVector ActiveMoveDestination = FVector::ZeroVector;
	bool bHasActiveMoveDestination = false;

	// Unstuck watchdog state
	FVector UnstuckAnchorLocation = FVector::ZeroVector;
	float UnstuckElapsedSeconds = 0.0f;
	FVector LongStuckAnchorLocation = FVector::ZeroVector;
	float LongStuckElapsedSeconds = 0.0f;
	int32 ConsecutiveUnstuckRecoveries = 0;
	int32 TotalUnstuckRecoveries = 0;
	int32 StuckAgentFlagCount = 0;
	float StepRecoveryCooldownRemaining = 0.0f;
	float ForwardBlockageElapsed = 0.0f;
	int32 StairClimbStage = 0;
	int32 TotalLootPickups = 0;
	FStairEntrywayInfo CommittedEntryway;
	FVector FlankDetourLocation = FVector::ZeroVector;
	double FlankDetourUntilWorldTime = -100.0;
	float LastFlankSideSign = 1.0f;
	double DirectSteerUntilWorldTime = -100.0;
	bool bCrowdAvoidanceRelaxed = false;
	bool bUnstuckAnchorInitialized = false;

	// Active NavMesh/Waypoint movement tracking
	FVector LastIssuedMoveGoal = FVector::ZeroVector;
	double LastMoveRequestWorldTime = -100.0;
	TArray<FVector> FallbackWaypointPath;
	int32 FallbackWaypointIndex = 0;

	bool bDelegatesBound = false;
	bool bBehaviorTreeStarted = false;
	EAISignificanceTier LastAppliedTier = EAISignificanceTier::Tier0_Full60Hz;
};
