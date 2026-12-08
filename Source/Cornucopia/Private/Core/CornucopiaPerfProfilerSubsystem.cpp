#include "Core/CornucopiaPerfProfilerSubsystem.h"
#include "AI/AISignificanceSubsystem.h"
#include "Arena/ArenaBiomeScatterActor.h"
#include "Audio/CornucopiaAudioSubsystem.h"
#include "Core/CornucopiaGameMode.h"
#include "Core/CornucopiaGameState.h"
#include "Core/CornucopiaModule.h"
#include "Dom/JsonObject.h"
#include "DynamicRHI.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Gamemaker/GamemakerDirectorSubsystem.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/MiscTrace.h"
#include "RHIGlobals.h"
#include "RHIStats.h"
#include "RenderCore.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

DECLARE_STATS_GROUP(TEXT("CornucopiaPerf"), STATGROUP_CornucopiaPerf, STATCAT_Advanced);
DECLARE_CYCLE_STAT(TEXT("PerfProfiler Tick"), STAT_CornucopiaPerfProfilerTick, STATGROUP_CornucopiaPerf);

static FAutoConsoleCommand GLogPerfStatsCmd(
    TEXT("CornucopiaLogPerfStats"),
    TEXT("Log live Gate 2 performance counters (Frame/GT/RT/RHI/GPU ms, DrawCalls, Texture VRAM, AI Tiers, Audio)."),
    FConsoleCommandWithWorldDelegate::CreateLambda(
        [](UWorld* World)
        {
	        if (!World)
	        {
		        return;
	        }
	        if (UCornucopiaPerfProfilerSubsystem* PerfSub = World->GetSubsystem<UCornucopiaPerfProfilerSubsystem>())
	        {
		        UE_LOG(LogCornucopia, Log, TEXT("%s"), *PerfSub->FormatLivePerfLine());
	        }
        }));

static FAutoConsoleCommand GExportPerfProfileCmd(
    TEXT("CornucopiaExportPerfProfile"),
    TEXT("Stop active Cornucopia perf capture and export CSV/JSON summary to Saved/Profiling/."),
    FConsoleCommandWithWorldDelegate::CreateLambda(
        [](UWorld* World)
        {
	        if (!World)
	        {
		        return;
	        }
	        if (UCornucopiaPerfProfilerSubsystem* PerfSub = World->GetSubsystem<UCornucopiaPerfProfilerSubsystem>())
	        {
		        FString CsvPath;
		        FString JsonPath;
		        if (PerfSub->StopCaptureAndExport(CsvPath, JsonPath))
		        {
			        UE_LOG(LogCornucopia, Log, TEXT("[Perf] Exported CSV=%s JSON=%s"), *CsvPath, *JsonPath);
		        }
	        }
        }));

void UCornucopiaPerfProfilerSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Samples.Reset();
	bCaptureActive = false;
	bBloodbathBookmarked = false;
	bFirestormTriggered = false;
	bAutoExitOnComplete = false;
	FrameCounter = 0;
}

void UCornucopiaPerfProfilerSubsystem::Deinitialize()
{
	if (bCaptureActive && !Samples.IsEmpty())
	{
		FString CsvPath;
		FString JsonPath;
		ExportFiles(CsvPath, JsonPath);
	}
	bCaptureActive = false;
	Samples.Reset();
	Super::Deinitialize();
}

TStatId UCornucopiaPerfProfilerSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UCornucopiaPerfProfilerSubsystem, STATGROUP_CornucopiaPerf);
}

