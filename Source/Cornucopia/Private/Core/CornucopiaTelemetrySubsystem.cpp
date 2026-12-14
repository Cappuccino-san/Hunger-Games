#include "Core/CornucopiaTelemetrySubsystem.h"
#include "Core/CornucopiaModule.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

void UCornucopiaTelemetrySubsystem::BeginMatchSession(const FMatchConfiguration& InConfig,
                                                      const FString& InArenaLayoutHash,
                                                      const FString& InCornucopiaArchetype,
                                                      const FString& InLootManifestHash,
                                                      const TMap<int32, FString>& InEquippedTokens)
{
	ActiveConfig = InConfig;
	ArenaLayoutHash = InArenaLayoutHash;
	if (!InCornucopiaArchetype.IsEmpty())
	{
		CornucopiaArchetype = InCornucopiaArchetype;
	}
	if (!InLootManifestHash.IsEmpty())
	{
		LootManifestHash = InLootManifestHash;
	}
	EquippedTokensByTributeId = InEquippedTokens;
	RosterByTributeId.Reset();
	const int32 TotalTributes = ActiveConfig.GetTotalTributeCount();
	RosterByTributeId.Reserve(TotalTributes);
	for (int32 TributeIdx = 0; TributeIdx < TotalTributes; ++TributeIdx)
	{
		RosterByTributeId.Add(TributeIdx, CornucopiaRoster::BuildIdentityForTribute(TributeIdx));
	}
	Eliminations.Reset();
	GamemakerEvents.Reset();
	ZonePhaseTransitions.Reset();
	StuckAgentFlags.Reset();
	AllianceEvents.Reset();
	UnnavigableSpawnCount = 0;
	bSessionActive = true;
}

void UCornucopiaTelemetrySubsystem::RecordCornucopiaManifest(const FString& InCornucopiaArchetype,
                                                             const FString& InLootManifestHash,
                                                             int32 InSpawnedLootCount, int32 InDroppedLootSlots,
                                                             float InMaxLootGroundGapCm)
{
	CornucopiaArchetype = InCornucopiaArchetype;
	LootManifestHash = InLootManifestHash;
	SpawnedLootCount = InSpawnedLootCount;
	DroppedLootSlots = InDroppedLootSlots;
	MaxLootGroundGapCm = InMaxLootGroundGapCm;

	UE_LOG(LogCornucopia, Log,
	       TEXT("Telemetry recorded Cornucopia manifest: Archetype=%s | LootManifestHash=%s | Spawned=%d | Dropped=%d "
	            "| MaxGroundGap=%.2f cm"),
	       *CornucopiaArchetype, *LootManifestHash, SpawnedLootCount, DroppedLootSlots, MaxLootGroundGapCm);
}

void UCornucopiaTelemetrySubsystem::RecordArenaMetrics(uint32 InHeightfieldCRC32, int32 InPlacedPodiumCount,
                                                       float InGenerationTimeSeconds)
{
	HeightfieldCRC32 = InHeightfieldCRC32;
	PlacedPodiumCount = InPlacedPodiumCount;
	GenerationTimeSeconds = InGenerationTimeSeconds;
}

void UCornucopiaTelemetrySubsystem::RecordEquippedToken(int32 TributeId, const FString& TokenRowName)
{
	if (TributeId >= 0 && !TokenRowName.IsEmpty())
	{
		EquippedTokensByTributeId.Add(TributeId, TokenRowName);
	}
}

FString UCornucopiaTelemetrySubsystem::GetEquippedTokenForTribute(int32 TributeId) const
{
	return EquippedTokensByTributeId.FindRef(TributeId);
}

void UCornucopiaTelemetrySubsystem::RecordTributeRoster(const TMap<int32, FTributeRosterIdentity>& InRoster)
{
	RosterByTributeId = InRoster;
}

void UCornucopiaTelemetrySubsystem::RecordTributeIdentity(const FTributeRosterIdentity& InIdentity)
{
	if (InIdentity.TributeId >= 0)
	{
		RosterByTributeId.Add(InIdentity.TributeId, InIdentity);
	}
}

