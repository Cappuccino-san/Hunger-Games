#include "Character/TributeCharacter.h"
#include "Arena/PodiumActor.h"
#include "Camera/CameraComponent.h"
#include "Character/TributeAnimInstance.h"
#include "Components/CapsuleComponent.h"
#include "Components/DecalComponent.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/CornucopiaGameMode.h"
#include "Core/CornucopiaGameState.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaModule.h"
#include "Core/CornucopiaTelemetrySubsystem.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Engine/DamageEvents.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GAS/TributeAttributeSet.h"
#include "GAS/TributeTokenComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "NavigationInvokerComponent.h"

namespace
{
constexpr int32 FallbackMat_Tunic = 0;
constexpr int32 FallbackMat_Accent = 1;
constexpr int32 FallbackMat_Head = 2;
constexpr int32 NumFallbackMaterialSlots = 3;

void AppendFallbackTri(UE::Geometry::FDynamicMesh3& Mesh, int32 V0, int32 V1, int32 V2, const FVector3d& OutwardHint,
                       const FVector4f& Color, int32 MaterialID)
{
	const FVector3d P0 = Mesh.GetVertex(V0);
	const FVector3d P1 = Mesh.GetVertex(V1);
	const FVector3d P2 = Mesh.GetVertex(V2);

	FVector3d N = (P2 - P0).Cross(P1 - P0);
	if (N.SquaredLength() <= UE_DOUBLE_SMALL_NUMBER)
	{
		return;
	}

	int32 A = V0;
	int32 B = V1;
	int32 C = V2;
	if (N.Dot(OutwardHint) < 0.0)
	{
		Swap(B, C);
		N = -N;
	}
	N.Normalize();

	const int32 Tri = Mesh.AppendTriangle(A, B, C);
	if (Tri < 0)
	{
		return;
	}

	UE::Geometry::FDynamicMeshNormalOverlay* Normals = Mesh.Attributes()->PrimaryNormals();
	UE::Geometry::FDynamicMeshUVOverlay* UVs = Mesh.Attributes()->PrimaryUV();
	UE::Geometry::FDynamicMeshColorOverlay* Colors = Mesh.Attributes()->PrimaryColors();
	UE::Geometry::FDynamicMeshMaterialAttribute* MatAttr = Mesh.Attributes()->GetMaterialID();

	const FVector3f FaceN(static_cast<float>(N.X), static_cast<float>(N.Y), static_cast<float>(N.Z));
	const int32 N0 = Normals->AppendElement(FaceN);
	const int32 N1 = Normals->AppendElement(FaceN);
	const int32 N2 = Normals->AppendElement(FaceN);
	Normals->SetTriangle(Tri, UE::Geometry::FIndex3i(N0, N1, N2));

	const int32 U0 = UVs->AppendElement(FVector2f(0.0f, 0.0f));
	const int32 U1 = UVs->AppendElement(FVector2f(1.0f, 0.0f));
	const int32 U2 = UVs->AppendElement(FVector2f(0.5f, 1.0f));
	UVs->SetTriangle(Tri, UE::Geometry::FIndex3i(U0, U1, U2));

	const int32 C0 = Colors->AppendElement(Color);
	const int32 C1 = Colors->AppendElement(Color);
	const int32 C2 = Colors->AppendElement(Color);
	Colors->SetTriangle(Tri, UE::Geometry::FIndex3i(C0, C1, C2));

	if (MatAttr)
	{
		MatAttr->SetValue(Tri, MaterialID);
	}
}

void AppendFallbackBox(UE::Geometry::FDynamicMesh3& Mesh, const FVector3d& Center, const FVector3d& HalfExtents,
                       const FVector4f& Color, int32 MaterialID)
{
	const double X0 = Center.X - HalfExtents.X;
	const double X1 = Center.X + HalfExtents.X;
	const double Y0 = Center.Y - HalfExtents.Y;
	const double Y1 = Center.Y + HalfExtents.Y;
	const double Z0 = Center.Z - HalfExtents.Z;
	const double Z1 = Center.Z + HalfExtents.Z;

	const int32 V[8] = {
	    Mesh.AppendVertex(FVector3d(X0, Y0, Z0)), Mesh.AppendVertex(FVector3d(X1, Y0, Z0)),
	    Mesh.AppendVertex(FVector3d(X1, Y1, Z0)), Mesh.AppendVertex(FVector3d(X0, Y1, Z0)),
	    Mesh.AppendVertex(FVector3d(X0, Y0, Z1)), Mesh.AppendVertex(FVector3d(X1, Y0, Z1)),
	    Mesh.AppendVertex(FVector3d(X1, Y1, Z1)), Mesh.AppendVertex(FVector3d(X0, Y1, Z1)),
	};

	auto Quad = [&](int32 A, int32 B, int32 C, int32 D, const FVector3d& Hint)
	{
		AppendFallbackTri(Mesh, A, B, C, Hint, Color, MaterialID);
		AppendFallbackTri(Mesh, A, C, D, Hint, Color, MaterialID);
	};

	Quad(V[4], V[5], V[6], V[7], FVector3d(0.0, 0.0, 1.0));
	Quad(V[0], V[3], V[2], V[1], FVector3d(0.0, 0.0, -1.0));
	Quad(V[1], V[2], V[6], V[5], FVector3d(1.0, 0.0, 0.0));
	Quad(V[0], V[4], V[7], V[3], FVector3d(-1.0, 0.0, 0.0));
	Quad(V[3], V[7], V[6], V[2], FVector3d(0.0, 1.0, 0.0));
	Quad(V[0], V[1], V[5], V[4], FVector3d(0.0, -1.0, 0.0));
}
} // namespace