void UCornucopiaPerfProfilerSubsystem::BeginCapture(const FMatchConfiguration& InConfig, const FString& InOutputPrefix,
                                                    float InWarmupSeconds, float InDurationSeconds,
                                                    float InFirestormTriggerSeconds, bool bInAutoExitOnComplete)
{
	ActiveConfig = InConfig;
	OutputPrefix =
	    InOutputPrefix.IsEmpty()
	        ? FString::Printf(TEXT("%s_%s_%d"),
	                          InConfig.MatchMode == EMatchMode::QuarterQuell48 ? TEXT("qq48") : TEXT("std24"),
	                          InConfig.RenderTier == ERenderTierPreset::Tier_B_NonRT ? TEXT("tierB") : TEXT("tierA"),
	                          InConfig.MatchSeed)
	        : InOutputPrefix;
	WarmupSeconds = FMath::Max(0.0f, InWarmupSeconds);
	DurationSeconds = FMath::Max(1.0f, InDurationSeconds);
	FirestormTriggerSeconds = FMath::Max(WarmupSeconds + 1.0f, InFirestormTriggerSeconds);
	bAutoExitOnComplete = bInAutoExitOnComplete;

	Samples.Reset();
	Samples.Reserve(FMath::Clamp(static_cast<int32>((WarmupSeconds + DurationSeconds) * 90.0f), 256, 16384));

	CaptureStartWallSeconds = FPlatformTime::Seconds();
	LastFrameWallSeconds = CaptureStartWallSeconds;
	FrameCounter = 0;
	bBloodbathBookmarked = false;
	bFirestormTriggered = false;
	bCaptureActive = true;

	TRACE_BOOKMARK(TEXT("Cornucopia_ProfileCaptureBegin_%s"), *OutputPrefix);
	UE_LOG(LogCornucopia, Log,
	       TEXT("[Perf] Capture STARTED | Prefix=%s | Mode=%s | Seed=%d | RenderTier=%s | Warmup=%.1fs | "
	            "Duration=%.1fs | FirestormAt=%.1fs | AutoExit=%d"),
	       *OutputPrefix,
	       ActiveConfig.MatchMode == EMatchMode::QuarterQuell48 ? TEXT("QuarterQuell48") : TEXT("Standard24"),
	       ActiveConfig.MatchSeed,
	       ActiveConfig.RenderTier == ERenderTierPreset::Tier_B_NonRT ? TEXT("Tier_B_NonRT")
	                                                                  : TEXT("Tier_A_SoftwareLumen"),
	       WarmupSeconds, DurationSeconds, FirestormTriggerSeconds, bAutoExitOnComplete ? 1 : 0);
}

void UCornucopiaPerfProfilerSubsystem::TriggerProfilingFirestorm()
{
	if (bFirestormTriggered)
	{
		return;
	}
	bFirestormTriggered = true;

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	if (UGamemakerDirectorSubsystem* GMDirector = World->GetSubsystem<UGamemakerDirectorSubsystem>())
	{
		// Target the Cornucopia clearing / active tribute cluster so the Firestorm is fully visible in camera frustum.
		FVector TargetLoc = FVector::ZeroVector;
		const FTributeClusterInfo Cluster = GMDirector->ComputeDensestTributeCluster();
		if (Cluster.bValid && Cluster.ClusterCenter.Size2D() <= 9000.0f)
		{
			TargetLoc = Cluster.ClusterCenter;
		}
		const FGamemakerDispatchResult Res = GMDirector->ForceTriggerEvent(
		    FName(TEXT("GM_Firestorm")), /*bUseExplicitLocation=*/true, TargetLoc, TEXT("PerfProfile_Firestorm"));
		TRACE_BOOKMARK(TEXT("Cornucopia_FirestormStart"));
		UE_LOG(LogCornucopia, Log, TEXT("[Perf] Triggered profiling GM_Firestorm (ok=%d) at %s"),
		       Res.bTriggered ? 1 : 0, *Res.TargetLocation.ToCompactString());
	}
}

