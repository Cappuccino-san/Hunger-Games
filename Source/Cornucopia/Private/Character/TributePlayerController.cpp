#include "Character/TributePlayerController.h"
#include "AudioDevice.h"
#include "Core/CornucopiaGameInstance.h"
#include "Camera/CameraActor.h"
#include "AI/AISignificanceSubsystem.h"
#include "AI/TributeAIController.h"
#include "AI/TributeTrustSubsystem.h"
#include "Arena/ArenaGeneratorSubsystem.h"
#include "Arena/ArenaHazardZoneActor.h"
#include "Arena/CornucopiaGenerator.h"
#include "Gamemaker/GamemakerDirectorSubsystem.h"
#include "Blueprint/UserWidget.h"
#include "Camera/PlayerCameraManager.h"
#include "Character/CraftingComponent.h"
#include "Character/InventoryComponent.h"
#include "Character/TributeCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Core/CornucopiaGameMode.h"
#include "Core/CornucopiaGameState.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaModule.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Framework/Application/SlateApplication.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GAS/TributeAttributeSet.h"
#include "GAS/TributeTokenComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/PackageName.h"
#include "UI/CornucopiaHUDWidget.h"
#include "UI/FieldCraftRadialWidget.h"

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
	bShouldPerformFullTickWhenPaused = true;
}

void ATributePlayerController::BeginPlay()
{
	Super::BeginPlay();

	// Every fresh level load starts strictly unpaused with clean input-ignore counters.
	bIsPauseMenuOpen = false;
	bOverlayCursorActive = false;
	ResetIgnoreInputFlags();
	if (UWorld* World = GetWorld())
	{
		UGameplayStatics::SetGamePaused(World, false);
	}

	EnsureInputAssetsInitialized();
	RegisterMappingContext();

	if (PlayerCameraManager)
	{
		PlayerCameraManager->ViewPitchMin = ViewPitchMinDeg;
		PlayerCameraManager->ViewPitchMax = ViewPitchMaxDeg;
	}

	// Capture mouse cleanly for 3P OTS gameplay unless Main Menu or Match-End overlay is active
	EnsureHUDCreated();
	const ACornucopiaGameState* GS = GetWorld() ? GetWorld()->GetGameState<ACornucopiaGameState>() : nullptr;
	const bool bMenuActive = GS && (GS->GetMatchPhase() == EMatchPhase::MainMenu ||
	                                GS->GetMatchPhase() == EMatchPhase::MatchEnded || GS->IsPlayerEliminated());
	SetOverlayCursorMode(bMenuActive);
	ApplyUserSettingsFromGameInstance();
}

void ATributePlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	EnsureInputAssetsInitialized();
	RegisterMappingContext();
	if (!bOverlayCursorActive)
	{
		ResetIgnoreInputFlags();
	}

	if (PlayerCameraManager)
	{
		PlayerCameraManager->ViewPitchMin = ViewPitchMinDeg;
		PlayerCameraManager->ViewPitchMax = ViewPitchMaxDeg;
	}

	EnsureHUDCreated();
	if (HUDWidget)
	{
		HUDWidget->BindToTribute(Cast<ATributeCharacter>(InPawn));
	}
}

