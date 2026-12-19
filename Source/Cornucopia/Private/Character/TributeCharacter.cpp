#include "Character/TributeCharacter.h"
#include "AI/AISignificanceSubsystem.h"
#include "AI/TributeAIController.h"
#include "AI/TributeTrustSubsystem.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Arena/ArenaGeneratorSubsystem.h"
#include "Arena/LootPickupActor.h"
#include "Arena/PodiumActor.h"
#include "Arena/WireSnareTrapActor.h"
#include "Audio/CornucopiaAudioSubsystem.h"
#include "Camera/CameraComponent.h"
#include "Character/BallisticProjectile.h"
#include "Character/CraftingComponent.h"
#include "Character/InventoryComponent.h"
#include "Character/TributeAnimInstance.h"
#include "Character/WeaponGripManifest.h"
#include "Components/CapsuleComponent.h"
#include "Components/DecalComponent.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/CornucopiaGameMode.h"
#include "Core/CornucopiaGameState.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaModule.h"
#include "Core/CornucopiaTelemetrySubsystem.h"
#include "Core/CornucopiaWeaponAssets.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Engine/DamageEvents.h"
#include "Engine/DataTable.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GAS/Abilities/GA_BlockParry.h"
#include "GAS/Abilities/GA_ConsumeItem.h"
#include "GAS/Abilities/GA_Dodge.h"
#include "GAS/Abilities/GA_FieldCraft.h"
#include "GAS/Abilities/GA_MeleeAttack.h"
#include "GAS/Abilities/GA_RangedBow.h"
#include "GAS/Abilities/GA_ThrowWeapon.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GAS/TributeAttributeSet.h"
#include "GAS/TributeTokenComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "NavigationInvokerComponent.h"
#include "PhysicsEngine/ConstraintInstance.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "TimerManager.h"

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

/**
 * Appends a tapered oriented rectangular beam from Start to End in the local XZ plane (Y = lateral width),
 * used to sculpt curved recurve bow limbs and dynamic bowstring segments with guaranteed outward normals.
 */
void AppendOrientedBeamXZ(UE::Geometry::FDynamicMesh3& Mesh, const FVector3d& Start, const FVector3d& End,
                          double HalfWidthYStart, double HalfWidthYEnd, double HalfThickStart, double HalfThickEnd,
                          const FVector4f& Color, int32 MaterialID)
{
	const FVector3d Axis = End - Start;
	const double Len = Axis.Length();
	if (Len <= 1e-3)
	{
		return;
	}
	const FVector3d Dir = Axis / Len;
	// In-plane perpendicular vector in XZ plane
	const FVector3d PerpXZ(-Dir.Z, 0.0, Dir.X);
	const FVector3d LatY(0.0, 1.0, 0.0);

	const int32 V[8] = {
	    Mesh.AppendVertex(Start - LatY * HalfWidthYStart - PerpXZ * HalfThickStart),
	    Mesh.AppendVertex(Start + LatY * HalfWidthYStart - PerpXZ * HalfThickStart),
	    Mesh.AppendVertex(Start + LatY * HalfWidthYStart + PerpXZ * HalfThickStart),
	    Mesh.AppendVertex(Start - LatY * HalfWidthYStart + PerpXZ * HalfThickStart),
	    Mesh.AppendVertex(End - LatY * HalfWidthYEnd - PerpXZ * HalfThickEnd),
	    Mesh.AppendVertex(End + LatY * HalfWidthYEnd - PerpXZ * HalfThickEnd),
	    Mesh.AppendVertex(End + LatY * HalfWidthYEnd + PerpXZ * HalfThickEnd),
	    Mesh.AppendVertex(End - LatY * HalfWidthYEnd + PerpXZ * HalfThickEnd),
	};

	auto Quad = [&](int32 A, int32 B, int32 C, int32 D, const FVector3d& Hint)
	{
		AppendFallbackTri(Mesh, A, B, C, Hint, Color, MaterialID);
		AppendFallbackTri(Mesh, A, C, D, Hint, Color, MaterialID);
	};

	Quad(V[0], V[1], V[5], V[4], -PerpXZ);
	Quad(V[2], V[3], V[7], V[6], PerpXZ);
	Quad(V[1], V[2], V[6], V[5], LatY);
	Quad(V[3], V[0], V[4], V[7], -LatY);
	Quad(V[3], V[2], V[1], V[0], -Dir);
	Quad(V[4], V[5], V[6], V[7], Dir);
}

/**
 * Appends a tapered cylindrical/octagonal sleeve or collar ring aligned along LocalAxis (0=X, 1=Y, 2=Z)
 * with guaranteed outward-facing normals for uniform bracers, tactical collar, and waist belt.
 */
void AppendTaperedTubeX(UE::Geometry::FDynamicMesh3& Mesh, double XStart, double XEnd, double RadiusYStart,
                        double RadiusZStart, double RadiusYEnd, double RadiusZEnd, int32 Sides, double YOffset,
                        double ZOffset, const FVector4f& Color, int32 MaterialID, bool bCapEnds = true)
{
	TArray<int32> RingA;
	TArray<int32> RingB;
	RingA.Reserve(Sides);
	RingB.Reserve(Sides);

	for (int32 i = 0; i < Sides; ++i)
	{
		const double Ang = (static_cast<double>(i) / static_cast<double>(Sides)) * UE_DOUBLE_TWO_PI;
		const double C = FMath::Cos(Ang);
		const double S = FMath::Sin(Ang);
		RingA.Add(Mesh.AppendVertex(FVector3d(XStart, YOffset + C * RadiusYStart, ZOffset + S * RadiusZStart)));
		RingB.Add(Mesh.AppendVertex(FVector3d(XEnd, YOffset + C * RadiusYEnd, ZOffset + S * RadiusZEnd)));
	}

	for (int32 i = 0; i < Sides; ++i)
	{
		const int32 Next = (i + 1) % Sides;
		const double MidAng = ((static_cast<double>(i) + 0.5) / static_cast<double>(Sides)) * UE_DOUBLE_TWO_PI;
		const FVector3d RadialHint(0.0, FMath::Cos(MidAng), FMath::Sin(MidAng));
		AppendFallbackTri(Mesh, RingA[i], RingB[i], RingB[Next], RadialHint, Color, MaterialID);
		AppendFallbackTri(Mesh, RingA[i], RingB[Next], RingA[Next], RadialHint, Color, MaterialID);
	}

	if (bCapEnds)
	{
		const int32 CenterA = Mesh.AppendVertex(FVector3d(XStart, YOffset, ZOffset));
		const int32 CenterB = Mesh.AppendVertex(FVector3d(XEnd, YOffset, ZOffset));
		const double DirSign = (XEnd >= XStart) ? 1.0 : -1.0;
		for (int32 i = 0; i < Sides; ++i)
		{
			const int32 Next = (i + 1) % Sides;
			AppendFallbackTri(Mesh, CenterA, RingA[Next], RingA[i], FVector3d(-DirSign, 0.0, 0.0), Color, MaterialID);
			AppendFallbackTri(Mesh, CenterB, RingB[i], RingB[Next], FVector3d(DirSign, 0.0, 0.0), Color, MaterialID);
		}
	}
}

/** Appends a hollow ring/band around the X axis (collar, belt, bracer cuff) with outer + inner walls and rim caps. */
void AppendHollowBandX(UE::Geometry::FDynamicMesh3& Mesh, double XStart, double XEnd, double InnerRY, double InnerRZ,
                       double OuterRY, double OuterRZ, int32 Sides, double YOffset, double ZOffset,
                       const FVector4f& Color, int32 MaterialID, double OpenFrontArcYThreshold = 1e9)
{
	TArray<int32> InA, InB, OutA, OutB;
	InA.Reserve(Sides);
	InB.Reserve(Sides);
	OutA.Reserve(Sides);
	OutB.Reserve(Sides);

	for (int32 i = 0; i < Sides; ++i)
	{
		const double Ang = (static_cast<double>(i) / static_cast<double>(Sides)) * UE_DOUBLE_TWO_PI;
		const double C = FMath::Cos(Ang);
		const double S = FMath::Sin(Ang);
		InA.Add(Mesh.AppendVertex(FVector3d(XStart, YOffset + C * InnerRY, ZOffset + S * InnerRZ)));
		InB.Add(Mesh.AppendVertex(FVector3d(XEnd, YOffset + C * InnerRY, ZOffset + S * InnerRZ)));
		OutA.Add(Mesh.AppendVertex(FVector3d(XStart, YOffset + C * OuterRY, ZOffset + S * OuterRZ)));
		OutB.Add(Mesh.AppendVertex(FVector3d(XEnd, YOffset + C * OuterRY, ZOffset + S * OuterRZ)));
	}

	const double DirSign = (XEnd >= XStart) ? 1.0 : -1.0;
	for (int32 i = 0; i < Sides; ++i)
	{
		const int32 Next = (i + 1) % Sides;
		const double MidAng = ((static_cast<double>(i) + 0.5) / static_cast<double>(Sides)) * UE_DOUBLE_TWO_PI;
		const double MidY = YOffset + FMath::Cos(MidAng) * OuterRY;
		if (MidY > OpenFrontArcYThreshold)
		{
			continue;
		}
		const FVector3d OutHint(0.0, FMath::Cos(MidAng), FMath::Sin(MidAng));
		// Outer face
		AppendFallbackTri(Mesh, OutA[i], OutB[i], OutB[Next], OutHint, Color, MaterialID);
		AppendFallbackTri(Mesh, OutA[i], OutB[Next], OutA[Next], OutHint, Color, MaterialID);
		// Inner face
		AppendFallbackTri(Mesh, InA[i], InB[Next], InB[i], -OutHint, Color, MaterialID);
		AppendFallbackTri(Mesh, InA[i], InA[Next], InB[Next], -OutHint, Color, MaterialID);
		// Top & bottom rims
		AppendFallbackTri(Mesh, InB[i], OutB[i], OutB[Next], FVector3d(DirSign, 0.0, 0.0), Color, MaterialID);
		AppendFallbackTri(Mesh, InB[i], OutB[Next], InB[Next], FVector3d(DirSign, 0.0, 0.0), Color, MaterialID);
		AppendFallbackTri(Mesh, InA[i], OutA[Next], OutA[i], FVector3d(-DirSign, 0.0, 0.0), Color, MaterialID);
		AppendFallbackTri(Mesh, InA[i], InA[Next], OutA[Next], FVector3d(-DirSign, 0.0, 0.0), Color, MaterialID);
	}
}
// Append crisp athletic jersey digits (01..12) using merged horizontal runs of a bold 5x7 glyph grid
constexpr uint8 AthleticDigitGlyphs[10][7] = {
    {0x0E, 0x1B, 0x1B, 0x1B, 0x1B, 0x1B, 0x0E}, // 0
    {0x06, 0x0E, 0x06, 0x06, 0x06, 0x06, 0x0F}, // 1
    {0x0E, 0x1B, 0x03, 0x06, 0x0C, 0x18, 0x1F}, // 2
    {0x1E, 0x03, 0x03, 0x0E, 0x03, 0x03, 0x1E}, // 3
    {0x18, 0x1B, 0x1B, 0x1F, 0x03, 0x03, 0x03}, // 4
    {0x1F, 0x18, 0x1E, 0x03, 0x03, 0x1B, 0x0E}, // 5
    {0x0E, 0x18, 0x1E, 0x1B, 0x1B, 0x1B, 0x0E}, // 6
    {0x1F, 0x1B, 0x03, 0x06, 0x06, 0x0C, 0x0C}, // 7
    {0x0E, 0x1B, 0x1B, 0x0E, 0x1B, 0x1B, 0x0E}, // 8
    {0x0E, 0x1B, 0x1B, 0x0F, 0x03, 0x1B, 0x0E}, // 9
};

void AppendJerseyDigitMesh(UE::Geometry::FDynamicMesh3& Mesh, int32 Digit, double CenterX, double SurfaceY,
                           double DigitCenterZ, double CellSizeX, double CellSizeZ, double HalfDepthY,
                           double LeftToRightZSign, const FVector4f& DigitColor, int32 MaterialID)
{
	const int32 SafeDigit = FMath::Clamp(Digit, 0, 9);
	// Row 0 = top (+X), Row 6 = bottom (-X); Col 0 = left, Col 4 = right along LeftToRightZSign
	for (int32 Row = 0; Row < 7; ++Row)
	{
		const uint8 Bits = AthleticDigitGlyphs[SafeDigit][Row];
		const double RowCenterX = CenterX + (3.0 - static_cast<double>(Row)) * CellSizeX;
		int32 Col = 0;
		while (Col < 5)
		{
			const bool bSet = ((Bits >> (4 - Col)) & 1) != 0;
			if (!bSet)
			{
				++Col;
				continue;
			}
			const int32 RunStart = Col;
			while (Col < 5 && (((Bits >> (4 - Col)) & 1) != 0))
			{
				++Col;
			}
			const int32 RunLen = Col - RunStart;
			const double RunMidCol = static_cast<double>(RunStart) + (static_cast<double>(RunLen) - 1.0) * 0.5;
			const double RunCenterZ = DigitCenterZ + LeftToRightZSign * (RunMidCol - 2.0) * CellSizeZ;
			const double HalfZ = (static_cast<double>(RunLen) * CellSizeZ) * 0.5 + 0.04;
			const double HalfX = CellSizeX * 0.5 + 0.04;
			AppendFallbackBox(Mesh, FVector3d(RowCenterX, SurfaceY, RunCenterZ), FVector3d(HalfX, HalfDepthY, HalfZ),
			                  DigitColor, MaterialID);
		}
	}
}
} // namespace

ATributeCharacter::ATributeCharacter(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = true;
	AIControllerClass = ATributeAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::Disabled;

	// Capsule tuned to match RecastNavMesh AgentRadius=34 / AgentHeight=180 and APodiumActor::GetTributeSpawnTransform
	if (UCapsuleComponent* Capsule = GetCapsuleComponent())
	{
		Capsule->InitCapsuleSize(DefaultCapsuleRadiusCm, DefaultCapsuleHalfHeightCm);
		Capsule->SetCollisionObjectType(ECC_Pawn);
		Capsule->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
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
		// Keep SkeletalMesh queryable for ballistic/melee bone-zone hits (Head 2.2x / Torso 1.0x / Limbs 0.70x)
		CharMesh->SetCollisionObjectType(ECC_PhysicsBody);
		CharMesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		CharMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		CharMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	}

	// §2.1 & [M2.03b] Tuned CharacterMovementComponent locomotion
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->bOrientRotationToMovement = true;
		MoveComp->bUseControllerDesiredRotation = false;
		MoveComp->RotationRate = FRotator(0.0f, 640.0f, 0.0f);
		MoveComp->MaxWalkSpeed = JogSpeedCmPerSec;
		MoveComp->MaxWalkSpeedCrouched = CrouchSpeedCmPerSec;
		MoveComp->MaxAcceleration = 2200.0f;
		MoveComp->MaxStepHeight = 48.0f;
		MoveComp->SetWalkableFloorAngle(46.0f);
		MoveComp->GravityScale = DefaultGravityScale;
		MoveComp->JumpZVelocity = DefaultJumpZVelocity;
		MoveComp->AirControl = 0.35f;
		MoveComp->AirControlBoostMultiplier = 1.5f;
		MoveComp->FallingLateralFriction = 0.4f;
		MoveComp->GroundFriction = 8.0f;
		MoveComp->bUseSeparateBrakingFriction = true;
		MoveComp->BrakingFriction = 6.0f;
		MoveComp->BrakingFrictionFactor = 1.5f;
		MoveComp->BrakingDecelerationWalking = 1550.0f;
		MoveComp->PerchRadiusThreshold = 12.0f;
		MoveComp->LedgeCheckThreshold = 4.0f;
		MoveComp->NavAgentProps.bCanCrouch = true;
		MoveComp->SetCrouchedHalfHeight(CrouchedCapsuleHalfHeightCm);
		MoveComp->bCanWalkOffLedgesWhenCrouching = true;
	}

	JumpMaxHoldTime = 0.08f;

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
	// + InventoryComponent & CraftingComponent ([M2.04])
	AbilitySystemComponent = CreateDefaultSubobject<UTributeAbilitySystemComponent>(TEXT("AbilitySystemComponent"));
	AttributeSet = CreateDefaultSubobject<UTributeAttributeSet>(TEXT("AttributeSet"));
	TokenComponent = CreateDefaultSubobject<UTributeTokenComponent>(TEXT("TokenComponent"));
	InventoryComponent = CreateDefaultSubobject<UInventoryComponent>(TEXT("InventoryComponent"));
	CraftingComponent = CreateDefaultSubobject<UCraftingComponent>(TEXT("CraftingComponent"));

	// §1.4 Stage 5 Dynamic NavMesh Invoker (120 m generation, 180 m removal)
	NavigationInvoker = CreateDefaultSubobject<UNavigationInvokerComponent>(TEXT("NavigationInvoker"));
	NavigationInvoker->SetGenerationRadii(NavInvokerGenerationRadiusCm, NavInvokerRemovalRadiusCm);

	// Procedural fallback tribute silhouette (hidden automatically whenever a SkeletalMesh is assigned)
	FallbackBodyMesh = CreateDefaultSubobject<UDynamicMeshComponent>(TEXT("FallbackBodyMesh"));
	FallbackBodyMesh->SetupAttachment(RootComponent);
	FallbackBodyMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -DefaultCapsuleHalfHeightCm));
	FallbackBodyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FallbackBodyMesh->SetGenerateOverlapEvents(false);
	FallbackBodyMesh->SetCastShadow(true);
	FallbackBodyMesh->SetVisibility(false);
	FallbackBodyMesh->PrimaryComponentTick.bCanEverTick = false;
	FallbackBodyMesh->PrimaryComponentTick.bStartWithTickEnabled = false;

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
		AbilitySystemComponent->GrantDefaultCombatAbilities();
		PodiumLockedTagDelegateHandle =
		    AbilitySystemComponent
		        ->RegisterGameplayTagEvent(CornucopiaTags::State_PodiumLocked, EGameplayTagEventType::NewOrRemoved)
		        .AddUObject(this, &ATributeCharacter::OnPodiumLockedTagChanged);
		BlockingTagDelegateHandle =
		    AbilitySystemComponent
		        ->RegisterGameplayTagEvent(CornucopiaTags::State_Blocking, EGameplayTagEventType::NewOrRemoved)
		        .AddUObject(this, &ATributeCharacter::OnCombatStrafeTagChanged);
		BowDrawingTagDelegateHandle =
		    AbilitySystemComponent
		        ->RegisterGameplayTagEvent(CornucopiaTags::State_BowDrawing, EGameplayTagEventType::NewOrRemoved)
		        .AddUObject(this, &ATributeCharacter::OnCombatStrafeTagChanged);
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
		if (TributeId >= 0 && !bIsTrainingDummy)
		{
			if (UTributeTrustSubsystem* TrustSub = World->GetSubsystem<UTributeTrustSubsystem>())
			{
				TrustSub->RegisterTribute(this);
			}
		}
	}

	TryHydrateCharacterMesh();
	RefreshMovementRotationPolicy();
	ConfigureComponentsForControlMode(bIsAISimulatedTribute || (GetController() != nullptr && !IsPlayerControlled()));
}

void ATributeCharacter::SetIsAISimulatedTribute(bool bInAISimulated)
{
	bIsAISimulatedTribute = bInAISimulated;
	ConfigureComponentsForControlMode(bIsAISimulatedTribute);
}

void ATributeCharacter::ConfigureComponentsForControlMode(bool bIsAIControlled)
{
	if (CameraBoom)
	{
		if (bIsAIControlled)
		{
			CameraBoom->bDoCollisionTest = false;
			CameraBoom->bEnableCameraLag = false;
			CameraBoom->SetComponentTickEnabled(false);
			CameraBoom->Deactivate();
		}
		else
		{
			CameraBoom->bDoCollisionTest = true;
			CameraBoom->bEnableCameraLag = true;
			CameraBoom->Activate(false);
			CameraBoom->SetComponentTickEnabled(true);
		}
	}

	if (FollowCamera)
	{
		if (bIsAIControlled)
		{
			FollowCamera->SetComponentTickEnabled(false);
			FollowCamera->Deactivate();
		}
		else
		{
			FollowCamera->Activate(false);
			FollowCamera->SetComponentTickEnabled(true);
		}
	}

	if (FallbackBodyMesh)
	{
		FallbackBodyMesh->SetComponentTickEnabled(false);
	}
}

void ATributeCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);

	const bool bIsAIController = IsValid(NewController) && !NewController->IsPlayerController();
	ConfigureComponentsForControlMode(bIsAIController || bIsAISimulatedTribute);

	if (bIsAIController && !bIsTrainingDummy)
	{
		if (UWorld* World = GetWorld())
		{
			if (UAISignificanceSubsystem* AISig = World->GetSubsystem<UAISignificanceSubsystem>())
			{
				AISig->RegisterAITribute(this);
			}
		}
	}
}

void ATributeCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		if (bIsAISimulatedTribute)
		{
			if (UAISignificanceSubsystem* AISig = World->GetSubsystem<UAISignificanceSubsystem>())
			{
				AISig->UnregisterAITribute(this);
			}
		}
		if (UTributeTrustSubsystem* TrustSub = World->GetSubsystem<UTributeTrustSubsystem>())
		{
			TrustSub->UnregisterTribute(this);
		}
	}

	ClearCombatHitStop();
	DestroyEquippedWeaponVisual();
	DestroyDistrictJerseyPlates();
	DestroyTributeUniformAccessories();

	if (AbilitySystemComponent && PodiumLockedTagDelegateHandle.IsValid())
	{
		AbilitySystemComponent
		    ->RegisterGameplayTagEvent(CornucopiaTags::State_PodiumLocked, EGameplayTagEventType::NewOrRemoved)
		    .Remove(PodiumLockedTagDelegateHandle);
		PodiumLockedTagDelegateHandle.Reset();
	}
	if (AbilitySystemComponent && BlockingTagDelegateHandle.IsValid())
	{
		AbilitySystemComponent
		    ->RegisterGameplayTagEvent(CornucopiaTags::State_Blocking, EGameplayTagEventType::NewOrRemoved)
		    .Remove(BlockingTagDelegateHandle);
		BlockingTagDelegateHandle.Reset();
	}
	if (AbilitySystemComponent && BowDrawingTagDelegateHandle.IsValid())
	{
		AbilitySystemComponent
		    ->RegisterGameplayTagEvent(CornucopiaTags::State_BowDrawing, EGameplayTagEventType::NewOrRemoved)
		    .Remove(BowDrawingTagDelegateHandle);
		BowDrawingTagDelegateHandle.Reset();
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

TArray<FSoftObjectPath> ATributeCharacter::GetCandidateCharacterMeshPaths(int32 InTributeId,
                                                                          ETributeBodyVariant InBodyVariant,
                                                                          int32 InDistrictNumber)
{
	TArray<FSoftObjectPath> Candidates;
	Candidates.Reserve(4);

	const FString VariantString = CornucopiaRoster::BodyVariantToString(InBodyVariant);
	auto AddTributePath = [&Candidates](const FString& AssetName)
	{
		Candidates.Add(FSoftObjectPath(
		    FString::Printf(TEXT("/Game/Cornucopia/Character/Tributes/%s.%s"), *AssetName, *AssetName)));
	};

	// 1. District + variant: SKM_Tribute_D01_Male_A .. SKM_Tribute_D12_Female_B (Standard24 uses A variants,
	//    QuarterQuell48 additionally uses B variants).
	const int32 SafeDistrict =
	    InDistrictNumber > 0 ? FMath::Clamp(InDistrictNumber, 1, CornucopiaRoster::NumDistricts)
	                         : (InTributeId >= 0 ? CornucopiaRoster::ResolveDistrictNumber(InTributeId) : INDEX_NONE);
	if (SafeDistrict > 0)
	{
		AddTributePath(FString::Printf(TEXT("SKM_Tribute_D%02d_%s"), SafeDistrict, *VariantString));
	}

	// 2. Per-tribute override
	if (InTributeId >= 0)
	{
		AddTributePath(FString::Printf(TEXT("SKM_Tribute_%02d"), InTributeId));
	}

	// 3. Shared body variant
	AddTributePath(FString::Printf(TEXT("SKM_Tribute_%s"), *VariantString));

	// 4. Cooked TutorialTPP fallback
	Candidates.Add(FSoftObjectPath(TEXT("/Game/Cornucopia/Character/TutorialTPP.TutorialTPP")));
	return Candidates;
}

FSoftObjectPath ATributeCharacter::ResolvePreferredCharacterMeshPath(int32 InTributeId,
                                                                     ETributeBodyVariant InBodyVariant,
                                                                     const TSet<FString>& AvailableLongPackageNames,
                                                                     int32 InDistrictNumber)
{
	const TArray<FSoftObjectPath> Candidates =
	    GetCandidateCharacterMeshPaths(InTributeId, InBodyVariant, InDistrictNumber);
	for (const FSoftObjectPath& Candidate : Candidates)
	{
		if (AvailableLongPackageNames.Contains(Candidate.GetLongPackageName()))
		{
			return Candidate;
		}
	}
	return Candidates.IsEmpty() ? FSoftObjectPath(TEXT("/Game/Cornucopia/Character/TutorialTPP.TutorialTPP"))
	                            : Candidates.Last();
}

FLinearColor ATributeCharacter::GetDeterministicSkinColor(int32 InTributeId)
{
	static const FLinearColor SkinPalette[6] = {
	    FLinearColor(0.56f, 0.41f, 0.33f, 1.0f), // Fair warm
	    FLinearColor(0.46f, 0.33f, 0.25f, 1.0f), // Light olive
	    FLinearColor(0.38f, 0.26f, 0.19f, 1.0f), // Medium bronze
	    FLinearColor(0.28f, 0.18f, 0.13f, 1.0f), // Deep chestnut
	    FLinearColor(0.18f, 0.11f, 0.08f, 1.0f), // Rich umber
	    FLinearColor(0.51f, 0.37f, 0.29f, 1.0f), // Warm sand
	};
	const int32 SafeId = FMath::Max(0, InTributeId);
	const int32 District = CornucopiaRoster::ResolveDistrictNumber(SafeId);
	return SkinPalette[(SafeId * 7 + District * 3) % 6];
}

FLinearColor ATributeCharacter::GetDeterministicHairColor(int32 InTributeId)
{
	static const FLinearColor HairPalette[6] = {
	    FLinearColor(0.045f, 0.040f, 0.038f, 1.0f), // Raven charcoal
	    FLinearColor(0.095f, 0.060f, 0.038f, 1.0f), // Espresso brown
	    FLinearColor(0.155f, 0.098f, 0.058f, 1.0f), // Warm chestnut
	    FLinearColor(0.145f, 0.068f, 0.042f, 1.0f), // Dark auburn
	    FLinearColor(0.220f, 0.165f, 0.098f, 1.0f), // Muted sandy blonde
	    FLinearColor(0.072f, 0.064f, 0.056f, 1.0f), // Ash dark brown
	};
	const int32 SafeId = FMath::Max(0, InTributeId);
	const int32 District = CornucopiaRoster::ResolveDistrictNumber(SafeId);
	return HairPalette[(SafeId * 5 + District) % 6];
}

FLinearColor ATributeCharacter::GetDeterministicPlayerDistrictShirtColor(int32 InDistrictNumber)
{
	// Subtle neutral slate-blue / steel-charcoal palette for the player so Ally Green and Enemy Red always pop clearly.
	static const FLinearColor PlayerDistrictTones[4] = {
	    FLinearColor(0.19f, 0.25f, 0.32f, 1.0f), // Tactical slate blue
	    FLinearColor(0.22f, 0.24f, 0.29f, 1.0f), // Gunmetal indigo
	    FLinearColor(0.18f, 0.26f, 0.30f, 1.0f), // Deep steel teal
	    FLinearColor(0.23f, 0.23f, 0.26f, 1.0f), // Graphite tactical
	};
	const int32 SafeDist = FMath::Clamp(InDistrictNumber, 1, CornucopiaRoster::NumDistricts);
	return PlayerDistrictTones[(SafeDist - 1) % 4];
}

void ATributeCharacter::TryHydrateCharacterMesh()
{
	USkeletalMeshComponent* CharMesh = GetMesh();
	if (!CharMesh)
	{
		return;
	}

	// Resolve character mesh in strict priority order:
	//   1. /Game/Cornucopia/Character/Tributes/SKM_Tribute_D{District:02d}_{VariantName} (Male_A..Female_B per
	//   District)
	//   2. /Game/Cornucopia/Character/Tributes/SKM_Tribute_{TributeId:02d} (optional per-tribute override)
	//   3. /Game/Cornucopia/Character/Tributes/SKM_Tribute_{VariantName} (Male_A, Male_B, Female_A, Female_B)
	//   3. Optional locally hydrated GASP mesh (if present on disk and no Blender tribute mesh exists)
	//   4. /Game/Cornucopia/Character/TutorialTPP (default cooked fallback)
	//   5. Editor-only /Engine/Tutorial/.../TutorialTPP fallback if project assets not staged
	FSoftObjectPath SelectedPath;
	USkeletalMesh* LoadedMesh = nullptr;
	bool bSelectedCustomBlender = false;
	bool bSelectedGASP = false;

	const TArray<FSoftObjectPath> Candidates = GetCandidateCharacterMeshPaths(TributeId, BodyVariant, DistrictNumber);
	for (int32 Idx = 0; Idx < Candidates.Num(); ++Idx)
	{
		const FSoftObjectPath& Candidate = Candidates[Idx];
		const bool bIsFallbackMannequin = (Idx == Candidates.Num() - 1);
		const FString PkgName = Candidate.GetLongPackageName();

		// Check locally hydrated GASP right before the TutorialTPP fallback if no custom Blender mesh matched
		if (bIsFallbackMannequin && !LoadedMesh && PreferredGASPSkeletalMeshPath.IsValid())
		{
			const FString GaspPkg = PreferredGASPSkeletalMeshPath.GetLongPackageName();
			if (!GaspPkg.IsEmpty() && FPackageName::DoesPackageExist(GaspPkg))
			{
				if (USkeletalMesh* GASPMesh = Cast<USkeletalMesh>(PreferredGASPSkeletalMeshPath.TryLoad()))
				{
					LoadedMesh = GASPMesh;
					SelectedPath = PreferredGASPSkeletalMeshPath;
					bSelectedGASP = true;
					break;
				}
			}
		}

		if (!PkgName.IsEmpty() && (bIsFallbackMannequin || FPackageName::DoesPackageExist(PkgName)))
		{
			if (USkeletalMesh* CandidateMesh = Cast<USkeletalMesh>(Candidate.TryLoad()))
			{
				LoadedMesh = CandidateMesh;
				SelectedPath = Candidate;
				bSelectedCustomBlender = !bIsFallbackMannequin;
				break;
			}
		}
	}

#if WITH_EDITOR
	if (!LoadedMesh)
	{
		static const FSoftObjectPath EngineMannequinPath(
		    TEXT("/Engine/Tutorial/SubEditors/TutorialAssets/Character/TutorialTPP.TutorialTPP"));
		if (FPackageName::DoesPackageExist(EngineMannequinPath.GetLongPackageName()))
		{
			if (USkeletalMesh* EngineMesh = Cast<USkeletalMesh>(EngineMannequinPath.TryLoad()))
			{
				LoadedMesh = EngineMesh;
				SelectedPath = EngineMannequinPath;
				UE_LOG(
				    LogCornucopia, Log,
				    TEXT(
				        "ATributeCharacter using UE 5.6 Engine TutorialTPP fallback mesh (cooked assets not staged)."));
			}
		}
	}
#endif

	const bool bNeedsMeshSwap = LoadedMesh != nullptr && (CharMesh->GetSkeletalMeshAsset() != LoadedMesh ||
	                                                      ResolvedCharacterMeshPath != SelectedPath);
	if (bNeedsMeshSwap)
	{
		CharMesh->SetSkeletalMesh(LoadedMesh);
		ResolvedCharacterMeshPath = SelectedPath;
		bUsingCustomBlenderMesh = bSelectedCustomBlender;
		bAllianceMaterialsInitialized = false;
		LastAllianceTintState = -1;

		if (bSelectedGASP)
		{
			const FString AnimPkg = PreferredGASPAnimBlueprintClass.GetLongPackageName();
			if (!AnimPkg.IsEmpty() && FPackageName::DoesPackageExist(AnimPkg))
			{
				if (UClass* GASPAnimClass = PreferredGASPAnimBlueprintClass.TryLoadClass<UAnimInstance>())
				{
					CharMesh->SetAnimInstanceClass(GASPAnimClass);
				}
			}
		}
		else
		{
			CharMesh->SetAnimInstanceClass(UTributeAnimInstance::StaticClass());
		}

		UE_LOG(LogCornucopia, Log,
		       TEXT("ATributeCharacter[%d] (D%02d %s) hydrated SkeletalMesh: %s (CustomBlender=%d, Anim=%s, "
		            "hand_r=%d, hand_l=%d)"),
		       TributeId, DistrictNumber, CornucopiaRoster::BodyVariantToString(BodyVariant),
		       *ResolvedCharacterMeshPath.ToString(), bUsingCustomBlenderMesh ? 1 : 0,
		       *GetNameSafe(CharMesh->GetAnimInstance()), CharMesh->DoesSocketExist(FName(TEXT("hand_r"))) ? 1 : 0,
		       CharMesh->DoesSocketExist(FName(TEXT("hand_l"))) ? 1 : 0);
	}

	const bool bHasSkeletalMesh = (CharMesh->GetSkeletalMeshAsset() != nullptr);
	if (FallbackBodyMesh)
	{
		if (!bHasSkeletalMesh)
		{
			UE_LOG(LogCornucopia, Warning,
			       TEXT("ATributeCharacter[%d] falling back to static UDynamicMeshComponent silhouette (no "
			            "SkeletalMesh loaded)."),
			       TributeId);
			BuildFallbackSilhouetteMesh();
			FallbackBodyMesh->SetVisibility(true);
			FallbackBodyMesh->SetHiddenInGame(false);
		}
		else
		{
			FallbackBodyMesh->SetVisibility(false);
			FallbackBodyMesh->SetHiddenInGame(true);
		}
	}

	if (bHasSkeletalMesh)
	{
		if (bUsingCustomBlenderMesh)
		{
			// Sculpted Blender meshes bring their own tailored clothing/hair silhouette; skip blocky mannequin plates
			DestroyTributeUniformAccessories();
		}
		else
		{
			BuildTributeUniformAccessories();
		}
		BuildDistrictJerseyPlates();
		InitializeCharacterAppearanceMaterials();
		UpdateJerseyAndAccessoryTierVisibility();
	}
	else
	{
		DestroyDistrictJerseyPlates();
		DestroyTributeUniformAccessories();
	}

	if (TokenComponent && TokenComponent->HasEquippedToken())
	{
		TokenComponent->RefreshCharmAttachment();
	}
	if (!EquippedWeaponId.IsNone())
	{
		CreateOrUpdateEquippedWeaponVisual();
	}
}

int32 ATributeCharacter::GetUniformAccessoryCount() const
{
	int32 Count = 0;
	if (UniformVestMesh && UniformVestMesh->GetAttachParent() != nullptr)
	{
		++Count;
	}
	if (UniformBeltMesh && UniformBeltMesh->GetAttachParent() != nullptr)
	{
		++Count;
	}
	if (UniformBracerLeftMesh && UniformBracerLeftMesh->GetAttachParent() != nullptr)
	{
		++Count;
	}
	if (UniformBracerRightMesh && UniformBracerRightMesh->GetAttachParent() != nullptr)
	{
		++Count;
	}
	if (UniformHeadgearMesh && UniformHeadgearMesh->GetAttachParent() != nullptr)
	{
		++Count;
	}
	return Count;
}

void ATributeCharacter::DestroyTributeUniformAccessories()
{
	auto DestroyPart = [](TObjectPtr<UDynamicMeshComponent>& Comp)
	{
		if (Comp)
		{
			Comp->DestroyComponent();
			Comp = nullptr;
		}
	};
	DestroyPart(UniformVestMesh);
	DestroyPart(UniformBeltMesh);
	DestroyPart(UniformBracerLeftMesh);
	DestroyPart(UniformBracerRightMesh);
	DestroyPart(UniformHeadgearMesh);
	UniformBaseGearMaterial = nullptr;
	UniformAccentGearMaterial = nullptr;
	BuiltUniformVariantId = INDEX_NONE;
}

void ATributeCharacter::BuildTributeUniformAccessories()
{
	USkeletalMeshComponent* SkelMesh = GetMesh();
	if (!SkelMesh || !SkelMesh->GetSkeletalMeshAsset())
	{
		return;
	}

	const int32 DesiredVariant = (TributeId >= 0) ? (TributeId % 4) : 0;
	if (BuiltUniformVariantId == DesiredVariant && GetUniformAccessoryCount() == 5)
	{
		return;
	}

	DestroyTributeUniformAccessories();
	BuiltUniformVariantId = DesiredVariant;

	// Resolve cooked vertex-color PBR gear material (/Game/Cornucopia/Character/M_TributeGear) with safe fallback
	UMaterialInterface* GearMaster =
	    LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Cornucopia/Character/M_TributeGear.M_TributeGear"));
	if (!GearMaster)
	{
		GearMaster =
		    LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	}

	if (GearMaster)
	{
		UniformBaseGearMaterial = UMaterialInstanceDynamic::Create(GearMaster, this);
		UniformAccentGearMaterial = UMaterialInstanceDynamic::Create(GearMaster, this);
		if (UniformBaseGearMaterial)
		{
			UniformBaseGearMaterial->SetVectorParameterValue(FName(TEXT("TintColor")), FLinearColor::White);
			UniformBaseGearMaterial->SetScalarParameterValue(FName(TEXT("Metallic")), 0.16f);
			UniformBaseGearMaterial->SetScalarParameterValue(FName(TEXT("Roughness")), 0.62f);
		}
		if (UniformAccentGearMaterial)
		{
			// Default slate-gold district piping for player; AI bots tint Green/Red/Grey via UpdateAllianceBodyTint
			const FLinearColor DefaultTrim = IsPlayerControlled() ? FLinearColor(0.32f, 0.44f, 0.56f, 1.0f)
			                                                      : FLinearColor(0.68f, 0.54f, 0.24f, 1.0f);
			UniformAccentGearMaterial->SetVectorParameterValue(FName(TEXT("TintColor")), DefaultTrim);
			UniformAccentGearMaterial->SetScalarParameterValue(FName(TEXT("Metallic")), 0.24f);
			UniformAccentGearMaterial->SetScalarParameterValue(FName(TEXT("Roughness")), 0.48f);
		}
	}

	auto CreateAccessoryPart = [&](const TCHAR* CompName, FName BoneName, float MaxDrawDistCm) -> UDynamicMeshComponent*
	{
		if (SkelMesh->GetBoneIndex(BoneName) == INDEX_NONE)
		{
			return nullptr;
		}
		UDynamicMeshComponent* Part = NewObject<UDynamicMeshComponent>(this, CompName, RF_Transient);
		if (!Part)
		{
			return nullptr;
		}
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetGenerateOverlapEvents(false);
		Part->SetCanEverAffectNavigation(false);
		Part->SetCastShadow(false);
		Part->bCastDynamicShadow = false;
		Part->LDMaxDrawDistance = MaxDrawDistCm;
		Part->SetCachedMaxDrawDistance(MaxDrawDistCm);
		Part->PrimaryComponentTick.bCanEverTick = false;
		Part->PrimaryComponentTick.bStartWithTickEnabled = false;
		Part->RegisterComponent();
		Part->SetComponentTickEnabled(false);
		Part->AttachToComponent(SkelMesh, FAttachmentTransformRules::SnapToTargetNotIncludingScale, BoneName);
		Part->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
		return Part;
	};

	auto InitMesh = [](UE::Geometry::FDynamicMesh3& TargetMesh)
	{
		TargetMesh.EnableAttributes();
		TargetMesh.Attributes()->EnablePrimaryColors();
		TargetMesh.Attributes()->EnableMaterialID();
	};

	// Distinct tactical vertex colors (all shaded cleanly via single-draw-call M_TributeGear!)
	const FVector4f KevlarDark(0.068f, 0.075f, 0.088f, 1.0f);
	const FVector4f VestPanel(0.115f, 0.130f, 0.150f, 1.0f);
	const FVector4f LeatherDark(0.165f, 0.125f, 0.088f, 1.0f);
	const FVector4f Gunmetal(0.320f, 0.345f, 0.380f, 1.0f);
	const FVector4f BrassHardware(0.740f, 0.580f, 0.240f, 1.0f);
	const FVector4f AccentBase(0.92f, 0.92f, 0.92f, 1.0f); // Multiplied by UniformAccentGearMaterial TintColor

	// 1. Tactical Arena Vest + Stand-up Collar / Neck-Guard + Shoulder Straps + Chest Piping (spine_03)
	// TutorialTPP spine_03 local axes: +X = UP, +Y = FORWARD (front chest at Y ~ +14..15.6 cm), +Z = RIGHT
	UniformVestMesh = CreateAccessoryPart(TEXT("TributeUniformVestMesh"), FName(TEXT("spine_03")), 9500.0f);
	if (UniformVestMesh)
	{
		UE::Geometry::FDynamicMesh3 Vest;
		InitMesh(Vest);

		// Sculpted front ballistic chest plate + lower rib flap (outer front sits cleanly at Y = +15.6 cm)
		AppendFallbackBox(Vest, FVector3d(-1.0, 14.3, 0.0), FVector3d(9.6, 1.3, 12.6), VestPanel, 0);
		AppendFallbackBox(Vest, FVector3d(6.2, 14.1, 0.0), FVector3d(3.4, 1.45, 10.6), KevlarDark, 0);
		// Central tactical zipper/placket seam
		AppendFallbackBox(Vest, FVector3d(0.5, 15.65, 0.0), FVector3d(10.0, 0.35, 1.0), KevlarDark, 0);
		// District/alliance chest piping bar & collar accent (Slot 1 -> tinted by alliance!)
		AppendFallbackBox(Vest, FVector3d(7.8, 15.55, 0.0), FVector3d(0.85, 0.35, 11.4), AccentBase, 1);

		// Back ballistic plate + spine harness strip
		AppendFallbackBox(Vest, FVector3d(-0.5, -13.2, 0.0), FVector3d(10.2, 1.3, 12.8), VestPanel, 0);
		AppendFallbackBox(Vest, FVector3d(0.0, -14.55, 0.0), FVector3d(8.6, 0.55, 4.6), KevlarDark, 0);
		AppendFallbackBox(Vest, FVector3d(7.8, -14.5, 0.0), FVector3d(0.95, 0.35, 11.4), AccentBase, 1);

		// Side ribcage straps connecting front and back plates
		AppendFallbackBox(Vest, FVector3d(-3.5, 0.6, -15.6), FVector3d(6.5, 12.8, 1.1), KevlarDark, 0);
		AppendFallbackBox(Vest, FVector3d(-3.5, 0.6, 15.6), FVector3d(6.5, 12.8, 1.1), KevlarDark, 0);

		// Reinforced tactical shoulder straps / epaulettes bridging front to back over clavicles
		AppendFallbackBox(Vest, FVector3d(11.6, 0.4, -12.2), FVector3d(2.0, 13.6, 3.6), KevlarDark, 0);
		AppendFallbackBox(Vest, FVector3d(11.6, 0.4, 12.2), FVector3d(2.0, 13.6, 3.6), KevlarDark, 0);
		AppendFallbackBox(Vest, FVector3d(13.65, 0.4, -12.6), FVector3d(0.45, 7.6, 2.2), AccentBase, 1);
		AppendFallbackBox(Vest, FVector3d(13.65, 0.4, 12.6), FVector3d(0.45, 7.6, 2.2), AccentBase, 1);

		// High stand-up tactical jacket collar & neck-guard closing bare mannequin neck gap cleanly
		AppendHollowBandX(Vest, 10.6, 16.4, 8.2, 8.6, 10.2, 10.6, 12, 0.4, 0.0, KevlarDark, 0,
		                  /*OpenFrontArcYThreshold=*/8.2);
		AppendHollowBandX(Vest, 15.6, 16.6, 8.4, 8.8, 10.45, 10.85, 12, 0.4, 0.0, AccentBase, 1,
		                  /*OpenFrontArcYThreshold=*/8.2);

		UniformVestMesh->SetMesh(MoveTemp(Vest));
		if (UniformBaseGearMaterial)
		{
			UniformVestMesh->SetMaterial(0, UniformBaseGearMaterial);
		}
		if (UniformAccentGearMaterial)
		{
			UniformVestMesh->SetMaterial(1, UniformAccentGearMaterial);
		}
	}

	// 2. Utility Belt, Metallic Buckle, Hip Pouches & Rear Survival Pack (pelvis)
	// TutorialTPP pelvis local axes: +X = UP, +Y = FORWARD, +Z = RIGHT
	UniformBeltMesh = CreateAccessoryPart(TEXT("TributeUniformBeltMesh"), FName(TEXT("pelvis")), 9000.0f);
	if (UniformBeltMesh)
	{
		UE::Geometry::FDynamicMesh3 Belt;
		InitMesh(Belt);

		// Contoured waist utility belt ring
		AppendHollowBandX(Belt, 2.5, 7.6, 12.2, 16.8, 13.8, 18.4, 12, 0.2, 0.0, LeatherDark, 0);
		// Brushed metallic front belt buckle
		AppendFallbackBox(Belt, FVector3d(5.0, 14.35, 0.0), FVector3d(2.8, 0.9, 3.6), BrassHardware, 0);
		AppendFallbackBox(Belt, FVector3d(5.0, 14.75, 0.0), FVector3d(1.6, 0.45, 2.2), Gunmetal, 0);
		// Left & right hip utility pouches (positioned slightly rearward at Y = -2.8 so front-hip belt tokens sit
		// clear)
		AppendFallbackBox(Belt, FVector3d(3.4, -2.8, -19.2), FVector3d(4.4, 4.5, 2.2), KevlarDark, 0);
		AppendFallbackBox(Belt, FVector3d(6.8, -2.8, -19.5), FVector3d(1.2, 4.3, 2.0), LeatherDark, 0);
		AppendFallbackBox(Belt, FVector3d(3.4, -2.8, 19.2), FVector3d(4.4, 4.5, 2.2), KevlarDark, 0);
		AppendFallbackBox(Belt, FVector3d(6.8, -2.8, 19.5), FVector3d(1.2, 4.3, 2.0), LeatherDark, 0);
		// Rear compact survival pouch / canteen pack
		AppendFallbackBox(Belt, FVector3d(4.6, -15.2, 0.0), FVector3d(4.8, 2.8, 7.4), KevlarDark, 0);
		AppendFallbackBox(Belt, FVector3d(7.8, -15.6, 0.0), FVector3d(1.3, 2.6, 6.8), LeatherDark, 0);
		AppendFallbackBox(Belt, FVector3d(4.8, -17.9, -3.2), FVector3d(1.6, 0.45, 0.9), BrassHardware, 0);
		AppendFallbackBox(Belt, FVector3d(4.8, -17.9, 3.2), FVector3d(1.6, 0.45, 0.9), BrassHardware, 0);

		UniformBeltMesh->SetMesh(MoveTemp(Belt));
		if (UniformBaseGearMaterial)
		{
			UniformBeltMesh->SetMaterial(0, UniformBaseGearMaterial);
		}
	}

	// 3. Left Forearm Bracer (lowerarm_l: +X runs elbow 0 -> wrist +31.26 cm; leaves wrist 25..30 cm clear for tokens)
	UniformBracerLeftMesh = CreateAccessoryPart(TEXT("TributeUniformBracerL"), FName(TEXT("lowerarm_l")), 5500.0f);
	if (UniformBracerLeftMesh)
	{
		UE::Geometry::FDynamicMesh3 BracerL;
		InitMesh(BracerL);
		AppendTaperedTubeX(BracerL, 9.5, 22.8, 5.7, 5.7, 4.8, 4.8, 10, 0.0, 0.0, KevlarDark, 0, /*bCapEnds=*/false);
		AppendHollowBandX(BracerL, 11.2, 13.0, 5.4, 5.4, 6.05, 6.05, 10, 0.0, 0.0, LeatherDark, 0);
		AppendHollowBandX(BracerL, 19.4, 21.2, 4.8, 4.8, 5.45, 5.45, 10, 0.0, 0.0, LeatherDark, 0);
		AppendFallbackBox(BracerL, FVector3d(16.0, 0.0, 5.45), FVector3d(5.2, 1.8, 0.75), Gunmetal, 0);

		UniformBracerLeftMesh->SetMesh(MoveTemp(BracerL));
		if (UniformBaseGearMaterial)
		{
			UniformBracerLeftMesh->SetMaterial(0, UniformBaseGearMaterial);
		}
	}

	// 4. Right Forearm Bracer (lowerarm_r: -X runs elbow 0 -> wrist -31.26 cm on TutorialTPP!)
	UniformBracerRightMesh = CreateAccessoryPart(TEXT("TributeUniformBracerR"), FName(TEXT("lowerarm_r")), 5500.0f);
	if (UniformBracerRightMesh)
	{
		UE::Geometry::FDynamicMesh3 BracerR;
		InitMesh(BracerR);
		AppendTaperedTubeX(BracerR, -9.5, -22.8, 5.7, 5.7, 4.8, 4.8, 10, 0.0, 0.0, KevlarDark, 0, /*bCapEnds=*/false);
		AppendHollowBandX(BracerR, -13.0, -11.2, 5.4, 5.4, 6.05, 6.05, 10, 0.0, 0.0, LeatherDark, 0);
		AppendHollowBandX(BracerR, -21.2, -19.4, 4.8, 4.8, 5.45, 5.45, 10, 0.0, 0.0, LeatherDark, 0);
		AppendFallbackBox(BracerR, FVector3d(-16.0, 0.0, -5.45), FVector3d(5.2, 1.8, 0.75), Gunmetal, 0);

		UniformBracerRightMesh->SetMesh(MoveTemp(BracerR));
		if (UniformBaseGearMaterial)
		{
			UniformBracerRightMesh->SetMaterial(0, UniformBaseGearMaterial);
		}
	}

	// 5. Sculpted Head / Hair / Arena Visor & Comm-Band Accent (head: +X = UP, +Y = FORWARD, +Z = RIGHT)
	UniformHeadgearMesh = CreateAccessoryPart(TEXT("TributeUniformHeadgear"), FName(TEXT("head")), 9000.0f);
	if (UniformHeadgearMesh)
	{
		UE::Geometry::FDynamicMesh3 Headgear;
		InitMesh(Headgear);

		// Deterministic per-tribute hair tone (matches multi-slot Mat_Hair & M_TributeCharacter HairColor)
		const FLinearColor DetHair = GetDeterministicHairColor(TributeId);
		const FVector4f HairCol(DetHair.R, DetHair.G, DetHair.B, 1.0f);

		// Contoured layered hair/crown silhouette capping upper and rear cranium (eliminates bare bald mannequin)
		AppendFallbackBox(Headgear, FVector3d(15.6, -1.2, 0.0), FVector3d(3.2, 10.6, 9.8), HairCol, 0);
		AppendFallbackBox(Headgear, FVector3d(18.0, -1.6, 0.0), FVector3d(1.6, 8.6, 8.0), HairCol, 0);
		AppendFallbackBox(Headgear, FVector3d(10.0, -9.2, 0.0), FVector3d(6.8, 3.0, 9.4), HairCol, 0);
		AppendFallbackBox(Headgear, FVector3d(11.6, -2.6, -9.8), FVector3d(4.8, 6.8, 1.4), HairCol, 0);
		AppendFallbackBox(Headgear, FVector3d(11.6, -2.6, 9.8), FVector3d(4.8, 6.8, 1.4), HairCol, 0);

		if (DesiredVariant == 0)
		{
			// Variant 0 (Player / District Classic): Swept fringe + tactical arena brow band & ear transceiver
			AppendFallbackBox(Headgear, FVector3d(14.8, 8.6, -1.5), FVector3d(2.0, 2.6, 7.6), HairCol, 0);
			AppendHollowBandX(Headgear, 12.2, 14.0, 9.8, 9.4, 11.2, 10.8, 12, -0.4, 0.0, KevlarDark, 0);
			AppendFallbackBox(Headgear, FVector3d(8.6, 0.5, -10.8), FVector3d(2.2, 2.6, 1.3), Gunmetal, 0);
			AppendFallbackBox(Headgear, FVector3d(8.6, 3.2, -10.4), FVector3d(0.6, 2.8, 0.5), BrassHardware, 0);
		}
		else if (DesiredVariant == 1)
		{
			// Variant 1: Tactical low-profile arena cap brim + twin ear comms
			AppendFallbackBox(Headgear, FVector3d(13.2, 11.4, 0.0), FVector3d(0.85, 4.4, 8.8), KevlarDark, 0);
			AppendHollowBandX(Headgear, 12.6, 14.6, 9.8, 9.4, 11.3, 10.9, 12, -0.4, 0.0, KevlarDark, 0);
			AppendFallbackBox(Headgear, FVector3d(8.8, 0.2, -10.7), FVector3d(2.0, 2.2, 1.1), Gunmetal, 0);
			AppendFallbackBox(Headgear, FVector3d(8.8, 0.2, 10.7), FVector3d(2.0, 2.2, 1.1), Gunmetal, 0);
		}
		else if (DesiredVariant == 2)
		{
			// Variant 2: Swept ponytail / tactical knot at nape + brushed metallic headband
			AppendFallbackBox(Headgear, FVector3d(7.5, -13.0, 0.0), FVector3d(4.4, 2.8, 3.0), HairCol, 0);
			AppendFallbackBox(Headgear, FVector3d(3.2, -14.2, 0.0), FVector3d(3.6, 1.8, 2.1), HairCol, 0);
			AppendHollowBandX(Headgear, 13.0, 14.4, 9.8, 9.4, 11.0, 10.6, 12, -0.4, 0.0, BrassHardware, 0);
		}
		else
		{
			// Variant 3: Tactical ranger cowl-hood rim + brow visor strip
			AppendFallbackBox(Headgear, FVector3d(15.2, -2.5, 0.0), FVector3d(3.8, 11.8, 11.2), KevlarDark, 0);
			AppendFallbackBox(Headgear, FVector3d(9.5, -10.8, 0.0), FVector3d(7.6, 2.6, 10.8), KevlarDark, 0);
			AppendFallbackBox(Headgear, FVector3d(12.2, 9.8, 0.0), FVector3d(1.2, 2.2, 8.8), Gunmetal, 0);
		}

		UniformHeadgearMesh->SetMesh(MoveTemp(Headgear));
		if (UniformBaseGearMaterial)
		{
			UniformHeadgearMesh->SetMaterial(0, UniformBaseGearMaterial);
		}
	}

	UE_LOG(LogCornucopia, Verbose,
	       TEXT("ATributeCharacter[%d] built %d bone-attached tactical uniform accessories (Variant=%d)."), TributeId,
	       GetUniformAccessoryCount(), DesiredVariant);
}

bool ATributeCharacter::HasDistrictJerseyPlates() const
{
	return DistrictJerseyBackMesh != nullptr && DistrictJerseyBackMesh->GetAttachParent() != nullptr &&
	       DistrictJerseyFrontMesh != nullptr && DistrictJerseyFrontMesh->GetAttachParent() != nullptr;
}

void ATributeCharacter::DestroyDistrictJerseyPlates()
{
	if (DistrictJerseyBackMesh)
	{
		// Rename dying component to a unique name so immediate rebuild avoids UObject overwrite cleanup.
		DistrictJerseyBackMesh->Rename(
		    *MakeUniqueObjectName(this, UDynamicMeshComponent::StaticClass(), TEXT("DistrictJerseyBackMesh_Old"))
		         .ToString(),
		    this, REN_DontCreateRedirectors | REN_NonTransactional);
		DistrictJerseyBackMesh->DestroyComponent();
		DistrictJerseyBackMesh = nullptr;
	}
	if (DistrictJerseyFrontMesh)
	{
		DistrictJerseyFrontMesh->Rename(
		    *MakeUniqueObjectName(this, UDynamicMeshComponent::StaticClass(), TEXT("DistrictJerseyFrontMesh_Old"))
		         .ToString(),
		    this, REN_DontCreateRedirectors | REN_NonTransactional);
		DistrictJerseyFrontMesh->DestroyComponent();
		DistrictJerseyFrontMesh = nullptr;
	}
	BuiltJerseyDistrictNumber = INDEX_NONE;
	bBuiltJerseyForCustomMesh = false;
}

void ATributeCharacter::BuildDistrictJerseyPlates()
{
	USkeletalMeshComponent* SkelMesh = GetMesh();
	if (!SkelMesh || !SkelMesh->GetSkeletalMeshAsset())
	{
		return;
	}

	const FName SpineBone(TEXT("spine_03"));
	if (SkelMesh->GetBoneIndex(SpineBone) == INDEX_NONE)
	{
		return;
	}

	const int32 ClampedDistrict = FMath::Clamp(DistrictNumber, 1, CornucopiaRoster::NumDistricts);
	if (BuiltJerseyDistrictNumber == ClampedDistrict && bBuiltJerseyForCustomMesh == bUsingCustomBlenderMesh &&
	    HasDistrictJerseyPlates())
	{
		return;
	}

	DestroyDistrictJerseyPlates();
	BuiltJerseyDistrictNumber = ClampedDistrict;
	bBuiltJerseyForCustomMesh = bUsingCustomBlenderMesh;

	// Ensure cooked PBR gear materials exist (shared with uniform accessories, or created standalone for custom Blender
	// meshes)
	if (!UniformBaseGearMaterial || !UniformAccentGearMaterial)
	{
		UMaterialInterface* GearMaster =
		    LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Cornucopia/Character/M_TributeGear.M_TributeGear"));
		if (!GearMaster)
		{
			GearMaster = LoadObject<UMaterialInterface>(
			    nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		}
		if (GearMaster)
		{
			if (!UniformBaseGearMaterial)
			{
				UniformBaseGearMaterial = UMaterialInstanceDynamic::Create(GearMaster, this);
				if (UniformBaseGearMaterial)
				{
					UniformBaseGearMaterial->SetVectorParameterValue(FName(TEXT("TintColor")), FLinearColor::White);
					UniformBaseGearMaterial->SetScalarParameterValue(FName(TEXT("Metallic")), 0.14f);
					UniformBaseGearMaterial->SetScalarParameterValue(FName(TEXT("Roughness")), 0.62f);
				}
			}
			if (!UniformAccentGearMaterial)
			{
				UniformAccentGearMaterial = UMaterialInstanceDynamic::Create(GearMaster, this);
				if (UniformAccentGearMaterial)
				{
					const FLinearColor DefaultTrim = IsPlayerControlled() ? FLinearColor(0.32f, 0.44f, 0.56f, 1.0f)
					                                                      : FLinearColor(0.68f, 0.54f, 0.24f, 1.0f);
					UniformAccentGearMaterial->SetVectorParameterValue(FName(TEXT("TintColor")), DefaultTrim);
					UniformAccentGearMaterial->SetScalarParameterValue(FName(TEXT("Metallic")), 0.24f);
					UniformAccentGearMaterial->SetScalarParameterValue(FName(TEXT("Roughness")), 0.48f);
				}
			}
		}
	}

	auto CreateJerseyComp = [&](const TCHAR* CompName, float MaxDrawDistCm) -> UDynamicMeshComponent*
	{
		UDynamicMeshComponent* Comp = NewObject<UDynamicMeshComponent>(this, CompName, RF_Transient);
		if (!Comp)
		{
			return nullptr;
		}
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetGenerateOverlapEvents(false);
		Comp->SetCanEverAffectNavigation(false);
		Comp->SetCastShadow(false);
		Comp->bCastDynamicShadow = false;
		Comp->LDMaxDrawDistance = MaxDrawDistCm;
		Comp->SetCachedMaxDrawDistance(MaxDrawDistCm);
		Comp->PrimaryComponentTick.bCanEverTick = false;
		Comp->PrimaryComponentTick.bStartWithTickEnabled = false;
		Comp->RegisterComponent();
		Comp->SetComponentTickEnabled(false);
		Comp->AttachToComponent(SkelMesh, FAttachmentTransformRules::SnapToTargetNotIncludingScale, SpineBone);
		Comp->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
		return Comp;
	};

	auto InitJerseyMesh = [](UE::Geometry::FDynamicMesh3& TargetMesh)
	{
		TargetMesh.EnableAttributes();
		TargetMesh.Attributes()->EnablePrimaryColors();
		TargetMesh.Attributes()->EnableMaterialID();
	};

	const int32 TensDigit = ClampedDistrict / 10;
	const int32 OnesDigit = ClampedDistrict % 10;

	const FVector4f PlateObsidian(0.032f, 0.036f, 0.044f, 1.0f);
	const FVector4f NumeralIvory(0.970f, 0.970f, 0.945f, 1.0f);
	const FVector4f TrimBase(0.920f, 0.920f, 0.920f, 1.0f);

	// 1. Prominent Back Upper-Torso District Jersey Plate (01..12) on spine_03 rear (-Y)
	// Seated flush against the MPFB2 torso surface (male ~11.8 cm, female ~10.8 cm) with zero floating gap.
	const bool bIsFemaleBody =
	    (BodyVariant == ETributeBodyVariant::Female_A || BodyVariant == ETributeBodyVariant::Female_B);
	const double BackPlateY = bUsingCustomBlenderMesh ? (bIsFemaleBody ? -10.35 : -11.20) : -15.36;
	const double BackDigitY = BackPlateY - 0.24;
	DistrictJerseyBackMesh = CreateJerseyComp(TEXT("DistrictJerseyBackMesh"), 6500.0f);
	if (DistrictJerseyBackMesh)
	{
		UE::Geometry::FDynamicMesh3 BackMesh;
		InitJerseyMesh(BackMesh);

		// Compact high-contrast backing plate seated flush against thoracic back (height=10.8 cm, width=15.2 cm)
		AppendFallbackBox(BackMesh, FVector3d(0.5, BackPlateY, 0.0), FVector3d(5.4, 0.12, 7.6), PlateObsidian, 0);
		// Thin accent top & bottom border bars (Slot 1 -> player district / ally green / enemy red)
		AppendFallbackBox(BackMesh, FVector3d(5.70, BackPlateY - 0.06, 0.0), FVector3d(0.28, 0.10, 7.65), TrimBase, 1);
		AppendFallbackBox(BackMesh, FVector3d(-4.70, BackPlateY - 0.06, 0.0), FVector3d(0.28, 0.10, 7.65), TrimBase, 1);

		// Bold athletic numerals: viewer looking at BACK sees -Z on LEFT (Tens) and +Z on RIGHT (Ones)
		AppendJerseyDigitMesh(BackMesh, TensDigit, 0.5, BackDigitY, -3.55, 1.18, 1.14, 0.14, +1.0, NumeralIvory, 0);
		AppendJerseyDigitMesh(BackMesh, OnesDigit, 0.5, BackDigitY, +3.55, 1.18, 1.14, 0.14, +1.0, NumeralIvory, 0);

		DistrictJerseyBackMesh->SetMesh(MoveTemp(BackMesh));
		if (UniformBaseGearMaterial)
		{
			DistrictJerseyBackMesh->SetMaterial(0, UniformBaseGearMaterial);
		}
		if (UniformAccentGearMaterial)
		{
			DistrictJerseyBackMesh->SetMaterial(1, UniformAccentGearMaterial);
		}
	}

	// 2. Crisp Smaller Front Chest District Badge (01..12) on spine_03 lower-left chest (+Y)
	// Seated flush on MPFB2 chest surface (male ~12.1 cm, female ~11.2 cm).
	const double FrontPlateY = bUsingCustomBlenderMesh ? (bIsFemaleBody ? 11.25 : 12.15) : 16.02;
	const double FrontDigitY = FrontPlateY + 0.24;
	const double FrontCenterX = -2.2;
	const double FrontCenterZ = -6.2;
	DistrictJerseyFrontMesh = CreateJerseyComp(TEXT("DistrictJerseyFrontMesh"), 4200.0f);
	if (DistrictJerseyFrontMesh)
	{
		UE::Geometry::FDynamicMesh3 FrontMesh;
		InitJerseyMesh(FrontMesh);

		AppendFallbackBox(FrontMesh, FVector3d(FrontCenterX, FrontPlateY, FrontCenterZ), FVector3d(2.25, 0.13, 3.35),
		                  PlateObsidian, 0);
		AppendFallbackBox(FrontMesh, FVector3d(FrontCenterX + 2.15, FrontPlateY + 0.06, FrontCenterZ),
		                  FVector3d(0.18, 0.11, 3.38), TrimBase, 1);
		AppendFallbackBox(FrontMesh, FVector3d(FrontCenterX - 2.15, FrontPlateY + 0.06, FrontCenterZ),
		                  FVector3d(0.18, 0.11, 3.38), TrimBase, 1);

		// Viewer looking at FRONT sees +Z on LEFT (Tens) and -Z on RIGHT (Ones) -> LeftToRightZSign = -1.0
		AppendJerseyDigitMesh(FrontMesh, TensDigit, FrontCenterX, FrontDigitY, FrontCenterZ + 1.48, 0.48, 0.46, 0.13,
		                      -1.0, NumeralIvory, 0);
		AppendJerseyDigitMesh(FrontMesh, OnesDigit, FrontCenterX, FrontDigitY, FrontCenterZ - 1.48, 0.48, 0.46, 0.13,
		                      -1.0, NumeralIvory, 0);

		DistrictJerseyFrontMesh->SetMesh(MoveTemp(FrontMesh));
		if (UniformBaseGearMaterial)
		{
			DistrictJerseyFrontMesh->SetMaterial(0, UniformBaseGearMaterial);
		}
		if (UniformAccentGearMaterial)
		{
			DistrictJerseyFrontMesh->SetMaterial(1, UniformAccentGearMaterial);
		}
	}

	UpdateJerseyAndAccessoryTierVisibility();
}

void ATributeCharacter::UpdateJerseyAndAccessoryTierVisibility()
{
	bool bHasBakedAI3DUniform = bUsingCustomBlenderMesh;
	if (!bHasBakedAI3DUniform)
	{
		if (USkeletalMeshComponent* CharMesh = GetMesh())
		{
			if (const USkeletalMesh* SkelAsset = CharMesh->GetSkeletalMeshAsset())
			{
				const FString AssetName = SkelAsset->GetName();
				const TArray<FSkeletalMaterial>& SkelMats = SkelAsset->GetMaterials();
				if (AssetName.StartsWith(TEXT("SKM_Tribute_D")) ||
				    (SkelMats.Num() > 0 && SkelMats[0].MaterialSlotName.ToString().StartsWith(TEXT("MI_Tribute_"))))
				{
					bHasBakedAI3DUniform = true;
				}
			}
		}
	}

	const bool bVisible =
	    (CurrentAISignificanceTier != EAISignificanceTier::Tier2_AbstractedOffscreen) && !bHasBakedAI3DUniform;
	auto ApplyVis = [bVisible](UDynamicMeshComponent* Comp)
	{
		if (Comp)
		{
			Comp->SetVisibility(bVisible, false);
			Comp->SetHiddenInGame(!bVisible, false);
		}
	};

	ApplyVis(DistrictJerseyBackMesh);
	ApplyVis(DistrictJerseyFrontMesh);
	ApplyVis(UniformVestMesh);
	ApplyVis(UniformBeltMesh);
	ApplyVis(UniformBracerLeftMesh);
	ApplyVis(UniformBracerRightMesh);
	ApplyVis(UniformHeadgearMesh);
}

void ATributeCharacter::SetAISignificanceTier(EAISignificanceTier NewTier)
{
	if (CurrentAISignificanceTier == NewTier)
	{
		return;
	}
	CurrentAISignificanceTier = NewTier;
	UpdateJerseyAndAccessoryTierVisibility();
}

void ATributeCharacter::InitializeCharacterAppearanceMaterials()
{
	USkeletalMeshComponent* CharMesh = GetMesh();
	if (!CharMesh || !CharMesh->GetSkeletalMeshAsset())
	{
		return;
	}

	bAllianceMaterialsInitialized = true;
	AllianceTintMaterials.Reset();
	AllianceTintParamNames.Reset();
	LastAllianceTintState = -1;

	const FLinearColor SkinCol = GetDeterministicSkinColor(TributeId);
	const FLinearColor HairCol = GetDeterministicHairColor(TributeId);
	const FLinearColor PantsCol(0.052f, 0.058f, 0.066f, 1.0f);
	const FLinearColor PlayerShirtCol = GetDeterministicPlayerDistrictShirtColor(DistrictNumber);
	const FLinearColor PlayerTrimCol(0.68f, 0.54f, 0.26f, 1.0f);
	const bool bLocalPlayer = !bIsAISimulatedTribute && IsPlayerControlled();

	const int32 NumMats = CharMesh->GetNumMaterials();
	const TArray<FName> SlotNames = CharMesh->GetMaterialSlotNames();
	bool bFoundAllianceTarget = false;
	bool bHasBakedPBRMaterial = false;
	bool bHasMultiSlotCharacterMat = false;

	for (int32 Slot = 0; Slot < NumMats; ++Slot)
	{
		UMaterialInterface* RawMat = CharMesh->GetMaterial(Slot);
		const FString SlotStr = SlotNames.IsValidIndex(Slot) ? SlotNames[Slot].ToString() : FString();
		const FString RawMatStr = RawMat ? RawMat->GetName() : FString();
		const FString PreCombined = SlotStr + TEXT("_") + RawMatStr;

		// Preserve baked photoreal PBR materials (D01-D04 AI-3D MI_Tribute_* / M_TributeBakedPBR) untouched:
		// never replace their BaseColor texture or wipe them with flat tint/BasicShapeMaterial.
		if (PreCombined.Contains(TEXT("MI_Tribute_"), ESearchCase::IgnoreCase) ||
		    PreCombined.Contains(TEXT("TributeBakedPBR"), ESearchCase::IgnoreCase))
		{
			bHasBakedPBRMaterial = true;
			continue;
		}

		UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(RawMat);
		if (!MID)
		{
			MID = CharMesh->CreateAndSetMaterialInstanceDynamic(Slot);
		}
		if (!MID)
		{
			continue;
		}

		const UMaterialInterface* ParentMat = MID->Parent;
		const FString MatStr = ParentMat ? ParentMat->GetName() : FString();
		const FString CombinedName = SlotStr + TEXT("_") + MatStr;

		if (CombinedName.Contains(TEXT("MI_Tribute_"), ESearchCase::IgnoreCase) ||
		    CombinedName.Contains(TEXT("TributeBakedPBR"), ESearchCase::IgnoreCase))
		{
			bHasBakedPBRMaterial = true;
			continue;
		}

		TArray<FMaterialParameterInfo> VecParams;
		TArray<FGuid> VecIds;
		MID->GetAllVectorParameterInfo(VecParams, VecIds);

		auto FindParam = [&](const TCHAR* ExactName, FName& OutName) -> bool
		{
			for (const FMaterialParameterInfo& Info : VecParams)
			{
				if (Info.Name.ToString().Equals(ExactName, ESearchCase::IgnoreCase))
				{
					OutName = Info.Name;
					return true;
				}
			}
			return false;
		};

		// Multi-slot PBR discrimination:
		//  - Mat_Skin / Mat_Hair / Mat_PantsBoots stay natural & deterministic (NEVER turned neon Red/Green)
		//  - Mat_Shirt / Mat_Trim / M_TributeCharacter BodyColor drive crisp Player/Ally/Enemy readability
		if (CombinedName.Contains(TEXT("EyeWhite"), ESearchCase::IgnoreCase))
		{
			bHasMultiSlotCharacterMat = true;
			FName ParamName;
			if (FindParam(TEXT("BaseColor"), ParamName))
			{
				// Natural ACES linear sclera albedo (prevents glowing/blown-out eye whites)
				MID->SetVectorParameterValue(ParamName, FLinearColor(0.58f, 0.56f, 0.53f, 1.0f));
			}
			continue;
		}

		if (CombinedName.Contains(TEXT("EyeIris"), ESearchCase::IgnoreCase) ||
		    CombinedName.Contains(TEXT("Iris"), ESearchCase::IgnoreCase))
		{
			bHasMultiSlotCharacterMat = true;
			// Realistic linear-space iris albedos (0.03..0.16) so eyes never glow yellow/neon under ACES
			static const FLinearColor EyePalette[] = {
			    FLinearColor(0.035f, 0.095f, 0.055f, 1.0f), // Forest Green
			    FLinearColor(0.032f, 0.082f, 0.155f, 1.0f), // Deep Steel Blue
			    FLinearColor(0.095f, 0.062f, 0.024f, 1.0f), // Warm Hazel
			    FLinearColor(0.110f, 0.065f, 0.022f, 1.0f), // Rich Amber Brown
			    FLinearColor(0.065f, 0.032f, 0.014f, 1.0f), // Chestnut Brown
			    FLinearColor(0.058f, 0.105f, 0.145f, 1.0f), // Slate Blue
			    FLinearColor(0.078f, 0.088f, 0.098f, 1.0f), // Storm Gray
			    FLinearColor(0.042f, 0.022f, 0.010f, 1.0f), // Deep Espresso
			};
			const int32 EyeIdx = FMath::Abs(TributeId * 7 + DistrictNumber * 3) % UE_ARRAY_COUNT(EyePalette);
			FName ParamName;
			if (FindParam(TEXT("BaseColor"), ParamName))
			{
				MID->SetVectorParameterValue(ParamName, EyePalette[EyeIdx]);
			}
			continue;
		}

		if (CombinedName.Contains(TEXT("Skin"), ESearchCase::IgnoreCase))
		{
			bHasMultiSlotCharacterMat = true;
			FName ParamName;
			if (FindParam(TEXT("BaseColor"), ParamName) || FindParam(TEXT("SkinColor"), ParamName))
			{
				MID->SetVectorParameterValue(ParamName, SkinCol);
			}
			continue;
		}

		if (CombinedName.Contains(TEXT("Hair"), ESearchCase::IgnoreCase))
		{
			bHasMultiSlotCharacterMat = true;
			FName ParamName;
			if (FindParam(TEXT("BaseColor"), ParamName) || FindParam(TEXT("HairColor"), ParamName))
			{
				MID->SetVectorParameterValue(ParamName, HairCol);
			}
			continue;
		}

		if (CombinedName.Contains(TEXT("Pants"), ESearchCase::IgnoreCase) ||
		    CombinedName.Contains(TEXT("Boot"), ESearchCase::IgnoreCase))
		{
			bHasMultiSlotCharacterMat = true;
			FName ParamName;
			if (FindParam(TEXT("BaseColor"), ParamName) || FindParam(TEXT("UndersuitColor"), ParamName))
			{
				MID->SetVectorParameterValue(ParamName, PantsCol);
			}
			continue;
		}

		// Apply deterministic SkinColor & HairColor on unified M_TributeCharacter (TutorialTPP single-slot fallback)
		FName UnifiedSkinParam;
		if (FindParam(TEXT("SkinColor"), UnifiedSkinParam))
		{
			MID->SetVectorParameterValue(UnifiedSkinParam, SkinCol);
		}
		FName UnifiedHairParam;
		if (FindParam(TEXT("HairColor"), UnifiedHairParam))
		{
			MID->SetVectorParameterValue(UnifiedHairParam, HairCol);
		}

		// Identify primary Shirt / Trim / BodyColor parameter for player neutral or bot alliance tinting
		FName ChosenParam = NAME_None;
		if (!FindParam(TEXT("BodyColor"), ChosenParam))
		{
			for (const FMaterialParameterInfo& Info : VecParams)
			{
				const FString ParamStr = Info.Name.ToString();
				if (ParamStr.Contains(TEXT("Color")) || ParamStr.Contains(TEXT("Tint")))
				{
					if (!ParamStr.Equals(TEXT("SkinColor"), ESearchCase::IgnoreCase) &&
					    !ParamStr.Equals(TEXT("HairColor"), ESearchCase::IgnoreCase) &&
					    !ParamStr.Equals(TEXT("UndersuitColor"), ESearchCase::IgnoreCase))
					{
						ChosenParam = Info.Name;
						break;
					}
				}
			}
		}

		if (!ChosenParam.IsNone())
		{
			const bool bIsTrimSlot = CombinedName.Contains(TEXT("Trim"), ESearchCase::IgnoreCase);
			if (CombinedName.Contains(TEXT("Shirt"), ESearchCase::IgnoreCase) || bIsTrimSlot)
			{
				bHasMultiSlotCharacterMat = true;
			}
			// Apply authentic District shirt & trim colors to all Tributes (no flat red enemy t-shirts)
			MID->SetVectorParameterValue(ChosenParam, bIsTrimSlot ? PlayerTrimCol : PlayerShirtCol);
			if (!bUsingCustomBlenderMesh)
			{
				AllianceTintMaterials.Add(MID);
				AllianceTintParamNames.Add(ChosenParam);
			}
			bFoundAllianceTarget = true;
		}
	}

	// Never overwrite a baked PBR tribute mesh (D01-D04) or multi-slot custom tribute (D05-D12)
	// with /Engine/BasicShapes/BasicShapeMaterial.
	if (!bFoundAllianceTarget && !bHasBakedPBRMaterial && !bHasMultiSlotCharacterMat && !bUsingCustomBlenderMesh &&
	    NumMats > 0)
	{
		if (UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(
		        nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
		{
			const UMaterial* ParentMat = BaseMat->GetMaterial();
			if (ParentMat && ParentMat->GetUsageByFlag(MATUSAGE_SkeletalMesh))
			{
				if (UMaterialInstanceDynamic* BodyMID = UMaterialInstanceDynamic::Create(BaseMat, this))
				{
					CharMesh->SetMaterial(0, BodyMID);
					AllianceTintMaterials.Add(BodyMID);
					AllianceTintParamNames.Add(FName(TEXT("Color")));
				}
			}
		}
	}

	if (!bLocalPlayer && bIsAISimulatedTribute)
	{
		AllianceTintRefreshCooldown = 0.0f;
		UpdateAllianceBodyTint(0.0f);
	}
}

bool ATributeCharacter::EditorRetargetStagedCharacterAssets(USkeletalMesh* InMesh, USkeleton* InSkeleton,
                                                            UPhysicsAsset* InPhysicsAsset,
                                                            const TArray<UAnimSequence*>& InAnimations,
                                                            UMaterialInterface* InMaterial)
{
#if WITH_EDITOR
	if (!InMesh || !InSkeleton || !InPhysicsAsset)
	{
		return false;
	}

	InMesh->Modify();
	InSkeleton->Modify();
	InPhysicsAsset->Modify();

	InMesh->SetSkeleton(InSkeleton);
	InMesh->SetPhysicsAsset(InPhysicsAsset);
	InMesh->SetShadowPhysicsAsset(nullptr);
	InMesh->SetPostProcessAnimBlueprint(nullptr);

	if (InMaterial)
	{
		TArray<FSkeletalMaterial>& MeshMaterials = InMesh->GetMaterials();
		if (MeshMaterials.IsEmpty())
		{
			MeshMaterials.Add(FSkeletalMaterial(InMaterial, true, false, FName(TEXT("M_TributeCharacter"))));
		}
		else
		{
			for (FSkeletalMaterial& MatSlot : MeshMaterials)
			{
				MatSlot.MaterialInterface = InMaterial;
			}
		}
	}

	InSkeleton->SetPreviewMesh(InMesh);
	InPhysicsAsset->PreviewSkeletalMesh = InMesh;

	for (UAnimSequence* Anim : InAnimations)
	{
		if (Anim)
		{
			Anim->Modify();
			Anim->SetSkeleton(InSkeleton);
			Anim->SetPreviewMesh(InMesh);
			Anim->PostEditChange();
			Anim->MarkPackageDirty();
		}
	}

	InSkeleton->MarkPackageDirty();
	InPhysicsAsset->PostEditChange();
	InPhysicsAsset->MarkPackageDirty();
	InMesh->PostEditChange();
	InMesh->MarkPackageDirty();
	return true;
#else
	return false;
#endif
}

bool ATributeCharacter::EditorBindImportedTributeMesh(USkeletalMesh* InMesh, USkeleton* InSkeleton,
                                                      UPhysicsAsset* InPhysicsAsset,
                                                      const TMap<FName, UMaterialInterface*>& SlotMaterialMap,
                                                      UMaterialInterface* DefaultMaterial)
{
#if WITH_EDITOR
	if (!InMesh || !InSkeleton || !InPhysicsAsset)
	{
		return false;
	}

	InMesh->Modify();
	InMesh->SetSkeleton(InSkeleton);
	InMesh->SetPhysicsAsset(InPhysicsAsset);
	InMesh->SetShadowPhysicsAsset(nullptr);
	InMesh->SetPostProcessAnimBlueprint(nullptr);

	auto ResolveMaterialForSlot = [&](const FName& SlotName) -> UMaterialInterface*
	{
		if (UMaterialInterface* const* Exact = SlotMaterialMap.Find(SlotName))
		{
			return *Exact;
		}

		const FString Lower = SlotName.ToString().ToLower();
		auto TryKey = [&](const TCHAR* KeyName) -> UMaterialInterface*
		{
			if (UMaterialInterface* const* Found = SlotMaterialMap.Find(FName(KeyName)))
			{
				return *Found;
			}
			return nullptr;
		};

		if (Lower.Contains(TEXT("skin")))
		{
			if (UMaterialInterface* M = TryKey(TEXT("Mat_Skin")))
			{
				return M;
			}
		}
		else if (Lower.Contains(TEXT("hair")))
		{
			if (UMaterialInterface* M = TryKey(TEXT("Mat_Hair")))
			{
				return M;
			}
		}
		else if (Lower.Contains(TEXT("shirt")) || Lower.Contains(TEXT("jacket")) || Lower.Contains(TEXT("torso")))
		{
			if (UMaterialInterface* M = TryKey(TEXT("Mat_Shirt")))
			{
				return M;
			}
		}
		else if (Lower.Contains(TEXT("pants")) || Lower.Contains(TEXT("boot")) || Lower.Contains(TEXT("trouser")))
		{
			if (UMaterialInterface* M = TryKey(TEXT("Mat_PantsBoots")))
			{
				return M;
			}
		}
		else if (Lower.Contains(TEXT("trim")) || Lower.Contains(TEXT("accent")))
		{
			if (UMaterialInterface* M = TryKey(TEXT("Mat_Trim")))
			{
				return M;
			}
		}

		return DefaultMaterial;
	};

	TArray<FSkeletalMaterial>& MeshMaterials = InMesh->GetMaterials();
	if (MeshMaterials.IsEmpty())
	{
		if (DefaultMaterial)
		{
			MeshMaterials.Add(FSkeletalMaterial(DefaultMaterial, true, false, FName(TEXT("Mat_Shirt"))));
		}
	}
	else
	{
		for (FSkeletalMaterial& MatSlot : MeshMaterials)
		{
			const FName LookupName =
			    !MatSlot.MaterialSlotName.IsNone() ? MatSlot.MaterialSlotName : MatSlot.ImportedMaterialSlotName;
			if (UMaterialInterface* Assigned = ResolveMaterialForSlot(LookupName))
			{
				MatSlot.MaterialInterface = Assigned;
			}
		}
	}

	InMesh->PostEditChange();
	InMesh->MarkPackageDirty();
	return true;
#else
	return false;
#endif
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

void ATributeCharacter::UpdateWeaponWallAvoidance(float DeltaSeconds)
{
	if (EquippedWeaponArchetype == ECornucopiaWeaponArchetype::Unarmed || !GetWorld())
	{
		WallPullbackAlpha = FMath::FInterpTo(WallPullbackAlpha, 0.0f, DeltaSeconds, 12.0f);
		WallPullbackOffsetCS = FVector::ZeroVector;
		return;
	}

	const FWeaponGripManifestEntry* ManifestEntry = FWeaponGripManifest::FindEntry(EquippedWeaponId);
	const float TraceReachCm = ManifestEntry ? ManifestEntry->ForwardReachCm : 72.0f;

	FVector TraceStart = GetActorLocation() + FVector(0.0f, 0.0f, 36.0f);
	FVector AimForward = GetActorForwardVector();
	if (const USkeletalMeshComponent* SkelMesh = GetMesh())
	{
		if (SkelMesh->DoesSocketExist(FName(TEXT("spine_03"))))
		{
			TraceStart = SkelMesh->GetSocketLocation(FName(TEXT("spine_03")));
		}
	}
	if (const AController* Ctrl = GetController())
	{
		AimForward = Ctrl->GetControlRotation().Vector().GetSafeNormal();
	}

	const FVector TraceEnd = TraceStart + AimForward * TraceReachCm;
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(WeaponWallPullback), false, this);
	FHitResult HitResult;
	const bool bBlocked =
	    GetWorld()->SweepSingleByChannel(HitResult, TraceStart, TraceEnd, FQuat::Identity, ECC_Visibility,
	                                     FCollisionShape::MakeSphere(4.0f), QueryParams);

	float TargetAlpha = 0.0f;
	if (bBlocked && TraceReachCm > KINDA_SMALL_NUMBER)
	{
		TargetAlpha = FMath::Clamp(1.0f - (HitResult.Distance / TraceReachCm), 0.0f, 1.0f);
	}

	WallPullbackAlpha = FMath::FInterpTo(WallPullbackAlpha, TargetAlpha, DeltaSeconds, 12.0f);

	// Shift ik_hand_gun backward along -X (and slightly up/tucked on 2H_Polearm_Axe) while keeping TwoBoneIK locked.
	const bool bIsPolearmOrAxe = (ManifestEntry && ManifestEntry->Archetype == TEXT("2H_Polearm_Axe")) ||
	                             EquippedWeaponArchetype == ECornucopiaWeaponArchetype::Spear ||
	                             EquippedWeaponId == FName(TEXT("WPN_BattleAxe"));
	WallPullbackOffsetCS = FVector(-28.0f * WallPullbackAlpha, bIsPolearmOrAxe ? (6.0f * WallPullbackAlpha) : 0.0f,
	                               bIsPolearmOrAxe ? (12.0f * WallPullbackAlpha) : (3.0f * WallPullbackAlpha));
}

FVector ATributeCharacter::GetEquippedWeaponSecondaryGripWorldLocation() const
{
	// Blowgun: prefer WeaponGripManifest (-22.0 cm / 24.5 cm hand sep) over SM_WPN_Blowgun's stale -20.0 cm FBX socket.
	if (EquippedWeaponId == FName(TEXT("WPN_Blowgun")))
	{
		if (const FWeaponGripManifestEntry* Entry = FWeaponGripManifest::FindEntry(EquippedWeaponId))
		{
			if (Entry->bHasSecondaryGrip && EquippedWeaponMesh)
			{
				return EquippedWeaponMesh->GetComponentTransform().TransformPosition(
				    Entry->GripSecondaryInPrimaryUE5Cm);
			}
		}
	}

	if (EquippedWeaponStaticMesh && EquippedWeaponStaticMesh->GetStaticMesh())
	{
		if (EquippedWeaponStaticMesh->DoesSocketExist(FName(TEXT("Grip_Secondary"))))
		{
			return EquippedWeaponStaticMesh->GetSocketLocation(FName(TEXT("Grip_Secondary")));
		}
		if (EquippedWeaponStaticMesh->DoesSocketExist(FName(TEXT("SOCKET_Grip_Secondary"))))
		{
			return EquippedWeaponStaticMesh->GetSocketLocation(FName(TEXT("SOCKET_Grip_Secondary")));
		}
	}

	if (const FWeaponGripManifestEntry* Entry = FWeaponGripManifest::FindEntry(EquippedWeaponId))
	{
		if (Entry->bHasSecondaryGrip && EquippedWeaponMesh)
		{
			FVector LocalOffset = Entry->GripSecondaryInPrimaryUE5Cm;
			if (Entry->bHasDrawPull)
			{
				LocalOffset += Entry->DrawPullOffsetInPrimaryUE5Cm * GetBowDrawAlpha();
			}
			return EquippedWeaponMesh->GetComponentTransform().TransformPosition(LocalOffset);
		}
	}
	return GetPolearmLeadHandWorldLocation();
}

FVector ATributeCharacter::GetEquippedWeaponAimRefWorldLocation() const
{
	if (EquippedWeaponStaticMesh && EquippedWeaponStaticMesh->GetStaticMesh())
	{
		if (EquippedWeaponStaticMesh->DoesSocketExist(FName(TEXT("Aim_Ref"))))
		{
			return EquippedWeaponStaticMesh->GetSocketLocation(FName(TEXT("Aim_Ref")));
		}
		if (EquippedWeaponStaticMesh->DoesSocketExist(FName(TEXT("SOCKET_Aim_Ref"))))
		{
			return EquippedWeaponStaticMesh->GetSocketLocation(FName(TEXT("SOCKET_Aim_Ref")));
		}
	}

	if (const FWeaponGripManifestEntry* Entry = FWeaponGripManifest::FindEntry(EquippedWeaponId))
	{
		if (EquippedWeaponMesh)
		{
			return EquippedWeaponMesh->GetComponentTransform().TransformPosition(Entry->AimRefInPrimaryUE5Cm);
		}
	}
	return GetActorLocation() + GetActorForwardVector() * 60.0f;
}

void ATributeCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	UpdateCameraTargets(DeltaSeconds);

	if (bIsDead)
	{
		if (bRagdollSettling && !bRagdollFrozen)
		{
			UpdateDeadRagdollSettling(DeltaSeconds);
		}
		return;
	}

	UpdateWeaponWallAvoidance(DeltaSeconds);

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
	if (JumpBufferRemaining > 0.0f)
	{
		JumpBufferRemaining = FMath::Max(0.0f, JumpBufferRemaining - DeltaSeconds);
	}
	if (CoyoteTimeRemaining > 0.0f)
	{
		CoyoteTimeRemaining = FMath::Max(0.0f, CoyoteTimeRemaining - DeltaSeconds);
	}
	if (CrouchBufferRemaining > 0.0f)
	{
		CrouchBufferRemaining = FMath::Max(0.0f, CrouchBufferRemaining - DeltaSeconds);
	}
	if (MoveInputFreshTimer > 0.0f)
	{
		MoveInputFreshTimer = FMath::Max(0.0f, MoveInputFreshTimer - DeltaSeconds);
		if (MoveInputFreshTimer <= 0.0f)
		{
			LastMoveInput2D = FVector2D::ZeroVector;
		}
	}
	if (BowReleaseFollowThroughRemaining > 0.0f)
	{
		BowReleaseFollowThroughRemaining = FMath::Max(0.0f, BowReleaseFollowThroughRemaining - DeltaSeconds);
	}
	if (ThrowAnimRemainingSeconds > 0.0f)
	{
		ThrowAnimRemainingSeconds = FMath::Max(0.0f, ThrowAnimRemainingSeconds - DeltaSeconds);
	}
	if (TrapDeployRemainingSeconds > 0.0f)
	{
		TrapDeployRemainingSeconds = FMath::Max(0.0f, TrapDeployRemainingSeconds - DeltaSeconds);
	}
	if (CombatRecoilAlpha > 0.0f)
	{
		CombatRecoilAlpha = FMath::FInterpTo(CombatRecoilAlpha, 0.0f, DeltaSeconds, 14.0f);
		if (CombatRecoilAlpha < 0.005f)
		{
			CombatRecoilAlpha = 0.0f;
		}
	}

	// Airborne opportunistic mantle catch when jump is held or buffered near a 60-210 cm ledge
	if (!bIsMantling && !IsPodiumLocked() && (bJumpHeldForMantle || JumpBufferRemaining > 0.0f))
	{
		if (const UCharacterMovementComponent* MoveComp = GetCharacterMovement())
		{
			if (MoveComp->IsFalling() && MoveComp->Velocity.Z > -380.0f && TryStartMantle())
			{
				JumpBufferRemaining = 0.0f;
				bJumpHeldForMantle = false;
			}
		}
	}

	UpdateLocomotionAndGait(DeltaSeconds);
	TickCombat(DeltaSeconds);
	UpdateBloodTrailDecals(DeltaSeconds);
	UpdateFallbackVisualPose(DeltaSeconds);
	UpdateAllianceBodyTint(DeltaSeconds);

	// Periodic footstep hearing stimuli scaled by biome/water surface and CrouchNoiseRadius token ([M3.02])
	if (!IsPodiumLocked() && CurrentAISignificanceTier != EAISignificanceTier::Tier2_AbstractedOffscreen)
	{
		const UCharacterMovementComponent* MoveComp = GetCharacterMovement();
		const float Speed2D = MoveComp ? static_cast<float>(MoveComp->Velocity.Size2D()) : 0.0f;
		if (MoveComp && !MoveComp->IsFalling() && Speed2D > 45.0f)
		{
			FootstepNoiseAccumulator += DeltaSeconds;
			const float Cadence = (CurrentGait == ETributeGait::Sprint) ? 0.32f : 0.48f;
			if (FootstepNoiseAccumulator >= Cadence)
			{
				FootstepNoiseAccumulator = 0.0f;
				if (UCornucopiaAudioSubsystem* AudioSub =
				        GetWorld() ? GetWorld()->GetSubsystem<UCornucopiaAudioSubsystem>() : nullptr)
				{
					AudioSub->EmitSurfaceFootstep(this, CurrentGait, 1.0f);
					if (!bIsAISimulatedTribute)
					{
						AudioSub->UpdateBiomeAmbienceForViewer(GetActorLocation());
					}
				}
				else
				{
					float BaseRadius = ATributeAIController::JogFootstepNoiseRadiusCm;
					FName StepTag(TEXT("FootstepJog"));
					if (bIsCrouched || CurrentGait == ETributeGait::Crouch)
					{
						BaseRadius = ATributeAIController::CrouchFootstepNoiseRadiusCm;
						StepTag = FName(TEXT("FootstepCrouch"));
					}
					else if (CurrentGait == ETributeGait::Sprint || CurrentGait == ETributeGait::Slide)
					{
						BaseRadius = ATributeAIController::SprintFootstepNoiseRadiusCm;
						StepTag = FName(TEXT("FootstepSprint"));
					}
					else if (CurrentGait == ETributeGait::Walk)
					{
						BaseRadius = ATributeAIController::WalkFootstepNoiseRadiusCm;
						StepTag = FName(TEXT("FootstepWalk"));
					}
					ATributeAIController::ReportTributeNoiseEvent(this, StepTag, BaseRadius, 1.0f);
				}
			}
		}
		else
		{
			FootstepNoiseAccumulator = 0.0f;
		}
	}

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
	if (bIsAISimulatedTribute || !IsPlayerControlled() || !CameraBoom || !FollowCamera)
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

	// Smooth crouch/slide capsule transition counter-offset so the camera never pops in a single frame
	CrouchCameraHeightOffsetZ = FMath::FInterpTo(CrouchCameraHeightOffsetZ, 0.0f, DeltaSeconds, 14.0f);
	CameraBoom->SetRelativeLocation(FVector(0.0f, 0.0f, CrouchCameraHeightOffsetZ));

	// Modest additional shoulder drop during crouch / dynamic low drop during slide (capsule already drops 34 cm)
	if (bIsSliding)
	{
		TargetSocketOffset.Z -= 22.0f;
		if (CameraMode != ETributeCameraMode::BowADS)
		{
			TargetFOV += 6.0f;
		}
	}
	else if (bIsCrouched)
	{
		TargetSocketOffset.Z -= 8.0f;
	}
	else if (CurrentGait == ETributeGait::Sprint && CameraMode != ETributeCameraMode::BowADS)
	{
		TargetFOV += 4.0f;
	}

	CameraBoom->TargetArmLength =
	    FMath::FInterpTo(CameraBoom->TargetArmLength, TargetArm, DeltaSeconds, CameraInterpSpeed);
	CameraBoom->SocketOffset =
	    FMath::VInterpTo(CameraBoom->SocketOffset, TargetSocketOffset, DeltaSeconds, CameraInterpSpeed);
	FollowCamera->SetFieldOfView(
	    FMath::FInterpTo(FollowCamera->FieldOfView, TargetFOV, DeltaSeconds, CameraInterpSpeed));
}

void ATributeCharacter::OnStartCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust)
{
	Super::OnStartCrouch(HalfHeightAdjust, ScaledHalfHeightAdjust);
	if (bIsAISimulatedTribute || !IsPlayerControlled())
	{
		return;
	}
	// Counter-offset camera boom upward by the exact capsule shrink so world-space camera Z interpolates smoothly
	CrouchCameraHeightOffsetZ += ScaledHalfHeightAdjust;
	if (CameraBoom)
	{
		CameraBoom->SetRelativeLocation(FVector(0.0f, 0.0f, CrouchCameraHeightOffsetZ));
	}
}

void ATributeCharacter::OnEndCrouch(float HalfHeightAdjust, float ScaledHalfHeightAdjust)
{
	Super::OnEndCrouch(HalfHeightAdjust, ScaledHalfHeightAdjust);
	if (bIsAISimulatedTribute || !IsPlayerControlled())
	{
		return;
	}
	CrouchCameraHeightOffsetZ -= ScaledHalfHeightAdjust;
	if (CameraBoom)
	{
		CameraBoom->SetRelativeLocation(FVector(0.0f, 0.0f, CrouchCameraHeightOffsetZ));
	}
}

void ATributeCharacter::OnMovementModeChanged(EMovementMode PrevMovementMode, uint8 PreviousCustomMode)
{
	Super::OnMovementModeChanged(PrevMovementMode, PreviousCustomMode);

	if (const UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		// Grant coyote-time grace only when walking/running off an edge, not after already jumping
		if (PrevMovementMode == MOVE_Walking && MoveComp->MovementMode == MOVE_Falling && !bHasJumpedSinceGrounded)
		{
			CoyoteTimeRemaining = CoyoteTimeWindowSeconds;
		}
		else if (MoveComp->MovementMode == MOVE_Walking)
		{
			bHasJumpedSinceGrounded = false;
			CoyoteTimeRemaining = 0.0f;
		}
	}
}

void ATributeCharacter::Landed(const FHitResult& Hit)
{
	Super::Landed(Hit);

	bHasJumpedSinceGrounded = false;
	CoyoteTimeRemaining = 0.0f;

	if (IsPodiumLocked() || bIsDead || bIsMantling)
	{
		return;
	}

	// Consume buffered Jump immediately on touchdown for crisp traversal feel
	if (JumpBufferRemaining > 0.0f)
	{
		JumpBufferRemaining = 0.0f;
		if (bIsCrouched)
		{
			UnCrouch();
		}
		if (!TryStartMantle())
		{
			ExecuteJumpOrCoyote(/*bAllowCoyote=*/false);
		}
		return;
	}

	// Consume buffered Crouch / Landing-Slide on touchdown
	if (CrouchBufferRemaining > 0.0f)
	{
		CrouchBufferRemaining = 0.0f;
		HandleCrouchOrSlidePressed();
	}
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
		SpawnBloodDecalAtGround(/*bIsHitBurst=*/false);
	}
}

void ATributeCharacter::SpawnBloodBurstAtGround()
{
	SpawnBloodDecalAtGround(/*bIsHitBurst=*/true);
}

void ATributeCharacter::SpawnBloodDecalAtGround(bool bIsHitBurst)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const FVector TraceStart = GetActorLocation() + FVector(0.0f, 0.0f, 30.0f);
	const FVector TraceEnd = TraceStart - FVector(0.0f, 0.0f, 380.0f);
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CornucopiaBloodDecal), /*bTraceComplex=*/false, this);
	FHitResult Hit;
	FVector ImpactPoint = GetActorLocation() - FVector(0.0f, 0.0f, DefaultCapsuleHalfHeightCm);
	FVector ImpactNormal = FVector::UpVector;
	if (World->LineTraceSingleByChannel(Hit, TraceStart, TraceEnd, ECC_WorldStatic, QueryParams))
	{
		ImpactPoint = Hit.ImpactPoint;
		ImpactNormal = Hit.ImpactNormal.GetSafeNormal();
	}
	else if (const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
	{
		if (!ArenaGen->GetTerrainChunks().IsEmpty())
		{
			ImpactPoint.Z =
			    ArenaGen->SampleHeightAtWorldXY(static_cast<float>(ImpactPoint.X), static_cast<float>(ImpactPoint.Y));
		}
		else
		{
			return;
		}
	}
	else
	{
		return;
	}

	if (!BloodDecalMaterial)
	{
		UMaterialInterface* BaseDecalMat =
		    LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Cornucopia/Materials/M_BloodDecal.M_BloodDecal"));
		if (!BaseDecalMat)
		{
			BaseDecalMat =
			    LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/DefaultDeferredDecalMaterial"));
		}
		if (BaseDecalMat)
		{
			BloodDecalMaterial = UMaterialInstanceDynamic::Create(BaseDecalMat, this);
			if (BloodDecalMaterial)
			{
				BloodDecalMaterial->SetVectorParameterValue(FName(TEXT("Color")),
				                                            FLinearColor(0.24f, 0.008f, 0.012f, 1.0f));
				BloodDecalMaterial->SetScalarParameterValue(FName(TEXT("Opacity")), 0.94f);
			}
		}
	}

	if (BloodDecalMaterial)
	{
		// Keep pooled/capped blood decals strictly bounded per world so QuarterQuell48 stays 100% hitch-free.
		static constexpr int32 MaxActiveWorldBloodDecals = 96;
		static TWeakObjectPtr<UWorld> PooledWorld;
		static TArray<TWeakObjectPtr<UDecalComponent>> ActiveBloodDecals;
		static uint32 CosmeticStampCounter = 0;

		if (PooledWorld.Get() != World)
		{
			PooledWorld = World;
			ActiveBloodDecals.Reset();
		}

		// Prune already-expired decals
		ActiveBloodDecals.RemoveAll([](const TWeakObjectPtr<UDecalComponent>& Entry) { return !Entry.IsValid(); });
		while (ActiveBloodDecals.Num() >= MaxActiveWorldBloodDecals)
		{
			if (UDecalComponent* Oldest = ActiveBloodDecals[0].Get())
			{
				Oldest->DestroyComponent();
			}
			ActiveBloodDecals.RemoveAt(0);
		}

		++CosmeticStampCounter;
		// Pure cosmetic variation without touching deterministic UCornucopiaRNGSubsystem channels
		const float YawJitterDeg = static_cast<float>((CosmeticStampCounter * 73U) % 360U);
		const float SizeScale = 0.86f + 0.08f * static_cast<float>(CosmeticStampCounter % 5U);
		const FVector DecalExtent = bIsHitBurst ? FVector(28.0f, 44.0f * SizeScale, 44.0f * SizeScale)
		                                        : FVector(22.0f, 30.0f * SizeScale, 30.0f * SizeScale);

		FRotator DecalRot = (-ImpactNormal).Rotation();
		DecalRot.Roll = YawJitterDeg;

		const float TotalLifeSec = bIsHitBurst ? 42.0f : 36.0f;
		const float FadeStartSec = TotalLifeSec - 6.0f;
		if (UDecalComponent* Decal = UGameplayStatics::SpawnDecalAtLocation(World, BloodDecalMaterial, DecalExtent,
		                                                                    ImpactPoint, DecalRot, TotalLifeSec))
		{
			Decal->FadeScreenSize = 0.0005f;
			Decal->SetFadeOut(FadeStartSec, 6.0f, true);
			ActiveBloodDecals.Add(Decal);
		}
	}

	++TotalBloodDecalsSpawned;
}

