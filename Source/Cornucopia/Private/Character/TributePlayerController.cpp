#include "Character/TributePlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Character/TributeCharacter.h"
#include "Core/CornucopiaGameMode.h"
#include "Core/CornucopiaGameState.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaModule.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GAS/TributeAttributeSet.h"
#include "GAS/TributeTokenComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "Misc/PackageName.h"

namespace
{
template <typename TAsset> TAsset* TryLoadInputAssetIfPresent(const TCHAR* ObjectPath)
{
	const FSoftObjectPath SoftPath(ObjectPath);
	if (!SoftPath.IsValid())
	{
		return nullptr;
	}
	const FString PkgName = SoftPath.GetLongPackageName();
	if (PkgName.IsEmpty() || !FPackageName::DoesPackageExist(PkgName))
	{
		return nullptr;
	}
	return Cast<TAsset>(SoftPath.TryLoad());
}

const TCHAR* GaitToString(ETributeGait Gait)
{
	switch (Gait)
	{
	case ETributeGait::Walk:
		return TEXT("Walk");
	case ETributeGait::Jog:
		return TEXT("Jog");
	case ETributeGait::Sprint:
		return TEXT("Sprint");
	case ETributeGait::Crouch:
		return TEXT("Crouch");
	case ETributeGait::Slide:
		return TEXT("Slide");
	case ETributeGait::Mantle:
		return TEXT("Mantle");
	case ETributeGait::Falling:
		return TEXT("Falling");
	case ETributeGait::Idle:
	default:
		return TEXT("Idle");
	}
}

const TCHAR* CameraModeToString(ETributeCameraMode Mode)
{
	switch (Mode)
	{
	case ETributeCameraMode::Combat:
		return TEXT("Combat (210 cm / 78 deg)");
	case ETributeCameraMode::BowADS:
		return TEXT("BowADS (115 cm / 60 deg)");
	case ETributeCameraMode::Explore:
	default:
		return TEXT("Explore (240 cm / 82 deg)");
	}
}
} // namespace

ATributePlayerController::ATributePlayerController()
{
	PrimaryActorTick.bCanEverTick = true;
}

void ATributePlayerController::BeginPlay()
{
	Super::BeginPlay();

	EnsureInputAssetsInitialized();
	RegisterMappingContext();

	if (PlayerCameraManager)
	{
		PlayerCameraManager->ViewPitchMin = ViewPitchMinDeg;
		PlayerCameraManager->ViewPitchMax = ViewPitchMaxDeg;
	}

	// Capture mouse cleanly for 3P OTS gameplay
	FInputModeGameOnly GameInputMode;
	SetInputMode(GameInputMode);
	bShowMouseCursor = false;
	SetIgnoreLookInput(false);
}

void ATributePlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	EnsureInputAssetsInitialized();
	RegisterMappingContext();
	SetIgnoreLookInput(false);

	if (PlayerCameraManager)
	{
		PlayerCameraManager->ViewPitchMin = ViewPitchMinDeg;
		PlayerCameraManager->ViewPitchMax = ViewPitchMaxDeg;
	}
}