void ATributePlayerController::EnsureHUDCreated()
{
	if (!IsLocalController() || IsRunningCommandlet() || FApp::IsUnattended() || !GEngine || !GEngine->GameViewport)
	{
		return;
	}

	if (!HUDWidget)
	{
		UClass* WidgetCls = HUDWidgetClass.Get();
		if (!WidgetCls)
		{
			static const FSoftClassPath WbpHudPath(TEXT("/Game/Cornucopia/UI/WBP_CornucopiaHUD.WBP_CornucopiaHUD_C"));
			if (FPackageName::DoesPackageExist(WbpHudPath.GetLongPackageName()))
			{
				WidgetCls = WbpHudPath.TryLoadClass<UCornucopiaHUDWidget>();
			}
		}
		if (!WidgetCls)
		{
			WidgetCls = UCornucopiaHUDWidget::StaticClass();
		}

		HUDWidget = CreateWidget<UCornucopiaHUDWidget>(this, WidgetCls);
		if (HUDWidget)
		{
			HUDWidget->BindToTribute(GetControlledTribute());
			HUDWidget->AddToViewport(/*ZOrder=*/10);
		}
	}
	else if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		HUDWidget->BindToTribute(Tribute);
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

	// [M2.03] Combat Enhanced Input Actions
	MakeAction(PrimaryAttackAction, TEXT("IA_PrimaryAttack_Runtime"), EInputActionValueType::Boolean);
	MakeAction(HeavyAttackAction, TEXT("IA_HeavyAttack_Runtime"), EInputActionValueType::Boolean);
	MakeAction(ParryAction, TEXT("IA_Parry_Runtime"), EInputActionValueType::Boolean);
	MakeAction(ThrowWeaponAction, TEXT("IA_ThrowWeapon_Runtime"), EInputActionValueType::Boolean);
	MakeAction(DodgeAction, TEXT("IA_Dodge_Runtime"), EInputActionValueType::Boolean);
	MakeAction(EquipInteractAction, TEXT("IA_EquipInteract_Runtime"), EInputActionValueType::Boolean);
	MakeAction(WeaponCycleAction, TEXT("IA_WeaponCycle_Runtime"), EInputActionValueType::Boolean);
	MakeAction(EquipSlot0Action, TEXT("IA_EquipSlot0_Runtime"), EInputActionValueType::Boolean);
	MakeAction(EquipSlot1Action, TEXT("IA_EquipSlot1_Runtime"), EInputActionValueType::Boolean);
	MakeAction(EquipSlot2Action, TEXT("IA_EquipSlot2_Runtime"), EInputActionValueType::Boolean);
	MakeAction(EquipSlot3Action, TEXT("IA_EquipSlot3_Runtime"), EInputActionValueType::Boolean);
	MakeAction(EquipSlot4Action, TEXT("IA_EquipSlot4_Runtime"), EInputActionValueType::Boolean);
	MakeAction(EquipSlot5Action, TEXT("IA_EquipSlot5_Runtime"), EInputActionValueType::Boolean);
	MakeAction(EquipSlot6Action, TEXT("IA_EquipSlot6_Runtime"), EInputActionValueType::Boolean);
	MakeAction(EquipSlot7Action, TEXT("IA_EquipSlot7_Runtime"), EInputActionValueType::Boolean);
	MakeAction(EquipSlot8Action, TEXT("IA_EquipSlot8_Runtime"), EInputActionValueType::Boolean);
	MakeAction(EquipSlot9Action, TEXT("IA_EquipSlot9_Runtime"), EInputActionValueType::Boolean);
	MakeAction(FieldCraftRadialAction, TEXT("IA_FieldCraftRadial_Runtime"), EInputActionValueType::Boolean);
	MakeAction(DropItemAction, TEXT("IA_DropItem_Runtime"), EInputActionValueType::Boolean);
	MakeAction(TruceToggleAction, TEXT("IA_TruceToggle_Runtime"), EInputActionValueType::Boolean);
	MakeAction(ToggleMinimapAction, TEXT("IA_ToggleMinimap_Runtime"), EInputActionValueType::Boolean);
	MakeAction(PauseMenuAction, TEXT("IA_PauseMenu_Runtime"), EInputActionValueType::Boolean);
	if (!SkipCountdownAction)
	{
		SkipCountdownAction =
		    TryLoadInputAssetIfPresent<UInputAction>(TEXT("/Game/Cornucopia/Input/IA_SkipCountdown.IA_SkipCountdown"));
	}
	MakeAction(SkipCountdownAction, TEXT("IA_SkipCountdown_Runtime"), EInputActionValueType::Boolean);
	if (PauseMenuAction)
	{
		PauseMenuAction->bTriggerWhenPaused = true;
		if (!PauseMappingContext)
		{
			PauseMappingContext = NewObject<UInputMappingContext>(this, TEXT("IMC_TributePause_Runtime"));
			PauseMappingContext->MapKey(PauseMenuAction, EKeys::Escape);
			PauseMappingContext->MapKey(PauseMenuAction, EKeys::P);
		}
	}

	if (!CombatMappingContext)
	{
		CombatMappingContext = TryLoadInputAssetIfPresent<UInputMappingContext>(
		    TEXT("/Game/Cornucopia/Input/IMC_TributeCombat.IMC_TributeCombat"));
	}
	if (!CombatMappingContext)
	{
		CombatMappingContext = NewObject<UInputMappingContext>(this, TEXT("IMC_TributeCombat_Runtime"));
		CombatMappingContext->MapKey(PrimaryAttackAction, EKeys::LeftMouseButton);
		CombatMappingContext->MapKey(PrimaryAttackAction, EKeys::Gamepad_RightTrigger);
		CombatMappingContext->MapKey(HeavyAttackAction, EKeys::MiddleMouseButton);
		CombatMappingContext->MapKey(HeavyAttackAction, EKeys::R);
		CombatMappingContext->MapKey(HeavyAttackAction, EKeys::Gamepad_RightShoulder);
		CombatMappingContext->MapKey(ParryAction, EKeys::Q);
		CombatMappingContext->MapKey(ParryAction, EKeys::Gamepad_LeftShoulder);
		CombatMappingContext->MapKey(ThrowWeaponAction, EKeys::G);
		CombatMappingContext->MapKey(DodgeAction, EKeys::X);
		CombatMappingContext->MapKey(DodgeAction, EKeys::ThumbMouseButton);
		CombatMappingContext->MapKey(EquipInteractAction, EKeys::E);
		CombatMappingContext->MapKey(EquipInteractAction, EKeys::Gamepad_FaceButton_Left);
		CombatMappingContext->MapKey(WeaponCycleAction, EKeys::Tab);
		CombatMappingContext->MapKey(EquipSlot0Action, EKeys::Zero);
		CombatMappingContext->MapKey(EquipSlot1Action, EKeys::One);
		CombatMappingContext->MapKey(EquipSlot2Action, EKeys::Two);
		CombatMappingContext->MapKey(EquipSlot3Action, EKeys::Three);
		CombatMappingContext->MapKey(EquipSlot4Action, EKeys::Four);
		CombatMappingContext->MapKey(EquipSlot5Action, EKeys::Five);
		CombatMappingContext->MapKey(EquipSlot6Action, EKeys::Six);
		CombatMappingContext->MapKey(FieldCraftRadialAction, EKeys::F);
		CombatMappingContext->MapKey(FieldCraftRadialAction, EKeys::B);
		CombatMappingContext->MapKey(DropItemAction, EKeys::Z);
		CombatMappingContext->MapKey(DropItemAction, EKeys::BackSpace);
		CombatMappingContext->MapKey(TruceToggleAction, EKeys::T);
		CombatMappingContext->MapKey(TruceToggleAction, EKeys::Gamepad_DPad_Up);
		CombatMappingContext->MapKey(ToggleMinimapAction, EKeys::M);
		CombatMappingContext->MapKey(ToggleMinimapAction, EKeys::Gamepad_Special_Left);
		CombatMappingContext->MapKey(SkipCountdownAction, EKeys::Y);
	}

	if (!ExtraQuickSlotsMappingContext)
	{
		ExtraQuickSlotsMappingContext = NewObject<UInputMappingContext>(this, TEXT("IMC_TributeExtraSlots_Runtime"));
		bool bHasSix = false;
		if (CombatMappingContext)
		{
			for (const FEnhancedActionKeyMapping& M : CombatMappingContext->GetMappings())
			{
				if (M.Key == EKeys::Six)
				{
					bHasSix = true;
					break;
				}
			}
		}
		if (!bHasSix && EquipSlot6Action)
		{
			ExtraQuickSlotsMappingContext->MapKey(EquipSlot6Action, EKeys::Six);
		}
		if (EquipSlot7Action)
		{
			ExtraQuickSlotsMappingContext->MapKey(EquipSlot7Action, EKeys::Seven);
		}
		if (EquipSlot8Action)
		{
			ExtraQuickSlotsMappingContext->MapKey(EquipSlot8Action, EKeys::Eight);
		}
		if (EquipSlot9Action)
		{
			ExtraQuickSlotsMappingContext->MapKey(EquipSlot9Action, EKeys::Nine);
		}
	}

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
	if (const ULocalPlayer* LocalPlayer = GetLocalPlayer())
	{
		if (UEnhancedInputLocalPlayerSubsystem* InputSubsystem =
		        ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(LocalPlayer))
		{
			if (DefaultMappingContext && !InputSubsystem->HasMappingContext(DefaultMappingContext))
			{
				InputSubsystem->AddMappingContext(DefaultMappingContext, /*Priority=*/0);
			}
			if (CombatMappingContext && !InputSubsystem->HasMappingContext(CombatMappingContext))
			{
				InputSubsystem->AddMappingContext(CombatMappingContext, /*Priority=*/1);
			}
			if (PauseMappingContext && !InputSubsystem->HasMappingContext(PauseMappingContext))
			{
				InputSubsystem->AddMappingContext(PauseMappingContext, /*Priority=*/5);
			}
			if (ExtraQuickSlotsMappingContext && !InputSubsystem->HasMappingContext(ExtraQuickSlotsMappingContext))
			{
				InputSubsystem->AddMappingContext(ExtraQuickSlotsMappingContext, /*Priority=*/2);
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
		if (PrimaryAttackAction)
		{
			EnhancedInput->BindAction(PrimaryAttackAction, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnPrimaryAttackStarted);
			EnhancedInput->BindAction(PrimaryAttackAction, ETriggerEvent::Completed, this,
			                          &ATributePlayerController::OnPrimaryAttackCompleted);
		}
		if (HeavyAttackAction)
		{
			EnhancedInput->BindAction(HeavyAttackAction, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnHeavyAttackStarted);
		}
		if (ParryAction)
		{
			EnhancedInput->BindAction(ParryAction, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnParryStarted);
		}
		if (ThrowWeaponAction)
		{
			EnhancedInput->BindAction(ThrowWeaponAction, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnThrowWeaponStarted);
		}
		if (DodgeAction)
		{
			EnhancedInput->BindAction(DodgeAction, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnDodgeStarted);
		}
		if (EquipInteractAction)
		{
			EnhancedInput->BindAction(EquipInteractAction, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnEquipInteractStarted);
		}
		if (WeaponCycleAction)
		{
			EnhancedInput->BindAction(WeaponCycleAction, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnWeaponCycleStarted);
		}
		if (EquipSlot0Action)
		{
			EnhancedInput->BindAction(EquipSlot0Action, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnEquipSlot0Started);
		}
		if (EquipSlot1Action)
		{
			EnhancedInput->BindAction(EquipSlot1Action, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnEquipSlot1Started);
		}
		if (EquipSlot2Action)
		{
			EnhancedInput->BindAction(EquipSlot2Action, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnEquipSlot2Started);
		}
		if (EquipSlot3Action)
		{
			EnhancedInput->BindAction(EquipSlot3Action, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnEquipSlot3Started);
		}
		if (EquipSlot4Action)
		{
			EnhancedInput->BindAction(EquipSlot4Action, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnEquipSlot4Started);
		}
		if (EquipSlot5Action)
		{
			EnhancedInput->BindAction(EquipSlot5Action, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnEquipSlot5Started);
		}
		if (EquipSlot6Action)
		{
			EnhancedInput->BindAction(EquipSlot6Action, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnEquipSlot6Started);
		}
		if (EquipSlot7Action)
		{
			EnhancedInput->BindAction(EquipSlot7Action, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnEquipSlot7Started);
		}
		if (EquipSlot8Action)
		{
			EnhancedInput->BindAction(EquipSlot8Action, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnEquipSlot8Started);
		}
		if (EquipSlot9Action)
		{
			EnhancedInput->BindAction(EquipSlot9Action, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnEquipSlot9Started);
		}
		if (FieldCraftRadialAction)
		{
			EnhancedInput->BindAction(FieldCraftRadialAction, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnFieldCraftRadialStarted);
		}
		if (DropItemAction)
		{
			EnhancedInput->BindAction(DropItemAction, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnDropItemStarted);
		}
		if (TruceToggleAction)
		{
			EnhancedInput->BindAction(TruceToggleAction, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnTruceToggleStarted);
		}
		if (ToggleMinimapAction)
		{
			EnhancedInput->BindAction(ToggleMinimapAction, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnToggleMinimapStarted);
		}
		if (PauseMenuAction)
		{
			EnhancedInput->BindAction(PauseMenuAction, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnPauseMenuStarted);
		}
		if (SkipCountdownAction)
		{
			EnhancedInput->BindAction(SkipCountdownAction, ETriggerEvent::Started, this,
			                          &ATributePlayerController::OnSkipCountdownStarted);
		}
	}
}

void ATributePlayerController::SetOverlayCursorMode(bool bShowCursorForUI)
{
	bOverlayCursorActive = bShowCursorForUI;
	if (!IsLocalController() || IsRunningCommandlet() || FApp::IsUnattended())
	{
		return;
	}

	// Always reset UE's stack-counted ignore counters first so repeated SetOverlayCursorMode(true) calls
	// never leave IgnoreLookInput/IgnoreMoveInput > 0 after returning to gameplay.
	ResetIgnoreInputFlags();

	if (bShowCursorForUI)
	{
		if (FSlateApplication::IsInitialized())
		{
			FSlateApplication::Get().ReleaseAllPointerCapture();
		}
		FInputModeGameAndUI InputMode;
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		InputMode.SetHideCursorDuringCapture(false);
		if (HUDWidget)
		{
			InputMode.SetWidgetToFocus(HUDWidget->TakeWidget());
		}
		SetInputMode(InputMode);
		bShowMouseCursor = true;
		bEnableClickEvents = true;
		bEnableMouseOverEvents = true;
		SetIgnoreLookInput(true);
		SetIgnoreMoveInput(true);
	}
	else
	{
		FInputModeGameOnly GameInputMode;
		SetInputMode(GameInputMode);
		bShowMouseCursor = false;
		bEnableClickEvents = false;
		bEnableMouseOverEvents = false;
		if (FSlateApplication::IsInitialized())
		{
			FSlateApplication::Get().SetAllUserFocusToGameViewport();
		}
	}
}

void ATributePlayerController::SetPauseMenuOpen(bool bInOpen)
{
	const bool bChanged = (bIsPauseMenuOpen != bInOpen);
	bIsPauseMenuOpen = bInOpen;

	if (HUDWidget)
	{
		HUDWidget->SetPauseMenuOpen(bIsPauseMenuOpen);
	}

	if (bChanged || !bInOpen)
	{
		SetPause(bIsPauseMenuOpen);
	}

	if (bChanged)
	{
		SetOverlayCursorMode(bIsPauseMenuOpen);
	}
}

void ATributePlayerController::TogglePauseMenu()
{
	const UWorld* World = GetWorld();
	const ACornucopiaGameState* GS = World ? World->GetGameState<ACornucopiaGameState>() : nullptr;
	const ATributeCharacter* Tribute = GetControlledTribute();
	if (!GS || GS->GetMatchPhase() == EMatchPhase::MainMenu || GS->GetMatchPhase() == EMatchPhase::MatchEnded ||
	    GS->IsPlayerEliminated() || (Tribute && Tribute->IsDead()))
	{
		return;
	}
	SetPauseMenuOpen(!bIsPauseMenuOpen);
}

void ATributePlayerController::OnPauseMenuStarted(const FInputActionValue& /*Value*/)
{
	if (HUDWidget && HUDWidget->IsCraftRadialOpen())
	{
		HUDWidget->SetCraftRadialOpen(false);
		return;
	}
	TogglePauseMenu();
}

void ATributePlayerController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateMainMenuCornucopiaCamera(DeltaSeconds);

	// Keep cursor unlocked whenever Main Menu, Pause Menu, Victory, or Elimination overlay is active.
	if (IsLocalController() && !IsRunningCommandlet() && !FApp::IsUnattended())
	{
		const UWorld* World = GetWorld();
		const ACornucopiaGameState* GS = World ? World->GetGameState<ACornucopiaGameState>() : nullptr;
		const ATributeCharacter* Tribute = GetControlledTribute();
		const bool bShouldUnlockCursor =
		    bIsPauseMenuOpen ||
		    (GS && (GS->GetMatchPhase() == EMatchPhase::MainMenu || GS->GetMatchPhase() == EMatchPhase::MatchEnded ||
		            GS->IsPlayerEliminated())) ||
		    (Tribute && Tribute->IsDead());
		if (bShouldUnlockCursor && !bOverlayCursorActive)
		{
			SetOverlayCursorMode(true);
		}
	}

#if !UE_BUILD_SHIPPING
	// When the diegetic HUD is mounted, keep legacy AddOnScreenDebugMessage lines off unless explicitly toggled
	if (GEngine && IsLocalController() && (bShowLegacyDebugText || !HUDWidget))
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
				        TEXT(
				            "[CORNUCOPIA] T+%.1f s | Gait: %s | Speed: %.0f cm/s | Loco: %s | Stamina: %.0f | Cam: %s"),
				        GS->GetMatchClockSeconds(), GaitToString(Tribute->GetCurrentGait()), Speed2D,
				        Tribute->IsStrafeOriented() ? TEXT("Strafe-Lock") : TEXT("Orient-Move"),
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
			GEngine->AddOnScreenDebugMessage(
			    4103, 0.0f, FColor::Cyan,
			    FString::Printf(
			        TEXT("[COMBAT] %s | Keys: LMB/RMB/R(Heavy)/Q(Parry)/G(Throw)/X(Dodge)/E(Equip)/0(Unarmed)/1-5"),
			        *Tribute->FormatCombatSummary()));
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
	const FVector2D RawLook = Value.Get<FVector2D>();
	const float PitchSign = bInvertLookY ? -1.0f : 1.0f;
	const FVector2D ScaledLook(RawLook.X * LookSensitivityYaw, RawLook.Y * LookSensitivityPitch * PitchSign);

	// When non-pausing radial craft wheel is open, steer radial selection without pausing movement
	if (HUDWidget && HUDWidget->IsCraftRadialOpen())
	{
		if (UFieldCraftRadialWidget* Radial = HUDWidget->GetCraftRadialWidget())
		{
			Radial->UpdateSelectionFromLookDelta(ScaledLook);
		}
		return;
	}

	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleLookInput(ScaledLook);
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
	if (HUDWidget && HUDWidget->IsCraftRadialOpen())
	{
		HUDWidget->SetCraftRadialOpen(false);
		return;
	}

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

void ATributePlayerController::OnPrimaryAttackStarted(const FInputActionValue& /*Value*/)
{
	if (HUDWidget && HUDWidget->IsCraftRadialOpen())
	{
		if (UFieldCraftRadialWidget* Radial = HUDWidget->GetCraftRadialWidget())
		{
			Radial->ConfirmSelectedRecipe();
		}
		return;
	}

	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandlePrimaryAttackPressed();
	}
}

void ATributePlayerController::OnPrimaryAttackCompleted(const FInputActionValue& /*Value*/)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandlePrimaryAttackReleased();
	}
}