ATributeCharacter::ATributeCharacter(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = true;

	// Capsule tuned to match RecastNavMesh AgentRadius=34 / AgentHeight=180 and APodiumActor::GetTributeSpawnTransform
	if (UCapsuleComponent* Capsule = GetCapsuleComponent())
	{
		Capsule->InitCapsuleSize(DefaultCapsuleRadiusCm, DefaultCapsuleHalfHeightCm);
	}

	// Strictly 3rd-Person OTS rotation policy (controller rotates camera boom; CMC turns character smoothly)
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	if (USkeletalMeshComponent* CharMesh = GetMesh())
	{
		CharMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -DefaultCapsuleHalfHeightCm));
		CharMesh->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));
		CharMesh->SetAnimInstanceClass(UTributeAnimInstance::StaticClass());
		CharMesh->bEnableUpdateRateOptimizations = true;
	}

	// §2.1 Tuned CharacterMovementComponent locomotion
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->bOrientRotationToMovement = true;
		MoveComp->bUseControllerDesiredRotation = false;
		MoveComp->RotationRate = FRotator(0.0f, 540.0f, 0.0f);
		MoveComp->MaxWalkSpeed = JogSpeedCmPerSec;
		MoveComp->MaxWalkSpeedCrouched = CrouchSpeedCmPerSec;
		MoveComp->MaxStepHeight = 40.0f;
		MoveComp->SetWalkableFloorAngle(44.0f);
		MoveComp->JumpZVelocity = 480.0f;
		MoveComp->AirControl = 0.25f;
		MoveComp->GroundFriction = 8.0f;
		MoveComp->BrakingDecelerationWalking = 1200.0f;
		MoveComp->NavAgentProps.bCanCrouch = true;
		MoveComp->SetCrouchedHalfHeight(CrouchedCapsuleHalfHeightCm);
		MoveComp->bCanWalkOffLedgesWhenCrouching = true;
	}

	// §2.1 Strictly 3rd-Person Over-The-Shoulder Camera Boom
	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->TargetArmLength = ExploreArmLengthCm;
	CameraBoom->SocketOffset = CameraSocketOffsetCm;
	CameraBoom->bUsePawnControlRotation = true;
	CameraBoom->bDoCollisionTest = true;
	CameraBoom->ProbeChannel = ECC_Camera;
	CameraBoom->ProbeSize = 12.0f;
	CameraBoom->bEnableCameraLag = true;
	CameraBoom->CameraLagSpeed = 12.0f;
	CameraBoom->CameraLagMaxDistance = 45.0f;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;
	FollowCamera->FieldOfView = ExploreFOVDeg;

	// Custom GAS AbilitySystemComponent + 9-vital TributeAttributeSet ([M2.01]) + TributeTokenComponent ([M2.02])
	AbilitySystemComponent = CreateDefaultSubobject<UTributeAbilitySystemComponent>(TEXT("AbilitySystemComponent"));
	AttributeSet = CreateDefaultSubobject<UTributeAttributeSet>(TEXT("AttributeSet"));
	TokenComponent = CreateDefaultSubobject<UTributeTokenComponent>(TEXT("TokenComponent"));

	// §1.4 Stage 5 Dynamic NavMesh Invoker (120 m generation, 180 m removal)
	NavigationInvoker = CreateDefaultSubobject<UNavigationInvokerComponent>(TEXT("NavigationInvoker"));
	NavigationInvoker->SetGenerationRadii(NavInvokerGenerationRadiusCm, NavInvokerRemovalRadiusCm);

	// Procedural fallback tribute silhouette (hidden automatically whenever a SkeletalMesh is assigned)
	FallbackBodyMesh = CreateDefaultSubobject<UDynamicMeshComponent>(TEXT("FallbackBodyMesh"));
	FallbackBodyMesh->SetupAttachment(RootComponent);
	FallbackBodyMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -DefaultCapsuleHalfHeightCm));
	FallbackBodyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FallbackBodyMesh->SetCastShadow(true);
	FallbackBodyMesh->SetVisibility(false);

	// Soft references to local GASP hydration targets (only resolved if present on disk; never break clean clones)
	PreferredGASPSkeletalMeshPath = FSoftObjectPath(
	    TEXT("/Game/External/GASP/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin.SKM_UEFN_Mannequin"));
	PreferredGASPAnimBlueprintClass = FSoftClassPath(
	    TEXT("/Game/External/GASP/Characters/UEFN_Mannequin/Animations/ABP_SandboxCharacter.ABP_SandboxCharacter_C"));
}

UAbilitySystemComponent* ATributeCharacter::GetAbilitySystemComponent() const
{
	return AbilitySystemComponent;
}

FName ATributeCharacter::GetEquippedTokenId() const
{
	return TokenComponent ? TokenComponent->GetEquippedTokenId() : NAME_None;
}

FGameplayTag ATributeCharacter::GetEquippedTokenTag() const
{
	return TokenComponent ? TokenComponent->GetEquippedTokenTag() : FGameplayTag();
}

bool ATributeCharacter::EquipTributeToken(FName TokenRowName)
{
	if (!TokenComponent)
	{
		return false;
	}

	const bool bEquipped = TokenComponent->EquipToken(TokenRowName);
	if (bEquipped && TributeId >= 0)
	{
		if (UWorld* World = GetWorld())
		{
			if (UCornucopiaTelemetrySubsystem* Telemetry = World->GetSubsystem<UCornucopiaTelemetrySubsystem>())
			{
				Telemetry->RecordEquippedToken(TributeId, TokenComponent->GetEquippedTokenId().ToString());
			}
		}
	}
	return bEquipped;
}

FWaterConsumptionResult ATributeCharacter::ConsumeUntreatedWater()
{
	if (AbilitySystemComponent)
	{
		return AbilitySystemComponent->ConsumeUntreatedWater(GetActorLocation());
	}
	return FWaterConsumptionResult{};
}

float ATributeCharacter::GetLocomotionStamina() const
{
	return AttributeSet ? AttributeSet->GetStamina() : 0.0f;
}

float ATributeCharacter::GetEncumbranceRatio() const
{
	return AttributeSet ? AttributeSet->GetEncumbranceRatio() : 0.0f;
}

