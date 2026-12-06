#pragma once

#include "CoreMinimal.h"
#include "Core/CornucopiaTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "TributeTrustSubsystem.generated.h"

class ATributeCharacter;

UENUM(BlueprintType)
enum class EAllianceEventKind : uint8
{
	Formed,
	Joined,
	Broken,
	BetrayalDamage,
	EndgameBetrayal,
	EndgameForcedDissolution
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FTributeAlliancePack
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI|Trust")
	int32 PackId = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI|Trust")
	TArray<int32> MemberTributeIds;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI|Trust")
	int32 SharedTargetTributeId = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI|Trust")
	float FormedAtMatchTimeSeconds = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI|Trust")
	double SharedTargetUpdatedWorldTime = -100.0;
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FTruceInteractionInfo
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI|Trust")
	bool bValid = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI|Trust")
	TWeakObjectPtr<ATributeCharacter> TargetBot;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI|Trust")
	int32 TargetTributeId = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI|Trust")
	bool bIsAllied = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI|Trust")
	bool bCanPropose = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI|Trust")
	bool bEndgameLocked = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI|Trust")
	bool bHostileRefused = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI|Trust")
	float DirectedTrustBotToPlayer = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI|Trust")
	float DistanceCm = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI|Trust")
	FString PromptLabel;
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FTrustSubsystemStats
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI|Trust")
	int32 MatrixDimension = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI|Trust")
	int32 ActivePackCount = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI|Trust")
	int32 TotalAlliancesFormed = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI|Trust")
	int32 TotalBetrayals = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI|Trust")
	int32 TotalEndgameDissolutions = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI|Trust")
	int32 TotalSharedCallouts = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|AI|Trust")
	bool bEndgameBetrayalPhaseActive = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnTributeAllianceFormed, int32, PackId, int32, TributeA, int32,
                                               TributeB);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FOnTributeAllianceBetrayal, int32, PackId, int32, BetrayerId, int32,
                                              VictimId, const FString&, Reason);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnTributeAllianceDissolved, int32, PackId, const FString&, Reason);

/**
 * Dynamic N x N Directed Tribute Trust & Temporary Alliance Subsystem (§1.1 / §3 M3 / [M3.03]):
 *  - Dynamically allocates an N x N directed float trust matrix clamped to [-1.0, +1.0] (24x24 in Standard24,
 *    48x48 in QuarterQuell48), deterministically initialized via UCornucopiaRNGSubsystem (ECornucopiaRNGChannel::AI).
 *  - Organically forms temporary 2-4 tribute alliance packs (strictly capped at <= 4 members) when mutual trust
 *    reaches >= 0.65 via mutual threats, non-aggressive proximity, loot drops/trades, or player truce proposals.
 *  - Enforces clean friendly-fire suppression for allied AI combatants and shared enemy target callouts across packs.
 *  - Immediately severs trust (-1.0) and shatters the alliance on ally combat damage (betrayal event).
 *  - Accelerates betrayal trust decay once ACornucopiaGameState::AliveTributeCount <= 6 (modulated by RiskTolerance
 *    and relative HP/gear advantage), with guaranteed forced dissolution at <= 2 alive so matches never soft-lock.
 */