void ATributePlayerController::OnHeavyAttackStarted(const FInputActionValue& /*Value*/)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleHeavyAttackPressed();
	}
}

void ATributePlayerController::OnParryStarted(const FInputActionValue& /*Value*/)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleParryPressed();
	}
}

void ATributePlayerController::OnThrowWeaponStarted(const FInputActionValue& /*Value*/)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleThrowWeaponPressed();
	}
}

void ATributePlayerController::OnDodgeStarted(const FInputActionValue& /*Value*/)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleDodgePressed();
	}
}

void ATributePlayerController::OnEquipInteractStarted(const FInputActionValue& /*Value*/)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleEquipOrInteractPressed();
	}
}

void ATributePlayerController::OnWeaponCycleStarted(const FInputActionValue& /*Value*/)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleCycleWeaponPressed(1);
	}
}

void ATributePlayerController::OnEquipSlot0Started(const FInputActionValue& /*Value*/)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->UnequipWeapon();
	}
}

void ATributePlayerController::OnEquipSlot1Started(const FInputActionValue& /*Value*/)
{
	if (HUDWidget && HUDWidget->IsCraftRadialOpen())
	{
		if (UFieldCraftRadialWidget* Radial = HUDWidget->GetCraftRadialWidget())
		{
			Radial->SelectAndCraftIndex(0);
		}
		return;
	}
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleQuickSlotPressed(0);
	}
}