void ATributeCharacter::BeginPlay()
{
	Super::BeginPlay();

	LastBloodSampleLocation = GetActorLocation();

	if (AbilitySystemComponent)
	{
		AbilitySystemComponent->InitAbilityActorInfo(this, this);
		PodiumLockedTagDelegateHandle =
		    AbilitySystemComponent
		        ->RegisterGameplayTagEvent(CornucopiaTags::State_PodiumLocked, EGameplayTagEventType::NewOrRemoved)
		        .AddUObject(this, &ATributeCharacter::OnPodiumLockedTagChanged);
		AbilitySystemComponent->StartVitalsDecayEffect();
	}

	if (AttributeSet)
	{
		OutOfHealthDelegateHandle = AttributeSet->OnOutOfHealth.AddUObject(this, &ATributeCharacter::HandleOutOfHealth);
	}

	if (UWorld* World = GetWorld())
	{
		if (ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
		{
			GS->OnPodiumCountdownReleased.RemoveDynamic(this, &ATributeCharacter::HandleGameStateCountdownReleased);
			GS->OnPodiumCountdownReleased.AddDynamic(this, &ATributeCharacter::HandleGameStateCountdownReleased);
		}
	}

	TryHydrateCharacterMesh();
	RefreshMovementRotationPolicy();
}

void ATributeCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (AbilitySystemComponent && PodiumLockedTagDelegateHandle.IsValid())
	{
		AbilitySystemComponent
		    ->RegisterGameplayTagEvent(CornucopiaTags::State_PodiumLocked, EGameplayTagEventType::NewOrRemoved)
		    .Remove(PodiumLockedTagDelegateHandle);
		PodiumLockedTagDelegateHandle.Reset();
	}

	if (AttributeSet && OutOfHealthDelegateHandle.IsValid())
	{
		AttributeSet->OnOutOfHealth.Remove(OutOfHealthDelegateHandle);
		OutOfHealthDelegateHandle.Reset();
	}

	if (UWorld* World = GetWorld())
	{
		if (ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
		{
			GS->OnPodiumCountdownReleased.RemoveDynamic(this, &ATributeCharacter::HandleGameStateCountdownReleased);
		}
	}

	if (APodiumActor* Podium = AssignedPodium.Get())
	{
		Podium->OnPodiumLockReleased.RemoveDynamic(this, &ATributeCharacter::HandleAssignedPodiumReleased);
	}

	Super::EndPlay(EndPlayReason);
}

void ATributeCharacter::TryHydrateCharacterMesh()
{
	USkeletalMeshComponent* CharMesh = GetMesh();
	if (!CharMesh)
	{
		return;
	}

	// 1. If a Blueprint subclass did not already assign a SkeletalMesh, check whether GASP is hydrated locally.
	if (!CharMesh->GetSkeletalMeshAsset() && PreferredGASPSkeletalMeshPath.IsValid())
	{
		const FString PackageName = PreferredGASPSkeletalMeshPath.GetLongPackageName();
		if (!PackageName.IsEmpty() && FPackageName::DoesPackageExist(PackageName))
		{
			if (USkeletalMesh* GASPMesh = Cast<USkeletalMesh>(PreferredGASPSkeletalMeshPath.TryLoad()))
			{
				CharMesh->SetSkeletalMesh(GASPMesh);
				UE_LOG(LogCornucopia, Log, TEXT("ATributeCharacter hydrated GASP SkeletalMesh: %s"),
				       *PreferredGASPSkeletalMeshPath.ToString());

				const FString AnimPkg = PreferredGASPAnimBlueprintClass.GetLongPackageName();
				if (!AnimPkg.IsEmpty() && FPackageName::DoesPackageExist(AnimPkg))
				{
					if (UClass* GASPAnimClass = PreferredGASPAnimBlueprintClass.TryLoadClass<UAnimInstance>())
					{
						CharMesh->SetAnimInstanceClass(GASPAnimClass);
						UE_LOG(LogCornucopia, Log, TEXT("ATributeCharacter hydrated GASP AnimBP: %s"),
						       *PreferredGASPAnimBlueprintClass.ToString());
					}
				}
			}
		}
	}

	// 2. If GASP is not hydrated yet, check for UE 5.6 Engine TutorialTPP mannequin in Editor PIE; else build
	// procedural silhouette.
#if WITH_EDITOR
	if (!CharMesh->GetSkeletalMeshAsset())
	{
		static const FSoftObjectPath EngineMannequinPath(
		    TEXT("/Engine/Tutorial/SubEditors/TutorialAssets/Character/TutorialTPP.TutorialTPP"));
		if (FPackageName::DoesPackageExist(EngineMannequinPath.GetLongPackageName()))
		{
			if (USkeletalMesh* EngineMesh = Cast<USkeletalMesh>(EngineMannequinPath.TryLoad()))
			{
				CharMesh->SetSkeletalMesh(EngineMesh);
				CharMesh->SetAnimInstanceClass(UTributeAnimInstance::StaticClass());
				UE_LOG(
				    LogCornucopia, Log,
				    TEXT("ATributeCharacter using UE 5.6 Engine TutorialTPP fallback mesh (GASP not yet hydrated)."));
			}
		}
	}
#endif

	const bool bHasSkeletalMesh = (CharMesh->GetSkeletalMeshAsset() != nullptr);
	if (FallbackBodyMesh)
	{
		if (!bHasSkeletalMesh)
		{
			BuildFallbackSilhouetteMesh();
			FallbackBodyMesh->SetVisibility(true);
		}
		else
		{
			FallbackBodyMesh->SetVisibility(false);
		}
	}

	if (TokenComponent && TokenComponent->HasEquippedToken())
	{
		TokenComponent->RefreshCharmAttachment();
	}
}

void ATributeCharacter::BuildFallbackSilhouetteMesh()
{
	if (!FallbackBodyMesh)
	{
		return;
	}

	UE::Geometry::FDynamicMesh3 FallbackMesh;
	FallbackMesh.EnableAttributes();
	FallbackMesh.Attributes()->EnablePrimaryColors();
	FallbackMesh.Attributes()->EnableMaterialID();

	const FVector4f TunicColor(0.14f, 0.17f, 0.16f, 1.0f);
	const FVector4f AccentColor(0.76f, 0.56f, 0.18f, 1.0f);
	const FVector4f HeadColor(0.72f, 0.62f, 0.54f, 1.0f);

	// Boots / legs (Z = 0 .. 84 cm)
	AppendFallbackBox(FallbackMesh, FVector3d(0.0, -10.5, 42.0), FVector3d(8.0, 6.5, 42.0), TunicColor,
	                  FallbackMat_Tunic);
	AppendFallbackBox(FallbackMesh, FVector3d(0.0, +10.5, 42.0), FVector3d(8.0, 6.5, 42.0), TunicColor,
	                  FallbackMat_Tunic);

	// District tactical torso & shoulder pauldrons (Z = 84 .. 146 cm)
	AppendFallbackBox(FallbackMesh, FVector3d(0.0, 0.0, 114.0), FVector3d(12.0, 19.0, 30.0), TunicColor,
	                  FallbackMat_Tunic);
	AppendFallbackBox(FallbackMesh, FVector3d(0.0, 0.0, 141.0), FVector3d(13.5, 22.0, 5.0), AccentColor,
	                  FallbackMat_Accent);

	// Arms (Z = 84 .. 138 cm)
	AppendFallbackBox(FallbackMesh, FVector3d(0.0, -25.0, 111.0), FVector3d(6.0, 5.5, 27.0), TunicColor,
	                  FallbackMat_Tunic);
	AppendFallbackBox(FallbackMesh, FVector3d(0.0, +25.0, 111.0), FVector3d(6.0, 5.5, 27.0), TunicColor,
	                  FallbackMat_Tunic);

	// Head & forward visor cue (+X facing) (Z = 150 .. 176 cm)
	AppendFallbackBox(FallbackMesh, FVector3d(0.0, 0.0, 163.0), FVector3d(10.5, 9.5, 12.5), HeadColor,
	                  FallbackMat_Head);
	AppendFallbackBox(FallbackMesh, FVector3d(10.0, 0.0, 165.0), FVector3d(2.0, 6.0, 2.5), AccentColor,
	                  FallbackMat_Accent);

	FallbackBodyMesh->SetMesh(MoveTemp(FallbackMesh));

	if (FallbackMaterials.Num() < NumFallbackMaterialSlots)
	{
		FallbackMaterials.Reset();
		UMaterialInterface* BaseMat =
		    LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

		const FLinearColor Colors[NumFallbackMaterialSlots] = {
		    FLinearColor(0.13f, 0.16f, 0.15f, 1.0f),
		    FLinearColor(0.78f, 0.58f, 0.18f, 1.0f),
		    FLinearColor(0.70f, 0.60f, 0.52f, 1.0f),
		};
		for (int32 Slot = 0; Slot < NumFallbackMaterialSlots; ++Slot)
		{
			UMaterialInstanceDynamic* MID = BaseMat ? UMaterialInstanceDynamic::Create(BaseMat, this) : nullptr;
			if (MID)
			{
				MID->SetVectorParameterValue(FName(TEXT("Color")), Colors[Slot]);
			}
			FallbackMaterials.Add(MID);
			if (MID)
			{
				FallbackBodyMesh->SetMaterial(Slot, MID);
			}
		}
	}
}

void ATributeCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	UpdateCameraTargets(DeltaSeconds);

	if (bIsDead)
	{
		return;
	}

	if (bIsMantling)
	{
		UpdateMantle(DeltaSeconds);
	}
	else if (bIsSliding)
	{
		UpdateSlide(DeltaSeconds);
	}

	if (SlideCooldownRemaining > 0.0f)
	{
		SlideCooldownRemaining = FMath::Max(0.0f, SlideCooldownRemaining - DeltaSeconds);
	}

	UpdateLocomotionAndGait(DeltaSeconds);
	UpdateBloodTrailDecals(DeltaSeconds);
	UpdateFallbackVisualPose(DeltaSeconds);

	// Belt-and-suspenders [M1.03] step-off check whenever assigned to an armed podium during countdown
	if (APodiumActor* Podium = AssignedPodium.Get())
	{
		if (Podium->IsLandmineArmed() && !Podium->HasDetonated())
		{
			Podium->CheckStepOffViolation(GetActorLocation());
		}
	}
}