FCornucopiaPerfFrameSample UCornucopiaPerfProfilerSubsystem::CaptureSingleSample(const FString& PhaseTag,
                                                                                 float DeltaTimeSeconds) const
{
	FCornucopiaPerfFrameSample Sample;
	Sample.FrameIndex = FrameCounter;
	Sample.PhaseTag = PhaseTag;

	const double NowWall = FPlatformTime::Seconds();
	Sample.ElapsedSeconds =
	    (CaptureStartWallSeconds > 0.0) ? static_cast<float>(NowWall - CaptureStartWallSeconds) : 0.0f;

	// Use real wall-clock frame delta when capturing continuously, falling back to DeltaTimeSeconds in unit tests.
	const float WallDeltaMs = (bCaptureActive && LastFrameWallSeconds > 0.0)
	                              ? static_cast<float>((NowWall - LastFrameWallSeconds) * 1000.0)
	                              : (DeltaTimeSeconds * 1000.0f);
	Sample.FrameMs = FMath::Max(0.0f, WallDeltaMs);
	Sample.bIsHitchOver33ms = (Sample.FrameMs > HitchThresholdMs);

	Sample.GameThreadMs = FPlatformTime::ToMilliseconds(GGameThreadTime);
	Sample.RenderThreadMs = FPlatformTime::ToMilliseconds(GRenderThreadTime);
	Sample.RHIThreadMs = FPlatformTime::ToMilliseconds(GRHIThreadTime);
	Sample.GPUMs = FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0));

	Sample.DrawCalls = FMath::Max(0, GNumDrawCallsRHI[0]);
	Sample.Primitives = FMath::Max(0, GNumPrimitivesDrawnRHI[0]);

	if (GDynamicRHI != nullptr)
	{
		FTextureMemoryStats TexStats;
		RHIGetTextureMemoryStats(TexStats);
		constexpr double BytesToMB = 1.0 / (1024.0 * 1024.0);
		Sample.TextureStreamingVramMB =
		    static_cast<float>(static_cast<double>(TexStats.StreamingMemorySize) * BytesToMB);
		Sample.TextureNonStreamingVramMB =
		    static_cast<float>(static_cast<double>(TexStats.NonStreamingMemorySize) * BytesToMB);
		if (TexStats.DedicatedVideoMemory > 0)
		{
			Sample.DedicatedVideoMemoryMB =
			    static_cast<float>(static_cast<double>(TexStats.DedicatedVideoMemory) * BytesToMB);
		}
	}

	if (const UWorld* World = GetWorld())
	{
		if (const ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
		{
			Sample.MatchTimeSeconds = GS->GetMatchClockSeconds();
		}
		if (const UAISignificanceSubsystem* AISig = World->GetSubsystem<UAISignificanceSubsystem>())
		{
			const FAISignificanceStats& AIStats = AISig->GetStats();
			Sample.Tier0Bots = AIStats.Tier0Count;
			Sample.Tier1Bots = AIStats.Tier1Count;
			Sample.Tier2Bots = AIStats.Tier2Count;
			Sample.AIUpdateTiersMs = AIStats.LastUpdateTiersMs;
			Sample.AITier2SimMs = AIStats.LastTier2SimMs;
		}
		if (const UCornucopiaAudioSubsystem* AudioSub = World->GetSubsystem<UCornucopiaAudioSubsystem>())
		{
			const FCornucopiaAudioStats& AudioStats = AudioSub->GetAudioStats();
			Sample.ActiveAudioVoices = AudioStats.ActiveTotalVoices;
			Sample.PeakAudioVoices = AudioStats.PeakTotalVoices;
			Sample.Tier2MutedAudioRequests = AudioStats.TotalTier2MutedRequests;
		}
		if (const ACornucopiaGameMode* GM = World->GetAuthGameMode<ACornucopiaGameMode>())
		{
			if (const AArenaBiomeScatterActor* Scatter = GM->GetBiomeScatterActor())
			{
				const FBiomeScatterStats& SStats = Scatter->GetScatterStats();
				Sample.HISMComponents = SStats.TotalHISMComponents;
				Sample.HISMInstances = SStats.TotalInstances;
			}
		}
	}

	return Sample;
}

void UCornucopiaPerfProfilerSubsystem::Tick(float DeltaTime)
{
	if (!bCaptureActive)
	{
		return;
	}

	SCOPE_CYCLE_COUNTER(STAT_CornucopiaPerfProfilerTick);
	TRACE_CPUPROFILER_EVENT_SCOPE(Cornucopia_PerfProfiler_Tick);

	const double NowWall = FPlatformTime::Seconds();
	const float Elapsed = static_cast<float>(NowWall - CaptureStartWallSeconds);

	FString PhaseTag = TEXT("Warmup");
	if (Elapsed >= WarmupSeconds)
	{
		if (!bBloodbathBookmarked)
		{
			bBloodbathBookmarked = true;
			TRACE_BOOKMARK(TEXT("Cornucopia_BloodbathStart"));
		}

		if (Elapsed >= FirestormTriggerSeconds && !bFirestormTriggered)
		{
			TriggerProfilingFirestorm();
		}

		PhaseTag = bFirestormTriggered ? TEXT("Firestorm") : TEXT("Bloodbath");
	}

	FCornucopiaPerfFrameSample Sample = CaptureSingleSample(PhaseTag, DeltaTime);
	Samples.Add(Sample);
	++FrameCounter;
	LastFrameWallSeconds = NowWall;

	if (Elapsed >= (WarmupSeconds + DurationSeconds))
	{
		TRACE_BOOKMARK(TEXT("Cornucopia_ProfileCaptureComplete_%s"), *OutputPrefix);
		FString CsvPath;
		FString JsonPath;
		StopCaptureAndExport(CsvPath, JsonPath);

		if (bAutoExitOnComplete)
		{
			FPlatformMisc::RequestExit(/*Force=*/false);
		}
	}
}

