#include "Character/InventoryComponent.h"
#include "AI/TributeTrustSubsystem.h"
#include "Arena/ArenaGeneratorSubsystem.h"
#include "Arena/LootPickupActor.h"
#include "Camera/CameraComponent.h"
#include "Character/BallisticProjectile.h"
#include "Character/TributeCharacter.h"
#include "Core/CornucopiaModule.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GAS/TributeAbilitySystemComponent.h"
#include "GAS/TributeAttributeSet.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"

namespace
{
struct FFallbackFullItemDef
{
	const TCHAR* Id;
	const TCHAR* DisplayName;
	const TCHAR* Category;
	const TCHAR* WeaponArchetype;
	const TCHAR* LootTier;
	float WeightKg;
	float BaseDamage;
	float PoiseDamage;
	float BleedApplyRate;
	float StaminaCost;
	float RangeMeters;
	bool bThrowable;
	bool bRecoverable;
	float RestoreHealth;
	float RestoreHydration;
	float RestoreNutrition;
	float ToxicityDelta;
	int32 MaxStack;
	float SpawnWeight;
};

// Verbatim mirror of all 29 rows in Data/Tables/DT_Items.csv for deterministic headless/fallback safety
const FFallbackFullItemDef GFallbackAllItems[] = {
    {TEXT("WPN_CombatKnife"), TEXT("Combat Knife"), TEXT("Weapon"), TEXT("CombatKnife"), TEXT("Mid"), 0.45f, 22.0f,
     18.0f, 2.5f, 11.0f, 1.7f, true, true, 0.0f, 0.0f, 0.0f, 0.0f, 1, 1.35f},
    {TEXT("WPN_HuntingSpear"), TEXT("Hunting Spear"), TEXT("Weapon"), TEXT("Spear"), TEXT("Center"), 2.10f, 36.0f,
     34.0f, 3.2f, 18.0f, 2.7f, true, true, 0.0f, 0.0f, 0.0f, 0.0f, 1, 1.00f},
    {TEXT("WPN_ImprovisedSpear"), TEXT("Improvised Wooden Spear"), TEXT("Weapon"), TEXT("Spear"), TEXT("Outer"), 1.60f,
     26.0f, 24.0f, 1.8f, 16.0f, 2.5f, true, true, 0.0f, 0.0f, 0.0f, 0.0f, 1, 0.50f},
    {TEXT("WPN_Hatchet"), TEXT("Camp Hatchet"), TEXT("Weapon"), TEXT("Hatchet"), TEXT("Center"), 1.45f, 32.0f, 42.0f,
     2.8f, 17.0f, 1.9f, false, false, 0.0f, 0.0f, 0.0f, 0.0f, 1, 1.10f},
    {TEXT("WPN_Machete"), TEXT("Heavy Machete"), TEXT("Weapon"), TEXT("Hatchet"), TEXT("Center"), 1.70f, 38.0f, 40.0f,
     3.8f, 19.0f, 2.1f, false, false, 0.0f, 0.0f, 0.0f, 0.0f, 1, 0.85f},
    {TEXT("WPN_RecurveBow"), TEXT("Recurve Hunting Bow"), TEXT("Weapon"), TEXT("RecurveBow"), TEXT("Center"), 1.30f,
     44.0f, 22.0f, 2.2f, 9.0f, 75.0f, false, false, 0.0f, 0.0f, 0.0f, 0.0f, 1, 0.75f},
    {TEXT("WPN_ImprovisedSling"), TEXT("Leather Sling"), TEXT("Weapon"), TEXT("ImprovisedSling"), TEXT("Outer"), 0.30f,
     18.0f, 28.0f, 0.0f, 10.0f, 40.0f, false, false, 0.0f, 0.0f, 0.0f, 0.0f, 1, 1.25f},
    {TEXT("AMMO_Arrow"), TEXT("Broadhead Arrow"), TEXT("Ammo"), TEXT("RecurveBow"), TEXT("Mid"), 0.06f, 0.0f, 0.0f,
     0.0f, 0.0f, 0.0f, false, true, 0.0f, 0.0f, 0.0f, 0.0f, 12, 1.40f},
    {TEXT("AMMO_SlingStone"), TEXT("River Sling Stone"), TEXT("Ammo"), TEXT("ImprovisedSling"), TEXT("Outer"), 0.12f,
     0.0f, 0.0f, 0.0f, 0.0f, 0.0f, true, false, 0.0f, 0.0f, 0.0f, 0.0f, 16, 1.60f},
    {TEXT("WPN_ArenaSword"), TEXT("Capitol Arena Sword"), TEXT("Weapon"), TEXT("Hatchet"), TEXT("Center"), 1.20f,
     34.00f, 34.00f, 3.00f, 15.00f, 2.00f, false, false, 0.00f, 0.00f, 0.00f, 0.00f, 1, 0.70f},
    {TEXT("WPN_Sickle"), TEXT("Reaping Sickle"), TEXT("Weapon"), TEXT("CombatKnife"), TEXT("Mid"), 0.80f, 24.00f,
     16.00f, 5.50f, 10.00f, 1.80f, false, false, 0.00f, 0.00f, 0.00f, 0.00f, 1, 0.90f},
    {TEXT("WPN_BattleAxe"), TEXT("Capitol Battle Axe"), TEXT("Weapon"), TEXT("Hatchet"), TEXT("Center"), 3.20f, 46.00f,
     62.00f, 2.40f, 24.00f, 2.20f, false, false, 0.00f, 0.00f, 0.00f, 0.00f, 1, 0.45f},
    {TEXT("WPN_SpikedMace"), TEXT("Spiked War Mace"), TEXT("Weapon"), TEXT("Hatchet"), TEXT("Center"), 3.00f, 40.00f,
     80.00f, 0.60f, 26.00f, 2.00f, false, false, 0.00f, 0.00f, 0.00f, 0.00f, 1, 0.45f},
    {TEXT("WPN_Trident"), TEXT("Trident"), TEXT("Weapon"), TEXT("Spear"), TEXT("Center"), 2.40f, 38.00f, 40.00f, 4.20f,
     19.00f, 2.90f, true, true, 0.00f, 0.00f, 0.00f, 0.00f, 1, 0.50f},
    {TEXT("WPN_Slingshot"), TEXT("Hardwood Slingshot"), TEXT("Weapon"), TEXT("ImprovisedSling"), TEXT("Mid"), 0.35f,
     20.00f, 30.00f, 0.00f, 8.00f, 48.00f, false, false, 0.00f, 0.00f, 0.00f, 0.00f, 1, 1.10f},
    {TEXT("WPN_Blowgun"), TEXT("Bamboo Blowgun"), TEXT("Weapon"), TEXT("Blowgun"), TEXT("Outer"), 0.40f, 88.00f, 10.00f,
     0.00f, 5.00f, 30.00f, false, false, 0.00f, 0.00f, 0.00f, 0.00f, 1, 0.80f},
    {TEXT("AMMO_PoisonDart"), TEXT("Bamboo Poison Dart"), TEXT("Ammo"), TEXT("Blowgun"), TEXT("Mid"), 0.02f, 0.00f,
     0.00f, 0.00f, 0.00f, 0.00f, false, false, 0.00f, 0.00f, 0.00f, 65.00f, 10, 1.00f},
    {TEXT("CONS_WaterPurified"), TEXT("Purified Water Canteen"), TEXT("Consumable"), TEXT("None"), TEXT("Mid"), 0.90f,
     0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, false, 0.0f, 48.0f, 0.0f, -8.0f, 2, 1.10f},
    {TEXT("CONS_WaterUntreated"), TEXT("Untreated River Water"), TEXT("Consumable"), TEXT("None"), TEXT("Outer"), 0.90f,
     0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, false, 0.0f, 36.0f, 0.0f, 35.0f, 2, 0.00f},
    {TEXT("CONS_RationPack"), TEXT("Capitol Dried Rations"), TEXT("Consumable"), TEXT("None"), TEXT("Mid"), 0.55f, 0.0f,
     0.0f, 0.0f, 0.0f, 0.0f, false, false, 5.0f, 0.0f, 50.0f, 0.0f, 3, 1.20f},
    {TEXT("MED_Bandage"), TEXT("Cloth Bandage"), TEXT("Medical"), TEXT("None"), TEXT("Outer"), 0.15f, 0.0f, 0.0f, 0.0f,
     0.0f, 0.0f, false, false, 22.0f, 0.0f, 0.0f, 0.0f, 4, 1.30f},
    {TEXT("MED_AntidoteVial"), TEXT("Sponsor Antidote Vial"), TEXT("Medical"), TEXT("None"), TEXT("Center"), 0.20f,
     0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, false, 15.0f, 10.0f, 0.0f, -100.0f, 2, 0.55f},
    {TEXT("TRAP_Snare"), TEXT("Wire Snare Trap"), TEXT("Trap"), TEXT("None"), TEXT("Outer"), 0.70f, 18.0f, 100.0f, 1.5f,
     12.0f, 1.5f, false, true, 0.0f, 0.0f, 0.0f, 0.0f, 2, 0.80f},
    {TEXT("MAT_ClothScrap"), TEXT("Torn Cloth Scrap"), TEXT("Material"), TEXT("None"), TEXT("Outer"), 0.10f, 0.0f, 0.0f,
     0.0f, 0.0f, 0.0f, false, false, 0.0f, 0.0f, 0.0f, 0.0f, 8, 1.50f},
    {TEXT("MAT_HardwoodBranch"), TEXT("Seasoned Hardwood Branch"), TEXT("Material"), TEXT("None"), TEXT("Outer"), 0.80f,
     0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, false, 0.0f, 0.0f, 0.0f, 0.0f, 6, 1.50f},
    {TEXT("MAT_Cordage"), TEXT("Braided Cordage"), TEXT("Material"), TEXT("None"), TEXT("Outer"), 0.15f, 0.0f, 0.0f,
     0.0f, 0.0f, 0.0f, false, false, 0.0f, 0.0f, 0.0f, 0.0f, 8, 1.40f},
    {TEXT("MAT_MedicinalHerb"), TEXT("Bitterroot Herb"), TEXT("Material"), TEXT("None"), TEXT("Outer"), 0.08f, 0.0f,
     0.0f, 0.0f, 0.0f, 0.0f, false, false, 0.0f, 0.0f, 0.0f, -15.0f, 6, 1.10f},
    {TEXT("MAT_FlintShard"), TEXT("Sharp Flint Shard"), TEXT("Material"), TEXT("None"), TEXT("Outer"), 0.12f, 0.0f,
     0.0f, 0.0f, 0.0f, 0.0f, false, false, 0.0f, 0.0f, 0.0f, 0.0f, 8, 1.30f},
    {TEXT("GEAR_TacticalPack"), TEXT("Expedition Pack (+8 kg cap)"), TEXT("Gear"), TEXT("None"), TEXT("Mid"), 0.80f,
     0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, false, 0.0f, 0.0f, 0.0f, 0.0f, 1, 0.90f},
};

FItemDataRow MakeRowFromFallback(const FFallbackFullItemDef& Def)
{
	FItemDataRow Row;
	Row.DisplayName = Def.DisplayName;
	Row.Category = FName(Def.Category);
	Row.WeaponArchetype = FName(Def.WeaponArchetype);
	Row.LootTier = FName(Def.LootTier);
	Row.WeightKg = Def.WeightKg;
	Row.BaseDamage = Def.BaseDamage;
	Row.PoiseDamage = Def.PoiseDamage;
	Row.BleedApplyRate = Def.BleedApplyRate;
	Row.StaminaCost = Def.StaminaCost;
	Row.RangeMeters = Def.RangeMeters;
	Row.bThrowable = Def.bThrowable;
	Row.bRecoverable = Def.bRecoverable;
	Row.RestoreHealth = Def.RestoreHealth;
	Row.RestoreHydration = Def.RestoreHydration;
	Row.RestoreNutrition = Def.RestoreNutrition;
	Row.ToxicityDelta = Def.ToxicityDelta;
	Row.MaxStack = Def.MaxStack;
	Row.SpawnWeight = Def.SpawnWeight;
	return Row;
}

FName NormalizeItemAlias(FName QueryId)
{
	const FString Lower = QueryId.ToString().TrimStartAndEnd().ToLower();
	if (Lower == TEXT("knife") || Lower == TEXT("combatknife"))
	{
		return FName(TEXT("WPN_CombatKnife"));
	}
	if (Lower == TEXT("spear") || Lower == TEXT("huntingspear"))
	{
		return FName(TEXT("WPN_HuntingSpear"));
	}
	if (Lower == TEXT("impspear") || Lower == TEXT("improvisedspear") || Lower == TEXT("woodenspear"))
	{
		return FName(TEXT("WPN_ImprovisedSpear"));
	}
	if (Lower == TEXT("hatchet") || Lower == TEXT("axe"))
	{
		return FName(TEXT("WPN_Hatchet"));
	}
	if (Lower == TEXT("machete"))
	{
		return FName(TEXT("WPN_Machete"));
	}
	if (Lower == TEXT("bow") || Lower == TEXT("recurvebow"))
	{
		return FName(TEXT("WPN_RecurveBow"));
	}
	if (Lower == TEXT("sling") || Lower == TEXT("improvisedsling"))
	{
		return FName(TEXT("WPN_ImprovisedSling"));
	}
	if (Lower == TEXT("sword") || Lower == TEXT("arenasword") || Lower == TEXT("capitolsword"))
	{
		return FName(TEXT("WPN_ArenaSword"));
	}
	if (Lower == TEXT("sickle"))
	{
		return FName(TEXT("WPN_Sickle"));
	}
	if (Lower == TEXT("battleaxe") || Lower == TEXT("doubleaxe"))
	{
		return FName(TEXT("WPN_BattleAxe"));
	}
	if (Lower == TEXT("mace") || Lower == TEXT("spikedmace") || Lower == TEXT("warmace"))
	{
		return FName(TEXT("WPN_SpikedMace"));
	}
	if (Lower == TEXT("trident"))
	{
		return FName(TEXT("WPN_Trident"));
	}
	if (Lower == TEXT("slingshot"))
	{
		return FName(TEXT("WPN_Slingshot"));
	}
	if (Lower == TEXT("blowgun") || Lower == TEXT("blowpipe"))
	{
		return FName(TEXT("WPN_Blowgun"));
	}
	if (Lower == TEXT("dart") || Lower == TEXT("darts") || Lower == TEXT("poisondart"))
	{
		return FName(TEXT("AMMO_PoisonDart"));
	}
	if (Lower == TEXT("arrow") || Lower == TEXT("arrows"))
	{
		return FName(TEXT("AMMO_Arrow"));
	}
	if (Lower == TEXT("stone") || Lower == TEXT("stones") || Lower == TEXT("slingstone"))
	{
		return FName(TEXT("AMMO_SlingStone"));
	}
	if (Lower == TEXT("water") || Lower == TEXT("canteen") || Lower == TEXT("purifiedwater"))
	{
		return FName(TEXT("CONS_WaterPurified"));
	}
	if (Lower == TEXT("dirtywater") || Lower == TEXT("riverwater") || Lower == TEXT("untreatedwater"))
	{
		return FName(TEXT("CONS_WaterUntreated"));
	}
	if (Lower == TEXT("rations") || Lower == TEXT("ration") || Lower == TEXT("food"))
	{
		return FName(TEXT("CONS_RationPack"));
	}
	if (Lower == TEXT("bandage") || Lower == TEXT("med"))
	{
		return FName(TEXT("MED_Bandage"));
	}
	if (Lower == TEXT("antidote") || Lower == TEXT("vial"))
	{
		return FName(TEXT("MED_AntidoteVial"));
	}
	if (Lower == TEXT("snare") || Lower == TEXT("trap") || Lower == TEXT("wiresnare") ||
	    Lower == TEXT("gear_wiresnare"))
	{
		return FName(TEXT("TRAP_Snare"));
	}
	if (Lower == TEXT("cloth"))
	{
		return FName(TEXT("MAT_ClothScrap"));
	}
	if (Lower == TEXT("branch") || Lower == TEXT("wood"))
	{
		return FName(TEXT("MAT_HardwoodBranch"));
	}
	if (Lower == TEXT("cordage") || Lower == TEXT("rope"))
	{
		return FName(TEXT("MAT_Cordage"));
	}
	if (Lower == TEXT("herb"))
	{
		return FName(TEXT("MAT_MedicinalHerb"));
	}
	if (Lower == TEXT("flint"))
	{
		return FName(TEXT("MAT_FlintShard"));
	}
	if (Lower == TEXT("pack") || Lower == TEXT("backpack"))
	{
		return FName(TEXT("GEAR_TacticalPack"));
	}
	return QueryId;
}

bool TryParseItemsCsv(TMap<FName, FItemDataRow>& OutItems)
{
	const FString CsvPath = FPaths::Combine(FPaths::ProjectDir(), TEXT("Data/Tables/DT_Items.csv"));
	TArray<FString> Lines;
	if (!FFileHelper::LoadFileToStringArray(Lines, *CsvPath) || Lines.Num() < 2)
	{
		return false;
	}

	for (int32 LineIdx = 1; LineIdx < Lines.Num(); ++LineIdx)
	{
		const FString Trimmed = Lines[LineIdx].TrimStartAndEnd();
		if (Trimmed.IsEmpty())
		{
			continue;
		}
		TArray<FString> Cols;
		Trimmed.ParseIntoArray(Cols, TEXT(","), false);
		if (Cols.Num() < 19)
		{
			continue;
		}

		const FName RowId(*Cols[0].TrimStartAndEnd());
		FItemDataRow Row;
		Row.DisplayName = Cols[1].TrimStartAndEnd();
		Row.Category = FName(*Cols[2].TrimStartAndEnd());
		Row.WeaponArchetype = FName(*Cols[3].TrimStartAndEnd());
		Row.LootTier = FName(*Cols[4].TrimStartAndEnd());
		Row.WeightKg = FCString::Atof(*Cols[5]);
		Row.BaseDamage = FCString::Atof(*Cols[6]);
		Row.PoiseDamage = FCString::Atof(*Cols[7]);
		Row.BleedApplyRate = FCString::Atof(*Cols[8]);
		Row.StaminaCost = FCString::Atof(*Cols[9]);
		Row.RangeMeters = FCString::Atof(*Cols[10]);
		Row.bThrowable = Cols[11].TrimStartAndEnd().Equals(TEXT("True"), ESearchCase::IgnoreCase);
		Row.bRecoverable = Cols[12].TrimStartAndEnd().Equals(TEXT("True"), ESearchCase::IgnoreCase);
		Row.RestoreHealth = FCString::Atof(*Cols[13]);
		Row.RestoreHydration = FCString::Atof(*Cols[14]);
		Row.RestoreNutrition = FCString::Atof(*Cols[15]);
		Row.ToxicityDelta = FCString::Atof(*Cols[16]);
		Row.MaxStack = FMath::Max(1, FCString::Atoi(*Cols[17]));
		Row.SpawnWeight = FCString::Atof(*Cols[18]);
		OutItems.Add(RowId, Row);
	}

	return !OutItems.IsEmpty();
}

/**
 * Resolves a safe local floor-snapped drop location near DropOrigin without ever snapping upward onto overhead
 * Cornucopia spires, arches, lintels, or overhanging tree branches.
 * Traces strictly from waist/chest height (DropOrigin.Z + 45 cm) down to (DropOrigin.Z - 350 cm) and verifies
 * the hit lies on a walkable floor/plinth below DropOrigin.
 */
FVector ResolveSafeLocalDropLocation(UWorld* World, const FVector& DropOrigin, const FVector& DesiredXY,
                                     const FVector& HalfExtent, const AActor* IgnoredActor)
{
	FVector2D SafeXY(DesiredXY.X, DesiredXY.Y);
	const FVector2D OriginXY(DropOrigin.X, DropOrigin.Y);
	const float MaxAllowedFloorZ = static_cast<float>(DropOrigin.Z) + 15.0f;
	constexpr float LocalTraceUpCm = 45.0f;
	constexpr float LocalTraceDownCm = 350.0f;
	constexpr float MinFloorNormalZ = 0.65f;

	if (World)
	{
		FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(CornucopiaSafeLocalDropSnap), /*bTraceComplex=*/true);
		if (IgnoredActor)
		{
			TraceParams.AddIgnoredActor(IgnoredActor);
		}

		// Prevent radial scatter or forward drop offset from poking inside an adjacent spire wall or cover block.
		const FVector HorizStart(OriginXY.X, OriginXY.Y, DropOrigin.Z);
		const FVector HorizEnd(SafeXY.X, SafeXY.Y, DropOrigin.Z);
		const FVector HorizDelta = HorizEnd - HorizStart;
		const float HorizDist = static_cast<float>(HorizDelta.Size2D());
		if (HorizDist > 5.0f)
		{
			FHitResult WallHit;
			if (World->LineTraceSingleByChannel(WallHit, HorizStart, HorizEnd, ECC_WorldStatic, TraceParams))
			{
				const float ItemPadCm = FMath::Max(HalfExtent.X, HalfExtent.Y) + 12.0f;
				const float SafeDist =
				    WallHit.bStartPenetrating ? 0.0f : FMath::Max(0.0f, WallHit.Distance - ItemPadCm);
				const FVector2D Dir2D(HorizDelta.X / HorizDist, HorizDelta.Y / HorizDist);
				SafeXY = OriginXY + Dir2D * SafeDist;
			}
		}

		auto TryLocalFloorTrace = [&](const FVector2D& QueryXY, float& OutFloorZ) -> bool
		{
			const float TraceStartOffsets[2] = {LocalTraceUpCm, -10.0f};
			for (float StartOffsetZ : TraceStartOffsets)
			{
				FHitResult FloorHit;
				const FVector Start(QueryXY.X, QueryXY.Y, DropOrigin.Z + StartOffsetZ);
				const FVector End(QueryXY.X, QueryXY.Y, DropOrigin.Z - LocalTraceDownCm);
				if (World->LineTraceSingleByChannel(FloorHit, Start, End, ECC_WorldStatic, TraceParams) &&
				    !FloorHit.bStartPenetrating && FloorHit.ImpactPoint.Z <= MaxAllowedFloorZ &&
				    FloorHit.ImpactNormal.Z >= MinFloorNormalZ)
				{
					OutFloorZ = static_cast<float>(FloorHit.ImpactPoint.Z);
					return true;
				}
			}
			return false;
		};

		float GroundZ = 0.0f;
		if (TryLocalFloorTrace(SafeXY, GroundZ))
		{
			return FVector(SafeXY.X, SafeXY.Y, GroundZ + HalfExtent.Z);
		}
		if (FVector2D::DistSquared(SafeXY, OriginXY) > 1.0 && TryLocalFloorTrace(OriginXY, GroundZ))
		{
			return FVector(OriginXY.X, OriginXY.Y, GroundZ + HalfExtent.Z);
		}

		// No blocking local floor hit (e.g., empty headless test world): fall back to terrain sample only if local.
		float FallbackGroundZ = static_cast<float>(DropOrigin.Z) - ATributeCharacter::DefaultCapsuleHalfHeightCm;
		if (const UArenaGeneratorSubsystem* ArenaGen = World->GetSubsystem<UArenaGeneratorSubsystem>())
		{
			if (!ArenaGen->GetTerrainChunks().IsEmpty())
			{
				const float TerrainZ =
				    ArenaGen->SampleHeightAtWorldXY(static_cast<float>(SafeXY.X), static_cast<float>(SafeXY.Y));
				if (TerrainZ <= MaxAllowedFloorZ && TerrainZ >= static_cast<float>(DropOrigin.Z) - LocalTraceDownCm)
				{
					FallbackGroundZ = TerrainZ;
				}
			}
		}
		FallbackGroundZ = FMath::Min(FallbackGroundZ, MaxAllowedFloorZ);
		return FVector(SafeXY.X, SafeXY.Y, FallbackGroundZ + HalfExtent.Z);
	}

