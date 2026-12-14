#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GameplayTagContainer.h"
#include "Core/CornucopiaTypes.h"
#include "CornucopiaGameMode.generated.h"

class ACornucopiaGenerator;
class AArenaBiomeScatterActor;
class AArenaHazardZoneActor;
class ACameraActor;
class APodiumActor;
class ATributeCharacter;
class UArenaWaypointGraph;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnPodiumsPlaced, int32, PodiumCount);

UCLASS()
class CORNUCOPIA_API ACornucopiaGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ACornucopiaGameMode();

	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void BeginPlay() override;
	virtual void StartPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void RestartPlayer(AController* NewPlayer) override;
	virtual AActor* ChoosePlayerStart_Implementation(AController* Player) override;
	virtual APawn* SpawnDefaultPawnAtTransform_Implementation(AController* NewPlayer,
	                                                          const FTransform& SpawnTransform) override;

	/**
	 * Stage 3 (§1.4 / [M1.03]): places 24 podiums on a 45 m ring (Standard24) or 48 podiums on a
	 * staggered 68 m / 75 m dual-arc ring (QuarterQuell48), validating slope (<= 22 deg), water (= 0 m),
	 * inter-tribute spacing (>= 10.2 m), and ground-snapping each pedestal with a buried skirt.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Arena")
	int32 PlacePodiums();

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Arena")
	void ClearPodiums();

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Match")
	const FMatchConfiguration& GetMatchConfig() const { return MatchConfig; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	ACornucopiaGenerator* GetCornucopiaGenerator() const { return CornucopiaGenerator; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	AArenaHazardZoneActor* GetArenaHazardZone() const { return ArenaHazardZone; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	AArenaBiomeScatterActor* GetBiomeScatterActor() const { return BiomeScatterActor; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	APodiumActor* GetPodiumForTribute(int32 TributeIndex) const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	int32 GetSpawnedPodiumCount() const { return SpawnedPodiums.Num(); }

	const TArray<TObjectPtr<APodiumActor>>& GetSpawnedPodiums() const { return SpawnedPodiums; }

	/** Spawns & possesses 23 (Standard24) or 47 (QuarterQuell48) AI tributes onto Podiums 1..N-1 ([M3.02]). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI")
	int32 SpawnAITributesOnPodiums();

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|AI")
	void ClearSpawnedAITributes();

	UFUNCTION(BlueprintPure, Category = "Cornucopia|AI")
	int32 GetSpawnedAITributeCount() const { return SpawnedAITributes.Num(); }

	const TArray<TObjectPtr<ATributeCharacter>>& GetSpawnedAITributes() const { return SpawnedAITributes; }

	/** Overrides match mode & seed cleanly for headless verification tests before PlacePodiums/SpawnAITributes. */
	void ConfigureMatchForTest(int32 InSeed, EMatchMode InMode);

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Rendering")
	void ApplyRenderTierPreset(ERenderTierPreset TierPreset);

	// --- [M2.02] Pre-Match Player Token Selection & Seeded AI Token Assignment ---
	/** Pre-match selector for the player tribute's equipped token (validates against DT_TributeTokens). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Tokens")
	bool SetSelectedPlayerToken(FName TokenRowName);

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Tokens")
	FName GetSelectedPlayerToken() const { return MatchConfig.PlayerTokenRowName; }

	/** Deterministically assigns tokens for all 24/48 tributes (player selection + Tokens RNG channel for AI). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Tokens")
	TMap<int32, FString> AssignMatchTributeTokens();

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Tokens")
	FName GetAssignedTokenForTribute(int32 TributeId) const;

	const TMap<int32, FString>& GetAssignedTokensByTributeId() const { return AssignedTokensByTributeId; }

	/** Deterministically assigns District 1..12 & Gender/BodyVariant for every tribute (1M+1F in Standard24, 2M+2F in
	 * QuarterQuell48). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Roster")
	TMap<int32, FTributeRosterIdentity> AssignMatchTributeRoster();

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Roster")
	FTributeRosterIdentity GetAssignedRosterForTribute(int32 TributeId) const;

	const TMap<int32, FTributeRosterIdentity>& GetAssignedRosterByTributeId() const
	{
		return AssignedRosterByTributeId;
	}

	/** Records tribute elimination in telemetry & GameState (deduplicates podium landmine blasts already logged). */
	void NotifyTributeEliminated(ATributeCharacter* Victim, AActor* InstigatorActor, AActor* CauserActor,
	                             const FGameplayTag& DamageSourceTag);

	/** Returns true when running headless soak, -NullRHI, commandlets, or UE Automation tests (bypasses Main Menu). */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Match")
	bool ShouldBypassMainMenu() const;

	/** Returns true if this level load should enter the arena immediately instead of presenting the Main Menu. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Match")
	bool ShouldEnterArenaImmediately() const;

	/** Consumes any pending launch payload stored on UCornucopiaGameInstance (idempotent across InitGame/BeginPlay). */
	void ConsumePendingGameInstanceLaunchRequest();

	/** Launches or cleanly rebuilds a match from the Main Menu / Pause / Match-End overlay with chosen Mode/Seed/Token.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Match")
	void StartMatchFromMenu(EMatchMode SelectedMode, int32 SelectedSeed, FName SelectedTokenRowName);

	/** Restarts the active/paused/ended match cleanly in both PIE & packaged Shipping (preserving or rolling seed). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Match")
	void RestartMatch(bool bUseNewRandomSeed = false);

	/** Returns from active/ended match back to the interactive Main Menu overlay. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Match")
	void ReturnToMainMenu();

	/** Interactive player request ([Y]) to jump podium countdown down to 10.0 s when > 10.0 s, alive, and unpaused. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Match")
	bool TrySkipPodiumCountdownToTenSeconds(APlayerController* RequestingPlayer = nullptr);

	/** Returns true while match entry / podium countdown is gated on runtime PSO warm-up ([M6.01]). */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|PSO")
	bool IsAwaitingPSOWarmupGate() const { return bAwaitingPSOWarmupGate; }

	/** Starts the PSO warm-up gate (or immediately releases podium countdown if bypassed / 0 pending). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|PSO")
	void BeginPSOWarmupGateOrStartCountdown();

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|Arena")
	FOnPodiumsPlaced OnPodiumsPlaced;

private:
	UFUNCTION()
	void HandleArenaReady(const FString& ArenaLayoutHash, UArenaWaypointGraph* WaypointGraph);

	UFUNCTION()
	void HandleMainMenuBackdropReady(const FString& ArenaLayoutHash, UArenaWaypointGraph* WaypointGraph);

	UFUNCTION()
	void HandleCornucopiaGenerated(const FString& ArchetypeRowName, const FString& LootManifestHash,
	                               int32 SpawnedLootCount);

	UFUNCTION()
	void HandleCountdownReleased();

	void SeatPlayerTributesOnPodiums();
	void ConvertPlayerTributeToAIBotForSoak();
	void ConfigureSpectatorBloodbathCamera();
	void StartPodiumCountdownAfterPSOWarmup();
	void TickPSOCollectionTour(float DeltaSeconds);
	void EvaluateMatchTermination(float DeltaSeconds);
	void FinalizeSoakTelemetryAndExit(int32 WinnerId);
	void CleanupDynamicMatchActors();
	void RequestCleanLevelReload(bool bSkipMainMenu, EMatchMode TargetMode, int32 TargetSeed, FName TargetTokenRowName);
	void TickAutoVerifyRestartFlow(float DeltaSeconds);
	void UnlockLocalPlayerCursorForOverlay();
	static FString FormatEliminationCauseLabel(const FGameplayTag& DamageSourceTag, int32 AttackerId);

	FMatchConfiguration MatchConfig;

	UPROPERTY(Transient)
	TObjectPtr<ACornucopiaGenerator> CornucopiaGenerator;

	UPROPERTY(Transient)
	TObjectPtr<AArenaHazardZoneActor> ArenaHazardZone;

	UPROPERTY(Transient)
	TObjectPtr<AArenaBiomeScatterActor> BiomeScatterActor;

	UPROPERTY(Transient)
	TArray<TObjectPtr<APodiumActor>> SpawnedPodiums;

	UPROPERTY(Transient)
	TArray<TObjectPtr<ATributeCharacter>> SpawnedAITributes;

	UPROPERTY(Transient)
	TObjectPtr<ACameraActor> PSOTourCamera;

	FString CachedArenaLayoutHash;
	FString CachedArchetypeRowName;
	FString CachedLootManifestHash;
	FString TelemetryFileSuffix;
	FString ProfileOutputPrefix;
	TMap<int32, FString> AssignedTokensByTributeId;
	TMap<int32, FTributeRosterIdentity> AssignedRosterByTributeId;
	double ArenaGenerationStartSeconds = 0.0;
	float ProfileWarmupSeconds = 3.0f;
	float ProfileDurationSeconds = 32.0f;
	float ProfileFirestormDelaySeconds = 16.0f;
	float PSOTourDurationSeconds = 22.0f;
	float PSOTourElapsedSeconds = 0.0f;
	int32 PSOTourStageIndex = 0;
	int32 CachedSpawnedLootCount = 0;
	int32 LastEliminatedTributeId = INDEX_NONE;
	int32 LastCountdownTickSecond = INDEX_NONE;
	bool bAutoSoakAllBots = false;
	bool bAutoSpectateBloodbath = false;
	bool bCollectPSOCacheTour = false;
	bool bAutoVerifyRestartFlow = false;
	bool bPendingLaunchConsumed = false;
	bool bSkipMainMenuForThisLoad = false;
	bool bAutoVerifyTransitionRequested = false;
	bool bAwaitingPSOWarmupGate = false;
	bool bSoakMatchRunning = false;
	bool bSoakTelemetryExported = false;
	bool bExplicitPlayerTokenSpecified = false;
	float AutoVerifyStageElapsedSeconds = 0.0f;
	float AutoVerifyCountdownStartSeconds = -1.0f;
	float AutoVerifyStageTimeoutSeconds = 45.0f;
};