void ATributeCharacter::UpdateLocomotionAndGait(float DeltaSeconds)
{
	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!MoveComp)
	{
		return;
	}

	RefreshMovementRotationPolicy();

	if (bAwaitingArenaGeneration || IsParryStaggered())
	{
		MoveComp->StopMovementImmediately();
		CurrentGait = ETributeGait::Idle;
		return;
	}

	// Caught in a sprung Wire Snare trap (State.Snared): cancel sprint/slide and clamp speed to a visible root/hobble.
	if (IsSnared())
	{
		bWantsToSprint = false;
		if (bIsSliding)
		{
			StopSlide();
		}
		constexpr float SnaredMaxSpeedCmPerSec = 25.0f;
		MoveComp->MaxWalkSpeed = SnaredMaxSpeedCmPerSec;
		MoveComp->MaxWalkSpeedCrouched = SnaredMaxSpeedCmPerSec;
		if (MoveComp->Velocity.Size2D() > SnaredMaxSpeedCmPerSec)
		{
			const FVector Clamped2D = MoveComp->Velocity.GetSafeNormal2D() * SnaredMaxSpeedCmPerSec;
			MoveComp->Velocity = FVector(Clamped2D.X, Clamped2D.Y, MoveComp->Velocity.Z);
		}
		CurrentGait = (MoveComp->Velocity.Size2D() > 5.0f) ? ETributeGait::Walk : ETributeGait::Idle;
		return;
	}

	// Pre-match podium countdown (MatchTime < 0): allow cautious walking/shuffling and jumping within the pedestal
	// while disabling sprint/slide/combat abilities; stepping off (> 110 cm) triggers APodiumActor landmine blast.
	if (IsPodiumLocked())
	{
		bWantsToSprint = false;
		if (bIsSliding)
		{
			StopSlide();
		}
		MoveComp->RotationRate = FRotator(0.0f, 580.0f, 0.0f);
		MoveComp->MaxAcceleration = 1600.0f;
		MoveComp->BrakingDecelerationWalking = 2200.0f;
		MoveComp->MaxWalkSpeed = PodiumShuffleSpeedCmPerSec;
		MoveComp->MaxWalkSpeedCrouched = PodiumShuffleSpeedCmPerSec * 0.75f;

		const float PodiumSpeed2D = static_cast<float>(MoveComp->Velocity.Size2D());
		if (MoveComp->IsFalling())
		{
			CurrentGait = ETributeGait::Falling;
		}
		else if (bIsCrouched)
		{
			CurrentGait = ETributeGait::Crouch;
		}
		else if (PodiumSpeed2D < 12.0f)
		{
			CurrentGait = ETributeGait::Idle;
		}
		else
		{
			CurrentGait = ETributeGait::Walk;
		}
		return;
	}

	if (bIsMantling)
	{
		CurrentGait = ETributeGait::Mantle;
		return;
	}

	if (bIsSliding || IsDodging())
	{
		CurrentGait = ETributeGait::Slide;
		return;
	}

	const float EncRatio = GetEncumbranceRatio();
	const float CurrentStamina = GetLocomotionStamina();
	const bool bIsExhausted =
	    AbilitySystemComponent && AbilitySystemComponent->HasMatchingGameplayTag(CornucopiaTags::State_Exhausted);
	const bool bCombatSlow = IsBlocking() || IsBowDrawing();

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

	// [M2.03b] Weapon-aware stance & gait handling feel (turn rate, acceleration, braking, subtle agility scaling)
	float WeaponTurnRateYaw = 640.0f;
	float WeaponAccel = 2200.0f;
	float WeaponBraking = 1550.0f;
	float WeaponSpeedMult = 1.0f;
	switch (EquippedWeaponArchetype)
	{
	case ECornucopiaWeaponArchetype::CombatKnife:
		WeaponTurnRateYaw = 690.0f;
		WeaponAccel = 2350.0f;
		WeaponBraking = 1650.0f;
		WeaponSpeedMult = 1.03f;
		break;
	case ECornucopiaWeaponArchetype::Hatchet:
		WeaponTurnRateYaw = 520.0f;
		WeaponAccel = 1850.0f;
		WeaponBraking = 1400.0f;
		WeaponSpeedMult = 0.97f;
		break;
	case ECornucopiaWeaponArchetype::Spear:
		WeaponTurnRateYaw = 480.0f;
		WeaponAccel = 1780.0f;
		WeaponBraking = 1380.0f;
		WeaponSpeedMult = 0.96f;
		break;
	case ECornucopiaWeaponArchetype::RecurveBow:
		WeaponTurnRateYaw = 560.0f;
		WeaponAccel = 1950.0f;
		WeaponBraking = 1480.0f;
		WeaponSpeedMult = 0.98f;
		break;
	case ECornucopiaWeaponArchetype::ImprovisedSling:
		WeaponTurnRateYaw = 620.0f;
		WeaponAccel = 2100.0f;
		WeaponBraking = 1520.0f;
		WeaponSpeedMult = 1.00f;
		break;
	case ECornucopiaWeaponArchetype::Unarmed:
	default:
		break;
	}

	const bool bCanSprintNow = bWantsToSprint && !bIsCrouched && !bIsAiming && !bCombatSlow && !bIsExhausted &&
	                           EncRatio < 1.0f && CurrentStamina >= UTributeAttributeSet::MinSprintStaminaThreshold;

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
	else if (bWalkModeToggled || bIsAiming || bCombatSlow)
	{
		TargetWalkSpeed = WalkSpeedCmPerSec;
	}

	// Modulate turning speed naturally by movement state (crisp in BowADS/Block strafe, grounded arc in Sprint)
	float EffectiveTurnYaw = WeaponTurnRateYaw;
	if (IsStrafeOriented())
	{
		EffectiveTurnYaw = 780.0f;
	}
	else if (bCanSprintNow)
	{
		EffectiveTurnYaw = WeaponTurnRateYaw * 0.78f;
	}
	else if (bIsCrouched)
	{
		EffectiveTurnYaw = WeaponTurnRateYaw * 0.85f;
	}
	MoveComp->RotationRate = FRotator(0.0f, EffectiveTurnYaw, 0.0f);
	MoveComp->MaxAcceleration = WeaponAccel;
	MoveComp->BrakingDecelerationWalking = WeaponBraking;

	const float DesiredMaxWalkSpeed = TargetWalkSpeed * EncumbranceMult * WeaponSpeedMult;
	if (DeltaSeconds > SMALL_NUMBER)
	{
		MoveComp->MaxWalkSpeed = FMath::FInterpTo(MoveComp->MaxWalkSpeed, DesiredMaxWalkSpeed, DeltaSeconds, 12.0f);
	}
	else
	{
		MoveComp->MaxWalkSpeed = DesiredMaxWalkSpeed;
	}
	MoveComp->MaxWalkSpeedCrouched = CrouchSpeedCmPerSec * EncumbranceMult * WeaponSpeedMult;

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
	else if (bCanSprintNow && Speed2D > (JogSpeedCmPerSec * EncumbranceMult * WeaponSpeedMult + 40.0f))
	{
		CurrentGait = ETributeGait::Sprint;
	}
	else if (bWalkModeToggled || bIsAiming || bCombatSlow ||
	         Speed2D <= (WalkSpeedCmPerSec * EncumbranceMult * WeaponSpeedMult + 25.0f))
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

	// Allow subtle grounded lateral steering during slide so players can curve around arena terrain
	if (FMath::Abs(LastMoveInput2D.X) > 0.1f)
	{
		const float SteerYawDeg = FMath::Clamp(LastMoveInput2D.X, -1.0f, 1.0f) * SlideSteerRateDegPerSec * DeltaSeconds;
		SlideDirection = SlideDirection.RotateAngleAxis(SteerYawDeg, FVector::UpVector).GetSafeNormal2D();
	}

	// Slope-aware feel: downhill slides hold extra momentum, uphill slides decay faster
	float SlopeSpeedScale = 1.0f;
	if (MoveComp->CurrentFloor.bBlockingHit)
	{
		const FVector FloorN = MoveComp->CurrentFloor.HitResult.ImpactNormal;
		// Project SlideDirection onto slope plane: negative Z means downhill
		const float DownhillDot = -FVector::DotProduct(SlideDirection, FVector(FloorN.X, FloorN.Y, 0.0f));
		SlopeSpeedScale = FMath::Clamp(1.0f - DownhillDot * 0.45f, 0.78f, 1.18f);
	}

	// Smooth cubic ease-out decay from 720 cm/s down to crouch speed (210 cm/s) over 0.65 s
	const float EaseAlpha = FMath::InterpEaseIn(0.0f, 1.0f, Alpha, 1.65f);
	const float CurrentSlideSpeed = FMath::Lerp(SlideSpeedCmPerSec, CrouchSpeedCmPerSec, EaseAlpha) * SlopeSpeedScale;
	MoveComp->MaxWalkSpeedCrouched = FMath::Max(CrouchSpeedCmPerSec, CurrentSlideSpeed);
	MoveComp->Velocity =
	    FVector(SlideDirection.X * CurrentSlideSpeed, SlideDirection.Y * CurrentSlideSpeed, MoveComp->Velocity.Z);

	// Smoothly align facing along slide direction
	const FRotator TargetSlideRot = SlideDirection.Rotation();
	const FRotator NewRot =
	    FMath::RInterpTo(GetActorRotation(), FRotator(0.0f, TargetSlideRot.Yaw, 0.0f), DeltaSeconds, 12.0f);
	SetActorRotation(NewRot);

	if (SlideElapsedSeconds >= SlideDurationSeconds || MoveComp->IsFalling())
	{
		StopSlide();
	}
}

