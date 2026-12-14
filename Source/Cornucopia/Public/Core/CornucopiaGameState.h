#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameStateBase.h"
#include "Core/CornucopiaTypes.h"
#include "CornucopiaGameState.generated.h"

UENUM(BlueprintType)
enum class EMatchPhase : uint8
{
	Initializing,
	PodiumCountdown,
	ActiveMatch,
	MatchEnded,
	MainMenu
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FKillfeedEntry
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Match")
	float MatchTimestampSeconds = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Match")
	double WorldTimeAddedSeconds = 0.0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Match")
	int32 VictimId = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Match")
	int32 VictimDistrict = 1;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Match")
	int32 AttackerId = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Match")
	int32 AttackerDistrict = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Match")
	FString CauseLabel;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnMatchPhaseChanged, EMatchPhase, NewPhase);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnPodiumCountdownReleased);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnAliveTributeCountChanged, int32, AliveCount, int32, TotalCount);

/**
 * Authoritative match state tracking alive tribute count, active hazard-zone phase,
 * match clock (-60.0 s during podium countdown -> 0.0 s horn release -> 1080.0 s hard cap),
 * and deterministic procedural layout hashes (ArenaLayoutHash, CornucopiaArchetype, LootManifestHash).
 */
UCLASS()
class CORNUCOPIA_API ACornucopiaGameState : public AGameStateBase
{
	GENERATED_BODY()

public:
	static constexpr float DefaultCountdownSeconds = 60.0f;
	static constexpr float SkipCountdownTargetSeconds = 10.0f;
	static constexpr float HardMatchCapSeconds = 1080.0f;

	ACornucopiaGameState();

	/** Initializes match metadata once Stage 1–3 arena/Cornucopia/podium generation completes. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Match")
	void InitializeMatchState(const FMatchConfiguration& InConfig, const FString& InArenaLayoutHash,
	                          const FString& InCornucopiaArchetype, const FString& InLootManifestHash);

	/** Starts the 60-second podium countdown (MatchClockSeconds = -DurationSeconds -> 0.0 s). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Match")
	void BeginPodiumCountdown(float DurationSeconds = 60.0f);

	/** Advances MatchClockSeconds; automatically transitions PodiumCountdown -> ActiveMatch at T >= 0.0 s. */
	void AdvanceMatchClock(float DeltaSeconds);

	/** Jumps remaining podium countdown down to TargetRemainingSeconds (default 10.0 s) if currently > target. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Match")
	bool SkipPodiumCountdownTo(float TargetRemainingSeconds = 10.0f);

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Match")
	void SetActiveZonePhaseIndex(int32 NewPhaseIndex);

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Match")
	void RecordTributeEliminated();

	/** PIE/test debug helper: overrides AliveTributeCount directly to exercise <=6 betrayal & <=2 dissolution. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Match")
	void DebugSetAliveTributeCount(int32 NewAliveCount);

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Match")
	void MarkMatchEnded(int32 InWinnerTributeId);

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Match")
	void SetMatchPhaseMainMenu();

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Match")
	void SetMatchPhaseInitializing();

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Match")
	void IncrementPlayerEliminations() { ++PlayerEliminations; }

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Match")
	void RecordPlayerEliminatedOutcome(int32 InFinalRank, const FString& InCause, float InSurvivalSeconds);

	/** Appends a tribute elimination to the live HUD killfeed ring buffer (capped to 6 recent entries). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Match")
	void PushKillfeedEntry(int32 VictimId, int32 VictimDistrict, int32 AttackerId, int32 AttackerDistrict,
	                       const FString& CauseLabel);

	const TArray<FKillfeedEntry>& GetKillfeedEntries() const { return KillfeedEntries; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Match")
	EMatchPhase GetMatchPhase() const { return MatchPhase; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Match")
	EMatchMode GetMatchMode() const { return MatchMode; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Match")
	int32 GetMatchSeed() const { return MatchSeed; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Match")
	int32 GetTotalTributeCount() const { return TotalTributeCount; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Match")
	int32 GetAliveTributeCount() const { return AliveTributeCount; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Match")
	int32 GetActiveZonePhaseIndex() const { return ActiveZonePhaseIndex; }

	/** Signed match clock: negative during 60 s podium lock (-60..0), non-negative once horn sounds (0..1080). */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Match")
	float GetMatchClockSeconds() const { return MatchClockSeconds; }