void ATributeCharacter::UpdateCameraTargets(float DeltaSeconds)
{
	if (!CameraBoom || !FollowCamera)
	{
		return;
	}

	float TargetArm = ExploreArmLengthCm;
	float TargetFOV = ExploreFOVDeg;
	FVector TargetSocketOffset = CameraSocketOffsetCm;

	switch (CameraMode)
	{
	case ETributeCameraMode::Combat:
		TargetArm = CombatArmLengthCm;
		TargetFOV = CombatFOVDeg;
		TargetSocketOffset = CameraSocketOffsetCm;
		break;
	case ETributeCameraMode::BowADS:
		TargetArm = BowADSArmLengthCm;
		TargetFOV = BowADSFOVDeg;
		TargetSocketOffset = FVector(0.0f, CameraSocketOffsetCm.Y + 6.0f, CameraSocketOffsetCm.Z + 4.0f);
		break;
	case ETributeCameraMode::Explore:
	default:
		TargetArm = ExploreArmLengthCm;
		TargetFOV = ExploreFOVDeg;
		TargetSocketOffset = CameraSocketOffsetCm;
		break;
	}

	// Lower camera socket subtly during crouch/slide for authentic OTS grounding
	if (bIsCrouched || bIsSliding)
	{
		TargetSocketOffset.Z -= 24.0f;
	}

	CameraBoom->TargetArmLength =
	    FMath::FInterpTo(CameraBoom->TargetArmLength, TargetArm, DeltaSeconds, CameraInterpSpeed);
	CameraBoom->SocketOffset =
	    FMath::VInterpTo(CameraBoom->SocketOffset, TargetSocketOffset, DeltaSeconds, CameraInterpSpeed);
	FollowCamera->SetFieldOfView(
	    FMath::FInterpTo(FollowCamera->FieldOfView, TargetFOV, DeltaSeconds, CameraInterpSpeed));
}

void ATributeCharacter::UpdateBloodTrailDecals(float /*DeltaSeconds*/)
{
	const FVector CurrentLoc = GetActorLocation();
	if (!AttributeSet || AttributeSet->GetBleedRate() <= KINDA_SMALL_NUMBER || IsPodiumLocked())
	{
		LastBloodSampleLocation = CurrentLoc;
		DistanceSinceLastBloodDecalCm = 0.0f;
		return;
	}

	const float StepDistCm = static_cast<float>(FVector::Dist2D(CurrentLoc, LastBloodSampleLocation));
	LastBloodSampleLocation = CurrentLoc;
	DistanceSinceLastBloodDecalCm += StepDistCm;

	// §2.2: spawn trackable blood decal every 1.8 m (180 cm) while BleedRate > 0
	if (DistanceSinceLastBloodDecalCm >= BloodDecalSpacingCm)
	{
		DistanceSinceLastBloodDecalCm = FMath::Fmod(DistanceSinceLastBloodDecalCm, BloodDecalSpacingCm);
		SpawnBloodDecalAtGround();
	}
}

void ATributeCharacter::SpawnBloodDecalAtGround()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const FVector TraceStart = GetActorLocation();
	const FVector TraceEnd = TraceStart - FVector(0.0f, 0.0f, 320.0f);
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CornucopiaBloodDecal), /*bTraceComplex=*/false, this);
	FHitResult Hit;
	if (!World->LineTraceSingleByChannel(Hit, TraceStart, TraceEnd, ECC_WorldStatic, QueryParams))
	{
		return;
	}

	if (!BloodDecalMaterial)
	{
		UMaterialInterface* BaseDecalMat =
		    LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/DefaultDeferredDecalMaterial"));
		if (BaseDecalMat)
		{
			BloodDecalMaterial = UMaterialInstanceDynamic::Create(BaseDecalMat, this);
			if (BloodDecalMaterial)
			{
				BloodDecalMaterial->SetVectorParameterValue(FName(TEXT("Color")),
				                                            FLinearColor(0.28f, 0.02f, 0.02f, 0.92f));
			}
		}
	}

	if (BloodDecalMaterial)
	{
		const FRotator DecalRot = (-Hit.ImpactNormal).Rotation();
		if (UDecalComponent* Decal = UGameplayStatics::SpawnDecalAtLocation(
		        World, BloodDecalMaterial, FVector(12.0f, 22.0f, 22.0f), Hit.ImpactPoint, DecalRot, 45.0f))
		{
			Decal->SetFadeOut(40.0f, 5.0f, false);
		}
	}

	++TotalBloodDecalsSpawned;
}