	const float FallbackZ = static_cast<float>(DropOrigin.Z) - ATributeCharacter::DefaultCapsuleHalfHeightCm;
	return FVector(SafeXY.X, SafeXY.Y, FallbackZ + HalfExtent.Z);
}
} // namespace

UInventoryComponent::UInventoryComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	QuickSlots.Init(NAME_None, NumQuickSlots);
}

void UInventoryComponent::BeginPlay()
{
	Super::BeginPlay();
	const int32 DesiredSlots = GetActiveQuickSlotCapacity();
	if (QuickSlots.Num() != DesiredSlots)
	{
		QuickSlots.Init(NAME_None, DesiredSlots);
	}
	RecalculateAndSyncEncumbrance();
}

void UInventoryComponent::LoadAllItemRows(TMap<FName, FItemDataRow>& OutItems)
{
	OutItems.Reset();

	// 1. Authoritative UDataTable asset (/Game/Cornucopia/Data/DT_Items)
	static const FSoftObjectPath ItemsTablePath(TEXT("/Game/Cornucopia/Data/DT_Items.DT_Items"));
	if (FPackageName::DoesPackageExist(ItemsTablePath.GetLongPackageName()))
	{
		if (const UDataTable* ItemsTable = Cast<UDataTable>(ItemsTablePath.TryLoad()))
		{
			for (const FName& RowName : ItemsTable->GetRowNames())
			{
				if (const FItemDataRow* Row = ItemsTable->FindRow<FItemDataRow>(RowName, TEXT("LoadAllItemRows")))
				{
					OutItems.Add(RowName, *Row);
				}
			}
			if (!OutItems.IsEmpty())
			{
				return;
			}
		}
	}

	// 2. Raw CSV fallback (Data/Tables/DT_Items.csv)
	if (TryParseItemsCsv(OutItems))
	{
		return;
	}

	// 3. Deterministic verbatim C++ fallback
	for (const FFallbackFullItemDef& Def : GFallbackAllItems)
	{
		OutItems.Add(FName(Def.Id), MakeRowFromFallback(Def));
	}
}