void ATributePlayerController::EnsureInputAssetsInitialized()
{
	// 1. Attempt to load authored Enhanced Input .uasset files under /Game/Cornucopia/Input/ if present.
	if (!MoveAction)
	{
		MoveAction = TryLoadInputAssetIfPresent<UInputAction>(TEXT("/Game/Cornucopia/Input/IA_Move.IA_Move"));
	}
	if (!LookAction)
	{
		LookAction = TryLoadInputAssetIfPresent<UInputAction>(TEXT("/Game/Cornucopia/Input/IA_Look.IA_Look"));
	}
	if (!JumpAction)
	{
		JumpAction = TryLoadInputAssetIfPresent<UInputAction>(TEXT("/Game/Cornucopia/Input/IA_Jump.IA_Jump"));
	}
	if (!SprintAction)
	{
		SprintAction = TryLoadInputAssetIfPresent<UInputAction>(TEXT("/Game/Cornucopia/Input/IA_Sprint.IA_Sprint"));
	}
	if (!WalkToggleAction)
	{
		WalkToggleAction =
		    TryLoadInputAssetIfPresent<UInputAction>(TEXT("/Game/Cornucopia/Input/IA_WalkToggle.IA_WalkToggle"));
	}
	if (!CrouchSlideAction)
	{
		CrouchSlideAction =
		    TryLoadInputAssetIfPresent<UInputAction>(TEXT("/Game/Cornucopia/Input/IA_CrouchSlide.IA_CrouchSlide"));
	}
	if (!AimAction)
	{
		AimAction = TryLoadInputAssetIfPresent<UInputAction>(TEXT("/Game/Cornucopia/Input/IA_Aim.IA_Aim"));
	}
	if (!CameraStanceAction)
	{
		CameraStanceAction =
		    TryLoadInputAssetIfPresent<UInputAction>(TEXT("/Game/Cornucopia/Input/IA_CameraStance.IA_CameraStance"));
	}
	if (!DefaultMappingContext)
	{
		DefaultMappingContext = TryLoadInputAssetIfPresent<UInputMappingContext>(
		    TEXT("/Game/Cornucopia/Input/IMC_TributeDefault.IMC_TributeDefault"));
	}

	// 2. Runtime programmatic fallback so Enhanced Input always functions even before asset generation.
	auto MakeAction = [this](TObjectPtr<UInputAction>& Target, const TCHAR* Name, EInputActionValueType Type)
	{
		if (!Target)
		{
			Target = NewObject<UInputAction>(this, Name);
			Target->ValueType = Type;
		}
	};

	MakeAction(MoveAction, TEXT("IA_Move_Runtime"), EInputActionValueType::Axis2D);
	MakeAction(LookAction, TEXT("IA_Look_Runtime"), EInputActionValueType::Axis2D);
	MakeAction(JumpAction, TEXT("IA_Jump_Runtime"), EInputActionValueType::Boolean);
	MakeAction(SprintAction, TEXT("IA_Sprint_Runtime"), EInputActionValueType::Boolean);
	MakeAction(WalkToggleAction, TEXT("IA_WalkToggle_Runtime"), EInputActionValueType::Boolean);
	MakeAction(CrouchSlideAction, TEXT("IA_CrouchSlide_Runtime"), EInputActionValueType::Boolean);
	MakeAction(AimAction, TEXT("IA_Aim_Runtime"), EInputActionValueType::Boolean);
	MakeAction(CameraStanceAction, TEXT("IA_CameraStance_Runtime"), EInputActionValueType::Boolean);

	if (!DefaultMappingContext)
	{
		DefaultMappingContext = NewObject<UInputMappingContext>(this, TEXT("IMC_TributeDefault_Runtime"));

		// WASD -> IA_Move (X = Right/Left, Y = Forward/Back)
		{
			FEnhancedActionKeyMapping& WMap = DefaultMappingContext->MapKey(MoveAction, EKeys::W);
			UInputModifierSwizzleAxis* SwizzleW = NewObject<UInputModifierSwizzleAxis>(DefaultMappingContext);
			SwizzleW->Order = EInputAxisSwizzle::YXZ;
			WMap.Modifiers.Add(SwizzleW);

			FEnhancedActionKeyMapping& SMap = DefaultMappingContext->MapKey(MoveAction, EKeys::S);
			UInputModifierSwizzleAxis* SwizzleS = NewObject<UInputModifierSwizzleAxis>(DefaultMappingContext);
			SwizzleS->Order = EInputAxisSwizzle::YXZ;
			UInputModifierNegate* NegateS = NewObject<UInputModifierNegate>(DefaultMappingContext);
			SMap.Modifiers.Add(SwizzleS);
			SMap.Modifiers.Add(NegateS);

			DefaultMappingContext->MapKey(MoveAction, EKeys::D);

			FEnhancedActionKeyMapping& AMap = DefaultMappingContext->MapKey(MoveAction, EKeys::A);
			UInputModifierNegate* NegateA = NewObject<UInputModifierNegate>(DefaultMappingContext);
			AMap.Modifiers.Add(NegateA);

			DefaultMappingContext->MapKey(MoveAction, EKeys::Gamepad_Left2D);
		}

		// Mouse 2D & Gamepad Right Stick -> IA_Look (Y pitch sign handled via bInvertLookY)
		DefaultMappingContext->MapKey(LookAction, EKeys::Mouse2D);
		DefaultMappingContext->MapKey(LookAction, EKeys::Gamepad_Right2D);

		DefaultMappingContext->MapKey(JumpAction, EKeys::SpaceBar);
		DefaultMappingContext->MapKey(JumpAction, EKeys::Gamepad_FaceButton_Bottom);

		DefaultMappingContext->MapKey(SprintAction, EKeys::LeftShift);
		DefaultMappingContext->MapKey(SprintAction, EKeys::Gamepad_LeftThumbstick);

		DefaultMappingContext->MapKey(WalkToggleAction, EKeys::LeftAlt);

		DefaultMappingContext->MapKey(CrouchSlideAction, EKeys::C);
		DefaultMappingContext->MapKey(CrouchSlideAction, EKeys::LeftControl);
		DefaultMappingContext->MapKey(CrouchSlideAction, EKeys::Gamepad_FaceButton_Right);

		DefaultMappingContext->MapKey(AimAction, EKeys::RightMouseButton);
		DefaultMappingContext->MapKey(AimAction, EKeys::Gamepad_LeftTrigger);

		DefaultMappingContext->MapKey(CameraStanceAction, EKeys::V);
	}
}

