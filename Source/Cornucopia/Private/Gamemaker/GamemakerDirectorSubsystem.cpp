#include "Gamemaker/GamemakerDirectorSubsystem.h"
#include "Arena/ArenaGeneratorSubsystem.h"
#include "Arena/ArenaHazardZoneActor.h"
#include "Arena/ArenaWaypointGraph.h"
#include "Character/TributeCharacter.h"
#include "Core/CornucopiaGameState.h"
#include "Core/CornucopiaModule.h"
#include "Core/CornucopiaRNGSubsystem.h"
#include "Core/CornucopiaTelemetrySubsystem.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Gamemaker/HazardFirestormActor.h"
#include "Gamemaker/HazardToxicFogActor.h"
#include "Gamemaker/MuttationCharacter.h"
#include "Gamemaker/SponsorParachuteActor.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"

namespace
{
TArray<FNamedGamemakerEventEntry> BuildVerbatimFallbackGamemakerEvents()
{
	TArray<FNamedGamemakerEventEntry> Out;
	Out.Reserve(5);

	auto Add = [&Out](const TCHAR* RowId, const TCHAR* Name, const TCHAR* Type, float StdW, float QQW, float MinT,
	                  float Dur, float RadM, float Dps, float Cd, bool bCluster)
	{
		FNamedGamemakerEventEntry E;
		E.RowName = FName(RowId);
		E.Row.DisplayName = Name;
		E.Row.EventType = FName(Type);
		E.Row.StandardWeight = StdW;
		E.Row.QuarterQuellWeight = QQW;
		E.Row.MinMatchTimeSeconds = MinT;
		E.Row.DurationSeconds = Dur;
		E.Row.EffectRadiusMeters = RadM;
		E.Row.DamagePerSecond = Dps;
		E.Row.CooldownSeconds = Cd;
		E.Row.bTargetsCluster = bCluster;
		Out.Add(MoveTemp(E));
	};

	Add(TEXT("GM_Firestorm"), TEXT("Localized Rolling Firestorm"), TEXT("Firestorm"), 1.20f, 1.60f, 150.0f, 55.0f,
	    65.0f, 14.0f, 150.0f, true);
	Add(TEXT("GM_ToxicFog"), TEXT("Creeping Toxic Fog Bank"), TEXT("ToxicFog"), 1.10f, 1.80f, 180.0f, 70.0f, 80.0f,
	    8.5f, 140.0f, true);
	Add(TEXT("GM_MuttationPack"), TEXT("3-Hound Muttation Pack"), TEXT("MuttationPack"), 0.90f, 1.40f, 240.0f, 90.0f,
	    110.0f, 18.0f, 200.0f, true);
	Add(TEXT("GM_SponsorDrop"), TEXT("Silver Parachute Sponsor Drop"), TEXT("SponsorDrop"), 1.30f, 1.25f, 120.0f, 45.0f,
	    35.0f, 0.0f, 120.0f, false);
	Add(TEXT("GM_AcidSquall"), TEXT("Corrosive Acid Rain Squall"), TEXT("AcidSquall"), 0.50f, 1.35f, 210.0f, 40.0f,
	    95.0f, 6.0f, 180.0f, true);
	return Out;
}

bool ParseGamemakerEventsFromCSV(TArray<FNamedGamemakerEventEntry>& Out)
{
	const FString CsvPath = FPaths::Combine(FPaths::ProjectDir(), TEXT("Data/Tables/DT_GamemakerEvents.csv"));
	FString FileText;
	if (!FFileHelper::LoadFileToString(FileText, *CsvPath))
	{
		return false;
	}

	TArray<FString> Lines;
	FileText.ParseIntoArrayLines(Lines, /*bCullEmpty=*/true);
	if (Lines.Num() <= 1)
	{
		return false;
	}

	Out.Reset();
	for (int32 i = 1; i < Lines.Num(); ++i)
	{
		TArray<FString> Cols;
		Lines[i].ParseIntoArray(Cols, TEXT(","), /*bCullEmpty=*/false);
		if (Cols.Num() < 11)
		{
			continue;
		}
		FNamedGamemakerEventEntry E;
		E.RowName = FName(*Cols[0].TrimStartAndEnd());
		E.Row.DisplayName = Cols[1].TrimStartAndEnd();
		E.Row.EventType = FName(*Cols[2].TrimStartAndEnd());
		E.Row.StandardWeight = FCString::Atof(*Cols[3]);
		E.Row.QuarterQuellWeight = FCString::Atof(*Cols[4]);
		E.Row.MinMatchTimeSeconds = FCString::Atof(*Cols[5]);
		E.Row.DurationSeconds = FCString::Atof(*Cols[6]);
		E.Row.EffectRadiusMeters = FCString::Atof(*Cols[7]);
		E.Row.DamagePerSecond = FCString::Atof(*Cols[8]);
		E.Row.CooldownSeconds = FCString::Atof(*Cols[9]);
		E.Row.bTargetsCluster = Cols[10].TrimStartAndEnd().Equals(TEXT("True"), ESearchCase::IgnoreCase);
		Out.Add(MoveTemp(E));
	}

	return !Out.IsEmpty();
}

template <typename TBaseActor> UClass* TryResolveOptionalGamemakerBP(const TCHAR* SoftClassPathStr)
{
	const FSoftClassPath Path(SoftClassPathStr);
	const FString PkgName = Path.GetLongPackageName();
	if (!PkgName.IsEmpty() && FPackageName::DoesPackageExist(PkgName))
	{
		if (UClass* Loaded = Path.TryLoadClass<TBaseActor>())
		{
			return Loaded;
		}
	}
	return TBaseActor::StaticClass();
}
} // namespace

