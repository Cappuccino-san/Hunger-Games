#include "Core/CornucopiaGameState.h"
#include "Core/CornucopiaModule.h"
#include "Engine/World.h"

ACornucopiaGameState::ACornucopiaGameState()
{
	PrimaryActorTick.bCanEverTick = false;
}

void ACornucopiaGameState::InitializeMatchState(const FMatchConfiguration& InConfig, const FString& InArenaLayoutHash,
                                                const FString& InCornucopiaArchetype, const FString& InLootManifestHash)
{
	MatchMode = InConfig.MatchMode;
	MatchSeed = InConfig.MatchSeed;
	TotalTributeCount = InConfig.GetTotalTributeCount();
	AliveTributeCount = TotalTributeCount;
	ActiveZonePhaseIndex = 0;
	ArenaLayoutHash = InArenaLayoutHash;
	CornucopiaArchetype = InCornucopiaArchetype;
	LootManifestHash = InLootManifestHash;
	WinnerTributeId = INDEX_NONE;
	VictorTributeId = INDEX_NONE;
	PlayerEliminations = 0;
	PlayerFinalRank = 0;
	PlayerEliminationCause.Reset();
	MatchEndSurvivalSeconds = 0.0f;
	bPlayerEliminated = false;
	KillfeedEntries.Reset();

	OnAliveTributeCountChanged.Broadcast(AliveTributeCount, TotalTributeCount);

	UE_LOG(LogCornucopia, Log,
	       TEXT("ACornucopiaGameState initialized: Seed=%d Mode=%s Tributes=%d | Archetype=%s | ArenaHash=%s | "
	            "LootHash=%s"),
	       MatchSeed, MatchMode == EMatchMode::QuarterQuell48 ? TEXT("QuarterQuell48") : TEXT("Standard24"),
	       TotalTributeCount, *CornucopiaArchetype, *ArenaLayoutHash, *LootManifestHash);
}

void ACornucopiaGameState::BeginPodiumCountdown(float DurationSeconds)
{
	const float ClampedDuration = FMath::Max(0.0f, DurationSeconds);
	MatchClockSeconds = -ClampedDuration;
	ActiveZonePhaseIndex = 0;

	if (ClampedDuration > 0.0f)
	{
		SetMatchPhaseInternal(EMatchPhase::PodiumCountdown);
		UE_LOG(LogCornucopia, Log, TEXT("ACornucopiaGameState: Podium countdown started (%.1f s -> T=0.0 s release)"),
		       ClampedDuration);
	}
	else
	{
		SetMatchPhaseInternal(EMatchPhase::ActiveMatch);
		OnPodiumCountdownReleased.Broadcast();
	}
}

void ACornucopiaGameState::AdvanceMatchClock(float DeltaSeconds)
{
	if (DeltaSeconds <= 0.0f || MatchPhase == EMatchPhase::Initializing || MatchPhase == EMatchPhase::MatchEnded ||
	    MatchPhase == EMatchPhase::MainMenu)
	{
		return;
	}

	const float PreviousClock = MatchClockSeconds;
	MatchClockSeconds += DeltaSeconds;

	if (MatchPhase == EMatchPhase::PodiumCountdown && PreviousClock < 0.0f && MatchClockSeconds >= 0.0f)
	{
		MatchClockSeconds = FMath::Max(0.0f, MatchClockSeconds);
		ActiveZonePhaseIndex = 1;
		SetMatchPhaseInternal(EMatchPhase::ActiveMatch);
		UE_LOG(LogCornucopia, Log, TEXT("ACornucopiaGameState: Countdown reached T=0.0 s — podium locks released!"));
		OnPodiumCountdownReleased.Broadcast();
	}
}

bool ACornucopiaGameState::SkipPodiumCountdownTo(float TargetRemainingSeconds)
{
	const float SafeTarget = FMath::Max(0.1f, TargetRemainingSeconds);
	if (MatchPhase != EMatchPhase::PodiumCountdown)
	{
		return false;
	}
	const float Remaining = GetCountdownRemainingSeconds();
	if (Remaining <= SafeTarget + KINDA_SMALL_NUMBER)
	{
		return false;
	}
	MatchClockSeconds = -SafeTarget;
	UE_LOG(LogCornucopia, Log,
	       TEXT("ACornucopiaGameState: Podium countdown skipped from %.1f s down to %.1f s remaining."), Remaining,
	       SafeTarget);
	return true;
}

void ACornucopiaGameState::SetActiveZonePhaseIndex(int32 NewPhaseIndex)
{
	ActiveZonePhaseIndex = FMath::Clamp(NewPhaseIndex, 0, 5);
}