void ATributeCharacter::UpdateLocomotionAndGait(float /*DeltaSeconds*/)
{
	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!MoveComp)
	{
		return;
	}

	if (IsPodiumLocked())
	{
		MoveComp->StopMovementImmediately();
		CurrentGait = ETributeGait::Idle;
		return;
	}

	if (bIsMantling)
	{
		CurrentGait = ETributeGait::Mantle;
		return;
	}

	if (bIsSliding)
	{
		CurrentGait = ETributeGait::Slide;
		return;
	}

	const float EncRatio = GetEncumbranceRatio();
	const float CurrentStamina = GetLocomotionStamina();
	const bool bIsExhausted =
	    AbilitySystemComponent && AbilitySystemComponent->HasMatchingGameplayTag(CornucopiaTags::State_Exhausted);

	// §2.1 Encumbrance multiplier: -15% at >75% weight, -35% & sprint disabled at 100%
	float EncumbranceMult = 1.0f;
	if (EncRatio >= 1.0f)
	{
		EncumbranceMult = 0.65f;
	}
	else if (EncRatio > 0.75f)
	{
		EncumbranceMult = 0.85f;
	}

	const bool bCanSprintNow = bWantsToSprint && !bIsCrouched && !bIsAiming && !bIsExhausted && EncRatio < 1.0f &&
	                           CurrentStamina >= UTributeAttributeSet::MinSprintStaminaThreshold;

	if (bWantsToSprint && !bCanSprintNow &&
	    (bIsExhausted || CurrentStamina < UTributeAttributeSet::MinSprintStaminaThreshold))
	{
		bWantsToSprint = false;
	}

	float TargetWalkSpeed = JogSpeedCmPerSec;
	if (bIsCrouched)
	{
		TargetWalkSpeed = CrouchSpeedCmPerSec;
	}
	else if (bCanSprintNow)
	{
		TargetWalkSpeed = SprintSpeedCmPerSec;
	}
	else if (bWalkModeToggled || bIsAiming)
	{
		TargetWalkSpeed = WalkSpeedCmPerSec;
	}

	MoveComp->MaxWalkSpeed = TargetWalkSpeed * EncumbranceMult;
	MoveComp->MaxWalkSpeedCrouched = CrouchSpeedCmPerSec * EncumbranceMult;

	const float Speed2D = static_cast<float>(MoveComp->Velocity.Size2D());
	if (MoveComp->IsFalling())
	{
		CurrentGait = ETributeGait::Falling;
	}
	else if (bIsCrouched)
	{
		CurrentGait = ETributeGait::Crouch;
	}
	else if (Speed2D < 15.0f)
	{
		CurrentGait = ETributeGait::Idle;
	}
	else if (bCanSprintNow && Speed2D > (JogSpeedCmPerSec * EncumbranceMult + 40.0f))
	{
		CurrentGait = ETributeGait::Sprint;
	}
	else if (bWalkModeToggled || bIsAiming || Speed2D <= (WalkSpeedCmPerSec * EncumbranceMult + 25.0f))
	{
		CurrentGait = ETributeGait::Walk;
	}
	else
	{
		CurrentGait = ETributeGait::Jog;
	}
}

void ATributeCharacter::UpdateSlide(float DeltaSeconds)
{
	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!MoveComp || IsPodiumLocked())
	{
		StopSlide();
		return;
	}

	SlideElapsedSeconds += DeltaSeconds;
	const float Alpha = FMath::Clamp(SlideElapsedSeconds / SlideDurationSeconds, 0.0f, 1.0f);

	// Smoothly decay slide speed from 720 cm/s down to crouch speed (210 cm/s) over 0.65 s
	const float CurrentSlideSpeed = FMath::Lerp(SlideSpeedCmPerSec, CrouchSpeedCmPerSec, Alpha * Alpha);
	MoveComp->MaxWalkSpeedCrouched = CurrentSlideSpeed;
	MoveComp->Velocity =
	    FVector(SlideDirection.X * CurrentSlideSpeed, SlideDirection.Y * CurrentSlideSpeed, MoveComp->Velocity.Z);

	if (SlideElapsedSeconds >= SlideDurationSeconds || MoveComp->IsFalling())
	{
		StopSlide();
	}
}

void ATributeCharacter::StartSlide()
{
	if (bIsSliding || bIsMantling || IsPodiumLocked() || bIsDead || SlideCooldownRemaining > 0.0f)
	{
		return;
	}

	if (!AbilitySystemComponent || !AbilitySystemComponent->ConsumeStamina(SlideStaminaCost))
	{
		return;
	}

	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!MoveComp || MoveComp->IsFalling())
	{
		return;
	}

	bIsSliding = true;
	SlideElapsedSeconds = 0.0f;
	SlideDirection = MoveComp->Velocity.GetSafeNormal2D();
	if (SlideDirection.IsNearlyZero())
	{
		SlideDirection = GetActorForwardVector().GetSafeNormal2D();
	}

	Crouch();
	MoveComp->GroundFriction = 1.5f;
	MoveComp->BrakingDecelerationWalking = 250.0f;
	MoveComp->MaxWalkSpeedCrouched = SlideSpeedCmPerSec;
	MoveComp->Velocity =
	    FVector(SlideDirection.X * SlideSpeedCmPerSec, SlideDirection.Y * SlideSpeedCmPerSec, MoveComp->Velocity.Z);
}

void ATributeCharacter::StopSlide()
{
	if (!bIsSliding)
	{
		return;
	}

	bIsSliding = false;
	SlideCooldownRemaining = SlideCooldownSeconds;

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->GroundFriction = 8.0f;
		MoveComp->BrakingDecelerationWalking = 1200.0f;
		MoveComp->MaxWalkSpeedCrouched = CrouchSpeedCmPerSec;
	}
}