void ATributeCharacter::StartSlide()
{
	if (bIsSliding || bIsMantling || IsPodiumLocked() || bIsDead || IsSnared() || SlideCooldownRemaining > 0.0f)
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
		MoveComp->BrakingFriction = 6.0f;
		MoveComp->BrakingDecelerationWalking = 1550.0f;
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
			// Preserve subtle forward exit momentum when holding move input so mantling flows into running
			if (LastMoveInput2D.Y > 0.1f)
			{
				const FVector Forward = GetActorForwardVector().GetSafeNormal2D();
				MoveComp->Velocity = Forward * (WalkSpeedCmPerSec * 0.85f);
			}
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
	LastMoveInput2D = MoveAxis;
	MoveInputFreshTimer = 0.08f;

	if (bAwaitingArenaGeneration || bIsDead || bIsMantling || IsParryStaggered() || IsDodging() || !Controller)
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

void ATributeCharacter::ExecuteJumpOrCoyote(bool bAllowCoyote)
{
	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!MoveComp)
	{
		return;
	}

	if (!MoveComp->IsFalling())
	{
		bHasJumpedSinceGrounded = true;
		CoyoteTimeRemaining = 0.0f;
		Jump();
		return;
	}

	if (bAllowCoyote && CoyoteTimeRemaining > 0.0f && !bHasJumpedSinceGrounded)
	{
		bHasJumpedSinceGrounded = true;
		CoyoteTimeRemaining = 0.0f;
		LaunchCharacter(FVector(0.0f, 0.0f, MoveComp->JumpZVelocity), /*bXYOverride=*/false, /*bZOverride=*/true);
	}
}

void ATributeCharacter::HandleJumpPressed()
{
	if (bAwaitingArenaGeneration || bIsDead || bIsMantling || IsParryStaggered() || IsSnared())
	{
		return;
	}

	bJumpHeldForMantle = !IsPodiumLocked();

	bool bCancelledSlide = false;
	if (bIsSliding)
	{
		// Preserve slide momentum into a crisp Slide-Jump rather than letting stale bIsCrouched swallow the jump
		StopSlide();
		UnCrouch();
		bCancelledSlide = true;
	}

	// Attempt 60-210 cm ledge mantle before standard jump (disabled while armed on countdown podium)
	if (!IsPodiumLocked() && TryStartMantle())
	{
		JumpBufferRemaining = 0.0f;
		return;
	}

	const UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	const bool bIsAirborne = MoveComp && MoveComp->IsFalling();
	const float Speed2D = MoveComp ? static_cast<float>(MoveComp->Velocity.Size2D()) : 0.0f;

	if (bIsCrouched && !bCancelledSlide)
	{
		UnCrouch();
		// Stationary crouch + Space stands up cleanly; moving crouch + Space transitions seamlessly into Jump
		if (Speed2D < 40.0f)
		{
			return;
		}
	}

	if (bIsAirborne && CoyoteTimeRemaining <= 0.0f)
	{
		// Buffer jump for 140 ms so pressing Space right before landing fires on touchdown
		JumpBufferRemaining = JumpBufferWindowSeconds;
		return;
	}

	JumpBufferRemaining = 0.0f;
	ExecuteJumpOrCoyote(/*bAllowCoyote=*/true);
}