void ATributePlayerController::RegisterMappingContext()
{
	if (!DefaultMappingContext)
	{
		return;
	}

	if (const ULocalPlayer* LocalPlayer = GetLocalPlayer())
	{
		if (UEnhancedInputLocalPlayerSubsystem* InputSubsystem =
		        ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(LocalPlayer))
		{
			if (!InputSubsystem->HasMappingContext(DefaultMappingContext))
			{
				InputSubsystem->AddMappingContext(DefaultMappingContext, /*Priority=*/0);
			}
		}
	}
}

void ATributePlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	EnsureInputAssetsInitialized();

	if (UEnhancedInputComponent* EnhancedInput = Cast<UEnhancedInputComponent>(InputComponent))
	{
		if (bInputAssetsBound)
		{
			return;
		}
		bInputAssetsBound = true;

		if (MoveAction)
		{
			EnhancedInput->BindAction(MoveAction, ETriggerEvent::Triggered, this,
			                          &ATributePlayerController::OnMoveTriggered);
		}
		if (LookAction)
		{
			EnhancedInput->BindAction(LookAction, ETriggerEvent::Triggered, this,
			                          &ATributePlayerController::OnLookTriggered);
		}
		if (JumpAction)
		{
			EnhancedInput->BindAction(JumpAction, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnJumpStarted);
			EnhancedInput->BindAction(JumpAction, ETriggerEvent::Completed, this,
			                          &ATributePlayerController::OnJumpCompleted);
		}
		if (SprintAction)
		{
			EnhancedInput->BindAction(SprintAction, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnSprintStarted);
			EnhancedInput->BindAction(SprintAction, ETriggerEvent::Completed, this,
			                          &ATributePlayerController::OnSprintCompleted);
		}
		if (WalkToggleAction)
		{
			EnhancedInput->BindAction(WalkToggleAction, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnWalkToggleTriggered);
		}
		if (CrouchSlideAction)
		{
			EnhancedInput->BindAction(CrouchSlideAction, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnCrouchSlideStarted);
		}
		if (AimAction)
		{
			EnhancedInput->BindAction(AimAction, ETriggerEvent::Started, this, &ATributePlayerController::OnAimStarted);
			EnhancedInput->BindAction(AimAction, ETriggerEvent::Completed, this,
			                          &ATributePlayerController::OnAimCompleted);
		}
		if (CameraStanceAction)
		{
			EnhancedInput->BindAction(CameraStanceAction, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnCameraStanceTriggered);
		}
	}
}

void ATributePlayerController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

