#include "Core/CornucopiaGameInstance.h"
#include "Core/CornucopiaModule.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "PipelineStateCache.h"
#include "ShaderPipelineCache.h"

void UCornucopiaGameInstance::Init()
{
	Super::Init();
	WarmupSnapshot = FPSOWarmupSnapshot();
	bFastBatchModeActive = false;

	UE_LOG(LogCornucopia, Log,
	       TEXT("UCornucopiaGameInstance::Init | BypassHeadless=%d | PipelineCachePending=%d | AsyncPSOPending=%d"),
	       ShouldBypassPSOWarmupForEnvironment() ? 1 : 0, QueryPipelineCachePrecompilesRemaining(),
	       QueryAsyncPSOPrecacheRemaining());
}

void UCornucopiaGameInstance::Shutdown()
{
	RestoreBackgroundBatchMode();
	Super::Shutdown();
}

bool UCornucopiaGameInstance::ShouldBypassPSOWarmupForEnvironment()
{
	const TCHAR* CmdLine = FCommandLine::Get();
	return FParse::Param(CmdLine, TEXT("NullRHI")) || FParse::Param(CmdLine, TEXT("AutoSoakAllBots")) ||
	       IsRunningCommandlet() || GIsAutomationTesting || !FApp::CanEverRender();
}

int32 UCornucopiaGameInstance::QueryPipelineCachePrecompilesRemaining()
{
	return static_cast<int32>(FShaderPipelineCache::NumPrecompilesRemaining());
}

int32 UCornucopiaGameInstance::QueryAsyncPSOPrecacheRemaining()
{
	return static_cast<int32>(PipelineStateCache::NumActivePrecacheRequests());
}

void UCornucopiaGameInstance::SetTestPendingPSOOverride(bool bEnable, int32 PipelineCachePending,
                                                        int32 AsyncPrecachePending, bool bForceIgnoreHeadlessBypass)
{
	bUseTestPendingOverride = bEnable;
	bTestIgnoreHeadlessBypass = bEnable && bForceIgnoreHeadlessBypass;
	TestPipelineCachePending = FMath::Max(0, PipelineCachePending);
	TestAsyncPrecachePending = FMath::Max(0, AsyncPrecachePending);
}

void UCornucopiaGameInstance::ClearTestPendingPSOOverride()
{
	bUseTestPendingOverride = false;
	bTestIgnoreHeadlessBypass = false;
	TestPipelineCachePending = 0;
	TestAsyncPrecachePending = 0;
}

void UCornucopiaGameInstance::RefreshPendingCounts(int32& OutPipelineCachePending, int32& OutAsyncPrecachePending) const
{
	if (bUseTestPendingOverride)
	{
		OutPipelineCachePending = TestPipelineCachePending;
		OutAsyncPrecachePending = TestAsyncPrecachePending;
		return;
	}

	OutPipelineCachePending = QueryPipelineCachePrecompilesRemaining();
	OutAsyncPrecachePending = QueryAsyncPSOPrecacheRemaining();
}

void UCornucopiaGameInstance::EnterFastBatchMode()
{
	if (bFastBatchModeActive || bUseTestPendingOverride || ShouldBypassPSOWarmupForEnvironment())
	{
		return;
	}

	FShaderPipelineCache::SetBatchMode(FShaderPipelineCache::BatchMode::Fast);
	if (FShaderPipelineCache::IsBatchingPaused())
	{
		FShaderPipelineCache::ResumeBatching();
	}
	bFastBatchModeActive = true;
}

void UCornucopiaGameInstance::RestoreBackgroundBatchMode()
{
	if (!bFastBatchModeActive)
	{
		return;
	}

	FShaderPipelineCache::SetBatchMode(FShaderPipelineCache::BatchMode::Background);
	bFastBatchModeActive = false;
}