bool UCornucopiaTelemetrySubsystem::GetTributeIdentity(int32 TributeId, FTributeRosterIdentity& OutIdentity) const
{
	if (const FTributeRosterIdentity* Found = RosterByTributeId.Find(TributeId))
	{
		OutIdentity = *Found;
		return true;
	}
	if (TributeId >= 0)
	{
		OutIdentity = CornucopiaRoster::BuildIdentityForTribute(TributeId);
		return true;
	}
	return false;
}

void UCornucopiaTelemetrySubsystem::RecordElimination(const FEliminationTelemetryRecord& Record)
{
	if (bSessionActive)
	{
		FEliminationTelemetryRecord Enriched = Record;
		if (Enriched.VictimId >= 0)
		{
			FTributeRosterIdentity VictimIdent;
			if (GetTributeIdentity(Enriched.VictimId, VictimIdent))
			{
				if (Enriched.VictimDistrict <= 0)
				{
					Enriched.VictimDistrict = VictimIdent.DistrictNumber;
				}
				if (Enriched.VictimBodyVariant.IsEmpty())
				{
					Enriched.VictimBodyVariant = CornucopiaRoster::BodyVariantToString(VictimIdent.BodyVariant);
				}
			}
		}
		if (Enriched.AttackerId >= 0)
		{
			FTributeRosterIdentity AttackerIdent;
			if (GetTributeIdentity(Enriched.AttackerId, AttackerIdent))
			{
				if (Enriched.AttackerDistrict <= 0)
				{
					Enriched.AttackerDistrict = AttackerIdent.DistrictNumber;
				}
				if (Enriched.AttackerBodyVariant.IsEmpty())
				{
					Enriched.AttackerBodyVariant = CornucopiaRoster::BodyVariantToString(AttackerIdent.BodyVariant);
				}
			}
		}
		Eliminations.Add(MoveTemp(Enriched));
	}
}

void UCornucopiaTelemetrySubsystem::RecordGamemakerTrigger(const FGamemakerTelemetryRecord& Record)
{
	// Allow logging in standalone headless automation tests as well as active match sessions
	GamemakerEvents.Add(Record);
}

void UCornucopiaTelemetrySubsystem::RecordZonePhaseTransition(const FGamemakerTelemetryRecord& Record)
{
	ZonePhaseTransitions.Add(Record);
}

void UCornucopiaTelemetrySubsystem::RecordStuckAgentFlag(const FStuckAgentTelemetryRecord& Record)
{
	if (bSessionActive)
	{
		StuckAgentFlags.Add(Record);
	}
}

void UCornucopiaTelemetrySubsystem::RecordAllianceEvent(const FAllianceTelemetryRecord& Record)
{
	// Allow alliance event logging even during standalone unit tests before BeginMatchSession
	AllianceEvents.Add(Record);
}

void UCornucopiaTelemetrySubsystem::RecordUnnavigableSpawn(int32 TributeId, const FVector& AttemptedLocation)
{
	if (bSessionActive)
	{
		++UnnavigableSpawnCount;
		UE_LOG(LogCornucopia, Error, TEXT("Unnavigable spawn detected for TributeId=%d at %s"), TributeId,
		       *AttemptedLocation.ToCompactString());
	}
}