#if !UE_BUILD_SHIPPING
	if (GEngine && IsLocalController())
	{
		const UWorld* World = GetWorld();
		const ACornucopiaGameState* GS = World ? World->GetGameState<ACornucopiaGameState>() : nullptr;
		const ATributeCharacter* Tribute = GetControlledTribute();

		if (GS && Tribute)
		{
			if (Tribute->IsDead())
			{
				GEngine->AddOnScreenDebugMessage(4100, 0.0f, FColor::Red, TEXT("[CORNUCOPIA] STATUS: ELIMINATED"));
			}
			else if (GS->IsPodiumCountdownActive())
			{
				GEngine->AddOnScreenDebugMessage(
				    4100, 0.0f, FColor::Yellow,
				    FString::Printf(TEXT("[CORNUCOPIA] PODIUM LOCKED | T-%.1f s | Free Look Active | Console: "
				                         "CornucopiaSkipCountdown | CornucopiaTestStepOff"),
				                    GS->GetCountdownRemainingSeconds()));
			}
			else if (GS->GetMatchPhase() == EMatchPhase::ActiveMatch)
			{
				const float Speed2D = Tribute->GetCharacterMovement()
				                          ? static_cast<float>(Tribute->GetCharacterMovement()->Velocity.Size2D())
				                          : 0.0f;
				GEngine->AddOnScreenDebugMessage(
				    4100, 0.0f, FColor::Green,
				    FString::Printf(
				        TEXT("[CORNUCOPIA] T+%.1f s | Gait: %s | Speed: %.0f cm/s | Stamina: %.0f | Cam: %s | "
				             "WASD/Shift/C/Alt/Space/RMB/V"),
				        GS->GetMatchClockSeconds(), GaitToString(Tribute->GetCurrentGait()), Speed2D,
				        Tribute->GetLocomotionStamina(), CameraModeToString(Tribute->GetCameraMode())));
			}
			else
			{
				GEngine->AddOnScreenDebugMessage(
				    4100, 0.0f, FColor::Cyan,
				    TEXT("[CORNUCOPIA] Generating procedural arena, Cornucopia & podium ring..."));
			}

			if (const UTributeAbilitySystemComponent* ASC = Tribute->GetTributeAbilitySystemComponent())
			{
				GEngine->AddOnScreenDebugMessage(4101, 0.0f, FColor::White,
				                                 FString::Printf(TEXT("[VITALS] %s"), *ASC->FormatVitalsSummary()));
			}
			if (const UTributeTokenComponent* TokenComp = Tribute->GetTokenComponent())
			{
				GEngine->AddOnScreenDebugMessage(4102, 0.0f, FColor::Yellow,
				                                 FString::Printf(TEXT("[TOKEN] %s"), *TokenComp->FormatTokenSummary()));
			}
		}
	}
#endif
}

ATributeCharacter* ATributePlayerController::GetControlledTribute() const
{
	return Cast<ATributeCharacter>(GetPawn());
}

void ATributePlayerController::OnMoveTriggered(const FInputActionValue& Value)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleMoveInput(Value.Get<FVector2D>());
	}
}

void ATributePlayerController::OnLookTriggered(const FInputActionValue& Value)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		const FVector2D RawLook = Value.Get<FVector2D>();
		const float PitchSign = bInvertLookY ? -1.0f : 1.0f;
		Tribute->HandleLookInput(
		    FVector2D(RawLook.X * LookSensitivityYaw, RawLook.Y * LookSensitivityPitch * PitchSign));
	}
}

void ATributePlayerController::OnJumpStarted(const FInputActionValue& /*Value*/)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleJumpPressed();
	}
}

void ATributePlayerController::OnJumpCompleted(const FInputActionValue& /*Value*/)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleJumpReleased();
	}
}

void ATributePlayerController::OnSprintStarted(const FInputActionValue& /*Value*/)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleSprintStarted();
	}
}

void ATributePlayerController::OnSprintCompleted(const FInputActionValue& /*Value*/)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleSprintCompleted();
	}
}

void ATributePlayerController::OnWalkToggleTriggered(const FInputActionValue& /*Value*/)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleWalkToggle();
	}
}

void ATributePlayerController::OnCrouchSlideStarted(const FInputActionValue& /*Value*/)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleCrouchOrSlidePressed();
	}
}

void ATributePlayerController::OnAimStarted(const FInputActionValue& /*Value*/)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleAimStarted();
	}
}

