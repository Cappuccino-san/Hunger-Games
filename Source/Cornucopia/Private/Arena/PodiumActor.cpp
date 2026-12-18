#include "Arena/PodiumActor.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemInterface.h"
#include "Components/DynamicMeshComponent.h"
#include "Core/CornucopiaGameState.h"
#include "Core/CornucopiaGameplayTags.h"
#include "Core/CornucopiaModule.h"
#include "Core/CornucopiaTelemetrySubsystem.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

namespace
{
constexpr int32 PodiumMat_DarkStone = 0;
constexpr int32 PodiumMat_CapitolGold = 1;
constexpr int32 PodiumMat_LaunchPlate = 2;
constexpr int32 NumPodiumMaterialSlots = 3;

const FVector4f PodiumColor_DarkStone(0.14f, 0.15f, 0.17f, 1.0f);
const FVector4f PodiumColor_Gold(0.82f, 0.62f, 0.20f, 1.0f);
const FVector4f PodiumColor_Plate(0.24f, 0.26f, 0.30f, 1.0f);

void AppendPodiumTriOutward(UE::Geometry::FDynamicMesh3& Mesh, int32 V0, int32 V1, int32 V2,
                            const FVector3d& OutwardHint, const FVector4f& Color, int32 MaterialID)
{
	const FVector3d P0 = Mesh.GetVertex(V0);
	const FVector3d P1 = Mesh.GetVertex(V1);
	const FVector3d P2 = Mesh.GetVertex(V2);

	FVector3d GeomNormal = (P2 - P0).Cross(P1 - P0);
	if (GeomNormal.SquaredLength() <= UE_DOUBLE_SMALL_NUMBER)
	{
		return;
	}

	int32 A = V0;
	int32 B = V1;
	int32 C = V2;
	if (GeomNormal.Dot(OutwardHint) < 0.0)
	{
		Swap(B, C);
		GeomNormal = -GeomNormal;
	}
	GeomNormal.Normalize();

	const int32 Tri = Mesh.AppendTriangle(A, B, C);
	if (Tri < 0)
	{
		return;
	}

	UE::Geometry::FDynamicMeshNormalOverlay* Normals = Mesh.Attributes()->PrimaryNormals();
	UE::Geometry::FDynamicMeshUVOverlay* UVs = Mesh.Attributes()->PrimaryUV();
	UE::Geometry::FDynamicMeshColorOverlay* Colors = Mesh.Attributes()->PrimaryColors();
	UE::Geometry::FDynamicMeshMaterialAttribute* MatAttr = Mesh.Attributes()->GetMaterialID();

	const FVector3f FaceN(static_cast<float>(GeomNormal.X), static_cast<float>(GeomNormal.Y),
	                      static_cast<float>(GeomNormal.Z));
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

void AppendPodiumQuadOutward(UE::Geometry::FDynamicMesh3& Mesh, int32 V0, int32 V1, int32 V2, int32 V3,
                             const FVector3d& OutwardHint, const FVector4f& Color, int32 MaterialID)
{
	AppendPodiumTriOutward(Mesh, V0, V1, V2, OutwardHint, Color, MaterialID);
	AppendPodiumTriOutward(Mesh, V0, V2, V3, OutwardHint, Color, MaterialID);
}

void AppendPodiumFrustum(UE::Geometry::FDynamicMesh3& Mesh, float BottomZ, float TopZ, float BottomR, float TopR,
                         int32 Sides, const FVector4f& SideColor, int32 SideMatID, const FVector4f& TopColor,
                         int32 TopMatID, bool bCapTop, bool bCapBottom)
{
	const int32 N = FMath::Max(6, Sides);
	TArray<int32> BotV;
	TArray<int32> TopV;
	BotV.SetNumUninitialized(N);
	TopV.SetNumUninitialized(N);

	for (int32 i = 0; i < N; ++i)
	{
		const float Ang = (static_cast<float>(i) / static_cast<float>(N)) * UE_TWO_PI;
		const float C = FMath::Cos(Ang);
		const float S = FMath::Sin(Ang);
		BotV[i] = Mesh.AppendVertex(FVector3d(C * BottomR, S * BottomR, BottomZ));
		TopV[i] = Mesh.AppendVertex(FVector3d(C * TopR, S * TopR, TopZ));
	}

	const int32 TopCenterV = bCapTop ? Mesh.AppendVertex(FVector3d(0.0, 0.0, TopZ)) : INDEX_NONE;
	const int32 BotCenterV = bCapBottom ? Mesh.AppendVertex(FVector3d(0.0, 0.0, BottomZ)) : INDEX_NONE;
	const float SlopeZ = (BottomR - TopR) / FMath::Max(1.0f, TopZ - BottomZ);

	for (int32 i = 0; i < N; ++i)
	{
		const int32 Next = (i + 1) % N;
		const float MidAng = ((static_cast<float>(i) + 0.5f) / static_cast<float>(N)) * UE_TWO_PI;
		const FVector3d OutHint(FMath::Cos(MidAng), FMath::Sin(MidAng), SlopeZ);

		AppendPodiumQuadOutward(Mesh, BotV[i], BotV[Next], TopV[Next], TopV[i], OutHint, SideColor, SideMatID);

		if (bCapTop)
		{
			AppendPodiumTriOutward(Mesh, TopCenterV, TopV[i], TopV[Next], FVector3d(0.0, 0.0, 1.0), TopColor, TopMatID);
		}
		if (bCapBottom)
		{
			AppendPodiumTriOutward(Mesh, BotCenterV, BotV[i], BotV[Next], FVector3d(0.0, 0.0, -1.0), SideColor,
			                       SideMatID);
		}
	}
}
} // namespace

APodiumActor::APodiumActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);
	SceneRoot->SetMobility(EComponentMobility::Movable);

	PodiumMeshComponent = CreateDefaultSubobject<UDynamicMeshComponent>(TEXT("PodiumMeshComponent"));
	PodiumMeshComponent->SetupAttachment(SceneRoot);
	PodiumMeshComponent->SetMobility(EComponentMobility::Movable);
	PodiumMeshComponent->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	PodiumMeshComponent->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	PodiumMeshComponent->SetCollisionObjectType(ECC_WorldStatic);
	PodiumMeshComponent->SetCollisionResponseToAllChannels(ECR_Block);
	PodiumMeshComponent->SetCanEverAffectNavigation(true);
	PodiumMeshComponent->SetComplexAsSimpleCollisionEnabled(true, /*bImmediateUpdate=*/false);
	PodiumMeshComponent->CollisionType = ECollisionTraceFlag::CTF_UseComplexAsSimple;
	PodiumMeshComponent->bUseAsyncCooking = false;
	PodiumMeshComponent->bEnableComplexCollision = true;
	PodiumMeshComponent->bDeferCollisionUpdates = false;
	PodiumMeshComponent->SetCastShadow(true);
}

