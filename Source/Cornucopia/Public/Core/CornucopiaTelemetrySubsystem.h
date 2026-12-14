#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Core/CornucopiaTypes.h"
#include "CornucopiaTelemetrySubsystem.generated.h"

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FEliminationTelemetryRecord
{
	GENERATED_BODY()

	UPROPERTY()
	float MatchTimestampSeconds = 0.0f;

	UPROPERTY()
	int32 VictimId = -1;

	UPROPERTY()
	int32 VictimDistrict = 0;

	UPROPERTY()
	FString VictimBodyVariant;

	UPROPERTY()
	int32 AttackerId = -1;

	UPROPERTY()
	int32 AttackerDistrict = 0;

	UPROPERTY()
	FString AttackerBodyVariant;

	UPROPERTY()
	FString VictimToken;

	UPROPERTY()
	FString AttackerToken;

	UPROPERTY()
	FString DamageSourceTag;

	UPROPERTY()
	FVector WorldLocation = FVector::ZeroVector;
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FGamemakerTelemetryRecord
{
	GENERATED_BODY()

	UPROPERTY()
	float MatchTimestampSeconds = 0.0f;

	UPROPERTY()
	FString EventRowName;

	UPROPERTY()
	FString TriggerReason;

	UPROPERTY()
	FVector TargetLocation = FVector::ZeroVector;
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FStuckAgentTelemetryRecord
{
	GENERATED_BODY()

	UPROPERTY()
	float MatchTimestampSeconds = 0.0f;

	UPROPERTY()
	int32 TributeId = -1;

	UPROPERTY()
	float DisplacementMeters = 0.0f;

	UPROPERTY()
	FVector WorldLocation = FVector::ZeroVector;
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FAllianceTelemetryRecord
{
	GENERATED_BODY()

	UPROPERTY()
	float MatchTimestampSeconds = 0.0f;

	UPROPERTY()
	FString EventType;

	UPROPERTY()
	int32 PackId = INDEX_NONE;

	UPROPERTY()
	int32 PrimaryTributeId = INDEX_NONE;

	UPROPERTY()
	int32 SecondaryTributeId = INDEX_NONE;

	UPROPERTY()
	int32 PackSizeAfter = 0;

	UPROPERTY()
	int32 AliveTributeCount = 0;

	UPROPERTY()
	FString Reason;
};

/**
 * Exports deterministic per-match JSON telemetry to:
 * Saved/Telemetry/match_<mode>_<seed>.json
 */
UCLASS()
class CORNUCOPIA_API UCornucopiaTelemetrySubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	void BeginMatchSession(const FMatchConfiguration& InConfig, const FString& InArenaLayoutHash,
	                       const FString& InCornucopiaArchetype, const FString& InLootManifestHash,
	                       const TMap<int32, FString>& InEquippedTokens);

	void RecordCornucopiaManifest(const FString& InCornucopiaArchetype, const FString& InLootManifestHash,
	                              int32 InSpawnedLootCount, int32 InDroppedLootSlots, float InMaxLootGroundGapCm);

	void RecordArenaMetrics(uint32 InHeightfieldCRC32, int32 InPlacedPodiumCount, float InGenerationTimeSeconds);

	void RecordEquippedToken(int32 TributeId, const FString& TokenRowName);
	FString GetEquippedTokenForTribute(int32 TributeId) const;

	void RecordTributeRoster(const TMap<int32, FTributeRosterIdentity>& InRoster);
	void RecordTributeIdentity(const FTributeRosterIdentity& InIdentity);
	bool GetTributeIdentity(int32 TributeId, FTributeRosterIdentity& OutIdentity) const;

	const FString& GetCornucopiaArchetype() const { return CornucopiaArchetype; }
	const FString& GetLootManifestHash() const { return LootManifestHash; }
	int32 GetSpawnedLootCount() const { return SpawnedLootCount; }
	int32 GetDroppedLootSlots() const { return DroppedLootSlots; }
	float GetMaxLootGroundGapCm() const { return MaxLootGroundGapCm; }

	void RecordElimination(const FEliminationTelemetryRecord& Record);
	const TArray<FEliminationTelemetryRecord>& GetEliminations() const { return Eliminations; }
	void RecordGamemakerTrigger(const FGamemakerTelemetryRecord& Record);
	const TArray<FGamemakerTelemetryRecord>& GetGamemakerTriggers() const { return GamemakerEvents; }
	void RecordZonePhaseTransition(const FGamemakerTelemetryRecord& Record);
	const TArray<FGamemakerTelemetryRecord>& GetZonePhaseTransitions() const { return ZonePhaseTransitions; }
	void RecordStuckAgentFlag(const FStuckAgentTelemetryRecord& Record);
	void RecordAllianceEvent(const FAllianceTelemetryRecord& Record);
	const TArray<FAllianceTelemetryRecord>& GetAllianceEvents() const { return AllianceEvents; }
	void RecordUnnavigableSpawn(int32 TributeId, const FVector& AttemptedLocation);

	bool FinalizeAndExportJson(int32 WinnerTributeId, float TotalDurationSeconds, FString& OutFilePath,
	                           const FString& FileSuffix = TEXT(""));

private:
	FMatchConfiguration ActiveConfig;
	FString ArenaLayoutHash;
	FString CornucopiaArchetype;
	FString LootManifestHash;
	TMap<int32, FString> EquippedTokensByTributeId;
	TMap<int32, FTributeRosterIdentity> RosterByTributeId;
	TArray<FEliminationTelemetryRecord> Eliminations;
	TArray<FGamemakerTelemetryRecord> GamemakerEvents;
	TArray<FGamemakerTelemetryRecord> ZonePhaseTransitions;
	TArray<FStuckAgentTelemetryRecord> StuckAgentFlags;
	TArray<FAllianceTelemetryRecord> AllianceEvents;
	uint32 HeightfieldCRC32 = 0;
	int32 PlacedPodiumCount = 0;
	float GenerationTimeSeconds = 0.0f;
	int32 SpawnedLootCount = 0;
	int32 DroppedLootSlots = 0;
	float MaxLootGroundGapCm = 0.0f;
	int32 UnnavigableSpawnCount = 0;
	bool bSessionActive = false;
};
