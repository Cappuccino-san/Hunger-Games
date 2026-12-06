#include "Arena/LootPickupActor.h"
#include "Components/BoxComponent.h"
#include "Components/DynamicMeshComponent.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Materials/MaterialInterface.h"

namespace
{
void AppendBoxToMesh(UE::Geometry::FDynamicMesh3& Mesh, const FVector3d& Center, const FVector3d& HalfExtent,
                     const FVector4f& Color)
{
	UE::Geometry::FDynamicMeshNormalOverlay* Normals = Mesh.Attributes()->PrimaryNormals();
	UE::Geometry::FDynamicMeshUVOverlay* UVs = Mesh.Attributes()->PrimaryUV();
	UE::Geometry::FDynamicMeshColorOverlay* Colors = Mesh.Attributes()->PrimaryColors();

	const double X0 = Center.X - HalfExtent.X;
	const double X1 = Center.X + HalfExtent.X;
	const double Y0 = Center.Y - HalfExtent.Y;
	const double Y1 = Center.Y + HalfExtent.Y;
	const double Z0 = Center.Z - HalfExtent.Z;
	const double Z1 = Center.Z + HalfExtent.Z;

	const FVector3d Corners[8] = {
	    FVector3d(X0, Y0, Z0), FVector3d(X1, Y0, Z0), FVector3d(X1, Y1, Z0), FVector3d(X0, Y1, Z0),
	    FVector3d(X0, Y0, Z1), FVector3d(X1, Y0, Z1), FVector3d(X1, Y1, Z1), FVector3d(X0, Y1, Z1),
	};

	int32 V[8];
	for (int32 i = 0; i < 8; ++i)
	{
		V[i] = Mesh.AppendVertex(Corners[i]);
	}

	auto AddQuad = [&](int32 A, int32 B, int32 C, int32 D, const FVector3f& N)
	{
		const int32 NA = Normals->AppendElement(N);
		const int32 NB = Normals->AppendElement(N);
		const int32 NC = Normals->AppendElement(N);
		const int32 ND = Normals->AppendElement(N);

		const int32 UA = UVs->AppendElement(FVector2f(0.0f, 0.0f));
		const int32 UB = UVs->AppendElement(FVector2f(1.0f, 0.0f));
		const int32 UC = UVs->AppendElement(FVector2f(1.0f, 1.0f));
		const int32 UD = UVs->AppendElement(FVector2f(0.0f, 1.0f));

		const int32 CA = Colors->AppendElement(Color);
		const int32 CB = Colors->AppendElement(Color);
		const int32 CC = Colors->AppendElement(Color);
		const int32 CD = Colors->AppendElement(Color);

		// UE left-handed outward winding: GeometryCore VectorUtil::Normal(v0, v1, v2) = (v2 - v0) x (v1 - v0).
		const int32 T0 = Mesh.AppendTriangle(A, C, B);
		if (T0 >= 0)
		{
			Normals->SetTriangle(T0, UE::Geometry::FIndex3i(NA, NC, NB));
			UVs->SetTriangle(T0, UE::Geometry::FIndex3i(UA, UC, UB));
			Colors->SetTriangle(T0, UE::Geometry::FIndex3i(CA, CC, CB));
		}

		const int32 T1 = Mesh.AppendTriangle(A, D, C);
		if (T1 >= 0)
		{
			Normals->SetTriangle(T1, UE::Geometry::FIndex3i(NA, ND, NC));
			UVs->SetTriangle(T1, UE::Geometry::FIndex3i(UA, UD, UC));
			Colors->SetTriangle(T1, UE::Geometry::FIndex3i(CA, CD, CC));
		}
	};

	// Outward-facing winding matching Unreal left-handed coordinates.
	AddQuad(V[4], V[5], V[6], V[7], FVector3f(0.0f, 0.0f, 1.0f));  // +Z Top
	AddQuad(V[3], V[2], V[1], V[0], FVector3f(0.0f, 0.0f, -1.0f)); // -Z Bottom
	AddQuad(V[1], V[2], V[6], V[5], FVector3f(1.0f, 0.0f, 0.0f));  // +X Front
	AddQuad(V[3], V[0], V[4], V[7], FVector3f(-1.0f, 0.0f, 0.0f)); // -X Back
	AddQuad(V[2], V[3], V[7], V[6], FVector3f(0.0f, 1.0f, 0.0f));  // +Y Right
	AddQuad(V[0], V[1], V[5], V[4], FVector3f(0.0f, -1.0f, 0.0f)); // -Y Left
}

FVector4f GetColorForCategory(FName Category, FName LootTier)
{
	if (Category == FName(TEXT("Weapon")))
	{
		return LootTier == FName(TEXT("Center")) ? FVector4f(0.78f, 0.62f, 0.26f, 1.0f)
		                                         : FVector4f(0.55f, 0.58f, 0.62f, 1.0f);
	}
	if (Category == FName(TEXT("Medical")))
	{
		return FVector4f(0.82f, 0.22f, 0.22f, 1.0f);
	}
	if (Category == FName(TEXT("Consumable")))
	{
		return FVector4f(0.24f, 0.56f, 0.78f, 1.0f);
	}
	if (Category == FName(TEXT("Gear")))
	{
		return FVector4f(0.26f, 0.34f, 0.24f, 1.0f);
	}
	if (Category == FName(TEXT("Ammo")))
	{
		return FVector4f(0.68f, 0.48f, 0.22f, 1.0f);
	}
	if (Category == FName(TEXT("Trap")))
	{
		return FVector4f(0.35f, 0.35f, 0.38f, 1.0f);
	}
	return FVector4f(0.52f, 0.44f, 0.34f, 1.0f); // Material
}
} // namespace