void ATributePlayerController::OnEquipSlot2Started(const FInputActionValue& /*Value*/)
{
	if (HUDWidget && HUDWidget->IsCraftRadialOpen())
	{
		if (UFieldCraftRadialWidget* Radial = HUDWidget->GetCraftRadialWidget())
		{
			Radial->SelectAndCraftIndex(1);
		}
		return;
	}
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleQuickSlotPressed(1);
	}
}

void ATributePlayerController::OnEquipSlot3Started(const FInputActionValue& /*Value*/)
{
	if (HUDWidget && HUDWidget->IsCraftRadialOpen())
	{
		if (UFieldCraftRadialWidget* Radial = HUDWidget->GetCraftRadialWidget())
		{
			Radial->SelectAndCraftIndex(2);
		}
		return;
	}
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleQuickSlotPressed(2);
	}
}

void ATributePlayerController::OnEquipSlot4Started(const FInputActionValue& /*Value*/)
{
	if (HUDWidget && HUDWidget->IsCraftRadialOpen())
	{
		if (UFieldCraftRadialWidget* Radial = HUDWidget->GetCraftRadialWidget())
		{
			Radial->SelectAndCraftIndex(3);
		}
		return;
	}
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleQuickSlotPressed(3);
	}
}

void ATributePlayerController::OnEquipSlot5Started(const FInputActionValue& /*Value*/)
{
	if (HUDWidget && HUDWidget->IsCraftRadialOpen())
	{
		if (UFieldCraftRadialWidget* Radial = HUDWidget->GetCraftRadialWidget())
		{
			Radial->SelectAndCraftIndex(4);
		}
		return;
	}
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleQuickSlotPressed(4);
	}
}

void ATributePlayerController::OnEquipSlot6Started(const FInputActionValue& /*Value*/)
{
	if (HUDWidget && HUDWidget->IsCraftRadialOpen())
	{
		if (UFieldCraftRadialWidget* Radial = HUDWidget->GetCraftRadialWidget())
		{
			Radial->SelectAndCraftIndex(5);
		}
		return;
	}
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleQuickSlotPressed(5);
	}
}

void ATributePlayerController::OnEquipSlot7Started(const FInputActionValue& /*Value*/)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleQuickSlotPressed(6);
	}
}

void ATributePlayerController::OnEquipSlot8Started(const FInputActionValue& /*Value*/)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleQuickSlotPressed(7);
	}
}

void ATributePlayerController::OnEquipSlot9Started(const FInputActionValue& /*Value*/)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleQuickSlotPressed(8);
	}
}

void ATributePlayerController::OnFieldCraftRadialStarted(const FInputActionValue& /*Value*/)
{
	const ATributeCharacter* Tribute = GetControlledTribute();
	if (!Tribute || Tribute->IsDead() || Tribute->IsPodiumLocked())
	{
		return;
	}
	EnsureHUDCreated();
	if (HUDWidget)
	{
		HUDWidget->ToggleCraftRadial();
	}
}

void ATributePlayerController::OnDropItemStarted(const FInputActionValue& /*Value*/)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleDropItemPressed();
	}
}

void ATributePlayerController::OnTruceToggleStarted(const FInputActionValue& /*Value*/)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		Tribute->HandleTruceTogglePressed();
	}
}

void ATributePlayerController::OnToggleMinimapStarted(const FInputActionValue& /*Value*/)
{
	EnsureHUDCreated();
	if (HUDWidget)
	{
		HUDWidget->ToggleMinimap();
	}
}

bool ATributePlayerController::RequestSkipPodiumCountdownToTenSeconds()
{
	if (bIsPauseMenuOpen)
	{
		return false;
	}
	if (UWorld* World = GetWorld())
	{
		if (ACornucopiaGameMode* GM = World->GetAuthGameMode<ACornucopiaGameMode>())
		{
			return GM->TrySkipPodiumCountdownToTenSeconds(this);
		}
	}
	return false;
}

void ATributePlayerController::OnSkipCountdownStarted(const FInputActionValue& /*Value*/)
{
	RequestSkipPodiumCountdownToTenSeconds();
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

ATributeCharacter* ATributePlayerController::FindNearestTrainingDummy() const
{
	const UWorld* World = GetWorld();
	const ATributeCharacter* PlayerTribute = GetControlledTribute();
	if (!World || !PlayerTribute)
	{
		return nullptr;
	}

	ATributeCharacter* BestDummy = nullptr;
	double BestDistSq = TNumericLimits<double>::Max();
	const FVector PlayerLoc = PlayerTribute->GetActorLocation();

	for (TActorIterator<ATributeCharacter> It(World); It; ++It)
	{
		ATributeCharacter* Candidate = *It;
		if (IsValid(Candidate) && Candidate != PlayerTribute && Candidate->IsTrainingDummy() && !Candidate->IsDead())
		{
			const double DistSq = FVector::DistSquared(PlayerLoc, Candidate->GetActorLocation());
			if (DistSq < BestDistSq)
			{
				BestDistSq = DistSq;
				BestDummy = Candidate;
			}
		}
	}

	return BestDummy;
}

void ATributePlayerController::CornucopiaEquipWeapon(const FString& ItemID)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		const bool bOk = Tribute->EquipWeaponById(FName(*ItemID), /*bGrantStarterAmmo=*/true);
		const FString Summary = Tribute->FormatCombatSummary();
		UE_LOG(LogCornucopia, Log, TEXT("CornucopiaEquipWeapon(%s) [%s] -> %s"), *ItemID,
		       bOk ? TEXT("OK") : TEXT("INVALID_ITEM"), *Summary);
#if !UE_BUILD_SHIPPING
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(4109, 6.0f, bOk ? FColor::Green : FColor::Red,
			                                 FString::Printf(TEXT("CornucopiaEquipWeapon(%s): %s"), *ItemID, *Summary));
		}
#endif
	}
}

