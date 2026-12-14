#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "InputActionValue.h"
#include "TributePlayerController.generated.h"

class ACameraActor;
class ATributeCharacter;
class UCornucopiaHUDWidget;
class UInputAction;
class UInputMappingContext;

/**
 * PlayerController for Project Cornucopia ([M1.04]):
 *  - Owns Enhanced Input mapping (loads Content/Cornucopia/Input/* assets with clean runtime fallback)
 *  - Enforces free camera yaw/pitch look during [M1.03] -60 s -> 0 s podium countdown lock
 *  - Provides PIE verification exec commands (CornucopiaSkipCountdown, CornucopiaTestStepOff, CornucopiaRenderTier)
 */
UCLASS()
class CORNUCOPIA_API ATributePlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	ATributePlayerController();

	virtual void BeginPlay() override;
	virtual void SetupInputComponent() override;
	virtual void OnPossess(APawn* InPawn) override;
	virtual void Tick(float DeltaSeconds) override;

	/** PIE debug command: skips remaining podium countdown to T = 0.0 s and fires OnPodiumCountdownReleased. */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|Debug")
	void CornucopiaSkipCountdown();

	/** PIE debug command: displaces player 135 cm off armed podium while T < 0 to verify CheckStepOffViolation(). */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|Debug")
	void CornucopiaTestStepOff();

	/** Runtime rendering tier toggle: 0 = Tier_A_SoftwareLumen, 1 = Tier_B_NonRT. */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|Rendering")
	void CornucopiaRenderTier(int32 TierIndex);

	/** PIE debug command: logs all 9 GAS vitals, active GameplayTags, and current biome environment. */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|Debug")
	void CornucopiaLogVitals();

	/** PIE debug command: applies damage via GAS ExecCalc_CombatDamage (optional PoiseDamage & BleedRate). */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|Debug")
	void CornucopiaApplyDamage(float BaseDamage, float PoiseDamage = 0.0f, float BleedRate = 0.0f);

	/** PIE debug command: adds Toxicity via GAS (> 20 triggers State.Intoxicated & DoT). */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|Debug")
	void CornucopiaApplyToxicity(float ToxicityAmount);

	/** PIE debug command: drinks untreated water at player location using biome-weighted Standard/Quell toxicity roll.
	 */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|Debug")
	void CornucopiaDrinkUntreatedWater();

	/** PIE debug command: sets a named vital (Health, Stamina, Hydration, Nutrition, BodyTemp, Poise, BleedRate,
	 * Toxicity, Encumbrance). */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|Debug")
	void CornucopiaSetVital(const FString& VitalName, float Value);

	/** PIE debug command: equips (replaces) a Tribute Token by ID (e.g. TOK_MockingjayPin, TOK_SilverLocket). */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|Debug")
	void CornucopiaEquipToken(const FString& TokenID);

	/** PIE debug command: logs equipped Tribute Token, Token.* tag, stack count, charm socket, and all 8 modifier
	 * values. */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|Debug")
	void CornucopiaLogToken();

	/** PIE debug command: equips any 5-archetype weapon by ID/alias (e.g. WPN_CombatKnife, WPN_HuntingSpear,
	 * WPN_Hatchet, WPN_Machete, WPN_RecurveBow, WPN_ImprovisedSling, Unarmed) and stocks starter ammo. */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|Debug")
	void CornucopiaEquipWeapon(const FString& ItemID);

	/** PIE debug command: spawns a combat-ready ATributeCharacter training dummy in front of the player. */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|Debug")
	void CornucopiaSpawnDummy(float DistanceCm = 240.0f, const FString& WeaponID = TEXT("WPN_Hatchet"));

	/** PIE debug command: orders nearest training dummy to execute a Light (0) or Heavy (1) melee swing toward player.
	 */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|Debug")
	void CornucopiaDummyAttack(int32 bHeavy = 0);

	/** PIE debug command: orders nearest training dummy to open its 180 ms universal parry window. */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|Debug")
	void CornucopiaDummyParry();

	/** PIE debug command: logs equipped weapon, ammo, combat tags, last hit summary, and nearest dummy state. */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|Debug")
	void CornucopiaLogCombat();

	/** PIE debug command: grants ItemID x Quantity directly into UInventoryComponent (syncs weight & quick-slots). */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|Debug")
	void CornucopiaGiveItem(const FString& ItemID, int32 Quantity = 1);

	/** PIE debug command: stocks crafting materials + untreated water to test all 6 DT_CraftRecipes in PIE. */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|Debug")
	void CornucopiaGiveCraftKit();

	/** PIE debug command: drops active item (or named ItemID) as a ground-snapped ALootPickupActor. */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|Debug")
	void CornucopiaDropItem(const FString& ItemID = TEXT(""));

	/** PIE debug command: consumes a carried Consumable/Medical item via UGA_ConsumeItem. */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|Debug")
	void CornucopiaUseItem(const FString& ItemID);

	/** PIE debug command: starts non-pausing field crafting for any DT_CraftRecipes row/alias. */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|Debug")
	void CornucopiaCraft(const FString& RecipeID);

	/** PIE debug command: logs carried items, quick-slots, weight, and encumbrance threshold status. */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|Debug")
	void CornucopiaLogInventory();

	/** PIE debug command: toggles legacy on-screen debug text lines on/off alongside the diegetic HUD. */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|Debug")
	void CornucopiaToggleDebugHUD();

	/** PIE debug command: logs UAISignificanceSubsystem Tier-0/1/2 bot counts, transitions, wake snaps & offscreen sim
	 * stats. */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|AI")
	void CornucopiaLogAITiers();

	/** PIE debug command: spawns Count AI bots (0 = MatchMode default 23/47) and partitions into Tier 0/1/2. */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|AI")
	void CornucopiaSpawnBots(int32 Count = 0);

	/** PIE debug command: logs all active ATributeAIController states, RiskTolerance splits, reservations & unstuck
	 * counts. */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|AI")
	void CornucopiaLogAI();

	/** PIE debug command: logs UTributeTrustSubsystem N x N matrix, active 2-4 packs, betrayals & player trust scores.
	 */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|AI")
	void CornucopiaLogAlliances();

	/** PIE debug command: overrides ACornucopiaGameState::AliveTributeCount to verify <=6 betrayal & <=2 dissolution.
	 */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|AI")
	void CornucopiaForceAliveCount(int32 NewAliveCount);

	/** PIE debug command: forces AArenaHazardZoneActor directly to PhaseIndex [0..5]. */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|Gamemaker")
	void CornucopiaForceZonePhase(int32 PhaseIndex);

	/** PIE debug command: triggers a Gamemaker event (GM_Firestorm, GM_ToxicFog, GM_MuttationPack, GM_SponsorDrop,
	 * GM_AcidSquall). */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|Gamemaker")
	void CornucopiaTriggerGamemaker(const FString& EventID);

	/** PIE debug command: logs UGamemakerDirectorSubsystem stall timers, clusters, and live zone phase status. */
	UFUNCTION(Exec, BlueprintCallable, Category = "Cornucopia|Gamemaker")
	void CornucopiaLogGamemaker();

	UFUNCTION(BlueprintPure, Category = "Cornucopia|UI")
	UCornucopiaHUDWidget* GetCornucopiaHUDWidget() const { return HUDWidget; }

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|UI")
	void SetOverlayCursorMode(bool bShowCursorForUI);

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|UI")
	void SetPauseMenuOpen(bool bInOpen);

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|UI")
	void TogglePauseMenu();

	UFUNCTION(BlueprintPure, Category = "Cornucopia|UI")
	bool IsPauseMenuOpen() const { return bIsPauseMenuOpen; }

	/** Handles live [Y] keybind to skip podium countdown down to 10.0 s (safe no-op outside >10s countdown). */
	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Match")
	bool RequestSkipPodiumCountdownToTenSeconds();

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Options")
	void ApplyUserSettingsFromGameInstance();

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Options")
	void RebindActionKey(FName ActionId, FKey NewKey);

	UFUNCTION(BlueprintPure, Category = "Cornucopia|Options")
	FKey GetBoundKeyForAction(FName ActionId) const;

	UFUNCTION(BlueprintCallable, Category = "Cornucopia|Options")
	void ResetAllKeyBindingsToDefault();