bool UCornucopiaPerfProfilerSubsystem::StopCaptureAndExport(FString& OutCsvPath, FString& OutJsonPath)
{
	if (!bCaptureActive && Samples.IsEmpty())
	{
		return false;
	}

	bCaptureActive = false;
	const bool bExported = ExportFiles(OutCsvPath, OutJsonPath);
	const FCornucopiaPerfSummary Summary = ComputeSummary();

	UE_LOG(LogCornucopia, Log,
	       TEXT("[Perf] COMPLETE | Prefix=%s | Mode=%s | Tier=%s | Frames=%d (BB=%d FS=%d) | Avg=%.2f ms (%.1f FPS) | "
	            "P99=%.2f ms (1%%Low=%.1f FPS) | GT=%.2f RT=%.2f RHI=%.2f GPU=%.2f ms | DrawCalls=%.0f avg / %d peak "
	            "| TexVRAM=%.1f MB | Hitches>33ms=%d | AI=%d/%d/%d (%.3f/%.3f ms) | AudioPeak=%d (T2Muted=%d) -> %s"),
	       *OutputPrefix, *Summary.MatchMode, *Summary.RenderTier, Summary.SampledFrames, Summary.BloodbathFrames,
	       Summary.FirestormFrames, Summary.AvgFrameMs, Summary.AvgFPS, Summary.P99FrameMs, Summary.OnePercentLowFPS,
	       Summary.AvgGameThreadMs, Summary.AvgRenderThreadMs, Summary.AvgRHIThreadMs, Summary.AvgGPUMs,
	       Summary.AvgDrawCalls, Summary.PeakDrawCalls, Summary.PeakTextureVramMB, Summary.PostLoadHitchesOver33ms,
	       Summary.PeakTier0Bots, Summary.PeakTier1Bots, Summary.PeakTier2Bots, Summary.AvgAIUpdateTiersMs,
	       Summary.AvgAITier2SimMs, Summary.PeakAudioVoices, Summary.TotalTier2MutedAudioRequests, *OutJsonPath);

	return bExported;
}

float UCornucopiaPerfProfilerSubsystem::ComputePercentile(TArray<float> Values, float Percentile01)
{
	if (Values.IsEmpty())
	{
		return 0.0f;
	}
	Values.Sort();
	const int32 Idx =
	    FMath::Clamp(FMath::CeilToInt(Percentile01 * static_cast<float>(Values.Num())) - 1, 0, Values.Num() - 1);
	return Values[Idx];
}