void ATributeCharacter::HandleJumpReleased()
{
	bJumpHeldForMantle = false;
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
	if (bAwaitingArenaGeneration || bIsDead || bIsMantling)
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
	if (MoveComp && MoveComp->IsFalling())
	{
		// Buffer crouch / landing-slide for 140 ms so pressing C right before touchdown flows cleanly
		CrouchBufferRemaining = CrouchBufferWindowSeconds;
		return;
	}

	const float Speed2D = MoveComp ? static_cast<float>(MoveComp->Velocity.Size2D()) : 0.0f;

	// Sprinting + Crouch triggers §2.1 Prone-Slide (720 cm/s, 0.65 s, 18 stamina) — disabled while podium-locked
	if (!IsPodiumLocked() && !bIsCrouched && bWantsToSprint && Speed2D >= (JogSpeedCmPerSec * 0.85f) &&
	    SlideCooldownRemaining <= 0.0f && GetLocomotionStamina() >= SlideStaminaCost)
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
	if (bIsDead || IsPodiumLocked())
	{
		return;
	}

	if (IsRangedWeaponEquipped())
	{
		// RMB is pure ADS zoom/aim - never draws or fires a shot on its own.
		bIsAiming = true;
		bRangedAimHoldStarted = false;
		bWantsToSprint = false;
		SetCameraMode(ETributeCameraMode::BowADS);
		return;
	}

	// Melee / Unarmed RMB: Block stance + universal 180 ms Parry Window
	bWantsToSprint = false;
	RequestBlockParry(/*bTapParryOnly=*/false);
}

void ATributeCharacter::HandleAimCompleted()
{
	bRangedAimHoldStarted = false;

	if (bIsAiming)
	{
		bIsAiming = false;
		// Only exit BowADS if LMB isn't currently mid-draw.
		if (!ActiveBowAbility.IsValid())
		{
			SetCameraMode(NonADSCameraMode);
		}
	}

	ReleaseBlockParry();
}

void ATributeCharacter::RestoreCameraAfterRangedDraw()
{
	if (!bIsAiming && CameraMode == ETributeCameraMode::BowADS)
	{
		SetCameraMode(NonADSCameraMode);
	}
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

bool ATributeCharacter::IsStrafeOriented() const
{
	return (CameraMode == ETributeCameraMode::BowADS) || IsBowDrawing() || IsBlocking();
}

void ATributeCharacter::RefreshMovementRotationPolicy()
{
	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!MoveComp)
	{
		return;
	}

	// [M2.03b] Natural orient-to-movement for Explore, Unarmed & standard Melee; reserve camera-aligned
	// strafe-lock strictly for State.BowDrawing / ETributeCameraMode::BowADS and active State.Blocking.
	// While smoothly aligning toward camera aim on melee attack/thrust startup, pause orient-to-movement so CMC
	// does not fight the attack-aim yaw interpolation.
	bUseControllerRotationYaw = false;
	const bool bStrafeOriented = IsStrafeOriented();
	MoveComp->bOrientRotationToMovement = !bStrafeOriented && !bMeleeAimAlignActive;
	MoveComp->bUseControllerDesiredRotation = bStrafeOriented;
}

void ATributeCharacter::OnCombatStrafeTagChanged(const FGameplayTag /*Tag*/, int32 /*NewCount*/)
{
	RefreshMovementRotationPolicy();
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
			MoveComp->GravityScale = DefaultGravityScale;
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
	if (TributeId != InTributeId)
	{
		SetTributeId(InTributeId);
	}
	else
	{
		TributeId = InTributeId;
	}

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

	if (UWorld* World = GetWorld())
	{
		if (UTributeTrustSubsystem* TrustSub = World->GetSubsystem<UTributeTrustSubsystem>())
		{
			TrustSub->RegisterTribute(this);
		}
	}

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
			if (!bIsAISimulatedTribute || CurrentAISignificanceTier != EAISignificanceTier::Tier2_AbstractedOffscreen)
			{
				MoveComp->GravityScale = DefaultGravityScale;
				if (MoveComp->MovementMode == MOVE_None)
				{
					MoveComp->SetMovementMode(MOVE_Walking);
				}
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
	if (bIsAISimulatedTribute)
	{
		if (const UWorld* World = GetWorld())
		{
			if (const ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
			{
				if (GS->GetMatchMode() == EMatchMode::ShowcaseTest)
				{
					if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
					{
						MoveComp->StopMovementImmediately();
						MoveComp->SetMovementMode(MOVE_None);
					}
					return;
				}
			}
		}
	}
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

	ClearCombatHitStop();

	if (DrawnArrowMesh)
	{
		DrawnArrowMesh->SetVisibility(false);
	}

	// Drop fallen enemy's equipped weapon, matching ammo, and carried loot so the player can loot them with [E].
	// For Tier-2 offscreen bots, route through UAISignificanceSubsystem's <= 1 actor/frame queue to prevent bursts.
	if (InventoryComponent && !IsPlayerControlled())
	{
		const bool bIsTier2Offscreen =
		    bIsAISimulatedTribute && (CurrentAISignificanceTier == EAISignificanceTier::Tier2_AbstractedOffscreen);
		if (bIsTier2Offscreen)
		{
			if (UWorld* World = GetWorld())
			{
				if (UAISignificanceSubsystem* AISig = World->GetSubsystem<UAISignificanceSubsystem>())
				{
					if (!AISig->IsExecutingOffscreenStrike())
					{
						AISig->EnqueueAftermathLoot(this, GetActorLocation(), /*MaxDroppedActors=*/3);
					}
				}
				else
				{
					InventoryComponent->SpawnAftermathLootPack(GetActorLocation(), /*MaxDroppedActors=*/3);
				}
			}
		}
		else
		{
			InventoryComponent->SpawnAftermathLootPack(GetActorLocation(), /*MaxDroppedActors=*/4);
		}
	}
	DestroyEquippedWeaponVisual();

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->StopMovementImmediately();
		MoveComp->DisableMovement();
	}

	// Disable capsule collision BEFORE enabling ragdoll physics so Chaos never resolves a violent
	// capsule-vs-ragdoll interpenetration explosion that launches corpses across the arena.
	if (UCapsuleComponent* Capsule = GetCapsuleComponent())
	{
		Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Capsule->SetCollisionResponseToAllChannels(ECR_Ignore);
	}

	InitializeDeathRagdoll(InstigatorActor ? InstigatorActor : CauserActor);
	UpdateAllianceBodyTint(1.0f);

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
		GEngine->AddOnScreenDebugMessage(4104, 8.0f, FColor::Red,
		                                 FString::Printf(TEXT("TRIBUTE #%d (%s) ELIMINATED — %s (%.1f dmg)"), TributeId,
		                                                 *GetDistrictLabel(), *TagLabel, LethalDamage));
	}
#endif

	OnTributeEliminated.Broadcast(this);
}

void ATributeCharacter::InitializeDeathRagdoll(AActor* ThreatSource)
{
	USkeletalMeshComponent* CharMesh = GetMesh();
	if (!CharMesh || !CharMesh->GetSkeletalMeshAsset())
	{
		return;
	}

	const UWorld* World = GetWorld();

	// For far offscreen Tier-2 bots (> 160 m from player), lay the mesh cleanly on the ground without spending
	// Chaos ragdoll simulation budget; nearby or player-visible deaths use full damped Chaos ragdoll settling.
	bool bUseLiveRagdoll = (CharMesh->GetPhysicsAsset() != nullptr);
	if (bUseLiveRagdoll && bIsAISimulatedTribute && !CharMesh->IsComponentTickEnabled() && World)
	{
		bool bNearPlayer = false;
		if (const APlayerController* PC = World->GetFirstPlayerController())
		{
			const FVector RefLoc = PC->GetPawn() ? PC->GetPawn()->GetActorLocation() : PC->GetFocalLocation();
			bNearPlayer = (FVector::DistSquared2D(RefLoc, GetActorLocation()) <= (16000.0f * 16000.0f));
		}
		if (!bNearPlayer)
		{
			bUseLiveRagdoll = false;
		}
	}

	if (!bUseLiveRagdoll)
	{
		CharMesh->bPauseAnims = true;
		CharMesh->bNoSkeletonUpdate = true;
		CharMesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		CharMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -DefaultCapsuleHalfHeightCm + 14.0f));
		CharMesh->SetRelativeRotation(FRotator(86.0f, -90.0f, 0.0f));
		CharMesh->SetComponentTickEnabled(false);
		bRagdollSettling = false;
		bRagdollFrozen = true;
		return;
	}

	// Pause animation evaluation before activating Chaos physics so the final anim frame hands off seamlessly.
	CharMesh->bPauseAnims = true;
	CharMesh->bNoSkeletonUpdate = false;
	CharMesh->SetComponentTickEnabled(true);
	CharMesh->SetComponentTickInterval(0.0f);

	// Give the feet a tiny +3 cm upward clearance so foot/calf capsules never start penetrating sloped
	// single-sided DynamicMesh terrain on frame 0 of ragdoll activation.
	CharMesh->AddWorldOffset(FVector(0.0f, 0.0f, 3.0f), false, nullptr, ETeleportType::TeleportPhysics);

	// Strict corpse collision responses: block world terrain/static geometry & visibility traces, ignore pawns,
	// camera, and other physics bodies so multi-corpse pileups never jitter or explode.
	CharMesh->SetCollisionObjectType(ECC_PhysicsBody);
	CharMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	CharMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	CharMesh->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	CharMesh->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
	CharMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	CharMesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	CharMesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	CharMesh->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Ignore);

	CharMesh->SetAllBodiesSimulatePhysics(true);
	CharMesh->SetSimulatePhysics(true);
	CharMesh->SetAllBodiesPhysicsBlendWeight(1.0f);
	CharMesh->WakeAllRigidBodies();

	FVector SlumpVelocity = FVector::ZeroVector;
	if (ThreatSource && ThreatSource != this)
	{
		const FVector AwayDir2D = (GetActorLocation() - ThreatSource->GetActorLocation()).GetSafeNormal2D();
		SlumpVelocity = AwayDir2D * 75.0f; // Gentle <= 0.38 m/s grounded slump, zero vertical launch
	}

	CharMesh->SetAllPhysicsLinearVelocity(SlumpVelocity, /*bAddToCurrent=*/false);
	CharMesh->SetAllPhysicsAngularVelocityInDegrees(FVector::ZeroVector, /*bAddToCurrent=*/false);

	for (FBodyInstance* BI : CharMesh->Bodies)
	{
		if (!BI)
		{
			continue;
		}
		BI->LinearDamping = 1.35f;
		BI->AngularDamping = 2.2f;
		BI->UpdateDampingProperties();
		BI->SetMaxDepenetrationVelocity(60.0f);
		BI->SetMaxAngularVelocityInRadians(FMath::DegreesToRadians(240.0f), /*bAddToCurrent=*/false);
		BI->SetUseCCD(true);
		BI->SleepFamily = ESleepFamily::Sensitive;
		BI->CustomSleepThresholdMultiplier = 2.5f;
		BI->PositionSolverIterationCount = 12;
		BI->VelocitySolverIterationCount = 4;
		BI->StabilizationThresholdMultiplier = 2.0f;
	}

	// Stabilize joint constraints with projection + pure SLERP angular velocity damping (zero stiffness) so limbs
	// collapse naturally under gravity without stretching, popping, or flailing on sloped terrain.
	for (FConstraintInstance* CI : CharMesh->Constraints)
	{
		if (!CI)
		{
			continue;
		}
		CI->ProfileInstance.bEnableProjection = true;
		CI->ProfileInstance.ProjectionLinearTolerance = 2.0f;
		CI->ProfileInstance.ProjectionAngularTolerance = 10.0f;
		CI->ProfileInstance.bEnableShockPropagation = true;
		CI->SetAngularDriveMode(EAngularDriveMode::SLERP);
		CI->SetAngularVelocityDriveSLERP(true);
		CI->SetAngularDriveParams(0.0f, 35.0f, 120.0f);
	}

	bRagdollSettling = true;
	bRagdollFrozen = false;
	RagdollElapsedSeconds = 0.0f;
	RagdollCalmSeconds = 0.0f;
	LastRagdollDampingRampTime = 0.0f;

	// Ensure actor tick stays active while the ragdoll settles (even if a Tier-2 bot woke nearby)
	SetActorTickEnabled(true);
	SetActorTickInterval(0.0f);
}

void ATributeCharacter::UpdateDeadRagdollSettling(float DeltaSeconds)
{
	USkeletalMeshComponent* CharMesh = GetMesh();
	if (!CharMesh || !CharMesh->IsSimulatingPhysics())
	{
		bRagdollSettling = false;
		return;
	}

	RagdollElapsedSeconds += DeltaSeconds;

	const FName PelvisBone(TEXT("pelvis"));
	FBodyInstance* PelvisBI = CharMesh->GetBodyInstance(PelvisBone);
	if (!PelvisBI && !CharMesh->Bodies.IsEmpty())
	{
		PelvisBI = CharMesh->Bodies[0];
	}

	// 1. Ground-clip safety guard against single-sided DynamicMesh terrain seams
	if (PelvisBI)
	{
		if (const UWorld* World = GetWorld())
		{
			const FVector PelvisLoc = PelvisBI->GetUnrealWorldTransform().GetLocation();
			FCollisionQueryParams GroundParams(SCENE_QUERY_STAT(CornucopiaRagdollGroundGuard), /*bTraceComplex=*/true,
			                                   this);
			FHitResult GroundHit;
			if (World->LineTraceSingleByChannel(GroundHit, PelvisLoc + FVector(0.0f, 0.0f, 140.0f),
			                                    PelvisLoc - FVector(0.0f, 0.0f, 180.0f), ECC_WorldStatic, GroundParams))
			{
				const float MinSafeZ = static_cast<float>(GroundHit.ImpactPoint.Z) + 7.5f;
				if (PelvisLoc.Z < MinSafeZ)
				{
					const float LiftZ = (MinSafeZ + 3.0f) - static_cast<float>(PelvisLoc.Z);
					CharMesh->AddWorldOffset(FVector(0.0f, 0.0f, LiftZ), false, nullptr,
					                         ETeleportType::TeleportPhysics);
					FVector CurVel = PelvisBI->GetUnrealWorldVelocity();
					if (CurVel.Z < 0.0f)
					{
						CurVel.Z = 0.0f;
						CharMesh->SetAllPhysicsLinearVelocity(CurVel * 0.35f, /*bAddToCurrent=*/false);
					}
				}
			}
		}
	}

	// 2. Progressive slope anti-slide damping after initial 0.75 s fall so bodies settle naturally on hillsides
	if (RagdollElapsedSeconds >= 0.75f && (RagdollElapsedSeconds - LastRagdollDampingRampTime) >= 0.25f)
	{
		LastRagdollDampingRampTime = RagdollElapsedSeconds;
		const float RampAlpha = FMath::Clamp((RagdollElapsedSeconds - 0.75f) / 1.75f, 0.0f, 1.0f);
		const float NewLinDamp = FMath::Lerp(2.4f, 9.5f, RampAlpha);
		const float NewAngDamp = FMath::Lerp(4.5f, 14.5f, RampAlpha);
		for (FBodyInstance* BI : CharMesh->Bodies)
		{
			if (BI)
			{
				BI->LinearDamping = NewLinDamp;
				BI->AngularDamping = NewAngDamp;
				BI->UpdateDampingProperties();
			}
		}
	}

	// 3. Measure residual motion across pelvis & torso; freeze cleanly once settled (or hard cap at 4.0 s)
	float MaxLinearSpeed = 0.0f;
	float MaxAngularSpeedDeg = 0.0f;
	if (PelvisBI)
	{
		MaxLinearSpeed = static_cast<float>(PelvisBI->GetUnrealWorldVelocity().Size());
		MaxAngularSpeedDeg =
		    static_cast<float>(PelvisBI->GetUnrealWorldAngularVelocityInRadians().Size() * (180.0 / PI));
	}

	if (RagdollElapsedSeconds >= 0.55f && MaxLinearSpeed < 12.0f && MaxAngularSpeedDeg < 22.0f)
	{
		RagdollCalmSeconds += DeltaSeconds;
	}
	else
	{
		RagdollCalmSeconds = 0.0f;
	}

	if (RagdollCalmSeconds >= 0.55f || RagdollElapsedSeconds >= 4.0f)
	{
		FreezeSettledRagdoll();
	}
}

void ATributeCharacter::FreezeSettledRagdoll()
{
	if (bRagdollFrozen)
	{
		return;
	}

	bRagdollSettling = false;
	bRagdollFrozen = true;

	if (USkeletalMeshComponent* CharMesh = GetMesh())
	{
		for (FBodyInstance* BI : CharMesh->Bodies)
		{
			if (BI)
			{
				BI->SetUseCCD(false);
			}
		}
		// Lock final simulated bone transforms in place, sleep & disable Chaos physics to guarantee zero post-rest
		// jitter, sliding, or ongoing CPU overhead while preserving Visibility queries for arrows/inspection.
		CharMesh->bPauseAnims = true;
		CharMesh->bNoSkeletonUpdate = true;
		CharMesh->PutAllRigidBodiesToSleep();
		CharMesh->SetAllBodiesSimulatePhysics(false);
		CharMesh->SetSimulatePhysics(false);
		CharMesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		CharMesh->SetComponentTickEnabled(false);
	}

	if (!IsPlayerControlled())
	{
		SetActorTickEnabled(false);
	}
}

// =========================================================================
// [M2.03] 5-Archetype GAS Combat, Weapon Visuals, Hit-Stop & Recovery
// =========================================================================

namespace
{
const TCHAR* WeaponArchetypeToString(ECornucopiaWeaponArchetype Archetype)
{
	switch (Archetype)
	{
	case ECornucopiaWeaponArchetype::CombatKnife:
		return TEXT("CombatKnife");
	case ECornucopiaWeaponArchetype::Spear:
		return TEXT("Spear");
	case ECornucopiaWeaponArchetype::Hatchet:
		return TEXT("Hatchet");
	case ECornucopiaWeaponArchetype::RecurveBow:
		return TEXT("RecurveBow");
	case ECornucopiaWeaponArchetype::ImprovisedSling:
		return TEXT("ImprovisedSling");
	case ECornucopiaWeaponArchetype::Unarmed:
	default:
		return TEXT("Unarmed");
	}
}
} // namespace

ECornucopiaWeaponArchetype ATributeCharacter::ResolveArchetypeFromName(FName ArchetypeName)
{
	if (ArchetypeName == FName(TEXT("CombatKnife")))
	{
		return ECornucopiaWeaponArchetype::CombatKnife;
	}
	if (ArchetypeName == FName(TEXT("Spear")))
	{
		return ECornucopiaWeaponArchetype::Spear;
	}
	if (ArchetypeName == FName(TEXT("Hatchet")) || ArchetypeName == FName(TEXT("Machete")))
	{
		return ECornucopiaWeaponArchetype::Hatchet;
	}
	if (ArchetypeName == FName(TEXT("RecurveBow")))
	{
		return ECornucopiaWeaponArchetype::RecurveBow;
	}
	// WPN_Slingshot (ImprovisedSling) and WPN_Blowgun ("Blowgun") both belong to the charge-and-release
	// projectile-launcher family; the blowgun is differentiated by weapon-row-aware ammo (AMMO_PoisonDart),
	// flight profile, noise and toxicity (see UGA_RangedBow::ResolveRangedProfile).
	if (ArchetypeName == FName(TEXT("ImprovisedSling")) || ArchetypeName == FName(TEXT("Blowgun")))
	{
		return ECornucopiaWeaponArchetype::ImprovisedSling;
	}
	return ECornucopiaWeaponArchetype::Unarmed;
}

FName ATributeCharacter::GetRequiredAmmoIdForRow(const FItemDataRow& WeaponRow)
{
	if (WeaponRow.WeaponArchetype == FName(TEXT("Blowgun")))
	{
		return FName(TEXT("AMMO_PoisonDart"));
	}
	return GetRequiredAmmoIdForArchetype(ResolveArchetypeFromName(WeaponRow.WeaponArchetype));
}

FName ATributeCharacter::GetRequiredAmmoIdForArchetype(ECornucopiaWeaponArchetype Archetype)
{
	if (Archetype == ECornucopiaWeaponArchetype::RecurveBow)
	{
		return FName(TEXT("AMMO_Arrow"));
	}
	if (Archetype == ECornucopiaWeaponArchetype::ImprovisedSling)
	{
		return FName(TEXT("AMMO_SlingStone"));
	}
	return NAME_None;
}

bool ATributeCharacter::ResolveItemDataRow(FName QueryItemId, FName& OutCanonicalId, FItemDataRow& OutRow)
{
	return UInventoryComponent::ResolveItemRow(QueryItemId, OutCanonicalId, OutRow);
}

bool ATributeCharacter::EquipWeaponById(FName QueryItemId, bool bGrantStarterAmmo)
{
	const FString Lower = QueryItemId.ToString().TrimStartAndEnd().ToLower();
	if (QueryItemId.IsNone() || Lower == TEXT("unarmed") || Lower == TEXT("none"))
	{
		UnequipWeapon();
		return true;
	}

	FName CanonicalId;
	FItemDataRow ResolvedRow;
	if (!ResolveItemDataRow(QueryItemId, CanonicalId, ResolvedRow))
	{
		return false;
	}

	if (ResolvedRow.Category != FName(TEXT("Weapon")))
	{
		return false;
	}

	// Cancel active draw/block before swapping weapons
	if (UGA_RangedBow* BowAbility = ActiveBowAbility.Get())
	{
		BowAbility->ReleaseShot();
	}
	ReleaseBlockParry();

	// Ensure equipped weapon is tracked inside UInventoryComponent so weight & quick-slots stay authoritative
	if (InventoryComponent && !InventoryComponent->HasItem(CanonicalId, 1))
	{
		int32 AddedQty = 0;
		InventoryComponent->AddItem(CanonicalId, 1, AddedQty, /*bAutoAssignQuickSlot=*/true,
		                            /*bAutoEquipIfUnarmed=*/false, /*bIgnoreWeightLimit=*/bGrantStarterAmmo);
	}

	EquippedWeaponId = CanonicalId;
	EquippedWeaponRow = ResolvedRow;
	EquippedWeaponArchetype = ResolveArchetypeFromName(ResolvedRow.WeaponArchetype);

	if (InventoryComponent)
	{
		InventoryComponent->SyncActiveQuickSlotFromEquippedWeapon(EquippedWeaponId);
	}

	if (bGrantStarterAmmo)
	{
		const FName ReqAmmo = GetRequiredAmmoIdForRow(EquippedWeaponRow);
		if (ReqAmmo == FName(TEXT("AMMO_Arrow")) && GetAmmoCount(ReqAmmo) < 12)
		{
			AddAmmo(ReqAmmo, 12 - GetAmmoCount(ReqAmmo));
		}
		else if (ReqAmmo == FName(TEXT("AMMO_PoisonDart")) && GetAmmoCount(ReqAmmo) < 10)
		{
			AddAmmo(ReqAmmo, 10 - GetAmmoCount(ReqAmmo));
		}
		else if (ReqAmmo == FName(TEXT("AMMO_SlingStone")) && GetAmmoCount(ReqAmmo) < 16)
		{
			AddAmmo(ReqAmmo, 16 - GetAmmoCount(ReqAmmo));
		}
	}

	CreateOrUpdateEquippedWeaponVisual();
	if (CameraMode == ETributeCameraMode::Explore)
	{
		SetCameraMode(ETributeCameraMode::Combat);
	}

	SetLastCombatEventSummary(FString::Printf(
	    TEXT("EQUIPPED %s (%s | Dmg=%.0f Poise=%.0f Bleed=%.1f Reach=%.1fm)"), *EquippedWeaponId.ToString(),
	    WeaponArchetypeToString(EquippedWeaponArchetype), EquippedWeaponRow.BaseDamage, EquippedWeaponRow.PoiseDamage,
	    EquippedWeaponRow.BleedApplyRate, EquippedWeaponRow.RangeMeters));
	OnWeaponChanged.Broadcast(EquippedWeaponId, EquippedWeaponArchetype);
	return true;
}

void ATributeCharacter::UnequipWeapon()
{
	if (UGA_RangedBow* BowAbility = ActiveBowAbility.Get())
	{
		BowAbility->ReleaseShot();
	}
	ReleaseBlockParry();

	EquippedWeaponId = NAME_None;
	EquippedWeaponRow = FItemDataRow{};
	EquippedWeaponArchetype = ECornucopiaWeaponArchetype::Unarmed;
	if (InventoryComponent)
	{
		InventoryComponent->SyncActiveQuickSlotFromEquippedWeapon(NAME_None);
	}
	DestroyEquippedWeaponVisual();
	bIsAiming = false;
	bRangedAimHoldStarted = false;
	if (CameraMode == ETributeCameraMode::Combat || CameraMode == ETributeCameraMode::BowADS)
	{
		SetCameraMode(ETributeCameraMode::Explore);
	}
	RefreshMovementRotationPolicy();
	OnWeaponChanged.Broadcast(EquippedWeaponId, EquippedWeaponArchetype);
}

bool ATributeCharacter::CycleEquippedWeapon(int32 Delta)
{
	// Prefer cycling through real weapons carried in UInventoryComponent first
	if (InventoryComponent && InventoryComponent->CycleOwnedWeapons(Delta))
	{
		return true;
	}

	static const FName CycleOrder[] = {
	    FName(TEXT("WPN_CombatKnife")),     FName(TEXT("WPN_ThrowingKnife")), FName(TEXT("WPN_HuntingSpear")),
	    FName(TEXT("WPN_Hatchet")),         FName(TEXT("WPN_Machete")),       FName(TEXT("WPN_RecurveBow")),
	    FName(TEXT("WPN_ImprovisedSling")), FName(TEXT("WPN_Sickle")),        FName(TEXT("WPN_ArenaSword")),
	    FName(TEXT("WPN_Trident")),         FName(TEXT("WPN_BattleAxe")),     FName(TEXT("WPN_SpikedMace")),
	    FName(TEXT("WPN_Slingshot")),       FName(TEXT("WPN_Blowgun")),
	};
	constexpr int32 NumWeapons = UE_ARRAY_COUNT(CycleOrder);

	WeaponCycleIndex = (WeaponCycleIndex + Delta) % NumWeapons;
	if (WeaponCycleIndex < 0)
	{
		WeaponCycleIndex += NumWeapons;
	}
	return EquipWeaponById(CycleOrder[WeaponCycleIndex], /*bGrantStarterAmmo=*/true);
}

int32 ATributeCharacter::GetAmmoCount(FName AmmoItemId) const
{
	if (InventoryComponent)
	{
		return InventoryComponent->GetItemCount(AmmoItemId);
	}
	if (const int32* Found = AmmoCounts.Find(AmmoItemId))
	{
		return *Found;
	}
	return 0;
}

void ATributeCharacter::AddAmmo(FName AmmoItemId, int32 Delta)
{
	if (AmmoItemId.IsNone() || Delta == 0)
	{
		return;
	}

	if (InventoryComponent)
	{
		if (Delta > 0)
		{
			int32 AddedQty = 0;
			InventoryComponent->AddItem(AmmoItemId, Delta, AddedQty, /*bAutoAssignQuickSlot=*/false,
			                            /*bAutoEquipIfUnarmed=*/false, /*bIgnoreWeightLimit=*/true);
		}
		else
		{
			InventoryComponent->RemoveItem(AmmoItemId, -Delta);
		}
		return;
	}

	int32& Count = AmmoCounts.FindOrAdd(AmmoItemId);
	Count = FMath::Max(0, Count + Delta);
}

bool ATributeCharacter::ConsumeAmmo(FName AmmoItemId, int32 Count)
{
	if (AmmoItemId.IsNone() || Count <= 0)
	{
		return true;
	}

	if (InventoryComponent)
	{
		return InventoryComponent->RemoveItem(AmmoItemId, Count);
	}

	int32* Found = AmmoCounts.Find(AmmoItemId);
	if (!Found || *Found < Count)
	{
		return false;
	}
	*Found -= Count;
	return true;
}

bool ATributeCharacter::RequestMeleeAttack(bool bHeavy)
{
	if (!AbilitySystemComponent || bIsDead || IsPodiumLocked())
	{
		return false;
	}

	bPendingHeavyAttack = bHeavy;
	const bool bActivated = AbilitySystemComponent->TryActivateAbilityByClass(UGA_MeleeAttack::StaticClass());
	if (!bActivated)
	{
		bPendingHeavyAttack = false;
	}
	return bActivated;
}