bool ATributeCharacter::ProbeMantleLedge(FTributeMantleTarget& OutTarget) const
{
	OutTarget = FTributeMantleTarget{};

	const UWorld* World = GetWorld();
	const UCapsuleComponent* Capsule = GetCapsuleComponent();
	if (!World || !Capsule)
	{
		return false;
	}

	const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const FVector FeetLocation = GetActorLocation() - FVector(0.0f, 0.0f, HalfHeight);
	const FVector Forward = GetActorForwardVector().GetSafeNormal2D();

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CornucopiaMantleProbe), /*bTraceComplex=*/false, this);

	// 1. Forward waist/chest sweep to detect a climbable vertical face within 85 cm
	const FVector WallTraceStart = FeetLocation + FVector(0.0f, 0.0f, MantleMinHeightCm + 15.0f);
	const FVector WallTraceEnd = WallTraceStart + Forward * 85.0f;
	FHitResult WallHit;
	if (!World->SweepSingleByChannel(WallHit, WallTraceStart, WallTraceEnd, FQuat::Identity, ECC_WorldStatic,
	                                 FCollisionShape::MakeSphere(Radius * 0.65f), QueryParams) ||
	    WallHit.bStartPenetrating)
	{
		return false;
	}

	// 2. Downward trace just past the wall face from MantleMaxHeightCm + 30 cm down to MantleMinHeightCm
	const FVector LedgeXY = FVector(WallHit.ImpactPoint.X, WallHit.ImpactPoint.Y, 0.0f) + Forward * (Radius * 0.75f);
	const FVector TopTraceStart(LedgeXY.X, LedgeXY.Y, FeetLocation.Z + MantleMaxHeightCm + 30.0f);
	const FVector TopTraceEnd(LedgeXY.X, LedgeXY.Y, FeetLocation.Z + MantleMinHeightCm - 5.0f);

	FHitResult LedgeHit;
	if (!World->LineTraceSingleByChannel(LedgeHit, TopTraceStart, TopTraceEnd, ECC_WorldStatic, QueryParams) ||
	    LedgeHit.bStartPenetrating)
	{
		return false;
	}

	const float LedgeHeightCm = static_cast<float>(LedgeHit.ImpactPoint.Z - FeetLocation.Z);
	if (LedgeHeightCm < MantleMinHeightCm || LedgeHeightCm > MantleMaxHeightCm)
	{
		return false;
	}

	// Ensure ledge top is walkable (normal facing up) and destination capsule has clearance
	if (LedgeHit.ImpactNormal.Z < 0.70f)
	{
		return false;
	}

	const FVector StandCenter = LedgeHit.ImpactPoint + FVector(0.0f, 0.0f, HalfHeight + 4.0f);
	if (World->OverlapBlockingTestByChannel(StandCenter, FQuat::Identity, ECC_Pawn,
	                                        FCollisionShape::MakeCapsule(Radius * 0.9f, HalfHeight * 0.9f),
	                                        QueryParams))
	{
		return false;
	}

	OutTarget.bValid = true;
	OutTarget.LedgeLocation = LedgeHit.ImpactPoint;
	OutTarget.LedgeNormal = LedgeHit.ImpactNormal;
	OutTarget.LedgeHeightCm = LedgeHeightCm;
	return true;
}

bool ATributeCharacter::TryStartMantle()
{
	if (bIsMantling || IsPodiumLocked() || bIsDead)
	{
		return false;
	}

	FTributeMantleTarget Target;
	if (!ProbeMantleLedge(Target))
	{
		return false;
	}

	if (bIsSliding)
	{
		StopSlide();
	}
	if (bIsCrouched)
	{
		UnCrouch();
	}

	ActiveMantleTarget = Target;
	bIsMantling = true;
	MantleElapsedSeconds = 0.0f;
	MantleStartLocation = GetActorLocation();
	const float HalfHeight =
	    GetCapsuleComponent() ? GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : DefaultCapsuleHalfHeightCm;
	MantleEndLocation = Target.LedgeLocation + FVector(0.0f, 0.0f, HalfHeight + 4.0f);

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->StopMovementImmediately();
		MoveComp->SetMovementMode(MOVE_Flying);
	}
	return true;
}

void ATributeCharacter::UpdateMantle(float DeltaSeconds)
{
	MantleElapsedSeconds += DeltaSeconds;
	const float Alpha = FMath::Clamp(MantleElapsedSeconds / MantleDurationSeconds, 0.0f, 1.0f);
	const float SmoothAlpha = FMath::SmoothStep(0.0f, 1.0f, Alpha);

	// Two-stage arc: rise up smoothly first, then pull forward onto ledge
	const float ZAlpha = FMath::SmoothStep(0.0f, 0.75f, Alpha);
	const float XYAlpha = FMath::SmoothStep(0.25f, 1.0f, Alpha);
	FVector NewLoc;
	NewLoc.X = FMath::Lerp(MantleStartLocation.X, MantleEndLocation.X, XYAlpha);
	NewLoc.Y = FMath::Lerp(MantleStartLocation.Y, MantleEndLocation.Y, XYAlpha);
	NewLoc.Z = FMath::Lerp(MantleStartLocation.Z, MantleEndLocation.Z, ZAlpha);
	(void)SmoothAlpha;

	SetActorLocation(NewLoc, /*bSweep=*/false, nullptr, ETeleportType::TeleportPhysics);

	if (Alpha >= 1.0f)
	{
		bIsMantling = false;
		if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
		{
			MoveComp->SetMovementMode(MOVE_Walking);
		}
	}
}

void ATributeCharacter::UpdateFallbackVisualPose(float DeltaSeconds)
{
	if (!FallbackBodyMesh || !FallbackBodyMesh->IsVisible())
	{
		return;
	}

	const float TargetZScale = (bIsCrouched || bIsSliding) ? 0.66f : 1.0f;
	const FVector CurrentScale = FallbackBodyMesh->GetRelativeScale3D();
	const float NewZScale = FMath::FInterpTo(CurrentScale.Z, TargetZScale, DeltaSeconds, 12.0f);
	FallbackBodyMesh->SetRelativeScale3D(FVector(1.0f, 1.0f, NewZScale));
}

void ATributeCharacter::HandleMoveInput(const FVector2D& MoveAxis)
{
	if (IsPodiumLocked() || bIsDead || bIsMantling || !Controller)
	{
		return;
	}

	if (bIsSliding)
	{
		return;
	}

	const FRotator ControlRot = Controller->GetControlRotation();
	const FRotator YawRot(0.0f, ControlRot.Yaw, 0.0f);
	const FVector ForwardDir = FRotationMatrix(YawRot).GetUnitAxis(EAxis::X);
	const FVector RightDir = FRotationMatrix(YawRot).GetUnitAxis(EAxis::Y);

	if (!FMath::IsNearlyZero(MoveAxis.Y))
	{
		AddMovementInput(ForwardDir, MoveAxis.Y);
	}
	if (!FMath::IsNearlyZero(MoveAxis.X))
	{
		AddMovementInput(RightDir, MoveAxis.X);
	}
}

void ATributeCharacter::HandleLookInput(const FVector2D& LookAxis)
{
	if (bIsDead || !Controller)
	{
		return;
	}

	// §2.1: Free camera yaw & pitch look ALWAYS enabled during the 60 s podium countdown lock.
	if (!FMath::IsNearlyZero(LookAxis.X))
	{
		AddControllerYawInput(LookAxis.X);
	}
	if (!FMath::IsNearlyZero(LookAxis.Y))
	{
		AddControllerPitchInput(LookAxis.Y);
	}
}