void UCornucopiaGameInstance::BeginArenaPSOWarmupGate(float TimeoutSeconds)
{
	WarmupSnapshot = FPSOWarmupSnapshot();
	WarmupSnapshot.TimeoutSeconds = FMath::Max(0.1f, TimeoutSeconds);

	const bool bBypass = (!bTestIgnoreHeadlessBypass) && ShouldBypassPSOWarmupForEnvironment();
	if (bBypass)
	{
		WarmupSnapshot.State = EPSOWarmupGateState::Bypassed;
		WarmupSnapshot.bBypassedForHeadless = true;
		WarmupSnapshot.Progress01 = 1.0f;
		return;
	}

	int32 CachePending = 0;
	int32 AsyncPending = 0;
	RefreshPendingCounts(CachePending, AsyncPending);

	WarmupSnapshot.PipelineCacheRemaining = CachePending;
	WarmupSnapshot.AsyncPrecacheRemaining = AsyncPending;
	WarmupSnapshot.TotalPendingPSOs = CachePending + AsyncPending;
	WarmupSnapshot.InitialPendingPSOs = WarmupSnapshot.TotalPendingPSOs;
	WarmupSnapshot.ElapsedSeconds = 0.0f;

	if (WarmupSnapshot.TotalPendingPSOs <= 0)
	{
		WarmupSnapshot.State = EPSOWarmupGateState::Ready;
		WarmupSnapshot.Progress01 = 1.0f;
		RestoreBackgroundBatchMode();
		UE_LOG(LogCornucopia, Log, TEXT("[PSO] Arena warm-up gate READY immediately (0 pending PSOs)."));
		return;
	}

	WarmupSnapshot.State = EPSOWarmupGateState::WarmingUp;
	WarmupSnapshot.Progress01 = 0.0f;
	EnterFastBatchMode();

	UE_LOG(LogCornucopia, Log,
	       TEXT("[PSO] Arena warm-up gate ACTIVE | Pending=%d (PipelineCache=%d, AsyncPrecache=%d) | Timeout=%.1fs"),
	       WarmupSnapshot.TotalPendingPSOs, CachePending, AsyncPending, WarmupSnapshot.TimeoutSeconds);
}

bool UCornucopiaGameInstance::TickArenaPSOWarmupGate(float DeltaSeconds)
{
	if (IsPSOWarmupGateComplete())
	{
		return true;
	}

	if (WarmupSnapshot.State != EPSOWarmupGateState::WarmingUp)
	{
		return true;
	}

	WarmupSnapshot.ElapsedSeconds += FMath::Max(0.0f, DeltaSeconds);

	int32 CachePending = 0;
	int32 AsyncPending = 0;
	RefreshPendingCounts(CachePending, AsyncPending);

	WarmupSnapshot.PipelineCacheRemaining = CachePending;
	WarmupSnapshot.AsyncPrecacheRemaining = AsyncPending;
	WarmupSnapshot.TotalPendingPSOs = CachePending + AsyncPending;

	if (WarmupSnapshot.TotalPendingPSOs > WarmupSnapshot.InitialPendingPSOs)
	{
		WarmupSnapshot.InitialPendingPSOs = WarmupSnapshot.TotalPendingPSOs;
	}

	if (WarmupSnapshot.TotalPendingPSOs <= 0)
	{
		WarmupSnapshot.State = EPSOWarmupGateState::Ready;
		WarmupSnapshot.Progress01 = 1.0f;
		RestoreBackgroundBatchMode();
		UE_LOG(LogCornucopia, Log, TEXT("[PSO] Arena warm-up gate COMPLETE (0 pending) in %.2f s."),
		       WarmupSnapshot.ElapsedSeconds);
		return true;
	}

	if (WarmupSnapshot.InitialPendingPSOs > 0)
	{
		const float Completed = static_cast<float>(WarmupSnapshot.InitialPendingPSOs - WarmupSnapshot.TotalPendingPSOs);
		WarmupSnapshot.Progress01 =
		    FMath::Clamp(Completed / static_cast<float>(WarmupSnapshot.InitialPendingPSOs), 0.0f, 0.99f);
	}

	if (WarmupSnapshot.ElapsedSeconds >= WarmupSnapshot.TimeoutSeconds)
	{
		WarmupSnapshot.State = EPSOWarmupGateState::TimedOut;
		WarmupSnapshot.Progress01 = 1.0f;
		RestoreBackgroundBatchMode();
		UE_LOG(LogCornucopia, Warning,
		       TEXT("[PSO] Arena warm-up gate TIMED OUT after %.2f s (%d pending: Cache=%d, Async=%d) — releasing "
		            "match entry cleanly."),
		       WarmupSnapshot.ElapsedSeconds, WarmupSnapshot.TotalPendingPSOs, CachePending, AsyncPending);
		return true;
	}

	return false;
}

void UCornucopiaGameInstance::ResetPSOWarmupGate()
{
	RestoreBackgroundBatchMode();
	WarmupSnapshot = FPSOWarmupSnapshot();
}