void ATributePlayerController::OnAimCompleted(const FInputActionValue& /*Value*/)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleAimCompleted();
	}
}

void ATributePlayerController::OnCameraStanceTriggered(const FInputActionValue& /*Value*/)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleCycleCameraStance();
	}
}

void ATributePlayerController::CornucopiaSkipCountdown()
{
	if (UWorld* World = GetWorld())
	{
		if (ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
		{
			if (GS->IsPodiumCountdownActive())
			{
				const float Remaining = GS->GetCountdownRemainingSeconds();
				GS->AdvanceMatchClock(Remaining + 0.05f);
				UE_LOG(LogCornucopia, Log, TEXT("CornucopiaSkipCountdown: fast-forwarded %.2f s to T=0.0 s release."),
				       Remaining);
			}
		}
	}
}

void ATributePlayerController::CornucopiaTestStepOff()
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		const bool bDetonated = Tribute->DebugTriggerPodiumStepOff();
		UE_LOG(LogCornucopia, Warning, TEXT("CornucopiaTestStepOff: StepOffViolation=%s"),
		       bDetonated ? TEXT("TRUE (DETONATED)") : TEXT("FALSE (Podium Disarmed or Unassigned)"));
	}
}

void ATributePlayerController::CornucopiaRenderTier(int32 TierIndex)
{
	if (UWorld* World = GetWorld())
	{
		if (ACornucopiaGameMode* GM = World->GetAuthGameMode<ACornucopiaGameMode>())
		{
			GM->ApplyRenderTierPreset(TierIndex == 1 ? ERenderTierPreset::Tier_B_NonRT
			                                         : ERenderTierPreset::Tier_A_SoftwareLumen);
		}
	}
}

void ATributePlayerController::CornucopiaLogVitals()
{
	if (const ATributeCharacter* Tribute = GetControlledTribute())
	{
		if (const UTributeAbilitySystemComponent* ASC = Tribute->GetTributeAbilitySystemComponent())
		{
			const FBiomeEnvironmentSample Env = ASC->SampleBiomeEnvironmentAtLocation(Tribute->GetActorLocation());
			const FString Summary = FString::Printf(
			    TEXT("%s | Biome=%d AmbTemp=%.1fC HydMult=%.2f StdTox=%.0f%% QQTox=%.0f%% BloodDecals=%d"),
			    *ASC->FormatVitalsSummary(), static_cast<int32>(Env.BiomeType), Env.AmbientTempC,
			    Env.HydrationDrainMult, Env.StandardToxicWaterChance * 100.0f,
			    Env.QuarterQuellToxicWaterChance * 100.0f, Tribute->GetTotalBloodDecalsSpawned());
			UE_LOG(LogCornucopia, Log, TEXT("CornucopiaLogVitals: %s"), *Summary);
#if !UE_BUILD_SHIPPING
			if (GEngine)
			{
				GEngine->AddOnScreenDebugMessage(4105, 6.0f, FColor::Cyan, Summary);
			}
#endif
		}
	}
}

void ATributePlayerController::CornucopiaApplyDamage(float BaseDamage, float PoiseDamage, float BleedRate)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		if (UTributeAbilitySystemComponent* ASC = Tribute->GetTributeAbilitySystemComponent())
		{
			ASC->ApplyDamageViaGAS(BaseDamage, CornucopiaTags::Damage_Melee_Light, Tribute, Tribute, PoiseDamage,
			                       BleedRate);
			UE_LOG(LogCornucopia, Log, TEXT("CornucopiaApplyDamage(%.1f, Poise=%.1f, Bleed=%.2f) -> %s"), BaseDamage,
			       PoiseDamage, BleedRate, *ASC->FormatVitalsSummary());
		}
	}
}

void ATributePlayerController::CornucopiaApplyToxicity(float ToxicityAmount)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		if (UTributeAbilitySystemComponent* ASC = Tribute->GetTributeAbilitySystemComponent())
		{
			ASC->ApplyDamageViaGAS(0.0f, CornucopiaTags::Damage_Survival_Toxicity, Tribute, Tribute, 0.0f, 0.0f,
			                       ToxicityAmount);
			UE_LOG(LogCornucopia, Log, TEXT("CornucopiaApplyToxicity(%.1f) -> %s"), ToxicityAmount,
			       *ASC->FormatVitalsSummary());
		}
	}
}

