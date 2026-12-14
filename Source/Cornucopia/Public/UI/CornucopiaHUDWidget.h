#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Core/CornucopiaTypes.h"
#include "GAS/TributeTokenComponent.h"
#include "CornucopiaHUDWidget.generated.h"

class ACornucopiaGameState;
class ATributeCharacter;
class SCornucopiaHUDCanvas;
class SEditableTextBox;
class UFieldCraftRadialWidget;
struct FKillfeedEntry;

USTRUCT(BlueprintType)
struct CORNUCOPIA_API FCornucopiaBleedHUDFeedback
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|UI")
	bool bIsBleeding = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|UI")
	bool bIsLowHealth = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|UI")
	float BleedRate = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|UI")
	float BleedVignetteAlpha = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|UI")
	float LowHealthHeartbeatAlpha = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|UI")
	float DamageFlashAlpha = 0.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Cornucopia|UI")
	FString BleedAlertBannerText;
};

/**
 * Minimalist Diegetic HUD Base (§1.1 / [M2.04]):
 *  - Ultra-dark high-contrast palette (#000000 / #07080A), tabular monospace numerals, ZERO minimap.
 *  - Top sliding compass bar with cardinal bearings + alive tribute counter & match clock.
 *  - Bottom-left precision vital bars/ticks (Health, Stamina, Poise, Hydration, Nutrition, BodyTemp,
 *    Bleed/Toxicity status alerts) + equipped Tribute Token badge.
 *  - Bottom-center 1-5 quick-slot inventory toolbar + encumbrance weight bar (75% & 100% thresholds).
 *  - Interactive world pickup prompt ([E] Pick up <Item>), dynamic ranged aiming reticle during
 *    State.BowDrawing / ranged equip, real-time craft/consume progress bar, and non-pausing radial craft overlay.
 *  - Works both directly from C++ and as the parent class of thin Data-Only WBP_CornucopiaHUD.
 */
UCLASS()
class CORNUCOPIA_API UCornucopiaHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UCornucopiaHUDWidget(const FObjectInitializer& ObjectInitializer);

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|UI")
	void BindToTribute(ATributeCharacter* InTribute);

	UFUNCTION(BlueprintPure, Category = "Cornucopia|UI")
	ATributeCharacter* GetBoundTribute() const { return BoundTribute.Get(); }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|UI")
	UFieldCraftRadialWidget* GetCraftRadialWidget() const { return CraftRadialWidget; }

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|UI")
	void SetCraftRadialOpen(bool bInOpen);

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|UI")
	void ToggleCraftRadial();

	UFUNCTION(BlueprintPure, Category = "Cornucopia|UI")
	bool IsCraftRadialOpen() const;

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|UI")
	void SetMinimapVisible(bool bInVisible) { bMinimapVisible = bInVisible; }

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|UI")
	void ToggleMinimap() { bMinimapVisible = !bMinimapVisible; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|UI")
	bool IsMinimapVisible() const { return bMinimapVisible; }

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|UI")
	void SetPauseMenuOpen(bool bInOpen) { bPauseMenuOpen = bInOpen; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|UI")
	bool IsPauseMenuOpen() const { return bPauseMenuOpen; }

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|UI")
	void SetOptionsMenuOpen(bool bInOpen)
	{
		bOptionsMenuOpen = bInOpen;
		if (!bInOpen)
		{
			ListeningRebindActionId = NAME_None;
		}
	}

	UFUNCTION(BlueprintPure, Category = "Cornucopia|UI")
	bool IsOptionsMenuOpen() const { return bOptionsMenuOpen; }

	UFUNCTION(BlueprintPure, Category = "Cornucopia|UI")
	bool IsMainMenuVisible() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|UI")
	bool IsMatchEndVisible() const;

	UFUNCTION(BlueprintPure, Category = "Cornucopia|UI")
	bool IsPlayerVictor() const;

	/** Evaluates pulsing crimson blood vignette, <35% HP heartbeat, 0.35 s damage flash, and BLEEDING banner state. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|UI")
	static FCornucopiaBleedHUDFeedback EvaluateBleedingHUDFeedback(const ATributeCharacter* Tribute,
	                                                               float WorldTimeSeconds);

	/** Returns true when the interactive [Y] SKIP COUNTDOWN TO 10s HUD pill should be rendered. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|UI")
	static bool ShouldShowPodiumSkipHint(const ACornucopiaGameState* GameState, const ATributeCharacter* Tribute,
	                                     bool bIsPaused);

	/** Formats the HUD / spectator tribute identity readout including District 01..12. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|UI")
	static FString FormatTributeDistrictReadout(int32 TributeId, int32 DistrictNumber, bool bIsSpectating = false);

	/** Formats a killfeed entry with Victim & Attacker District 01..12 labels. */
	UFUNCTION(BlueprintPure, Category = "Cornucopia|UI")
	static FString FormatKillfeedEntryText(const FKillfeedEntry& Entry);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

private:
	TSharedRef<SWidget> BuildMainMenuOverlay();
	TSharedRef<SWidget> BuildPSOWarmupOverlay();
	TSharedRef<SWidget> BuildPauseMenuOverlay();
	TSharedRef<SWidget> BuildMatchEndOverlay();
	TSharedRef<SWidget> BuildOptionsOverlay();

	void RefreshTokenCatalog();
	void SyncMenuSelectionFromGameMode();
	FString FormatSelectedTokenBuffReadout() const;
	bool IsPSOWarmupVisible() const;

	UPROPERTY(Transient)
	TObjectPtr<UFieldCraftRadialWidget> CraftRadialWidget;

	TWeakObjectPtr<ATributeCharacter> BoundTribute;
	TSharedPtr<SCornucopiaHUDCanvas> HUDCanvas;
	TSharedPtr<SEditableTextBox> SeedInputBox;
	TArray<FNamedTributeTokenEntry> TokenCatalog;
	EMatchMode SelectedMenuMode = EMatchMode::Standard24;
	int32 SelectedMenuSeed = 1001;
	int32 SelectedTokenIndex = 0;
	bool bMinimapVisible = true;
	bool bPauseMenuOpen = false;
	bool bOptionsMenuOpen = false;
	int32 ActiveOptionsTab = 0;
	FName ListeningRebindActionId = NAME_None;
	TSharedPtr<SWidget> OptionsKeyCaptureWidget;
};