FCornucopiaPerfSummary UCornucopiaPerfProfilerSubsystem::ComputeSummary() const
{
	FCornucopiaPerfSummary Out;
	Out.MatchMode =
	    (ActiveConfig.MatchMode == EMatchMode::QuarterQuell48) ? TEXT("QuarterQuell48") : TEXT("Standard24");
	Out.MatchSeed = ActiveConfig.MatchSeed;
	Out.RenderTier = (ActiveConfig.RenderTier == ERenderTierPreset::Tier_B_NonRT) ? TEXT("Tier_B_NonRT")
	                                                                              : TEXT("Tier_A_SoftwareLumen");
	Out.GPUAdapter = GRHIAdapterName;

	FIntPoint ViewportSize(0, 0);
	if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport)
	{
		ViewportSize = GEngine->GameViewport->Viewport->GetSizeXY();
	}
	Out.Resolution = FString::Printf(TEXT("%dx%d"), ViewportSize.X, ViewportSize.Y);

	TArray<float> PostWarmupFrameMs;
	TArray<float> BloodbathFrameMs;
	TArray<float> FirestormFrameMs;
	PostWarmupFrameMs.Reserve(Samples.Num());

	double SumFrame = 0.0;
	double SumGT = 0.0;
	double SumRT = 0.0;
	double SumRHI = 0.0;
	double SumGPU = 0.0;
	double SumDrawCalls = 0.0;
	double SumAIUpdate = 0.0;
	double SumAITier2 = 0.0;
	double SumBBFrame = 0.0;
	double SumFSFrame = 0.0;

	for (const FCornucopiaPerfFrameSample& S : Samples)
	{
		if (S.DedicatedVideoMemoryMB > Out.DedicatedVideoMemoryMB)
		{
			Out.DedicatedVideoMemoryMB = S.DedicatedVideoMemoryMB;
		}
		if (S.HISMComponents > Out.HISMComponents)
		{
			Out.HISMComponents = S.HISMComponents;
		}
		if (S.HISMInstances > Out.HISMInstances)
		{
			Out.HISMInstances = S.HISMInstances;
		}

		if (S.PhaseTag == TEXT("Warmup"))
		{
			++Out.WarmupFrames;
			continue;
		}

		++Out.SampledFrames;
		PostWarmupFrameMs.Add(S.FrameMs);
		SumFrame += S.FrameMs;
		SumGT += S.GameThreadMs;
		SumRT += S.RenderThreadMs;
		SumRHI += S.RHIThreadMs;
		SumGPU += S.GPUMs;
		SumDrawCalls += S.DrawCalls;
		SumAIUpdate += S.AIUpdateTiersMs;
		SumAITier2 += S.AITier2SimMs;

		Out.MaxFrameMs = FMath::Max(Out.MaxFrameMs, S.FrameMs);
		Out.MaxGameThreadMs = FMath::Max(Out.MaxGameThreadMs, S.GameThreadMs);
		Out.MaxRenderThreadMs = FMath::Max(Out.MaxRenderThreadMs, S.RenderThreadMs);
		Out.MaxRHIThreadMs = FMath::Max(Out.MaxRHIThreadMs, S.RHIThreadMs);
		Out.MaxGPUMs = FMath::Max(Out.MaxGPUMs, S.GPUMs);
		Out.PeakDrawCalls = FMath::Max(Out.PeakDrawCalls, S.DrawCalls);
		Out.PeakTextureVramMB =
		    FMath::Max(Out.PeakTextureVramMB, S.TextureStreamingVramMB + S.TextureNonStreamingVramMB);

		Out.PeakTier0Bots = FMath::Max(Out.PeakTier0Bots, S.Tier0Bots);
		Out.PeakTier1Bots = FMath::Max(Out.PeakTier1Bots, S.Tier1Bots);
		Out.PeakTier2Bots = FMath::Max(Out.PeakTier2Bots, S.Tier2Bots);
		Out.MaxAIUpdateTiersMs = FMath::Max(Out.MaxAIUpdateTiersMs, S.AIUpdateTiersMs);
		Out.MaxAITier2SimMs = FMath::Max(Out.MaxAITier2SimMs, S.AITier2SimMs);

		Out.PeakAudioVoices = FMath::Max(Out.PeakAudioVoices, FMath::Max(S.ActiveAudioVoices, S.PeakAudioVoices));
		Out.TotalTier2MutedAudioRequests = FMath::Max(Out.TotalTier2MutedAudioRequests, S.Tier2MutedAudioRequests);

		if (S.bIsHitchOver33ms)
		{
			++Out.PostLoadHitchesOver33ms;
		}

		if (S.PhaseTag == TEXT("Bloodbath"))
		{
			++Out.BloodbathFrames;
			BloodbathFrameMs.Add(S.FrameMs);
			SumBBFrame += S.FrameMs;
			Out.BloodbathPeakDrawCalls = FMath::Max(Out.BloodbathPeakDrawCalls, S.DrawCalls);
		}
		else if (S.PhaseTag == TEXT("Firestorm"))
		{
			++Out.FirestormFrames;
			FirestormFrameMs.Add(S.FrameMs);
			SumFSFrame += S.FrameMs;
			Out.FirestormPeakDrawCalls = FMath::Max(Out.FirestormPeakDrawCalls, S.DrawCalls);
		}
	}

	if (Out.SampledFrames > 0)
	{
		const double InvN = 1.0 / static_cast<double>(Out.SampledFrames);
		Out.AvgFrameMs = static_cast<float>(SumFrame * InvN);
		Out.AvgFPS = (Out.AvgFrameMs > KINDA_SMALL_NUMBER) ? (1000.0f / Out.AvgFrameMs) : 0.0f;
		Out.P95FrameMs = ComputePercentile(PostWarmupFrameMs, 0.95f);
		Out.P99FrameMs = ComputePercentile(PostWarmupFrameMs, 0.99f);
		Out.OnePercentLowFPS = (Out.P99FrameMs > KINDA_SMALL_NUMBER) ? (1000.0f / Out.P99FrameMs) : 0.0f;

		Out.AvgGameThreadMs = static_cast<float>(SumGT * InvN);
		Out.AvgRenderThreadMs = static_cast<float>(SumRT * InvN);
		Out.AvgRHIThreadMs = static_cast<float>(SumRHI * InvN);
		Out.AvgGPUMs = static_cast<float>(SumGPU * InvN);
		Out.AvgDrawCalls = static_cast<float>(SumDrawCalls * InvN);
		Out.AvgAIUpdateTiersMs = static_cast<float>(SumAIUpdate * InvN);
		Out.AvgAITier2SimMs = static_cast<float>(SumAITier2 * InvN);
	}

	if (Out.BloodbathFrames > 0)
	{
		Out.BloodbathAvgFrameMs = static_cast<float>(SumBBFrame / static_cast<double>(Out.BloodbathFrames));
		const float BBP99 = ComputePercentile(BloodbathFrameMs, 0.99f);
		Out.BloodbathOnePercentLowFPS = (BBP99 > KINDA_SMALL_NUMBER) ? (1000.0f / BBP99) : 0.0f;
	}

	if (Out.FirestormFrames > 0)
	{
		Out.FirestormAvgFrameMs = static_cast<float>(SumFSFrame / static_cast<double>(Out.FirestormFrames));
		const float FSP99 = ComputePercentile(FirestormFrameMs, 0.99f);
		Out.FirestormOnePercentLowFPS = (FSP99 > KINDA_SMALL_NUMBER) ? (1000.0f / FSP99) : 0.0f;
	}

	Out.bPassAvgFrameTime = (Out.SampledFrames > 0 && Out.AvgFrameMs <= TargetAvgFrameMs);
	Out.bPassOnePercentLow = (Out.SampledFrames > 0 && Out.OnePercentLowFPS >= TargetOnePercentLowFPS);
	Out.bPassDrawCalls = (Out.PeakDrawCalls <= MaxDrawCallsBudget);
	Out.bPassZeroHitches = (Out.PostLoadHitchesOver33ms == 0);
	Out.bPassAIBudgets = (Out.PeakTier0Bots <= UAISignificanceSubsystem::MaxTier0Bots &&
	                      Out.PeakTier1Bots <= UAISignificanceSubsystem::MaxTier1Bots);
	Out.bPassAudioBudget = (Out.PeakAudioVoices <= MaxAudioVoicesBudget);

	return Out;
}