void APodiumActor::InitializePodium(int32 InPodiumIndex, int32 InRingTier, float InMinPerimeterDeltaZCm,
                                    float InMeasuredSlopeDegrees)
{
	PodiumIndex = InPodiumIndex;
	RingTier = InRingTier;
	MeasuredSlopeDegrees = InMeasuredSlopeDegrees;
	bIsMovementLocked = true;
	bLandmineArmed = true;
	bHasDetonated = false;

	BuildProceduralPodiumMesh(InMinPerimeterDeltaZCm);
	ApplyPodiumMaterials();
}

void APodiumActor::BuildProceduralPodiumMesh(float MinPerimeterDeltaZCm)
{
	if (!PodiumMeshComponent)
	{
		return;
	}

	UE::Geometry::FDynamicMesh3 Mesh;
	Mesh.EnableAttributes();
	Mesh.Attributes()->EnablePrimaryColors();
	Mesh.Attributes()->EnableMaterialID();

	constexpr int32 CylinderSides = 20;
	// Buried lower skirt extends at least -85 cm below the lowest sampled perimeter ground height so zero
	// podiums ever hover or expose underside gaps over sloped terrain.
	const float SkirtBottomZ = FMath::Min(0.0f, MinPerimeterDeltaZCm) - BuriedSkirtDepthCm;

	// 1. Low cylindrical dark-stone base + buried terrain skirt (Z = SkirtBottomZ .. +24 cm).
	AppendPodiumFrustum(Mesh, SkirtBottomZ, 24.0f, PedestalBaseRadiusCm + 6.0f, PedestalBaseRadiusCm, CylinderSides,
	                    PodiumColor_DarkStone, PodiumMat_DarkStone, PodiumColor_DarkStone, PodiumMat_DarkStone, false,
	                    true);

	// 2. Beveled Capitol gold outer collar & crisp top rim (Z = +22 .. +34 cm).
	AppendPodiumFrustum(Mesh, 22.0f, 30.0f, PedestalBaseRadiusCm, PedestalRimRadiusCm, CylinderSides, PodiumColor_Gold,
	                    PodiumMat_CapitolGold, PodiumColor_Gold, PodiumMat_CapitolGold, false, false);
	AppendPodiumFrustum(Mesh, 30.0f, PedestalTopHeightCm, PedestalRimRadiusCm, PedestalRimRadiusCm - 6.0f,
	                    CylinderSides, PodiumColor_Gold, PodiumMat_CapitolGold, PodiumColor_Gold, PodiumMat_CapitolGold,
	                    true, false);

	// 3. Recessed metallic launch deck slightly inset within the beveled gold rim (Z = +34 .. +35.5 cm).
	AppendPodiumFrustum(Mesh, PedestalTopHeightCm - 1.0f, PedestalTopHeightCm + 1.5f, PedestalBaseRadiusCm - 11.0f,
	                    PedestalBaseRadiusCm - 13.0f, CylinderSides, PodiumColor_Plate, PodiumMat_LaunchPlate,
	                    PodiumColor_Plate, PodiumMat_LaunchPlate, true, false);

	// 4. Subtle inward-facing gold chevron arrow (+X local = toward Cornucopia center) flush on launch plate.
	const float ZChev = PedestalTopHeightCm + 2.0f;
	const int32 TipV = Mesh.AppendVertex(FVector3d(78.0, 0.0, ZChev));
	const int32 LeftV = Mesh.AppendVertex(FVector3d(46.0, -22.0, ZChev));
	const int32 RightV = Mesh.AppendVertex(FVector3d(46.0, +22.0, ZChev));
	AppendPodiumTriOutward(Mesh, TipV, RightV, LeftV, FVector3d(0.0, 0.0, 1.0), PodiumColor_Gold,
	                       PodiumMat_CapitolGold);

	PodiumMeshComponent->SetMesh(MoveTemp(Mesh));
	PodiumMeshComponent->UpdateCollision(false);
}