bool UInventoryComponent::ResolveItemRow(FName QueryItemId, FName& OutCanonicalId, FItemDataRow& OutRow)
{
	OutCanonicalId = NAME_None;
	OutRow = FItemDataRow{};

	if (QueryItemId.IsNone())
	{
		return false;
	}

	const FName NormalizedId = NormalizeItemAlias(QueryItemId);

	TMap<FName, FItemDataRow> AllItems;
	LoadAllItemRows(AllItems);

	if (const FItemDataRow* Exact = AllItems.Find(NormalizedId))
	{
		OutCanonicalId = NormalizedId;
		OutRow = *Exact;
		return true;
	}

	const FString TargetLower = NormalizedId.ToString().ToLower();
	for (const TPair<FName, FItemDataRow>& Pair : AllItems)
	{
		if (Pair.Key.ToString().ToLower() == TargetLower)
		{
			OutCanonicalId = Pair.Key;
			OutRow = Pair.Value;
			return true;
		}
	}

	return false;
}

bool UInventoryComponent::IsQuickSlotEligibleCategory(FName Category)
{
	return Category == FName(TEXT("Weapon")) || Category == FName(TEXT("Consumable")) ||
	       Category == FName(TEXT("Medical")) || Category == FName(TEXT("Trap"));
}