UCLASS()
class CORNUCOPIA_API UTributeTrustSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// Trust & Alliance Tuning Constants (§3 M3 / [M3.03])
	static constexpr float MinTrustValue = -1.0f;
	static constexpr float MaxTrustValue = 1.0f;
	static constexpr float AllianceFormationThreshold = 0.65f;
	static constexpr float AllianceBreakThreshold = 0.35f;
	static constexpr float BetrayalGrudgeThreshold = -0.75f;
	static constexpr int32 MaxAlliancePackSize = 4;

	static constexpr int32 EndgameBetrayalAliveThreshold = 6;
	static constexpr int32 ForcedDissolutionAliveThreshold = 2;

	static constexpr float TrustSimStepSeconds = 0.50f;      // 2 Hz deterministic evaluation cadence
	static constexpr float ProximityTrustRadiusCm = 1400.0f; // 14 m peaceful proximity trust build
	static constexpr float MutualThreatRadiusCm = 3500.0f;   // 35 m mutual-foe solidarity radius
	static constexpr float AllyCohesionRadiusCm = 2200.0f;   // 22 m active pack cohesion radius
	static constexpr float AllySeparationRadiusCm = 5000.0f; // 50 m long-distance drift threshold
	static constexpr float PlayerTruceRangeCm = 1200.0f;     // 12 m diegetic player truce prompt radius
	static constexpr float SharedCalloutMaxAgeSeconds = 8.0f;
	static constexpr float BaseEndgameDecayPerSecond = 0.085f; // Escalates sharply with Alive <= 6, Risk & Advantage

	// UWorldSubsystem / UTickableWorldSubsystem overrides
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override { return bMatrixInitialized && MatrixDimension >= 2; }
	virtual bool IsTickableInEditor() const override { return false; }

	/**
	 * Core §3 M3 C++ contract:
	 * Allocates the N x N directed trust matrix (24x24 Standard24 / 48x48 QuarterQuell48) and initializes baseline
	 * directed affinities deterministically via ECornucopiaRNGChannel::AI.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI|Trust")
	void InitializeMatrix(int32 TributeCount, int32 MatchSeed = -1);

	/** Registers a live ATributeCharacter for O(1) lookup during trust ticks, shared callouts, and betrayal alerts. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI|Trust")
	void RegisterTribute(ATributeCharacter* Tribute);

	/** Unregisters a tribute (e.g., on EndPlay). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI|Trust")
	void UnregisterTribute(ATributeCharacter* Tribute);

	/** Marks a tribute as eliminated, pruning them from any active alliance pack and checking <=6 / <=2 thresholds. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI|Trust")
	void NotifyTributeEliminated(int32 TributeId);

	// --- Directed Trust Matrix Accessors ---
	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI|Trust")
	bool IsMatrixInitialized() const { return bMatrixInitialized; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI|Trust")
	int32 GetMatrixDimension() const { return MatrixDimension; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI|Trust")
	int32 GetMatrixElementCount() const { return TrustMatrix.Num(); }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI|Trust")
	bool IsValidTributeId(int32 TributeId) const { return TributeId >= 0 && TributeId < MatrixDimension; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI|Trust")
	float GetTrust(int32 ObserverId, int32 TargetId) const;

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI|Trust")
	float SetTrust(int32 ObserverId, int32 TargetId, float NewTrustValue);

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI|Trust")
	float ModifyTrust(int32 ObserverId, int32 TargetId, float Delta, bool bEvaluateAllianceFormation = true);

	// --- Organic Trust-Building Events ---
	/** Records non-aggressive proximity between two tributes (organically grows trust and checks pack formation). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI|Trust")
	void RecordProximityWithoutAggression(int32 TributeA, int32 TributeB, float DurationSeconds);

	/** Records two tributes facing a common enemy threat (solidarity trust boost). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI|Trust")
	void RecordMutualThreat(int32 TributeA, int32 TributeB, int32 SharedThreatId, float Bonus = 0.24f);

	/** Records a loot drop or supply trade from GiverId picked up by ReceiverId (strong trust boost). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI|Trust")
	void RecordLootDropOrTrade(int32 GiverId, int32 ReceiverId, float TrustGain = 0.34f);

	// --- Temporary Alliance Packs (2-4 Tributes, <= 4 Cap) ---
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI|Trust")
	bool TryFormOrJoinAlliance(int32 TributeA, int32 TributeB, const FString& Reason = TEXT("OrganicTrust"),
	                           bool bBypassTrustThreshold = false);

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI|Trust")
	bool BreakAllianceForTribute(int32 LeavingTributeId, const FString& Reason = TEXT("Broken"));

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI|Trust")
	bool AreTributesAllied(int32 TributeA, int32 TributeB) const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI|Trust")
	bool AreActorsAllied(const AActor* ActorA, const AActor* ActorB) const;

	/**
	 * Friendly-fire suppression query: returns true when Attacker is an AI tribute striking an active ally so
	 * allied bots fighting side-by-side never accidentally cleave or shoot packmates. Deliberate human player
	 * attacks on an ally still connect and immediately trigger betrayal via NotifyCombatDamage().
	 */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI|Trust")
	bool ShouldSuppressFriendlyFire(const AActor* Attacker, const AActor* Victim) const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI|Trust")
	int32 GetPackIdForTribute(int32 TributeId) const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI|Trust")
	int32 GetPackSizeForTribute(int32 TributeId) const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI|Trust")
	TArray<int32> GetAllyTributeIds(int32 TributeId) const;

	void GetLivingAllyActorsForTribute(int32 TributeId, TArray<ATributeCharacter*>& OutAllies) const;

	const TArray<FTributeAlliancePack>& GetActivePacks() const { return ActivePacks; }

	// --- Shared Target Callouts ---
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI|Trust")
	bool ReportAllyTargetCallout(int32 CallerTributeId, int32 ThreatTributeId);

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI|Trust")
	int32 GetPackSharedTargetId(int32 TributeId) const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI|Trust")
	ATributeCharacter* GetPackSharedTargetActor(int32 TributeId) const;

	// --- Combat Damage & Immediate Betrayal ---
	/**
	 * Hooked into GAS combat damage delivery: if AttackerId and VictimId are allied, immediately severs trust to
	 * -1.0, expels betrayer from the pack, logs betrayal telemetry, and alerts the victim's AI controller.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI|Trust")
	bool NotifyCombatDamage(int32 AttackerId, int32 VictimId, float DamageDealt);

	// --- Deterministic Simulation Step & Endgame Betrayal (<=6 / <=2) ---
	/** Forces one deterministic trust/alliance/endgame-betrayal step (public for automation tests & debug execs). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI|Trust")
	void ForceStepTrustSimulation(float StepSeconds = 0.50f);

	/** Immediately dissolves all active alliances (invoked automatically when AliveTributeCount <= 2). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI|Trust")
	void ForceDissolveAllAlliances(const FString& Reason = TEXT("EndgameForcedDissolution"));

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI|Trust")
	int32 ResolveCurrentAliveTributeCount() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI|Trust")
	bool IsEndgameBetrayalPhaseActive() const
	{
		return ResolveCurrentAliveTributeCount() <= EndgameBetrayalAliveThreshold;
	}

	// --- Diegetic Player Truce Proposal / Break & HUD Support ---
	/** Scans for the best living AI tribute in front of PlayerTribute within PlayerTruceRangeCm (12 m). */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI|Trust")
	FTruceInteractionInfo FindFocusedTruceTarget(const ATributeCharacter* PlayerTribute,
	                                             float SearchRadiusCm = 1200.0f) const;

	/** Evaluates truce eligibility & diegetic prompt text for a specific target bot. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI|Trust")
	FTruceInteractionInfo EvaluatePlayerTrucePrompt(const ATributeCharacter* PlayerTribute,
	                                                const ATributeCharacter* TargetBot) const;

	/** Executes a player [T] truce proposal or truce break with TargetBot; returns true if alliance state changed. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI|Trust")
	bool HandlePlayerTruceAction(ATributeCharacter* PlayerTribute, ATributeCharacter* TargetBot,
	                             FString& OutFeedbackMessage);

	/** Returns recent player-relevant betrayal alert text + fade alpha for the diegetic HUD banner. */
	bool GetRecentBetrayalWarning(float MaxAgeSeconds, FString& OutWarningText, float& OutAlpha) const;

	// --- Diagnostics ---
	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI|Trust")
	const FTrustSubsystemStats& GetStats() const { return CachedStats; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI|Trust")
	FString FormatAlliancesDebugSummary() const;

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|AI|Trust")
	FOnTributeAllianceFormed OnAllianceFormed;

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|AI|Trust")
	FOnTributeAllianceBetrayal OnAllianceBetrayal;

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|AI|Trust")
	FOnTributeAllianceDissolved OnAllianceDissolved;

private:
	int32 GetMatrixIndex(int32 ObserverId, int32 TargetId) const { return ObserverId * MatrixDimension + TargetId; }
	void StepTrustSimulation(float StepSeconds);
	void EvaluateEndgameBetrayalDecay(int32 AliveCount, float StepSeconds);
	void EvaluateOrganicProximityAndMutualThreats(float StepSeconds);
	void TriggerBetrayalEvent(int32 BetrayerId, int32 VictimId, EAllianceEventKind EventKind, const FString& Reason);
	void RemoveMemberFromPack(int32 TributeId, const FString& DissolveReason);
	FTributeAlliancePack* FindPackMutable(int32 PackId);
	const FTributeAlliancePack* FindPackConst(int32 PackId) const;
	ATributeCharacter* ResolveTributeActor(int32 TributeId) const;
	bool IsTributeLiving(int32 TributeId) const;
	float ResolveTributeRiskTolerance(int32 TributeId) const;
	float ComputeTributeCombatStrength(int32 TributeId) const;
	void RefreshRegisteredTributesFromWorld();
	void RecordAllianceTelemetry(EAllianceEventKind Kind, int32 PackId, int32 PrimaryId, int32 SecondaryId,
	                             int32 PackSizeAfter, const FString& Reason) const;
	void SetBetrayalHUDWarning(const FString& WarningText);
	static const TCHAR* AllianceEventKindToString(EAllianceEventKind Kind);

	TArray<float> TrustMatrix;
	TArray<int32> TributePackIds;
	TArray<FTributeAlliancePack> ActivePacks;
	TMap<int32, TWeakObjectPtr<ATributeCharacter>> RegisteredTributes;

	FTrustSubsystemStats CachedStats;
	FRandomStream TrustRng;
	int32 MatrixDimension = 0;
	int32 SeededMatchSeed = 1001;
	int32 NextPackId = 1;
	float TrustSimAccumulator = 0.0f;
	bool bMatrixInitialized = false;

	// HUD betrayal warning banner state
	FString LastBetrayalWarningText;
	double LastBetrayalWarningWorldTime = -100.0;
};