TArray<FNamedGamemakerEventEntry> UGamemakerDirectorSubsystem::LoadAllGamemakerEvents()
{
	TArray<FNamedGamemakerEventEntry> Result;

	// 1. Try imported UDataTable asset first
	static const FSoftObjectPath TablePath(TEXT("/Game/Cornucopia/Data/DT_GamemakerEvents.DT_GamemakerEvents"));
	if (FPackageName::DoesPackageExist(TablePath.GetLongPackageName()))
	{
		if (const UDataTable* Table = Cast<UDataTable>(TablePath.TryLoad()))
		{
			const TArray<FName> RowNames = Table->GetRowNames();
			for (const FName& RowName : RowNames)
			{
				if (const FGamemakerEventRow* Row = Table->FindRow<FGamemakerEventRow>(RowName, TEXT("LoadGamemaker")))
				{
					FNamedGamemakerEventEntry Entry;
					Entry.RowName = RowName;
					Entry.Row = *Row;
					Result.Add(MoveTemp(Entry));
				}
			}
			if (!Result.IsEmpty())
			{
				Result.Sort([](const FNamedGamemakerEventEntry& A, const FNamedGamemakerEventEntry& B)
				            { return A.RowName.FastLess(B.RowName); });
				return Result;
			}
		}
	}

	// 2. Fallback to raw Data/Tables/DT_GamemakerEvents.csv
	if (ParseGamemakerEventsFromCSV(Result))
	{
		return Result;
	}

	// 3. Verbatim C++ fallback
	return BuildVerbatimFallbackGamemakerEvents();
}

void UGamemakerDirectorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	EventCatalog = LoadAllGamemakerEvents();
	bDirectorInitialized = false;
	TotalEventsTriggered = 0;
	LastEliminationMatchTimeSeconds = 0.0f;
	LastGlobalTriggerMatchTimeSeconds = -1000.0f;
	NextScheduledEventTimeSeconds = FirstAutonomousEventTimeSeconds;
	bHasPendingCountdownEvent = false;
	PendingCountdownRemainingSeconds = 0.0f;
	PacingEvalAccumulator = 0.0f;
	LastEventTriggerTimeByRow.Reset();
	LastAlertBannerText.Reset();
	LastAlertWorldTime = -100.0;
	bLastAlertWasSponsorDrop = false;
	ActiveSponsorDrop.Reset();
}

void UGamemakerDirectorSubsystem::Deinitialize()
{
	LastEventTriggerTimeByRow.Reset();
	ActiveSponsorDrop.Reset();
	Super::Deinitialize();
}

TStatId UGamemakerDirectorSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UGamemakerDirectorSubsystem, STATGROUP_Tickables);
}

void UGamemakerDirectorSubsystem::InitializeForMatch(int32 InMatchSeed, EMatchMode InMatchMode)
{
	MatchSeed = InMatchSeed;
	MatchMode = InMatchMode;
	if (EventCatalog.IsEmpty())
	{
		EventCatalog = LoadAllGamemakerEvents();
	}

	const int32 DerivedSeed = UCornucopiaRNGSubsystem::DeriveChannelSeed(MatchSeed, ECornucopiaRNGChannel::Gamemaker);
	GamemakerRng.Initialize(DerivedSeed);

	LastEliminationMatchTimeSeconds = 0.0f;
	LastGlobalTriggerMatchTimeSeconds = -1000.0f;
	NextScheduledEventTimeSeconds = FirstAutonomousEventTimeSeconds;
	bHasPendingCountdownEvent = false;
	PendingCountdownRemainingSeconds = 0.0f;
	PacingEvalAccumulator = 0.0f;
	TotalEventsTriggered = 0;
	LastEventTriggerTimeByRow.Reset();
	LastAlertBannerText.Reset();
	LastAlertWorldTime = -100.0;
	bLastAlertWasSponsorDrop = false;
	ActiveSponsorDrop.Reset();
	bDirectorInitialized = true;

	UE_LOG(LogCornucopia, Log,
	       TEXT("UGamemakerDirectorSubsystem initialized: Seed=%d Mode=%s FirstEvent=%.0f s Cadence=%.0f s Events=%d"),
	       MatchSeed, MatchMode == EMatchMode::QuarterQuell48 ? TEXT("QuarterQuell48") : TEXT("Standard24"),
	       FirstAutonomousEventTimeSeconds, GetEventCadenceSeconds(), EventCatalog.Num());
}

void UGamemakerDirectorSubsystem::NotifyEliminationOccurred(float MatchTimeSeconds)
{
	LastEliminationMatchTimeSeconds = FMath::Max(LastEliminationMatchTimeSeconds, FMath::Max(0.0f, MatchTimeSeconds));
}