bool UCornucopiaPerfProfilerSubsystem::ExportFiles(FString& OutCsvPath, FString& OutJsonPath) const
{
	const FString ProfDir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Profiling"));
	IFileManager::Get().MakeDirectory(*ProfDir, true);

	const FString SafePrefix = OutputPrefix.IsEmpty() ? TEXT("cornucopia_perf") : OutputPrefix;
	OutCsvPath = FPaths::Combine(ProfDir, SafePrefix + TEXT("_frames.csv"));
	OutJsonPath = FPaths::Combine(ProfDir, SafePrefix + TEXT("_summary.json"));

	// 1. Export per-frame CSV
	FString Csv;
	Csv.Reserve(Samples.Num() * 140 + 256);
	Csv += TEXT("FrameIndex,ElapsedSec,MatchTimeSec,Phase,FrameMs,GameThreadMs,RenderThreadMs,RHIThreadMs,GPUMs,"
	            "DrawCalls,Primitives,TexStreamVramMB,TexNonStreamVramMB,DedicatedVramMB,Tier0Bots,Tier1Bots,"
	            "Tier2Bots,AIUpdateTiersMs,AITier2SimMs,ActiveVoices,PeakVoices,Tier2MutedVoices,HISMComponents,"
	            "HISMInstances,IsHitch33ms\n");

	for (const FCornucopiaPerfFrameSample& S : Samples)
	{
		Csv += FString::Printf(
		    TEXT(
		        "%d,%.3f,%.3f,%s,%.3f,%.3f,%.3f,%.3f,%.3f,%d,%d,%.2f,%.2f,%.2f,%d,%d,%d,%.4f,%.4f,%d,%d,%d,%d,%d,%d\n"),
		    S.FrameIndex, S.ElapsedSeconds, S.MatchTimeSeconds, *S.PhaseTag, S.FrameMs, S.GameThreadMs,
		    S.RenderThreadMs, S.RHIThreadMs, S.GPUMs, S.DrawCalls, S.Primitives, S.TextureStreamingVramMB,
		    S.TextureNonStreamingVramMB, S.DedicatedVideoMemoryMB, S.Tier0Bots, S.Tier1Bots, S.Tier2Bots,
		    S.AIUpdateTiersMs, S.AITier2SimMs, S.ActiveAudioVoices, S.PeakAudioVoices, S.Tier2MutedAudioRequests,
		    S.HISMComponents, S.HISMInstances, S.bIsHitchOver33ms ? 1 : 0);
	}

	const bool bCsvOk =
	    FFileHelper::SaveStringToFile(Csv, *OutCsvPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);

	// 2. Export summary JSON
	const FCornucopiaPerfSummary Sum = ComputeSummary();
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("MatchMode"), Sum.MatchMode);
	Root->SetNumberField(TEXT("MatchSeed"), Sum.MatchSeed);
	Root->SetStringField(TEXT("RenderTier"), Sum.RenderTier);
	Root->SetStringField(TEXT("Resolution"), Sum.Resolution);
	Root->SetStringField(TEXT("GPUAdapter"), Sum.GPUAdapter);
	Root->SetNumberField(TEXT("WarmupFrames"), Sum.WarmupFrames);
	Root->SetNumberField(TEXT("SampledFrames"), Sum.SampledFrames);
	Root->SetNumberField(TEXT("BloodbathFrames"), Sum.BloodbathFrames);
	Root->SetNumberField(TEXT("FirestormFrames"), Sum.FirestormFrames);
	Root->SetNumberField(TEXT("AvgFrameMs"), Sum.AvgFrameMs);
	Root->SetNumberField(TEXT("AvgFPS"), Sum.AvgFPS);
	Root->SetNumberField(TEXT("P95FrameMs"), Sum.P95FrameMs);
	Root->SetNumberField(TEXT("P99FrameMs"), Sum.P99FrameMs);
	Root->SetNumberField(TEXT("OnePercentLowFPS"), Sum.OnePercentLowFPS);
	Root->SetNumberField(TEXT("MaxFrameMs"), Sum.MaxFrameMs);
	Root->SetNumberField(TEXT("PostLoadHitchesOver33ms"), Sum.PostLoadHitchesOver33ms);
	Root->SetNumberField(TEXT("AvgGameThreadMs"), Sum.AvgGameThreadMs);
	Root->SetNumberField(TEXT("MaxGameThreadMs"), Sum.MaxGameThreadMs);
	Root->SetNumberField(TEXT("AvgRenderThreadMs"), Sum.AvgRenderThreadMs);
	Root->SetNumberField(TEXT("MaxRenderThreadMs"), Sum.MaxRenderThreadMs);
	Root->SetNumberField(TEXT("AvgRHIThreadMs"), Sum.AvgRHIThreadMs);
	Root->SetNumberField(TEXT("MaxRHIThreadMs"), Sum.MaxRHIThreadMs);
	Root->SetNumberField(TEXT("AvgGPUMs"), Sum.AvgGPUMs);
	Root->SetNumberField(TEXT("MaxGPUMs"), Sum.MaxGPUMs);
	Root->SetNumberField(TEXT("AvgDrawCalls"), Sum.AvgDrawCalls);
	Root->SetNumberField(TEXT("PeakDrawCalls"), Sum.PeakDrawCalls);
	Root->SetNumberField(TEXT("PeakTextureVramMB"), Sum.PeakTextureVramMB);
	Root->SetNumberField(TEXT("DedicatedVideoMemoryMB"), Sum.DedicatedVideoMemoryMB);
	Root->SetNumberField(TEXT("PeakTier0Bots"), Sum.PeakTier0Bots);
	Root->SetNumberField(TEXT("PeakTier1Bots"), Sum.PeakTier1Bots);
	Root->SetNumberField(TEXT("PeakTier2Bots"), Sum.PeakTier2Bots);
	Root->SetNumberField(TEXT("AvgAIUpdateTiersMs"), Sum.AvgAIUpdateTiersMs);
	Root->SetNumberField(TEXT("MaxAIUpdateTiersMs"), Sum.MaxAIUpdateTiersMs);
	Root->SetNumberField(TEXT("AvgAITier2SimMs"), Sum.AvgAITier2SimMs);
	Root->SetNumberField(TEXT("MaxAITier2SimMs"), Sum.MaxAITier2SimMs);
	Root->SetNumberField(TEXT("PeakAudioVoices"), Sum.PeakAudioVoices);
	Root->SetNumberField(TEXT("TotalTier2MutedAudioRequests"), Sum.TotalTier2MutedAudioRequests);
	Root->SetNumberField(TEXT("HISMComponents"), Sum.HISMComponents);
	Root->SetNumberField(TEXT("HISMInstances"), Sum.HISMInstances);

	const TSharedRef<FJsonObject> BloodbathObj = MakeShared<FJsonObject>();
	BloodbathObj->SetNumberField(TEXT("Frames"), Sum.BloodbathFrames);
	BloodbathObj->SetNumberField(TEXT("AvgFrameMs"), Sum.BloodbathAvgFrameMs);
	BloodbathObj->SetNumberField(TEXT("OnePercentLowFPS"), Sum.BloodbathOnePercentLowFPS);
	BloodbathObj->SetNumberField(TEXT("PeakDrawCalls"), Sum.BloodbathPeakDrawCalls);
	Root->SetObjectField(TEXT("BloodbathPhase"), BloodbathObj);

	const TSharedRef<FJsonObject> FirestormObj = MakeShared<FJsonObject>();
	FirestormObj->SetNumberField(TEXT("Frames"), Sum.FirestormFrames);
	FirestormObj->SetNumberField(TEXT("AvgFrameMs"), Sum.FirestormAvgFrameMs);
	FirestormObj->SetNumberField(TEXT("OnePercentLowFPS"), Sum.FirestormOnePercentLowFPS);
	FirestormObj->SetNumberField(TEXT("PeakDrawCalls"), Sum.FirestormPeakDrawCalls);
	Root->SetObjectField(TEXT("FirestormPhase"), FirestormObj);

	const TSharedRef<FJsonObject> Gate2Obj = MakeShared<FJsonObject>();
	Gate2Obj->SetBoolField(TEXT("PassAvgFrameTimeLe16_6ms"), Sum.bPassAvgFrameTime);
	Gate2Obj->SetBoolField(TEXT("PassOnePercentLowGe45FPS"), Sum.bPassOnePercentLow);
	Gate2Obj->SetBoolField(TEXT("PassDrawCallsLe2500"), Sum.bPassDrawCalls);
	Gate2Obj->SetBoolField(TEXT("PassZeroPostLoadHitchesOver33ms"), Sum.bPassZeroHitches);
	Gate2Obj->SetBoolField(TEXT("PassAITierBudgets"), Sum.bPassAIBudgets);
	Gate2Obj->SetBoolField(TEXT("PassAudioVoicesLe32"), Sum.bPassAudioBudget);
	Root->SetObjectField(TEXT("Gate2Checks"), Gate2Obj);

	FString JsonStr;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&JsonStr);
	FJsonSerializer::Serialize(Root, Writer);

	const bool bJsonOk =
	    FFileHelper::SaveStringToFile(JsonStr, *OutJsonPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);

	return bCsvOk && bJsonOk;
}

FString UCornucopiaPerfProfilerSubsystem::FormatLivePerfLine() const
{
	const FCornucopiaPerfFrameSample S = CaptureSingleSample(TEXT("Live"), 1.0f / 60.0f);
	return FString::Printf(
	    TEXT("[PerfLive] GT=%.2f ms | RT=%.2f ms | RHI=%.2f ms | GPU=%.2f ms | DrawCalls=%d | Prims=%d | "
	         "TexVRAM=%.1f MB | AI=%d/%d/%d (%.3f/%.3f ms) | Audio=%d/%d (T2Muted=%d) | HISM=%d (%d inst)"),
	    S.GameThreadMs, S.RenderThreadMs, S.RHIThreadMs, S.GPUMs, S.DrawCalls, S.Primitives,
	    S.TextureStreamingVramMB + S.TextureNonStreamingVramMB, S.Tier0Bots, S.Tier1Bots, S.Tier2Bots,
	    S.AIUpdateTiersMs, S.AITier2SimMs, S.ActiveAudioVoices, S.PeakAudioVoices, S.Tier2MutedAudioRequests,
	    S.HISMComponents, S.HISMInstances);
}