bool ATributeCharacter::RequestBlockParry(bool bTapParryOnly)
{
	if (!AbilitySystemComponent || bIsDead || IsPodiumLocked())
	{
		return false;
	}

	bPendingTapParryOnly = bTapParryOnly;
	const bool bActivated = AbilitySystemComponent->TryActivateAbilityByClass(UGA_BlockParry::StaticClass());
	if (!bActivated)
	{
		bPendingTapParryOnly = false;
	}
	return bActivated;
}

void ATributeCharacter::ReleaseBlockParry()
{
	if (UGA_BlockParry* BlockAbility = ActiveBlockParryAbility.Get())
	{
		BlockAbility->ReleaseBlockInput();
	}
}

bool ATributeCharacter::RequestThrowWeapon()
{
	if (!AbilitySystemComponent || bIsDead || IsPodiumLocked())
	{
		return false;
	}
	return AbilitySystemComponent->TryActivateAbilityByClass(UGA_ThrowWeapon::StaticClass());
}

bool ATributeCharacter::RequestDodge()
{
	if (!AbilitySystemComponent || bIsDead || IsPodiumLocked() || IsSnared())
	{
		return false;
	}
	return AbilitySystemComponent->TryActivateAbilityByClass(UGA_Dodge::StaticClass());
}

bool ATributeCharacter::RequestBowDraw()
{
	if (!AbilitySystemComponent || bIsDead || IsPodiumLocked() || !IsRangedWeaponEquipped())
	{
		return false;
	}
	if (IsBowDrawing())
	{
		return true;
	}
	return AbilitySystemComponent->TryActivateAbilityByClass(UGA_RangedBow::StaticClass());
}

void ATributeCharacter::ReleaseBowDraw()
{
	if (UGA_RangedBow* ActiveBow = ActiveBowAbility.Get())
	{
		ActiveBow->ReleaseShot();
	}
	bRangedAimHoldStarted = false;
}

void ATributeCharacter::SetAIWantsToSprint(bool bShouldSprint)
{
	if (bShouldSprint && !bIsDead && !IsPodiumLocked() && !bIsCrouched && !IsConsuming() && !IsCrafting())
	{
		bWantsToSprint = true;
	}
	else
	{
		bWantsToSprint = false;
	}
}

void ATributeCharacter::SetAIWantsToCrouch(bool bShouldCrouch)
{
	if (bShouldCrouch)
	{
		bWantsToSprint = false;
		if (!bIsCrouched)
		{
			Crouch();
		}
	}
	else if (bIsCrouched)
	{
		UnCrouch();
	}
}

bool ATributeCharacter::RequestConsumeItem(FName ItemId)
{
	if (!AbilitySystemComponent || !InventoryComponent || bIsDead || IsPodiumLocked() || ItemId.IsNone())
	{
		return false;
	}
	PendingConsumeItemId = ItemId;
	const bool bActivated = AbilitySystemComponent->TryActivateAbilityByClass(UGA_ConsumeItem::StaticClass());
	if (!bActivated)
	{
		PendingConsumeItemId = NAME_None;
	}
	return bActivated;
}

AWireSnareTrapActor* ATributeCharacter::DeployWireSnareTrap(FName ItemId)
{
	UWorld* World = GetWorld();
	if (!World || !InventoryComponent || bIsDead || IsPodiumLocked())
	{
		return nullptr;
	}

	const FName QueryId = ItemId.IsNone() ? FName(TEXT("TRAP_Snare")) : ItemId;
	FName CanonicalId;
	FItemDataRow Row;
	if (!UInventoryComponent::ResolveItemRow(QueryId, CanonicalId, Row) || Row.Category != FName(TEXT("Trap")) ||
	    !InventoryComponent->HasItem(CanonicalId, 1))
	{
		return nullptr;
	}

	// Ground-snap ~110 cm in front of the player along their horizontal facing vector
	const FVector Forward2D = GetActorForwardVector().GetSafeNormal2D();
	const FVector DeployXY = GetActorLocation() + (Forward2D.IsNearlyZero() ? FVector::ForwardVector : Forward2D) *
	                                                  AWireSnareTrapActor::DefaultDeployForwardDistanceCm;

	float GroundZ = static_cast<float>(GetActorLocation().Z) - DefaultCapsuleHalfHeightCm;
	FVector SurfaceNormal = FVector::UpVector;

	FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(CornucopiaDeploySnareSnap), /*bTraceComplex=*/false, this);
	FHitResult GroundHit;
	if (World->LineTraceSingleByChannel(GroundHit, FVector(DeployXY.X, DeployXY.Y, GetActorLocation().Z + 220.0f),
	                                    FVector(DeployXY.X, DeployXY.Y, GetActorLocation().Z - 550.0f), ECC_WorldStatic,
	                                    TraceParams))
	{
		GroundZ = static_cast<float>(GroundHit.ImpactPoint.Z);
		SurfaceNormal = GroundHit.ImpactNormal.GetSafeNormal();
	}
	else if (const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
	{
		if (!ArenaGen->GetTerrainChunks().IsEmpty())
		{
			GroundZ = ArenaGen->SampleHeightAtWorldXY(static_cast<float>(DeployXY.X), static_cast<float>(DeployXY.Y));
		}
	}

	const FVector SpawnLoc(DeployXY.X, DeployXY.Y, GroundZ);
	const FRotator SpawnRot =
	    FRotationMatrix::MakeFromZX(SurfaceNormal, Forward2D.IsNearlyZero() ? FVector::ForwardVector : Forward2D)
	        .Rotator();
	const FTransform SpawnXform(SpawnRot, SpawnLoc);

	AWireSnareTrapActor* Trap = World->SpawnActorDeferred<AWireSnareTrapActor>(
	    AWireSnareTrapActor::StaticClass(), SpawnXform, this, this, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Trap)
	{
		return nullptr;
	}

	if (!InventoryComponent->RemoveItem(CanonicalId, 1))
	{
		Trap->Destroy();
		return nullptr;
	}

	const float EffectiveDamage =
	    (Row.BaseDamage > KINDA_SMALL_NUMBER) ? Row.BaseDamage : AWireSnareTrapActor::DefaultSnareDamage;
	const float EffectiveBleed = FMath::Max(AWireSnareTrapActor::DefaultBleedRateApply, Row.BleedApplyRate);

	Trap->FinishSpawning(SpawnXform);
	Trap->InitializeTrap(this, AWireSnareTrapActor::DefaultArmDelaySeconds, EffectiveDamage, EffectiveBleed,
	                     AWireSnareTrapActor::DefaultSnareRootDurationSeconds);
	NotifyTrapDeployStarted();

	if (UCornucopiaAudioSubsystem* AudioSub = World->GetSubsystem<UCornucopiaAudioSubsystem>())
	{
		AudioSub->PlayWeaponImpact(SpawnLoc, this, ECornucopiaWeaponArchetype::CombatKnife, /*bHeavyImpact=*/false);
	}

	SetLastCombatEventSummary(TEXT("WIRE SNARE DEPLOYED — ARMS IN 0.8s"));
	UE_LOG(LogCornucopia, Log, TEXT("ATributeCharacter[%d] deployed AWireSnareTrapActor (%s) at %s"), TributeId,
	       *CanonicalId.ToString(), *SpawnLoc.ToCompactString());
	return Trap;
}

bool ATributeCharacter::RequestFieldCraft(FName RecipeId)
{
	if (!CraftingComponent || bIsDead || IsPodiumLocked() || RecipeId.IsNone())
	{
		return false;
	}
	return CraftingComponent->StartCraftingRecipe(RecipeId);
}

void ATributeCharacter::HandlePrimaryAttackPressed()
{
	if (bIsDead || IsPodiumLocked())
	{
		return;
	}

	if (IsRangedWeaponEquipped())
	{
		// LMB draws/spins up (auto-zooming if RMB isn't held) and fires on LMB release.
		bWantsToSprint = false;
		if (!ActiveBowAbility.IsValid() && AbilitySystemComponent)
		{
			AbilitySystemComponent->TryActivateAbilityByClass(UGA_RangedBow::StaticClass());
		}
		return;
	}

	RequestMeleeAttack(/*bHeavy=*/false);
}

void ATributeCharacter::HandlePrimaryAttackReleased()
{
	if (UGA_RangedBow* ActiveBow = ActiveBowAbility.Get())
	{
		ActiveBow->ReleaseShot();
	}
}

void ATributeCharacter::HandleHeavyAttackPressed()
{
	if (bIsDead || IsPodiumLocked())
	{
		return;
	}
	RequestMeleeAttack(/*bHeavy=*/true);
}

void ATributeCharacter::HandleParryPressed()
{
	if (bIsDead || IsPodiumLocked())
	{
		return;
	}
	RequestBlockParry(/*bTapParryOnly=*/true);
}

void ATributeCharacter::HandleThrowWeaponPressed()
{
	if (bIsDead || IsPodiumLocked())
	{
		return;
	}
	RequestThrowWeapon();
}

void ATributeCharacter::HandleDodgePressed()
{
	if (bIsDead || IsPodiumLocked())
	{
		return;
	}
	RequestDodge();
}

void ATributeCharacter::HandleEquipOrInteractPressed()
{
	if (bIsDead || IsPodiumLocked())
	{
		return;
	}

	TryInteractOrRecoverNearby();
}

void ATributeCharacter::HandleCycleWeaponPressed(int32 Delta)
{
	if (bIsDead || IsPodiumLocked())
	{
		return;
	}
	CycleEquippedWeapon(Delta);
}

void ATributeCharacter::HandleQuickSlotPressed(int32 SlotIndex)
{
	if (bIsDead || IsPodiumLocked())
	{
		return;
	}

	if (InventoryComponent && InventoryComponent->ActivateQuickSlot(SlotIndex))
	{
		return;
	}
}

void ATributeCharacter::SetTributeId(int32 InTributeId)
{
	SetTributeIdentity(InTributeId, CornucopiaRoster::ResolveDistrictNumber(InTributeId),
	                   CornucopiaRoster::ResolveBodyVariant(InTributeId));
}

void ATributeCharacter::SetTributeIdentity(int32 InTributeId, int32 InDistrictNumber, ETributeBodyVariant InBodyVariant)
{
	TributeId = InTributeId;
	DistrictNumber = FMath::Clamp(InDistrictNumber, 1, CornucopiaRoster::NumDistricts);
	BodyVariant = InBodyVariant;

	if (AbilitySystemComponent)
	{
		AbilitySystemComponent->ApplyVitalsDecayStaggerForTributeId(TributeId);
	}
	if (GetMesh())
	{
		TryHydrateCharacterMesh();
	}
	if (TributeId >= 0 && !bIsTrainingDummy)
	{
		if (UWorld* World = GetWorld())
		{
			if (UTributeTrustSubsystem* TrustSub = World->GetSubsystem<UTributeTrustSubsystem>())
			{
				TrustSub->RegisterTribute(this);
			}
		}
	}
}

void ATributeCharacter::HandleDropItemPressed()
{
	if (bIsDead || IsPodiumLocked() || !InventoryComponent)
	{
		return;
	}
	InventoryComponent->DropActiveItem();
}

void ATributeCharacter::HandleTruceTogglePressed()
{
	if (bIsDead || IsPodiumLocked())
	{
		return;
	}

	UWorld* World = GetWorld();
	UTributeTrustSubsystem* TrustSub = World ? World->GetSubsystem<UTributeTrustSubsystem>() : nullptr;
	if (!TrustSub || !TrustSub->IsMatrixInitialized())
	{
		return;
	}

	const FTruceInteractionInfo TargetInfo = TrustSub->FindFocusedTruceTarget(this);
	if (!TargetInfo.bValid || !TargetInfo.TargetBot.IsValid())
	{
		SetLastCombatEventSummary(TEXT("AIM AT A NEARBY TRIBUTE (<=12M) AND PRESS [T] TO PROPOSE OR BREAK TRUCE"));
		return;
	}

	FString Feedback;
	TrustSub->HandlePlayerTruceAction(this, TargetInfo.TargetBot.Get(), Feedback);
}

bool ATributeCharacter::TryInteractOrRecoverNearby(float SearchRadiusCm)
{
	if (!InventoryComponent)
	{
		return false;
	}

	const FFocusedInteractTarget Target = InventoryComponent->FindBestInteractTarget(SearchRadiusCm);
	if (!Target.bValid)
	{
		return false;
	}

	if (Target.bIsProjectileRecovery)
	{
		if (ACornucopiaProjectile* Proj = Target.ProjectileActor.Get())
		{
			const bool bOk = Proj->TryRecoverByTribute(this);
			CachedFocusedInteractTarget = InventoryComponent->FindBestInteractTarget(SearchRadiusCm);
			return bOk;
		}
		return false;
	}

	if (ALootPickupActor* Loot = Target.LootActor.Get())
	{
		const bool bOk = InventoryComponent->PickupWorldLoot(Loot);
		CachedFocusedInteractTarget = InventoryComponent->FindBestInteractTarget(SearchRadiusCm);
		return bOk;
	}

	return false;
}

void ATributeCharacter::TriggerCombatHitStop(float DurationSeconds, float TimeDilation)
{
	UWorld* World = GetWorld();
	if (!World || DurationSeconds <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	const double TargetEnd = World->GetTimeSeconds() + static_cast<double>(DurationSeconds);
	if (TargetEnd > HitStopEndWorldTime)
	{
		HitStopEndWorldTime = TargetEnd;
		CustomTimeDilation = FMath::Clamp(TimeDilation, 0.02f, 1.0f);
		World->GetTimerManager().ClearTimer(HitStopTimerHandle);
		World->GetTimerManager().SetTimer(HitStopTimerHandle, this, &ATributeCharacter::ClearCombatHitStop,
		                                  DurationSeconds, false);
	}
}

void ATributeCharacter::ClearCombatHitStop()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(HitStopTimerHandle);
	}
	HitStopEndWorldTime = -1.0;
	CustomTimeDilation = 1.0f;
}

void ATributeCharacter::GetWeaponWorldSegment(FVector& OutBase, FVector& OutTip) const
{
	if (const USkeletalMeshComponent* SkelMesh = GetMesh())
	{
		if (SkelMesh->DoesSocketExist(FName(TEXT("weapon_base"))) &&
		    SkelMesh->DoesSocketExist(FName(TEXT("weapon_tip"))))
		{
			OutBase = SkelMesh->GetSocketLocation(FName(TEXT("weapon_base")));
			OutTip = SkelMesh->GetSocketLocation(FName(TEXT("weapon_tip")));
			return;
		}
	}

	const float ReachCm = FMath::Clamp(EquippedWeaponRow.RangeMeters * 100.0f, 130.0f, 300.0f);
	if (EquippedWeaponMesh && EquippedWeaponMesh->IsVisible())
	{
		OutBase = EquippedWeaponMesh->GetComponentLocation();
		OutTip = OutBase + EquippedWeaponMesh->GetForwardVector() * ReachCm;
		return;
	}

	OutBase = GetActorLocation() + FVector(0.0f, 0.0f, 32.0f) + GetActorRightVector() * 18.0f;
	OutTip = OutBase + GetActorForwardVector() * ReachCm;
}

void ATributeCharacter::TickCombat(float DeltaSeconds)
{
	UpdateMeleeAimAlignment(DeltaSeconds);

	if (UGA_MeleeAttack* Melee = ActiveMeleeAbility.Get())
	{
		Melee->TickActiveSwing(DeltaSeconds);
	}
	if (UGA_RangedBow* Bow = ActiveBowAbility.Get())
	{
		Bow->TickBowDraw(DeltaSeconds);
	}
	if (UGA_Dodge* Dodge = ActiveDodgeAbility.Get())
	{
		Dodge->TickDodge(DeltaSeconds);
	}
	if (UGA_FieldCraft* Craft = ActiveFieldCraftAbility.Get())
	{
		Craft->TickFieldCraft(DeltaSeconds);
	}
	if (UGA_ConsumeItem* Consume = ActiveConsumeAbility.Get())
	{
		Consume->TickConsume(DeltaSeconds);
	}

	// Scan for world pickup / projectile recovery prompt for player tributes (throttled to 10 Hz)
	if (IsPlayerControlled() && InventoryComponent)
	{
		InteractScanCooldownRemaining -= DeltaSeconds;
		if (InteractScanCooldownRemaining <= 0.0f)
		{
			InteractScanCooldownRemaining = 0.10f;
			CachedFocusedInteractTarget =
			    InventoryComponent->FindBestInteractTarget(UInventoryComponent::DefaultInteractRadiusCm);
		}
	}

	UpdateWeaponVisualPose(DeltaSeconds);
}

