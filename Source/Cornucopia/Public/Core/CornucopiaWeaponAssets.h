#pragma once

#include "CoreMinimal.h"
#include "Engine/StaticMesh.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/PackageName.h"
#include "UObject/SoftObjectPath.h"

/**
 * Cooked Blender weapon / ammo / trap static & skeletal mesh lookup (/Game/Cornucopia/Weapons/SM_* and SK_*).
 * Gameplay actors load these first and retain their procedural UDynamicMeshComponent silhouettes as fallbacks.
 * Naming: DT_Items ID "WPN_Machete" -> SM_WPN_Machete, "WPN_RecurveBow" -> SK_WPN_RecurveBow (preferred) /
 * SM_WPN_RecurveBow.
 */
namespace CornucopiaWeaponAssets
{
inline FSoftObjectPath GetCookedStaticMeshPath(FName ItemId)
{
	const FString Id = ItemId.ToString();
	if (!(Id.StartsWith(TEXT("WPN_")) || Id.StartsWith(TEXT("AMMO_")) || Id.StartsWith(TEXT("TRAP_")) ||
	      Id.StartsWith(TEXT("PROJ_"))))
	{
		return FSoftObjectPath();
	}
	const FString AssetName = FString::Printf(TEXT("SM_%s"), *Id);
	return FSoftObjectPath(FString::Printf(TEXT("/Game/Cornucopia/Weapons/%s.%s"), *AssetName, *AssetName));
}

inline FSoftObjectPath GetCookedSkeletalMeshPath(FName ItemId)
{
	const FString Id = ItemId.ToString();
	if (!Id.StartsWith(TEXT("WPN_")))
	{
		return FSoftObjectPath();
	}
	const FString AssetName = FString::Printf(TEXT("SK_%s"), *Id);
	return FSoftObjectPath(FString::Printf(TEXT("/Game/Cornucopia/Weapons/%s.%s"), *AssetName, *AssetName));
}

/** Returns the cooked static mesh for an item ID, or nullptr when the asset is not staged (fallback to procedural). */
inline UStaticMesh* TryLoadCookedStaticMesh(FName ItemId)
{
	const FSoftObjectPath Path = GetCookedStaticMeshPath(ItemId);
	if (Path.IsNull() || !FPackageName::DoesPackageExist(Path.GetLongPackageName()))
	{
		return nullptr;
	}
	return Cast<UStaticMesh>(Path.TryLoad());
}

/** Returns the cooked skeletal weapon mesh (e.g. SK_WPN_RecurveBow with BowDraw morph), or nullptr if not staged. */
inline USkeletalMesh* TryLoadCookedSkeletalMesh(FName ItemId)
{
	const FSoftObjectPath Path = GetCookedSkeletalMeshPath(ItemId);
	if (Path.IsNull() || !FPackageName::DoesPackageExist(Path.GetLongPackageName()))
	{
		return nullptr;
	}
	return Cast<USkeletalMesh>(Path.TryLoad());
}
} // namespace CornucopiaWeaponAssets
