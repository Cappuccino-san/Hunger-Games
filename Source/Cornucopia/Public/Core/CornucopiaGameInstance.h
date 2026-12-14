#pragma once

#include "CoreMinimal.h"
#include "Engine/GameInstance.h"
#include "CornucopiaGameInstance.generated.h"

UENUM(BlueprintType)
enum class EPSOWarmupGateState : uint8
{
	Idle,
	WarmingUp,
	Ready,
	TimedOut,
	Bypassed
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FPSOWarmupSnapshot
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|PSO")
	EPSOWarmupGateState State = EPSOWarmupGateState::Idle;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|PSO")
	int32 InitialPendingPSOs = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|PSO")
	int32 PipelineCacheRemaining = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|PSO")
	int32 AsyncPrecacheRemaining = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|PSO")
	int32 TotalPendingPSOs = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|PSO")
	float ElapsedSeconds = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|PSO")
	float TimeoutSeconds = 15.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|PSO")
	float Progress01 = 1.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|PSO")
	bool bBypassedForHeadless = false;
};

/**
 * Project Cornucopia GameInstance ([M6.01]):
 *  - Manages the runtime arena-load PSO warm-up gate so match entry / podium countdown waits for
 *    FShaderPipelineCache::NumPrecompilesRemaining() and async PSO precaching
 * (PipelineStateCache::NumActivePrecacheRequests()) to reach 0 pending (with a safe timeout guard so it can never
 * soft-lock).
 *  - Switches FShaderPipelineCache batching to BatchMode::Fast during warm-up and restores BatchMode::Background on
 * release.
 *  - Automatically bypasses instantaneously under -NullRHI, commandlets, -AutoSoakAllBots, or UE Automation tests so
 *    headless soak & determinism runs remain non-blocking and bit-identical.
 */
UCLASS()
class CORNUCOPIA_API UCornucopiaGameInstance : public UGameInstance
{
	GENERATED_BODY()

public:
	static constexpr float DefaultWarmupTimeoutSeconds = 15.0f;

	virtual void Init() override;
	virtual void Shutdown() override;

	/** Returns true when running under -NullRHI, commandlet, -AutoSoakAllBots, non-rendering host, or automation tests.
	 */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|PSO")
	static bool ShouldBypassPSOWarmupForEnvironment();

	/** Live query of FShaderPipelineCache::NumPrecompilesRemaining(). */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|PSO")
	static int32 QueryPipelineCachePrecompilesRemaining();

	/** Live query of PipelineStateCache::NumActivePrecacheRequests(). */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|PSO")
	static int32 QueryAsyncPSOPrecacheRemaining();

	/** Starts the arena-load PSO warm-up gate; completes immediately if bypassed or already at 0 pending PSOs. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|PSO")
	void BeginArenaPSOWarmupGate(float TimeoutSeconds = 15.0f);

	/** Advances the warm-up gate by DeltaSeconds; returns true once the gate is complete (Ready/TimedOut/Bypassed). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|PSO")
	bool TickArenaPSOWarmupGate(float DeltaSeconds);

	/** Resets the warm-up gate back to Idle and restores background PSO batching if needed. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|PSO")
	void ResetPSOWarmupGate();

	UFUNCTION(BlueprintPure, Category = "Cornucopia|PSO")
	bool IsPSOWarmupGateActive() const { return WarmupSnapshot.State == EPSOWarmupGateState::WarmingUp; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|PSO")
	bool IsPSOWarmupGateComplete() const
	{
		return WarmupSnapshot.State == EPSOWarmupGateState::Ready ||
		       WarmupSnapshot.State == EPSOWarmupGateState::TimedOut ||
		       WarmupSnapshot.State == EPSOWarmupGateState::Bypassed;
	}

	UFUNCTION(BlueprintPure, Category = "Cornucopia|PSO")
	EPSOWarmupGateState GetPSOWarmupGateState() const { return WarmupSnapshot.State; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|PSO")
	FPSOWarmupSnapshot GetPSOWarmupSnapshot() const { return WarmupSnapshot; }

	/** Headless unit-test hook to deterministically simulate pending PSO counts without a live DX12 driver. */
	void SetTestPendingPSOOverride(bool bEnable, int32 PipelineCachePending, int32 AsyncPrecachePending,
	                               bool bForceIgnoreHeadlessBypass = true);
	void ClearTestPendingPSOOverride();

private:
	void RefreshPendingCounts(int32& OutPipelineCachePending, int32& OutAsyncPrecachePending) const;
	void EnterFastBatchMode();
	void RestoreBackgroundBatchMode();

	FPSOWarmupSnapshot WarmupSnapshot;
	bool bFastBatchModeActive = false;

	// Deterministic unit-test override state (never enabled in gameplay)
	bool bUseTestPendingOverride = false;
	bool bTestIgnoreHeadlessBypass = false;
	int32 TestPipelineCachePending = 0;
	int32 TestAsyncPrecachePending = 0;
};