void ATributeCharacter::CreateOrUpdateEquippedWeaponVisual()
{
	if (EquippedWeaponId.IsNone() || EquippedWeaponArchetype == ECornucopiaWeaponArchetype::Unarmed)
	{
		DestroyEquippedWeaponVisual();
		return;
	}

	if (!EquippedWeaponMesh)
	{
		EquippedWeaponMesh = NewObject<UDynamicMeshComponent>(this, TEXT("EquippedWeaponMesh_Runtime"));
		EquippedWeaponMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		EquippedWeaponMesh->SetGenerateOverlapEvents(false);
		EquippedWeaponMesh->SetCanEverAffectNavigation(false);
		EquippedWeaponMesh->SetCastShadow(true);
		EquippedWeaponMesh->PrimaryComponentTick.bCanEverTick = false;
		EquippedWeaponMesh->PrimaryComponentTick.bStartWithTickEnabled = false;
		EquippedWeaponMesh->RegisterComponent();
		EquippedWeaponMesh->SetComponentTickEnabled(false);
	}

	// Attach to SkeletalMesh hand/weapon socket if hydrated (RecurveBow -> left bow-hand, melee/sling -> right hand)
	USceneComponent* AttachParent = RootComponent;
	FName AttachSocket = NAME_None;
	FVector BaseRelLoc(32.0f, 24.0f, 24.0f);
	FRotator BaseRelRot(0.0f, 0.0f, 0.0f);

	const FWeaponGripManifestEntry* ManifestEntry = FWeaponGripManifest::FindEntry(EquippedWeaponId);
	const bool bUseLeftBowHand = ManifestEntry ? (ManifestEntry->AttachSocket == FName(TEXT("weapon_l")))
	                                           : (EquippedWeaponArchetype == ECornucopiaWeaponArchetype::RecurveBow ||
	                                              EquippedWeaponId == FName(TEXT("WPN_Slingshot")));
	const FName PreferredSocket = ManifestEntry ? ManifestEntry->AttachSocket
	                                            : (bUseLeftBowHand ? FName(TEXT("weapon_l")) : FName(TEXT("weapon_r")));
	const FName FallbackHandBone = bUseLeftBowHand ? FName(TEXT("hand_l")) : FName(TEXT("hand_r"));
	bUsingManifestWeaponSocket = false;

	if (USkeletalMeshComponent* SkelMesh = GetMesh())
	{
		if (SkelMesh->GetSkeletalMeshAsset() != nullptr)
		{
			if (SkelMesh->DoesSocketExist(PreferredSocket))
			{
				AttachParent = SkelMesh;
				AttachSocket = PreferredSocket;
				BaseRelLoc = FVector::ZeroVector;
				BaseRelRot = FRotator::ZeroRotator;
				bUsingManifestWeaponSocket = true;
			}
			else if (SkelMesh->GetBoneIndex(FallbackHandBone) != INDEX_NONE)
			{
				AttachParent = SkelMesh;
				AttachSocket = FallbackHandBone;

				if (bUseLeftBowHand)
				{
					// On UE5 TutorialTPP hand_l (left-handed): +X = fingers/forward, -Z = thumb/up, -Y = palm hollow.
					// Cooked SM_WPN_RecurveBow has its riser grip at origin (0,0,0), so (+8.5, -4.2, 0.0) seats the
					// riser squarely inside the closed left palm with upright limbs (+Z -> hand_l -Z).
					BaseRelLoc = FVector(8.5f, -4.2f, 0.0f);
					BaseRelRot =
					    FRotationMatrix::MakeFromXZ(FVector(1.0f, 0.0f, 0.0f), FVector(0.0f, 0.0f, -1.0f)).Rotator();
				}
				else
				{
					// On UE5 TutorialTPP hand_r (left-handed): -X = fingers/forward, +Z = thumb/up, +Y = palm hollow.
					// Measured palm hollow center is (-8.5, +4.2, 0.0) cm so every weapon grip sits inside the palm.
					if (EquippedWeaponId == FName(TEXT("WPN_Blowgun")))
					{
						// Bamboo blowgun held level along right hand fingers (-X forward, +Z sight up).
						BaseRelLoc = FVector(-8.0f, 3.8f, 0.0f);
						BaseRelRot = FRotationMatrix::MakeFromXZ(FVector(-1.0f, 0.0f, 0.0f), FVector(0.0f, 0.0f, 1.0f))
						                 .Rotator();
					}
					else if (EquippedWeaponArchetype == ECornucopiaWeaponArchetype::Spear)
					{
						// Two-handed spear / trident shaft seated inside right rear palm, angled slightly forward-up
						// toward the lead hand (~44 cm ahead along +X).
						BaseRelLoc = FVector(-7.2f, 3.6f, 0.5f);
						BaseRelRot =
						    FRotationMatrix::MakeFromXZ(FVector(-0.96f, 0.0f, 0.28f), FVector(0.28f, 0.0f, 0.96f))
						        .Rotator();
					}
					else if (EquippedWeaponArchetype == ECornucopiaWeaponArchetype::Hatchet)
					{
						const bool bIsMachete = (EquippedWeaponId == FName(TEXT("WPN_Machete")));
						const bool bIsBattleAxe = (EquippedWeaponId == FName(TEXT("WPN_BattleAxe")));
						if (bIsBattleAxe)
						{
							// Two-handed diagonal Battle Axe carry across torso (hand_r upper wrap, hand_l lower haft)
							BaseRelLoc = FVector(-7.5f, 3.8f, 0.0f);
							BaseRelRot = FRotationMatrix::MakeFromXZ(FVector(-0.78f, 0.25f, 0.57f).GetSafeNormal(),
							                                         FVector(0.57f, 0.0f, 0.82f).GetSafeNormal())
							                 .Rotator();
						}
						else if (bIsMachete)
						{
							// Machete gripped inside palm, heavy blade angled forward-up (~31 deg)
							BaseRelLoc = FVector(-7.5f, 3.8f, 0.0f);
							BaseRelRot = FRotationMatrix::MakeFromXZ(FVector(-0.52f, 0.0f, 0.854f),
							                                         FVector(-0.854f, 0.0f, -0.52f))
							                 .Rotator();
						}
						else
						{
							// Hatchet / SpikedMace / ArenaSword handle seated inside palm rising along thumb (+Z)
							BaseRelLoc = FVector(-7.5f, 3.8f, 0.0f);
							BaseRelRot = FRotationMatrix::MakeFromXZ(FVector(-0.32f, 0.0f, 0.947f),
							                                         FVector(-0.947f, 0.0f, -0.32f))
							                 .Rotator();
						}
					}
					else if (EquippedWeaponArchetype == ECornucopiaWeaponArchetype::ImprovisedSling)
					{
						// Cooked SM_WPN_ImprovisedSling has its finger loop at +X and leather pouch at -X (-31.2 cm).
						// Orient weapon +X inward/forward so the cords & pouch (-X) trail outward (-Y) and backward
						// (+X).
						BaseRelLoc = FVector(-8.5f, 4.2f, 0.0f);
						const FVector LoopDir = FVector(-0.55f, 0.78f, 0.30f).GetSafeNormal();
						BaseRelRot = FRotationMatrix::MakeFromXZ(LoopDir, FVector(0.0f, 0.0f, 1.0f)).Rotator();
					}
					else
					{
						// CombatKnife / ThrowingKnife / Sickle seated squarely inside palm
						BaseRelLoc = FVector(-8.5f, 4.2f, 0.0f);
						BaseRelRot =
						    FRotationMatrix::MakeFromXZ(FVector(-0.92f, 0.0f, 0.39f), FVector(0.39f, 0.0f, 0.92f))
						        .Rotator();
					}
				}
			}
		}
	}

	EquippedWeaponMesh->AttachToComponent(AttachParent, FAttachmentTransformRules::SnapToTargetNotIncludingScale,
	                                      AttachSocket);
	EquippedWeaponMesh->SetRelativeLocationAndRotation(BaseRelLoc, BaseRelRot);

	// Build crisp procedural weapon silhouette oriented along +X
	UE::Geometry::FDynamicMesh3 WeaponDynMesh;
	WeaponDynMesh.EnableAttributes();
	WeaponDynMesh.Attributes()->EnablePrimaryColors();
	WeaponDynMesh.Attributes()->EnableMaterialID();

	const FVector4f SteelC(0.84f, 0.86f, 0.90f, 1.0f);
	const FVector4f WoodC(0.36f, 0.21f, 0.10f, 1.0f);
	const FVector4f GoldC(0.90f, 0.70f, 0.18f, 1.0f);

	if (EquippedWeaponArchetype == ECornucopiaWeaponArchetype::Spear)
	{
		AppendFallbackBox(WeaponDynMesh, FVector3d(42.0, 0.0, 0.0), FVector3d(78.0, 2.0, 2.0), WoodC, 1);
		AppendFallbackBox(WeaponDynMesh, FVector3d(122.0, 0.0, 0.0), FVector3d(4.0, 3.0, 3.0), GoldC, 2);
		AppendFallbackBox(WeaponDynMesh, FVector3d(140.0, 0.0, 0.0), FVector3d(16.0, 4.8, 1.8), SteelC, 0);
	}
	else if (EquippedWeaponArchetype == ECornucopiaWeaponArchetype::Hatchet)
	{
		const bool bIsMachete = (EquippedWeaponId == FName(TEXT("WPN_Machete")));
		if (bIsMachete)
		{
			AppendFallbackBox(WeaponDynMesh, FVector3d(6.0, 0.0, 0.0), FVector3d(9.0, 2.0, 2.4), WoodC, 1);
			AppendFallbackBox(WeaponDynMesh, FVector3d(16.0, 0.0, 0.0), FVector3d(2.0, 4.2, 3.0), GoldC, 2);
			AppendFallbackBox(WeaponDynMesh, FVector3d(46.0, 0.0, 2.0), FVector3d(29.0, 1.4, 4.8), SteelC, 0);
		}
		else
		{
			AppendFallbackBox(WeaponDynMesh, FVector3d(20.0, 0.0, 0.0), FVector3d(22.0, 2.0, 2.5), WoodC, 1);
			AppendFallbackBox(WeaponDynMesh, FVector3d(38.0, 0.0, 0.0), FVector3d(3.0, 3.0, 3.2), GoldC, 2);
			AppendFallbackBox(WeaponDynMesh, FVector3d(46.0, 0.0, 8.0), FVector3d(10.0, 2.2, 11.0), SteelC, 0);
		}
	}
	else if (EquippedWeaponArchetype == ECornucopiaWeaponArchetype::RecurveBow)
	{
		// Sculpted curved hunting recurve bow: contoured leather-wrapped riser + arrow rest shelf +
		// 6-segment articulated S-curve upper & lower recurve limbs tapering to brushed-gold horn tip caps.
		// (+X = forward toward target, ±Z = upper/lower limbs, Y = slender lateral bow width)
		const FVector3d RiserPts[] = {
		    FVector3d(9.0, 0.0, -14.0), FVector3d(10.4, 0.0, -7.0), FVector3d(10.6, 0.0, 0.0),
		    FVector3d(10.4, 0.0, 7.0),  FVector3d(9.0, 0.0, 14.0),
		};
		for (int32 i = 0; i < UE_ARRAY_COUNT(RiserPts) - 1; ++i)
		{
			const bool bIsGrip = (i == 1 || i == 2);
			AppendOrientedBeamXZ(WeaponDynMesh, RiserPts[i], RiserPts[i + 1], bIsGrip ? 1.55 : 1.70,
			                     bIsGrip ? 1.55 : 1.70, bIsGrip ? 1.85 : 1.75, bIsGrip ? 1.85 : 1.75,
			                     bIsGrip ? GoldC : WoodC, bIsGrip ? 2 : 1);
		}
		// Subtle arrow-rest shelf ledge on the sight window (+Y inward side)
		AppendFallbackBox(WeaponDynMesh, FVector3d(10.0, 1.9, 3.8), FVector3d(1.6, 0.9, 0.6), GoldC, 2);

		// Sweeping articulated S-curve recurve upper & lower limbs (backward belly -> forward recurve hook tips)
		const FVector3d LimbProfile[] = {
		    FVector3d(9.0, 0.0, 14.0),  FVector3d(6.4, 0.0, 25.0),  FVector3d(1.6, 0.0, 37.0),
		    FVector3d(-4.4, 0.0, 48.0), FVector3d(-8.6, 0.0, 56.0), FVector3d(-5.8, 0.0, 62.5),
		};
		const double LimbHalfW[] = {1.65, 1.50, 1.32, 1.12, 0.94, 0.78};
		const double LimbHalfT[] = {1.50, 1.28, 1.08, 0.90, 0.78, 0.68};

		for (int32 Side = -1; Side <= 1; Side += 2)
		{
			for (int32 s = 0; s < UE_ARRAY_COUNT(LimbProfile) - 1; ++s)
			{
				const FVector3d P0(LimbProfile[s].X, 0.0, LimbProfile[s].Z * Side);
				const FVector3d P1(LimbProfile[s + 1].X, 0.0, LimbProfile[s + 1].Z * Side);
				const bool bTipSegment = (s == UE_ARRAY_COUNT(LimbProfile) - 2);
				AppendOrientedBeamXZ(WeaponDynMesh, P0, P1, LimbHalfW[s], LimbHalfW[s + 1], LimbHalfT[s],
				                     LimbHalfT[s + 1], bTipSegment ? GoldC : WoodC, bTipSegment ? 2 : 1);
			}
			// Crisp brushed-gold horn nock cap at each recurve tip
			AppendFallbackBox(WeaponDynMesh, FVector3d(-5.8, 0.0, 62.5 * Side), FVector3d(1.1, 0.95, 1.2), GoldC, 2);
		}
	}
	else if (EquippedWeaponArchetype == ECornucopiaWeaponArchetype::ImprovisedSling)
	{
		// Leather pouch + twin retention cords
		AppendFallbackBox(WeaponDynMesh, FVector3d(12.0, 0.0, -14.0), FVector3d(4.5, 6.0, 3.5), WoodC, 1);
		AppendFallbackBox(WeaponDynMesh, FVector3d(6.0, -3.5, -7.0), FVector3d(1.0, 0.8, 10.0), GoldC, 2);
		AppendFallbackBox(WeaponDynMesh, FVector3d(6.0, +3.5, -7.0), FVector3d(1.0, 0.8, 10.0), GoldC, 2);
	}
	else
	{
		// Combat Knife
		AppendFallbackBox(WeaponDynMesh, FVector3d(4.0, 0.0, 0.0), FVector3d(7.5, 1.8, 2.2), WoodC, 1);
		AppendFallbackBox(WeaponDynMesh, FVector3d(12.0, 0.0, 0.0), FVector3d(1.5, 4.5, 2.6), GoldC, 2);
		AppendFallbackBox(WeaponDynMesh, FVector3d(26.0, 0.0, 0.0), FVector3d(13.0, 1.4, 2.2), SteelC, 0);
	}

	// Prefer cooked Skeletal Mesh weapons first (e.g. SK_WPN_RecurveBow with 'BowDraw' morph target & real string);
	// fall back to cooked StaticMesh (/Game/Cornucopia/Weapons/SM_*), then procedural silhouette.
	USkeletalMesh* CookedSkeletalWeapon = CornucopiaWeaponAssets::TryLoadCookedSkeletalMesh(EquippedWeaponId);
	UStaticMesh* CookedWeaponMesh =
	    CookedSkeletalWeapon ? nullptr : CornucopiaWeaponAssets::TryLoadCookedStaticMesh(EquippedWeaponId);
	if (CookedSkeletalWeapon)
	{
		if (!EquippedWeaponSkeletalMesh)
		{
			EquippedWeaponSkeletalMesh =
			    NewObject<USkeletalMeshComponent>(this, TEXT("EquippedWeaponSkeletalMesh_Runtime"));
			EquippedWeaponSkeletalMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			EquippedWeaponSkeletalMesh->SetGenerateOverlapEvents(false);
			EquippedWeaponSkeletalMesh->SetCanEverAffectNavigation(false);
			EquippedWeaponSkeletalMesh->SetCastShadow(true);
			EquippedWeaponSkeletalMesh->PrimaryComponentTick.bCanEverTick = true;
			EquippedWeaponSkeletalMesh->VisibilityBasedAnimTickOption =
			    EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
			EquippedWeaponSkeletalMesh->RegisterComponent();
		}
		EquippedWeaponSkeletalMesh->AttachToComponent(EquippedWeaponMesh,
		                                              FAttachmentTransformRules::SnapToTargetNotIncludingScale);
		const FVector SkelRelLoc = (bUsingManifestWeaponSocket && ManifestEntry)
		                               ? ManifestEntry->GripPrimaryAttachOffsetInvUE5Cm
		                               : FVector::ZeroVector;
		const FRotator SkelRelRot = FRotator::ZeroRotator;
		EquippedWeaponStaticMeshBaseLoc = SkelRelLoc;
		EquippedWeaponStaticMeshBaseRot = SkelRelRot;
		EquippedWeaponSkeletalMesh->SetRelativeLocationAndRotation(SkelRelLoc, SkelRelRot);
		EquippedWeaponSkeletalMesh->SetSkeletalMesh(CookedSkeletalWeapon);
		EquippedWeaponSkeletalMesh->SetVisibility(true);

		// Suppress legacy static weapon mesh & procedural silhouette whenever skeletal weapon is hydrated
		if (EquippedWeaponStaticMesh)
		{
			EquippedWeaponStaticMesh->SetStaticMesh(nullptr);
			EquippedWeaponStaticMesh->SetVisibility(false);
		}
		WeaponDynMesh = UE::Geometry::FDynamicMesh3();
	}
	else
	{
		if (EquippedWeaponSkeletalMesh)
		{
			EquippedWeaponSkeletalMesh->SetSkeletalMesh(nullptr);
			EquippedWeaponSkeletalMesh->SetVisibility(false);
		}
	}

	if (CookedWeaponMesh)
	{
		if (!EquippedWeaponStaticMesh)
		{
			EquippedWeaponStaticMesh = NewObject<UStaticMeshComponent>(this, TEXT("EquippedWeaponStaticMesh_Runtime"));
			EquippedWeaponStaticMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			EquippedWeaponStaticMesh->SetGenerateOverlapEvents(false);
			EquippedWeaponStaticMesh->SetCanEverAffectNavigation(false);
			EquippedWeaponStaticMesh->SetCastShadow(true);
			EquippedWeaponStaticMesh->PrimaryComponentTick.bCanEverTick = false;
			EquippedWeaponStaticMesh->RegisterComponent();
		}
		EquippedWeaponStaticMesh->AttachToComponent(EquippedWeaponMesh,
		                                            FAttachmentTransformRules::SnapToTargetNotIncludingScale);
		// Orient cooked Blender static meshes cleanly into the hand_r / hand_l palm anchor.
		// Blender weapons build blade edges & axe bits along local +Y, whereas hand_r expects the cutting edge
		// along parent +Z (forward), so rolling -90 deg around +X aligns every blade edge straight forward.
		// Every cooked Blender weapon in generate_weapons.py already places its hand grip at local origin (0,0,0).
		// Only Spears/Trident shift forward (+26 cm) so the right hand holds the rear shaft and left hand holds
		// forward.
		FVector MeshRelLoc = FVector::ZeroVector;
		FRotator MeshRelRot = FRotator::ZeroRotator;
		if (bUsingManifestWeaponSocket && ManifestEntry)
		{
			// Phase 2/3/6: weapon_r / weapon_l socket axes match WeaponGripManifest.json 1:1 -> zero rotation hacks.
			MeshRelLoc = ManifestEntry->GripPrimaryAttachOffsetInvUE5Cm;
			MeshRelRot = FRotator::ZeroRotator;
		}
		else if (EquippedWeaponArchetype == ECornucopiaWeaponArchetype::Spear)
		{
			MeshRelLoc = FVector(16.0f, 0.0f, 0.0f);
		}
		else if (EquippedWeaponId == FName(TEXT("WPN_SpikedMace")))
		{
			// SpikedMace leather wrap spans x = [-22, -1] cm (center -11.5); shift +11.5 cm so palm grips the wrap.
			MeshRelLoc = FVector(11.5f, 0.0f, 0.0f);
			MeshRelRot = FRotator(0.0f, 0.0f, -90.0f);
		}
		else if (EquippedWeaponId == FName(TEXT("WPN_Machete")))
		{
			// Machete riveted wood grip spans x = [-12, +1] cm (center -5.5); +90 deg Roll faces cutting edge forward.
			MeshRelLoc = FVector(5.5f, 0.0f, 0.0f);
			MeshRelRot = FRotator(0.0f, 0.0f, 90.0f);
		}
		else if (EquippedWeaponId == FName(TEXT("WPN_Hatchet")))
		{
			// Hatchet bit extends along +Y in Blender; +90 deg Roll flips it 180 deg around shaft (+X) so edge faces
			// forward.
			MeshRelRot = FRotator(0.0f, 0.0f, 90.0f);
		}
		else if (EquippedWeaponId == FName(TEXT("WPN_Sickle")))
		{
			// Sickle leather-wrapped wood grip spans x = [-16, -4] cm (center -10); shift +10 cm off the metal ferrule.
			MeshRelLoc = FVector(10.0f, 0.0f, 0.0f);
			MeshRelRot = FRotator(0.0f, 0.0f, -90.0f);
		}
		else if (EquippedWeaponId == FName(TEXT("WPN_BattleAxe")))
		{
			// Two-handed carry: hand_r grips upper wrap (+12 cm), leaving lower haft cleanly reachable for hand_l IK.
			MeshRelLoc = FVector(12.0f, 0.0f, 0.0f);
			MeshRelRot = FRotator(0.0f, 0.0f, -90.0f);
		}
		else if (EquippedWeaponId == FName(TEXT("WPN_ThrowingKnife")))
		{
			MeshRelLoc = FVector(4.0f, 0.0f, 0.0f);
			MeshRelRot = FRotator(0.0f, 0.0f, -90.0f);
		}
		else if (EquippedWeaponId == FName(TEXT("WPN_ArenaSword")))
		{
			// Subtle 22 deg cant so the blade flat catches light cleanly instead of disappearing edge-on from front.
			MeshRelRot = FRotator(0.0f, 0.0f, -68.0f);
		}
		else if (EquippedWeaponId == FName(TEXT("WPN_CombatKnife")))
		{
			MeshRelRot = FRotator(0.0f, 0.0f, -90.0f);
		}
		else if (EquippedWeaponId == FName(TEXT("WPN_Blowgun")))
		{
			// Blowgun tube spans x=[-61.5, +60.0] cm; shift +34 cm so right hand holds rear third and mouthpiece
			// reaches lips.
			MeshRelLoc = FVector(34.0f, 0.0f, 0.0f);
		}
		else if (EquippedWeaponId == FName(TEXT("WPN_Slingshot")))
		{
			// Slingshot leather grip wrap spans z=[-8, -1] cm (center -4.5); shift +4.5 cm into hand_l palm.
			MeshRelLoc = FVector(0.0f, 0.0f, 4.5f);
		}
		EquippedWeaponStaticMeshBaseLoc = MeshRelLoc;
		EquippedWeaponStaticMeshBaseRot = MeshRelRot;
		EquippedWeaponStaticMesh->SetRelativeLocationAndRotation(MeshRelLoc, MeshRelRot);
		EquippedWeaponStaticMesh->SetStaticMesh(CookedWeaponMesh);
		EquippedWeaponStaticMesh->SetVisibility(true);

		// Keep EquippedWeaponMesh as the (visible) transform anchor for melee traces / bowstring / nocked arrow, but
		// render nothing from it.
		WeaponDynMesh = UE::Geometry::FDynamicMesh3();
	}
	else if (EquippedWeaponStaticMesh)
	{
		EquippedWeaponStaticMesh->SetStaticMesh(nullptr);
		EquippedWeaponStaticMesh->SetVisibility(false);
	}

	EquippedWeaponMesh->SetMesh(MoveTemp(WeaponDynMesh));
	EquippedWeaponMesh->SetVisibility(true);

	if (EquippedWeaponMaterials.Num() < 3)
	{
		EquippedWeaponMaterials.Reset();
		UMaterialInterface* BaseMat =
		    LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		const FLinearColor Colors[3] = {
		    FLinearColor(0.84f, 0.86f, 0.90f, 1.0f),
		    FLinearColor(0.36f, 0.21f, 0.10f, 1.0f),
		    FLinearColor(0.90f, 0.70f, 0.18f, 1.0f),
		};
		for (int32 Slot = 0; Slot < 3; ++Slot)
		{
			UMaterialInstanceDynamic* MID = BaseMat ? UMaterialInstanceDynamic::Create(BaseMat, this) : nullptr;
			if (MID)
			{
				MID->SetVectorParameterValue(FName(TEXT("Color")), Colors[Slot]);
				EquippedWeaponMesh->SetMaterial(Slot, MID);
			}
			EquippedWeaponMaterials.Add(MID);
		}
	}
	else
	{
		for (int32 Slot = 0; Slot < EquippedWeaponMaterials.Num(); ++Slot)
		{
			if (EquippedWeaponMaterials[Slot])
			{
				EquippedWeaponMesh->SetMaterial(Slot, EquippedWeaponMaterials[Slot]);
			}
		}
	}

	// Create/clean up dynamic bowstring & nocked arrow visual children for RecurveBow
	if (EquippedWeaponArchetype == ECornucopiaWeaponArchetype::RecurveBow)
	{
		const bool bHasSkeletalBow =
		    (EquippedWeaponSkeletalMesh && EquippedWeaponSkeletalMesh->GetSkeletalMeshAsset() != nullptr &&
		     EquippedWeaponSkeletalMesh->IsVisible());
		if (bHasSkeletalBow)
		{
			// Skeletal bow carries its own flexing limbs + V-string driven by 'BowDraw' morph; suppress legacy
			// BowStringMesh
			if (BowStringMesh)
			{
				BowStringMesh->SetVisibility(false);
			}
		}
		else
		{
			if (!BowStringMesh)
			{
				BowStringMesh = NewObject<UDynamicMeshComponent>(this, TEXT("BowStringMesh_Runtime"));
				BowStringMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				BowStringMesh->SetGenerateOverlapEvents(false);
				BowStringMesh->SetCanEverAffectNavigation(false);
				BowStringMesh->SetCastShadow(false);
				BowStringMesh->PrimaryComponentTick.bCanEverTick = false;
				BowStringMesh->PrimaryComponentTick.bStartWithTickEnabled = false;
				BowStringMesh->RegisterComponent();
				BowStringMesh->SetComponentTickEnabled(false);
			}
			BowStringMesh->AttachToComponent(EquippedWeaponMesh,
			                                 FAttachmentTransformRules::SnapToTargetNotIncludingScale);
			BowStringMesh->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
			BowStringMesh->SetVisibility(true);
			if (EquippedWeaponMaterials.IsValidIndex(0) && EquippedWeaponMaterials[0])
			{
				BowStringMesh->SetMaterial(0, EquippedWeaponMaterials[0]);
			}
		}

		if (!DrawnArrowMesh)
		{
			DrawnArrowMesh = NewObject<UDynamicMeshComponent>(this, TEXT("DrawnArrowMesh_Runtime"));
			DrawnArrowMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			DrawnArrowMesh->SetGenerateOverlapEvents(false);
			DrawnArrowMesh->SetCanEverAffectNavigation(false);
			DrawnArrowMesh->SetCastShadow(true);
			DrawnArrowMesh->PrimaryComponentTick.bCanEverTick = false;
			DrawnArrowMesh->PrimaryComponentTick.bStartWithTickEnabled = false;
			DrawnArrowMesh->RegisterComponent();
			DrawnArrowMesh->SetComponentTickEnabled(false);

			// Build crisp broadhead arrow (76 cm shaft, crimson cross-fletching, steel broadhead point)
			// Local origin X = 0 sits at the rear string nock; tip extends forward along +X to X = +76 cm.
			UE::Geometry::FDynamicMesh3 ArrowDynMesh;
			ArrowDynMesh.EnableAttributes();
			ArrowDynMesh.Attributes()->EnablePrimaryColors();
			ArrowDynMesh.Attributes()->EnableMaterialID();

			const FVector4f FletchC(0.62f, 0.16f, 0.12f, 1.0f);
			AppendFallbackBox(ArrowDynMesh, FVector3d(34.0, 0.0, 0.0), FVector3d(34.0, 0.55, 0.55), WoodC, 1);
			AppendFallbackBox(ArrowDynMesh, FVector3d(6.0, 0.0, 0.0), FVector3d(4.2, 1.25, 0.16), FletchC, 2);
			AppendFallbackBox(ArrowDynMesh, FVector3d(6.0, 0.0, 0.0), FVector3d(4.2, 0.16, 1.25), FletchC, 2);
			AppendFallbackBox(ArrowDynMesh, FVector3d(72.0, 0.0, 0.0), FVector3d(4.8, 1.65, 0.55), SteelC, 0);
			DrawnArrowMesh->SetMesh(MoveTemp(ArrowDynMesh));

			DrawnArrowMaterials.Reset();
			UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(
			    nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
			const FLinearColor ArrowColors[3] = {
			    FLinearColor(0.86f, 0.88f, 0.92f, 1.0f), // 0: Steel broadhead
			    FLinearColor(0.38f, 0.22f, 0.11f, 1.0f), // 1: Hardwood shaft
			    FLinearColor(0.62f, 0.16f, 0.12f, 1.0f), // 2: Muted crimson fletching
			};
			for (int32 Slot = 0; Slot < 3; ++Slot)
			{
				UMaterialInstanceDynamic* MID = BaseMat ? UMaterialInstanceDynamic::Create(BaseMat, this) : nullptr;
				if (MID)
				{
					MID->SetVectorParameterValue(FName(TEXT("Color")), ArrowColors[Slot]);
					DrawnArrowMesh->SetMaterial(Slot, MID);
				}
				DrawnArrowMaterials.Add(MID);
			}
		}
		// Attach in EquippedWeaponMesh space so arrow rear nock tracks GetBowStringNockWorldLocation() 1:1
		DrawnArrowMesh->AttachToComponent(EquippedWeaponMesh,
		                                  FAttachmentTransformRules::SnapToTargetNotIncludingScale);
		DrawnArrowMesh->SetRelativeLocationAndRotation(FVector(1.7f, 0.6f, 8.4f), FRotator::ZeroRotator);
		DrawnArrowMesh->SetVisibility(false);

		LastBowStringDrawAlpha = -1.0f;
		UpdateBowStringAndArrowVisual(/*DrawAlpha=*/0.0f, /*bShowNockedArrow=*/false);
	}
	else
	{
		if (BowStringMesh)
		{
			BowStringMesh->DestroyComponent();
			BowStringMesh = nullptr;
		}
		if (DrawnArrowMesh)
		{
			DrawnArrowMesh->DestroyComponent();
			DrawnArrowMesh = nullptr;
		}
		DrawnArrowMaterials.Reset();
		LastBowStringDrawAlpha = -1.0f;
	}
}

void ATributeCharacter::DestroyEquippedWeaponVisual()
{
	if (BowStringMesh)
	{
		BowStringMesh->DestroyComponent();
		BowStringMesh = nullptr;
	}
	if (DrawnArrowMesh)
	{
		DrawnArrowMesh->DestroyComponent();
		DrawnArrowMesh = nullptr;
	}
	if (EquippedWeaponSkeletalMesh)
	{
		EquippedWeaponSkeletalMesh->DestroyComponent();
		EquippedWeaponSkeletalMesh = nullptr;
	}
	if (EquippedWeaponStaticMesh)
	{
		EquippedWeaponStaticMesh->DestroyComponent();
		EquippedWeaponStaticMesh = nullptr;
	}
	if (EquippedWeaponMesh)
	{
		EquippedWeaponMesh->DestroyComponent();
		EquippedWeaponMesh = nullptr;
	}
	EquippedWeaponMaterials.Reset();
	DrawnArrowMaterials.Reset();
	LastBowStringDrawAlpha = -1.0f;
}

void ATributeCharacter::UpdateBowStringAndArrowVisual(float DrawAlpha, bool bShowNockedArrow)
{
	const float ClampedDraw = FMath::Clamp(DrawAlpha, -0.18f, 1.0f);
	const bool bHasSkeletalBow =
	    (EquippedWeaponSkeletalMesh && EquippedWeaponSkeletalMesh->GetSkeletalMeshAsset() != nullptr &&
	     EquippedWeaponSkeletalMesh->IsVisible());
	if (bHasSkeletalBow)
	{
		const float MorphAlpha = FMath::Clamp(ClampedDraw, 0.0f, 1.0f);
		EquippedWeaponSkeletalMesh->SetMorphTarget(FName(TEXT("BowDraw")), MorphAlpha);
		if (BowStringMesh)
		{
			BowStringMesh->SetVisibility(false);
		}
		if (DrawnArrowMesh)
		{
			DrawnArrowMesh->SetVisibility(bShowNockedArrow);
			if (bShowNockedArrow)
			{
				// Track GetBowStringNockWorldLocation() 1:1 along EquippedWeaponMesh -X (brace 1.7 -> full draw -40.0)
				const float NockPullX = FMath::Lerp(1.7f, -40.0f, MorphAlpha);
				DrawnArrowMesh->SetRelativeLocationAndRotation(FVector(NockPullX, 0.6f, 8.4f), FRotator::ZeroRotator);
			}
		}
		return;
	}

	// Legacy static/procedural bow fallback: horn nock anchors at (+1.7, 0.0, +-63.9), arrow shelf Z=8.4.
	const double RestStringX = 1.7;
	const double PulledStringX = FMath::Lerp(RestStringX, -40.0, static_cast<double>(ClampedDraw));

	if (BowStringMesh && FMath::Abs(ClampedDraw - LastBowStringDrawAlpha) > 0.008f)
	{
		LastBowStringDrawAlpha = ClampedDraw;

		UE::Geometry::FDynamicMesh3 StringMesh;
		StringMesh.EnableAttributes();
		StringMesh.Attributes()->EnablePrimaryColors();
		StringMesh.Attributes()->EnableMaterialID();

		const FVector4f StringC(0.88f, 0.86f, 0.82f, 1.0f);
		const FVector3d TopNock(RestStringX, 0.0, 63.9);
		const FVector3d BotNock(RestStringX, 0.0, -63.9);
		const FVector3d NockCenter(PulledStringX, 0.0, 8.4);

		AppendOrientedBeamXZ(StringMesh, TopNock, NockCenter, 0.32, 0.32, 0.32, 0.32, StringC, 0);
		AppendOrientedBeamXZ(StringMesh, NockCenter, BotNock, 0.32, 0.32, 0.32, 0.32, StringC, 0);
		BowStringMesh->SetMesh(MoveTemp(StringMesh));
		if (EquippedWeaponMaterials.IsValidIndex(0) && EquippedWeaponMaterials[0])
		{
			BowStringMesh->SetMaterial(0, EquippedWeaponMaterials[0]);
		}
	}

	if (DrawnArrowMesh)
	{
		DrawnArrowMesh->SetVisibility(bShowNockedArrow);
		if (bShowNockedArrow)
		{
			// Rear nock (arrow local X=0) rides directly on PulledStringX, resting cleanly on the bronze arrow shelf.
			DrawnArrowMesh->SetRelativeLocationAndRotation(FVector(static_cast<float>(PulledStringX), 0.6f, 8.4f),
			                                               FRotator::ZeroRotator);
		}
	}
}

void ATributeCharacter::UpdateWeaponVisualPose(float DeltaSeconds)
{
	if (!EquippedWeaponMesh || !EquippedWeaponMesh->IsVisible())
	{
		return;
	}

	// Animate dynamic recurve bowstring flex & nocked arrow pullback even when socket-attached to hand_l
	if (EquippedWeaponArchetype == ECornucopiaWeaponArchetype::RecurveBow)
	{
		const bool bDrawing = IsBowDrawing() && !bIsDead;
		const bool bHasArrow = (GetAmmoCount(FName(TEXT("AMMO_Arrow"))) > 0);
		float VisualDrawAlpha = 0.0f;
		if (bDrawing)
		{
			VisualDrawAlpha = FMath::Clamp(0.08f + GetBowDrawAlpha() * 0.92f, 0.0f, 1.0f);
		}
		else if (BowReleaseFollowThroughRemaining > 0.0f)
		{
			const float ElapsedSinceRelease =
			    FMath::Max(0.0f, BowReleaseFollowThroughSeconds - BowReleaseFollowThroughRemaining);
			VisualDrawAlpha =
			    FMath::Exp(-11.0f * ElapsedSinceRelease) * FMath::Sin(ElapsedSinceRelease * 48.0f) * 0.24f;
		}
		UpdateBowStringAndArrowVisual(VisualDrawAlpha, bDrawing && bHasArrow);
	}

	// Drive procedural ranged recoil on socket-attached cooked meshes, then return (swing/guard driven by skeletal
	// anim).
	if (EquippedWeaponMesh->GetAttachSocketName() != NAME_None)
	{
		USceneComponent* ActiveWeaponComp = (EquippedWeaponSkeletalMesh && EquippedWeaponSkeletalMesh->IsVisible())
		                                        ? static_cast<USceneComponent*>(EquippedWeaponSkeletalMesh)
		                                        : ((EquippedWeaponStaticMesh && EquippedWeaponStaticMesh->IsVisible())
		                                               ? static_cast<USceneComponent*>(EquippedWeaponStaticMesh)
		                                               : nullptr);
		if (ActiveWeaponComp)
		{
			const ECornucopiaAnimWeaponGroup Group = ResolveAnimWeaponGroup();
			const bool bIsRanged =
			    (Group == ECornucopiaAnimWeaponGroup::RecurveBow || Group == ECornucopiaAnimWeaponGroup::Blowgun ||
			     Group == ECornucopiaAnimWeaponGroup::Slingshot || Group == ECornucopiaAnimWeaponGroup::Sling);
			FVector RecoilLocOffset = FVector::ZeroVector;
			FRotator RecoilRotOffset = FRotator::ZeroRotator;
			if (bIsRanged)
			{
				const float RecoilAlpha = FMath::Max(GetBowReleaseAlpha(), GetCombatRecoilAlpha());
				if (RecoilAlpha > KINDA_SMALL_NUMBER)
				{
					const float KickCm = (Group == ECornucopiaAnimWeaponGroup::RecurveBow) ? 3.5f : 2.5f;
					const float PitchDeg = (Group == ECornucopiaAnimWeaponGroup::Blowgun) ? 4.0f : 7.5f;
					RecoilLocOffset = FVector(-KickCm * RecoilAlpha, 0.0f, 0.8f * RecoilAlpha);
					RecoilRotOffset = FRotator(PitchDeg * RecoilAlpha, 0.0f, 0.0f);
				}
			}
			const FVector DesiredLoc = EquippedWeaponStaticMeshBaseLoc + RecoilLocOffset;
			const FRotator DesiredRot = EquippedWeaponStaticMeshBaseRot + RecoilRotOffset;
			ActiveWeaponComp->SetRelativeLocation(
			    FMath::VInterpTo(ActiveWeaponComp->GetRelativeLocation(), DesiredLoc, DeltaSeconds, 32.0f));
			ActiveWeaponComp->SetRelativeRotation(
			    FMath::RInterpTo(ActiveWeaponComp->GetRelativeRotation(), DesiredRot, DeltaSeconds, 32.0f));
		}
		return;
	}

	FVector TargetLoc(32.0f, 24.0f, 24.0f);
	FRotator TargetRot(0.0f, 0.0f, 0.0f);

	if (const UGA_MeleeAttack* Melee = ActiveMeleeAbility.Get())
	{
		const float P = Melee->GetNormalizedSwingProgress();
		if (Melee->GetCurrentSwingDirection() == EMeleeSwingDirection::Thrust)
		{
			const float Thrust = FMath::Sin(P * PI);
			TargetLoc = FVector(28.0f + 56.0f * Thrust, 18.0f, 26.0f);
		}
		else if (Melee->GetCurrentSwingDirection() == EMeleeSwingDirection::Overhead)
		{
			const float Pitch = FMath::Lerp(68.0f, -48.0f, FMath::Clamp((P - 0.15f) / 0.55f, 0.0f, 1.0f));
			TargetLoc = FVector(34.0f, 16.0f, 34.0f);
			TargetRot = FRotator(Pitch, 0.0f, 0.0f);
		}
		else
		{
			const float Sign = (Melee->GetCurrentSwingDirection() == EMeleeSwingDirection::LeftToRight) ? 1.0f : -1.0f;
			const float Yaw = FMath::Lerp(-65.0f * Sign, 65.0f * Sign, FMath::Clamp((P - 0.15f) / 0.50f, 0.0f, 1.0f));
			TargetLoc = FVector(36.0f, 10.0f, 26.0f);
			TargetRot = FRotator(0.0f, Yaw, -20.0f * Sign);
		}
	}
	else if (IsParryWindowActive())
	{
		TargetLoc = FVector(38.0f, 2.0f, 34.0f);
		TargetRot = FRotator(20.0f, -65.0f, 35.0f);
	}
	else if (IsBlocking())
	{
		TargetLoc = FVector(34.0f, 6.0f, 28.0f);
		TargetRot = FRotator(10.0f, -52.0f, 25.0f);
	}
	else if (IsBowDrawing())
	{
		TargetLoc = FVector(42.0f, -6.0f, 36.0f);
		TargetRot = FRotator(0.0f, -8.0f, 0.0f);
	}
	else if (IsParryStaggered())
	{
		TargetLoc = FVector(16.0f, 36.0f, 8.0f);
		TargetRot = FRotator(-35.0f, 45.0f, 0.0f);
	}

	EquippedWeaponMesh->SetRelativeLocation(
	    FMath::VInterpTo(EquippedWeaponMesh->GetRelativeLocation(), TargetLoc, DeltaSeconds, 24.0f));
	EquippedWeaponMesh->SetRelativeRotation(
	    FMath::RInterpTo(EquippedWeaponMesh->GetRelativeRotation(), TargetRot, DeltaSeconds, 24.0f));
}

float ATributeCharacter::PlayCombatMontage(UAnimMontage* Montage, float PlayRate)
{
	if (!Montage)
	{
		return 0.0f;
	}
	if (USkeletalMeshComponent* CharMesh = GetMesh())
	{
		if (UAnimInstance* AnimInst = CharMesh->GetAnimInstance())
		{
			return AnimInst->Montage_Play(Montage, PlayRate);
		}
	}
	return 0.0f;
}

void ATributeCharacter::PlayWeaponAttackMontage(ECornucopiaWeaponArchetype Archetype, bool bHeavy)
{
	if (const FTributeWeaponMontages* Set = WeaponMontages.Find(Archetype))
	{
		PlayCombatMontage(bHeavy ? Set->HeavyAttackMontage : Set->LightAttackMontage);
	}
}

void ATributeCharacter::PlayWeaponDrawMontage(ECornucopiaWeaponArchetype Archetype, bool bRelease)
{
	if (const FTributeWeaponMontages* Set = WeaponMontages.Find(Archetype))
	{
		PlayCombatMontage(bRelease ? Set->ReleaseMontage : Set->DrawHoldMontage);
	}
}

void ATributeCharacter::PlayWeaponThrowMontage(ECornucopiaWeaponArchetype Archetype)
{
	if (const FTributeWeaponMontages* Set = WeaponMontages.Find(Archetype))
	{
		PlayCombatMontage(Set->ThrowMontage);
	}
}

void ATributeCharacter::PlayBlockMontage()
{
	PlayCombatMontage(BlockMontage);
}

void ATributeCharacter::PlayHitReactMontage()
{
	PlayCombatMontage(HitReactMontage);
}

void ATributeCharacter::PlayParryStaggerMontage()
{
	PlayCombatMontage(ParryStaggerMontage);
}

void ATributeCharacter::PlayDodgeMontage()
{
	PlayCombatMontage(DodgeMontage);
}

bool ATributeCharacter::ConsumePendingHeavyAttackFlag()
{
	const bool bVal = bPendingHeavyAttack;
	bPendingHeavyAttack = false;
	return bVal;
}

bool ATributeCharacter::ConsumePendingTapParryOnlyFlag()
{
	const bool bVal = bPendingTapParryOnly;
	bPendingTapParryOnly = false;
	return bVal;
}

int32 ATributeCharacter::AdvanceMeleeComboIndex()
{
	return MeleeComboIndex++;
}

void ATributeCharacter::SetActiveMeleeAbility(UGA_MeleeAttack* InAbility)
{
	ActiveMeleeAbility = InAbility;
}

void ATributeCharacter::SetActiveBlockParryAbility(UGA_BlockParry* InAbility)
{
	ActiveBlockParryAbility = InAbility;
}

void ATributeCharacter::SetActiveBowAbility(UGA_RangedBow* InAbility)
{
	ActiveBowAbility = InAbility;
}

void ATributeCharacter::SetActiveDodgeAbility(UGA_Dodge* InAbility)
{
	ActiveDodgeAbility = InAbility;
}

void ATributeCharacter::SetActiveFieldCraftAbility(UGA_FieldCraft* InAbility)
{
	ActiveFieldCraftAbility = InAbility;
}

void ATributeCharacter::SetActiveConsumeAbility(UGA_ConsumeItem* InAbility)
{
	ActiveConsumeAbility = InAbility;
}

FName ATributeCharacter::ConsumePendingConsumeItemId()
{
	const FName Out = PendingConsumeItemId;
	PendingConsumeItemId = NAME_None;
	return Out;
}

void ATributeCharacter::SetLastCombatEventSummary(const FString& InSummary)
{
	LastCombatEventSummary = InSummary;
	if (const UWorld* World = GetWorld())
	{
		LastCombatEventWorldTime = World->GetTimeSeconds();
	}
}

void ATributeCharacter::NotifyBowShotReleased()
{
	BowReleaseFollowThroughRemaining = BowReleaseFollowThroughSeconds;
}

void ATributeCharacter::NotifyThrowWeaponStarted(float WindupSec, float RecoverySec)
{
	ThrowAnimTotalSeconds = FMath::Max(0.10f, WindupSec + RecoverySec);
	ThrowAnimRemainingSeconds = ThrowAnimTotalSeconds;
}

void ATributeCharacter::NotifyTrapDeployStarted(float DurationSeconds)
{
	TrapDeployTotalSeconds = FMath::Max(0.10f, DurationSeconds);
	TrapDeployRemainingSeconds = TrapDeployTotalSeconds;
}

void ATributeCharacter::NotifyCombatRecoil(float Intensity)
{
	CombatRecoilAlpha = FMath::Clamp(FMath::Max(CombatRecoilAlpha, Intensity), 0.0f, 1.0f);
}

void ATributeCharacter::BeginMeleeAimAlignment(float DurationSeconds)
{
	if (bIsDead || IsPodiumLocked())
	{
		return;
	}

	// Only align toward controller/camera aim yaw when a controller is actively driving view rotation (e.g. player).
	if (!GetController())
	{
		return;
	}

	TargetMeleeAimYaw = static_cast<float>(GetBaseAimRotation().Yaw);
	MeleeAimAlignRemaining = FMath::Max(0.08f, DurationSeconds);
	bMeleeAimAlignActive = true;
	RefreshMovementRotationPolicy();
}

void ATributeCharacter::FinalizeMeleeAimAlignment()
{
	if (!bMeleeAimAlignActive || bIsDead || IsPodiumLocked())
	{
		return;
	}

	if (GetController())
	{
		TargetMeleeAimYaw = static_cast<float>(GetBaseAimRotation().Yaw);
	}

	const FRotator CurrentRot = GetActorRotation();
	const float RemainingDelta = FMath::Abs(FMath::FindDeltaAngleDegrees(CurrentRot.Yaw, TargetMeleeAimYaw));
	if (RemainingDelta > 1.5f)
	{
		SetActorRotation(FRotator(CurrentRot.Pitch, TargetMeleeAimYaw, CurrentRot.Roll));
	}
}

void ATributeCharacter::UpdateMeleeAimAlignment(float DeltaSeconds)
{
	if (!bMeleeAimAlignActive)
	{
		return;
	}

	if (bIsDead || IsPodiumLocked() || !IsAttacking())
	{
		bMeleeAimAlignActive = false;
		MeleeAimAlignRemaining = 0.0f;
		RefreshMovementRotationPolicy();
		return;
	}

	// Keep tracking live controller aim yaw (player camera or AI focus) during Startup windup.
	if (GetController() && GetMeleeAttackPhase() == EMeleeAttackPhase::Startup)
	{
		TargetMeleeAimYaw = static_cast<float>(GetBaseAimRotation().Yaw);
	}

	const FRotator CurrentRot = GetActorRotation();
	const FRotator TargetRot(CurrentRot.Pitch, TargetMeleeAimYaw, CurrentRot.Roll);
	const FRotator NewRot = FMath::RInterpTo(CurrentRot, TargetRot, DeltaSeconds, 28.0f);
	SetActorRotation(NewRot);

	MeleeAimAlignRemaining -= DeltaSeconds;
	const float RemainingDelta = FMath::Abs(FMath::FindDeltaAngleDegrees(NewRot.Yaw, TargetMeleeAimYaw));
	if (MeleeAimAlignRemaining <= 0.0f && RemainingDelta <= 1.0f)
	{
		SetActorRotation(TargetRot);
		bMeleeAimAlignActive = false;
		MeleeAimAlignRemaining = 0.0f;
		RefreshMovementRotationPolicy();
	}
}

float ATributeCharacter::GetBowDrawAlpha() const
{
	return ActiveBowAbility.IsValid() ? ActiveBowAbility->GetCurrentDrawAlpha() : 0.0f;
}

float ATributeCharacter::GetBowDrawVisualProgress() const
{
	return ActiveBowAbility.IsValid() ? ActiveBowAbility->GetDrawVisualProgress() : 0.0f;
}

bool ATributeCharacter::ComputeLiveBallisticPreview(FCornucopiaBallisticPreview& OutPreview) const
{
	OutPreview = FCornucopiaBallisticPreview{};
	if (bIsDead || !IsRangedWeaponEquipped())
	{
		return false;
	}

	const bool bDrawing = IsBowDrawing() && ActiveBowAbility.IsValid();
	const bool bAimingNow = bIsAiming || (CameraMode == ETributeCameraMode::BowADS);
	if (!bDrawing && !bAimingNow)
	{
		return false;
	}

	// During live LMB draw use real-time DrawAlpha; during passive RMB ADS preview full-draw trajectory so players
	// can line up elevation/drop cleanly before committing stamina.
	const float EffectiveDrawAlpha = bDrawing ? ActiveBowAbility->GetCurrentDrawAlpha() : 1.0f;
	const float VisualAlpha = bDrawing ? ActiveBowAbility->GetDrawVisualProgress() : 0.0f;

	FVector LaunchOrigin = FVector::ZeroVector;
	const FVector LaunchVelocity = UGA_RangedBow::ComputeLaunchOriginAndVelocityForTribute(
	    this, EquippedWeaponArchetype, EffectiveDrawAlpha, LaunchOrigin, EquippedWeaponId);

	const UGA_RangedBow::FRangedWeaponProfile PreviewProfile =
	    UGA_RangedBow::ResolveRangedProfile(EquippedWeaponId, EquippedWeaponArchetype);
	const float TimeStepSec = (EquippedWeaponArchetype == ECornucopiaWeaponArchetype::ImprovisedSling) ? 0.055f : 0.05f;
	const TArray<FVector> RawPoints = ACornucopiaProjectile::ComputeTrajectoryPreviewPoints(
	    LaunchOrigin, LaunchVelocity, PreviewProfile.GravityScale, TimeStepSec, 26);

	if (RawPoints.Num() < 2)
	{
		return false;
	}

	OutPreview.bActive = true;
	OutPreview.bIsDrawing = bDrawing;
	OutPreview.bIsFullDraw = bDrawing && (EffectiveDrawAlpha >= 0.98f);
	OutPreview.DrawAlpha = EffectiveDrawAlpha;
	OutPreview.VisualChargeAlpha = VisualAlpha;
	OutPreview.LaunchOrigin = LaunchOrigin;
	OutPreview.LaunchVelocity = LaunchVelocity;
	OutPreview.TrajectoryPoints.Reserve(RawPoints.Num());
	OutPreview.TrajectoryPoints.Add(RawPoints[0]);
	OutPreview.PredictedImpactPoint = RawPoints.Last();

	const UWorld* World = GetWorld();
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CornucopiaBallisticPreview), /*bTraceComplex=*/false, this);
	FCollisionObjectQueryParams ObjParams;
	ObjParams.AddObjectTypesToQuery(ECC_Pawn);
	ObjParams.AddObjectTypesToQuery(ECC_PhysicsBody);
	ObjParams.AddObjectTypesToQuery(ECC_WorldStatic);
	ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);

	for (int32 i = 0; i + 1 < RawPoints.Num(); ++i)
	{
		const FVector& SegStart = RawPoints[i];
		const FVector& SegEnd = RawPoints[i + 1];

		if (World)
		{
			TArray<FHitResult> SegHits;
			if (World->LineTraceMultiByObjectType(SegHits, SegStart, SegEnd, ObjParams, QueryParams))
			{
				SegHits.Sort([](const FHitResult& A, const FHitResult& B) { return A.Distance < B.Distance; });
				for (const FHitResult& Hit : SegHits)
				{
					const AActor* HitActor = Hit.GetActor();
					if (!HitActor || HitActor == this || Cast<ALootPickupActor>(HitActor) != nullptr ||
					    Cast<ACornucopiaProjectile>(HitActor) != nullptr)
					{
						continue;
					}
					const UPrimitiveComponent* HitComp = Hit.GetComponent();
					if (HitComp && HitComp->GetCollisionObjectType() != ECC_Pawn &&
					    HitComp->GetCollisionObjectType() != ECC_PhysicsBody &&
					    HitComp->GetCollisionResponseToChannel(ECC_WorldDynamic) == ECR_Ignore &&
					    HitComp->GetCollisionResponseToChannel(ECC_Visibility) == ECR_Ignore)
					{
						continue;
					}

					OutPreview.TrajectoryPoints.Add(Hit.ImpactPoint);
					OutPreview.PredictedImpactPoint = Hit.ImpactPoint;
					OutPreview.bHasImpactHit = true;
					return true;
				}
			}
		}

		OutPreview.TrajectoryPoints.Add(SegEnd);
	}

	OutPreview.PredictedImpactPoint = OutPreview.TrajectoryPoints.Last();
	return true;
}

