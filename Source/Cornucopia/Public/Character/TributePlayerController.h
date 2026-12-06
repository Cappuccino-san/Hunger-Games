#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "InputActionValue.h"
#include "TributePlayerController.generated.h"

class ATributeCharacter;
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

protected:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cornucopia|Input")
	TObjectPtr<UInputMappingContext> DefaultMappingContext;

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

	bool bInputAssetsBound = false;
};
