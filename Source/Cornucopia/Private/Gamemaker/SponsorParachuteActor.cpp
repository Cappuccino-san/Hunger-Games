#include "Gamemaker/SponsorParachuteActor.h"
#include "Arena/ArenaGeneratorSubsystem.h"
#include "Arena/LootPickupActor.h"
#include "Audio/CornucopiaAudioSubsystem.h"
#include "Character/InventoryComponent.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Core/CornucopiaModule.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Perception/AISense_Hearing.h"

namespace
{
void AppendSponsorBox(UE::Geometry::FDynamicMesh3& Mesh, const FVector3d& Center, const FVector3d& HalfExtents,
                      const FVector4f& Color, int32 MatID)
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

	UE::Geometry::FDynamicMeshNormalOverlay* Normals = Mesh.Attributes()->PrimaryNormals();
	UE::Geometry::FDynamicMeshUVOverlay* UVs = Mesh.Attributes()->PrimaryUV();
	UE::Geometry::FDynamicMeshColorOverlay* Colors = Mesh.Attributes()->PrimaryColors();
	UE::Geometry::FDynamicMeshMaterialAttribute* MatAttr = Mesh.Attributes()->GetMaterialID();

	auto EmitTri = [&](int32 A, int32 B, int32 C, const FVector3d& Hint)
	{
		const FVector3d P0 = Mesh.GetVertex(A);
		const FVector3d P1 = Mesh.GetVertex(B);
		const FVector3d P2 = Mesh.GetVertex(C);
		FVector3d N = (P2 - P0).Cross(P1 - P0);
		if (N.SquaredLength() <= UE_DOUBLE_SMALL_NUMBER)
		{
			return;
		}
		if (N.Dot(Hint) < 0.0)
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
			MatAttr->SetValue(Tri, MatID);
		}
	};

	auto Quad = [&](int32 A, int32 B, int32 C, int32 D, const FVector3d& Hint)
	{
		EmitTri(A, B, C, Hint);
		EmitTri(A, C, D, Hint);
	};

	Quad(V[4], V[5], V[6], V[7], FVector3d(0.0, 0.0, 1.0));
	Quad(V[0], V[3], V[2], V[1], FVector3d(0.0, 0.0, -1.0));
	Quad(V[1], V[2], V[6], V[5], FVector3d(1.0, 0.0, 0.0));
	Quad(V[0], V[4], V[7], V[3], FVector3d(-1.0, 0.0, 0.0));
	Quad(V[3], V[7], V[6], V[2], FVector3d(0.0, 1.0, 0.0));
	Quad(V[0], V[1], V[5], V[4], FVector3d(0.0, -1.0, 0.0));
}
} // namespace

ASponsorParachuteActor::ASponsorParachuteActor()
{
	PrimaryActorTick.bCanEverTick = true;

	RootScene = CreateDefaultSubobject<USceneComponent>(TEXT("RootScene"));
	SetRootComponent(RootScene);

	CanisterMesh = CreateDefaultSubobject<UDynamicMeshComponent>(TEXT("CanisterMesh"));
	CanisterMesh->SetupAttachment(RootScene);
	CanisterMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	CanisterMesh->SetCanEverAffectNavigation(false);
	CanisterMesh->SetCastShadow(true);

	ParachuteMesh = CreateDefaultSubobject<UDynamicMeshComponent>(TEXT("ParachuteMesh"));
	ParachuteMesh->SetupAttachment(RootScene);
	ParachuteMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ParachuteMesh->SetCanEverAffectNavigation(false);
	ParachuteMesh->SetCastShadow(true);

	SkyBeaconMesh = CreateDefaultSubobject<UDynamicMeshComponent>(TEXT("SkyBeaconMesh"));
	SkyBeaconMesh->SetupAttachment(RootScene);
	SkyBeaconMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SkyBeaconMesh->SetCanEverAffectNavigation(false);
	SkyBeaconMesh->SetCastShadow(false);
}

