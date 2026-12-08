#pragma once

#include "CoreMinimal.h"
#include "Core/CornucopiaTypes.h"
#include "Data/CornucopiaDataRows.h"
#include "Subsystems/WorldSubsystem.h"
#include "GamemakerDirectorSubsystem.generated.h"

class AActor;
class AHazardFirestormActor;
class AHazardToxicFogActor;
class AMuttationCharacter;
class ASponsorParachuteActor;
class ATributeCharacter;

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FNamedGamemakerEventEntry
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Gamemaker")
	FName RowName = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Gamemaker")
	FGamemakerEventRow Row;
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FTributeClusterInfo
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Gamemaker")
	bool bValid = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Gamemaker")
	FVector ClusterCenter = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Gamemaker")
	int32 ClusterSize = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Gamemaker")
	TWeakObjectPtr<ATributeCharacter> FocalTribute;
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FGamemakerDispatchResult
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Gamemaker")
	bool bTriggered = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Gamemaker")
	FName EventRowName = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Gamemaker")
	FName EventType = NAME_None;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Gamemaker")
	FString TriggerReason;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Gamemaker")
	FVector TargetLocation = FVector::ZeroVector;

	UPROPERTY(Transient)
	TArray<TWeakObjectPtr<AActor>> SpawnedActors;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnGamemakerEventTriggered, FName, EventRowName, FString, TriggerReason,
                                               FVector, TargetLocation);

/**
 * Capitol Gamemaker Pacing Director & Quarter Quell Modifier Subsystem (§1.1 / §3 M3 / [M3.04]):
 *  - Monitors time-since-last-elimination (>= 90 s in Standard24, >= 60 s tighter threshold in QuarterQuell48)
 *    and living-tribute spatial clustering heatmaps.
 *  - Uses an isolated UCornucopiaRNGSubsystem stream (ECornucopiaRNGChannel::Gamemaker) + DT_GamemakerEvents.csv
 *    to dispatch localized Firestorms, creeping Toxic Fog banks, 3-hound Muttation Packs, Acid Squalls, and
 *    Silver Parachute Sponsor Drops.
 *  - Logs every trigger to UCornucopiaTelemetrySubsystem and exposes diegetic HUD alerts & compass sponsor beacons.
 */
