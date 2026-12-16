#include "Arena/LootPickupActor.h"
#include "Components/BoxComponent.h"
#include "Components/DynamicMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/CornucopiaWeaponAssets.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

namespace
{
constexpr int32 LootMat_Primary = 0;
constexpr int32 LootMat_Accent = 1;
constexpr int32 LootMat_TierHighlight = 2;
constexpr int32 NumLootMaterialSlots = 3;

void AppendLootTriOutward(UE::Geometry::FDynamicMesh3& Mesh, int32 V0, int32 V1, int32 V2, const FVector3d& OutwardHint,
                          const FVector4f& Color, int32 MaterialID)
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
	const int32 U2 = UVs->AppendElement(FVector2f(1.0f, 1.0f));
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

void AppendLootBox(UE::Geometry::FDynamicMesh3& Mesh, const FVector3d& Center, const FVector3d& HalfExtent,
                   const FVector4f& Color, int32 MaterialID)
{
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

	auto AddFace = [&](int32 A, int32 B, int32 C, int32 D, const FVector3d& Hint)
	{
		AppendLootTriOutward(Mesh, A, B, C, Hint, Color, MaterialID);
		AppendLootTriOutward(Mesh, A, C, D, Hint, Color, MaterialID);
	};

	AddFace(V[4], V[5], V[6], V[7], FVector3d(0.0, 0.0, 1.0));  // +Z
	AddFace(V[3], V[2], V[1], V[0], FVector3d(0.0, 0.0, -1.0)); // -Z
	AddFace(V[1], V[2], V[6], V[5], FVector3d(1.0, 0.0, 0.0));  // +X
	AddFace(V[3], V[0], V[4], V[7], FVector3d(-1.0, 0.0, 0.0)); // -X
	AddFace(V[2], V[3], V[7], V[6], FVector3d(0.0, 1.0, 0.0));  // +Y
	AddFace(V[0], V[1], V[5], V[4], FVector3d(0.0, -1.0, 0.0)); // -Y
}

struct FLootVisualPalette
{
	FLinearColor Primary;
	FLinearColor Accent;
	FLinearColor TierHighlight;
	float PrimaryRoughness = 0.42f;
};

FLootVisualPalette GetPaletteForItem(FName Category, FName LootTier)
{
	FLootVisualPalette P;

	// Tier highlight collar / trim band for instant floor & plinth readability.
	if (LootTier == FName(TEXT("Center")))
	{
		P.TierHighlight = FLinearColor(0.95f, 0.72f, 0.16f, 1.0f); // Bright Capitol Gold
	}
	else if (LootTier == FName(TEXT("Mid")))
	{
		P.TierHighlight = FLinearColor(0.18f, 0.78f, 0.92f, 1.0f); // Crisp Cyan-Teal
	}
	else
	{
		P.TierHighlight = FLinearColor(0.84f, 0.48f, 0.22f, 1.0f); // Warm Copper-Amber
	}

	if (Category == FName(TEXT("Weapon")))
	{
		P.Primary = (LootTier == FName(TEXT("Center"))) ? FLinearColor(0.84f, 0.86f, 0.90f, 1.0f)
		                                                : FLinearColor(0.56f, 0.60f, 0.66f, 1.0f);
		P.Accent = FLinearColor(0.32f, 0.18f, 0.09f, 1.0f); // Rich dark walnut handle/shaft
		P.PrimaryRoughness = 0.22f;
	}
	else if (Category == FName(TEXT("Medical")))
	{
		P.Primary = FLinearColor(0.94f, 0.94f, 0.96f, 1.0f); // Crisp medical white case
		P.Accent = FLinearColor(0.90f, 0.10f, 0.12f, 1.0f);  // Bold crimson cross
		P.PrimaryRoughness = 0.35f;
	}
	else if (Category == FName(TEXT("Consumable")))
	{
		P.Primary = FLinearColor(0.14f, 0.56f, 0.86f, 1.0f); // High-visibility canteen blue
		P.Accent = FLinearColor(0.16f, 0.20f, 0.24f, 1.0f);  // Dark cap & strap
		P.PrimaryRoughness = 0.30f;
	}
	else if (Category == FName(TEXT("Gear")))
	{
		P.Primary = FLinearColor(0.20f, 0.34f, 0.18f, 1.0f); // Tactical field olive backpack
		P.Accent = FLinearColor(0.12f, 0.13f, 0.14f, 1.0f);  // Heavy dark straps & pockets
		P.PrimaryRoughness = 0.65f;
	}
	else if (Category == FName(TEXT("Ammo")))
	{
		P.Primary = FLinearColor(0.68f, 0.44f, 0.16f, 1.0f); // Warm timber shafts / quiver
		P.Accent = FLinearColor(0.88f, 0.24f, 0.16f, 1.0f);  // Bright fletching feathers
		P.PrimaryRoughness = 0.48f;
	}
	else if (Category == FName(TEXT("Trap")))
	{
		P.Primary = FLinearColor(0.28f, 0.30f, 0.34f, 1.0f); // Forged steel snare frame
		P.Accent = FLinearColor(0.82f, 0.52f, 0.14f, 1.0f);  // Brass trigger pan
		P.PrimaryRoughness = 0.30f;
	}
	else
	{
		// Crafting materials & supply crates: warm russet timber + dark cordage tie.
		P.Primary = FLinearColor(0.58f, 0.38f, 0.22f, 1.0f);
		P.Accent = FLinearColor(0.24f, 0.20f, 0.16f, 1.0f);
		P.PrimaryRoughness = 0.68f;
	}

	return P;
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
	VisualMeshComponent->SetGenerateOverlapEvents(false);
	VisualMeshComponent->SetCanEverAffectNavigation(false);
	VisualMeshComponent->SetCastShadow(true);
	VisualMeshComponent->bAffectDistanceFieldLighting = false;
	VisualMeshComponent->bCastFarShadow = false;
	VisualMeshComponent->bCastContactShadow = false;
	VisualMeshComponent->PrimaryComponentTick.bCanEverTick = false;
	VisualMeshComponent->PrimaryComponentTick.bStartWithTickEnabled = false;

	CookedMeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CookedMeshComponent"));
	CookedMeshComponent->SetupAttachment(PickupBounds);
	CookedMeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	CookedMeshComponent->SetGenerateOverlapEvents(false);
	CookedMeshComponent->SetCanEverAffectNavigation(false);
	CookedMeshComponent->SetCastShadow(true);
	CookedMeshComponent->bCastContactShadow = false;
	CookedMeshComponent->PrimaryComponentTick.bCanEverTick = false;
	CookedMeshComponent->PrimaryComponentTick.bStartWithTickEnabled = false;
	CookedMeshComponent->SetVisibility(false);
}

FVector ALootPickupActor::ComputeHalfExtentForItem(const FItemDataRow& ItemRow)
{
	if (ItemRow.Category == FName(TEXT("Weapon")))
	{
		if (ItemRow.WeaponArchetype == FName(TEXT("Spear")))
		{
			return FVector(62.0f, 10.0f, 8.0f);
		}
		if (ItemRow.WeaponArchetype == FName(TEXT("RecurveBow")))
		{
			return FVector(50.0f, 20.0f, 8.0f);
		}
		if (ItemRow.WeaponArchetype == FName(TEXT("Hatchet")))
		{
			return FVector(30.0f, 15.0f, 8.0f);
		}
		if (ItemRow.WeaponArchetype == FName(TEXT("CombatKnife")))
		{
			return FVector(22.0f, 10.0f, 7.0f);
		}
		return FVector(22.0f, 16.0f, 8.0f); // ImprovisedSling
	}

	if (ItemRow.Category == FName(TEXT("Gear")))
	{
		return FVector(30.0f, 24.0f, 18.0f);
	}
	if (ItemRow.Category == FName(TEXT("Ammo")))
	{
		return FVector(28.0f, 14.0f, 9.0f);
	}
	if (ItemRow.Category == FName(TEXT("Trap")))
	{
		return FVector(24.0f, 24.0f, 10.0f);
	}
	if (ItemRow.Category == FName(TEXT("Medical")))
	{
		return FVector(22.0f, 18.0f, 12.0f);
	}
	if (ItemRow.Category == FName(TEXT("Consumable")))
	{
		return FVector(20.0f, 16.0f, 14.0f);
	}

	return FVector(22.0f, 18.0f, 11.0f); // Material supply crate/bundle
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

void ALootPickupActor::ApplyLootMaterials(UMaterialInterface* InVisualMaterial)
{
	if (!VisualMeshComponent)
	{
		return;
	}

	if (InVisualMaterial)
	{
		for (int32 Slot = 0; Slot < NumLootMaterialSlots; ++Slot)
		{
			VisualMeshComponent->SetMaterial(Slot, InVisualMaterial);
		}
		return;
	}

	const FLootVisualPalette Palette = GetPaletteForItem(Category, LootTier);
	UMaterialInterface* BaseMat =
	    LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	ProceduralMaterials.Reset();
	const FLinearColor SlotColors[NumLootMaterialSlots] = {Palette.Primary, Palette.Accent, Palette.TierHighlight};
	const float SlotRoughness[NumLootMaterialSlots] = {Palette.PrimaryRoughness, 0.55f, 0.22f};

	for (int32 Slot = 0; Slot < NumLootMaterialSlots; ++Slot)
	{
		UMaterialInstanceDynamic* MID = BaseMat ? UMaterialInstanceDynamic::Create(BaseMat, this) : nullptr;
		if (MID)
		{
			MID->SetVectorParameterValue(FName(TEXT("Color")), SlotColors[Slot]);
			MID->SetScalarParameterValue(FName(TEXT("Roughness")), SlotRoughness[Slot]);
		}
		ProceduralMaterials.Add(MID);
		if (MID)
		{
			VisualMeshComponent->SetMaterial(Slot, MID);
		}
	}
}

bool ALootPickupActor::IsUsingCookedMesh() const
{
	return CookedMeshComponent && CookedMeshComponent->GetStaticMesh() != nullptr;
}

bool ALootPickupActor::TryApplyCookedItemVisual()
{
	if (!CookedMeshComponent)
	{
		return false;
	}

	UStaticMesh* CookedMesh = CornucopiaWeaponAssets::TryLoadCookedStaticMesh(ItemID);
	if (!CookedMesh)
	{
		CookedMeshComponent->SetStaticMesh(nullptr);
		CookedMeshComponent->SetVisibility(false);
		if (VisualMeshComponent)
		{
			VisualMeshComponent->SetVisibility(true);
		}
		return false;
	}

	// Lay the real-scale mesh flat inside the pickup box: bounds centred in XY, resting on the box floor.
	const FBoxSphereBounds Bounds = CookedMesh->GetBounds();
	CookedMeshComponent->SetStaticMesh(CookedMesh);
	CookedMeshComponent->SetRelativeLocationAndRotation(
	    FVector(-Bounds.Origin.X, -Bounds.Origin.Y, -ItemHalfExtentCm.Z - (Bounds.Origin.Z - Bounds.BoxExtent.Z)),
	    FRotator::ZeroRotator);
	CookedMeshComponent->SetVisibility(true);
	if (VisualMeshComponent)
	{
		VisualMeshComponent->SetVisibility(false);
	}
	return true;
}

void ALootPickupActor::BuildProceduralItemVisual(UMaterialInterface* InVisualMaterial)
{
	if (!VisualMeshComponent)
	{
		return;
	}

	// Cooked /Game/Cornucopia/Weapons/SM_* meshes take priority; the procedural silhouette below is the fallback.
	if (TryApplyCookedItemVisual())
	{
		return;
	}

	UE::Geometry::FDynamicMesh3 Mesh;
	Mesh.EnableAttributes();
	Mesh.Attributes()->EnablePrimaryColors();
	Mesh.Attributes()->EnableMaterialID();

	const FLootVisualPalette Palette = GetPaletteForItem(Category, LootTier);
	const FVector4f PrimaryC(Palette.Primary.R, Palette.Primary.G, Palette.Primary.B, 1.0f);
	const FVector4f AccentC(Palette.Accent.R, Palette.Accent.G, Palette.Accent.B, 1.0f);
	const FVector4f TierC(Palette.TierHighlight.R, Palette.TierHighlight.G, Palette.TierHighlight.B, 1.0f);

	const FVector3d Ext(ItemHalfExtentCm.X, ItemHalfExtentCm.Y, ItemHalfExtentCm.Z);

	if (Category == FName(TEXT("Weapon")) && WeaponArchetype == FName(TEXT("Spear")))
	{
		// Long hardwood shaft + gold ferrule collar + broad steel spearhead.
		AppendLootBox(Mesh, FVector3d(-Ext.X * 0.20, 0.0, 0.0), FVector3d(Ext.X * 0.72, Ext.Y * 0.34, Ext.Z * 0.42),
		              AccentC, LootMat_Accent);
		AppendLootBox(Mesh, FVector3d(Ext.X * 0.52, 0.0, 0.0), FVector3d(Ext.X * 0.06, Ext.Y * 0.55, Ext.Z * 0.62),
		              TierC, LootMat_TierHighlight);
		AppendLootBox(Mesh, FVector3d(Ext.X * 0.76, 0.0, 0.0), FVector3d(Ext.X * 0.22, Ext.Y * 0.90, Ext.Z * 0.50),
		              PrimaryC, LootMat_Primary);
	}
	else if (Category == FName(TEXT("Weapon")) && WeaponArchetype == FName(TEXT("RecurveBow")))
	{
		// Sculpted curved limbs + central grip riser + taut bowstring.
		AppendLootBox(Mesh, FVector3d(0.0, -Ext.Y * 0.45, 0.0), FVector3d(Ext.X * 0.24, Ext.Y * 0.28, Ext.Z * 0.70),
		              TierC, LootMat_TierHighlight);
		AppendLootBox(Mesh, FVector3d(-Ext.X * 0.52, -Ext.Y * 0.16, 0.0),
		              FVector3d(Ext.X * 0.40, Ext.Y * 0.18, Ext.Z * 0.52), AccentC, LootMat_Accent);
		AppendLootBox(Mesh, FVector3d(+Ext.X * 0.52, -Ext.Y * 0.16, 0.0),
		              FVector3d(Ext.X * 0.40, Ext.Y * 0.18, Ext.Z * 0.52), AccentC, LootMat_Accent);
		AppendLootBox(Mesh, FVector3d(0.0, +Ext.Y * 0.36, 0.0), FVector3d(Ext.X * 0.88, Ext.Y * 0.08, Ext.Z * 0.22),
		              PrimaryC, LootMat_Primary);
	}
	else if (Category == FName(TEXT("Weapon")) && WeaponArchetype == FName(TEXT("Hatchet")))
	{
		// Hardwood handle + steel axe head / machete blade + tier collar.
		AppendLootBox(Mesh, FVector3d(-Ext.X * 0.24, 0.0, 0.0), FVector3d(Ext.X * 0.70, Ext.Y * 0.26, Ext.Z * 0.48),
		              AccentC, LootMat_Accent);
		AppendLootBox(Mesh, FVector3d(Ext.X * 0.48, Ext.Y * 0.26, 0.0),
		              FVector3d(Ext.X * 0.42, Ext.Y * 0.70, Ext.Z * 0.65), PrimaryC, LootMat_Primary);
		AppendLootBox(Mesh, FVector3d(Ext.X * 0.20, 0.0, 0.0), FVector3d(Ext.X * 0.09, Ext.Y * 0.38, Ext.Z * 0.60),
		              TierC, LootMat_TierHighlight);
	}
	else if (Category == FName(TEXT("Weapon")) && WeaponArchetype == FName(TEXT("CombatKnife")))
	{
		// Grip + gold crossguard + bright steel blade.
		AppendLootBox(Mesh, FVector3d(-Ext.X * 0.50, 0.0, 0.0), FVector3d(Ext.X * 0.40, Ext.Y * 0.35, Ext.Z * 0.55),
		              AccentC, LootMat_Accent);
		AppendLootBox(Mesh, FVector3d(-Ext.X * 0.08, 0.0, 0.0), FVector3d(Ext.X * 0.08, Ext.Y * 0.85, Ext.Z * 0.72),
		              TierC, LootMat_TierHighlight);
		AppendLootBox(Mesh, FVector3d(Ext.X * 0.46, 0.0, 0.0), FVector3d(Ext.X * 0.48, Ext.Y * 0.46, Ext.Z * 0.36),
		              PrimaryC, LootMat_Primary);
	}
	else if (Category == FName(TEXT("Gear")))
	{
		// Expedition tactical backpack: main rucksack + top lid + twin side pouches + gold clasp straps.
		AppendLootBox(Mesh, FVector3d(0.0, 0.0, -Ext.Z * 0.12), FVector3d(Ext.X * 0.78, Ext.Y * 0.76, Ext.Z * 0.84),
		              PrimaryC, LootMat_Primary);
		AppendLootBox(Mesh, FVector3d(0.0, 0.0, +Ext.Z * 0.76), FVector3d(Ext.X * 0.74, Ext.Y * 0.72, Ext.Z * 0.22),
		              AccentC, LootMat_Accent);
		AppendLootBox(Mesh, FVector3d(0.0, -Ext.Y * 0.86, -Ext.Z * 0.18),
		              FVector3d(Ext.X * 0.42, Ext.Y * 0.16, Ext.Z * 0.52), AccentC, LootMat_Accent);
		AppendLootBox(Mesh, FVector3d(0.0, +Ext.Y * 0.86, -Ext.Z * 0.18),
		              FVector3d(Ext.X * 0.42, Ext.Y * 0.16, Ext.Z * 0.52), AccentC, LootMat_Accent);
		AppendLootBox(Mesh, FVector3d(Ext.X * 0.80, 0.0, +Ext.Z * 0.20),
		              FVector3d(Ext.X * 0.12, Ext.Y * 0.48, Ext.Z * 0.24), TierC, LootMat_TierHighlight);
	}
	else if (Category == FName(TEXT("Medical")))
	{
		// Crisp white medical kit case + bold raised crimson red cross on top face + tier trim rim.
		AppendLootBox(Mesh, FVector3d(0.0, 0.0, -Ext.Z * 0.08), FVector3d(Ext.X * 0.94, Ext.Y * 0.94, Ext.Z * 0.82),
		              PrimaryC, LootMat_Primary);
		AppendLootBox(Mesh, FVector3d(0.0, 0.0, +Ext.Z * 0.82), FVector3d(Ext.X * 0.56, Ext.Y * 0.18, Ext.Z * 0.16),
		              AccentC, LootMat_Accent);
		AppendLootBox(Mesh, FVector3d(0.0, 0.0, +Ext.Z * 0.82), FVector3d(Ext.X * 0.18, Ext.Y * 0.56, Ext.Z * 0.16),
		              AccentC, LootMat_Accent);
		AppendLootBox(Mesh, FVector3d(0.0, 0.0, -Ext.Z * 0.82), FVector3d(Ext.X * 0.98, Ext.Y * 0.98, Ext.Z * 0.16),
		              TierC, LootMat_TierHighlight);
	}
	else if (Category == FName(TEXT("Consumable")))
	{
		// High-visibility blue canteen / sealed Capitol ration box with cap & gold/cyan band.
		AppendLootBox(Mesh, FVector3d(0.0, 0.0, -Ext.Z * 0.12), FVector3d(Ext.X * 0.86, Ext.Y * 0.86, Ext.Z * 0.78),
		              PrimaryC, LootMat_Primary);
		AppendLootBox(Mesh, FVector3d(0.0, 0.0, +Ext.Z * 0.76), FVector3d(Ext.X * 0.36, Ext.Y * 0.36, Ext.Z * 0.22),
		              AccentC, LootMat_Accent);
		AppendLootBox(Mesh, FVector3d(0.0, 0.0, +Ext.Z * 0.12), FVector3d(Ext.X * 0.92, Ext.Y * 0.92, Ext.Z * 0.16),
		              TierC, LootMat_TierHighlight);
	}
	else if (Category == FName(TEXT("Ammo")))
	{
		// Bundled arrow quiver / stone pouch with bright red fletching & steel tips.
		AppendLootBox(Mesh, FVector3d(0.0, 0.0, 0.0), FVector3d(Ext.X * 0.66, Ext.Y * 0.68, Ext.Z * 0.78), PrimaryC,
		              LootMat_Primary);
		AppendLootBox(Mesh, FVector3d(-Ext.X * 0.78, 0.0, 0.0), FVector3d(Ext.X * 0.20, Ext.Y * 0.88, Ext.Z * 0.88),
		              AccentC, LootMat_Accent);
		AppendLootBox(Mesh, FVector3d(+Ext.X * 0.78, 0.0, 0.0), FVector3d(Ext.X * 0.18, Ext.Y * 0.58, Ext.Z * 0.58),
		              TierC, LootMat_TierHighlight);
	}
	else
	{
		// Readable supply crate / snare frame / crafting bundle with base + cross-straps + tier lid highlight.
		AppendLootBox(Mesh, FVector3d(0.0, 0.0, -Ext.Z * 0.10), FVector3d(Ext.X * 0.92, Ext.Y * 0.92, Ext.Z * 0.82),
		              PrimaryC, LootMat_Primary);
		AppendLootBox(Mesh, FVector3d(0.0, 0.0, +Ext.Z * 0.78), FVector3d(Ext.X * 0.96, Ext.Y * 0.96, Ext.Z * 0.18),
		              TierC, LootMat_TierHighlight);
		AppendLootBox(Mesh, FVector3d(0.0, 0.0, 0.0), FVector3d(Ext.X * 0.98, Ext.Y * 0.22, Ext.Z * 0.92), AccentC,
		              LootMat_Accent);
	}

	VisualMeshComponent->SetMesh(MoveTemp(Mesh));
	ApplyLootMaterials(InVisualMaterial);
}