void UGamemakerDirectorSubsystem::Tick(float DeltaTime)
{
	if (!bDirectorInitialized || DeltaTime <= 0.0f)
	{
		return;
	}

	const UWorld* World = GetWorld();
	const ACornucopiaGameState* GS = World ? World->GetGameState<ACornucopiaGameState>() : nullptr;
	if (!GS || GS->GetMatchPhase() != EMatchPhase::ActiveMatch || MatchMode == EMatchMode::ShowcaseTest ||
	    GS->GetMatchMode() == EMatchMode::ShowcaseTest)
	{
		return;
	}

	const float EffectiveMatchTime =
	    FMath::Max(0.0f, GS->GetMatchClockSeconds() + AArenaHazardZoneActor::PodiumDurationOffsetSeconds);

	// Step any active 8-second pre-event countdown (Dogs, Supply Drop, etc.)
	if (bHasPendingCountdownEvent)
	{
		PendingCountdownRemainingSeconds -= DeltaTime;
		if (PendingCountdownRemainingSeconds <= 0.0f)
		{
			bHasPendingCountdownEvent = false;
			PendingCountdownRemainingSeconds = 0.0f;
			DispatchEventEntry(PendingCountdownEntry, PendingCountdownLocation, PendingCountdownFocalTribute.Get(),
			                   EffectiveMatchTime, PendingCountdownReason);
		}
		return;
	}

	PacingEvalAccumulator += DeltaTime;
	if (PacingEvalAccumulator >= PacingEvalIntervalSeconds)
	{
		PacingEvalAccumulator = 0.0f;
		if (EffectiveMatchTime >= FirstAutonomousEventTimeSeconds &&
		    EffectiveMatchTime >= NextScheduledEventTimeSeconds)
		{
			FNamedGamemakerEventEntry Picked;
			FVector TargetLoc = FVector::ZeroVector;
			ATributeCharacter* Focal = nullptr;
			FString Reason;
			if (PickNextAutonomousEvent(EffectiveMatchTime, Picked, TargetLoc, Focal, Reason))
			{
				NextScheduledEventTimeSeconds = EffectiveMatchTime + GetEventCadenceSeconds();
				const FName EvType = Picked.Row.EventType;
				const bool bHasActorTelegraph =
				    (EvType == FName(TEXT("ToxicFog")) || EvType == FName(TEXT("Firestorm")) ||
				     EvType == FName(TEXT("AcidSquall")));
				if (bHasActorTelegraph)
				{
					// Fog/Firestorm/AcidSquall run their own 8-second zero-damage ground-ring telegraph immediately
					DispatchEventEntry(Picked, TargetLoc, Focal, EffectiveMatchTime, Reason);
				}
				else
				{
					// Dogs (MuttationPack), Supply Drops, etc. run an 8-second on-screen countdown before spawning
					bHasPendingCountdownEvent = true;
					PendingCountdownEntry = Picked;
					PendingCountdownLocation = TargetLoc;
					PendingCountdownFocalTribute = Focal;
					PendingCountdownReason = Reason;
					PendingCountdownRemainingSeconds = EventCountdownLeadSeconds;
				}
			}
		}
	}
}

FTributeClusterInfo UGamemakerDirectorSubsystem::ComputeDensestTributeCluster() const
{
	FTributeClusterInfo Result;
	const UWorld* World = GetWorld();
	if (!World)
	{
		return Result;
	}

	TArray<ATributeCharacter*> LivingTributes;
	for (TActorIterator<ATributeCharacter> It(const_cast<UWorld*>(World)); It; ++It)
	{
		ATributeCharacter* T = *It;
		if (IsValid(T) && !T->IsDead() && !T->IsPodiumLocked() && !T->IsTrainingDummy())
		{
			LivingTributes.Add(T);
		}
	}

	if (LivingTributes.IsEmpty())
	{
		return Result;
	}

	// Deterministic ordering by TributeId so cluster ties break reproducibly across runs
	LivingTributes.Sort([](const ATributeCharacter& A, const ATributeCharacter& B)
	                    { return A.GetTributeId() < B.GetTributeId(); });

	const float RadiusSq = ClusterHeatmapRadiusCm * ClusterHeatmapRadiusCm;
	int32 BestCount = 0;
	FVector BestCentroid = LivingTributes[0]->GetActorLocation();
	ATributeCharacter* BestFocal = LivingTributes[0];

	for (ATributeCharacter* Anchor : LivingTributes)
	{
		const FVector AnchorLoc = Anchor->GetActorLocation();
		int32 Count = 0;
		FVector SumLoc = FVector::ZeroVector;
		for (const ATributeCharacter* Other : LivingTributes)
		{
			if (FVector::DistSquared2D(AnchorLoc, Other->GetActorLocation()) <= RadiusSq)
			{
				++Count;
				SumLoc += Other->GetActorLocation();
			}
		}

		if (Count > BestCount)
		{
			BestCount = Count;
			BestCentroid = SumLoc / static_cast<float>(FMath::Max(1, Count));
			BestFocal = Anchor;
		}
	}

	Result.bValid = (BestCount > 0);
	Result.ClusterSize = BestCount;
	Result.ClusterCenter = BestCentroid;
	Result.FocalTribute = BestFocal;
	return Result;
}