void ATributeCharacter::HandleJumpPressed()
{
	if (IsPodiumLocked() || bIsDead || bIsMantling)
	{
		return;
	}

	if (bIsSliding)
	{
		StopSlide();
		UnCrouch();
	}

	// Attempt 60-210 cm ledge mantle before standard jump
	if (TryStartMantle())
	{
		return;
	}

	if (bIsCrouched)
	{
		UnCrouch();
		return;
	}

	Jump();
}

void ATributeCharacter::HandleJumpReleased()
{
	StopJumping();
}

void ATributeCharacter::HandleSprintStarted()
{
	if (IsPodiumLocked() || bIsDead)
	{
		return;
	}

	if (bIsCrouched && !bIsSliding)
	{
		UnCrouch();
	}

	bWalkModeToggled = false;
	bWantsToSprint = true;
}

void ATributeCharacter::HandleSprintCompleted()
{
	bWantsToSprint = false;
}

void ATributeCharacter::HandleWalkToggle()
{
	if (IsPodiumLocked() || bIsDead)
	{
		return;
	}

	bWalkModeToggled = !bWalkModeToggled;
	if (bWalkModeToggled)
	{
		bWantsToSprint = false;
	}
}

void ATributeCharacter::HandleCrouchOrSlidePressed()
{
	if (IsPodiumLocked() || bIsDead || bIsMantling)
	{
		return;
	}

	if (bIsSliding)
	{
		StopSlide();
		UnCrouch();
		return;
	}

	const UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	const float Speed2D = MoveComp ? static_cast<float>(MoveComp->Velocity.Size2D()) : 0.0f;

	// Sprinting + Crouch triggers §2.1 Prone-Slide (720 cm/s, 0.65 s, 18 stamina)
	if (!bIsCrouched && bWantsToSprint && Speed2D >= (JogSpeedCmPerSec * 0.95f) && SlideCooldownRemaining <= 0.0f &&
	    GetLocomotionStamina() >= SlideStaminaCost)
	{
		StartSlide();
		return;
	}

	if (bIsCrouched)
	{
		UnCrouch();
	}
	else
	{
		bWantsToSprint = false;
		Crouch();
	}
}

void ATributeCharacter::HandleAimStarted()
{
	if (bIsDead)
	{
		return;
	}

	bIsAiming = true;
	bWantsToSprint = false;
	SetCameraMode(ETributeCameraMode::BowADS);
}

void ATributeCharacter::HandleAimCompleted()
{
	bIsAiming = false;
	SetCameraMode(NonADSCameraMode);
}

void ATributeCharacter::HandleCycleCameraStance()
{
	if (bIsDead)
	{
		return;
	}

	NonADSCameraMode =
	    (NonADSCameraMode == ETributeCameraMode::Explore) ? ETributeCameraMode::Combat : ETributeCameraMode::Explore;
	if (!bIsAiming)
	{
		SetCameraMode(NonADSCameraMode);
	}
}

void ATributeCharacter::SetCameraMode(ETributeCameraMode NewMode)
{
	if (CameraMode == NewMode)
	{
		return;
	}

	CameraMode = NewMode;
	if (NewMode != ETributeCameraMode::BowADS)
	{
		NonADSCameraMode = NewMode;
	}

	RefreshMovementRotationPolicy();
	OnCameraModeChanged.Broadcast(CameraMode);
}

void ATributeCharacter::RefreshMovementRotationPolicy()
{
	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!MoveComp)
	{
		return;
	}

	const bool bStrafeOriented = (CameraMode == ETributeCameraMode::Combat || CameraMode == ETributeCameraMode::BowADS);
	MoveComp->bOrientRotationToMovement = !bStrafeOriented;
	MoveComp->bUseControllerDesiredRotation = bStrafeOriented;
}

void ATributeCharacter::SetEncumbranceRatio(float InNormalizedRatio)
{
	const float Clamped = FMath::Clamp(InNormalizedRatio, 0.0f, 1.0f);
	if (AttributeSet)
	{
		AttributeSet->SetEncumbrance(Clamped * AttributeSet->GetMaxEncumbrance());
	}
}

void ATributeCharacter::SetEncumbranceKg(float InWeightKg)
{
	if (AttributeSet)
	{
		AttributeSet->SetEncumbrance(FMath::Clamp(InWeightKg, 0.0f, AttributeSet->GetMaxEncumbrance()));
	}
}

void ATributeCharacter::SetAwaitingArenaGeneration(bool bInAwaiting)
{
	bAwaitingArenaGeneration = bInAwaiting;
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		if (bInAwaiting)
		{
			MoveComp->StopMovementImmediately();
			MoveComp->GravityScale = 0.0f;
			MoveComp->SetMovementMode(MOVE_None);
		}
		else
		{
			MoveComp->GravityScale = 1.0f;
			MoveComp->SetMovementMode(MOVE_Walking);
		}
	}
}

void ATributeCharacter::AssignToPodium(APodiumActor* InPodium, int32 InTributeId)
{
	if (!IsValid(InPodium))
	{
		return;
	}

	if (APodiumActor* PrevPodium = AssignedPodium.Get())
	{
		PrevPodium->OnPodiumLockReleased.RemoveDynamic(this, &ATributeCharacter::HandleAssignedPodiumReleased);
	}

	AssignedPodium = InPodium;
	TributeId = InTributeId;

	SetAwaitingArenaGeneration(false);

	InPodium->OnPodiumLockReleased.RemoveDynamic(this, &ATributeCharacter::HandleAssignedPodiumReleased);
	InPodium->OnPodiumLockReleased.AddDynamic(this, &ATributeCharacter::HandleAssignedPodiumReleased);

	// Snap cleanly onto the pedestal launch plate facing inward and apply State.PodiumLocked via ASC
	const float HalfHeight =
	    GetCapsuleComponent() ? GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : DefaultCapsuleHalfHeightCm;
	const FTransform SpawnXform = InPodium->GetTributeSpawnTransform(HalfHeight);
	SetActorLocationAndRotation(SpawnXform.GetLocation(), SpawnXform.GetRotation().Rotator(), false, nullptr,
	                            ETeleportType::TeleportPhysics);

	InPodium->LockTributeToPodium(this, InTributeId);

	// Ensure capsule half-height alignment is exact after LockTributeToPodium
	SetActorLocationAndRotation(SpawnXform.GetLocation(), SpawnXform.GetRotation().Rotator(), false, nullptr,
	                            ETeleportType::TeleportPhysics);

	ApplyPodiumLockState(true);

	UE_LOG(LogCornucopia, Log, TEXT("ATributeCharacter[%d] locked onto Podium[%d] at %s (free camera look enabled)"),
	       TributeId, InPodium->GetPodiumIndex(), *SpawnXform.GetLocation().ToCompactString());
}