void ASponsorParachuteActor::InitializeSponsorDrop(const FVector& InTargetGroundLocation, int32 InDropSeed,
                                                   float InPostLandBeaconDurationSeconds)
{
	DropSeed = InDropSeed;
	PostLandBeaconDurationSeconds = FMath::Max(5.0f, InPostLandBeaconDurationSeconds);
	TargetGroundLocation = InTargetGroundLocation;

	// Ground-snap exact touchdown Z against cooked terrain collision
	if (UWorld* World = GetWorld())
	{
		float FallbackZ = static_cast<float>(TargetGroundLocation.Z);
		if (const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
		{
			if (!ArenaGen->GetTerrainChunks().IsEmpty())
			{
				FallbackZ = ArenaGen->SampleHeightAtWorldXY(static_cast<float>(TargetGroundLocation.X),
				                                            static_cast<float>(TargetGroundLocation.Y));
			}
		}

		FCollisionQueryParams Params(SCENE_QUERY_STAT(CornucopiaSponsorGroundSnap), /*bTraceComplex=*/true, this);
		FHitResult Hit;
		if (World->LineTraceSingleByChannel(
		        Hit, FVector(TargetGroundLocation.X, TargetGroundLocation.Y, FallbackZ + 3500.0f),
		        FVector(TargetGroundLocation.X, TargetGroundLocation.Y, FallbackZ - 3500.0f), ECC_WorldStatic, Params))
		{
			TargetGroundLocation.Z = Hit.ImpactPoint.Z;
		}
		else
		{
			TargetGroundLocation.Z = FallbackZ;
		}
	}

	SetActorLocation(TargetGroundLocation + FVector(0.0f, 0.0f, DropStartAltitudeCm));
	ElapsedSeconds = 0.0f;
	TimeSinceLandedSeconds = 0.0f;
	bHasLanded = false;
	bInitialized = true;

	BuildVisualComponents();
	EmitSponsorChime(TargetGroundLocation);

	UE_LOG(LogCornucopia, Log, TEXT("ASponsorParachuteActor deployed above %s (Altitude=%.0f m)"),
	       *TargetGroundLocation.ToCompactString(), DropStartAltitudeCm * 0.01f);
}

void ASponsorParachuteActor::BuildVisualComponents()
{
	const FVector4f SilverC(0.88f, 0.90f, 0.94f, 1.0f);
	const FVector4f GoldC(0.95f, 0.78f, 0.24f, 1.0f);

	// 1. Gleaming silver/gold Capitol supply canister
	if (CanisterMesh)
	{
		UE::Geometry::FDynamicMesh3 Mesh;
		Mesh.EnableAttributes();
		Mesh.Attributes()->EnablePrimaryColors();
		Mesh.Attributes()->EnableMaterialID();
		AppendSponsorBox(Mesh, FVector3d(0.0, 0.0, 22.0), FVector3d(18.0, 18.0, 22.0), SilverC, 0);
		AppendSponsorBox(Mesh, FVector3d(0.0, 0.0, 24.0), FVector3d(20.0, 20.0, 4.0), GoldC, 1);
		CanisterMesh->SetMesh(MoveTemp(Mesh));
	}

	// 2. Silver parachute canopy + 4 suspension cords
	if (ParachuteMesh)
	{
		UE::Geometry::FDynamicMesh3 Mesh;
		Mesh.EnableAttributes();
		Mesh.Attributes()->EnablePrimaryColors();
		Mesh.Attributes()->EnableMaterialID();
		// Domed silver canopy crown & side panels
		AppendSponsorBox(Mesh, FVector3d(0.0, 0.0, 240.0), FVector3d(115.0, 115.0, 12.0), SilverC, 0);
		AppendSponsorBox(Mesh, FVector3d(0.0, 0.0, 256.0), FVector3d(78.0, 78.0, 10.0), GoldC, 1);
		// 4 thin silver cords descending to canister
		AppendSponsorBox(Mesh, FVector3d(+55.0, +55.0, 138.0), FVector3d(1.5, 1.5, 100.0), SilverC, 0);
		AppendSponsorBox(Mesh, FVector3d(-55.0, +55.0, 138.0), FVector3d(1.5, 1.5, 100.0), SilverC, 0);
		AppendSponsorBox(Mesh, FVector3d(+55.0, -55.0, 138.0), FVector3d(1.5, 1.5, 100.0), SilverC, 0);
		AppendSponsorBox(Mesh, FVector3d(-55.0, -55.0, 138.0), FVector3d(1.5, 1.5, 100.0), SilverC, 0);
		ParachuteMesh->SetMesh(MoveTemp(Mesh));
	}

	// Assign solid metallic silver & gold materials
	if (SolidMaterials.Num() < 2)
	{
		SolidMaterials.Reset();
		UMaterialInterface* BaseMat =
		    LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		const FLinearColor Colors[2] = {FLinearColor(0.88f, 0.90f, 0.94f, 1.0f),
		                                FLinearColor(0.95f, 0.78f, 0.24f, 1.0f)};
		for (int32 s = 0; s < 2; ++s)
		{
			UMaterialInstanceDynamic* MID = BaseMat ? UMaterialInstanceDynamic::Create(BaseMat, this) : nullptr;
			if (MID)
			{
				MID->SetVectorParameterValue(FName(TEXT("Color")), Colors[s]);
				if (CanisterMesh)
				{
					CanisterMesh->SetMaterial(s, MID);
				}
				if (ParachuteMesh)
				{
					ParachuteMesh->SetMaterial(s, MID);
				}
			}
			SolidMaterials.Add(MID);
		}
	}

	// 3. Tall (>= 200 m -> 260 m) skyward emissive gold/cyan vertical light beacon column persisting until looted
	if (SkyBeaconMesh)
	{
		UE::Geometry::FDynamicMesh3 Beacon;
		Beacon.EnableAttributes();
		Beacon.Attributes()->EnablePrimaryColors();
		Beacon.Attributes()->EnableMaterialID();
		// Outer glowing gold halo column (260 m tall)
		AppendSponsorBox(Beacon, FVector3d(0.0, 0.0, 13000.0), FVector3d(68.0, 68.0, 13000.0),
		                 FVector4f(1.00f, 0.86f, 0.24f, 1.0f), 0);
		// Inner high-intensity cyan core beam (260 m tall)
		AppendSponsorBox(Beacon, FVector3d(0.0, 0.0, 13000.0), FVector3d(28.0, 28.0, 13000.0),
		                 FVector4f(0.28f, 0.96f, 1.00f, 1.0f), 1);
		SkyBeaconMesh->SetMesh(MoveTemp(Beacon));

		UMaterialInterface* TransMat = LoadObject<UMaterialInterface>(
		    nullptr, TEXT("/Game/Cornucopia/Materials/M_HazardEmissive.M_HazardEmissive"));
		if (!TransMat)
		{
			TransMat = LoadObject<UMaterialInterface>(
			    nullptr,
			    TEXT("/Engine/EngineMaterials/Widget3DPassThrough_Translucent.Widget3DPassThrough_Translucent"));
		}
		if (TransMat)
		{
			BeaconMaterial = UMaterialInstanceDynamic::Create(TransMat, this);
			if (BeaconMaterial)
			{
				BeaconMaterial->SetVectorParameterValue(FName(TEXT("TintColor")),
				                                        FLinearColor(1.00f, 0.84f, 0.22f, 1.0f));
				BeaconMaterial->SetScalarParameterValue(FName(TEXT("EmissiveStrength")), 7.5f);
				BeaconMaterial->SetScalarParameterValue(FName(TEXT("Opacity")), 0.42f);
				SkyBeaconMesh->SetMaterial(0, BeaconMaterial);
			}

			BeaconCoreMaterial = UMaterialInstanceDynamic::Create(TransMat, this);
			if (BeaconCoreMaterial)
			{
				BeaconCoreMaterial->SetVectorParameterValue(FName(TEXT("TintColor")),
				                                            FLinearColor(0.28f, 0.96f, 1.00f, 1.0f));
				BeaconCoreMaterial->SetScalarParameterValue(FName(TEXT("EmissiveStrength")), 12.0f);
				BeaconCoreMaterial->SetScalarParameterValue(FName(TEXT("Opacity")), 0.72f);
				SkyBeaconMesh->SetMaterial(1, BeaconCoreMaterial);
			}
		}
	}
}

void ASponsorParachuteActor::EmitSponsorChime(const FVector& Location)
{
	bSponsorChimeEmitted = true;
	if (UWorld* World = GetWorld())
	{
		if (UCornucopiaAudioSubsystem* AudioSub = World->GetSubsystem<UCornucopiaAudioSubsystem>())
		{
			AudioSub->PlaySponsorChime(Location, this);
		}
		else
		{
			UAISense_Hearing::ReportNoiseEvent(World, Location, 1.5f, this, ChimeHearingRadiusCm,
			                                   FName(TEXT("SponsorParachuteChime")));
		}
	}
	UE_LOG(LogCornucopia, Log, TEXT("ASponsorParachuteActor CHIME broadcast at %s (Radius=%.0f m)"),
	       *Location.ToCompactString(), ChimeHearingRadiusCm * 0.01f);
}

void ASponsorParachuteActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!bInitialized || DeltaSeconds <= 0.0f)
	{
		return;
	}

	ElapsedSeconds += DeltaSeconds;

	if (!bHasLanded)
	{
		FVector Loc = GetActorLocation();
		Loc.Z -= DescentSpeedCmPerSec * DeltaSeconds;
		// Gentle parachute pendulum sway during descent
		const float SwayRoll = FMath::Sin(ElapsedSeconds * 2.2f) * 8.0f;
		const float SwayPitch = FMath::Cos(ElapsedSeconds * 1.7f) * 5.0f;
		SetActorRotation(FRotator(SwayPitch, ElapsedSeconds * 18.0f, SwayRoll));

		if (Loc.Z <= TargetGroundLocation.Z + 2.0f)
		{
			CompleteTouchdown();
		}
		else
		{
			SetActorLocation(Loc);
		}
	}
	else
	{
		TimeSinceLandedSeconds += DeltaSeconds;
		// Skyward beacon persists until all spawned supplies have been looted (or consumed/removed).
		bool bAnyUnlooted = false;
		for (const TWeakObjectPtr<ALootPickupActor>& SupplyPtr : SpawnedSupplies)
		{
			if (const ALootPickupActor* Pickup = SupplyPtr.Get())
			{
				if (IsValid(Pickup) && !Pickup->IsConsumed())
				{
					bAnyUnlooted = true;
					break;
				}
			}
		}
		if (!bAnyUnlooted)
		{
			if (SkyBeaconMesh)
			{
				SkyBeaconMesh->SetVisibility(false);
			}
			Destroy();
		}
	}
}