FGamemakerDispatchResult UGamemakerDirectorSubsystem::EvaluatePacing(float MatchTimeSeconds)
{
	FGamemakerDispatchResult Result;

	if (!bDirectorInitialized)
	{
		int32 Seed = 1001;
		EMatchMode Mode = EMatchMode::Standard24;
		if (const UWorld* World = GetWorld())
		{
			if (const ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
			{
				Seed = GS->GetMatchSeed();
				Mode = GS->GetMatchMode();
			}
		}
		InitializeForMatch(Seed, Mode);
	}

	// Pure time-based autonomous schedule: never fire before 3:00 (180 s) or before the next scheduled cadence slot.
	if (MatchTimeSeconds < FirstAutonomousEventTimeSeconds || MatchTimeSeconds < NextScheduledEventTimeSeconds)
	{
		return Result;
	}

	// Only require ActiveMatch with > 1 alive tribute (independent of alive count threshold or time-since-elimination).
	const UWorld* World = GetWorld();
	if (const ACornucopiaGameState* GS = World ? World->GetGameState<ACornucopiaGameState>() : nullptr)
	{
		if (GS->GetMatchPhase() != EMatchPhase::ActiveMatch || GS->GetAliveTributeCount() <= 1)
		{
			return Result;
		}
	}

	int32 LivingTributeActors = 0;
	if (World)
	{
		for (TActorIterator<ATributeCharacter> It(const_cast<UWorld*>(World)); It; ++It)
		{
			const ATributeCharacter* T = *It;
			if (IsValid(T) && !T->IsDead() && !T->IsPodiumLocked() && !T->IsTrainingDummy())
			{
				++LivingTributeActors;
			}
		}
		if (LivingTributeActors <= 1)
		{
			return Result;
		}
	}

	const bool bQuarterQuell = (MatchMode == EMatchMode::QuarterQuell48);
	const float CadenceSeconds = GetEventCadenceSeconds();

	// Collect eligible DT_GamemakerEvents rows:
	// - Non-Firestorm events (ToxicFog, MuttationPack, SponsorDrop, AcidSquall) join at >= 180 s (3:00)
	// - GM_Firestorm strictly joins at >= 300 s (5:00)
	TArray<const FNamedGamemakerEventEntry*> Eligible;
	TArray<float> Weights;
	float TotalWeight = 0.0f;

	for (const FNamedGamemakerEventEntry& Entry : EventCatalog)
	{
		const bool bIsFirestorm =
		    (Entry.RowName == FName(TEXT("GM_Firestorm")) || Entry.Row.EventType == FName(TEXT("Firestorm")));
		if (bIsFirestorm && MatchTimeSeconds < FirestormMinMatchTimeSeconds)
		{
			continue;
		}

		if (const float* LastTime = LastEventTriggerTimeByRow.Find(Entry.RowName))
		{
			if ((MatchTimeSeconds - *LastTime) < Entry.Row.CooldownSeconds)
			{
				continue;
			}
		}

		const float W = bQuarterQuell ? Entry.Row.QuarterQuellWeight : Entry.Row.StandardWeight;
		if (W <= 0.0f)
		{
			continue;
		}
		Eligible.Add(&Entry);
		Weights.Add(W);
		TotalWeight += W;
	}

	if (Eligible.IsEmpty() || TotalWeight <= KINDA_SMALL_NUMBER)
	{
		return Result;
	}

	const float Roll = GamemakerRng.FRandRange(0.0f, TotalWeight);
	float Accum = 0.0f;
	const FNamedGamemakerEventEntry* Picked = Eligible.Last();
	for (int32 i = 0; i < Eligible.Num(); ++i)
	{
		Accum += Weights[i];
		if (Roll <= Accum)
		{
			Picked = Eligible[i];
			break;
		}
	}

	const FString TriggerReason =
	    FString::Printf(TEXT("TimeSchedule(T=%.0fs,Cadence=%.0fs)"), MatchTimeSeconds, CadenceSeconds);

	const FTributeClusterInfo Cluster = ComputeDensestTributeCluster();
	ATributeCharacter* FocalTribute = nullptr;
	const FVector TargetLoc = SelectTargetLocationForEvent(*Picked, Cluster, FocalTribute);
	FGamemakerDispatchResult Dispatch =
	    DispatchEventEntry(*Picked, TargetLoc, FocalTribute, MatchTimeSeconds, TriggerReason);
	if (Dispatch.bTriggered)
	{
		NextScheduledEventTimeSeconds = MatchTimeSeconds + CadenceSeconds;
	}
	return Dispatch;
}

bool UGamemakerDirectorSubsystem::FindEventEntry(FName QueryIdOrType, FNamedGamemakerEventEntry& OutEntry) const
{
	const FString QueryLower = QueryIdOrType.ToString().TrimStartAndEnd().ToLower();
	if (QueryLower.IsEmpty())
	{
		return false;
	}

	for (const FNamedGamemakerEventEntry& Entry : EventCatalog)
	{
		if (Entry.RowName.ToString().ToLower() == QueryLower ||
		    Entry.Row.EventType.ToString().ToLower() == QueryLower ||
		    Entry.RowName.ToString().ToLower().Contains(QueryLower) ||
		    Entry.Row.EventType.ToString().ToLower().Contains(QueryLower))
		{
			OutEntry = Entry;
			return true;
		}
	}
	return false;
}

FGamemakerDispatchResult UGamemakerDirectorSubsystem::ForceTriggerEvent(FName EventIdOrType, bool bUseExplicitLocation,
                                                                        FVector ExplicitTargetLocation,
                                                                        const FString& TriggerReason)
{
	FGamemakerDispatchResult Result;
	if (!bDirectorInitialized)
	{
		int32 Seed = 1001;
		EMatchMode Mode = EMatchMode::Standard24;
		if (const UWorld* World = GetWorld())
		{
			if (const ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
			{
				Seed = GS->GetMatchSeed();
				Mode = GS->GetMatchMode();
			}
		}
		InitializeForMatch(Seed, Mode);
	}

	FNamedGamemakerEventEntry Entry;
	if (!FindEventEntry(EventIdOrType, Entry))
	{
		UE_LOG(LogCornucopia, Warning, TEXT("UGamemakerDirectorSubsystem::ForceTriggerEvent unknown event '%s'"),
		       *EventIdOrType.ToString());
		return Result;
	}

	const FTributeClusterInfo Cluster = ComputeDensestTributeCluster();
	ATributeCharacter* FocalTribute = Cluster.FocalTribute.Get();
	FVector TargetLoc =
	    bUseExplicitLocation ? ExplicitTargetLocation : SelectTargetLocationForEvent(Entry, Cluster, FocalTribute);

	float MatchTime = 0.0f;
	if (const UWorld* World = GetWorld())
	{
		if (const ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
		{
			MatchTime =
			    FMath::Max(0.0f, GS->GetMatchClockSeconds() + AArenaHazardZoneActor::PodiumDurationOffsetSeconds);
		}
	}

	return DispatchEventEntry(Entry, TargetLoc, FocalTribute, MatchTime, TriggerReason);
}

float UGamemakerDirectorSubsystem::ResolveGroundZ(float WorldX, float WorldY, float FallbackZ) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return FallbackZ;
	}

	float SampleZ = FallbackZ;
	if (const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
	{
		if (!ArenaGen->GetTerrainChunks().IsEmpty())
		{
			SampleZ = ArenaGen->SampleHeightAtWorldXY(WorldX, WorldY);
		}
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(CornucopiaGamemakerGround), /*bTraceComplex=*/true);
	FHitResult Hit;
	if (World->LineTraceSingleByChannel(Hit, FVector(WorldX, WorldY, SampleZ + 3500.0f),
	                                    FVector(WorldX, WorldY, SampleZ - 3500.0f), ECC_WorldStatic, Params))
	{
		return static_cast<float>(Hit.ImpactPoint.Z);
	}
	return SampleZ;
}

FVector UGamemakerDirectorSubsystem::SelectTargetLocationForEvent(const FNamedGamemakerEventEntry& Entry,
                                                                  const FTributeClusterInfo& Cluster,
                                                                  ATributeCharacter*& OutFocalTribute)
{
	OutFocalTribute = Cluster.FocalTribute.Get();
	const UWorld* World = GetWorld();
	FVector SafeCenter = FVector::ZeroVector;
	float SafeRadiusCm = 35000.0f;
	const AArenaHazardZoneActor* Zone = AArenaHazardZoneActor::FindActiveHazardZone(World);
	if (Zone)
	{
		SafeCenter = Zone->GetCurrentSafeCenter();
		SafeRadiusCm = FMath::Max(2500.0f, Zone->GetCurrentSafeRadiusCm());
	}

	const float MaxEventRadiusCm = SafeRadiusCm * 0.80f;

	auto ClampInsideSafeZone = [&](const FVector& InPos) -> FVector
	{
		FVector Out = InPos;
		const FVector Delta2D(Out.X - SafeCenter.X, Out.Y - SafeCenter.Y, 0.0);
		const float Dist2D = static_cast<float>(Delta2D.Size2D());
		if (Dist2D > MaxEventRadiusCm && Dist2D > KINDA_SMALL_NUMBER)
		{
			const FVector Dir2D = Delta2D / Dist2D;
			Out.X = SafeCenter.X + Dir2D.X * MaxEventRadiusCm;
			Out.Y = SafeCenter.Y + Dir2D.Y * MaxEventRadiusCm;
		}
		Out.Z = ResolveGroundZ(static_cast<float>(Out.X), static_cast<float>(Out.Y), static_cast<float>(SafeCenter.Z));
		return Out;
	};

	// Gather active living tributes currently inside the safe zone so events spawn near active play (not in closed
	// storm)
	TArray<ATributeCharacter*> SafeTributes;
	ATributeCharacter* SafePlayerTribute = nullptr;
	if (World)
	{
		for (TActorIterator<ATributeCharacter> It(const_cast<UWorld*>(World)); It; ++It)
		{
			ATributeCharacter* T = *It;
			if (!IsValid(T) || T->IsDead() || T->IsPodiumLocked() || T->IsTrainingDummy())
			{
				continue;
			}
			const float DistFromSafe = static_cast<float>(FVector::Dist2D(T->GetActorLocation(), SafeCenter));
			if (DistFromSafe <= SafeRadiusCm)
			{
				SafeTributes.Add(T);
				if (!T->IsAISimulatedTribute())
				{
					SafePlayerTribute = T;
				}
			}
		}
	}

	SafeTributes.Sort([](const ATributeCharacter& A, const ATributeCharacter& B)
	                  { return A.GetTributeId() < B.GetTributeId(); });

	if (Entry.Row.bTargetsCluster)
	{
		// Prefer cluster center if it lies inside the safe zone; otherwise pick a safe-zone tribute near active play.
		if (Cluster.bValid &&
		    static_cast<float>(FVector::Dist2D(Cluster.ClusterCenter, SafeCenter)) <= SafeRadiusCm * 0.90f)
		{
			return ClampInsideSafeZone(Cluster.ClusterCenter);
		}
		if (IsValid(SafePlayerTribute))
		{
			OutFocalTribute = SafePlayerTribute;
			const float Angle = GamemakerRng.FRandRange(0.0f, UE_TWO_PI);
			const float OffsetCm = GamemakerRng.FRandRange(1200.0f, FMath::Min(3000.0f, MaxEventRadiusCm * 0.4f));
			return ClampInsideSafeZone(SafePlayerTribute->GetActorLocation() +
			                           FVector(FMath::Cos(Angle) * OffsetCm, FMath::Sin(Angle) * OffsetCm, 0.0f));
		}
		if (!SafeTributes.IsEmpty())
		{
			ATributeCharacter* Chosen = SafeTributes[GamemakerRng.RandRange(0, SafeTributes.Num() - 1)];
			OutFocalTribute = Chosen;
			return ClampInsideSafeZone(Chosen->GetActorLocation());
		}
	}

	// Non-cluster contested drop (e.g. Silver Parachute Sponsor Drop): drop inside safe zone near active tributes
	if (IsValid(SafePlayerTribute))
	{
		OutFocalTribute = SafePlayerTribute;
		const float Angle = GamemakerRng.FRandRange(0.0f, UE_TWO_PI);
		const float OffsetCm = GamemakerRng.FRandRange(2200.0f, FMath::Min(5500.0f, MaxEventRadiusCm * 0.6f));
		return ClampInsideSafeZone(SafePlayerTribute->GetActorLocation() +
		                           FVector(FMath::Cos(Angle) * OffsetCm, FMath::Sin(Angle) * OffsetCm, 0.0f));
	}
	if (!SafeTributes.IsEmpty())
	{
		ATributeCharacter* Chosen = SafeTributes[GamemakerRng.RandRange(0, SafeTributes.Num() - 1)];
		OutFocalTribute = Chosen;
		const float Angle = GamemakerRng.FRandRange(0.0f, UE_TWO_PI);
		const float OffsetCm = GamemakerRng.FRandRange(1800.0f, FMath::Min(4500.0f, MaxEventRadiusCm * 0.5f));
		return ClampInsideSafeZone(Chosen->GetActorLocation() +
		                           FVector(FMath::Cos(Angle) * OffsetCm, FMath::Sin(Angle) * OffsetCm, 0.0f));
	}

	const float Angle = GamemakerRng.FRandRange(0.0f, UE_TWO_PI);
	const float Dist = GamemakerRng.FRandRange(FMath::Min(2500.0f, SafeRadiusCm * 0.20f), SafeRadiusCm * 0.65f);
	return ClampInsideSafeZone(
	    FVector(SafeCenter.X + FMath::Cos(Angle) * Dist, SafeCenter.Y + FMath::Sin(Angle) * Dist, SafeCenter.Z));
}

FGamemakerDispatchResult UGamemakerDirectorSubsystem::DispatchEventEntry(const FNamedGamemakerEventEntry& Entry,
                                                                         const FVector& TargetLoc,
                                                                         ATributeCharacter* FocalTribute,
                                                                         float MatchTimeSeconds,
                                                                         const FString& TriggerReason)
{
	FGamemakerDispatchResult Result;
	UWorld* World = GetWorld();
	if (!World)
	{
		return Result;
	}

	const float DriftYaw = GamemakerRng.FRandRange(0.0f, UE_TWO_PI);
	const FVector DriftDir(FMath::Cos(DriftYaw), FMath::Sin(DriftYaw), 0.0f);

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	if (Entry.Row.EventType == FName(TEXT("Firestorm")) || Entry.Row.EventType == FName(TEXT("AcidSquall")))
	{
		const bool bIsAcid = (Entry.Row.EventType == FName(TEXT("AcidSquall")));
		UClass* Cls = TryResolveOptionalGamemakerBP<AHazardFirestormActor>(
		    TEXT("/Game/Cornucopia/Blueprints/BP_HazardFirestorm.BP_HazardFirestorm_C"));
		AHazardFirestormActor* Actor =
		    World->SpawnActor<AHazardFirestormActor>(Cls, TargetLoc, FRotator::ZeroRotator, SpawnParams);
		if (IsValid(Actor))
		{
			Actor->InitializeHazard(Entry.Row.DurationSeconds, Entry.Row.EffectRadiusMeters, Entry.Row.DamagePerSecond,
			                        DriftDir, bIsAcid);
			Result.SpawnedActors.Add(Actor);
		}
	}
	else if (Entry.Row.EventType == FName(TEXT("ToxicFog")))
	{
		UClass* Cls = TryResolveOptionalGamemakerBP<AHazardToxicFogActor>(
		    TEXT("/Game/Cornucopia/Blueprints/BP_HazardToxicFog.BP_HazardToxicFog_C"));
		AHazardToxicFogActor* Actor =
		    World->SpawnActor<AHazardToxicFogActor>(Cls, TargetLoc, FRotator::ZeroRotator, SpawnParams);
		if (IsValid(Actor))
		{
			Actor->InitializeFogBank(Entry.Row.DurationSeconds, Entry.Row.EffectRadiusMeters, Entry.Row.DamagePerSecond,
			                         DriftDir);
			Result.SpawnedActors.Add(Actor);
		}
	}
	else if (Entry.Row.EventType == FName(TEXT("MuttationPack")))
	{
		UClass* Cls = TryResolveOptionalGamemakerBP<AMuttationCharacter>(
		    TEXT("/Game/Cornucopia/Blueprints/BP_MuttationHound.BP_MuttationHound_C"));
		constexpr float PackSpawnRingCm = 1100.0f; // 11 m around target cluster for rapid PIE engagement
		ATributeCharacter* ValidFocal = (IsValid(FocalTribute) && !FocalTribute->IsDead() &&
		                                 !FocalTribute->IsPodiumLocked() && !FocalTribute->IsTrainingDummy())
		                                    ? FocalTribute
		                                    : nullptr;
		for (int32 h = 0; h < MuttationPackCount; ++h)
		{
			const float Angle = DriftYaw + (static_cast<float>(h) / static_cast<float>(MuttationPackCount)) * UE_TWO_PI;
			FVector SpawnPos(TargetLoc.X + FMath::Cos(Angle) * PackSpawnRingCm,
			                 TargetLoc.Y + FMath::Sin(Angle) * PackSpawnRingCm, TargetLoc.Z);
			SpawnPos.Z = ResolveGroundZ(static_cast<float>(SpawnPos.X), static_cast<float>(SpawnPos.Y),
			                            static_cast<float>(TargetLoc.Z)) +
			             60.0f;

			const FVector ToTarget2D = (TargetLoc - SpawnPos).GetSafeNormal2D();
			const FRotator Facing = ToTarget2D.IsNearlyZero() ? FRotator::ZeroRotator : ToTarget2D.Rotation();

			AMuttationCharacter* Hound = World->SpawnActor<AMuttationCharacter>(Cls, SpawnPos, Facing, SpawnParams);
			if (IsValid(Hound))
			{
				Hound->InitializeHound(h, Entry.Row.DurationSeconds, Entry.Row.EffectRadiusMeters,
				                       Entry.Row.DamagePerSecond, ValidFocal);
				Result.SpawnedActors.Add(Hound);
			}
		}
	}
	else if (Entry.Row.EventType == FName(TEXT("SponsorDrop")))
	{
		UClass* Cls = TryResolveOptionalGamemakerBP<ASponsorParachuteActor>(
		    TEXT("/Game/Cornucopia/Blueprints/BP_SponsorParachute.BP_SponsorParachute_C"));
		ASponsorParachuteActor* Drop = World->SpawnActor<ASponsorParachuteActor>(
		    Cls, TargetLoc + FVector(0.0f, 0.0f, ASponsorParachuteActor::DropStartAltitudeCm), FRotator::ZeroRotator,
		    SpawnParams);
		if (IsValid(Drop))
		{
			const int32 DropSeed = GamemakerRng.RandRange(1, INT32_MAX - 1);
			Drop->InitializeSponsorDrop(TargetLoc, DropSeed, Entry.Row.DurationSeconds);
			ActiveSponsorDrop = Drop;
			Result.SpawnedActors.Add(Drop);
		}
	}

	Result.bTriggered = !Result.SpawnedActors.IsEmpty();
	if (!Result.bTriggered)
	{
		return Result;
	}

	Result.EventRowName = Entry.RowName;
	Result.EventType = Entry.Row.EventType;
	Result.TriggerReason = TriggerReason;
	Result.TargetLocation = TargetLoc;

	LastEventTriggerTimeByRow.Add(Entry.RowName, MatchTimeSeconds);
	LastGlobalTriggerMatchTimeSeconds = MatchTimeSeconds;
	// Reset stall timer cleanly so consecutive Gamemaker blasts don't stack back-to-back on the exact next tick
	LastEliminationMatchTimeSeconds = FMath::Max(LastEliminationMatchTimeSeconds, MatchTimeSeconds);
	++TotalEventsTriggered;

	bLastAlertWasSponsorDrop = (Entry.Row.EventType == FName(TEXT("SponsorDrop")));
	LastAlertBannerText = bLastAlertWasSponsorDrop
	                          ? FString::Printf(TEXT("SPONSOR DROP INBOUND  //  FOLLOW THE SILVER BEACON"))
	                          : FString::Printf(TEXT("GAMEMAKER HAZARD: %s"), *Entry.Row.DisplayName.ToUpper());
	LastAlertWorldTime = World->GetTimeSeconds();

	if (UCornucopiaTelemetrySubsystem* Telemetry = World->GetSubsystem<UCornucopiaTelemetrySubsystem>())
	{
		FGamemakerTelemetryRecord Rec;
		Rec.MatchTimestampSeconds = MatchTimeSeconds;
		Rec.EventRowName = Entry.RowName.ToString();
		Rec.TriggerReason = TriggerReason;
		Rec.TargetLocation = TargetLoc;
		Telemetry->RecordGamemakerTrigger(Rec);
	}

	OnGamemakerEventTriggered.Broadcast(Entry.RowName, TriggerReason, TargetLoc);
	UE_LOG(LogCornucopia, Warning,
	       TEXT("UGamemakerDirectorSubsystem TRIGGERED %s (%s) | Reason=%s | Target=%s | Actors=%d"),
	       *Entry.RowName.ToString(), *Entry.Row.DisplayName, *TriggerReason, *TargetLoc.ToCompactString(),
	       Result.SpawnedActors.Num());

	return Result;
}

bool UGamemakerDirectorSubsystem::GetActiveAlertBanner(float MaxAgeSeconds, FString& OutBannerText, float& OutAlpha,
                                                       bool& OutIsSponsorDrop) const
{
	OutBannerText.Reset();
	OutAlpha = 0.0f;
	OutIsSponsorDrop = false;

	const UWorld* World = GetWorld();
	if (!World || LastAlertBannerText.IsEmpty() || LastAlertWorldTime < 0.0)
	{
		return false;
	}

	const double Age = World->GetTimeSeconds() - LastAlertWorldTime;
	if (Age < 0.0 || Age > static_cast<double>(MaxAgeSeconds))
	{
		return false;
	}

	OutBannerText = LastAlertBannerText;
	OutIsSponsorDrop = bLastAlertWasSponsorDrop;
	const float FadeStart = FMath::Max(0.5f, MaxAgeSeconds - 1.5f);
	OutAlpha = static_cast<float>(FMath::Clamp(1.0 - FMath::Max(0.0, Age - FadeStart) / 1.5, 0.0, 1.0));
	return OutAlpha > 0.01f;
}

bool UGamemakerDirectorSubsystem::GetActiveSponsorDropLocation(FVector& OutLocation, bool& OutHasLanded) const
{
	if (const ASponsorParachuteActor* Drop = ActiveSponsorDrop.Get())
	{
		if (IsValid(Drop))
		{
			OutLocation = Drop->GetTargetGroundLocation();
			OutHasLanded = Drop->HasLanded();
			return true;
		}
	}
	return false;
}

FString UGamemakerDirectorSubsystem::FormatDirectorSummary() const
{
	const UWorld* World = GetWorld();
	float EffTime = 0.0f;
	if (const ACornucopiaGameState* GS = World ? World->GetGameState<ACornucopiaGameState>() : nullptr)
	{
		EffTime = FMath::Max(0.0f, GS->GetMatchClockSeconds() + AArenaHazardZoneActor::PodiumDurationOffsetSeconds);
	}
	const FTributeClusterInfo Cluster = ComputeDensestTributeCluster();
	const AArenaHazardZoneActor* Zone = AArenaHazardZoneActor::FindActiveHazardZone(World);

	return FString::Printf(
	    TEXT("GamemakerDirector (%s) | Triggered=%d | NextEvent=%.0f s (Cadence=%.0f s) | MaxCluster=%d | %s"),
	    MatchMode == EMatchMode::QuarterQuell48 ? TEXT("QQ48") : TEXT("STD24"), TotalEventsTriggered,
	    NextScheduledEventTimeSeconds, GetEventCadenceSeconds(), Cluster.ClusterSize,
	    Zone ? *Zone->FormatZoneSummary() : TEXT("Zone=<none>"));
}

bool UGamemakerDirectorSubsystem::PickNextAutonomousEvent(float MatchTimeSeconds, FNamedGamemakerEventEntry& OutEntry,
                                                          FVector& OutTargetLoc, ATributeCharacter*& OutFocalTribute,
                                                          FString& OutReason)
{
	const UWorld* World = GetWorld();
	if (const ACornucopiaGameState* GS = World ? World->GetGameState<ACornucopiaGameState>() : nullptr)
	{
		if (GS->GetMatchPhase() != EMatchPhase::ActiveMatch || GS->GetAliveTributeCount() <= 1)
		{
			return false;
		}
	}

	int32 LivingTributeActors = 0;
	if (World)
	{
		for (TActorIterator<ATributeCharacter> It(const_cast<UWorld*>(World)); It; ++It)
		{
			const ATributeCharacter* T = *It;
			if (IsValid(T) && !T->IsDead() && !T->IsPodiumLocked() && !T->IsTrainingDummy())
			{
				++LivingTributeActors;
			}
		}
		if (LivingTributeActors <= 1)
		{
			return false;
		}
	}

	const bool bQuarterQuell = (MatchMode == EMatchMode::QuarterQuell48);
	const float CadenceSeconds = GetEventCadenceSeconds();

	TArray<const FNamedGamemakerEventEntry*> Eligible;
	TArray<float> Weights;
	float TotalWeight = 0.0f;

	for (const FNamedGamemakerEventEntry& Entry : EventCatalog)
	{
		const bool bIsFirestorm =
		    (Entry.RowName == FName(TEXT("GM_Firestorm")) || Entry.Row.EventType == FName(TEXT("Firestorm")));
		if (bIsFirestorm && MatchTimeSeconds < FirestormMinMatchTimeSeconds)
		{
			continue;
		}
		if (const float* LastTime = LastEventTriggerTimeByRow.Find(Entry.RowName))
		{
			if ((MatchTimeSeconds - *LastTime) < Entry.Row.CooldownSeconds)
			{
				continue;
			}
		}
		const float W = bQuarterQuell ? Entry.Row.QuarterQuellWeight : Entry.Row.StandardWeight;
		if (W <= 0.0f)
		{
			continue;
		}
		Eligible.Add(&Entry);
		Weights.Add(W);
		TotalWeight += W;
	}

	if (Eligible.IsEmpty() || TotalWeight <= KINDA_SMALL_NUMBER)
	{
		return false;
	}

	const float Roll = GamemakerRng.FRandRange(0.0f, TotalWeight);
	float Accum = 0.0f;
	const FNamedGamemakerEventEntry* Picked = Eligible.Last();
	for (int32 i = 0; i < Eligible.Num(); ++i)
	{
		Accum += Weights[i];
		if (Roll <= Accum)
		{
			Picked = Eligible[i];
			break;
		}
	}

	OutEntry = *Picked;
	OutReason = FString::Printf(TEXT("TimeSchedule(T=%.0fs,Cadence=%.0fs)"), MatchTimeSeconds, CadenceSeconds);
	const FTributeClusterInfo Cluster = ComputeDensestTributeCluster();
	OutFocalTribute = nullptr;
	OutTargetLoc = SelectTargetLocationForEvent(OutEntry, Cluster, OutFocalTribute);
	return true;
}

bool UGamemakerDirectorSubsystem::ScheduleEventWithCountdown(FName EventIdOrType, float CountdownSeconds,
                                                             bool bUseExplicitLocation, FVector ExplicitTargetLocation,
                                                             const FString& TriggerReason)
{
	if (!bDirectorInitialized)
	{
		int32 Seed = 1001;
		EMatchMode Mode = EMatchMode::Standard24;
		if (const UWorld* World = GetWorld())
		{
			if (const ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
			{
				Seed = GS->GetMatchSeed();
				Mode = GS->GetMatchMode();
			}
		}
		InitializeForMatch(Seed, Mode);
	}

	FNamedGamemakerEventEntry Entry;
	if (!FindEventEntry(EventIdOrType, Entry))
	{
		return false;
	}

	const FTributeClusterInfo Cluster = ComputeDensestTributeCluster();
	ATributeCharacter* FocalTribute = Cluster.FocalTribute.Get();
	const FVector TargetLoc =
	    bUseExplicitLocation ? ExplicitTargetLocation : SelectTargetLocationForEvent(Entry, Cluster, FocalTribute);

	bHasPendingCountdownEvent = true;
	PendingCountdownEntry = Entry;
	PendingCountdownLocation = TargetLoc;
	PendingCountdownFocalTribute = FocalTribute;
	PendingCountdownReason = TriggerReason;
	PendingCountdownRemainingSeconds = FMath::Max(0.5f, CountdownSeconds);
	return true;
}

bool UGamemakerDirectorSubsystem::GetPendingEventCountdown(FString& OutEventLabel, float& OutSecondsRemaining,
                                                           FVector& OutTargetLocation, FName& OutEventType) const
{
	if (!bHasPendingCountdownEvent || PendingCountdownRemainingSeconds <= 0.0f)
	{
		return false;
	}

	OutSecondsRemaining = PendingCountdownRemainingSeconds;
	OutTargetLocation = PendingCountdownLocation;
	OutEventType = PendingCountdownEntry.Row.EventType;

	if (OutEventType == FName(TEXT("MuttationPack")))
	{
		OutEventLabel = TEXT("MUTTATION HOUNDS UNLEASHING");
	}
	else if (OutEventType == FName(TEXT("SponsorDrop")))
	{
		OutEventLabel = TEXT("CAPITOL SUPPLY DROP INBOUND");
	}
	else if (OutEventType == FName(TEXT("Firestorm")))
	{
		OutEventLabel = TEXT("FIRESTORM INBOUND");
	}
	else if (OutEventType == FName(TEXT("AcidSquall")))
	{
		OutEventLabel = TEXT("ACID SQUALL INBOUND");
	}
	else if (OutEventType == FName(TEXT("ToxicFog")))
	{
		OutEventLabel = TEXT("TOXIC FOG INBOUND");
	}
	else
	{
		OutEventLabel =
		    FString::Printf(TEXT("GAMEMAKER EVENT: %s"), *PendingCountdownEntry.RowName.ToString().ToUpper());
	}
	return true;
}