void ACornucopiaGameState::RecordTributeEliminated()
{
	if (AliveTributeCount > 0)
	{
		--AliveTributeCount;
		OnAliveTributeCountChanged.Broadcast(AliveTributeCount, TotalTributeCount);
	}
}

void ACornucopiaGameState::DebugSetAliveTributeCount(int32 NewAliveCount)
{
	const int32 Clamped = FMath::Clamp(NewAliveCount, 0, FMath::Max(1, TotalTributeCount));
	if (AliveTributeCount != Clamped)
	{
		AliveTributeCount = Clamped;
		OnAliveTributeCountChanged.Broadcast(AliveTributeCount, TotalTributeCount);
	}
}

void ACornucopiaGameState::MarkMatchEnded(int32 InWinnerTributeId)
{
	WinnerTributeId = InWinnerTributeId;
	VictorTributeId = InWinnerTributeId;
	if (MatchEndSurvivalSeconds <= 0.0f)
	{
		MatchEndSurvivalSeconds = FMath::Max(0.0f, MatchClockSeconds);
	}
	if (InWinnerTributeId == 0 && PlayerFinalRank <= 0)
	{
		PlayerFinalRank = 1;
	}
	SetMatchPhaseInternal(EMatchPhase::MatchEnded);
}

void ACornucopiaGameState::SetMatchPhaseMainMenu()
{
	WinnerTributeId = INDEX_NONE;
	VictorTributeId = INDEX_NONE;
	PlayerEliminations = 0;
	PlayerFinalRank = 0;
	PlayerEliminationCause.Reset();
	MatchEndSurvivalSeconds = 0.0f;
	bPlayerEliminated = false;
	KillfeedEntries.Reset();
	MatchClockSeconds = -DefaultCountdownSeconds;
	ActiveZonePhaseIndex = 0;
	SetMatchPhaseInternal(EMatchPhase::MainMenu);
}

void ACornucopiaGameState::SetMatchPhaseInitializing()
{
	WinnerTributeId = INDEX_NONE;
	VictorTributeId = INDEX_NONE;
	PlayerEliminations = 0;
	PlayerFinalRank = 0;
	PlayerEliminationCause.Reset();
	MatchEndSurvivalSeconds = 0.0f;
	bPlayerEliminated = false;
	KillfeedEntries.Reset();
	MatchClockSeconds = -DefaultCountdownSeconds;
	ActiveZonePhaseIndex = 0;
	SetMatchPhaseInternal(EMatchPhase::Initializing);
}

void ACornucopiaGameState::PushKillfeedEntry(int32 VictimId, int32 VictimDistrict, int32 AttackerId,
                                             int32 AttackerDistrict, const FString& CauseLabel)
{
	constexpr int32 MaxKillfeedEntries = 6;
	FKillfeedEntry Entry;
	Entry.MatchTimestampSeconds = MatchClockSeconds;
	Entry.WorldTimeAddedSeconds = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	Entry.VictimId = VictimId;
	Entry.VictimDistrict = (VictimDistrict >= 1 && VictimDistrict <= CornucopiaRoster::NumDistricts)
	                           ? VictimDistrict
	                           : CornucopiaRoster::ResolveDistrictNumber(VictimId);
	Entry.AttackerId = AttackerId;
	Entry.AttackerDistrict = (AttackerId >= 0)
	                             ? ((AttackerDistrict >= 1 && AttackerDistrict <= CornucopiaRoster::NumDistricts)
	                                    ? AttackerDistrict
	                                    : CornucopiaRoster::ResolveDistrictNumber(AttackerId))
	                             : 0;
	Entry.CauseLabel = CauseLabel;

	KillfeedEntries.Add(MoveTemp(Entry));
	while (KillfeedEntries.Num() > MaxKillfeedEntries)
	{
		KillfeedEntries.RemoveAt(0);
	}
}

void ACornucopiaGameState::RecordPlayerEliminatedOutcome(int32 InFinalRank, const FString& InCause,
                                                         float InSurvivalSeconds)
{
	bPlayerEliminated = true;
	if (PlayerFinalRank <= 0)
	{
		const int32 MaxRank = FMath::Max(2, TotalTributeCount);
		PlayerFinalRank = FMath::Clamp(InFinalRank, 2, MaxRank);
	}
	if (PlayerEliminationCause.IsEmpty())
	{
		PlayerEliminationCause = InCause;
	}
	if (MatchEndSurvivalSeconds <= 0.0f)
	{
		MatchEndSurvivalSeconds = FMath::Max(0.0f, InSurvivalSeconds);
	}
}

void ACornucopiaGameState::SetMatchPhaseInternal(EMatchPhase NewPhase)
{
	if (MatchPhase != NewPhase)
	{
		MatchPhase = NewPhase;
		OnMatchPhaseChanged.Broadcast(MatchPhase);
	}
}
