#pragma once

#include "CoreMinimal.h"
#include "Core/CornucopiaTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "CornucopiaPerfProfilerSubsystem.generated.h"

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FCornucopiaPerfFrameSample
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	int32 FrameIndex = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float ElapsedSeconds = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float MatchTimeSeconds = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	FString PhaseTag;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float FrameMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float GameThreadMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float RenderThreadMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float RHIThreadMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float GPUMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	int32 DrawCalls = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	int32 Primitives = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float TextureStreamingVramMB = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float TextureNonStreamingVramMB = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float DedicatedVideoMemoryMB = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	int32 Tier0Bots = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	int32 Tier1Bots = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	int32 Tier2Bots = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float AIUpdateTiersMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float AITier2SimMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	int32 ActiveAudioVoices = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	int32 PeakAudioVoices = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	int32 Tier2MutedAudioRequests = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	int32 HISMComponents = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	int32 HISMInstances = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	bool bIsHitchOver33ms = false;
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FCornucopiaPerfSummary
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	FString MatchMode;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	int32 MatchSeed = 1001;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	FString RenderTier;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	FString Resolution;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	FString GPUAdapter;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	int32 SampledFrames = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	int32 WarmupFrames = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	int32 BloodbathFrames = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	int32 FirestormFrames = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float AvgFrameMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float AvgFPS = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float P95FrameMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float P99FrameMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float OnePercentLowFPS = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float MaxFrameMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	int32 PostLoadHitchesOver33ms = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float AvgGameThreadMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float MaxGameThreadMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float AvgRenderThreadMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float MaxRenderThreadMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float AvgRHIThreadMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float MaxRHIThreadMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float AvgGPUMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float MaxGPUMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float AvgDrawCalls = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	int32 PeakDrawCalls = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float PeakTextureVramMB = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float DedicatedVideoMemoryMB = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	int32 PeakTier0Bots = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	int32 PeakTier1Bots = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	int32 PeakTier2Bots = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float AvgAIUpdateTiersMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float MaxAIUpdateTiersMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float AvgAITier2SimMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float MaxAITier2SimMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	int32 PeakAudioVoices = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	int32 TotalTier2MutedAudioRequests = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	int32 HISMComponents = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	int32 HISMInstances = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float BloodbathAvgFrameMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float BloodbathOnePercentLowFPS = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	int32 BloodbathPeakDrawCalls = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float FirestormAvgFrameMs = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	float FirestormOnePercentLowFPS = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	int32 FirestormPeakDrawCalls = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	bool bPassAvgFrameTime = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	bool bPassOnePercentLow = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	bool bPassDrawCalls = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	bool bPassZeroHitches = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	bool bPassAIBudgets = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Perf")
	bool bPassAudioBudget = false;
};

/**
 * Runtime Gate 2 Performance & Unreal Insights Telemetry Subsystem ([M5.01]):
 *  - Remains completely idle (zero tick cost, zero RNG perturbation) unless explicitly started via
 *    -AutoSpectateBloodbath, BeginCapture(), or console commands.
 *  - Captures per-frame Wall/GameThread/RenderThread/RHI/GPU ms, Draw Calls, Texture VRAM, AI Tier-0/1/2 counts
 *    and tick cost, Audio voice concurrency, and >33 ms post-load hitches across the opening Cornucopia bloodbath
 *    and an active Gamemaker Firestorm.
 *  - Emits Unreal Insights TRACE_BOOKMARK markers and exports per-frame CSV + summary JSON to Saved/Profiling/.
 */
UCLASS()
class CORNUCOPIA_API UCornucopiaPerfProfilerSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// §5.2 Gate 2 Hard Performance Ceilings
	static constexpr float TargetAvgFrameMs = 16.6f; // >= 60 FPS
	static constexpr float TargetOnePercentLowFPS = 45.0f;
	static constexpr float HitchThresholdMs = 33.0f;
	static constexpr int32 MaxDrawCallsBudget = 2500;
	static constexpr float MaxVramBudgetMB = 7168.0f; // 7.0 GB
	static constexpr int32 MaxAudioVoicesBudget = 32;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override { return bCaptureActive; }
	virtual bool IsTickableInEditor() const override { return false; }

	/** Starts a timed profiling session (Warmup -> Bloodbath -> Firestorm -> CSV/JSON export). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Perf")
	void BeginCapture(const FMatchConfiguration& InConfig, const FString& InOutputPrefix, float InWarmupSeconds = 3.0f,
	                  float InDurationSeconds = 32.0f, float InFirestormTriggerSeconds = 16.0f,
	                  bool bInAutoExitOnComplete = false);

	/** Stops an active capture and exports CSV + JSON to Saved/Profiling/. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Perf")
	bool StopCaptureAndExport(FString& OutCsvPath, FString& OutJsonPath);

	/** Captures one immediate point-in-time snapshot (used by Tick, console stats, and unit tests). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Perf")
	FCornucopiaPerfFrameSample CaptureSingleSample(const FString& PhaseTag, float DeltaTimeSeconds) const;

	/** Computes aggregate Gate 2 summary statistics from all collected post-warmup samples. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|Perf")
	FCornucopiaPerfSummary ComputeSummary() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Perf")
	bool IsCapturing() const { return bCaptureActive; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Perf")
	int32 GetSampleCount() const { return Samples.Num(); }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Perf")
	FString FormatLivePerfLine() const;

	const TArray<FCornucopiaPerfFrameSample>& GetSamples() const { return Samples; }

private:
	static float ComputePercentile(TArray<float> Values, float Percentile01);
	void TriggerProfilingFirestorm();
	bool ExportFiles(FString& OutCsvPath, FString& OutJsonPath) const;

	FMatchConfiguration ActiveConfig;
	FString OutputPrefix;
	TArray<FCornucopiaPerfFrameSample> Samples;

	double CaptureStartWallSeconds = 0.0;
	double LastFrameWallSeconds = 0.0;
	float WarmupSeconds = 3.0f;
	float DurationSeconds = 32.0f;
	float FirestormTriggerSeconds = 16.0f;
	int32 FrameCounter = 0;

	bool bCaptureActive = false;
	bool bBloodbathBookmarked = false;
	bool bFirestormTriggered = false;
	bool bAutoExitOnComplete = false;
};