float ATributeCharacter::GetBowReleaseAlpha() const
{
	if (BowReleaseFollowThroughRemaining <= 0.0f)
	{
		return 0.0f;
	}
	const float LinearAlpha =
	    FMath::Clamp(BowReleaseFollowThroughRemaining / BowReleaseFollowThroughSeconds, 0.0f, 1.0f);
	return FMath::InterpEaseIn(0.0f, 1.0f, LinearAlpha, 1.6f);
}

ECornucopiaAnimWeaponGroup ATributeCharacter::ResolveAnimWeaponGroup() const
{
	if (EquippedWeaponId == FName(TEXT("WPN_CombatKnife")) || EquippedWeaponId == FName(TEXT("WPN_ArenaSword")) ||
	    EquippedWeaponId == FName(TEXT("WPN_Sickle")))
	{
		return ECornucopiaAnimWeaponGroup::LightMelee;
	}
	if (EquippedWeaponId == FName(TEXT("WPN_Machete")) || EquippedWeaponId == FName(TEXT("WPN_Hatchet")) ||
	    EquippedWeaponId == FName(TEXT("WPN_BattleAxe")) || EquippedWeaponId == FName(TEXT("WPN_SpikedMace")))
	{
		return ECornucopiaAnimWeaponGroup::HeavyMelee;
	}
	if (EquippedWeaponId == FName(TEXT("WPN_HuntingSpear")) || EquippedWeaponId == FName(TEXT("WPN_ImprovisedSpear")) ||
	    EquippedWeaponId == FName(TEXT("WPN_Trident")) || EquippedWeaponArchetype == ECornucopiaWeaponArchetype::Spear)
	{
		return ECornucopiaAnimWeaponGroup::Polearm;
	}
	if (EquippedWeaponId == FName(TEXT("WPN_ThrowingKnife")))
	{
		return ECornucopiaAnimWeaponGroup::ThrownKnife;
	}
	if (EquippedWeaponId == FName(TEXT("WPN_RecurveBow")) ||
	    EquippedWeaponArchetype == ECornucopiaWeaponArchetype::RecurveBow)
	{
		return ECornucopiaAnimWeaponGroup::RecurveBow;
	}
	if (EquippedWeaponId == FName(TEXT("WPN_Blowgun")))
	{
		return ECornucopiaAnimWeaponGroup::Blowgun;
	}
	if (EquippedWeaponId == FName(TEXT("WPN_Slingshot")))
	{
		return ECornucopiaAnimWeaponGroup::Slingshot;
	}
	if (EquippedWeaponId == FName(TEXT("WPN_ImprovisedSling")) ||
	    EquippedWeaponArchetype == ECornucopiaWeaponArchetype::ImprovisedSling)
	{
		return ECornucopiaAnimWeaponGroup::Sling;
	}
	if (EquippedWeaponId == FName(TEXT("TRAP_Snare")))
	{
		return ECornucopiaAnimWeaponGroup::SnareTrap;
	}

	switch (EquippedWeaponArchetype)
	{
	case ECornucopiaWeaponArchetype::CombatKnife:
		return ECornucopiaAnimWeaponGroup::LightMelee;
	case ECornucopiaWeaponArchetype::Hatchet:
		return ECornucopiaAnimWeaponGroup::HeavyMelee;
	case ECornucopiaWeaponArchetype::Unarmed:
	default:
		return ECornucopiaAnimWeaponGroup::Unarmed;
	}
}

EMeleeAnimStyle ATributeCharacter::ResolveMeleeAnimStyle() const
{
	switch (ResolveAnimWeaponGroup())
	{
	case ECornucopiaAnimWeaponGroup::LightMelee:
		return EMeleeAnimStyle::LightSlash;
	case ECornucopiaAnimWeaponGroup::HeavyMelee:
		return EMeleeAnimStyle::HeavyChop;
	case ECornucopiaAnimWeaponGroup::Polearm:
		return EMeleeAnimStyle::PolearmThrust;
	case ECornucopiaAnimWeaponGroup::Unarmed:
	default:
		return EMeleeAnimStyle::Unarmed;
	}
}

ERangedAnimState ATributeCharacter::GetRangedAnimState() const
{
	if (ActiveBowAbility.IsValid())
	{
		return ActiveBowAbility->GetRangedAnimState();
	}
	if (BowReleaseFollowThroughRemaining > 0.0f)
	{
		return (BowReleaseFollowThroughRemaining > BowReleaseFollowThroughSeconds * 0.55f)
		           ? ERangedAnimState::ReleaseSnap
		           : ERangedAnimState::Recover;
	}
	return ERangedAnimState::Idle;
}

float ATributeCharacter::GetRangedHoldTimeSeconds() const
{
	return ActiveBowAbility.IsValid() ? ActiveBowAbility->GetFullDrawHoldSeconds() : 0.0f;
}

FVector ATributeCharacter::GetBowStringNockWorldLocation() const
{
	const float VisualDrawAlpha = IsBowDrawing() ? FMath::Clamp(0.08f + GetBowDrawAlpha() * 0.92f, 0.0f, 1.0f) : 0.0f;
	FVector LocalNock;
	if (EquippedWeaponId == FName(TEXT("WPN_Slingshot")))
	{
		// SM_WPN_Slingshot attached to weapon_l: pouch starts at fork (-2.8, 0, +14.0) and pulls straight back
		// along -X to the cheek/jaw anchor (-40.8, 0, +14.0), clear of the chest emblem.
		const float PulledPouchX = FMath::Lerp(-2.8f, -40.8f, VisualDrawAlpha);
		LocalNock = FVector(PulledPouchX, 0.0f, 14.0f);
	}
	else
	{
		const float PulledStringX = FMath::Lerp(1.7f, -40.0f, VisualDrawAlpha);
		LocalNock = FVector(PulledStringX, 0.0f, 8.4f);
	}

	if (EquippedWeaponMesh && EquippedWeaponMesh->IsVisible())
	{
		return EquippedWeaponMesh->GetComponentTransform().TransformPosition(LocalNock);
	}
	if (GetMesh() && GetMesh()->DoesSocketExist(FName(TEXT("hand_r"))))
	{
		return GetMesh()->GetSocketLocation(FName(TEXT("hand_r")));
	}
	return GetActorLocation();
}

FVector ATributeCharacter::GetPolearmLeadHandWorldLocation() const
{
	// Offset hand_l wrist squarely onto the shaft within comfortable two-handed reach.
	// Polearms grip +24 cm forward along the shaft (on the grip wrap); two-handed BattleAxe grips -16 cm along lower
	// haft.
	const FVector LocalLeadGrip = (EquippedWeaponId == FName(TEXT("WPN_BattleAxe"))) ? FVector(-16.0f, -2.5f, -1.5f)
	                                                                                 : FVector(24.0f, -1.2f, -1.0f);
	if (EquippedWeaponMesh && EquippedWeaponMesh->IsVisible())
	{
		return EquippedWeaponMesh->GetComponentTransform().TransformPosition(LocalLeadGrip);
	}
	if (GetMesh() && GetMesh()->DoesSocketExist(FName(TEXT("hand_l"))))
	{
		return GetMesh()->GetSocketLocation(FName(TEXT("hand_l")));
	}
	return GetActorLocation();
}

float ATributeCharacter::GetTrapDeployProgress() const
{
	if (TrapDeployRemainingSeconds <= 0.0f || TrapDeployTotalSeconds <= KINDA_SMALL_NUMBER)
	{
		return 0.0f;
	}
	return FMath::Clamp(1.0f - (TrapDeployRemainingSeconds / TrapDeployTotalSeconds), 0.0f, 1.0f);
}

EMeleeAttackPhase ATributeCharacter::GetMeleeAttackPhase() const
{
	return ActiveMeleeAbility.IsValid() ? ActiveMeleeAbility->GetCurrentAttackPhase() : EMeleeAttackPhase::None;
}

float ATributeCharacter::GetMeleeAttackPhaseAlpha() const
{
	return ActiveMeleeAbility.IsValid() ? ActiveMeleeAbility->GetCurrentPhaseAlpha() : 0.0f;
}

float ATributeCharacter::GetMeleeSwingProgress() const
{
	return ActiveMeleeAbility.IsValid() ? ActiveMeleeAbility->GetNormalizedSwingProgress() : 0.0f;
}

bool ATributeCharacter::IsHeavyMeleeAttack() const
{
	return ActiveMeleeAbility.IsValid() && ActiveMeleeAbility->IsCurrentAttackHeavy();
}

EMeleeSwingDirection ATributeCharacter::GetMeleeSwingDirection() const
{
	return ActiveMeleeAbility.IsValid() ? ActiveMeleeAbility->GetCurrentSwingDirection()
	                                    : EMeleeSwingDirection::RightToLeft;
}

float ATributeCharacter::GetParryWindowAlpha() const
{
	return ActiveBlockParryAbility.IsValid() ? ActiveBlockParryAbility->GetParryWindowProgress() : 0.0f;
}

float ATributeCharacter::GetThrowAnimationProgress() const
{
	if (ThrowAnimRemainingSeconds <= 0.0f || ThrowAnimTotalSeconds <= KINDA_SMALL_NUMBER)
	{
		return 0.0f;
	}
	return FMath::Clamp(1.0f - (ThrowAnimRemainingSeconds / ThrowAnimTotalSeconds), 0.0f, 1.0f);
}

bool ATributeCharacter::IsBlocking() const
{
	return AbilitySystemComponent && AbilitySystemComponent->HasMatchingGameplayTag(CornucopiaTags::State_Blocking);
}

bool ATributeCharacter::IsParryWindowActive() const
{
	return AbilitySystemComponent && AbilitySystemComponent->HasMatchingGameplayTag(CornucopiaTags::State_ParryWindow);
}

bool ATributeCharacter::IsAttacking() const
{
	return AbilitySystemComponent && AbilitySystemComponent->HasMatchingGameplayTag(CornucopiaTags::State_Attacking);
}

bool ATributeCharacter::IsBowDrawing() const
{
	return AbilitySystemComponent && AbilitySystemComponent->HasMatchingGameplayTag(CornucopiaTags::State_BowDrawing);
}

bool ATributeCharacter::IsDodging() const
{
	return AbilitySystemComponent && AbilitySystemComponent->HasMatchingGameplayTag(CornucopiaTags::State_Dodging);
}

bool ATributeCharacter::IsPoiseBroken() const
{
	return AbilitySystemComponent && AbilitySystemComponent->HasMatchingGameplayTag(CornucopiaTags::State_PoiseBroken);
}

bool ATributeCharacter::IsParryStaggered() const
{
	return AbilitySystemComponent &&
	       AbilitySystemComponent->HasMatchingGameplayTag(CornucopiaTags::State_ParryStaggered);
}

bool ATributeCharacter::IsSnared() const
{
	return AbilitySystemComponent && AbilitySystemComponent->HasMatchingGameplayTag(CornucopiaTags::State_Snared);
}

bool ATributeCharacter::IsCrafting() const
{
	return (CraftingComponent && CraftingComponent->IsCrafting()) ||
	       (AbilitySystemComponent && AbilitySystemComponent->HasMatchingGameplayTag(CornucopiaTags::State_Crafting));
}

bool ATributeCharacter::IsConsuming() const
{
	return ActiveConsumeAbility.IsValid() ||
	       (AbilitySystemComponent && AbilitySystemComponent->HasMatchingGameplayTag(CornucopiaTags::State_Consuming));
}

float ATributeCharacter::GetConsumeProgress() const
{
	return ActiveConsumeAbility.IsValid() ? ActiveConsumeAbility->GetConsumeProgress() : 0.0f;
}

FString ATributeCharacter::GetActiveConsumeLabel() const
{
	return ActiveConsumeAbility.IsValid() ? ActiveConsumeAbility->GetActiveDisplayName() : FString();
}

FString ATributeCharacter::FormatCombatSummary() const
{
	const FString WpnLabel = EquippedWeaponId.IsNone() ? TEXT("Unarmed") : EquippedWeaponId.ToString();
	const FName ReqAmmo = GetRequiredAmmoId();
	const FString AmmoLabel = ReqAmmo.IsNone() ? TEXT("") : FString::Printf(TEXT(" | Ammo=%d"), GetAmmoCount(ReqAmmo));
	const FString DrawLabel =
	    IsBowDrawing() ? FString::Printf(TEXT(" | Draw=%.0f%%"), GetBowDrawAlpha() * 100.0f) : TEXT("");
	const FString StateLabel =
	    IsParryWindowActive()
	        ? TEXT(" | PARRY_WINDOW(180ms)")
	        : (IsBlocking() ? TEXT(" | BLOCKING")
	                        : (IsDodging() ? TEXT(" | DODGE_IFRAMES")
	                                       : (IsParryStaggered() ? TEXT(" | PARRY_STAGGERED") : TEXT(""))));
	const FString LastEvt =
	    LastCombatEventSummary.IsEmpty() ? TEXT("") : FString::Printf(TEXT(" | Last: %s"), *LastCombatEventSummary);

	return FString::Printf(TEXT("Wpn=%s (%s)%s%s%s%s"), *WpnLabel, WeaponArchetypeToString(EquippedWeaponArchetype),
	                       *AmmoLabel, *DrawLabel, *StateLabel, *LastEvt);
}

void ATributeCharacter::UpdateAllianceBodyTint(float DeltaSeconds)
{
	// Keep the local player character neutral so allies (green) and enemies (red) stand out cleanly.
	if (IsPlayerControlled())
	{
		return;
	}

	AllianceTintRefreshCooldown -= DeltaSeconds;
	if (AllianceTintRefreshCooldown > 0.0f && LastAllianceTintState != -1)
	{
		return;
	}
	AllianceTintRefreshCooldown = 0.25f;

	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// Determine desired state: 1 = Ally (Green), 2 = Enemy (Red), 3 = Dead (Muted Grey)
	int32 NewState = 2;
	if (bIsDead)
	{
		NewState = 3;
	}
	else if (const UTributeTrustSubsystem* TrustSub = World->GetSubsystem<UTributeTrustSubsystem>())
	{
		int32 PlayerId = 0;
		if (const APlayerController* PC = World->GetFirstPlayerController())
		{
			if (const ATributeCharacter* PlayerTribute = Cast<ATributeCharacter>(PC->GetPawn()))
			{
				PlayerId = FMath::Max(0, PlayerTribute->GetTributeId());
			}
		}
		if (TrustSub->IsMatrixInitialized() && TributeId >= 0 && TrustSub->AreTributesAllied(PlayerId, TributeId))
		{
			NewState = 1;
		}
	}

	if (!bAllianceMaterialsInitialized)
	{
		InitializeCharacterAppearanceMaterials();
	}

	if (NewState == LastAllianceTintState)
	{
		return;
	}
	LastAllianceTintState = NewState;

	FLinearColor TintColor(0.82f, 0.16f, 0.16f, 1.0f); // Enemy Red
	if (NewState == 1)
	{
		TintColor = FLinearColor(0.14f, 0.78f, 0.34f, 1.0f); // Ally Green
	}
	else if (NewState == 3)
	{
		TintColor = FLinearColor(0.28f, 0.30f, 0.32f, 1.0f); // Dead Muted Grey
	}

	for (int32 i = 0; i < AllianceTintMaterials.Num() && i < AllianceTintParamNames.Num(); ++i)
	{
		if (AllianceTintMaterials[i])
		{
			AllianceTintMaterials[i]->SetVectorParameterValue(AllianceTintParamNames[i], TintColor);
		}
	}
	if (UniformAccentGearMaterial)
	{
		UniformAccentGearMaterial->SetVectorParameterValue(FName(TEXT("TintColor")), TintColor);
	}
	if (FallbackMaterials.IsValidIndex(0) && FallbackMaterials[0])
	{
		FallbackMaterials[0]->SetVectorParameterValue(FName(TEXT("Color")), TintColor);
	}
}