bool UInventoryComponent::IsConsumableItem(FName ItemId, const FItemDataRow& Row)
{
	return Row.Category == FName(TEXT("Consumable")) || Row.Category == FName(TEXT("Medical")) ||
	       ItemId == FName(TEXT("MAT_MedicinalHerb"));
}

ATributeCharacter* UInventoryComponent::GetOwnerTribute() const
{
	return Cast<ATributeCharacter>(GetOwner());
}

FInventoryItemSlot* UInventoryComponent::FindSlotMutable(FName CanonicalId)
{
	for (FInventoryItemSlot& Slot : Items)
	{
		if (Slot.ItemId == CanonicalId)
		{
			return &Slot;
		}
	}
	return nullptr;
}

const FInventoryItemSlot* UInventoryComponent::FindSlotConst(FName CanonicalId) const
{
	for (const FInventoryItemSlot& Slot : Items)
	{
		if (Slot.ItemId == CanonicalId)
		{
			return &Slot;
		}
	}
	return nullptr;
}

int32 UInventoryComponent::GetItemCount(FName ItemId) const
{
	if (ItemId.IsNone())
	{
		return 0;
	}
	if (const FInventoryItemSlot* Slot = FindSlotConst(ItemId))
	{
		return Slot->Quantity;
	}
	const FName Normalized = NormalizeItemAlias(ItemId);
	if (Normalized != ItemId)
	{
		if (const FInventoryItemSlot* Slot = FindSlotConst(Normalized))
		{
			return Slot->Quantity;
		}
	}
	return 0;
}

bool UInventoryComponent::AddItemSimple(FName ItemId, int32 Quantity, bool bAutoEquipIfUnarmed)
{
	int32 Added = 0;
	return AddItem(ItemId, Quantity, Added, /*bAutoAssignQuickSlot=*/true, bAutoEquipIfUnarmed,
	               /*bIgnoreWeightLimit=*/false);
}

bool UInventoryComponent::AddItem(FName ItemId, int32 Quantity, int32& OutAddedQuantity, bool bAutoAssignQuickSlot,
                                  bool bAutoEquipIfUnarmed, bool bIgnoreWeightLimit)
{
	OutAddedQuantity = 0;
	if (ItemId.IsNone() || Quantity <= 0)
	{
		return false;
	}

	FName CanonicalId;
	FItemDataRow ItemRow;
	if (!ResolveItemRow(ItemId, CanonicalId, ItemRow))
	{
		return false;
	}

	const int32 MaxStack = FMath::Max(1, ItemRow.MaxStack);
	FInventoryItemSlot* Existing = FindSlotMutable(CanonicalId);
	const int32 CurrentQty = Existing ? Existing->Quantity : 0;
	const int32 RoomByStack = FMath::Max(0, MaxStack - CurrentQty);
	if (RoomByStack <= 0)
	{
		if (ATributeCharacter* Tribute = GetOwnerTribute())
		{
			Tribute->SetLastCombatEventSummary(FString::Printf(TEXT("MAX STACK: Already carrying %s (max %d)"),
			                                                   *ItemRow.DisplayName, FMath::Max(1, ItemRow.MaxStack)));
		}
		return false;
	}

	int32 AllowedQty = FMath::Min(Quantity, RoomByStack);

	// Respect carry cap: if already overloaded (>= MaxWeightKg) block extra heavy weight unless it's a capacity pack
	const bool bIsCapacityGear = (CanonicalId == FName(TEXT("GEAR_TacticalPack")));
	if (!bIgnoreWeightLimit && !bIsCapacityGear && ItemRow.WeightKg > KINDA_SMALL_NUMBER)
	{
		const float HardCeilingKg = MaxWeightKg + PickupOverflowAllowanceKg;
		const float RemainingKg = HardCeilingKg - CurrentWeightKg;
		if (CurrentWeightKg >= MaxWeightKg || RemainingKg < ItemRow.WeightKg)
		{
			if (ATributeCharacter* Tribute = GetOwnerTribute())
			{
				Tribute->SetLastCombatEventSummary(
				    FString::Printf(TEXT("OVERENCUMBERED: Cannot carry %s (%.1f/%.1f kg)"), *ItemRow.DisplayName,
				                    CurrentWeightKg, MaxWeightKg));
			}
			return false;
		}
		const int32 MaxByWeight = FMath::FloorToInt(RemainingKg / ItemRow.WeightKg);
		AllowedQty = FMath::Clamp(AllowedQty, 0, MaxByWeight);
		if (AllowedQty <= 0)
		{
			return false;
		}
	}

	if (Existing)
	{
		Existing->Quantity += AllowedQty;
		Existing->ItemRow = ItemRow;
	}
	else
	{
		FInventoryItemSlot NewSlot;
		NewSlot.ItemId = CanonicalId;
		NewSlot.Quantity = AllowedQty;
		NewSlot.ItemRow = ItemRow;
		Items.Add(NewSlot);
	}

	OutAddedQuantity = AllowedQty;

	if (bAutoAssignQuickSlot && IsQuickSlotEligibleCategory(ItemRow.Category))
	{
		AssignItemToQuickSlot(CanonicalId, INDEX_NONE);
	}

	RecalculateAndSyncEncumbrance();

	if (bAutoEquipIfUnarmed && ItemRow.Category == FName(TEXT("Weapon")))
	{
		if (ATributeCharacter* Tribute = GetOwnerTribute())
		{
			if (Tribute->GetEquippedWeaponArchetype() == ECornucopiaWeaponArchetype::Unarmed)
			{
				Tribute->EquipWeaponById(CanonicalId, /*bGrantStarterAmmo=*/false);
			}
		}
	}

	OnInventoryChanged.Broadcast();
	return true;
}

