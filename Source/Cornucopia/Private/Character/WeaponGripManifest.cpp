#include "Character/WeaponGripManifest.h"

#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
FCriticalSection GManifestMutex;
bool GManifestLoaded = false;
TMap<FName, FWeaponGripManifestEntry> GManifestEntries;

FVector ParseVec3Array(const TSharedPtr<FJsonObject>& Obj, const TCHAR* FieldName, const FVector& DefaultVal)
{
	if (!Obj.IsValid())
	{
		return DefaultVal;
	}
	const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
	if (!Obj->TryGetArrayField(FieldName, Arr) || !Arr || Arr->Num() < 3)
	{
		return DefaultVal;
	}
	return FVector(static_cast<float>((*Arr)[0]->AsNumber()), static_cast<float>((*Arr)[1]->AsNumber()),
	               static_cast<float>((*Arr)[2]->AsNumber()));
}

FVector BlenderToUE5Cm(const FVector& BlenderCm)
{
	return FVector(BlenderCm.X, -BlenderCm.Y, BlenderCm.Z);
}
} // namespace

void FWeaponGripManifest::Reload()
{
	FScopeLock Lock(&GManifestMutex);
	GManifestEntries.Reset();
	GManifestLoaded = false;
	EnsureLoaded();
}

void FWeaponGripManifest::EnsureLoaded()
{
	if (GManifestLoaded)
	{
		return;
	}
	GManifestLoaded = true;

	const FString ManifestPath =
	    FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data"), TEXT("WeaponGripManifest.json"));
	FString JsonText;
	if (!FFileHelper::LoadFileToString(JsonText, *ManifestPath))
	{
		UE_LOG(LogTemp, Warning, TEXT("WeaponGripManifest: Could not read %s; using fallback defaults."),
		       *ManifestPath);
		return;
	}

	TSharedPtr<FJsonObject> RootObj;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
	if (!FJsonSerializer::Deserialize(Reader, RootObj) || !RootObj.IsValid())
	{
		UE_LOG(LogTemp, Warning, TEXT("WeaponGripManifest: Failed to parse %s."), *ManifestPath);
		return;
	}

	const TSharedPtr<FJsonObject>* WeaponsObj = nullptr;
	if (!RootObj->TryGetObjectField(TEXT("weapons"), WeaponsObj) || !WeaponsObj || !WeaponsObj->IsValid())
	{
		return;
	}

	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*WeaponsObj)->Values)
	{
		const TSharedPtr<FJsonObject> WObj = Pair.Value.IsValid() ? Pair.Value->AsObject() : nullptr;
		if (!WObj.IsValid())
		{
			continue;
		}

		FWeaponGripManifestEntry Entry;
		Entry.AssetId = FName(*Pair.Key);
		WObj->TryGetStringField(TEXT("archetype"), Entry.Archetype);
		FString AttachSockStr;
		if (WObj->TryGetStringField(TEXT("attach_socket"), AttachSockStr) && !AttachSockStr.IsEmpty())
		{
			Entry.AttachSocket = FName(*AttachSockStr);
		}
		WObj->TryGetStringField(TEXT("finger_preset"), Entry.FingerPreset);
		WObj->TryGetStringField(TEXT("elbow_pole_preset"), Entry.ElbowPolePreset);
		WObj->TryGetBoolField(TEXT("is_flexible_cord"), Entry.bIsFlexibleCord);

		const TSharedPtr<FJsonObject>* PoleObj = nullptr;
		if (WObj->TryGetObjectField(TEXT("elbow_pole_hints_ue5"), PoleObj) && PoleObj && PoleObj->IsValid())
		{
			Entry.JointTargetRightUE5Cm =
			    ParseVec3Array(*PoleObj, TEXT("joint_target_r_cm"), Entry.JointTargetRightUE5Cm);
			Entry.JointTargetLeftUE5Cm =
			    ParseVec3Array(*PoleObj, TEXT("joint_target_l_cm"), Entry.JointTargetLeftUE5Cm);
		}

		const TSharedPtr<FJsonObject>* PrimObj = nullptr;
		if (WObj->TryGetObjectField(TEXT("grip_primary"), PrimObj) && PrimObj && PrimObj->IsValid())
		{
			Entry.GripPrimaryUE5Cm = ParseVec3Array(*PrimObj, TEXT("ue5_location_cm"), FVector::ZeroVector);
		}

		const TSharedPtr<FJsonObject>* InvObj = nullptr;
		if (WObj->TryGetObjectField(TEXT("grip_primary_attach_offset_inv"), InvObj) && InvObj && InvObj->IsValid())
		{
			Entry.GripPrimaryAttachOffsetInvUE5Cm =
			    ParseVec3Array(*InvObj, TEXT("ue5_location_cm"), FVector::ZeroVector);
		}

		const TSharedPtr<FJsonObject>* SecInPrimObj = nullptr;
		if (WObj->TryGetObjectField(TEXT("grip_secondary_in_primary_space"), SecInPrimObj) && SecInPrimObj &&
		    SecInPrimObj->IsValid())
		{
			Entry.bHasSecondaryGrip = true;
			if ((*SecInPrimObj)->HasField(TEXT("ue5_location_cm")))
			{
				Entry.GripSecondaryInPrimaryUE5Cm =
				    ParseVec3Array(*SecInPrimObj, TEXT("ue5_location_cm"), FVector::ZeroVector);
			}
			else
			{
				Entry.GripSecondaryInPrimaryUE5Cm =
				    BlenderToUE5Cm(ParseVec3Array(*SecInPrimObj, TEXT("location_cm"), FVector::ZeroVector));
			}
		}

		if (WObj->HasField(TEXT("draw_pull_offset_in_primary_cm")))
		{
			Entry.bHasDrawPull = true;
			Entry.DrawPullOffsetInPrimaryUE5Cm =
			    BlenderToUE5Cm(ParseVec3Array(WObj, TEXT("draw_pull_offset_in_primary_cm"), FVector::ZeroVector));
		}

		const TSharedPtr<FJsonObject>* AimObj = nullptr;
		if (WObj->TryGetObjectField(TEXT("aim_ref"), AimObj) && AimObj && AimObj->IsValid())
		{
			const TSharedPtr<FJsonObject>* AimInPrimObj = nullptr;
			if ((*AimObj)->TryGetObjectField(TEXT("in_primary_space"), AimInPrimObj) && AimInPrimObj &&
			    AimInPrimObj->IsValid())
			{
				if ((*AimInPrimObj)->HasField(TEXT("ue5_location_cm")))
				{
					Entry.AimRefInPrimaryUE5Cm =
					    ParseVec3Array(*AimInPrimObj, TEXT("ue5_location_cm"), FVector::ZeroVector);
				}
				else
				{
					Entry.AimRefInPrimaryUE5Cm =
					    BlenderToUE5Cm(ParseVec3Array(*AimInPrimObj, TEXT("location_cm"), FVector::ZeroVector));
				}
			}
		}

		if (WObj->HasField(TEXT("muzzle_ref_cm")))
		{
			Entry.bHasMuzzleRef = true;
			Entry.MuzzleRefUE5Cm = BlenderToUE5Cm(ParseVec3Array(WObj, TEXT("muzzle_ref_cm"), FVector::ZeroVector));
		}

		// Compute forward wall-avoidance reach from muzzle_ref or positive Aim_Ref / bounds
		float Reach = 65.0f;
		if (Entry.bHasMuzzleRef)
		{
			Reach = FMath::Max(Reach, FMath::Abs(Entry.MuzzleRefUE5Cm.X - Entry.GripPrimaryUE5Cm.X) + 18.0f);
		}
		else if (Entry.AimRefInPrimaryUE5Cm.X > 10.0f)
		{
			Reach = FMath::Max(Reach, Entry.AimRefInPrimaryUE5Cm.X + 18.0f);
		}
		Entry.ForwardReachCm = FMath::Clamp(Reach, 48.0f, 130.0f);

		GManifestEntries.Add(Entry.AssetId, Entry);
		// Also register convenience alias without "SM_" prefix (e.g., WPN_ArenaSword -> SM_WPN_ArenaSword)
		if (Pair.Key.StartsWith(TEXT("SM_")))
		{
			GManifestEntries.Add(FName(*Pair.Key.RightChop(3)), Entry);
		}
	}

	UE_LOG(LogTemp, Display, TEXT("WeaponGripManifest: Loaded %d weapon grip entries from %s."),
	       (*WeaponsObj)->Values.Num(), *ManifestPath);
}

const FWeaponGripManifestEntry* FWeaponGripManifest::FindEntry(FName WeaponOrAssetId)
{
	if (WeaponOrAssetId.IsNone())
	{
		return nullptr;
	}
	FScopeLock Lock(&GManifestMutex);
	EnsureLoaded();
	if (const FWeaponGripManifestEntry* Found = GManifestEntries.Find(WeaponOrAssetId))
	{
		return Found;
	}
	const FString WithPrefix = FString::Printf(TEXT("SM_%s"), *WeaponOrAssetId.ToString());
	return GManifestEntries.Find(FName(*WithPrefix));
}