void ATributePlayerController::CornucopiaSpawnDummy(float DistanceCm, const FString& WeaponID)
{
	UWorld* World = GetWorld();
	ATributeCharacter* PlayerTribute = GetControlledTribute();
	if (!World || !PlayerTribute)
	{
		return;
	}

	const float ClampedDist = FMath::Clamp(DistanceCm, 140.0f, 3500.0f);
	const FVector Forward2D = PlayerTribute->GetActorForwardVector().GetSafeNormal2D();
	const FVector RawXY = PlayerTribute->GetActorLocation() + Forward2D * ClampedDist;

	float GroundZ =
	    static_cast<float>(PlayerTribute->GetActorLocation().Z) - ATributeCharacter::DefaultCapsuleHalfHeightCm;
	FHitResult GroundHit;
	FCollisionQueryParams GroundParams(SCENE_QUERY_STAT(CornucopiaDummySpawn), false, PlayerTribute);
	if (World->LineTraceSingleByChannel(GroundHit, FVector(RawXY.X, RawXY.Y, RawXY.Z + 1200.0f),
	                                    FVector(RawXY.X, RawXY.Y, RawXY.Z - 2000.0f), ECC_WorldStatic, GroundParams))
	{
		GroundZ = static_cast<float>(GroundHit.ImpactPoint.Z);
	}
	else if (const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
	{
		GroundZ = ArenaGen->SampleHeightAtWorldXY(static_cast<float>(RawXY.X), static_cast<float>(RawXY.Y));
	}

	const FVector SpawnLoc(RawXY.X, RawXY.Y, GroundZ + ATributeCharacter::DefaultCapsuleHalfHeightCm + 2.0f);
	const FRotator FacingPlayer = (PlayerTribute->GetActorLocation() - SpawnLoc).GetSafeNormal2D().Rotation();
	const FTransform SpawnXform(FacingPlayer, SpawnLoc);

	UClass* SpawnClass = PlayerTribute->GetClass();
	ATributeCharacter* Dummy = World->SpawnActorDeferred<ATributeCharacter>(
	    SpawnClass, SpawnXform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
	if (!Dummy)
	{
		return;
	}

	Dummy->SetIsTrainingDummy(true);
	Dummy->FinishSpawning(SpawnXform);
	Dummy->ReleaseFromPodium();
	if (!WeaponID.IsEmpty())
	{
		Dummy->EquipWeaponById(FName(*WeaponID), /*bGrantStarterAmmo=*/true);
	}

	const int32 AssignedDummyId = NextDummyTributeId++;
	const FString Msg = FString::Printf(
	    TEXT("Spawned Training Dummy #%d at %.0f cm (%s) | HP=100 Poise=100 | Console: CornucopiaDummyAttack 0|1, "
	         "CornucopiaDummyParry"),
	    AssignedDummyId, ClampedDist, *Dummy->GetEquippedWeaponId().ToString());
	UE_LOG(LogCornucopia, Log, TEXT("CornucopiaSpawnDummy: %s"), *Msg);
#if !UE_BUILD_SHIPPING
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(4110, 7.0f, FColor::Green, Msg);
	}
#endif
}

void ATributePlayerController::CornucopiaDummyAttack(int32 bHeavy)
{
	ATributeCharacter* PlayerTribute = GetControlledTribute();
	ATributeCharacter* Dummy = FindNearestTrainingDummy();
	if (!PlayerTribute || !Dummy)
	{
		UE_LOG(LogCornucopia, Warning,
		       TEXT("CornucopiaDummyAttack: no alive training dummy found (run CornucopiaSpawnDummy)."));
		return;
	}

	const FRotator LookAtPlayer =
	    (PlayerTribute->GetActorLocation() - Dummy->GetActorLocation()).GetSafeNormal2D().Rotation();
	Dummy->SetActorRotation(LookAtPlayer);
	const bool bStarted = Dummy->RequestMeleeAttack(bHeavy != 0);
	const FString Msg = FString::Printf(
	    TEXT("Dummy %s executing %s melee attack (%s) — press Q or RMB to test 180 ms Parry!"), *Dummy->GetName(),
	    (bHeavy != 0) ? TEXT("HEAVY") : TEXT("LIGHT"), bStarted ? TEXT("STARTED") : TEXT("BLOCKED"));
	UE_LOG(LogCornucopia, Log, TEXT("CornucopiaDummyAttack: %s"), *Msg);
#if !UE_BUILD_SHIPPING
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(4111, 4.0f, FColor::Orange, Msg);
	}
#endif
}

void ATributePlayerController::CornucopiaDummyParry()
{
	ATributeCharacter* Dummy = FindNearestTrainingDummy();
	if (!Dummy)
	{
		UE_LOG(LogCornucopia, Warning,
		       TEXT("CornucopiaDummyParry: no alive training dummy found (run CornucopiaSpawnDummy)."));
		return;
	}

	const bool bStarted = Dummy->RequestBlockParry(/*bTapParryOnly=*/true);
	const FString Msg = FString::Printf(TEXT("Dummy %s opened 180 ms State.ParryWindow (%s)"), *Dummy->GetName(),
	                                    bStarted ? TEXT("ACTIVE") : TEXT("COOLDOWN/BLOCKED"));
	UE_LOG(LogCornucopia, Log, TEXT("CornucopiaDummyParry: %s"), *Msg);
#if !UE_BUILD_SHIPPING
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(4112, 4.0f, FColor::Yellow, Msg);
	}
#endif
}

void ATributePlayerController::CornucopiaLogCombat()
{
	const ATributeCharacter* Tribute = GetControlledTribute();
	if (!Tribute)
	{
		return;
	}

	FString DummyInfo = TEXT("NearestDummy=None");
	if (const ATributeCharacter* Dummy = FindNearestTrainingDummy())
	{
		const UTributeAbilitySystemComponent* DummyASC = Dummy->GetTributeAbilitySystemComponent();
		DummyInfo =
		    FString::Printf(TEXT("NearestDummy=%s (%.0f cm) | %s | %s"), *Dummy->GetName(),
		                    FVector::Dist(Tribute->GetActorLocation(), Dummy->GetActorLocation()),
		                    *Dummy->FormatCombatSummary(), DummyASC ? *DummyASC->FormatVitalsSummary() : TEXT("NoASC"));
	}

	const FString FullMsg = FString::Printf(TEXT("Player: %s || %s"), *Tribute->FormatCombatSummary(), *DummyInfo);
	UE_LOG(LogCornucopia, Log, TEXT("CornucopiaLogCombat: %s"), *FullMsg);
#if !UE_BUILD_SHIPPING
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(4113, 8.0f, FColor::Cyan, FullMsg);
	}
#endif
}

void ATributePlayerController::CornucopiaGiveItem(const FString& ItemID, int32 Quantity)
{
	ATributeCharacter* Tribute = GetControlledTribute();
	UInventoryComponent* Inv = Tribute ? Tribute->GetInventoryComponent() : nullptr;
	if (!Tribute || !Inv)
	{
		return;
	}

	int32 AddedQty = 0;
	const bool bOk = Inv->AddItem(FName(*ItemID), FMath::Max(1, Quantity), AddedQty, /*bAutoAssignQuickSlot=*/true,
	                              /*bAutoEquipIfUnarmed=*/true, /*bIgnoreWeightLimit=*/false);
	const FString Summary = Inv->FormatInventorySummary();
	UE_LOG(LogCornucopia, Log, TEXT("CornucopiaGiveItem(%s x%d) [%s added=%d] -> %s"), *ItemID, Quantity,
	       bOk ? TEXT("OK") : TEXT("BLOCKED"), AddedQty, *Summary);
	Tribute->SetLastCombatEventSummary(bOk ? FString::Printf(TEXT("GRANTED %s x%d"), *ItemID, AddedQty)
	                                       : FString::Printf(TEXT("FAILED TO ADD %s (STACK/WEIGHT FULL)"), *ItemID));
}