UCLASS()
class CORNUCOPIA_API UGamemakerDirectorSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// Pure Time-Based Gamemaker Schedule (>= 3:00 / 180 s, repeating deterministically independent of alive count)
	static constexpr float FirstAutonomousEventTimeSeconds = 180.0f; // 3:00 first autonomous Gamemaker event
	static constexpr float StandardCadenceSeconds = 165.0f;          // 150-180 s window (180, 345, 510, ...)
	static constexpr float QuarterQuellCadenceSeconds = 120.0f;      // Tighter ~120 s cadence in QuarterQuell48
	static constexpr float StandardStallThresholdSeconds = 90.0f;
	static constexpr float QuarterQuellStallThresholdSeconds = 60.0f;
	static constexpr float GlobalCooldownStandardSeconds = 45.0f;
	static constexpr float GlobalCooldownQuarterQuellSeconds = 30.0f;
	static constexpr float ClusterHeatmapRadiusCm = 6500.0f; // 65 m
	static constexpr int32 ClusterThresholdStandard = 4;
	static constexpr int32 ClusterThresholdQuarterQuell = 5;
	static constexpr int32 MuttationPackCount = 3;
	static constexpr float PacingEvalIntervalSeconds = 1.0f;
	static constexpr float FirestormMinMatchTimeSeconds = 300.0f; // >= 5:00 gate for autonomous GM_Firestorm
	static constexpr float EventCountdownLeadSeconds = 8.0f;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override { return bDirectorInitialized; }
	virtual bool IsTickableInEditor() const override { return false; }

	/** Loads all DT_GamemakerEvents rows (UDataTable -> CSV -> verbatim C++ fallback). */
	static TArray<FNamedGamemakerEventEntry> LoadAllGamemakerEvents();

	/** Initializes RNG stream, mode thresholds, and event catalog for a match. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Gamemaker")
	void InitializeForMatch(int32 InMatchSeed, EMatchMode InMatchMode);

	/** Resets stall timer when any tribute is eliminated. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Gamemaker")
	void NotifyEliminationOccurred(float MatchTimeSeconds);

	/**
	 * Core §3 M3 C++ contract:
	 * Evaluates stall timer (>= 90 s Standard / >= 60 s Quarter Quell) & cluster density heatmap at MatchTimeSeconds,
	 * dispatching a weighted DT_GamemakerEvents hazard when triggered.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Gamemaker")
	FGamemakerDispatchResult EvaluatePacing(float MatchTimeSeconds);

	/** Directly dispatches a named event (e.g. GM_Firestorm, Firestorm, GM_ToxicFog, GM_MuttationPack, GM_SponsorDrop,
	 * GM_AcidSquall) for PIE debug commands and automated verification. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Gamemaker")
	FGamemakerDispatchResult ForceTriggerEvent(FName EventIdOrType, bool bUseExplicitLocation = false,
	                                           FVector ExplicitTargetLocation = FVector::ZeroVector,
	                                           const FString& TriggerReason = TEXT("ManualOverride"));

	/** Computes the densest living-tribute cluster within ClusterHeatmapRadiusCm. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	FTributeClusterInfo ComputeDensestTributeCluster() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	float GetStallThresholdSeconds() const
	{
		return (MatchMode == EMatchMode::QuarterQuell48) ? QuarterQuellStallThresholdSeconds
		                                                 : StandardStallThresholdSeconds;
	}

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	float GetEventCadenceSeconds() const
	{
		return (MatchMode == EMatchMode::QuarterQuell48) ? QuarterQuellCadenceSeconds : StandardCadenceSeconds;
	}

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	float GetNextScheduledEventTimeSeconds() const { return NextScheduledEventTimeSeconds; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	float GetTimeSinceLastElimination(float CurrentMatchTimeSeconds) const
	{
		return FMath::Max(0.0f, CurrentMatchTimeSeconds - LastEliminationMatchTimeSeconds);
	}

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	int32 GetTotalEventsTriggered() const { return TotalEventsTriggered; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	const TArray<FNamedGamemakerEventEntry>& GetEventCatalog() const { return EventCatalog; }

	/** Returns active transient Gamemaker HUD alert banner (fades cleanly over MaxAgeSeconds). */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	bool GetActiveAlertBanner(float MaxAgeSeconds, FString& OutBannerText, float& OutAlpha,
	                          bool& OutIsSponsorDrop) const;

	/** Returns world location of the latest active/descending Silver Parachute Sponsor Drop for compass beacon pips. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	bool GetActiveSponsorDropLocation(FVector& OutLocation, bool& OutHasLanded) const;

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Gamemaker")
	bool ScheduleEventWithCountdown(FName EventIdOrType, float CountdownSeconds = 8.0f,
	                                bool bUseExplicitLocation = false,
	                                FVector ExplicitTargetLocation = FVector::ZeroVector,
	                                const FString& TriggerReason = TEXT("ScheduledCountdown"));

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	bool GetPendingEventCountdown(FString& OutEventLabel, float& OutSecondsRemaining,
	                              FVector& OutTargetLocation, FName& OutEventType) const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Gamemaker")
	FString FormatDirectorSummary() const;

	/** Allows tests to seed LastEliminationMatchTimeSeconds explicitly without advancing wall-clock time. */
	void SetLastEliminationMatchTimeForTest(float InMatchTimeSeconds)
	{
		LastEliminationMatchTimeSeconds = InMatchTimeSeconds;
	}

	UPROPERTY(BlueprintAssignable, Category = "Cornucopia|Gamemaker")
	FOnGamemakerEventTriggered OnGamemakerEventTriggered;

private:
	bool FindEventEntry(FName QueryIdOrType, FNamedGamemakerEventEntry& OutEntry) const;
	FVector SelectTargetLocationForEvent(const FNamedGamemakerEventEntry& Entry, const FTributeClusterInfo& Cluster,
	                                     ATributeCharacter*& OutFocalTribute);
	FGamemakerDispatchResult DispatchEventEntry(const FNamedGamemakerEventEntry& Entry, const FVector& TargetLoc,
	                                            ATributeCharacter* FocalTribute, float MatchTimeSeconds,
	                                            const FString& TriggerReason);
	float ResolveGroundZ(float WorldX, float WorldY, float FallbackZ) const;

	TArray<FNamedGamemakerEventEntry> EventCatalog;
	TMap<FName, float> LastEventTriggerTimeByRow;

	FRandomStream GamemakerRng;
	EMatchMode MatchMode = EMatchMode::Standard24;
	int32 MatchSeed = 1001;
	bool bDirectorInitialized = false;

	float LastEliminationMatchTimeSeconds = 0.0f;
	float LastGlobalTriggerMatchTimeSeconds = -1000.0f;
	float NextScheduledEventTimeSeconds = FirstAutonomousEventTimeSeconds;
	float PacingEvalAccumulator = 0.0f;
	int32 TotalEventsTriggered = 0;

	FString LastAlertBannerText;
	double LastAlertWorldTime = -100.0;
	bool bLastAlertWasSponsorDrop = false;

	UPROPERTY(Transient)
	TWeakObjectPtr<ASponsorParachuteActor> ActiveSponsorDrop;

	bool PickNextAutonomousEvent(float MatchTimeSeconds, FNamedGamemakerEventEntry& OutEntry,
	                             FVector& OutTargetLoc, ATributeCharacter*& OutFocalTribute,
	                             FString& OutReason);

	bool bHasPendingCountdownEvent = false;
	FNamedGamemakerEventEntry PendingCountdownEntry;
	FVector PendingCountdownLocation = FVector::ZeroVector;
	TWeakObjectPtr<ATributeCharacter> PendingCountdownFocalTribute;
	FString PendingCountdownReason;
	float PendingCountdownRemainingSeconds = 0.0f;
};