bool UInventoryComponent::RemoveItem(FName ItemId, int32 Quantity)
{
	if (ItemId.IsNone() || Quantity <= 0)
	{
		return false;
	}

	const FName CanonicalId = NormalizeItemAlias(ItemId);
	for (int32 i = 0; i < Items.Num(); ++i)
	{
		if (Items[i].ItemId == CanonicalId || Items[i].ItemId == ItemId)
		{
			if (Items[i].Quantity < Quantity)
			{
				return false;
			}
			const FName RemovedId = Items[i].ItemId;
			Items[i].Quantity -= Quantity;
			if (Items[i].Quantity <= 0)
			{
				Items.RemoveAt(i);
				// If we removed the last instance of the currently equipped weapon, holster back to Unarmed
				if (ATributeCharacter* Tribute = GetOwnerTribute())
				{
					if (Tribute->GetEquippedWeaponId() == RemovedId)
					{
						Tribute->UnequipWeapon();
					}
				}
			}

			CleanupEmptyQuickSlots();
			RecalculateAndSyncEncumbrance();
			OnInventoryChanged.Broadcast();
			return true;
		}
	}

	return false;
}

bool UInventoryComponent::PickupWorldLoot(ALootPickupActor* LootActor)
{
	if (!IsValid(LootActor) || LootActor->IsConsumed())
	{
		return false;
	}

	const FName LootId = LootActor->GetItemID();
	const int32 LootQty = FMath::Max(1, LootActor->GetQuantity());
	int32 AddedQty = 0;
	if (!AddItem(LootId, LootQty, AddedQty, /*bAutoAssignQuickSlot=*/true, /*bAutoEquipIfUnarmed=*/true,
	             /*bIgnoreWeightLimit=*/false) ||
	    AddedQty <= 0)
	{
		return false;
	}

	if (!LootActor->ConsumePickup(GetOwner()))
	{
		// Roll back if another actor raced consumption on the same frame
		RemoveItem(LootId, AddedQty);
		return false;
	}

	if (ATributeCharacter* Tribute = GetOwnerTribute())
	{
		if (LootId == FName(TEXT("GEAR_TacticalPack")))
		{
			Tribute->SetLastCombatEventSummary(
			    FString::Printf(TEXT("PICKED UP EXPEDITION PACK (+8 KG / +4 HOTBAR SLOTS [1-9]) (%.1f/%.1f kg)"),
			                    CurrentWeightKg, MaxWeightKg));
		}
		else
		{
			Tribute->SetLastCombatEventSummary(FString::Printf(TEXT("PICKED UP %s x%d (%.1f/%.1f kg)"),
			                                                   *LootActor->GetDisplayName(), AddedQty, CurrentWeightKg,
			                                                   MaxWeightKg));
		}

		// [M3.03] Picking up loot dropped by another living tribute grants organic loot-trade trust
		const int32 DropperId = LootActor->GetDroppedByTributeId();
		if (DropperId >= 0 && DropperId != Tribute->GetTributeId())
		{
			if (UWorld* World = GetWorld())
			{
				if (UTributeTrustSubsystem* TrustSub = World->GetSubsystem<UTributeTrustSubsystem>())
				{
					TrustSub->RecordLootDropOrTrade(DropperId, Tribute->GetTributeId());
				}
			}
		}
	}

	UE_LOG(LogCornucopia, Log, TEXT("UInventoryComponent[%s] picked up %s x%d | Weight=%.2f/%.1f kg"),
	       *GetNameSafe(GetOwner()), *LootId.ToString(), AddedQty, CurrentWeightKg, MaxWeightKg);
	return true;
}

bool UInventoryComponent::DropItem(FName ItemId, int32 Quantity)
{
	if (ItemId.IsNone() || Quantity <= 0)
	{
		return false;
	}

	FName CanonicalId;
	FItemDataRow Row;
	if (!ResolveItemRow(ItemId, CanonicalId, Row))
	{
		return false;
	}

	const int32 Available = GetItemCount(CanonicalId);
	if (Available <= 0)
	{
		return false;
	}
	const int32 DropQty = FMath::Clamp(Quantity, 1, Available);

	if (!RemoveItem(CanonicalId, DropQty))
	{
		return false;
	}

	SpawnDroppedLootActor(CanonicalId, Row, DropQty);

	if (ATributeCharacter* Tribute = GetOwnerTribute())
	{
		Tribute->SetLastCombatEventSummary(FString::Printf(TEXT("DROPPED %s x%d (%.1f/%.1f kg)"), *Row.DisplayName,
		                                                   DropQty, CurrentWeightKg, MaxWeightKg));
	}
	return true;
}

bool UInventoryComponent::DropActiveItem()
{
	if (const ATributeCharacter* Tribute = GetOwnerTribute())
	{
		const FName EquippedWpn = Tribute->GetEquippedWeaponId();
		if (!EquippedWpn.IsNone() && HasItem(EquippedWpn, 1))
		{
			return DropItem(EquippedWpn, 1);
		}
	}

	if (QuickSlots.IsValidIndex(ActiveQuickSlotIndex) && !QuickSlots[ActiveQuickSlotIndex].IsNone())
	{
		return DropItem(QuickSlots[ActiveQuickSlotIndex], 1);
	}

	for (const FName& SlotId : QuickSlots)
	{
		if (!SlotId.IsNone() && HasItem(SlotId, 1))
		{
			return DropItem(SlotId, 1);
		}
	}

	if (!Items.IsEmpty())
	{
		return DropItem(Items[0].ItemId, 1);
	}

	return false;
}

bool UInventoryComponent::SpawnDroppedLootActor(FName CanonicalId, const FItemDataRow& Row, int32 Quantity) const
{
	UWorld* World = GetWorld();
	const AActor* OwnerActor = GetOwner();
	if (!World || !OwnerActor)
	{
		return false;
	}

	const FVector OwnerOrigin = OwnerActor->GetActorLocation();
	const FVector Forward = OwnerActor->GetActorForwardVector().GetSafeNormal2D();
	const FVector RawXY = OwnerOrigin + Forward * 95.0f;
	const FVector HalfExtent = ALootPickupActor::ComputeHalfExtentForItem(Row);
	const FVector SafeDropLocation = ResolveSafeLocalDropLocation(World, OwnerOrigin, RawXY, HalfExtent, OwnerActor);

	const FTransform SpawnXform(FRotator(0.0f, OwnerActor->GetActorRotation().Yaw, 0.0f), SafeDropLocation);
	ALootPickupActor* Dropped = World->SpawnActorDeferred<ALootPickupActor>(
	    ALootPickupActor::StaticClass(), SpawnXform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Dropped)
	{
		return false;
	}

	Dropped->FinishSpawning(SpawnXform);
	Dropped->InitializeFromItemRow(CanonicalId, Row, Quantity, INDEX_NONE, HalfExtent, 0.0f, nullptr);
	if (const ATributeCharacter* OwnerTribute = GetOwnerTribute())
	{
		Dropped->SetDroppedByTributeId(OwnerTribute->GetTributeId());
	}
	return true;
}