int32 ASponsorParachuteActor::ForceTouchdownAndSpawnSupplies()
{
	if (!bHasLanded)
	{
		CompleteTouchdown();
	}
	return SpawnedSupplies.Num();
}

void ASponsorParachuteActor::CompleteTouchdown()
{
	if (bHasLanded)
	{
		return;
	}

	bHasLanded = true;
	TimeSinceLandedSeconds = 0.0f;
	SetActorLocationAndRotation(TargetGroundLocation, FRotator::ZeroRotator);

	if (ParachuteMesh)
	{
		ParachuteMesh->SetVisibility(false);
	}

	EmitSponsorChime(TargetGroundLocation);

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// Deterministic high-value sponsor supply pool (Medical + Purified Water + High-tier weapon/ammo)
	FRandomStream SupplyRng(DropSeed ^ 0x4C5219A3);
	const FName GuaranteedMedical =
	    (SupplyRng.FRand() < 0.55f) ? FName(TEXT("MED_Bandage")) : FName(TEXT("MED_AntidoteVial"));
	const FName GuaranteedSustenance =
	    (SupplyRng.FRand() < 0.65f) ? FName(TEXT("CONS_WaterPurified")) : FName(TEXT("CONS_RationPack"));
	const FName BonusItems[] = {FName(TEXT("WPN_HuntingSpear")), FName(TEXT("WPN_RecurveBow")),
	                            FName(TEXT("WPN_Machete")), FName(TEXT("AMMO_Arrow"))};
	const FName BonusItem = BonusItems[SupplyRng.RandRange(0, UE_ARRAY_COUNT(BonusItems) - 1)];

	const FName DropItemIds[3] = {GuaranteedMedical, GuaranteedSustenance, BonusItem};
	const int32 DropQuantities[3] = {2, 2, (BonusItem == FName(TEXT("AMMO_Arrow"))) ? 8 : 1};

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	for (int32 i = 0; i < 3; ++i)
	{
		FName CanonicalId;
		FItemDataRow Row;
		if (!UInventoryComponent::ResolveItemRow(DropItemIds[i], CanonicalId, Row))
		{
			continue;
		}

		const float AngleRad = (static_cast<float>(i) / 3.0f) * UE_TWO_PI;
		const FVector Offset(FMath::Cos(AngleRad) * 95.0f, FMath::Sin(AngleRad) * 95.0f, 0.0f);
		FVector SpawnPos = TargetGroundLocation + Offset;

		FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(CornucopiaSponsorSupplySnap), /*bTraceComplex=*/true, this);
		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, SpawnPos + FVector(0.0f, 0.0f, 600.0f),
		                                    SpawnPos - FVector(0.0f, 0.0f, 600.0f), ECC_WorldStatic, TraceParams))
		{
			SpawnPos.Z = Hit.ImpactPoint.Z + 2.0f;
		}

		const FVector HalfExt = ALootPickupActor::ComputeHalfExtentForItem(Row);
		SpawnPos.Z += HalfExt.Z;

		ALootPickupActor* Pickup = World->SpawnActor<ALootPickupActor>(ALootPickupActor::StaticClass(), SpawnPos,
		                                                               FRotator::ZeroRotator, SpawnParams);
		if (IsValid(Pickup))
		{
			Pickup->InitializeFromItemRow(CanonicalId, Row, DropQuantities[i], /*InLootSlotIndex=*/INDEX_NONE, HalfExt,
			                              /*InGroundSnapGapCm=*/0.0f);
			SpawnedSupplies.Add(Pickup);
		}
	}

	OnSponsorDropLanded.Broadcast(this, TargetGroundLocation);
	UE_LOG(LogCornucopia, Log, TEXT("ASponsorParachuteActor LANDED at %s | SpawnedSupplies=%d"),
	       *TargetGroundLocation.ToCompactString(), SpawnedSupplies.Num());
}