void ATributePlayerController::CornucopiaGiveCraftKit()
{
	ATributeCharacter* Tribute = GetControlledTribute();
	UInventoryComponent* Inv = Tribute ? Tribute->GetInventoryComponent() : nullptr;
	if (!Tribute || !Inv)
	{
		return;
	}

	struct FKitEntry
	{
		const TCHAR* Id;
		int32 Qty;
	};
	const FKitEntry Kit[] = {
	    {TEXT("MAT_ClothScrap"), 4},     {TEXT("MAT_MedicinalHerb"), 4}, {TEXT("CONS_WaterUntreated"), 2},
	    {TEXT("MAT_HardwoodBranch"), 4}, {TEXT("MAT_Cordage"), 4},       {TEXT("MAT_FlintShard"), 4},
	};
	for (const FKitEntry& E : Kit)
	{
		int32 Added = 0;
		Inv->AddItem(FName(E.Id), E.Qty, Added, /*bAutoAssignQuickSlot=*/true, /*bAutoEquipIfUnarmed=*/false,
		             /*bIgnoreWeightLimit=*/true);
	}

	Tribute->SetLastCombatEventSummary(TEXT("CRAFT KIT STOCKED — PRESS [F] FOR NON-PAUSING RADIAL FIELD CRAFTING"));
	UE_LOG(LogCornucopia, Log, TEXT("CornucopiaGiveCraftKit -> %s"), *Inv->FormatInventorySummary());
}

void ATributePlayerController::CornucopiaDropItem(const FString& ItemID)
{
	ATributeCharacter* Tribute = GetControlledTribute();
	UInventoryComponent* Inv = Tribute ? Tribute->GetInventoryComponent() : nullptr;
	if (!Tribute || !Inv)
	{
		return;
	}

	const bool bOk = ItemID.IsEmpty() ? Inv->DropActiveItem() : Inv->DropItem(FName(*ItemID), 1);
	UE_LOG(LogCornucopia, Log, TEXT("CornucopiaDropItem(%s) [%s] -> %s"), ItemID.IsEmpty() ? TEXT("<active>") : *ItemID,
	       bOk ? TEXT("OK") : TEXT("NONE"), *Inv->FormatInventorySummary());
}

void ATributePlayerController::CornucopiaUseItem(const FString& ItemID)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		FName CanonicalId;
		FItemDataRow Row;
		bool bOk = false;
		if (UInventoryComponent::ResolveItemRow(FName(*ItemID), CanonicalId, Row) &&
		    Row.Category == FName(TEXT("Trap")))
		{
			bOk = (Tribute->DeployWireSnareTrap(CanonicalId) != nullptr);
		}
		else
		{
			bOk = Tribute->RequestConsumeItem(FName(*ItemID));
		}
		UE_LOG(LogCornucopia, Log, TEXT("CornucopiaUseItem(%s) -> %s"), *ItemID,
		       bOk ? TEXT("STARTED") : TEXT("BLOCKED/MISSING"));
	}
}

void ATributePlayerController::CornucopiaCraft(const FString& RecipeID)
{
	if (ATributeCharacter* Tribute = GetControlledTribute())
	{
		const bool bOk = Tribute->RequestFieldCraft(FName(*RecipeID));
		UE_LOG(LogCornucopia, Log, TEXT("CornucopiaCraft(%s) -> %s"), *RecipeID,
		       bOk ? TEXT("STARTED") : TEXT("BLOCKED"));
	}
}

void ATributePlayerController::CornucopiaLogInventory()
{
	if (const ATributeCharacter* Tribute = GetControlledTribute())
	{
		if (const UInventoryComponent* Inv = Tribute->GetInventoryComponent())
		{
			const FString Summary = Inv->FormatInventorySummary();
			UE_LOG(LogCornucopia, Log, TEXT("CornucopiaLogInventory: %s"), *Summary);
#if !UE_BUILD_SHIPPING
			if (GEngine)
			{
				GEngine->AddOnScreenDebugMessage(4114, 8.0f, FColor::Cyan, Summary);
			}
#endif
		}
	}
}

void ATributePlayerController::CornucopiaToggleDebugHUD()
{
	bShowLegacyDebugText = !bShowLegacyDebugText;
	UE_LOG(LogCornucopia, Log, TEXT("CornucopiaToggleDebugHUD -> LegacyDebugText=%s"),
	       bShowLegacyDebugText ? TEXT("ON") : TEXT("OFF"));
}

void ATributePlayerController::CornucopiaLogAITiers()
{
	if (UWorld* World = GetWorld())
	{
		if (UAISignificanceSubsystem* AISig = World->GetSubsystem<UAISignificanceSubsystem>())
		{
			const FString Summary = AISig->FormatTierSummary();
			UE_LOG(LogCornucopia, Log, TEXT("CornucopiaLogAITiers: %s"), *Summary);
#if !UE_BUILD_SHIPPING
			if (GEngine)
			{
				GEngine->AddOnScreenDebugMessage(4120, 10.0f, FColor::Green,
				                                 FString::Printf(TEXT("[AI TIERS] %s"), *Summary));
			}
#endif
		}
	}
}

void ATributePlayerController::CornucopiaSpawnBots(int32 Count)
{
	if (UWorld* World = GetWorld())
	{
		if (UAISignificanceSubsystem* AISig = World->GetSubsystem<UAISignificanceSubsystem>())
		{
			const int32 Spawned = AISig->SpawnBotTributes(Count, /*bDistributeAcrossArena=*/true);
			const FString Summary = AISig->FormatTierSummary();
			UE_LOG(LogCornucopia, Log, TEXT("CornucopiaSpawnBots(%d) spawned=%d -> %s"), Count, Spawned, *Summary);
#if !UE_BUILD_SHIPPING
			if (GEngine)
			{
				GEngine->AddOnScreenDebugMessage(4121, 10.0f, FColor::Cyan,
				                                 FString::Printf(TEXT("[SPAWNED %d BOTS] %s"), Spawned, *Summary));
			}
#endif
		}
	}
}

void ATributePlayerController::CornucopiaLogAI()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	int32 TotalAI = 0;
	int32 RushBots = 0;
	int32 ActiveReservations = 0;
	int32 TotalRecoveries = 0;
	int32 TotalStuckFlags = 0;

	for (TActorIterator<ATributeAIController> It(World); It; ++It)
	{
		const ATributeAIController* AICon = *It;
		if (!IsValid(AICon))
		{
			continue;
		}
		++TotalAI;
		if (AICon->WantsCornucopiaRush())
		{
			++RushBots;
		}
		if (AICon->GetReservedLootSlotIndex() != INDEX_NONE)
		{
			++ActiveReservations;
		}
		TotalRecoveries += AICon->GetTotalUnstuckRecoveries();
		TotalStuckFlags += AICon->GetStuckAgentFlagCount();
		UE_LOG(LogCornucopia, Log, TEXT("  %s"), *AICon->FormatAIDebugSummary());
	}

	int32 MaxPerItem = 0;
	for (TActorIterator<ACornucopiaGenerator> It(World); It; ++It)
	{
		if (IsValid(*It))
		{
			MaxPerItem = FMath::Max(MaxPerItem, It->GetMaxActiveReservationsAcrossAllSlots());
		}
	}

	const FString Header = FString::Printf(
	    TEXT("AIControllers=%d | Rush=%d Bolt=%d | ActiveReservations=%d (MaxPerSlot=%d/%d) | UnstuckRecoveries=%d | "
	         "StuckFlags=%d"),
	    TotalAI, RushBots, TotalAI - RushBots, ActiveReservations, MaxPerItem,
	    ACornucopiaGenerator::MaxReservationsPerItem, TotalRecoveries, TotalStuckFlags);
	UE_LOG(LogCornucopia, Log, TEXT("CornucopiaLogAI: %s"), *Header);