bool UInventoryComponent::ExtractAftermathLootDrops(int32 MaxDroppedActors, TArray<FInventoryItemSlot>& OutDrops)
{
	OutDrops.Reset();
	if (bAftermathLootDropped || MaxDroppedActors <= 0)
	{
		return false;
	}

	// Build prioritized list of items to drop (Equipped Weapon > Other Weapons > Matching Ammo > Medical > Consumable >
	// Ammo > Gear > Mats)
	TArray<FInventoryItemSlot> DropCandidates = Items;
	FName EquippedWeaponId = NAME_None;
	FName MatchingAmmoId = NAME_None;

	if (const ATributeCharacter* OwnerTribute = GetOwnerTribute())
	{
		EquippedWeaponId = OwnerTribute->GetEquippedWeaponId();
		MatchingAmmoId = OwnerTribute->GetRequiredAmmoId();

		auto EnsureCandidatePresent = [&](FName QueryId, int32 MinQty)
		{
			if (QueryId.IsNone() || MinQty <= 0)
			{
				return;
			}
			for (const FInventoryItemSlot& Existing : DropCandidates)
			{
				if (Existing.ItemId == QueryId && Existing.Quantity > 0)
				{
					return;
				}
			}
			FName CanonicalId;
			FItemDataRow Row;
			if (ResolveItemRow(QueryId, CanonicalId, Row))
			{
				FInventoryItemSlot Added;
				Added.ItemId = CanonicalId;
				Added.Quantity = MinQty;
				Added.ItemRow = Row;
				DropCandidates.Add(Added);
			}
		};

		// Always guarantee the enemy's equipped weapon (e.g., Recurve Bow) and its carried ammo drop on death
		EnsureCandidatePresent(EquippedWeaponId, 1);
		if (!MatchingAmmoId.IsNone())
		{
			const int32 CarriedAmmo = OwnerTribute->GetAmmoCount(MatchingAmmoId);
			EnsureCandidatePresent(MatchingAmmoId, FMath::Max(CarriedAmmo, 4));
		}
	}

	auto ItemPriority = [&](const FInventoryItemSlot& Slot) -> int32
	{
		if (!EquippedWeaponId.IsNone() && Slot.ItemId == EquippedWeaponId)
		{
			return -2;
		}
		if (!MatchingAmmoId.IsNone() && Slot.ItemId == MatchingAmmoId)
		{
			return -1;
		}
		const FName Cat = Slot.ItemRow.Category;
		if (Cat == FName(TEXT("Weapon")))
		{
			return 0;
		}
		if (Cat == FName(TEXT("Medical")))
		{
			return 1;
		}
		if (Cat == FName(TEXT("Consumable")))
		{
			return 2;
		}
		if (Cat == FName(TEXT("Ammo")))
		{
			return 3;
		}
		if (Cat == FName(TEXT("Gear")))
		{
			return 4;
		}
		return 5;
	};

	DropCandidates.Sort(
	    [&ItemPriority](const FInventoryItemSlot& A, const FInventoryItemSlot& B)
	    {
		    const int32 PA = ItemPriority(A);
		    const int32 PB = ItemPriority(B);
		    if (PA != PB)
		    {
			    return PA < PB;
		    }
		    if (!FMath::IsNearlyEqual(A.ItemRow.BaseDamage, B.ItemRow.BaseDamage))
		    {
			    return A.ItemRow.BaseDamage > B.ItemRow.BaseDamage;
		    }
		    return A.ItemId.LexicalLess(B.ItemId);
	    });

	// Guarantee at least 1 lootable survival aftermath item even if the eliminated tribute had an empty pack
	if (DropCandidates.IsEmpty())
	{
		FName FallbackId;
		FItemDataRow FallbackRow;
		if (ResolveItemRow(FName(TEXT("CONS_RationPack")), FallbackId, FallbackRow))
		{
			FInventoryItemSlot FallbackSlot;
			FallbackSlot.ItemId = FallbackId;
			FallbackSlot.Quantity = 1;
			FallbackSlot.ItemRow = FallbackRow;
			DropCandidates.Add(FallbackSlot);
		}
	}

	const int32 NumToDrop = FMath::Min(MaxDroppedActors, DropCandidates.Num());
	OutDrops.Reserve(NumToDrop);
	for (int32 i = 0; i < NumToDrop; ++i)
	{
		OutDrops.Add(DropCandidates[i]);
	}

	Items.Reset();
	for (FName& QSlot : QuickSlots)
	{
		QSlot = NAME_None;
	}
	ActiveQuickSlotIndex = INDEX_NONE;
	bAftermathLootDropped = true;
	LastAftermathDroppedCount = NumToDrop;
	RecalculateAndSyncEncumbrance();
	OnInventoryChanged.Broadcast();

	return !OutDrops.IsEmpty();
}

ALootPickupActor* UInventoryComponent::SpawnSingleAftermathLootDrop(UWorld* World, const FVector& DeathLocation,
                                                                    const FInventoryItemSlot& Slot, int32 DropIndex,
                                                                    int32 TotalDrops, const AActor* IgnoredActor)
{
	if (!World || Slot.ItemId.IsNone())
	{
		return nullptr;
	}

	const int32 SafeTotal = FMath::Max(1, TotalDrops);
	const float AngleRad = (static_cast<float>(DropIndex) / static_cast<float>(SafeTotal)) * UE_TWO_PI;
	const float ScatterRadiusCm = (SafeTotal == 1) ? 45.0f : 72.0f;
	const FVector DropXY(DeathLocation.X + FMath::Cos(AngleRad) * ScatterRadiusCm,
	                     DeathLocation.Y + FMath::Sin(AngleRad) * ScatterRadiusCm, DeathLocation.Z);

	const FVector HalfExtent = ALootPickupActor::ComputeHalfExtentForItem(Slot.ItemRow);
	const FVector SafeDropLocation =
	    ResolveSafeLocalDropLocation(World, DeathLocation, DropXY, HalfExtent, IgnoredActor);

	const FTransform SpawnXform(FRotator(0.0f, FMath::RadiansToDegrees(AngleRad), 0.0f), SafeDropLocation);
	ALootPickupActor* Dropped = World->SpawnActorDeferred<ALootPickupActor>(
	    ALootPickupActor::StaticClass(), SpawnXform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Dropped)
	{
		Dropped->FinishSpawning(SpawnXform);
		Dropped->InitializeFromItemRow(Slot.ItemId, Slot.ItemRow, FMath::Max(1, Slot.Quantity), INDEX_NONE, HalfExtent,
		                               0.0f, nullptr);
	}
	return Dropped;
}

int32 UInventoryComponent::SpawnAftermathLootPack(const FVector& DeathLocation, int32 MaxDroppedActors)
{
	if (bAftermathLootDropped)
	{
		return LastAftermathDroppedCount;
	}

	UWorld* World = GetWorld();
	if (!World || MaxDroppedActors <= 0)
	{
		return 0;
	}

	TArray<FInventoryItemSlot> Drops;
	if (!ExtractAftermathLootDrops(MaxDroppedActors, Drops))
	{
		return 0;
	}

	const AActor* OwnerActor = GetOwner();
	int32 SpawnedCount = 0;
	for (int32 i = 0; i < Drops.Num(); ++i)
	{
		if (SpawnSingleAftermathLootDrop(World, DeathLocation, Drops[i], i, Drops.Num(), OwnerActor))
		{
			++SpawnedCount;
		}
	}

	LastAftermathDroppedCount = SpawnedCount;
	return SpawnedCount;
}