void ATributePlayerController::CornucopiaDrinkUntreatedWater()
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		const FWaterConsumptionResult Res = Tribute->ConsumeUntreatedWater();
#if !UE_BUILD_SHIPPING
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(
			    4106, 5.0f, Res.bWasToxic ? FColor::Orange : FColor::Green,
			    FString::Printf(TEXT("Untreated Water (Biome=%d, Chance=%.0f%%): %s (+%.0f Hyd, +%.1f Tox)"),
			                    static_cast<int32>(Res.BiomeType), Res.ToxicityRollChance * 100.0f,
			                    Res.bWasToxic ? TEXT("CONTAMINATED!") : TEXT("Clean"), Res.AppliedHydrationDelta,
			                    Res.AppliedToxicityDelta));
		}
#endif
	}
}

void ATributePlayerController::CornucopiaSetVital(const FString& VitalName, float Value)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		if (UTributeAbilitySystemComponent* ASC = Tribute->GetTributeAbilitySystemComponent())
		{
			const bool bOk = ASC->DebugSetVitalByName(FName(*VitalName), Value);
			UE_LOG(LogCornucopia, Log, TEXT("CornucopiaSetVital(%s=%.2f) [%s] -> %s"), *VitalName, Value,
			       bOk ? TEXT("OK") : TEXT("UNKNOWN_VITAL"), *ASC->FormatVitalsSummary());
		}
	}
}

void ATributePlayerController::CornucopiaEquipToken(const FString& TokenID)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		const bool bEquipped = Tribute->EquipTributeToken(FName(*TokenID));
		const UTributeTokenComponent* TokenComp = Tribute->GetTokenComponent();
		const FString Summary = TokenComp ? TokenComp->FormatTokenSummary() : TEXT("TokenComponent=<missing>");
		UE_LOG(LogCornucopia, Log, TEXT("CornucopiaEquipToken(%s) [%s] -> %s"), *TokenID,
		       bEquipped ? TEXT("OK") : TEXT("INVALID_TOKEN"), *Summary);
#if !UE_BUILD_SHIPPING
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(4107, 6.0f, bEquipped ? FColor::Green : FColor::Red,
			                                 FString::Printf(TEXT("CornucopiaEquipToken(%s): %s"), *TokenID, *Summary));
		}
#endif
	}
}

void ATributePlayerController::CornucopiaLogToken()
{
	if (const ATributeCharacter* Tribute = GetControlledTribute())
	{
		const UTributeTokenComponent* TokenComp = Tribute->GetTokenComponent();
		const UTributeAttributeSet* Attrs = Tribute->GetTributeAttributeSet();
		const FString TokenSummary = TokenComp ? TokenComp->FormatTokenSummary() : TEXT("TokenComponent=<missing>");
		const FString ModifiersSummary =
		    Attrs ? FString::Printf(TEXT("BowDraw=%.2f Sprint=%.2f BleedIn=%.2f Craft=%.2f HydDrain=%.2f "
		                                 "CrouchNoise=%.2f PoiseRegen=%.2f ToxIn=%.2f"),
		                            Attrs->GetBowDrawStaminaCost(), Attrs->GetSprintStaminaCost(),
		                            Attrs->GetIncomingBleedRate(), Attrs->GetCraftDurationScale(),
		                            Attrs->GetHydrationDrainRate(), Attrs->GetCrouchNoiseRadius(),
		                            Attrs->GetPoiseRegenRate(), Attrs->GetIncomingToxicityRate())
		          : TEXT("Attributes=<missing>");

		const FString FullMsg = FString::Printf(TEXT("%s | Modifiers: %s"), *TokenSummary, *ModifiersSummary);
		UE_LOG(LogCornucopia, Log, TEXT("CornucopiaLogToken: %s"), *FullMsg);
#if !UE_BUILD_SHIPPING
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(4108, 8.0f, FColor::Cyan, FullMsg);
		}
#endif
	}
}
