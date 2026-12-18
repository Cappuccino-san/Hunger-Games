#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Core/CornucopiaTypes.h"
#include "Core/CornucopiaWeaponAssets.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "ReferenceSkeleton.h"

namespace
{
constexpr EAutomationTestFlags CornucopiaArsenalAssetFlags =
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

/** Returns every forbidden / missing dependency of a package (empty when clean). */
void AuditPackageDependencies(const FString& PackageName, TArray<FString>& OutProblems)
{
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
	TArray<FName> Deps;
	Registry.GetDependencies(FName(*PackageName), Deps, UE::AssetRegistry::EDependencyCategory::Package);
	for (const FName& Dep : Deps)
	{
		const FString DepStr = Dep.ToString();
		if (DepStr.StartsWith(TEXT("/Engine/Tutorial")) || DepStr.StartsWith(TEXT("/Engine/Editor")))
		{
			OutProblems.Add(FString::Printf(TEXT("%s -> forbidden %s"), *PackageName, *DepStr));
		}
		else if (DepStr.StartsWith(TEXT("/Game/")) && !FPackageName::DoesPackageExist(DepStr))
		{
			OutProblems.Add(FString::Printf(TEXT("%s -> missing %s"), *PackageName, *DepStr));
		}
	}
}
} // namespace

// ============================================================================
// All 48 SKM_Tribute_D01_Male_A .. SKM_Tribute_D12_Female_B skeletal meshes
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaArsenalTributeMeshesTest, "Cornucopia.Arsenal.Tribute48MeshesHydrate",
                                 CornucopiaArsenalAssetFlags)

bool FCornucopiaArsenalTributeMeshesTest::RunTest(const FString& /*Parameters*/)
{
	static const TCHAR* Variants[] = {TEXT("Male_A"), TEXT("Male_B"), TEXT("Female_A"), TEXT("Female_B")};
	static const TCHAR* SlotNames[] = {TEXT("Mat_Skin"), TEXT("Mat_Hair"), TEXT("Mat_Shirt"), TEXT("Mat_PantsBoots"),
	                                   TEXT("Mat_Trim")};
	int32 Hydrated = 0;
	TArray<FString> Problems;

	for (int32 District = 1; District <= CornucopiaRoster::NumDistricts; ++District)
	{
		for (const TCHAR* Variant : Variants)
		{
			const FString Name = FString::Printf(TEXT("SKM_Tribute_D%02d_%s"), District, Variant);
			const FString Pkg = FString::Printf(TEXT("/Game/Cornucopia/Character/Tributes/%s"), *Name);
			if (!FPackageName::DoesPackageExist(Pkg))
			{
				AddError(
				    FString::Printf(TEXT("Missing tribute mesh package %s (run import_blender_tributes.py)"), *Pkg));
				continue;
			}
			USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, *FString::Printf(TEXT("%s.%s"), *Pkg, *Name));
			if (!Mesh)
			{
				AddError(FString::Printf(TEXT("Failed to load %s"), *Pkg));
				continue;
			}
			++Hydrated;

			const FBoxSphereBounds Bounds = Mesh->GetBounds();
			TestTrue(FString::Printf(TEXT("%s bounds height ~192 cm"), *Name),
			         ((Bounds.BoxExtent.Z * 2.0 > 170.0 && Bounds.BoxExtent.Z * 2.0 < 215.0) ||
			          (Bounds.BoxExtent.Z * 2.0 > 17000.0 && Bounds.BoxExtent.Z * 2.0 < 21500.0)));

			const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
			for (const TCHAR* Bone : {TEXT("hand_r"), TEXT("hand_l"), TEXT("spine_03")})
			{
				TestTrue(FString::Printf(TEXT("%s has bone/socket %s"), *Name, Bone),
				         Ref.FindBoneIndex(FName(Bone)) != INDEX_NONE || Mesh->FindSocket(FName(Bone)) != nullptr);
			}
			const bool bIsPhotorealAi3d = (District <= 4);
			if (bIsPhotorealAi3d)
			{
				TestEqual(FString::Printf(TEXT("%s bound to 70-bone TutorialTPP + weapon_r/weapon_l skeleton"), *Name),
				          Ref.GetNum(), 70);
				TestTrue(FString::Printf(TEXT("%s has weapon_r helper bone"), *Name),
				         Ref.FindBoneIndex(FName(TEXT("weapon_r"))) != INDEX_NONE);
				TestTrue(FString::Printf(TEXT("%s has weapon_l helper bone"), *Name),
				         Ref.FindBoneIndex(FName(TEXT("weapon_l"))) != INDEX_NONE);
			}
			else
			{
				TestEqual(FString::Printf(TEXT("%s bound to 68-bone TutorialTPP skeleton"), *Name), Ref.GetNum(), 68);
			}
			TestTrue(FString::Printf(TEXT("%s uses TutorialTPP_Skeleton"), *Name),
			         Mesh->GetSkeleton() && Mesh->GetSkeleton()->GetPathName().Contains(
			                                    TEXT("/Game/Cornucopia/Character/TutorialTPP_Skeleton")));

			TArray<FName> Present;
			for (const FSkeletalMaterial& Mat : Mesh->GetMaterials())
			{
				Present.Add(Mat.MaterialSlotName);
				TestNotNull(FString::Printf(TEXT("%s slot %s has material"), *Name, *Mat.MaterialSlotName.ToString()),
				            Mat.MaterialInterface.Get());
			}
			if (bIsPhotorealAi3d)
			{
				const FName ExpectedBakedSlot(*FString::Printf(TEXT("MI_Tribute_D%02d_%s"), District, Variant));
				TestTrue(FString::Printf(TEXT("%s has baked photoreal material slot %s"), *Name,
				                         *ExpectedBakedSlot.ToString()),
				         Present.Contains(ExpectedBakedSlot));
			}
			else
			{
				for (const TCHAR* Slot : SlotNames)
				{
					TestTrue(FString::Printf(TEXT("%s has material slot %s"), *Name, Slot),
					         Present.Contains(FName(Slot)));
				}
			}

			AuditPackageDependencies(Pkg, Problems);
		}
	}

	TestEqual(TEXT("All 48 tribute skeletal meshes hydrate"), Hydrated, 48);
	for (const FString& P : Problems)
	{
		AddError(P);
	}
	return true;
}