FFocusedInteractTarget UInventoryComponent::FindBestInteractTarget(float SearchRadiusCm) const
{
	FFocusedInteractTarget Best;
	const UWorld* World = GetWorld();
	const ATributeCharacter* Tribute = GetOwnerTribute();
	if (!World || !Tribute || Tribute->IsDead())
	{
		return Best;
	}

	const FVector MyLoc = Tribute->GetActorLocation();
	FVector LookOrigin = MyLoc + FVector(0.0f, 0.0f, 55.0f);
	FVector LookDir = Tribute->GetActorForwardVector();
	if (const UCameraComponent* Cam = Tribute->GetFollowCamera())
	{
		LookOrigin = Cam->GetComponentLocation();
		LookDir = Cam->GetForwardVector();
	}

	const float MaxDistSq = SearchRadiusCm * SearchRadiusCm;
	float BestScore = TNumericLimits<float>::Max();

	// 1. Check recoverable stuck projectiles (arrows/spears/knives)
	for (TActorIterator<ACornucopiaProjectile> It(World); It; ++It)
	{
		ACornucopiaProjectile* Proj = *It;
		if (!IsValid(Proj) || !Proj->IsRecoverable())
		{
			continue;
		}
		const FVector TargetLoc = Proj->GetActorLocation();
		const float DistSq = static_cast<float>(FVector::DistSquared(MyLoc, TargetLoc));
		if (DistSq > MaxDistSq)
		{
			continue;
		}
		const float Dist = FMath::Sqrt(DistSq);
		const float LookDot =
		    static_cast<float>(FVector::DotProduct(LookDir, (TargetLoc - LookOrigin).GetSafeNormal()));
		// Favor items close to player and near camera center
		const float Score = Dist - FMath::Clamp(LookDot, -1.0f, 1.0f) * 90.0f - 25.0f;
		if (Score < BestScore)
		{
			BestScore = Score;
			Best = FFocusedInteractTarget{};
			Best.bValid = true;
			Best.bIsProjectileRecovery = true;
			Best.ProjectileActor = Proj;
			Best.ItemId = Proj->GetSourceItemId();
			FName Canonical;
			FItemDataRow Row;
			if (ResolveItemRow(Best.ItemId, Canonical, Row))
			{
				Best.DisplayName = Row.DisplayName;
				Best.TotalWeightKg = Row.WeightKg;
			}
			else
			{
				Best.DisplayName = Best.ItemId.ToString();
				Best.TotalWeightKg = 0.06f;
			}
			Best.Quantity = 1;
			Best.DistanceCm = Dist;
		}
	}

	// 2. Check world ALootPickupActors
	for (TActorIterator<ALootPickupActor> It(World); It; ++It)
	{
		ALootPickupActor* Loot = *It;
		if (!IsValid(Loot) || Loot->IsConsumed())
		{
			continue;
		}
		const FVector TargetLoc = Loot->GetActorLocation();
		const float DistSq = static_cast<float>(FVector::DistSquared(MyLoc, TargetLoc));
		if (DistSq > MaxDistSq)
		{
			continue;
		}
		const float Dist = FMath::Sqrt(DistSq);
		const float LookDot =
		    static_cast<float>(FVector::DotProduct(LookDir, (TargetLoc - LookOrigin).GetSafeNormal()));
		const float Score = Dist - FMath::Clamp(LookDot, -1.0f, 1.0f) * 110.0f;
		if (Score < BestScore)
		{
			BestScore = Score;
			Best = FFocusedInteractTarget{};
			Best.bValid = true;
			Best.bIsProjectileRecovery = false;
			Best.LootActor = Loot;
			Best.ItemId = Loot->GetItemID();
			Best.DisplayName = Loot->GetDisplayName().IsEmpty() ? Best.ItemId.ToString() : Loot->GetDisplayName();
			Best.Quantity = FMath::Max(1, Loot->GetQuantity());
			Best.TotalWeightKg = Loot->GetTotalWeightKg();
			Best.DistanceCm = Dist;
		}
	}

	return Best;
}

bool UInventoryComponent::AssignItemToQuickSlot(FName ItemId, int32 PreferredSlotIndex)
{
	if (ItemId.IsNone() || !HasItem(ItemId, 1))
	{
		return false;
	}

	const int32 DesiredSlots = GetActiveQuickSlotCapacity();
	while (QuickSlots.Num() < DesiredSlots)
	{
		QuickSlots.Add(NAME_None);
	}
	if (QuickSlots.Num() > DesiredSlots)
	{
		QuickSlots.SetNum(DesiredSlots);
	}

	const FName CanonicalId = NormalizeItemAlias(ItemId);

	// Already bound to a quick-slot?
	const int32 ExistingIdx = QuickSlots.IndexOfByKey(CanonicalId);
	if (ExistingIdx != INDEX_NONE)
	{
		if (PreferredSlotIndex == INDEX_NONE || PreferredSlotIndex == ExistingIdx)
		{
			return true;
		}
		if (QuickSlots.IsValidIndex(PreferredSlotIndex))
		{
			QuickSlots.Swap(ExistingIdx, PreferredSlotIndex);
			OnInventoryChanged.Broadcast();
			return true;
		}
		return true;
	}

	if (QuickSlots.IsValidIndex(PreferredSlotIndex))
	{
		QuickSlots[PreferredSlotIndex] = CanonicalId;
		OnInventoryChanged.Broadcast();
		return true;
	}

	// Smart slot preference: Weapons prefer slots 0-2 (keys 1-3); Consumables/Medical/Traps prefer slots 3-4 (keys 4-5)
	FName ResolvedId;
	FItemDataRow Row;
	const bool bIsWeapon = ResolveItemRow(CanonicalId, ResolvedId, Row) && Row.Category == FName(TEXT("Weapon"));

	const int32 StartPref = bIsWeapon ? 0 : 3;
	for (int32 Offset = 0; Offset < QuickSlots.Num(); ++Offset)
	{
		const int32 Idx = (StartPref + Offset) % QuickSlots.Num();
		if (QuickSlots[Idx].IsNone())
		{
			QuickSlots[Idx] = CanonicalId;
			SortQuickSlotsByPriority();
			return true;
		}
	}

	// All 5 quick-slots occupied: replace the last non-active slot if it's a weapon swap
	for (int32 Idx = QuickSlots.Num() - 1; Idx >= 0; --Idx)
	{
		if (Idx != ActiveQuickSlotIndex)
		{
			QuickSlots[Idx] = CanonicalId;
			return true;
		}
	}

	return false;
}

bool UInventoryComponent::ActivateQuickSlot(int32 SlotIndex)
{
	ATributeCharacter* Tribute = GetOwnerTribute();
	if (!Tribute || Tribute->IsDead() || Tribute->IsPodiumLocked() || !QuickSlots.IsValidIndex(SlotIndex))
	{
		return false;
	}

	const FName SlotItemId = QuickSlots[SlotIndex];
	if (SlotItemId.IsNone() || !HasItem(SlotItemId, 1))
	{
		return false;
	}

	FName CanonicalId;
	FItemDataRow Row;
	if (!ResolveItemRow(SlotItemId, CanonicalId, Row))
	{
		return false;
	}

	ActiveQuickSlotIndex = SlotIndex;

	if (Row.Category == FName(TEXT("Weapon")))
	{
		return Tribute->EquipWeaponById(CanonicalId, /*bGrantStarterAmmo=*/false);
	}

	if (IsConsumableItem(CanonicalId, Row))
	{
		return Tribute->RequestConsumeItem(CanonicalId);
	}

	if (Row.Category == FName(TEXT("Trap")))
	{
		return Tribute->DeployWireSnareTrap(CanonicalId) != nullptr;
	}

	return false;
}

bool UInventoryComponent::CycleOwnedWeapons(int32 Delta)
{
	ATributeCharacter* Tribute = GetOwnerTribute();
	if (!Tribute)
	{
		return false;
	}

	TArray<FName> OwnedWeapons;
	for (const FInventoryItemSlot& Slot : Items)
	{
		if (Slot.Quantity > 0 && Slot.ItemRow.Category == FName(TEXT("Weapon")))
		{
			OwnedWeapons.Add(Slot.ItemId);
		}
	}

	if (OwnedWeapons.IsEmpty())
	{
		return false;
	}

	const FName CurrentWpn = Tribute->GetEquippedWeaponId();
	int32 CurrentIdx = OwnedWeapons.IndexOfByKey(CurrentWpn);
	if (CurrentIdx == INDEX_NONE)
	{
		CurrentIdx = 0;
	}
	else
	{
		CurrentIdx = (CurrentIdx + Delta) % OwnedWeapons.Num();
		if (CurrentIdx < 0)
		{
			CurrentIdx += OwnedWeapons.Num();
		}
	}

	return Tribute->EquipWeaponById(OwnedWeapons[CurrentIdx], /*bGrantStarterAmmo=*/false);
}

void UInventoryComponent::SyncActiveQuickSlotFromEquippedWeapon(FName WeaponId)
{
	if (WeaponId.IsNone())
	{
		ActiveQuickSlotIndex = INDEX_NONE;
		return;
	}

	const int32 FoundIdx = QuickSlots.IndexOfByKey(WeaponId);
	if (FoundIdx != INDEX_NONE)
	{
		ActiveQuickSlotIndex = FoundIdx;
	}
}

FName UInventoryComponent::GetQuickSlotItemId(int32 SlotIndex) const
{
	return QuickSlots.IsValidIndex(SlotIndex) ? QuickSlots[SlotIndex] : NAME_None;
}

int32 UInventoryComponent::GetQuickSlotQuantity(int32 SlotIndex) const
{
	const FName Id = GetQuickSlotItemId(SlotIndex);
	return Id.IsNone() ? 0 : GetItemCount(Id);
}

bool UInventoryComponent::GetQuickSlotData(int32 SlotIndex, FInventoryItemSlot& OutSlot) const
{
	OutSlot = FInventoryItemSlot{};
	const FName Id = GetQuickSlotItemId(SlotIndex);
	if (Id.IsNone())
	{
		return false;
	}
	if (const FInventoryItemSlot* Found = FindSlotConst(Id))
	{
		OutSlot = *Found;
		return true;
	}
	return false;
}