protected:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input")
	TObjectPtr<UInputMappingContext> DefaultMappingContext;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input")
	TObjectPtr<UInputMappingContext> CombatMappingContext;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input")
	TObjectPtr<UInputAction> MoveAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input")
	TObjectPtr<UInputAction> LookAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input")
	TObjectPtr<UInputAction> JumpAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input")
	TObjectPtr<UInputAction> SprintAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input")
	TObjectPtr<UInputAction> WalkToggleAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input")
	TObjectPtr<UInputAction> CrouchSlideAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input")
	TObjectPtr<UInputAction> AimAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input")
	TObjectPtr<UInputAction> CameraStanceAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input|Combat")
	TObjectPtr<UInputAction> PrimaryAttackAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input|Combat")
	TObjectPtr<UInputAction> HeavyAttackAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input|Combat")
	TObjectPtr<UInputAction> ParryAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input|Combat")
	TObjectPtr<UInputAction> ThrowWeaponAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input|Combat")
	TObjectPtr<UInputAction> DodgeAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input|Combat")
	TObjectPtr<UInputAction> EquipInteractAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input|Combat")
	TObjectPtr<UInputAction> WeaponCycleAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input|Combat")
	TObjectPtr<UInputAction> EquipSlot0Action;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input|Combat")
	TObjectPtr<UInputAction> EquipSlot1Action;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input|Combat")
	TObjectPtr<UInputAction> EquipSlot2Action;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input|Combat")
	TObjectPtr<UInputAction> EquipSlot3Action;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input|Combat")
	TObjectPtr<UInputAction> EquipSlot4Action;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input|Combat")
	TObjectPtr<UInputAction> EquipSlot5Action;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input|Survival")
	TObjectPtr<UInputAction> EquipSlot6Action;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input|Survival")
	TObjectPtr<UInputAction> EquipSlot7Action;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input|Survival")
	TObjectPtr<UInputAction> EquipSlot8Action;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input|Survival")
	TObjectPtr<UInputAction> EquipSlot9Action;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input|Survival")
	TObjectPtr<UInputAction> FieldCraftRadialAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input|Survival")
	TObjectPtr<UInputAction> DropItemAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input|Survival")
	TObjectPtr<UInputAction> TruceToggleAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input|UI")
	TObjectPtr<UInputAction> ToggleMinimapAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input|UI")
	TObjectPtr<UInputAction> PauseMenuAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input|Match")
	TObjectPtr<UInputAction> SkipCountdownAction;

	/** Optional WidgetBlueprint override (defaults to /Game/Cornucopia/UI/WBP_CornucopiaHUD or C++
	 * UCornucopiaHUDWidget). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|UI")
	TSubclassOf<UCornucopiaHUDWidget> HUDWidgetClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Camera")
	float LookSensitivityYaw = 1.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Camera")
	float LookSensitivityPitch = 1.0f;

	/** Negates Y look axis to counteract UE's negative default InputPitchScale so Mouse Up looks Up. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Camera")
	bool bInvertLookY = true;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Camera")
	float ViewPitchMinDeg = -65.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Camera")
	float ViewPitchMaxDeg = 65.0f;

private:
	void EnsureInputAssetsInitialized();
	void RegisterMappingContext();
	void EnsureHUDCreated();
	ATributeCharacter* GetControlledTribute() const;

	void OnMoveTriggered(const FInputActionValue& Value);
	void OnLookTriggered(const FInputActionValue& Value);
	void OnJumpStarted(const FInputActionValue& Value);
	void OnJumpCompleted(const FInputActionValue& Value);
	void OnSprintStarted(const FInputActionValue& Value);
	void OnSprintCompleted(const FInputActionValue& Value);
	void OnWalkToggleTriggered(const FInputActionValue& Value);
	void OnCrouchSlideStarted(const FInputActionValue& Value);
	void OnAimStarted(const FInputActionValue& Value);
	void OnAimCompleted(const FInputActionValue& Value);
	void OnCameraStanceTriggered(const FInputActionValue& Value);
	void OnPrimaryAttackStarted(const FInputActionValue& Value);
	void OnPrimaryAttackCompleted(const FInputActionValue& Value);
	void OnHeavyAttackStarted(const FInputActionValue& Value);
	void OnParryStarted(const FInputActionValue& Value);
	void OnThrowWeaponStarted(const FInputActionValue& Value);
	void OnDodgeStarted(const FInputActionValue& Value);
	void OnEquipInteractStarted(const FInputActionValue& Value);
	void OnWeaponCycleStarted(const FInputActionValue& Value);
	void OnEquipSlot0Started(const FInputActionValue& Value);
	void OnEquipSlot1Started(const FInputActionValue& Value);
	void OnEquipSlot2Started(const FInputActionValue& Value);
	void OnEquipSlot3Started(const FInputActionValue& Value);
	void OnEquipSlot4Started(const FInputActionValue& Value);
	void OnEquipSlot5Started(const FInputActionValue& Value);
	void OnEquipSlot6Started(const FInputActionValue& Value);
	void OnEquipSlot7Started(const FInputActionValue& Value);
	void OnEquipSlot8Started(const FInputActionValue& Value);
	void OnEquipSlot9Started(const FInputActionValue& Value);
	void OnFieldCraftRadialStarted(const FInputActionValue& Value);
	void OnDropItemStarted(const FInputActionValue& Value);
	void OnTruceToggleStarted(const FInputActionValue& Value);
	void OnToggleMinimapStarted(const FInputActionValue& Value);
	void OnPauseMenuStarted(const FInputActionValue& Value);
	void OnSkipCountdownStarted(const FInputActionValue& Value);

	ATributeCharacter* FindNearestTrainingDummy() const;

	UPROPERTY(Transient)
	TObjectPtr<UCornucopiaHUDWidget> HUDWidget;

	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> PauseMappingContext;

	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> ExtraQuickSlotsMappingContext;

	bool bInputAssetsBound = false;
	bool bShowLegacyDebugText = false;
	bool bIsPauseMenuOpen = false;
	bool bOverlayCursorActive = false;
	void UpdateMainMenuCornucopiaCamera(float DeltaSeconds);
	UInputAction* ResolveRebindableAction(FName ActionId, UInputMappingContext*& OutContext) const;

	UPROPERTY(Transient)
	TObjectPtr<ACameraActor> MainMenuCameraActor;

	float MainMenuOrbitAngleDeg = 28.0f;
	int32 NextDummyTributeId = 900;
};
