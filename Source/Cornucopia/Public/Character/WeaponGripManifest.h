#pragma once

#include "CoreMinimal.h"

/**
 * Single-source-of-truth weapon socket, grip, elbow pole, and aim metadata loaded from
 * Content/Data/WeaponGripManifest.json (Phase 2-6 rigging/IK contract between Blender & UE 5.6).
 */
struct CORNUCOPIA_API FWeaponGripManifestEntry
{
	FName AssetId = NAME_None;
	FString Archetype;
	FName AttachSocket = FName(TEXT("weapon_r"));
	FString FingerPreset;
	FString ElbowPolePreset;

	FVector GripPrimaryUE5Cm = FVector::ZeroVector;
	FVector GripPrimaryAttachOffsetInvUE5Cm = FVector::ZeroVector;

	bool bHasSecondaryGrip = false;
	FVector GripSecondaryInPrimaryUE5Cm = FVector::ZeroVector;

	bool bHasDrawPull = false;
	FVector DrawPullOffsetInPrimaryUE5Cm = FVector::ZeroVector;

	FVector AimRefInPrimaryUE5Cm = FVector::ZeroVector;
	bool bHasMuzzleRef = false;
	FVector MuzzleRefUE5Cm = FVector::ZeroVector;

	// Pelvis/ribcage-space UE5 elbow pole hints (+X forward, +Y right, +Z up)
	FVector JointTargetRightUE5Cm = FVector(-12.0f, 38.0f, -18.0f);
	FVector JointTargetLeftUE5Cm = FVector(-12.0f, -38.0f, -18.0f);

	bool bIsFlexibleCord = false;
	float ForwardReachCm = 65.0f;
};

/**
 * Runtime loader and cache for Content/Data/WeaponGripManifest.json and LocomotionBlendConfig.json.
 */
class CORNUCOPIA_API FWeaponGripManifest
{
public:
	/** Resolve a weapon ID (e.g., WPN_ArenaSword, SM_WPN_ArenaSword, TRAP_Snare) to its manifest entry. */
	static const FWeaponGripManifestEntry* FindEntry(FName WeaponOrAssetId);

	/** Force reload from Content/Data/WeaponGripManifest.json (useful after editor re-tag). */
	static void Reload();

	/** Verified Phase 5 spine_01 LayeredBlendPerBone & counter-rotation constants. */
	static constexpr float UpperBodyBlendWeight = 0.90f;
	static constexpr float SpineCounterYawRatio = 1.00f;
	static constexpr float SpineCounterRollRatio = 0.85f;
	static constexpr float Spine01CounterFrac = 0.30f;
	static constexpr float Spine02CounterFrac = 0.40f;
	static constexpr float Spine03CounterFrac = 0.30f;
	static constexpr float AimStrideBounceDamping = 0.45f;
	static constexpr float BowClavicleLDepressionDeg = -7.5f;
	static constexpr float PolearmWalkCarryZLiftCm = 6.0f;

	/** Verified Phase 1 UE5 twist-bone distribution rules. */
	static constexpr float LowerArmTwistInfluence = 0.50f;
	static constexpr float UpperArmTwistInfluence = -0.50f;
	static constexpr float UpperArmTwistClampDeg = 40.0f;

private:
	static void EnsureLoaded();
};
