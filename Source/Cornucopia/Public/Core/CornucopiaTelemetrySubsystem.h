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
	int32 AttackerId = -1;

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

	void RecordElimination(const FEliminationTelemetryRecord& Record);
	void RecordGamemakerTrigger(const FGamemakerTelemetryRecord& Record);
	void RecordStuckAgentFlag(const FStuckAgentTelemetryRecord& Record);
	void RecordUnnavigableSpawn(int32 TributeId, const FVector& AttemptedLocation);

	bool FinalizeAndExportJson(int32 WinnerTributeId, float TotalDurationSeconds, FString& OutFilePath);

private:
	FMatchConfiguration ActiveConfig;
	FString ArenaLayoutHash;
	FString CornucopiaArchetype;
	FString LootManifestHash;
	TMap<int32, FString> EquippedTokensByTributeId;
	TArray<FEliminationTelemetryRecord> Eliminations;
	TArray<FGamemakerTelemetryRecord> GamemakerEvents;
	TArray<FStuckAgentTelemetryRecord> StuckAgentFlags;
	int32 UnnavigableSpawnCount = 0;
	bool bSessionActive = false;
};