void APodiumActor::ApplyPodiumMaterials()
{
	if (!PodiumMeshComponent)
	{
		return;
	}

	if (ProceduralMaterials.Num() < NumPodiumMaterialSlots)
	{
		ProceduralMaterials.Reset();
		UMaterialInterface* BaseMat =
		    LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

		const FLinearColor Colors[NumPodiumMaterialSlots] = {
		    FLinearColor(0.12f, 0.13f, 0.15f, 1.0f), // 0: Dark cylindrical stone base
		    FLinearColor(0.80f, 0.59f, 0.18f, 1.0f), // 1: Beveled Capitol gold top rim
		    FLinearColor(0.24f, 0.26f, 0.30f, 1.0f), // 2: Armed metallic launch deck
		};
		const float Roughness[NumPodiumMaterialSlots] = {0.68f, 0.24f, 0.34f};

		for (int32 Slot = 0; Slot < NumPodiumMaterialSlots; ++Slot)
		{
			UMaterialInstanceDynamic* MID = BaseMat ? UMaterialInstanceDynamic::Create(BaseMat, this) : nullptr;
			if (MID)
			{
				MID->SetVectorParameterValue(FName(TEXT("Color")), Colors[Slot]);
				MID->SetScalarParameterValue(FName(TEXT("Roughness")), Roughness[Slot]);
			}
			ProceduralMaterials.Add(MID);
		}
	}

	for (int32 Slot = 0; Slot < ProceduralMaterials.Num(); ++Slot)
	{
		if (ProceduralMaterials[Slot])
		{
			PodiumMeshComponent->SetMaterial(Slot, ProceduralMaterials[Slot]);
		}
	}
}

