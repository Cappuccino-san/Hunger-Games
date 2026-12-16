#pragma once

#include "CoreMinimal.h"
#include "Engine/StaticMesh.h"
#include "Misc/PackageName.h"
#include "UObject/SoftObjectPath.h"

/**
 * Cooked Blender weapon / ammo / trap static mesh lookup (/Game/Cornucopia/Weapons/SM_*).
 * Gameplay actors load these first and retain their procedural UDynamicMeshComponent silhouettes as fallbacks.
 * Naming: DT_Items ID "WPN_Machete" -> SM_WPN_Machete, "AMMO_Arrow" -> SM_AMMO_Arrow, "TRAP_Snare" -> SM_TRAP_Snare.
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
} // namespace CornucopiaWeaponAssets