bool UCornucopiaTelemetrySubsystem::FinalizeAndExportJson(int32 WinnerTributeId, float TotalDurationSeconds,
                                                          FString& OutFilePath, const FString& FileSuffix)
{
	if (!bSessionActive)
	{
		return false;
	}

	const FString ModeString =
	    ActiveConfig.MatchMode == EMatchMode::QuarterQuell48 ? TEXT("QuarterQuell48") : TEXT("Standard24");

	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetNumberField(TEXT("MatchSeed"), ActiveConfig.MatchSeed);
	Root->SetStringField(TEXT("MatchMode"), ModeString);
	Root->SetNumberField(TEXT("TotalTributes"), ActiveConfig.GetTotalTributeCount());
	Root->SetStringField(TEXT("ArenaLayoutHash"), ArenaLayoutHash);
	Root->SetStringField(TEXT("HeightfieldCRC32"), FString::Printf(TEXT("%08x"), HeightfieldCRC32));
	Root->SetNumberField(TEXT("PlacedPodiumCount"), PlacedPodiumCount);
	Root->SetNumberField(TEXT("GenerationTimeSeconds"), GenerationTimeSeconds);
	Root->SetStringField(TEXT("CornucopiaArchetype"), CornucopiaArchetype);
	Root->SetStringField(TEXT("LootManifestHash"), LootManifestHash);
	Root->SetNumberField(TEXT("SpawnedLootCount"), SpawnedLootCount);
	Root->SetNumberField(TEXT("DroppedLootSlots"), DroppedLootSlots);
	Root->SetNumberField(TEXT("MaxLootGroundGapCm"), MaxLootGroundGapCm);
	Root->SetNumberField(TEXT("WinnerTributeId"), WinnerTributeId);
	FTributeRosterIdentity WinnerIdent;
	if (WinnerTributeId >= 0 && GetTributeIdentity(WinnerTributeId, WinnerIdent))
	{
		Root->SetNumberField(TEXT("WinnerDistrict"), WinnerIdent.DistrictNumber);
		Root->SetStringField(TEXT("WinnerBodyVariant"), CornucopiaRoster::BodyVariantToString(WinnerIdent.BodyVariant));
	}
	Root->SetStringField(TEXT("WinnerToken"), EquippedTokensByTributeId.FindRef(WinnerTributeId));
	Root->SetNumberField(TEXT("DurationSeconds"), TotalDurationSeconds);
	Root->SetNumberField(TEXT("UnnavigableSpawns"), UnnavigableSpawnCount);

	const TSharedRef<FJsonObject> RosterObj = MakeShared<FJsonObject>();
	TArray<int32> SortedRosterIds;
	RosterByTributeId.GetKeys(SortedRosterIds);
	SortedRosterIds.Sort();
	for (const int32 Id : SortedRosterIds)
	{
		const FTributeRosterIdentity& Ident = RosterByTributeId[Id];
		const TSharedRef<FJsonObject> EntryObj = MakeShared<FJsonObject>();
		EntryObj->SetNumberField(TEXT("District"), Ident.DistrictNumber);
		EntryObj->SetStringField(TEXT("BodyVariant"), CornucopiaRoster::BodyVariantToString(Ident.BodyVariant));
		RosterObj->SetObjectField(FString::FromInt(Id), EntryObj);
	}
	Root->SetObjectField(TEXT("TributeRoster"), RosterObj);

	const TSharedRef<FJsonObject> TokensObj = MakeShared<FJsonObject>();
	TArray<int32> SortedIds;
	EquippedTokensByTributeId.GetKeys(SortedIds);
	SortedIds.Sort();
	for (const int32 Id : SortedIds)
	{
		TokensObj->SetStringField(FString::FromInt(Id), EquippedTokensByTributeId[Id]);
	}
	Root->SetObjectField(TEXT("EquippedTokens"), TokensObj);

	TArray<TSharedPtr<FJsonValue>> ElimValues;
	for (const FEliminationTelemetryRecord& E : Eliminations)
	{
		const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetNumberField(TEXT("Timestamp"), E.MatchTimestampSeconds);
		Obj->SetNumberField(TEXT("VictimId"), E.VictimId);
		Obj->SetNumberField(TEXT("VictimDistrict"), E.VictimDistrict);
		Obj->SetStringField(TEXT("VictimBodyVariant"), E.VictimBodyVariant);
		Obj->SetNumberField(TEXT("AttackerId"), E.AttackerId);
		Obj->SetNumberField(TEXT("AttackerDistrict"), E.AttackerDistrict);
		Obj->SetStringField(TEXT("AttackerBodyVariant"), E.AttackerBodyVariant);
		Obj->SetStringField(TEXT("VictimToken"), E.VictimToken);
		Obj->SetStringField(TEXT("AttackerToken"), E.AttackerToken);
		Obj->SetStringField(TEXT("DamageSource"), E.DamageSourceTag);
		Obj->SetNumberField(TEXT("X"), E.WorldLocation.X);
		Obj->SetNumberField(TEXT("Y"), E.WorldLocation.Y);
		Obj->SetNumberField(TEXT("Z"), E.WorldLocation.Z);
		ElimValues.Add(MakeShared<FJsonValueObject>(Obj));
	}
	Root->SetArrayField(TEXT("Eliminations"), ElimValues);

	TArray<TSharedPtr<FJsonValue>> GmValues;
	TArray<TSharedPtr<FJsonValue>> AllGamemakerTimelineValues;
	for (const FGamemakerTelemetryRecord& G : GamemakerEvents)
	{
		const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetNumberField(TEXT("Timestamp"), G.MatchTimestampSeconds);
		Obj->SetStringField(TEXT("EventRowName"), G.EventRowName);
		Obj->SetStringField(TEXT("TriggerReason"), G.TriggerReason);
		Obj->SetNumberField(TEXT("X"), G.TargetLocation.X);
		Obj->SetNumberField(TEXT("Y"), G.TargetLocation.Y);
		Obj->SetNumberField(TEXT("Z"), G.TargetLocation.Z);
		GmValues.Add(MakeShared<FJsonValueObject>(Obj));
		AllGamemakerTimelineValues.Add(MakeShared<FJsonValueObject>(Obj));
	}
	for (const FGamemakerTelemetryRecord& Z : ZonePhaseTransitions)
	{
		const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetNumberField(TEXT("Timestamp"), Z.MatchTimestampSeconds);
		Obj->SetStringField(TEXT("EventRowName"), Z.EventRowName);
		Obj->SetStringField(TEXT("TriggerReason"), Z.TriggerReason);
		Obj->SetNumberField(TEXT("X"), Z.TargetLocation.X);
		Obj->SetNumberField(TEXT("Y"), Z.TargetLocation.Y);
		Obj->SetNumberField(TEXT("Z"), Z.TargetLocation.Z);
		AllGamemakerTimelineValues.Add(MakeShared<FJsonValueObject>(Obj));
	}
	Root->SetArrayField(TEXT("GamemakerTriggers"), GmValues);
	Root->SetArrayField(TEXT("GamemakerEvents"), AllGamemakerTimelineValues);

	TArray<TSharedPtr<FJsonValue>> StuckValues;
	for (const FStuckAgentTelemetryRecord& S : StuckAgentFlags)
	{
		const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetNumberField(TEXT("Timestamp"), S.MatchTimestampSeconds);
		Obj->SetNumberField(TEXT("TributeId"), S.TributeId);
		Obj->SetNumberField(TEXT("DisplacementMeters"), S.DisplacementMeters);
		Obj->SetNumberField(TEXT("X"), S.WorldLocation.X);
		Obj->SetNumberField(TEXT("Y"), S.WorldLocation.Y);
		Obj->SetNumberField(TEXT("Z"), S.WorldLocation.Z);
		StuckValues.Add(MakeShared<FJsonValueObject>(Obj));
	}
	Root->SetArrayField(TEXT("StuckAgentFlags"), StuckValues);

	TArray<TSharedPtr<FJsonValue>> AllianceValues;
	for (const FAllianceTelemetryRecord& A : AllianceEvents)
	{
		const TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetNumberField(TEXT("Timestamp"), A.MatchTimestampSeconds);
		Obj->SetStringField(TEXT("EventType"), A.EventType);
		Obj->SetNumberField(TEXT("PackId"), A.PackId);
		Obj->SetNumberField(TEXT("PrimaryTributeId"), A.PrimaryTributeId);
		Obj->SetNumberField(TEXT("SecondaryTributeId"), A.SecondaryTributeId);
		Obj->SetNumberField(TEXT("PackSizeAfter"), A.PackSizeAfter);
		Obj->SetNumberField(TEXT("AliveTributeCount"), A.AliveTributeCount);
		Obj->SetStringField(TEXT("Reason"), A.Reason);
		AllianceValues.Add(MakeShared<FJsonValueObject>(Obj));
	}
	Root->SetArrayField(TEXT("AllianceEvents"), AllianceValues);

	FString OutputString;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutputString);
	FJsonSerializer::Serialize(Root, Writer);

	const FString TelemetryDir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Telemetry"));
	IFileManager::Get().MakeDirectory(*TelemetryDir, true);
	OutFilePath = FPaths::Combine(
	    TelemetryDir, FString::Printf(TEXT("match_%s_%d%s.json"), *ModeString, ActiveConfig.MatchSeed, *FileSuffix));

	const bool bSaved =
	    FFileHelper::SaveStringToFile(OutputString, *OutFilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	bSessionActive = false;

	UE_LOG(LogCornucopia, Log, TEXT("Telemetry exported (%s): %s"), bSaved ? TEXT("OK") : TEXT("FAILED"), *OutFilePath);
	return bSaved;
}