void APodiumActor::UpdateLaunchPlateStatusColor(const FLinearColor& NewColor)
{
	if (ProceduralMaterials.IsValidIndex(PodiumMat_LaunchPlate) && ProceduralMaterials[PodiumMat_LaunchPlate])
	{
		ProceduralMaterials[PodiumMat_LaunchPlate]->SetVectorParameterValue(FName(TEXT("Color")), NewColor);
	}
}

FTransform APodiumActor::GetTributeSpawnTransform(float TributeCapsuleHalfHeightCm) const
{
	const FVector SpawnLoc =
	    GetActorLocation() + FVector(0.0f, 0.0f, PedestalTopHeightCm + 2.0f + TributeCapsuleHalfHeightCm);
	return FTransform(GetActorRotation(), SpawnLoc);
}

void APodiumActor::LockTributeToPodium(AActor* TributeActor, int32 TributeId)
{
	AssignedTribute = TributeActor;
	AssignedTributeId = TributeId;
	bIsMovementLocked = true;
	bLandmineArmed = true;
	bHasDetonated = false;

	if (IsValid(TributeActor))
	{
		// Place tribute cleanly on launch deck facing inward toward Cornucopia while keeping free camera look active.
		const FTransform SpawnXform = GetTributeSpawnTransform();
		TributeActor->SetActorLocationAndRotation(SpawnXform.GetLocation(), SpawnXform.GetRotation().Rotator(), false,
		                                          nullptr, ETeleportType::TeleportPhysics);

		if (APawn* Pawn = Cast<APawn>(TributeActor))
		{
			if (APlayerController* PC = Cast<APlayerController>(Pawn->GetController()))
			{
				// Allow free camera yaw/pitch look during 60 s countdown per §2.1.
				PC->SetIgnoreLookInput(false);
				PC->SetControlRotation(SpawnXform.GetRotation().Rotator());
			}
		}

		ApplyOrRemoveLockedTag(TributeActor, /*bAddTag=*/true);
	}

	UpdateLaunchPlateStatusColor(FLinearColor(0.32f, 0.22f, 0.16f, 1.0f)); // Warm amber-armed plate
}

void APodiumActor::ReleasePodiumLock()
{
	if (!bIsMovementLocked && !bLandmineArmed)
	{
		return;
	}

	bIsMovementLocked = false;
	bLandmineArmed = false;

	if (AActor* Tribute = AssignedTribute.Get())
	{
		ApplyOrRemoveLockedTag(Tribute, /*bAddTag=*/false);
	}

	if (!bHasDetonated)
	{
		UpdateLaunchPlateStatusColor(FLinearColor(0.18f, 0.34f, 0.24f, 1.0f)); // Disarmed green-slate plate
	}

	OnPodiumLockReleased.Broadcast(this);
}

void APodiumActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!bLandmineArmed || bHasDetonated)
	{
		return;
	}

	if (AActor* Tribute = AssignedTribute.Get())
	{
		CheckStepOffViolation(Tribute->GetActorLocation());
	}
}