	/** Positive remaining countdown seconds (60 -> 0); returns 0 once active match begins. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Match")
	float GetCountdownRemainingSeconds() const
	{
		return (MatchPhase == EMatchPhase::PodiumCountdown) ? FMath::Max(0.0f, -MatchClockSeconds) : 0.0f;
	}

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Match")
	bool IsPodiumCountdownActive() const
	{
		return MatchPhase == EMatchPhase::PodiumCountdown && MatchClockSeconds < 0.0f;
	}

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	const FString& GetArenaLayoutHash() const { return ArenaLayoutHash; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	const FString& GetCornucopiaArchetype() const { return CornucopiaArchetype; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Arena")
	const FString& GetLootManifestHash() const { return LootManifestHash; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Match")
	int32 GetWinnerTributeId() const { return WinnerTributeId; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Match")
	int32 GetVictorTributeId() const { return VictorTributeId; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Match")
	int32 GetPlayerEliminations() const { return PlayerEliminations; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Match")
	int32 GetPlayerFinalRank() const { return PlayerFinalRank; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Match")
	const FString& GetPlayerEliminationCause() const { return PlayerEliminationCause; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Match")
	float GetMatchEndSurvivalSeconds() const { return MatchEndSurvivalSeconds; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Match")
	bool IsPlayerEliminated() const { return bPlayerEliminated; }

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|Match")
	FOnMatchPhaseChanged OnMatchPhaseChanged;

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|Match")
	FOnPodiumCountdownReleased OnPodiumCountdownReleased;

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|Match")
	FOnAliveTributeCountChanged OnAliveTributeCountChanged;

private:
	void SetMatchPhaseInternal(EMatchPhase NewPhase);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Match", meta = (AllowPrivateAccess = "true"))
	EMatchPhase MatchPhase = EMatchPhase::Initializing;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Match", meta = (AllowPrivateAccess = "true"))
	EMatchMode MatchMode = EMatchMode::Standard24;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Match", meta = (AllowPrivateAccess = "true"))
	int32 MatchSeed = 1001;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Match", meta = (AllowPrivateAccess = "true"))
	int32 TotalTributeCount = 24;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Match", meta = (AllowPrivateAccess = "true"))
	int32 AliveTributeCount = 24;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Match", meta = (AllowPrivateAccess = "true"))
	int32 ActiveZonePhaseIndex = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Match", meta = (AllowPrivateAccess = "true"))
	float MatchClockSeconds = -DefaultCountdownSeconds;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena", meta = (AllowPrivateAccess = "true"))
	FString ArenaLayoutHash;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena", meta = (AllowPrivateAccess = "true"))
	FString CornucopiaArchetype;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Arena", meta = (AllowPrivateAccess = "true"))
	FString LootManifestHash;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Match", meta = (AllowPrivateAccess = "true"))
	int32 WinnerTributeId = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Match", meta = (AllowPrivateAccess = "true"))
	int32 VictorTributeId = INDEX_NONE;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Match", meta = (AllowPrivateAccess = "true"))
	int32 PlayerEliminations = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Match", meta = (AllowPrivateAccess = "true"))
	int32 PlayerFinalRank = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Match", meta = (AllowPrivateAccess = "true"))
	FString PlayerEliminationCause;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Match", meta = (AllowPrivateAccess = "true"))
	float MatchEndSurvivalSeconds = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Match", meta = (AllowPrivateAccess = "true"))
	bool bPlayerEliminated = false;

	UPROPERTY(Transient)
	TArray<FKillfeedEntry> KillfeedEntries;
};