// ============================================================================
// All 19 weapon / ammo / trap static meshes
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCornucopiaArsenalWeaponMeshesTest, "Cornucopia.Arsenal.Weapon19MeshesHydrate",
                                 CornucopiaArsenalAssetFlags)

bool FCornucopiaArsenalWeaponMeshesTest::RunTest(const FString& /*Parameters*/)
{
	static const TCHAR* Names[] = {
	    TEXT("WPN_CombatKnife"),     TEXT("WPN_ThrowingKnife"),   TEXT("WPN_ArenaSword"),  TEXT("WPN_Machete"),
	    TEXT("WPN_Sickle"),          TEXT("WPN_Hatchet"),         TEXT("WPN_BattleAxe"),   TEXT("WPN_SpikedMace"),
	    TEXT("WPN_HuntingSpear"),    TEXT("WPN_ImprovisedSpear"), TEXT("WPN_Trident"),     TEXT("WPN_RecurveBow"),
	    TEXT("AMMO_Arrow"),          TEXT("WPN_Blowgun"),         TEXT("AMMO_PoisonDart"), TEXT("WPN_Slingshot"),
	    TEXT("WPN_ImprovisedSling"), TEXT("AMMO_SlingStone"),     TEXT("TRAP_Snare"),
	};
	static_assert(UE_ARRAY_COUNT(Names) == 19, "Arsenal must contain 19 meshes");

	int32 Hydrated = 0;
	TArray<FString> Problems;
	for (const TCHAR* Id : Names)
	{
		const FName ItemId(Id);
		const FSoftObjectPath Path = CornucopiaWeaponAssets::GetCookedStaticMeshPath(ItemId);
		if (!FPackageName::DoesPackageExist(Path.GetLongPackageName()))
		{
			AddError(FString::Printf(TEXT("Missing weapon mesh package %s (run import_blender_weapons.py)"),
			                         *Path.GetLongPackageName()));
			continue;
		}
		UStaticMesh* Mesh = CornucopiaWeaponAssets::TryLoadCookedStaticMesh(ItemId);
		if (!Mesh)
		{
			AddError(FString::Printf(TEXT("Failed to load %s"), *Path.ToString()));
			continue;
		}
		++Hydrated;

		const FBoxSphereBounds Bounds = Mesh->GetBounds();
		TestTrue(FString::Printf(TEXT("%s has valid non-degenerate bounds"), Id),
		         Bounds.SphereRadius > 1.0 && Bounds.SphereRadius < 400.0);
		TestTrue(FString::Printf(TEXT("%s has >= 1 material slot"), Id), Mesh->GetStaticMaterials().Num() >= 1);
		for (const FStaticMaterial& Mat : Mesh->GetStaticMaterials())
		{
			TestNotNull(FString::Printf(TEXT("%s slot %s has material"), Id, *Mat.MaterialSlotName.ToString()),
			            Mat.MaterialInterface.Get());
		}
		AuditPackageDependencies(Path.GetLongPackageName(), Problems);
	}

	TestEqual(TEXT("All 19 weapon/ammo/trap static meshes hydrate"), Hydrated, 19);
	for (const FString& P : Problems)
	{
		AddError(P);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