#if !UE_BUILD_SHIPPING
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(4122, 10.0f, FColor::Yellow, FString::Printf(TEXT("[AI] %s"), *Header));
	}
#endif
}

void ATributePlayerController::CornucopiaLogAlliances()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	UTributeTrustSubsystem* TrustSub = World->GetSubsystem<UTributeTrustSubsystem>();
	if (!TrustSub)
	{
		return;
	}

	const FString Summary = TrustSub->FormatAlliancesDebugSummary();
	UE_LOG(LogCornucopia, Log, TEXT("CornucopiaLogAlliances: %s"), *Summary);

	// Log top directed trust relationships for the local player tribute if initialized
	if (TrustSub->IsMatrixInitialized())
	{
		const ATributeCharacter* PlayerTribute = GetControlledTribute();
		const int32 PlayerId = PlayerTribute ? FMath::Max(0, PlayerTribute->GetTributeId()) : 0;
		const TArray<int32> PlayerAllies = TrustSub->GetAllyTributeIds(PlayerId);
		FString AllyListStr = PlayerAllies.IsEmpty() ? TEXT("None") : TEXT("");
		for (int32 i = 0; i < PlayerAllies.Num(); ++i)
		{
			if (i > 0)
			{
				AllyListStr += TEXT(", ");
			}
			AllyListStr +=
			    FString::Printf(TEXT("#%d(T=%.2f)"), PlayerAllies[i], TrustSub->GetTrust(PlayerAllies[i], PlayerId));
		}
		UE_LOG(LogCornucopia, Log, TEXT("  Player[%d] Pack=%d Allies=[%s]"), PlayerId,
		       TrustSub->GetPackIdForTribute(PlayerId), *AllyListStr);
	}

#if !UE_BUILD_SHIPPING
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(4123, 10.0f, FColor::Green, FString::Printf(TEXT("[TRUST] %s"), *Summary));
	}
#endif
}

void ATributePlayerController::CornucopiaForceAliveCount(int32 NewAliveCount)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>();
	if (!GS)
	{
		return;
	}

	GS->DebugSetAliveTributeCount(NewAliveCount);
	FString TrustSummary = TEXT("TrustSubsystem=None");
	if (UTributeTrustSubsystem* TrustSub = World->GetSubsystem<UTributeTrustSubsystem>())
	{
		if (TrustSub->IsMatrixInitialized())
		{
			TrustSub->ForceStepTrustSimulation(UTributeTrustSubsystem::TrustSimStepSeconds);
		}
		TrustSummary = TrustSub->FormatAlliancesDebugSummary();
	}

	const FString Msg =
	    FString::Printf(TEXT("Forced AliveTributeCount=%d -> %s"), GS->GetAliveTributeCount(), *TrustSummary);
	UE_LOG(LogCornucopia, Warning, TEXT("CornucopiaForceAliveCount: %s"), *Msg);
#if !UE_BUILD_SHIPPING
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(4124, 10.0f, FColor::Orange, Msg);
	}
#endif
}

void ATributePlayerController::CornucopiaForceZonePhase(int32 PhaseIndex)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	AArenaHazardZoneActor* Zone = AArenaHazardZoneActor::FindActiveHazardZone(World);
	if (!IsValid(Zone))
	{
		UE_LOG(LogCornucopia, Warning, TEXT("CornucopiaForceZonePhase: No AArenaHazardZoneActor in world."));
		return;
	}

	const bool bOk = Zone->ForceZonePhase(PhaseIndex);
	const FString Msg =
	    bOk ? Zone->FormatZoneSummary() : FString::Printf(TEXT("Invalid PhaseIndex=%d (expected 0..5)"), PhaseIndex);
	UE_LOG(LogCornucopia, Warning, TEXT("CornucopiaForceZonePhase: %s"), *Msg);
#if !UE_BUILD_SHIPPING
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(4125, 10.0f, bOk ? FColor::Cyan : FColor::Red, Msg);
	}
#endif
}

void ATributePlayerController::CornucopiaTriggerGamemaker(const FString& EventID)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	UGamemakerDirectorSubsystem* GMDirector = World->GetSubsystem<UGamemakerDirectorSubsystem>();
	if (!GMDirector)
	{
		return;
	}

	// Default PIE trigger location: 20 m ahead of player (so the player can immediately see & test the event in PIE!)
	bool bHasExplicit = false;
	FVector TargetLoc = FVector::ZeroVector;
	if (const ATributeCharacter* Tribute = GetControlledTribute())
	{
		const FRotator YawRot(0.0f, GetControlRotation().Yaw, 0.0f);
		TargetLoc = Tribute->GetActorLocation() + YawRot.Vector() * 2000.0f;
		bHasExplicit = true;
	}

	const FString LowerId = EventID.ToLower();
	if (LowerId.Contains(TEXT("mutt")) || LowerId.Contains(TEXT("dog")) || LowerId.Contains(TEXT("sponsor")) ||
	    LowerId.Contains(TEXT("drop")))
	{
		const bool bQueued = GMDirector->ScheduleEventWithCountdown(
		    FName(*EventID), UGamemakerDirectorSubsystem::EventCountdownLeadSeconds, bHasExplicit, TargetLoc,
		    TEXT("ConsoleOverride"));
		UE_LOG(LogCornucopia, Warning, TEXT("CornucopiaTriggerGamemaker: Scheduled '%s' with %.1f s countdown (%s)"),
		       *EventID, UGamemakerDirectorSubsystem::EventCountdownLeadSeconds, bQueued ? TEXT("OK") : TEXT("FAILED"));
		return;
	}

	const FGamemakerDispatchResult Res =
	    GMDirector->ForceTriggerEvent(FName(*EventID), bHasExplicit, TargetLoc, TEXT("ConsoleOverride"));
	const FString Msg = Res.bTriggered ? FString::Printf(TEXT("Triggered %s (%s) at %s | Spawned=%d"),
	                                                     *Res.EventRowName.ToString(), *Res.EventType.ToString(),
	                                                     *Res.TargetLocation.ToCompactString(), Res.SpawnedActors.Num())
	                                   : FString::Printf(TEXT("Failed to trigger Gamemaker event '%s'"), *EventID);
	UE_LOG(LogCornucopia, Warning, TEXT("CornucopiaTriggerGamemaker: %s"), *Msg);
#if !UE_BUILD_SHIPPING
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(4126, 10.0f, Res.bTriggered ? FColor::Orange : FColor::Red, Msg);
	}
#endif
}

void ATributePlayerController::CornucopiaLogGamemaker()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	UGamemakerDirectorSubsystem* GMDirector = World->GetSubsystem<UGamemakerDirectorSubsystem>();
	if (!GMDirector)
	{
		return;
	}

	const FString Summary = GMDirector->FormatDirectorSummary();
	UE_LOG(LogCornucopia, Log, TEXT("CornucopiaLogGamemaker: %s"), *Summary);
#if !UE_BUILD_SHIPPING
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(4127, 10.0f, FColor::Yellow, Summary);
	}
#endif
}

