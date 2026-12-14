#pragma once

#include "CoreMinimal.h"
#include "Core/CornucopiaTypes.h"
#include "Engine/GameInstance.h"
#include "InputCoreTypes.h"
#include "CornucopiaGameInstance.generated.h"

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FPendingMatchLaunchRequest
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Match")
	bool bHasPendingMatchLaunch = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Match")
	bool bSkipMainMenu = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Match")
	EMatchMode GameModeType = EMatchMode::Standard24;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Match")
	int32 Seed = 1001;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|Match")
	FName SelectedTokenId = FName(TEXT("TOK_MockingjayPin"));
};

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FCornucopiaUserSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Options")
	float MouseSensitivity = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Options")
	bool bInvertMouseY = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Options")
	float MasterVolume = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Options")
	ERenderTierPreset RenderTier = ERenderTierPreset::Tier_A_SoftwareLumen;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Options")
	bool bShowMinimap = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cornucopia|Options")
	TMap<FName, FKey> KeyBindings;
};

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
	static constexpr const TCHAR* ArenaRuntimeMapPath = TEXT("/Game/Cornucopia/Maps/L_ArenaRuntime");

	virtual void Init() override;
	virtual void Shutdown() override;

	// --- Persistent Match Launch Request (survives UGameplayStatics::OpenLevel) ---
	/** Queues a clean level-reload launch payload (Enter Arena, Restart, Play Again, or Return to Main Menu). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Match")
	void QueueMatchLaunchRequest(bool bInSkipMainMenu, EMatchMode InMode, int32 InSeed, FName InSelectedTokenId);

	/** Consumes and clears any pending launch payload; returns true if a pending request was present. */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Match")
	bool ConsumePendingMatchLaunchRequest(FPendingMatchLaunchRequest& OutRequest);

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Match")
	bool HasPendingMatchLaunchRequest() const { return PendingMatchLaunch.bHasPendingMatchLaunch; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Match")
	const FPendingMatchLaunchRequest& GetPendingMatchLaunchRequest() const { return PendingMatchLaunch; }

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Match")
	void ClearPendingMatchLaunchRequest();

	// --- Persistent User Options & Keybindings ---
	void EnsureDefaultKeyBindings()
	{
		if (UserSettings.KeyBindings.IsEmpty())
		{
			ResetDefaultKeyBindings();
		}
	}

	void ResetDefaultKeyBindings()
	{
		UserSettings.KeyBindings.Reset();
		UserSettings.KeyBindings.Add(FName(TEXT("Jump")), EKeys::SpaceBar);
		UserSettings.KeyBindings.Add(FName(TEXT("Sprint")), EKeys::LeftShift);
		UserSettings.KeyBindings.Add(FName(TEXT("CrouchSlide")), EKeys::C);
		UserSettings.KeyBindings.Add(FName(TEXT("WalkToggle")), EKeys::LeftAlt);
		UserSettings.KeyBindings.Add(FName(TEXT("EquipInteract")), EKeys::E);
		UserSettings.KeyBindings.Add(FName(TEXT("Parry")), EKeys::Q);
		UserSettings.KeyBindings.Add(FName(TEXT("HeavyAttack")), EKeys::R);
		UserSettings.KeyBindings.Add(FName(TEXT("ThrowWeapon")), EKeys::G);
		UserSettings.KeyBindings.Add(FName(TEXT("Dodge")), EKeys::X);
		UserSettings.KeyBindings.Add(FName(TEXT("FieldCraft")), EKeys::F);
		UserSettings.KeyBindings.Add(FName(TEXT("DropItem")), EKeys::Z);
		UserSettings.KeyBindings.Add(FName(TEXT("TruceToggle")), EKeys::T);
		UserSettings.KeyBindings.Add(FName(TEXT("ToggleMinimap")), EKeys::M);
		UserSettings.KeyBindings.Add(FName(TEXT("SkipCountdown")), EKeys::Y);
		UserSettings.KeyBindings.Add(FName(TEXT("CameraStance")), EKeys::V);
	}

	FCornucopiaUserSettings& GetMutableUserSettings()
	{
		EnsureDefaultKeyBindings();
		return UserSettings;
	}

	const FCornucopiaUserSettings& GetUserSettings() const { return UserSettings; }

	/** Returns true once PSOs have completed initial session warm-up so subsequent OpenLevel reloads skip delays. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|PSO")
	bool HasCompletedInitialPSOWarmup() const { return bInitialPSOWarmupCompleted; }

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|PSO")
	void SetInitialPSOWarmupCompleted(bool bInCompleted) { bInitialPSOWarmupCompleted = bInCompleted; }

	/** Automated cooked-runtime verification state (only active under -AutoVerifyRestartFlow). */
	int32 GetAutoVerifyRestartStage() const { return AutoVerifyRestartStage; }
	void SetAutoVerifyRestartStage(int32 InStage) { AutoVerifyRestartStage = InStage; }
	int32 GetAutoVerifyPreviousSeed() const { return AutoVerifyPreviousSeed; }
	void SetAutoVerifyPreviousSeed(int32 InSeed) { AutoVerifyPreviousSeed = InSeed; }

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
	FPendingMatchLaunchRequest PendingMatchLaunch;
	FCornucopiaUserSettings UserSettings;
	bool bFastBatchModeActive = false;
	bool bInitialPSOWarmupCompleted = false;
	int32 AutoVerifyRestartStage = 0;
	int32 AutoVerifyPreviousSeed = 0;

	// Deterministic unit-test override state (never enabled in gameplay)
	bool bUseTestPendingOverride = false;
	bool bTestIgnoreHeadlessBypass = false;
	int32 TestPipelineCachePending = 0;
	int32 TestAsyncPrecachePending = 0;
};