ALootPickupActor::ALootPickupActor()
{
	PrimaryActorTick.bCanEverTick = false;

	PickupBounds = CreateDefaultSubobject<UBoxComponent>(TEXT("PickupBounds"));
	SetRootComponent(PickupBounds);
	PickupBounds->SetBoxExtent(ItemHalfExtentCm, false);
	PickupBounds->SetMobility(EComponentMobility::Static);
	PickupBounds->SetCollisionObjectType(ECC_WorldDynamic);
	PickupBounds->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	PickupBounds->SetCollisionResponseToAllChannels(ECR_Ignore);
	PickupBounds->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	PickupBounds->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	PickupBounds->SetGenerateOverlapEvents(true);
	PickupBounds->SetCanEverAffectNavigation(false);

	VisualMeshComponent = CreateDefaultSubobject<UDynamicMeshComponent>(TEXT("VisualMeshComponent"));
	VisualMeshComponent->SetupAttachment(PickupBounds);
	VisualMeshComponent->SetMobility(EComponentMobility::Static);
	VisualMeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	VisualMeshComponent->SetCanEverAffectNavigation(false);
	VisualMeshComponent->SetCastShadow(true);
}

FVector ALootPickupActor::ComputeHalfExtentForItem(const FItemDataRow& ItemRow)
{
	if (ItemRow.Category == FName(TEXT("Weapon")))
	{
		if (ItemRow.WeaponArchetype == FName(TEXT("Spear")))
		{
			return FVector(58.0f, 8.0f, 6.0f);
		}
		if (ItemRow.WeaponArchetype == FName(TEXT("RecurveBow")))
		{
			return FVector(46.0f, 16.0f, 6.0f);
		}
		if (ItemRow.WeaponArchetype == FName(TEXT("Hatchet")))
		{
			return FVector(26.0f, 11.0f, 6.0f);
		}
		if (ItemRow.WeaponArchetype == FName(TEXT("CombatKnife")))
		{
			return FVector(18.0f, 7.0f, 5.0f);
		}
		return FVector(16.0f, 12.0f, 5.0f); // ImprovisedSling
	}

	if (ItemRow.Category == FName(TEXT("Gear")))
	{
		return FVector(24.0f, 18.0f, 14.0f);
	}
	if (ItemRow.Category == FName(TEXT("Ammo")))
	{
		return FVector(22.0f, 10.0f, 6.0f);
	}
	if (ItemRow.Category == FName(TEXT("Trap")))
	{
		return FVector(20.0f, 20.0f, 7.0f);
	}
	if (ItemRow.Category == FName(TEXT("Consumable")) || ItemRow.Category == FName(TEXT("Medical")))
	{
		return FVector(14.0f, 12.0f, 10.0f);
	}

	return FVector(15.0f, 13.0f, 7.0f); // Material
}

void ALootPickupActor::InitializeFromItemRow(FName InItemID, const FItemDataRow& InItemRow, int32 InQuantity,
                                             int32 InLootSlotIndex, const FVector& InHalfExtentCm,
                                             float InGroundSnapGapCm, UMaterialInterface* InVisualMaterial)
{
	ItemID = InItemID;
	DisplayName = InItemRow.DisplayName;
	Category = InItemRow.Category;
	WeaponArchetype = InItemRow.WeaponArchetype;
	LootTier = InItemRow.LootTier;
	Quantity = FMath::Clamp(InQuantity, 1, FMath::Max(1, InItemRow.MaxStack));
	UnitWeightKg = InItemRow.WeightKg;
	LootSlotIndex = InLootSlotIndex;
	ItemHalfExtentCm = InHalfExtentCm;
	GroundSnapGapCm = InGroundSnapGapCm;
	bIsConsumed = false;

	if (PickupBounds)
	{
		PickupBounds->SetBoxExtent(ItemHalfExtentCm, true);
		PickupBounds->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	}

	SetActorHiddenInGame(false);
	BuildProceduralItemVisual(InVisualMaterial);
}