bool APodiumActor::CheckStepOffViolation(const FVector& TributeLoc)
{
	float MatchTimeSeconds = -1.0f;
	if (const UWorld* World = GetWorld())
	{
		if (const ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
		{
			if (GS->GetMatchMode() == EMatchMode::ShowcaseTest)
			{
				return false;
			}
			MatchTimeSeconds = GS->GetMatchClockSeconds();
		}
	}
	return CheckStepOffViolationAtTime(TributeLoc, MatchTimeSeconds);
}

bool APodiumActor::CheckStepOffViolationAtTime(const FVector& TributeLoc, float MatchTimeSeconds)
{
	if (!bLandmineArmed || bHasDetonated)
	{
		return false;
	}

	// §3 M1 & §2.1 contract: instant landmine detonation if MatchTime < 0 && Dist2D > 110 cm.
	if (MatchTimeSeconds >= 0.0f)
	{
		return false;
	}

	const float Dist2DCm = static_cast<float>(FVector::Dist2D(TributeLoc, GetActorLocation()));
	if (Dist2DCm <= LandmineStepOffRadiusCm)
	{
		return false;
	}

	DetonateLandmine(AssignedTribute.Get(), TributeLoc);
	return true;
}

void APodiumActor::DetonateLandmine(AActor* ViolatingTribute, const FVector& DetonationLocation)
{
	bHasDetonated = true;
	bLandmineArmed = false;
	bIsMovementLocked = false;

	const FGameplayTag LandmineTag = CornucopiaTags::Damage_Hazard_Landmine;
	UpdateLaunchPlateStatusColor(FLinearColor(0.06f, 0.04f, 0.04f, 1.0f)); // Scorched blast crater deck

	if (UWorld* World = GetWorld())
	{
		if (LandmineBlastEffect)
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, LandmineBlastEffect, DetonationLocation,
			                                               FRotator::ZeroRotator, FVector::OneVector, true, true);
		}

		if (IsValid(ViolatingTribute))
		{
			ApplyOrRemoveLockedTag(ViolatingTribute, /*bAddTag=*/false);
			UGameplayStatics::ApplyDamage(ViolatingTribute, LandmineLethalDamage, nullptr, this,
			                              UDamageType::StaticClass());
		}

		const FTributeRosterIdentity VictimIdent = CornucopiaRoster::BuildIdentityForTribute(AssignedTributeId);
		if (UCornucopiaTelemetrySubsystem* Telemetry = World->GetSubsystem<UCornucopiaTelemetrySubsystem>())
		{
			FEliminationTelemetryRecord Record;
			if (const ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
			{
				Record.MatchTimestampSeconds = GS->GetMatchClockSeconds();
			}
			Record.VictimId = AssignedTributeId;
			Record.VictimDistrict = VictimIdent.DistrictNumber;
			Record.VictimBodyVariant = CornucopiaRoster::BodyVariantToString(VictimIdent.BodyVariant);
			Record.AttackerId = INDEX_NONE;
			Record.VictimToken = Telemetry->GetEquippedTokenForTribute(AssignedTributeId);
			Record.DamageSourceTag = LandmineTag.ToString();
			Record.WorldLocation = DetonationLocation;
			Telemetry->RecordElimination(Record);
		}

		if (ACornucopiaGameState* GS = World->GetGameState<ACornucopiaGameState>())
		{
			GS->PushKillfeedEntry(AssignedTributeId, VictimIdent.DistrictNumber, INDEX_NONE, 0,
			                      TEXT("PODIUM LANDMINE VIOLATION"));
			GS->RecordTributeEliminated();
		}
	}

	UE_LOG(LogCornucopia, Warning,
	       TEXT("APodiumActor[%d] LANDMINE DETONATED! TributeId=%d stepped off (> %.1f cm) before T=0 | Tag=%s | "
	            "Loc=%s"),
	       PodiumIndex, AssignedTributeId, LandmineStepOffRadiusCm, *LandmineTag.ToString(),
	       *DetonationLocation.ToCompactString());

	OnLandmineDetonated.Broadcast(this, ViolatingTribute, LandmineTag);
}

void APodiumActor::ApplyOrRemoveLockedTag(AActor* TributeActor, bool bAddTag) const
{
	if (!IsValid(TributeActor))
	{
		return;
	}

	if (const IAbilitySystemInterface* ASI = Cast<IAbilitySystemInterface>(TributeActor))
	{
		if (UAbilitySystemComponent* ASC = ASI->GetAbilitySystemComponent())
		{
			if (bAddTag)
			{
				ASC->AddLooseGameplayTag(CornucopiaTags::State_PodiumLocked);
			}
			else
			{
				ASC->RemoveLooseGameplayTag(CornucopiaTags::State_PodiumLocked);
			}
		}
	}
}