void ATributeCharacter::ReleaseFromPodium()
{
	if (!bPodiumLocked && !bAwaitingArenaGeneration)
	{
		return;
	}

	bAwaitingArenaGeneration = false;
	if (AbilitySystemComponent && AbilitySystemComponent->HasMatchingGameplayTag(CornucopiaTags::State_PodiumLocked))
	{
		AbilitySystemComponent->RemoveLooseGameplayTag(CornucopiaTags::State_PodiumLocked);
	}

	ApplyPodiumLockState(false);

	UE_LOG(LogCornucopia, Log, TEXT("ATributeCharacter[%d] podium movement lock released — Cornucopia rush active!"),
	       TributeId);
}

void ATributeCharacter::ApplyPodiumLockState(bool bLocked)
{
	const bool bChanged = (bPodiumLocked != bLocked);
	bPodiumLocked = bLocked;

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		if (bLocked)
		{
			MoveComp->StopMovementImmediately();
			bWantsToSprint = false;
			if (bIsSliding)
			{
				StopSlide();
			}
		}
		else if (!bIsDead && !bAwaitingArenaGeneration)
		{
			MoveComp->GravityScale = 1.0f;
			if (MoveComp->MovementMode == MOVE_None)
			{
				MoveComp->SetMovementMode(MOVE_Walking);
			}
		}
	}

	if (APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		// §2.1: Always keep look input free during podium countdown lock
		PC->SetIgnoreLookInput(false);
	}

	if (bChanged)
	{
		OnPodiumLockChanged.Broadcast(bPodiumLocked);
	}
}

bool ATributeCharacter::IsPodiumLocked() const
{
	if (bAwaitingArenaGeneration || bPodiumLocked)
	{
		return true;
	}

	return AbilitySystemComponent && AbilitySystemComponent->HasMatchingGameplayTag(CornucopiaTags::State_PodiumLocked);
}

void ATributeCharacter::OnPodiumLockedTagChanged(const FGameplayTag /*Tag*/, int32 NewCount)
{
	ApplyPodiumLockState(NewCount > 0);
}

void ATributeCharacter::HandleGameStateCountdownReleased()
{
	ReleaseFromPodium();
}

void ATributeCharacter::HandleAssignedPodiumReleased(APodiumActor* /*Podium*/)
{
	ReleaseFromPodium();
}

bool ATributeCharacter::DebugTriggerPodiumStepOff()
{
	APodiumActor* Podium = AssignedPodium.Get();
	if (!IsValid(Podium) || !Podium->IsLandmineArmed() || Podium->HasDetonated())
	{
		return false;
	}

	// Step 135 cm forward (beyond 110 cm landmine threshold) toward Cornucopia center while T < 0
	const FVector StepOffDir = Podium->GetActorForwardVector().GetSafeNormal2D();
	const FVector ViolationLoc = GetActorLocation() + StepOffDir * (APodiumActor::LandmineStepOffRadiusCm + 25.0f);
	SetActorLocation(ViolationLoc, /*bSweep=*/false, nullptr, ETeleportType::TeleportPhysics);

	return Podium->CheckStepOffViolation(GetActorLocation());
}

float ATributeCharacter::TakeDamage(float DamageAmount, FDamageEvent const& DamageEvent, AController* EventInstigator,
                                    AActor* DamageCauser)
{
	const float ActualDamage = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	if (bIsDead || ActualDamage <= 0.0f)
	{
		return ActualDamage;
	}

	// Route engine ApplyDamage calls (including APodiumActor 9999 landmine blast) through GAS ExecCalc_CombatDamage.
	const FGameplayTag DamageTag =
	    (Cast<APodiumActor>(DamageCauser) != nullptr) ? CornucopiaTags::Damage_Hazard_Landmine : FGameplayTag();
	AActor* InstigatorActor = EventInstigator ? EventInstigator->GetPawn() : DamageCauser;

	if (AbilitySystemComponent)
	{
		AbilitySystemComponent->ApplyDamageViaGAS(ActualDamage, DamageTag, InstigatorActor, DamageCauser);
	}
	else if (ActualDamage >= 100.0f)
	{
		HandleOutOfHealth(InstigatorActor, DamageCauser, DamageTag, ActualDamage);
	}

	return ActualDamage;
}

void ATributeCharacter::HandleOutOfHealth(AActor* InstigatorActor, AActor* CauserActor,
                                          const FGameplayTag& DamageSourceTag, float LethalDamage)
{
	if (bIsDead)
	{
		return;
	}

	bIsDead = true;
	bPodiumLocked = false;
	bWantsToSprint = false;
	if (bIsSliding)
	{
		StopSlide();
	}

	if (AbilitySystemComponent)
	{
		AbilitySystemComponent->StopVitalsDecayEffect();
		AbilitySystemComponent->RemoveLooseGameplayTag(CornucopiaTags::State_PodiumLocked);
		if (!AbilitySystemComponent->HasMatchingGameplayTag(CornucopiaTags::State_Dead))
		{
			AbilitySystemComponent->AddLooseGameplayTag(CornucopiaTags::State_Dead);
		}
	}

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->StopMovementImmediately();
		MoveComp->DisableMovement();
	}

	if (USkeletalMeshComponent* CharMesh = GetMesh())
	{
		if (CharMesh->GetSkeletalMeshAsset() && CharMesh->GetPhysicsAsset())
		{
			CharMesh->SetCollisionProfileName(TEXT("Ragdoll"));
			CharMesh->SetSimulatePhysics(true);
		}
	}

	if (FallbackBodyMesh && FallbackBodyMesh->IsVisible())
	{
		FallbackBodyMesh->SetRelativeRotation(FRotator(85.0f, 0.0f, 0.0f));
	}

	if (UWorld* World = GetWorld())
	{
		if (ACornucopiaGameMode* GM = World->GetAuthGameMode<ACornucopiaGameMode>())
		{
			GM->NotifyTributeEliminated(this, InstigatorActor, CauserActor, DamageSourceTag);
		}
	}

	const FString TagLabel = DamageSourceTag.IsValid() ? DamageSourceTag.ToString() : TEXT("Damage.Lethal");
	UE_LOG(LogCornucopia, Warning, TEXT("ATributeCharacter[%d] ELIMINATED (Damage=%.1f, Tag=%s, Causer=%s)"), TributeId,
	       LethalDamage, *TagLabel, CauserActor ? *CauserActor->GetName() : TEXT("None"));

#if !UE_BUILD_SHIPPING
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(
		    4104, 8.0f, FColor::Red,
		    FString::Printf(TEXT("TRIBUTE #%d ELIMINATED — %s (%.1f dmg)"), TributeId, *TagLabel, LethalDamage));
	}
#endif

	OnTributeEliminated.Broadcast(this);
}