bool ALootPickupActor::ConsumePickup(AActor* CollectorActor)
{
	if (bIsConsumed)
	{
		return false;
	}

	bIsConsumed = true;
	if (PickupBounds)
	{
		PickupBounds->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		PickupBounds->SetGenerateOverlapEvents(false);
	}
	SetActorHiddenInGame(true);

	OnLootConsumed.Broadcast(this, CollectorActor);
	return true;
}

void ALootPickupActor::BuildProceduralItemVisual(UMaterialInterface* InVisualMaterial)
{
	if (!VisualMeshComponent)
	{
		return;
	}

	UE::Geometry::FDynamicMesh3 Mesh;
	Mesh.EnableAttributes();
	Mesh.Attributes()->EnablePrimaryColors();

	const FVector4f PrimaryColor = GetColorForCategory(Category, LootTier);
	const FVector4f AccentColor(0.22f, 0.18f, 0.14f, 1.0f);

	const FVector3d Ext(ItemHalfExtentCm.X, ItemHalfExtentCm.Y, ItemHalfExtentCm.Z);

	if (Category == FName(TEXT("Weapon")) && WeaponArchetype == FName(TEXT("Spear")))
	{
		// Wooden shaft + metallic spearhead silhouette.
		AppendBoxToMesh(Mesh, FVector3d(-Ext.X * 0.15, 0.0, 0.0), FVector3d(Ext.X * 0.78, Ext.Y * 0.35, Ext.Z * 0.45),
		                AccentColor);
		AppendBoxToMesh(Mesh, FVector3d(Ext.X * 0.78, 0.0, 0.0), FVector3d(Ext.X * 0.22, Ext.Y * 0.85, Ext.Z * 0.55),
		                PrimaryColor);
	}
	else if (Category == FName(TEXT("Weapon")) && WeaponArchetype == FName(TEXT("RecurveBow")))
	{
		// Curved limb silhouette approximation + central riser.
		AppendBoxToMesh(Mesh, FVector3d(0.0, -Ext.Y * 0.35, 0.0), FVector3d(Ext.X * 0.92, Ext.Y * 0.22, Ext.Z * 0.55),
		                PrimaryColor);
		AppendBoxToMesh(Mesh, FVector3d(0.0, Ext.Y * 0.35, 0.0), FVector3d(Ext.X * 0.85, Ext.Y * 0.08, Ext.Z * 0.20),
		                AccentColor);
	}
	else if (Category == FName(TEXT("Weapon")) && WeaponArchetype == FName(TEXT("Hatchet")))
	{
		AppendBoxToMesh(Mesh, FVector3d(-Ext.X * 0.20, 0.0, 0.0), FVector3d(Ext.X * 0.75, Ext.Y * 0.28, Ext.Z * 0.50),
		                AccentColor);
		AppendBoxToMesh(Mesh, FVector3d(Ext.X * 0.52, Ext.Y * 0.28, 0.0),
		                FVector3d(Ext.X * 0.36, Ext.Y * 0.65, Ext.Z * 0.65), PrimaryColor);
	}
	else if (Category == FName(TEXT("Gear")))
	{
		// Expedition pack body + top flap.
		AppendBoxToMesh(Mesh, FVector3d(0.0, 0.0, -Ext.Z * 0.08), FVector3d(Ext.X * 0.95, Ext.Y * 0.95, Ext.Z * 0.85),
		                PrimaryColor);
		AppendBoxToMesh(Mesh, FVector3d(0.0, 0.0, Ext.Z * 0.75), FVector3d(Ext.X * 0.82, Ext.Y * 0.82, Ext.Z * 0.22),
		                AccentColor);
	}
	else
	{
		// Compact supply crate / pouch / blade silhouette matching collision bounds cleanly.
		AppendBoxToMesh(Mesh, FVector3d::ZeroVector, FVector3d(Ext.X * 0.95, Ext.Y * 0.95, Ext.Z * 0.95), PrimaryColor);
	}

	if (InVisualMaterial)
	{
		VisualMeshComponent->SetMaterial(0, InVisualMaterial);
	}

	VisualMeshComponent->SetMesh(MoveTemp(Mesh));
}