void UInventoryComponent::CleanupEmptyQuickSlots()
{
	for (int32 i = 0; i < QuickSlots.Num(); ++i)
	{
		if (!QuickSlots[i].IsNone() && !HasItem(QuickSlots[i], 1))
		{
			QuickSlots[i] = NAME_None;
			if (ActiveQuickSlotIndex == i)
			{
				ActiveQuickSlotIndex = INDEX_NONE;
			}
		}
	}

	// Refill freed quick-slots with any eligible carried items not yet assigned
	for (const FInventoryItemSlot& Slot : Items)
	{
		if (Slot.Quantity > 0 && IsQuickSlotEligibleCategory(Slot.ItemRow.Category) &&
		    QuickSlots.IndexOfByKey(Slot.ItemId) == INDEX_NONE)
		{
			AssignItemToQuickSlot(Slot.ItemId, INDEX_NONE);
		}
	}
	SortQuickSlotsByPriority();
}

void UInventoryComponent::RecalculateAndSyncEncumbrance()
{
	float SumKg = 0.0f;
	bool bHasTacticalPack = false;

	for (const FInventoryItemSlot& Slot : Items)
	{
		if (Slot.Quantity > 0)
		{
			SumKg += Slot.GetTotalWeightKg();
			if (Slot.ItemId == FName(TEXT("GEAR_TacticalPack")))
			{
				bHasTacticalPack = true;
			}
		}
	}

	CurrentWeightKg = FMath::Max(0.0f, SumKg);
	MaxWeightKg = BaseMaxEncumbranceKg + (bHasTacticalPack ? TacticalPackBonusKg : 0.0f);
	bHasTacticalPackEquipped = bHasTacticalPack;
	const int32 DesiredQuickSlots = GetActiveQuickSlotCapacity();
	const int32 PrevQuickSlots = QuickSlots.Num();
	if (PrevQuickSlots < DesiredQuickSlots)
	{
		while (QuickSlots.Num() < DesiredQuickSlots)
		{
			QuickSlots.Add(NAME_None);
		}
		for (const FInventoryItemSlot& Carried : Items)
		{
			if (Carried.Quantity > 0 && IsQuickSlotEligibleCategory(Carried.ItemRow.Category) &&
			    QuickSlots.IndexOfByKey(Carried.ItemId) == INDEX_NONE)
			{
				const int32 OpenIdx = QuickSlots.IndexOfByKey(NAME_None);
				if (OpenIdx != INDEX_NONE)
				{
					QuickSlots[OpenIdx] = Carried.ItemId;
				}
			}
		}
		SortQuickSlotsByPriority();
	}
	else if (PrevQuickSlots > DesiredQuickSlots)
	{
		for (int32 s = DesiredQuickSlots; s < PrevQuickSlots; ++s)
		{
			if (!QuickSlots[s].IsNone())
			{
				const int32 OpenBaseIdx = QuickSlots.IndexOfByKey(NAME_None);
				if (OpenBaseIdx != INDEX_NONE && OpenBaseIdx < DesiredQuickSlots)
				{
					QuickSlots[OpenBaseIdx] = QuickSlots[s];
				}
			}
		}
		QuickSlots.SetNum(DesiredQuickSlots);
		if (ActiveQuickSlotIndex >= DesiredQuickSlots)
		{
			ActiveQuickSlotIndex = INDEX_NONE;
		}
	}

	if (const ATributeCharacter* Tribute = GetOwnerTribute())
	{
		if (UTributeAttributeSet* Attrs = Tribute->GetTributeAttributeSet())
		{
			Attrs->SetMaxEncumbrance(MaxWeightKg);
			Attrs->SetEncumbrance(FMath::Clamp(CurrentWeightKg, 0.0f, MaxWeightKg));
		}
	}

	OnEncumbranceChanged.Broadcast(CurrentWeightKg, MaxWeightKg);
}

FString UInventoryComponent::FormatInventorySummary() const
{
	TArray<FString> Parts;
	for (const FInventoryItemSlot& Slot : Items)
	{
		if (Slot.Quantity > 0)
		{
			Parts.Add(FString::Printf(TEXT("%s x%d (%.2fkg)"), *Slot.ItemId.ToString(), Slot.Quantity,
			                          Slot.GetTotalWeightKg()));
		}
	}

	const FString ListStr = Parts.IsEmpty() ? TEXT("<empty>") : FString::Join(Parts, TEXT(", "));
	const TCHAR* TierLabel =
	    IsOverloaded() ? TEXT("OVERLOADED -35%/NO-SPRINT") : (IsEncumbered() ? TEXT("HEAVY -15%") : TEXT("NORMAL"));
	return FString::Printf(TEXT("Weight=%.2f/%.1f kg (%.0f%% %s) | Items: %s"), CurrentWeightKg, MaxWeightKg,
	                       GetEncumbranceRatio() * 100.0f, TierLabel, *ListStr);
}

void UInventoryComponent::SortQuickSlotsByPriority()
{
	const int32 Capacity = GetActiveQuickSlotCapacity();
	if (QuickSlots.Num() != Capacity)
	{
		QuickSlots.SetNum(Capacity);
	}

	const FName ActiveBeforeSort =
	    QuickSlots.IsValidIndex(ActiveQuickSlotIndex) ? QuickSlots[ActiveQuickSlotIndex] : NAME_None;

	TArray<FName> Occupied;
	Occupied.Reserve(Capacity);
	for (const FName& Id : QuickSlots)
	{
		if (!Id.IsNone() && HasItem(Id, 1) && !Occupied.Contains(Id))
		{
			Occupied.Add(Id);
		}
	}

	auto GetSlotPriority = [](FName Id) -> int32
	{
		// 1) Melee weapons first
		if (Id == FName(TEXT("WPN_CombatKnife")))
			return 10;
		if (Id == FName(TEXT("WPN_HuntingSpear")))
			return 11;
		if (Id == FName(TEXT("WPN_Hatchet")))
			return 12;
		if (Id == FName(TEXT("WPN_Machete")))
			return 13;
		if (Id == FName(TEXT("WPN_Sickle")))
			return 14;
		if (Id == FName(TEXT("WPN_ArenaSword")))
			return 15;
		if (Id == FName(TEXT("WPN_Trident")))
			return 16;
		if (Id == FName(TEXT("WPN_BattleAxe")))
			return 17;
		if (Id == FName(TEXT("WPN_SpikedMace")))
			return 18;
		// 2) Ranged immediately after melee, prioritizing Recurve Bow over Sling
		if (Id == FName(TEXT("WPN_RecurveBow")))
			return 20;
		if (Id == FName(TEXT("WPN_ImprovisedSling")))
			return 21;
		if (Id == FName(TEXT("WPN_Slingshot")))
			return 22;
		if (Id == FName(TEXT("WPN_Blowgun")))
			return 23;

		FName CanonicalId;
		FItemDataRow Row;
		if (ResolveItemRow(Id, CanonicalId, Row))
		{
			if (Row.Category == FName(TEXT("Weapon")))
				return 19;
			if (Row.Category == FName(TEXT("Medical")))
				return 30;
			if (Row.Category == FName(TEXT("Consumable")))
				return 40;
			if (Row.Category == FName(TEXT("Trap")))
				return 50;
		}
		return 60;
	};

	Occupied.StableSort(
	    [&GetSlotPriority](const FName& A, const FName& B)
	    {
		    const int32 PA = GetSlotPriority(A);
		    const int32 PB = GetSlotPriority(B);
		    if (PA != PB)
		    {
			    return PA < PB;
		    }
		    return A.LexicalLess(B);
	    });

	for (int32 i = 0; i < Capacity; ++i)
	{
		QuickSlots[i] = Occupied.IsValidIndex(i) ? Occupied[i] : NAME_None;
	}

	FName SyncTarget = ActiveBeforeSort;
	if (const ATributeCharacter* Tribute = GetOwnerTribute())
	{
		if (!Tribute->GetEquippedWeaponId().IsNone())
		{
			SyncTarget = Tribute->GetEquippedWeaponId();
		}
	}
	ActiveQuickSlotIndex = !SyncTarget.IsNone() ? QuickSlots.IndexOfByKey(SyncTarget) : INDEX_NONE;
}