UInputAction* ATributePlayerController::ResolveRebindableAction(FName ActionId, UInputMappingContext*& OutContext) const
{
	OutContext = nullptr;
	if (ActionId == FName(TEXT("Jump")))
	{
		OutContext = DefaultMappingContext;
		return JumpAction;
	}
	if (ActionId == FName(TEXT("Sprint")))
	{
		OutContext = DefaultMappingContext;
		return SprintAction;
	}
	if (ActionId == FName(TEXT("CrouchSlide")))
	{
		OutContext = DefaultMappingContext;
		return CrouchSlideAction;
	}
	if (ActionId == FName(TEXT("WalkToggle")))
	{
		OutContext = DefaultMappingContext;
		return WalkToggleAction;
	}
	if (ActionId == FName(TEXT("CameraStance")))
	{
		OutContext = DefaultMappingContext;
		return CameraStanceAction;
	}
	if (ActionId == FName(TEXT("EquipInteract")))
	{
		OutContext = CombatMappingContext;
		return EquipInteractAction;
	}
	if (ActionId == FName(TEXT("Parry")))
	{
		OutContext = CombatMappingContext;
		return ParryAction;
	}
	if (ActionId == FName(TEXT("HeavyAttack")))
	{
		OutContext = CombatMappingContext;
		return HeavyAttackAction;
	}
	if (ActionId == FName(TEXT("ThrowWeapon")))
	{
		OutContext = CombatMappingContext;
		return ThrowWeaponAction;
	}
	if (ActionId == FName(TEXT("Dodge")))
	{
		OutContext = CombatMappingContext;
		return DodgeAction;
	}
	if (ActionId == FName(TEXT("FieldCraft")))
	{
		OutContext = CombatMappingContext;
		return FieldCraftRadialAction;
	}
	if (ActionId == FName(TEXT("DropItem")))
	{
		OutContext = CombatMappingContext;
		return DropItemAction;
	}
	if (ActionId == FName(TEXT("TruceToggle")))
	{
		OutContext = CombatMappingContext;
		return TruceToggleAction;
	}
	if (ActionId == FName(TEXT("ToggleMinimap")))
	{
		OutContext = CombatMappingContext;
		return ToggleMinimapAction;
	}
	if (ActionId == FName(TEXT("SkipCountdown")))
	{
		OutContext = CombatMappingContext;
		return SkipCountdownAction;
	}
	return nullptr;
}

void ATributePlayerController::ApplyUserSettingsFromGameInstance()
{
	UWorld* World = GetWorld();
	UCornucopiaGameInstance* GI = World ? Cast<UCornucopiaGameInstance>(World->GetGameInstance()) : nullptr;
	if (!GI)
	{
		return;
	}

	FCornucopiaUserSettings& Settings = GI->GetMutableUserSettings();
	const float ClampedSens = FMath::Clamp(Settings.MouseSensitivity, 0.25f, 3.0f);
	LookSensitivityYaw = ClampedSens;
	LookSensitivityPitch = ClampedSens;
	bInvertLookY = !Settings.bInvertMouseY;

	if (HUDWidget)
	{
		HUDWidget->SetMinimapVisible(Settings.bShowMinimap);
	}

	if (FAudioDeviceHandle AudioDevice = World->GetAudioDevice())
	{
		AudioDevice->SetTransientPrimaryVolume(FMath::Clamp(Settings.MasterVolume, 0.0f, 1.0f));
	}

	EnsureInputAssetsInitialized();
	for (const TPair<FName, FKey>& Pair : Settings.KeyBindings)
	{
		if (!Pair.Value.IsValid())
		{
			continue;
		}
		UInputMappingContext* Ctx = nullptr;
		if (UInputAction* Action = ResolveRebindableAction(Pair.Key, Ctx))
		{
			if (Ctx)
			{
				Ctx->UnmapAllKeysFromAction(Action);
				Ctx->MapKey(Action, Pair.Value);
			}
		}
	}

	if (const ULocalPlayer* LP = GetLocalPlayer())
	{
		if (UEnhancedInputLocalPlayerSubsystem* InputSub =
		        ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(LP))
		{
			InputSub->RequestRebuildControlMappings();
		}
	}
}

void ATributePlayerController::RebindActionKey(FName ActionId, FKey NewKey)
{
	if (ActionId.IsNone() || !NewKey.IsValid())
	{
		return;
	}
	if (UWorld* World = GetWorld())
	{
		if (UCornucopiaGameInstance* GI = Cast<UCornucopiaGameInstance>(World->GetGameInstance()))
		{
			GI->GetMutableUserSettings().KeyBindings.Add(ActionId, NewKey);
			ApplyUserSettingsFromGameInstance();
		}
	}
}

FKey ATributePlayerController::GetBoundKeyForAction(FName ActionId) const
{
	if (const UWorld* World = GetWorld())
	{
		if (UCornucopiaGameInstance* GI = Cast<UCornucopiaGameInstance>(World->GetGameInstance()))
		{
			if (const FKey* Found = GI->GetMutableUserSettings().KeyBindings.Find(ActionId))
			{
				return *Found;
			}
		}
	}
	return EKeys::Invalid;
}

void ATributePlayerController::ResetAllKeyBindingsToDefault()
{
	if (UWorld* World = GetWorld())
	{
		if (UCornucopiaGameInstance* GI = Cast<UCornucopiaGameInstance>(World->GetGameInstance()))
		{
			GI->ResetDefaultKeyBindings();
			ApplyUserSettingsFromGameInstance();
		}
	}
}

void ATributePlayerController::UpdateMainMenuCornucopiaCamera(float DeltaSeconds)
{
	UWorld* World = GetWorld();
	if (!World || !IsLocalController() || IsRunningCommandlet() || FApp::IsUnattended())
	{
		return;
	}

	const ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>();
	const bool bInMainMenu = (GS && GS->GetMatchPhase() == EMatchPhase::MainMenu);
	if (!bInMainMenu)
	{
		if (APawn* ControlledPawn = GetPawn())
		{
			ControlledPawn->SetActorHiddenInGame(false);
		}
		if (IsValid(MainMenuCameraActor))
		{
			if (APawn* ControlledPawn = GetPawn())
			{
				SetViewTarget(ControlledPawn);
			}
			MainMenuCameraActor->Destroy();
			MainMenuCameraActor = nullptr;
		}
		return;
	}

	if (APawn* ControlledPawn = GetPawn())
	{
		ControlledPawn->SetActorHiddenInGame(true);
	}

	if (!IsValid(MainMenuCameraActor))
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		MainMenuCameraActor = World->SpawnActor<ACameraActor>(
		    ACameraActor::StaticClass(), FVector(2400.0f, 0.0f, 620.0f), FRotator(-12.0f, 180.0f, 0.0f), SpawnParams);
	}

	if (IsValid(MainMenuCameraActor))
	{
		float CenterZ = 0.0f;
		if (const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
		{
			if (!ArenaGen->GetTerrainChunks().IsEmpty())
			{
				CenterZ = ArenaGen->SampleHeightAtWorldXY(0.0f, 0.0f);
			}
		}

		MainMenuOrbitAngleDeg = FMath::Fmod(MainMenuOrbitAngleDeg + DeltaSeconds * 5.5f, 360.0f);
		const float Rad = FMath::DegreesToRadians(MainMenuOrbitAngleDeg);
		const float OrbitRadiusCm = 2550.0f;
		const FVector CamLoc(FMath::Cos(Rad) * OrbitRadiusCm, FMath::Sin(Rad) * OrbitRadiusCm, CenterZ + 620.0f);
		const FVector LookTarget(0.0f, 0.0f, CenterZ + 220.0f);
		const FRotator CamRot = (LookTarget - CamLoc).Rotation();
		MainMenuCameraActor->SetActorLocationAndRotation(CamLoc, CamRot);

		if (GetViewTarget() != MainMenuCameraActor)
		{
			SetViewTarget(MainMenuCameraActor);
		}
	}
}
