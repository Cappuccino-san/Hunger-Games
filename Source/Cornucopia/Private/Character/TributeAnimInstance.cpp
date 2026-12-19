#include "Character/TributeAnimInstance.h"
#include "Character/WeaponGripManifest.h"
#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/Skeleton.h"
#include "BonePose.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/PackageName.h"
#include "PoseSearch/PoseSearchDatabase.h"

namespace
{
FCompactPoseBoneIndex ResolveCompactBoneIndex(const FBoneContainer& BoneContainer, const FName& BoneName)
{
	const int32 SkeletonIndex = BoneContainer.GetPoseBoneIndexForBoneName(BoneName);
	if (SkeletonIndex == INDEX_NONE)
	{
		return FCompactPoseBoneIndex(INDEX_NONE);
	}
	return BoneContainer.MakeCompactPoseIndex(FMeshPoseBoneIndex(SkeletonIndex));
}

void ApplyCSBoneDeltaRotation(FCSPose<FCompactPose>& CSPose, FCompactPoseBoneIndex BoneIdx, const FQuat& CSDeltaRot)
{
	if (BoneIdx == INDEX_NONE || !CSPose.GetPose().IsValidIndex(BoneIdx))
	{
		return;
	}
	FTransform BoneCS = CSPose.GetComponentSpaceTransform(BoneIdx);
	BoneCS.SetRotation((CSDeltaRot * BoneCS.GetRotation()).GetNormalized());
	const FBoneTransform Update(BoneIdx, BoneCS);
	CSPose.SafeSetCSBoneTransforms(MakeArrayView(&Update, 1));
}

void AlignLimbSegmentCS(FCSPose<FCompactPose>& CSPose, FCompactPoseBoneIndex ParentIdx, FCompactPoseBoneIndex ChildIdx,
                        const FVector& DesiredDirCS, const FVector* OptionalRollAxisTargetCS = nullptr,
                        EAxis::Type ReferenceLocalAxisForRoll = EAxis::Z)
{
	if (ParentIdx == INDEX_NONE || ChildIdx == INDEX_NONE)
	{
		return;
	}
	if (!CSPose.GetPose().IsValidIndex(ParentIdx) || !CSPose.GetPose().IsValidIndex(ChildIdx))
	{
		return;
	}

	const FVector TargetDir = DesiredDirCS.GetSafeNormal();
	if (TargetDir.IsNearlyZero())
	{
		return;
	}

	FTransform ParentCS = CSPose.GetComponentSpaceTransform(ParentIdx);
	const FTransform ChildCS = CSPose.GetComponentSpaceTransform(ChildIdx);
	const FVector CurrentDir = (ChildCS.GetLocation() - ParentCS.GetLocation()).GetSafeNormal();
	if (CurrentDir.IsNearlyZero())
	{
		return;
	}

	const FQuat SwingQuat = FQuat::FindBetweenNormals(CurrentDir, TargetDir);
	FQuat FinalRot = (SwingQuat * ParentCS.GetRotation()).GetNormalized();

	if (OptionalRollAxisTargetCS != nullptr)
	{
		const FVector DesiredRollProj =
		    (*OptionalRollAxisTargetCS - TargetDir * FVector::DotProduct(*OptionalRollAxisTargetCS, TargetDir))
		        .GetSafeNormal();
		if (!DesiredRollProj.IsNearlyZero())
		{
			FVector CurrentRefAxis = FVector::ZeroVector;
			if (ReferenceLocalAxisForRoll == EAxis::X)
			{
				CurrentRefAxis = FinalRot.GetAxisX();
			}
			else if (ReferenceLocalAxisForRoll == EAxis::Y)
			{
				CurrentRefAxis = FinalRot.GetAxisY();
			}
			else
			{
				CurrentRefAxis = FinalRot.GetAxisZ();
			}

			const FVector CurrentRollProj =
			    (CurrentRefAxis - TargetDir * FVector::DotProduct(CurrentRefAxis, TargetDir)).GetSafeNormal();
			if (!CurrentRollProj.IsNearlyZero())
			{
				const FQuat TwistQuat = FQuat::FindBetweenNormals(CurrentRollProj, DesiredRollProj);
				FinalRot = (TwistQuat * FinalRot).GetNormalized();
			}
		}
	}

	ParentCS.SetRotation(FinalRot);
	const FBoneTransform Update(ParentIdx, ParentCS);
	CSPose.SafeSetCSBoneTransforms(MakeArrayView(&Update, 1));
}

FVector SmoothDirInterp(const FVector& Current, const FVector& Target, float DeltaSeconds, float InterpSpeed)
{
	const FVector TargetNorm = Target.GetSafeNormal();
	if (TargetNorm.IsNearlyZero())
	{
		return Current;
	}
	if (DeltaSeconds <= SMALL_NUMBER)
	{
		return TargetNorm;
	}
	return FMath::VInterpTo(Current.GetSafeNormal(), TargetNorm, DeltaSeconds, InterpSpeed).GetSafeNormal();
}

void SolveTwoBoneIKCS(FCSPose<FCompactPose>& CSPose, FCompactPoseBoneIndex UpperIdx, FCompactPoseBoneIndex LowerIdx,
                      FCompactPoseBoneIndex EndIdx, const FVector& TargetCS, const FVector& JointTargetCS)
{
	if (UpperIdx == INDEX_NONE || LowerIdx == INDEX_NONE || EndIdx == INDEX_NONE)
	{
		return;
	}
	const FVector RootPos = CSPose.GetComponentSpaceTransform(UpperIdx).GetLocation();
	const FVector JointPos = CSPose.GetComponentSpaceTransform(LowerIdx).GetLocation();
	const FVector EndPos = CSPose.GetComponentSpaceTransform(EndIdx).GetLocation();

	const float UpperLen = FMath::Max(1.0f, static_cast<float>((JointPos - RootPos).Size()));
	const float LowerLen = FMath::Max(1.0f, static_cast<float>((EndPos - JointPos).Size()));

	FVector ToTarget = TargetCS - RootPos;
	const float RawDist = static_cast<float>(ToTarget.Size());
	if (RawDist < KINDA_SMALL_NUMBER)
	{
		return;
	}

	const float MaxReach = (UpperLen + LowerLen) * 0.995f;
	const float MinReach = FMath::Abs(UpperLen - LowerLen) + 1.0f;
	const float ClampedDist = FMath::Clamp(RawDist, MinReach, MaxReach);
	const FVector TargetDir = ToTarget / RawDist;

	const float CosUpper = FMath::Clamp((UpperLen * UpperLen + ClampedDist * ClampedDist - LowerLen * LowerLen) /
	                                        (2.0f * UpperLen * ClampedDist),
	                                    -1.0f, 1.0f);
	const float SinUpper = FMath::Sqrt(FMath::Max(0.0f, 1.0f - CosUpper * CosUpper));

	FVector PoleVec = JointTargetCS - RootPos;
	PoleVec = (PoleVec - TargetDir * FVector::DotProduct(PoleVec, TargetDir)).GetSafeNormal();
	if (PoleVec.IsNearlyZero())
	{
		PoleVec = FVector::CrossProduct(TargetDir, FVector::UpVector).GetSafeNormal();
	}

	const FVector DesiredUpperDir = (TargetDir * CosUpper + PoleVec * SinUpper).GetSafeNormal();
	const FVector NewJointPos = RootPos + DesiredUpperDir * UpperLen;
	const FVector ClampedTarget = RootPos + TargetDir * ClampedDist;
	const FVector DesiredLowerDir = (ClampedTarget - NewJointPos).GetSafeNormal();

	AlignLimbSegmentCS(CSPose, UpperIdx, LowerIdx, DesiredUpperDir);
	AlignLimbSegmentCS(CSPose, LowerIdx, EndIdx, DesiredLowerDir);
}
} // namespace

void FTributeAnimInstanceProxy::Initialize(UAnimInstance* InAnimInstance)
{
	FAnimInstanceProxy::Initialize(InAnimInstance);
	RegisterSlotNodeWithAnimInstance(FAnimSlotGroup::DefaultSlotName);
	RegisterSlotNodeWithAnimInstance(FName(TEXT("UpperBody")));
}

void FTributeAnimInstanceProxy::UpdateProceduralPoseTargets(float DeltaSeconds)
{
	const float ClampedDt = FMath::Clamp(DeltaSeconds, 0.0f, 0.05f);

	IdleBreathClock += ClampedDt;
	const float SpeedAlpha = FMath::Clamp(CachedGroundSpeed / ATributeCharacter::JogSpeedCmPerSec, 0.0f, 1.5f);
	const float SwingFreq = FMath::Lerp(4.0f, 11.0f, FMath::Clamp(SpeedAlpha / 1.4f, 0.0f, 1.0f));
	if (bCachedHasVelocity && !bCachedIsFalling && !bCachedIsSliding)
	{
		LocomotionSwingClock += ClampedDt * SwingFreq;
	}

	const float SwingSin = (bCachedHasVelocity && !bCachedIsFalling)
	                           ? FMath::Sin(LocomotionSwingClock) * FMath::Clamp(SpeedAlpha, 0.0f, 1.25f)
	                           : 0.0f;
	const float BreathSin = FMath::Sin(IdleBreathClock * 2.15f);

	// 1. Compute base weapon-aware ready/locomotion targets in Character Space (X=Forward, Y=Right, Z=Up)
	FTributeProceduralPoseState Target;
	Target.CrouchAlpha = (bCachedIsCrouching && !bCachedIsSliding) ? 1.0f : 0.0f;
	Target.SlideAlpha = bCachedIsSliding ? 1.0f : 0.0f;
	Target.AirAlpha = (bCachedIsFalling && !bCachedIsMantling) ? 1.0f : 0.0f;

	float PoseInterpSpeed = 14.0f;

	switch (CachedAnimWeaponGroup)
	{
	case ECornucopiaAnimWeaponGroup::LightMelee:
	case ECornucopiaAnimWeaponGroup::ThrownKnife:
		// Compact forward-guard skirmish stance with off-hand clear of the right hand/crossguard
		Target.SpinePitchDeg = 5.5f + (bCachedIsSprinting ? 7.0f : 0.0f) + BreathSin * 0.75f;
		Target.SpineYawDeg = SwingSin * 4.0f;
		Target.UpperArmRDir = FVector(0.20f + SwingSin * 0.16f, 0.24f, -0.95f);
		Target.LowerArmRDir = FVector(0.95f, -0.10f, 0.14f + BreathSin * 0.025f);
		Target.HandRThumbUp = FVector(0.12f, -0.16f, 0.98f);
		Target.UpperArmLDir = FVector(0.28f - SwingSin * 0.18f, -0.36f, -0.90f);
		Target.LowerArmLDir = FVector(0.76f, -0.20f, 0.28f + BreathSin * 0.025f);
		Target.HandLThumbUp = FVector(0.18f, 0.24f, 0.95f);
		break;

	case ECornucopiaAnimWeaponGroup::HeavyMelee:
		// Upright combat carry: forearm forward-up with thumb/handle aligned so axe/sword edge faces straight ahead
		Target.SpinePitchDeg = 5.5f + (bCachedIsSprinting ? 7.5f : 0.0f) + BreathSin * 0.80f;
		Target.SpineYawDeg = SwingSin * 4.0f;
		Target.UpperArmRDir = FVector(0.24f + SwingSin * 0.16f, 0.28f, -0.92f);
		Target.LowerArmRDir = FVector(0.86f, -0.14f, 0.22f + BreathSin * 0.025f);
		Target.HandRThumbUp = FVector(0.12f, -0.08f, 0.99f);
		Target.UpperArmLDir = FVector(0.20f - SwingSin * 0.24f, -0.30f, -0.93f);
		Target.LowerArmLDir = FVector(0.72f, -0.14f, -0.20f);
		Target.HandLThumbUp = FVector(0.25f, 0.30f, 0.92f);
		break;

	case ECornucopiaAnimWeaponGroup::Polearm:
	{
		// Two-handed polearm guard: right hand at hip/lower-rib with relaxed outward elbow,
		// left hand ~44 cm forward along the shaft via Two-Bone IK, angling tip forward-up toward aim.
		const float SpearPitchRad = FMath::DegreesToRadians(FMath::Clamp(CachedAimPitch, -24.0f, 24.0f) * 0.35f);
		const float PitchCos = FMath::Cos(SpearPitchRad);
		const float PitchSin = FMath::Sin(SpearPitchRad);
		Target.SpinePitchDeg = 7.0f + (bCachedIsSprinting ? 7.0f : 0.0f) + BreathSin * 0.60f;
		Target.SpineYawDeg = -18.0f + SwingSin * 2.5f;
		Target.HeadYawDeg = 16.0f;
		Target.UpperArmRDir = FVector(-0.22f + SwingSin * 0.06f, 0.44f, -0.86f);
		Target.LowerArmRDir = FVector(0.72f * PitchCos, -0.18f, 0.28f + PitchSin * 0.55f + BreathSin * 0.012f);
		Target.HandRForwardDir = FVector(0.88f * PitchCos, -0.18f, 0.44f + PitchSin * 0.65f);
		Target.HandRThumbUp = FVector(-0.25f, 0.20f, 0.94f);
		Target.UpperArmLDir = FVector(0.62f - SwingSin * 0.05f, -0.16f, -0.76f);
		Target.LowerArmLDir = FVector(0.82f * PitchCos, 0.32f, 0.32f + PitchSin * 0.50f + BreathSin * 0.012f);
		Target.HandLThumbUp = FVector(0.15f, 0.25f, 0.95f);
		break;
	}

	case ECornucopiaAnimWeaponGroup::RecurveBow:
		// Relaxed upright bow carry in left hand squared straight forward, draw hand poised comfortably near hip
		Target.SpinePitchDeg = 3.5f + (bCachedIsSprinting ? 7.5f : 0.0f) + BreathSin * 0.65f;
		Target.SpineYawDeg = SwingSin * 3.5f;
		Target.UpperArmLDir = FVector(0.28f + SwingSin * 0.14f, -0.20f, -0.94f);
		Target.LowerArmLDir = FVector(0.86f, 0.18f, -0.10f + BreathSin * 0.02f);
		Target.HandLThumbUp = FVector(0.0f, 0.0f, 1.0f);
		Target.UpperArmRDir = FVector(0.10f - SwingSin * 0.20f, 0.22f, -0.97f);
		Target.LowerArmRDir = FVector(0.42f, -0.14f, -0.84f);
		Target.HandRThumbUp = FVector(0.25f, -0.25f, 0.93f);
		break;

	case ECornucopiaAnimWeaponGroup::Blowgun:
		// Compact two-handed blowgun ready carry angled across lower chest
		Target.SpinePitchDeg = 4.0f + (bCachedIsSprinting ? 7.5f : 0.0f) + BreathSin * 0.60f;
		Target.SpineYawDeg = SwingSin * 3.0f;
		Target.UpperArmRDir = FVector(0.22f + SwingSin * 0.12f, 0.22f, -0.94f);
		Target.LowerArmRDir = FVector(0.76f, -0.34f, 0.36f);
		Target.HandRThumbUp = FVector(0.10f, -0.20f, 0.97f);
		Target.UpperArmLDir = FVector(0.38f - SwingSin * 0.12f, -0.18f, -0.90f);
		Target.LowerArmLDir = FVector(0.84f, 0.32f, 0.32f);
		Target.HandLThumbUp = FVector(0.10f, 0.20f, 0.97f);
		break;

	case ECornucopiaAnimWeaponGroup::Slingshot:
		// Upright forked-frame slingshot ready carry in left hand, right hand poised near pouch
		Target.SpinePitchDeg = 4.0f + (bCachedIsSprinting ? 7.5f : 0.0f) + BreathSin * 0.65f;
		Target.SpineYawDeg = SwingSin * 3.5f;
		Target.UpperArmLDir = FVector(0.24f + SwingSin * 0.16f, -0.22f, -0.94f);
		Target.LowerArmLDir = FVector(0.82f, 0.18f, 0.18f);
		Target.HandLThumbUp = FVector(0.0f, 0.0f, 1.0f);
		Target.UpperArmRDir = FVector(0.14f - SwingSin * 0.18f, 0.22f, -0.96f);
		Target.LowerArmRDir = FVector(0.56f, -0.14f, -0.58f);
		Target.HandRThumbUp = FVector(0.20f, -0.25f, 0.94f);
		break;

	case ECornucopiaAnimWeaponGroup::Sling:
		// Skirmisher sling carry squared straight forward in right hand
		Target.SpinePitchDeg = 4.0f + (bCachedIsSprinting ? 8.5f : 0.0f) + BreathSin * 0.75f;
		Target.SpineYawDeg = SwingSin * 4.5f;
		Target.UpperArmRDir = FVector(0.18f + SwingSin * 0.28f, 0.34f, -0.92f);
		Target.LowerArmRDir = FVector(0.65f, 0.20f, -0.46f);
		Target.HandRThumbUp = FVector(0.25f, -0.20f, 0.94f);
		Target.UpperArmLDir = FVector(0.16f - SwingSin * 0.30f, -0.24f, -0.94f);
		Target.LowerArmLDir = FVector(0.48f, 0.14f, -0.78f);
		Target.HandLThumbUp = FVector(0.35f, 0.30f, 0.88f);
		break;

	case ECornucopiaAnimWeaponGroup::SnareTrap:
		// Low coiled-snare carry
		Target.SpinePitchDeg = 6.0f + (bCachedIsSprinting ? 7.5f : 0.0f) + BreathSin * 0.70f;
		Target.SpineYawDeg = SwingSin * 3.5f;
		Target.UpperArmRDir = FVector(0.22f + SwingSin * 0.14f, 0.24f, -0.94f);
		Target.LowerArmRDir = FVector(0.84f, -0.24f, -0.18f);
		Target.HandRThumbUp = FVector(0.20f, -0.20f, 0.95f);
		Target.UpperArmLDir = FVector(0.22f - SwingSin * 0.14f, -0.24f, -0.94f);
		Target.LowerArmLDir = FVector(0.82f, 0.26f, -0.18f);
		Target.HandLThumbUp = FVector(0.20f, 0.20f, 0.95f);
		break;

	case ECornucopiaAnimWeaponGroup::Unarmed:
	default:
		// Relaxed natural arms at sides with clean opposite-phase locomotion swing / sprint pump
		if (bCachedIsSprinting && bCachedHasVelocity && !bCachedIsFalling)
		{
			Target.SpinePitchDeg = 13.0f;
			Target.SpineYawDeg = SwingSin * 7.0f;
			Target.UpperArmRDir = FVector(0.16f + SwingSin * 0.58f, 0.22f, -0.88f);
			Target.LowerArmRDir = FVector(0.82f + SwingSin * 0.18f, -0.08f, 0.26f + SwingSin * 0.34f);
			Target.HandRThumbUp = FVector(0.25f, -0.35f, 0.90f);
			Target.UpperArmLDir = FVector(0.16f - SwingSin * 0.58f, -0.22f, -0.88f);
			Target.LowerArmLDir = FVector(0.82f - SwingSin * 0.18f, 0.08f, 0.26f - SwingSin * 0.34f);
			Target.HandLThumbUp = FVector(0.25f, 0.35f, 0.90f);
		}
		else
		{
			Target.SpinePitchDeg = 2.0f + FMath::Clamp(SpeedAlpha, 0.0f, 1.0f) * 4.0f + BreathSin * 0.8f;
			Target.SpineYawDeg = SwingSin * 4.5f;
			// Natural outward arm flare (+-0.27 / +-0.11) so forearms & wrists clear wider female MPFB2 hips cleanly
			Target.UpperArmRDir = FVector(0.06f + SwingSin * 0.42f, 0.27f, -0.95f);
			Target.LowerArmRDir = FVector(0.24f + SwingSin * 0.50f, 0.11f, -0.94f);
			Target.HandRThumbUp = FVector(0.35f, -0.35f, 0.87f);
			Target.UpperArmLDir = FVector(0.06f - SwingSin * 0.42f, -0.27f, -0.95f);
			Target.LowerArmLDir = FVector(0.24f - SwingSin * 0.50f, -0.11f, -0.94f);
			Target.HandLThumbUp = FVector(0.35f, 0.35f, 0.87f);
		}
		break;
	}

	// 2. Movement posture modifiers (Crouch, Slide, Airborne, Mantle, Dodge)
	if (bCachedIsCrouching && !bCachedIsSliding)
	{
		Target.SpinePitchDeg += 14.0f;
		Target.HeadPitchDeg -= 10.0f;
	}

	if (bCachedIsSliding)
	{
		PoseInterpSpeed = 18.0f;
		Target.SpinePitchDeg = -24.0f;
		Target.SpineYawDeg = -14.0f;
		Target.HeadPitchDeg = 18.0f;
		Target.UpperArmLDir = FVector(0.50f, -0.62f, -0.55f);
		Target.LowerArmLDir = FVector(0.65f, -0.30f, -0.68f);
	}
	else if (bCachedIsMantling)
	{
		PoseInterpSpeed = 22.0f;
		Target.SpinePitchDeg = 20.0f;
		Target.UpperArmRDir = FVector(0.74f, 0.28f, 0.60f);
		Target.LowerArmRDir = FVector(0.62f, 0.10f, 0.78f);
		Target.UpperArmLDir = FVector(0.74f, -0.28f, 0.60f);
		Target.LowerArmLDir = FVector(0.62f, -0.10f, 0.78f);
	}
	else if (bCachedIsDodging)
	{
		PoseInterpSpeed = 24.0f;
		Target.SpinePitchDeg = 24.0f;
		Target.SpineRollDeg = 8.0f;
		Target.UpperArmRDir = FVector(0.42f, 0.36f, -0.82f);
		Target.LowerArmRDir = FVector(0.78f, -0.45f, 0.40f);
		Target.UpperArmLDir = FVector(0.42f, -0.36f, -0.82f);
		Target.LowerArmLDir = FVector(0.78f, 0.45f, 0.40f);
	}
	else if (bCachedIsFalling && !bCachedIsAttacking && !bCachedIsBowDrawing && !bCachedIsBlocking)
	{
		Target.SpinePitchDeg += 8.0f;
		Target.UpperArmRDir = FVector(0.24f, 0.56f, -0.76f);
		Target.LowerArmRDir = FVector(0.58f, 0.34f, -0.52f);
		Target.UpperArmLDir = FVector(0.24f, -0.56f, -0.76f);
		Target.LowerArmLDir = FVector(0.58f, -0.34f, -0.52f);
	}

	// 3. Priority Combat State Overrides (Stagger > Parry > Block > Bow/Sling Draw & Release > Throw > Melee Swing)
	if (bCachedIsParryStaggered || bCachedIsPoiseBroken)
	{
		PoseInterpSpeed = 24.0f;
		const float Sway = FMath::Sin(IdleBreathClock * 7.5f);
		Target.SpinePitchDeg = -22.0f;
		Target.SpineYawDeg = 24.0f + Sway * 7.0f;
		Target.SpineRollDeg = -10.0f + Sway * 4.0f;
		Target.HeadPitchDeg = -16.0f;
		Target.ClavicleRReachDeg = -14.0f;
		Target.ClavicleLReachDeg = -14.0f;
		// Guard blown wide open
		Target.UpperArmRDir = FVector(-0.24f, 0.88f, -0.32f);
		Target.LowerArmRDir = FVector(-0.14f, 0.72f, -0.66f);
		Target.UpperArmLDir = FVector(-0.18f, -0.86f, -0.26f);
		Target.LowerArmLDir = FVector(0.12f, -0.68f, -0.68f);
	}
	else if (bCachedIsParryWindowActive)
	{
		// Crisp 180 ms forward-outward parry deflect flick
		PoseInterpSpeed = 36.0f;
		const float FlickPeak = FMath::Sin(FMath::Clamp(CachedParryWindowAlpha, 0.0f, 1.0f) * PI);
		Target.SpinePitchDeg = FMath::Lerp(8.0f, 14.0f, FlickPeak);
		Target.SpineYawDeg = FMath::Lerp(-14.0f, 24.0f, FlickPeak);
		Target.ClavicleRReachDeg = 14.0f * FlickPeak;
		Target.UpperArmRDir = FMath::Lerp(FVector(0.72f, 0.24f, 0.20f), FVector(0.86f, 0.44f, 0.36f), FlickPeak);
		Target.LowerArmRDir = FMath::Lerp(FVector(0.36f, -0.82f, 0.46f), FVector(0.82f, 0.36f, 0.48f), FlickPeak);
		Target.HandRThumbUp = FVector(0.25f, 0.25f, 0.93f);
		Target.UpperArmLDir = FMath::Lerp(FVector(0.66f, -0.30f, -0.10f), FVector(0.25f, -0.65f, -0.55f), FlickPeak);
		Target.LowerArmLDir = FMath::Lerp(FVector(0.60f, 0.64f, 0.44f), FVector(0.55f, -0.20f, -0.55f), FlickPeak);
	}
	else if (bCachedIsBlocking)
	{
		// Visible raised defensive guard across upper chest / face
		PoseInterpSpeed = 24.0f;
		Target.SpinePitchDeg = 9.0f;
		Target.SpineYawDeg = -14.0f;
		Target.HeadPitchDeg = -6.0f;
		Target.ClavicleRReachDeg = 10.0f;
		Target.ClavicleLReachDeg = 8.0f;
		Target.UpperArmRDir = FVector(0.74f, 0.26f, 0.22f);
		Target.LowerArmRDir = FVector(0.34f, -0.82f, 0.48f);
		Target.HandRThumbUp = FVector(0.15f, -0.35f, 0.92f);
		Target.UpperArmLDir = FVector(0.68f, -0.32f, -0.08f);
		Target.LowerArmLDir = FVector(0.58f, 0.66f, 0.46f);
		Target.HandLThumbUp = FVector(0.15f, 0.35f, 0.92f);
	}
	else if (bCachedIsDeployingTrap)
	{
		// ARS-15 WireSnareTrap: crouch/kneel -> stake/loop placement -> recover
		PoseInterpSpeed = 24.0f;
		const float P = FMath::Clamp(CachedTrapDeployProgress, 0.0f, 1.0f);
		if (P < 0.35f)
		{
			const float T = FMath::SmoothStep(0.0f, 0.35f, P);
			Target.CrouchAlpha = FMath::Lerp(Target.CrouchAlpha, 1.0f, T);
			Target.SpinePitchDeg = FMath::Lerp(Target.SpinePitchDeg, 32.0f, T);
			Target.UpperArmRDir = FMath::Lerp(Target.UpperArmRDir, FVector(0.55f, 0.16f, -0.82f), T);
			Target.LowerArmRDir = FMath::Lerp(Target.LowerArmRDir, FVector(0.68f, -0.18f, -0.70f), T);
			Target.UpperArmLDir = FMath::Lerp(Target.UpperArmLDir, FVector(0.55f, -0.16f, -0.82f), T);
			Target.LowerArmLDir = FMath::Lerp(Target.LowerArmLDir, FVector(0.68f, 0.18f, -0.70f), T);
		}
		else if (P < 0.75f)
		{
			const float T = FMath::Sin(((P - 0.35f) / 0.40f) * PI);
			Target.CrouchAlpha = 1.0f;
			Target.SpinePitchDeg = 34.0f + T * 6.0f;
			Target.UpperArmRDir = FVector(0.66f, 0.10f - 0.18f * T, -0.72f);
			Target.LowerArmRDir = FVector(0.76f, -0.22f, -0.60f);
			Target.UpperArmLDir = FVector(0.66f, -0.10f + 0.18f * T, -0.72f);
			Target.LowerArmLDir = FVector(0.76f, 0.22f, -0.60f);
		}
		else
		{
			const float Rec = FMath::SmoothStep(0.75f, 1.0f, P);
			Target.CrouchAlpha = FMath::Lerp(1.0f, Target.CrouchAlpha, Rec);
			Target.SpinePitchDeg = FMath::Lerp(32.0f, Target.SpinePitchDeg, Rec);
		}
	}
	else if (bCachedIsBowDrawing)
	{
		PoseInterpSpeed = (CachedRangedAnimState == ERangedAnimState::HoldOrAim) ? 18.0f : 26.0f;
		const float AimPitchRad = FMath::DegreesToRadians(FMath::Clamp(CachedAimPitch, -55.0f, 55.0f));
		const float AimUp = FMath::Sin(AimPitchRad);
		const float AimFwd = FMath::Cos(AimPitchRad);

		if (CachedAnimWeaponGroup == ECornucopiaAnimWeaponGroup::Blowgun)
		{
			// ARS-12 Blowgun: raise-to-lips -> steady horizontal aim.
			// Note: weapon_r +X (barrel forward) aligns with hand_r +Z (HandRThumbUp), so point HandRThumbUp along
			// (AimFwd, 0, AimUp) to keep the blowgun strictly horizontal from the lips forward with both elbows low.
			const float RaiseT = FMath::SmoothStep(0.0f, 1.0f, FMath::Clamp(CachedBowDrawAlpha * 1.4f, 0.0f, 1.0f));
			const float HoldSway = (CachedRangedAnimState == ERangedAnimState::HoldOrAim)
			                           ? FMath::Sin(CachedRangedHoldTimeSeconds * 3.2f) * 0.6f
			                           : 0.0f;
			Target.SpinePitchDeg = -AimPitchRad * 34.0f + HoldSway;
			Target.SpineYawDeg = FMath::Lerp(6.0f, 12.0f, RaiseT);
			Target.HeadPitchDeg = FMath::Clamp(-CachedAimPitch * 0.45f, -20.0f, 20.0f);
			Target.HeadYawDeg =
			    -Target.SpineYawDeg; // Phase 6: 100% counter-yaw so eyes sight straight down Blowgun Aim_Ref
			Target.UpperArmRDir = FMath::Lerp(FVector(0.32f, 0.24f, -0.88f),
			                                  FVector(0.56f * AimFwd, 0.24f, -0.46f + AimUp * 0.45f), RaiseT);
			Target.LowerArmRDir = FMath::Lerp(FVector(0.78f, -0.32f, 0.34f),
			                                  FVector(0.30f * AimFwd, -0.64f, 0.71f + AimUp * 0.45f), RaiseT);
			// weapon_r +X == hand_r +Z -> HandRThumbUp aims barrel straight horizontally along (AimFwd, 0, AimUp)
			Target.HandRThumbUp = FVector(AimFwd, 0.0f, AimUp);
			Target.HandRForwardDir = FVector(0.0f, -0.78f, -0.62f);
			Target.UpperArmLDir = FMath::Lerp(FVector(0.42f, -0.18f, -0.84f),
			                                  FVector(0.68f * AimFwd, -0.16f, -0.40f + AimUp * 0.45f), RaiseT);
			Target.LowerArmLDir = FMath::Lerp(FVector(0.84f, 0.30f, 0.32f),
			                                  FVector(0.64f * AimFwd, 0.44f, 0.63f + AimUp * 0.45f), RaiseT);
			Target.HandLThumbUp = FVector(AimFwd, 0.0f, AimUp);
		}
		else if (CachedAnimWeaponGroup == ECornucopiaAnimWeaponGroup::Slingshot)
		{
			// ARS-13 Slingshot: Y-frame raise -> elastic pull-back hold (NO sling whirl)
			const float DrawT = FMath::SmoothStep(0.0f, 1.0f, FMath::Clamp(CachedBowDrawAlpha, 0.0f, 1.0f));
			const float HoldJitter = (CachedRangedAnimState == ERangedAnimState::HoldOrAim)
			                             ? FMath::Sin(CachedRangedHoldTimeSeconds * 7.5f) * 0.015f
			                             : 0.0f;
			Target.SpineYawDeg = FMath::Lerp(18.0f, 28.0f, DrawT);
			Target.SpinePitchDeg = -AimPitchRad * 28.0f;
			Target.HeadYawDeg = -Target.SpineYawDeg * 0.85f;
			Target.ClavicleLReachDeg = -6.5f;
			Target.ClavicleRReachDeg = -8.0f * DrawT;
			Target.UpperArmLDir = FVector(0.95f * AimFwd, -0.08f, 0.14f + AimUp * 0.82f + HoldJitter);
			Target.LowerArmLDir = FVector(0.97f * AimFwd, 0.03f, 0.12f + AimUp * 0.82f);
			Target.HandLThumbUp = FVector(0.0f, 0.0f, 1.0f);

			const FVector StartUpperR(0.80f * AimFwd, 0.14f, 0.08f + AimUp * 0.70f);
			const FVector FullUpperR(0.18f * AimFwd, 0.84f, 0.08f + AimUp * 0.48f);
			const FVector StartLowerR(0.74f * AimFwd, -0.54f, 0.14f + AimUp * 0.70f);
			const FVector FullLowerR(0.46f * AimFwd, -0.80f, 0.34f + AimUp * 0.50f);
			Target.UpperArmRDir = FMath::Lerp(StartUpperR, FullUpperR, DrawT);
			Target.LowerArmRDir = FMath::Lerp(StartLowerR, FullLowerR, DrawT);
			Target.HandRForwardDir = FVector(0.95f * AimFwd, -0.24f, 0.06f + AimUp * 0.75f);
			Target.HandRThumbUp = FVector(0.15f, -0.25f, 0.95f);
		}
		else if (CachedAnimWeaponGroup == ECornucopiaAnimWeaponGroup::Sling)
		{
			// ARS-14 ImprovisedSling: accelerating overhead whirl
			const float SpinRate = FMath::Lerp(7.5f, 17.5f, CachedBowDrawAlpha);
			SlingSpinClock += ClampedDt * SpinRate;
			const float CosS = FMath::Cos(SlingSpinClock);
			const float SinS = FMath::Sin(SlingSpinClock);

			Target.SpineYawDeg = 22.0f;
			Target.SpinePitchDeg = -AimPitchRad * 25.0f;
			Target.UpperArmRDir = FVector(0.12f + 0.26f * CosS, 0.70f, 0.64f + 0.14f * SinS);
			Target.LowerArmRDir = FVector(0.52f * CosS, 0.34f + 0.34f * SinS, 0.76f);
			Target.HandRThumbUp = FVector(0.0f, 0.0f, 1.0f);
			Target.UpperArmLDir = FVector(0.78f * AimFwd, -0.36f, 0.25f + AimUp * 0.65f);
			Target.LowerArmLDir = FVector(0.86f * AimFwd, -0.18f, 0.22f + AimUp * 0.65f);
		}
		else
		{
			// ARS-11 RecurveBow: draw -> full-draw hold with subtle tension sway
			const float DrawT = FMath::SmoothStep(0.0f, 1.0f, FMath::Clamp(CachedBowDrawAlpha, 0.0f, 1.0f));
			const float HoldSway = (CachedRangedAnimState == ERangedAnimState::HoldOrAim)
			                           ? FMath::Sin(CachedRangedHoldTimeSeconds * 5.2f) * 0.012f
			                           : 0.0f;
			const float BreathPitchDeg = FMath::Sin(CachedRangedHoldTimeSeconds * 2.2f) * 0.65f;
			Target.SpineYawDeg = FMath::Lerp(24.0f, 36.0f, DrawT);
			Target.SpinePitchDeg = -FMath::Clamp(CachedAimPitch, -45.0f, 45.0f) * 0.42f + BreathPitchDeg;
			Target.HeadYawDeg = -Target.SpineYawDeg * 0.85f;
			Target.ClavicleLReachDeg = -7.5f; // Phase 5/6 validated bow-shoulder relaxation
			Target.ClavicleRReachDeg = -10.0f * DrawT;

			// Left bow arm straight forward toward target with upright riser
			Target.UpperArmLDir = FVector(0.96f * AimFwd, -0.08f, 0.12f + AimUp * 0.85f + HoldSway);
			Target.LowerArmLDir = FVector(0.98f * AimFwd, 0.04f, 0.10f + AimUp * 0.85f + HoldSway);
			Target.HandLThumbUp = FVector(0.0f, 0.0f, 1.0f);

			// Right draw arm starts at bowstring nock and draws smoothly straight back to right cheek/jawbone anchor
			const FVector StartUpperR(0.84f * AimFwd, 0.14f, 0.06f + AimUp * 0.72f);
			const FVector FullUpperR(0.20f * AimFwd, 0.88f, -0.04f + AimUp * 0.48f);
			const FVector StartLowerR(0.76f * AimFwd, -0.58f, 0.14f + AimUp * 0.72f);
			const FVector FullLowerR(0.46f * AimFwd, -0.82f, 0.24f + AimUp * 0.50f);

			Target.UpperArmRDir = FMath::Lerp(StartUpperR, FullUpperR, DrawT);
			Target.LowerArmRDir = FMath::Lerp(StartLowerR, FullLowerR, DrawT);
			Target.HandRForwardDir = FVector(0.95f * AimFwd, -0.26f, 0.06f + AimUp * 0.75f);
			Target.HandRThumbUp = FVector(0.15f, -0.25f, 0.95f);
		}
	}
	else if (CachedBowReleaseAlpha > KINDA_SMALL_NUMBER &&
	         (CachedAnimWeaponGroup == ECornucopiaAnimWeaponGroup::RecurveBow ||
	          CachedAnimWeaponGroup == ECornucopiaAnimWeaponGroup::Blowgun ||
	          CachedAnimWeaponGroup == ECornucopiaAnimWeaponGroup::Slingshot ||
	          CachedAnimWeaponGroup == ECornucopiaAnimWeaponGroup::Sling))
	{
		// Crisp ranged release snap (68.0f) -> recover while preserving CachedAimPitch
		PoseInterpSpeed = (CachedRangedAnimState == ERangedAnimState::ReleaseSnap) ? 68.0f : 28.0f;
		const float Rel = FMath::Clamp(CachedBowReleaseAlpha, 0.0f, 1.0f);
		const float AimPitchRad = FMath::DegreesToRadians(FMath::Clamp(CachedAimPitch, -55.0f, 55.0f));
		const float AimUp = FMath::Sin(AimPitchRad);
		const float AimFwd = FMath::Cos(AimPitchRad);
		if (CachedAnimWeaponGroup == ECornucopiaAnimWeaponGroup::Sling)
		{
			Target.SpineYawDeg = FMath::Lerp(Target.SpineYawDeg, -24.0f, Rel);
			Target.SpinePitchDeg = FMath::Lerp(Target.SpinePitchDeg, 16.0f - AimPitchRad * 20.0f, Rel);
			Target.UpperArmRDir =
			    FMath::Lerp(Target.UpperArmRDir, FVector(0.90f * AimFwd, -0.18f, -0.14f + AimUp * 0.55f), Rel);
			Target.LowerArmRDir =
			    FMath::Lerp(Target.LowerArmRDir, FVector(0.86f * AimFwd, -0.26f, -0.32f + AimUp * 0.55f), Rel);
		}
		else if (CachedAnimWeaponGroup == ECornucopiaAnimWeaponGroup::Blowgun)
		{
			// Crisp puff recoil: slight head/chest kick back while keeping tube steady on aim pitch
			Target.SpinePitchDeg = FMath::Lerp(Target.SpinePitchDeg, -AimPitchRad * 34.0f - 6.0f, Rel);
			Target.HeadPitchDeg =
			    FMath::Lerp(Target.HeadPitchDeg, FMath::Clamp(-CachedAimPitch * 0.45f - 4.0f, -24.0f, 24.0f), Rel);
			Target.UpperArmRDir =
			    FMath::Lerp(Target.UpperArmRDir, FVector(0.68f * AimFwd, 0.18f, 0.42f + AimUp * 0.55f), Rel);
			Target.LowerArmRDir =
			    FMath::Lerp(Target.LowerArmRDir, FVector(0.74f * AimFwd, -0.46f, 0.40f + AimUp * 0.55f), Rel);
			Target.UpperArmLDir =
			    FMath::Lerp(Target.UpperArmLDir, FVector(0.86f * AimFwd, -0.06f, 0.30f + AimUp * 0.65f), Rel);
			Target.LowerArmLDir =
			    FMath::Lerp(Target.LowerArmLDir, FVector(0.90f * AimFwd, 0.16f, 0.28f + AimUp * 0.65f), Rel);
		}
		else if (CachedAnimWeaponGroup == ECornucopiaAnimWeaponGroup::Slingshot)
		{
			// Snap release follow-through on slingshot pouch hand while preserving aim pitch
			Target.SpineYawDeg = FMath::Lerp(Target.SpineYawDeg, 20.0f, Rel);
			Target.SpinePitchDeg = FMath::Lerp(Target.SpinePitchDeg, -AimPitchRad * 28.0f, Rel);
			Target.UpperArmLDir =
			    FMath::Lerp(Target.UpperArmLDir, FVector(0.90f * AimFwd, -0.10f, 0.22f + AimUp * 0.80f), Rel);
			Target.LowerArmLDir =
			    FMath::Lerp(Target.LowerArmLDir, FVector(0.92f * AimFwd, 0.02f, 0.20f + AimUp * 0.80f), Rel);
			Target.UpperArmRDir = FMath::Lerp(Target.UpperArmRDir, FVector(0.42f, 0.64f, 0.22f + AimUp * 0.45f), Rel);
			Target.LowerArmRDir =
			    FMath::Lerp(Target.LowerArmRDir, FVector(0.68f * AimFwd, -0.58f, 0.20f + AimUp * 0.50f), Rel);
		}
		else
		{
			Target.SpineYawDeg = FMath::Lerp(Target.SpineYawDeg, 32.0f, Rel);
			Target.SpinePitchDeg =
			    FMath::Lerp(Target.SpinePitchDeg, -FMath::Clamp(CachedAimPitch, -45.0f, 45.0f) * 0.42f, Rel);
			Target.HeadYawDeg = -Target.SpineYawDeg * 0.65f * Rel;
			Target.UpperArmLDir =
			    FMath::Lerp(Target.UpperArmLDir, FVector(0.92f * AimFwd, -0.08f, 0.24f + AimUp * 0.85f), Rel);
			Target.LowerArmLDir =
			    FMath::Lerp(Target.LowerArmLDir, FVector(0.94f * AimFwd, 0.04f, 0.22f + AimUp * 0.85f), Rel);
			Target.HandLThumbUp = FVector(0.0f, 0.0f, 1.0f);
			// Draw hand snaps crisply back past cheek/ear in authentic archery follow-through
			Target.UpperArmRDir = FMath::Lerp(Target.UpperArmRDir, FVector(-0.44f, 0.82f, 0.28f + AimUp * 0.45f), Rel);
			Target.LowerArmRDir = FMath::Lerp(Target.LowerArmRDir, FVector(-0.18f, -0.76f, 0.36f + AimUp * 0.52f), Rel);
		}
	}
	else if (bCachedIsThrowing)
	{
		// Overhand spear / knife / stone throw windup -> forward snap follow-through
		PoseInterpSpeed = 30.0f;
		const float P = FMath::Clamp(CachedThrowProgress, 0.0f, 1.0f);
		if (P < 0.45f)
		{
			const float T = FMath::SmoothStep(0.0f, 0.45f, P);
			Target.SpineYawDeg = FMath::Lerp(Target.SpineYawDeg, 36.0f, T);
			Target.SpinePitchDeg = FMath::Lerp(Target.SpinePitchDeg, -10.0f, T);
			Target.UpperArmRDir = FMath::Lerp(Target.UpperArmRDir, FVector(-0.28f, 0.72f, 0.62f), T);
			Target.LowerArmRDir = FMath::Lerp(Target.LowerArmRDir, FVector(-0.35f, 0.36f, 0.86f), T);
			Target.UpperArmLDir = FMath::Lerp(Target.UpperArmLDir, FVector(0.84f, -0.24f, 0.18f), T);
			Target.LowerArmLDir = FMath::Lerp(Target.LowerArmLDir, FVector(0.86f, -0.10f, 0.22f), T);
		}
		else
		{
			const float T = FMath::SmoothStep(0.45f, 0.75f, P);
			const float Rec = FMath::SmoothStep(0.75f, 1.0f, P);
			const FVector FollowUpperR = FVector(0.92f, -0.12f, -0.16f);
			const FVector FollowLowerR = FVector(0.84f, -0.28f, -0.38f);
			Target.SpineYawDeg = FMath::Lerp(FMath::Lerp(36.0f, -24.0f, T), Target.SpineYawDeg, Rec);
			Target.SpinePitchDeg = FMath::Lerp(FMath::Lerp(-10.0f, 16.0f, T), Target.SpinePitchDeg, Rec);
			Target.UpperArmRDir =
			    FMath::Lerp(FMath::Lerp(FVector(-0.28f, 0.72f, 0.62f), FollowUpperR, T), Target.UpperArmRDir, Rec);
			Target.LowerArmRDir =
			    FMath::Lerp(FMath::Lerp(FVector(-0.35f, 0.36f, 0.86f), FollowLowerR, T), Target.LowerArmRDir, Rec);
		}
	}
	else if (bCachedIsAttacking && CachedMeleePhase != EMeleeAttackPhase::None)
	{
		// Clear Light & Heavy melee swing / thrust / chop driven directly by Startup / Active / Recovery phases
		PoseInterpSpeed = (CachedMeleePhase == EMeleeAttackPhase::Active) ? 80.0f : 26.0f;
		const float A = FMath::Clamp(CachedMeleePhaseAlpha, 0.0f, 1.0f);
		const float HeavyScale = bCachedIsHeavyAttack ? 1.32f : 1.0f;

		const FTributeProceduralPoseState ReadyPose = Target;
		FTributeProceduralPoseState WindupPose = ReadyPose;
		FTributeProceduralPoseState FollowPose = ReadyPose;

		switch (CachedSwingDirection)
		{
		case EMeleeSwingDirection::Thrust:
		{
			// Spear forward lunge thrust driving dead-straight through the crosshair aim line (zero off-axis drift)
			const float ThrustPitchRad = FMath::DegreesToRadians(FMath::Clamp(CachedAimPitch, -28.0f, 28.0f) * 0.72f);
			const float ThrustCos = FMath::Cos(ThrustPitchRad);
			const float ThrustSin = FMath::Sin(ThrustPitchRad);
			const FVector SpearLockDir(0.998f * ThrustCos, -0.048f, ThrustSin);

			WindupPose.SpineYawDeg = 10.0f * HeavyScale;
			WindupPose.SpinePitchDeg = -2.0f * HeavyScale;
			WindupPose.HeadYawDeg = -8.0f * HeavyScale;
			WindupPose.ClavicleRReachDeg = -10.0f;
			WindupPose.UpperArmRDir = FVector(-0.66f, 0.20f, -0.72f);
			WindupPose.LowerArmRDir = SpearLockDir;
			WindupPose.HandRForwardDir = SpearLockDir;
			WindupPose.HandRThumbUp = FVector(0.0f, 0.0f, 1.0f);
			WindupPose.UpperArmLDir = FVector(0.78f, 0.05f, -0.58f);
			WindupPose.LowerArmLDir = FVector(0.74f, 0.64f, 0.08f);

			FollowPose.SpineYawDeg = -6.0f * HeavyScale;
			FollowPose.SpinePitchDeg = 8.0f * HeavyScale;
			FollowPose.HeadYawDeg = 5.0f * HeavyScale;
			FollowPose.ClavicleRReachDeg = 14.0f;
			FollowPose.UpperArmRDir = FVector(0.992f * ThrustCos, -0.055f, 0.02f + ThrustSin);
			FollowPose.LowerArmRDir = SpearLockDir;
			FollowPose.HandRForwardDir = SpearLockDir;
			FollowPose.HandRThumbUp = FVector(0.0f, 0.0f, 1.0f);
			FollowPose.UpperArmLDir = FVector(0.28f, -0.30f, -0.91f);
			FollowPose.LowerArmLDir = FVector(0.68f, 0.56f, 0.12f);
			break;
		}

		case EMeleeSwingDirection::Overhead:
			// Heavy overhead chop / cleave with edge leading cleanly forward-down (no inverted wrist flip)
			WindupPose.SpinePitchDeg = -12.0f * HeavyScale;
			WindupPose.SpineYawDeg = 16.0f * HeavyScale;
			WindupPose.ClavicleRReachDeg = 14.0f;
			WindupPose.UpperArmRDir = FVector(0.28f, 0.36f, 0.88f);
			WindupPose.LowerArmRDir = FVector(-0.18f, 0.10f, 0.96f);
			WindupPose.HandRThumbUp = FVector(0.86f, -0.08f, 0.50f);
			WindupPose.UpperArmLDir = FVector(0.45f, -0.34f, 0.52f);
			WindupPose.LowerArmLDir = FVector(0.36f, 0.44f, 0.72f);

			FollowPose.SpinePitchDeg = 18.0f * HeavyScale;
			FollowPose.SpineYawDeg = -16.0f * HeavyScale;
			FollowPose.ClavicleRReachDeg = 16.0f;
			FollowPose.UpperArmRDir = FVector(0.86f, -0.14f, -0.42f);
			FollowPose.LowerArmRDir = FVector(0.76f, -0.24f, -0.58f);
			FollowPose.HandRThumbUp = FVector(0.42f, -0.12f, 0.90f);
			FollowPose.UpperArmLDir = FVector(-0.18f, -0.52f, -0.80f);
			FollowPose.LowerArmLDir = FVector(0.22f, -0.48f, -0.82f);
			break;

		case EMeleeSwingDirection::RightToLeft:
			// Natural right-handed forehand horizontal slash wide-right -> across-left
			WindupPose.SpineYawDeg = 28.0f * HeavyScale;
			WindupPose.SpinePitchDeg = 4.0f;
			WindupPose.UpperArmRDir = FVector(0.06f, 0.88f, 0.10f);
			WindupPose.LowerArmRDir = FVector(0.42f, 0.86f, 0.14f);
			WindupPose.HandRThumbUp = FVector(-0.18f, 0.12f, 0.97f);
			WindupPose.UpperArmLDir = FVector(0.62f, -0.22f, -0.72f);
			WindupPose.LowerArmLDir = FVector(0.80f, 0.42f, 0.22f);

			FollowPose.SpineYawDeg = -32.0f * HeavyScale;
			FollowPose.SpinePitchDeg = 11.0f * HeavyScale;
			FollowPose.ClavicleRReachDeg = 16.0f;
			FollowPose.UpperArmRDir = FVector(0.78f, -0.48f, -0.06f);
			FollowPose.LowerArmRDir = FVector(0.56f, -0.80f, -0.10f);
			FollowPose.HandRThumbUp = FVector(0.22f, -0.18f, 0.95f);
			FollowPose.UpperArmLDir = FVector(-0.26f, -0.58f, -0.74f);
			FollowPose.LowerArmLDir = FVector(0.12f, -0.52f, -0.78f);
			break;

		case EMeleeSwingDirection::LeftToRight:
		default:
			// Horizontal slash coiled-left -> explosive sweep right
			WindupPose.SpineYawDeg = -28.0f * HeavyScale;
			WindupPose.SpinePitchDeg = 6.0f;
			WindupPose.UpperArmRDir = FVector(0.68f, -0.56f, 0.16f);
			WindupPose.LowerArmRDir = FVector(0.56f, -0.78f, 0.20f);
			WindupPose.HandRThumbUp = FVector(0.20f, -0.25f, 0.94f);
			WindupPose.UpperArmLDir = FVector(0.28f, -0.55f, -0.76f);
			WindupPose.LowerArmLDir = FVector(0.55f, -0.28f, -0.68f);

			FollowPose.SpineYawDeg = 34.0f * HeavyScale;
			FollowPose.SpinePitchDeg = 11.0f * HeavyScale;
			FollowPose.ClavicleRReachDeg = 16.0f;
			FollowPose.UpperArmRDir = FVector(0.54f, 0.82f, 0.04f);
			FollowPose.LowerArmRDir = FVector(0.34f, 0.92f, -0.06f);
			FollowPose.HandRThumbUp = FVector(0.10f, 0.20f, 0.97f);
			FollowPose.UpperArmLDir = FVector(0.56f, -0.34f, -0.74f);
			FollowPose.LowerArmLDir = FVector(0.74f, 0.42f, 0.26f);
			break;
		}

		auto LerpPoseState = [](const FTributeProceduralPoseState& From, const FTributeProceduralPoseState& To,
		                        float T) -> FTributeProceduralPoseState
		{
			FTributeProceduralPoseState Out = From;
			Out.UpperArmRDir = FMath::Lerp(From.UpperArmRDir, To.UpperArmRDir, T).GetSafeNormal();
			Out.LowerArmRDir = FMath::Lerp(From.LowerArmRDir, To.LowerArmRDir, T).GetSafeNormal();
			if (!From.HandRForwardDir.IsNearlyZero() && !To.HandRForwardDir.IsNearlyZero())
			{
				Out.HandRForwardDir = FMath::Lerp(From.HandRForwardDir, To.HandRForwardDir, T).GetSafeNormal();
			}
			else
			{
				Out.HandRForwardDir = To.HandRForwardDir;
			}
			Out.HandRThumbUp = FMath::Lerp(From.HandRThumbUp, To.HandRThumbUp, T).GetSafeNormal();
			Out.UpperArmLDir = FMath::Lerp(From.UpperArmLDir, To.UpperArmLDir, T).GetSafeNormal();
			Out.LowerArmLDir = FMath::Lerp(From.LowerArmLDir, To.LowerArmLDir, T).GetSafeNormal();
			Out.HandLThumbUp = FMath::Lerp(From.HandLThumbUp, To.HandLThumbUp, T).GetSafeNormal();
			Out.SpinePitchDeg = FMath::Lerp(From.SpinePitchDeg, To.SpinePitchDeg, T);
			Out.SpineYawDeg = FMath::Lerp(From.SpineYawDeg, To.SpineYawDeg, T);
			Out.SpineRollDeg = FMath::Lerp(From.SpineRollDeg, To.SpineRollDeg, T);
			Out.HeadYawDeg = FMath::Lerp(From.HeadYawDeg, To.HeadYawDeg, T);
			Out.ClavicleRReachDeg = FMath::Lerp(From.ClavicleRReachDeg, To.ClavicleRReachDeg, T);
			Out.ClavicleLReachDeg = FMath::Lerp(From.ClavicleLReachDeg, To.ClavicleLReachDeg, T);
			return Out;
		};

		if (CachedMeleePhase == EMeleeAttackPhase::Startup)
		{
			const float T = FMath::InterpEaseOut(0.0f, 1.0f, A, 1.8f);
			Target = LerpPoseState(ReadyPose, WindupPose, T);
			Target.MeleeLungeForwardCm = FMath::Lerp(0.0f, -3.0f * HeavyScale, T);
		}
		else if (CachedMeleePhase == EMeleeAttackPhase::Active)
		{
			const float T = FMath::SmoothStep(0.0f, 1.0f, A);
			Target = LerpPoseState(WindupPose, FollowPose, T);
			Target.MeleeLungeForwardCm = FMath::Lerp(-3.0f * HeavyScale, 8.5f * HeavyScale, T);
		}
		else
		{
			// Recovery: brief impact linger then smooth return to ready stance
			const float T = FMath::SmoothStep(0.12f, 1.0f, A);
			Target = LerpPoseState(FollowPose, ReadyPose, T);
			Target.MeleeLungeForwardCm = FMath::Lerp(8.5f * HeavyScale, 0.0f, T);
		}
		Target.CrouchAlpha = ReadyPose.CrouchAlpha;
		Target.SlideAlpha = ReadyPose.SlideAlpha;
		Target.AirAlpha = ReadyPose.AirAlpha;
	}

	// 3b. Apply subtle crisp combat recoil kickback on hit/block/parry/shot release
	if (CachedRecoilAlpha > KINDA_SMALL_NUMBER)
	{
		Target.SpinePitchDeg -= CachedRecoilAlpha * 7.5f;
		Target.HeadPitchDeg += CachedRecoilAlpha * 3.5f;
		PoseInterpSpeed = FMath::Max(PoseInterpSpeed, 48.0f);
	}

	// 4. Smoothly interpolate CurrentPoseState toward Target so all transitions are fluid & pop-free
	CurrentPoseState.UpperArmRDir =
	    SmoothDirInterp(CurrentPoseState.UpperArmRDir, Target.UpperArmRDir, ClampedDt, PoseInterpSpeed);
	CurrentPoseState.LowerArmRDir =
	    SmoothDirInterp(CurrentPoseState.LowerArmRDir, Target.LowerArmRDir, ClampedDt, PoseInterpSpeed);
	if (!Target.HandRForwardDir.IsNearlyZero())
	{
		CurrentPoseState.HandRForwardDir =
		    CurrentPoseState.HandRForwardDir.IsNearlyZero()
		        ? Target.HandRForwardDir.GetSafeNormal()
		        : SmoothDirInterp(CurrentPoseState.HandRForwardDir, Target.HandRForwardDir, ClampedDt,
		                          FMath::Max(PoseInterpSpeed, 28.0f));
	}
	else
	{
		CurrentPoseState.HandRForwardDir = FVector::ZeroVector;
	}
	CurrentPoseState.HandRThumbUp =
	    SmoothDirInterp(CurrentPoseState.HandRThumbUp, Target.HandRThumbUp, ClampedDt, PoseInterpSpeed);
	CurrentPoseState.UpperArmLDir =
	    SmoothDirInterp(CurrentPoseState.UpperArmLDir, Target.UpperArmLDir, ClampedDt, PoseInterpSpeed);
	CurrentPoseState.LowerArmLDir =
	    SmoothDirInterp(CurrentPoseState.LowerArmLDir, Target.LowerArmLDir, ClampedDt, PoseInterpSpeed);
	CurrentPoseState.HandLThumbUp =
	    SmoothDirInterp(CurrentPoseState.HandLThumbUp, Target.HandLThumbUp, ClampedDt, PoseInterpSpeed);

	CurrentPoseState.SpinePitchDeg =
	    FMath::FInterpTo(CurrentPoseState.SpinePitchDeg, Target.SpinePitchDeg, ClampedDt, PoseInterpSpeed);
	CurrentPoseState.SpineYawDeg =
	    FMath::FInterpTo(CurrentPoseState.SpineYawDeg, Target.SpineYawDeg, ClampedDt, PoseInterpSpeed);
	CurrentPoseState.SpineRollDeg =
	    FMath::FInterpTo(CurrentPoseState.SpineRollDeg, Target.SpineRollDeg, ClampedDt, PoseInterpSpeed);
	CurrentPoseState.HeadPitchDeg =
	    FMath::FInterpTo(CurrentPoseState.HeadPitchDeg, Target.HeadPitchDeg, ClampedDt, PoseInterpSpeed);
	CurrentPoseState.HeadYawDeg =
	    FMath::FInterpTo(CurrentPoseState.HeadYawDeg, Target.HeadYawDeg, ClampedDt, PoseInterpSpeed);
	CurrentPoseState.ClavicleRReachDeg =
	    FMath::FInterpTo(CurrentPoseState.ClavicleRReachDeg, Target.ClavicleRReachDeg, ClampedDt, PoseInterpSpeed);
	CurrentPoseState.ClavicleLReachDeg =
	    FMath::FInterpTo(CurrentPoseState.ClavicleLReachDeg, Target.ClavicleLReachDeg, ClampedDt, PoseInterpSpeed);

	CurrentPoseState.CrouchAlpha = FMath::FInterpTo(CurrentPoseState.CrouchAlpha, Target.CrouchAlpha, ClampedDt, 14.0f);
	CurrentPoseState.SlideAlpha = FMath::FInterpTo(CurrentPoseState.SlideAlpha, Target.SlideAlpha, ClampedDt, 16.0f);
	CurrentPoseState.AirAlpha = FMath::FInterpTo(CurrentPoseState.AirAlpha, Target.AirAlpha, ClampedDt, 12.0f);

	const float TargetLocoAlpha = (bCachedHasVelocity && !bCachedIsSliding && !bCachedIsFalling) ? 1.0f : 0.0f;
	CurrentPoseState.LocomotionBlendAlpha =
	    FMath::FInterpTo(CurrentPoseState.LocomotionBlendAlpha, TargetLocoAlpha, ClampedDt, 10.0f);
	CurrentPoseState.MeleeLungeForwardCm =
	    FMath::FInterpTo(CurrentPoseState.MeleeLungeForwardCm, Target.MeleeLungeForwardCm, ClampedDt, 18.0f);

	const bool bHasRightWeapon = (CachedAnimWeaponGroup != ECornucopiaAnimWeaponGroup::Unarmed &&
	                              CachedAnimWeaponGroup != ECornucopiaAnimWeaponGroup::RecurveBow &&
	                              CachedAnimWeaponGroup != ECornucopiaAnimWeaponGroup::Slingshot);
	const bool bHasLeftWeapon = (CachedAnimWeaponGroup == ECornucopiaAnimWeaponGroup::RecurveBow ||
	                             CachedAnimWeaponGroup == ECornucopiaAnimWeaponGroup::Slingshot ||
	                             CachedAnimWeaponGroup == ECornucopiaAnimWeaponGroup::Polearm ||
	                             CachedAnimWeaponGroup == ECornucopiaAnimWeaponGroup::HeavyMelee ||
	                             CachedAnimWeaponGroup == ECornucopiaAnimWeaponGroup::Blowgun);
	const float TargetRightGrip = bHasRightWeapon ? 0.92f : (CachedBowDrawAlpha > 0.05f ? 0.72f : 0.18f);
	const float TargetLeftGrip = bHasLeftWeapon ? 0.90f : 0.18f;
	CurrentPoseState.RightHandGripAlpha =
	    FMath::FInterpTo(CurrentPoseState.RightHandGripAlpha, TargetRightGrip, ClampedDt, 14.0f);
	CurrentPoseState.LeftHandGripAlpha =
	    FMath::FInterpTo(CurrentPoseState.LeftHandGripAlpha, TargetLeftGrip, ClampedDt, 14.0f);
}

bool FTributeAnimInstanceProxy::Evaluate(FPoseContext& Output)
{
	// 1. If a Blueprint subclass (e.g. GASP PoseSearch AnimBP) provides an AnimGraph root node, let UE evaluate it.
	if (GetRootNode() != nullptr)
	{
		return false;
	}

	UAnimSequenceBase* IdleSeq = FallbackIdleSequence.Get();
	UAnimSequenceBase* LocoSeq = FallbackLocomotionSequence.Get();
	if (!IdleSeq || !IdleSeq->GetSkeleton() || !GetSkeleton() || GetSkeleton() != IdleSeq->GetSkeleton())
	{
		return false;
	}

	const float LocoAlpha = (LocoSeq && LocoSeq->GetSkeleton() == GetSkeleton())
	                            ? FMath::Clamp(CurrentPoseState.LocomotionBlendAlpha, 0.0f, 1.0f)
	                            : 0.0f;
	const float IdleLen = FMath::Max(IdleSeq->GetPlayLength(), 0.01f);
	const float IdleTime = FMath::Fmod(FMath::Max(0.0f, FallbackEvalTime), IdleLen);

	if (LocoAlpha <= KINDA_SMALL_NUMBER)
	{
		FAnimationPoseData PoseData(Output);
		IdleSeq->GetAnimationPose(PoseData, FAnimExtractContext(static_cast<double>(IdleTime), false));
	}
	else if (LocoAlpha >= 1.0f - KINDA_SMALL_NUMBER)
	{
		const float LocoLen = FMath::Max(LocoSeq->GetPlayLength(), 0.01f);
		const float LocoTime = FMath::Fmod(FMath::Max(0.0f, FallbackEvalTime), LocoLen);
		FAnimationPoseData PoseData(Output);
		LocoSeq->GetAnimationPose(PoseData, FAnimExtractContext(static_cast<double>(LocoTime), false));
	}
	else
	{
		FAnimationPoseData IdlePoseData(Output);
		IdleSeq->GetAnimationPose(IdlePoseData, FAnimExtractContext(static_cast<double>(IdleTime), false));

		FPoseContext LocoContext(Output);
		const float LocoLen = FMath::Max(LocoSeq->GetPlayLength(), 0.01f);
		const float LocoTime = FMath::Fmod(FMath::Max(0.0f, FallbackEvalTime), LocoLen);
		FAnimationPoseData LocoPoseData(LocoContext);
		LocoSeq->GetAnimationPose(LocoPoseData, FAnimExtractContext(static_cast<double>(LocoTime), false));

		for (const FCompactPoseBoneIndex BoneIdx : Output.Pose.ForEachBoneIndex())
		{
			Output.Pose[BoneIdx].BlendWith(LocoContext.Pose[BoneIdx], LocoAlpha);
		}
	}

	// 2. Check if any external FTributeWeaponMontages / combat montage is actively playing on DefaultSlot or
	//    UpperBody. When hydrated montages play, they automatically override the procedural fallback poses!
	float DefaultSlotWeight = 0.0f;
	float DefaultSourceWeight = 1.0f;
	float DefaultTotalWeight = 0.0f;
	float UpperSlotWeight = 0.0f;
	float UpperSourceWeight = 1.0f;
	float UpperTotalWeight = 0.0f;
	const FName UpperBodySlotName(TEXT("UpperBody"));
	if (bCachedHasActiveMontage && GetMontageEvaluationData().Num() > 0)
	{
		GetSlotWeight(FAnimSlotGroup::DefaultSlotName, DefaultSlotWeight, DefaultSourceWeight, DefaultTotalWeight);
		GetSlotWeight(UpperBodySlotName, UpperSlotWeight, UpperSourceWeight, UpperTotalWeight);
	}

	const float MaxSlotWeight = FMath::Max(DefaultSlotWeight, UpperSlotWeight);
	const float ProceduralWeight = FMath::Clamp(1.0f - MaxSlotWeight, 0.0f, 1.0f);
	if (ProceduralWeight > KINDA_SMALL_NUMBER && !bCachedIsDead)
	{
		ApplyProceduralPoseOverrides(Output, ProceduralWeight);
	}

	if (DefaultSlotWeight > KINDA_SMALL_NUMBER)
	{
		FPoseContext SourceContext(Output);
		SourceContext.Pose.CopyBonesFrom(Output.Pose);
		SourceContext.Curve.CopyFrom(Output.Curve);
		SourceContext.CustomAttributes.CopyFrom(Output.CustomAttributes);

		FAnimationPoseData SourcePoseData(SourceContext);
		FAnimationPoseData BlendedPoseData(Output);
		SlotEvaluatePose(FAnimSlotGroup::DefaultSlotName, SourcePoseData, DefaultSourceWeight, BlendedPoseData,
		                 DefaultSlotWeight, DefaultTotalWeight);
	}

	if (UpperSlotWeight > KINDA_SMALL_NUMBER)
	{
		FPoseContext SourceContext(Output);
		SourceContext.Pose.CopyBonesFrom(Output.Pose);
		SourceContext.Curve.CopyFrom(Output.Curve);
		SourceContext.CustomAttributes.CopyFrom(Output.CustomAttributes);

		FAnimationPoseData SourcePoseData(SourceContext);
		FAnimationPoseData BlendedPoseData(Output);
		SlotEvaluatePose(UpperBodySlotName, SourcePoseData, UpperSourceWeight, BlendedPoseData, UpperSlotWeight,
		                 UpperTotalWeight);
	}

	Output.Pose.NormalizeRotations();
	return true;
}

void FTributeAnimInstanceProxy::ApplyProceduralPoseOverrides(FPoseContext& Output, float ProceduralWeight) const
{
	const FBoneContainer& BoneContainer = Output.Pose.GetBoneContainer();
	if (!BoneContainer.IsValid())
	{
		return;
	}

	const FCompactPoseBoneIndex PelvisIdx = ResolveCompactBoneIndex(BoneContainer, FName(TEXT("pelvis")));
	const FCompactPoseBoneIndex Spine01Idx = ResolveCompactBoneIndex(BoneContainer, FName(TEXT("spine_01")));
	const FCompactPoseBoneIndex Spine02Idx = ResolveCompactBoneIndex(BoneContainer, FName(TEXT("spine_02")));
	const FCompactPoseBoneIndex Spine03Idx = ResolveCompactBoneIndex(BoneContainer, FName(TEXT("spine_03")));
	const FCompactPoseBoneIndex NeckIdx = ResolveCompactBoneIndex(BoneContainer, FName(TEXT("neck_01")));
	const FCompactPoseBoneIndex HeadIdx = ResolveCompactBoneIndex(BoneContainer, FName(TEXT("head")));

	const FCompactPoseBoneIndex ClavicleLIdx = ResolveCompactBoneIndex(BoneContainer, FName(TEXT("clavicle_l")));
	const FCompactPoseBoneIndex UpperArmLIdx = ResolveCompactBoneIndex(BoneContainer, FName(TEXT("upperarm_l")));
	const FCompactPoseBoneIndex UpperTwistLIdx =
	    ResolveCompactBoneIndex(BoneContainer, FName(TEXT("upperarm_twist_01_l")));
	const FCompactPoseBoneIndex LowerArmLIdx = ResolveCompactBoneIndex(BoneContainer, FName(TEXT("lowerarm_l")));
	const FCompactPoseBoneIndex LowerTwistLIdx =
	    ResolveCompactBoneIndex(BoneContainer, FName(TEXT("lowerarm_twist_01_l")));
	const FCompactPoseBoneIndex HandLIdx = ResolveCompactBoneIndex(BoneContainer, FName(TEXT("hand_l")));

	const FCompactPoseBoneIndex ClavicleRIdx = ResolveCompactBoneIndex(BoneContainer, FName(TEXT("clavicle_r")));
	const FCompactPoseBoneIndex UpperArmRIdx = ResolveCompactBoneIndex(BoneContainer, FName(TEXT("upperarm_r")));
	const FCompactPoseBoneIndex UpperTwistRIdx =
	    ResolveCompactBoneIndex(BoneContainer, FName(TEXT("upperarm_twist_01_r")));
	const FCompactPoseBoneIndex LowerArmRIdx = ResolveCompactBoneIndex(BoneContainer, FName(TEXT("lowerarm_r")));
	const FCompactPoseBoneIndex LowerTwistRIdx =
	    ResolveCompactBoneIndex(BoneContainer, FName(TEXT("lowerarm_twist_01_r")));
	const FCompactPoseBoneIndex HandRIdx = ResolveCompactBoneIndex(BoneContainer, FName(TEXT("hand_r")));

	const FCompactPoseBoneIndex ThighLIdx = ResolveCompactBoneIndex(BoneContainer, FName(TEXT("thigh_l")));
	const FCompactPoseBoneIndex CalfLIdx = ResolveCompactBoneIndex(BoneContainer, FName(TEXT("calf_l")));
	const FCompactPoseBoneIndex FootLIdx = ResolveCompactBoneIndex(BoneContainer, FName(TEXT("foot_l")));
	const FCompactPoseBoneIndex ThighRIdx = ResolveCompactBoneIndex(BoneContainer, FName(TEXT("thigh_r")));
	const FCompactPoseBoneIndex CalfRIdx = ResolveCompactBoneIndex(BoneContainer, FName(TEXT("calf_r")));
	const FCompactPoseBoneIndex FootRIdx = ResolveCompactBoneIndex(BoneContainer, FName(TEXT("foot_r")));

	if (UpperArmLIdx == INDEX_NONE || UpperArmRIdx == INDEX_NONE || LowerArmLIdx == INDEX_NONE ||
	    LowerArmRIdx == INDEX_NONE || HandLIdx == INDEX_NONE || HandRIdx == INDEX_NONE)
	{
		return;
	}

	// Preserve original pose when partially blending out for an external montage
	FCompactPose OriginalPose;
	if (ProceduralWeight < 1.0f - KINDA_SMALL_NUMBER)
	{
		OriginalPose.CopyBonesFrom(Output.Pose);
	}

	// Step A: Neutralize TutorialTPP's baked rifle-aim upper-body pose by resetting the arm chains (and softly
	// straightening spine twist) to the skeleton's neutral RefPose before applying Component-Space procedural poses.
	auto ResetBoneToRef = [&Output](FCompactPoseBoneIndex Idx)
	{
		if (Idx != INDEX_NONE && Output.Pose.IsValidIndex(Idx))
		{
			Output.Pose[Idx] = Output.Pose.GetRefPose(Idx);
		}
	};

	auto BlendBoneTowardRef = [&Output](FCompactPoseBoneIndex Idx, float Alpha)
	{
		if (Idx != INDEX_NONE && Output.Pose.IsValidIndex(Idx))
		{
			Output.Pose[Idx].BlendWith(Output.Pose.GetRefPose(Idx), Alpha);
		}
	};

	// Strongly neutralize Tutorial_Idle / Tutorial_Walk_Fwd's baked rifle-aim torso twist while preserving stride bob
	BlendBoneTowardRef(Spine01Idx, 0.88f);
	BlendBoneTowardRef(Spine02Idx, 0.94f);
	BlendBoneTowardRef(Spine03Idx, 0.96f);
	BlendBoneTowardRef(NeckIdx, 0.92f);
	BlendBoneTowardRef(HeadIdx, 0.92f);

	// Fully clear rifle-hold arm rotations on both arms
	ResetBoneToRef(ClavicleLIdx);
	ResetBoneToRef(UpperArmLIdx);
	ResetBoneToRef(UpperTwistLIdx);
	ResetBoneToRef(LowerArmLIdx);
	ResetBoneToRef(LowerTwistLIdx);
	ResetBoneToRef(HandLIdx);

	ResetBoneToRef(ClavicleRIdx);
	ResetBoneToRef(UpperArmRIdx);
	ResetBoneToRef(UpperTwistRIdx);
	ResetBoneToRef(LowerArmRIdx);
	ResetBoneToRef(LowerTwistRIdx);
	ResetBoneToRef(HandRIdx);

	// Step B: Derive canonical Component-Space basis from the symmetric RefPose (NOT the baked rifle-twisted pose!)
	// so Actor Forward (+X) always maps cleanly to MeshForward with 0.0 deg rightward drift.
	FCompactPose RefPose;
	RefPose.ResetToRefPose(BoneContainer);
	FCSPose<FCompactPose> RefCSPose;
	RefCSPose.InitPose(RefPose);

	const FVector RefShoulderL = RefCSPose.GetComponentSpaceTransform(UpperArmLIdx).GetLocation();
	const FVector RefShoulderR = RefCSPose.GetComponentSpaceTransform(UpperArmRIdx).GetLocation();
	const FVector MeshUp = FVector::UpVector;
	FVector MeshRight = (RefShoulderR - RefShoulderL).GetSafeNormal2D();
	if (MeshRight.IsNearlyZero())
	{
		MeshRight = FVector(-1.0f, 0.0f, 0.0f);
	}
	const FVector MeshForward = FVector::CrossProduct(MeshRight, MeshUp).GetSafeNormal();

	auto CharToMeshCS = [&MeshForward, &MeshRight, &MeshUp](const FVector& CharVec) -> FVector
	{ return (MeshForward * CharVec.X + MeshRight * CharVec.Y + MeshUp * CharVec.Z).GetSafeNormal(); };

	auto ComputeYawCorrectionToMeshRightRad = [&MeshRight, &MeshUp](const FVector& CurrentRight2D) -> float
	{
		const FVector NormCurr = CurrentRight2D.GetSafeNormal2D();
		if (NormCurr.IsNearlyZero())
		{
			return 0.0f;
		}
		const float SinA = static_cast<float>(FVector::DotProduct(FVector::CrossProduct(NormCurr, MeshRight), MeshUp));
		const float CosA = static_cast<float>(FVector::DotProduct(NormCurr, MeshRight));
		return FMath::Atan2(SinA, CosA);
	};

	FCSPose<FCompactPose> CSPose;
	CSPose.InitPose(Output.Pose);

	// Remove residual baked rifle-stance pelvis & shoulder yaw from Tutorial_Idle / Tutorial_Walk_Fwd so idle, walk,
	// jog, sprint, and all melee ready stances face dead-straight along movement/aim direction.
	if (PelvisIdx != INDEX_NONE && ThighLIdx != INDEX_NONE && ThighRIdx != INDEX_NONE)
	{
		const FVector ThighL = CSPose.GetComponentSpaceTransform(ThighLIdx).GetLocation();
		const FVector ThighR = CSPose.GetComponentSpaceTransform(ThighRIdx).GetLocation();
		const float HipCorrectionRad = ComputeYawCorrectionToMeshRightRad(ThighR - ThighL);
		const float PelvisWeight = bCachedHasVelocity ? 0.72f : 0.92f;
		const float MaxCorrectionRad = FMath::DegreesToRadians(bCachedHasVelocity ? 24.0f : 40.0f);
		const float AppliedPelvisRad =
		    FMath::Clamp(HipCorrectionRad * PelvisWeight, -MaxCorrectionRad, MaxCorrectionRad);
		if (FMath::Abs(AppliedPelvisRad) > 0.005f)
		{
			ApplyCSBoneDeltaRotation(CSPose, PelvisIdx, FQuat(MeshUp, AppliedPelvisRad));
		}
	}

	// Zero out any remaining torso shoulder-line yaw error across spine_01..03 before applying procedural yaw
	{
		const FVector CurrShoulderL = CSPose.GetComponentSpaceTransform(UpperArmLIdx).GetLocation();
		const FVector CurrShoulderR = CSPose.GetComponentSpaceTransform(UpperArmRIdx).GetLocation();
		const float ShoulderCorrectionRad = ComputeYawCorrectionToMeshRightRad(CurrShoulderR - CurrShoulderL);
		if (FMath::Abs(ShoulderCorrectionRad) > 0.004f)
		{
			const FCompactPoseBoneIndex CorrSpineBones[3] = {Spine01Idx, Spine02Idx, Spine03Idx};
			const float CorrWeights[3] = {0.28f, 0.36f, 0.36f};
			for (int32 i = 0; i < 3; ++i)
			{
				ApplyCSBoneDeltaRotation(CSPose, CorrSpineBones[i],
				                         FQuat(MeshUp, ShoulderCorrectionRad * CorrWeights[i]));
			}
		}
	}

	// Step C0: Narrow idle stance legs by 6 deg adduction + foot counter-roll so idle doesn't look A-posed
	const float IdleNarrowAlpha =
	    (1.0f - CurrentPoseState.LocomotionBlendAlpha) *
	    (1.0f - FMath::Max3(CurrentPoseState.CrouchAlpha, CurrentPoseState.SlideAlpha, CurrentPoseState.AirAlpha));
	if (IdleNarrowAlpha > 0.05f && ThighLIdx != INDEX_NONE && ThighRIdx != INDEX_NONE)
	{
		const float AdductRad = FMath::DegreesToRadians(6.0f * IdleNarrowAlpha);
		ApplyCSBoneDeltaRotation(CSPose, ThighLIdx, FQuat(MeshForward, AdductRad));
		ApplyCSBoneDeltaRotation(CSPose, ThighRIdx, FQuat(MeshForward, -AdductRad));
		if (FootLIdx != INDEX_NONE)
		{
			ApplyCSBoneDeltaRotation(CSPose, FootLIdx, FQuat(MeshForward, -AdductRad));
		}
		if (FootRIdx != INDEX_NONE)
		{
			ApplyCSBoneDeltaRotation(CSPose, FootRIdx, FQuat(MeshForward, AdductRad));
		}
	}

	// Step C0b: Subtle pelvis forward lunge during melee swings
	if (FMath::Abs(CurrentPoseState.MeleeLungeForwardCm) > 0.1f && PelvisIdx != INDEX_NONE &&
	    Output.Pose.IsValidIndex(PelvisIdx))
	{
		FTransform PelvisCS = CSPose.GetComponentSpaceTransform(PelvisIdx);
		PelvisCS.AddToTranslation(MeshForward * CurrentPoseState.MeleeLungeForwardCm);
		const FBoneTransform PelvisUpdate(PelvisIdx, PelvisCS);
		CSPose.SafeSetCSBoneTransforms(MakeArrayView(&PelvisUpdate, 1));
	}

	// Step C: Apply grounded lower-body posture for Crouch, Slide, and Airborne Jump/Fall
	const float PostureBlend =
	    FMath::Max3(CurrentPoseState.CrouchAlpha, CurrentPoseState.SlideAlpha, CurrentPoseState.AirAlpha);
	if (PostureBlend > KINDA_SMALL_NUMBER && PelvisIdx != INDEX_NONE && Output.Pose.IsValidIndex(PelvisIdx))
	{
		const float PelvisDropCm = CurrentPoseState.CrouchAlpha * 20.0f + CurrentPoseState.SlideAlpha * 38.0f;
		if (PelvisDropCm > KINDA_SMALL_NUMBER)
		{
			FTransform PelvisCS = CSPose.GetComponentSpaceTransform(PelvisIdx);
			PelvisCS.AddToTranslation(FVector(0.0f, 0.0f, -PelvisDropCm));
			const FBoneTransform PelvisUpdate(PelvisIdx, PelvisCS);
			CSPose.SafeSetCSBoneTransforms(MakeArrayView(&PelvisUpdate, 1));
		}

		// Crouch / Slide / Air knee & hip flexion in Component Space (around MeshRight: +Angle swings limb forward)
		const float ThighRPitch = CurrentPoseState.CrouchAlpha * 40.0f + CurrentPoseState.SlideAlpha * 68.0f +
		                          CurrentPoseState.AirAlpha * 24.0f;
		const float CalfRPitch = CurrentPoseState.CrouchAlpha * -60.0f + CurrentPoseState.SlideAlpha * -14.0f +
		                         CurrentPoseState.AirAlpha * -40.0f;
		const float ThighLPitch = CurrentPoseState.CrouchAlpha * 38.0f + CurrentPoseState.SlideAlpha * 30.0f +
		                          CurrentPoseState.AirAlpha * 16.0f;
		const float CalfLPitch = CurrentPoseState.CrouchAlpha * -58.0f + CurrentPoseState.SlideAlpha * -86.0f +
		                         CurrentPoseState.AirAlpha * -30.0f;

		if (FMath::Abs(ThighRPitch) > 0.5f)
		{
			ApplyCSBoneDeltaRotation(CSPose, ThighRIdx, FQuat(MeshRight, FMath::DegreesToRadians(-ThighRPitch)));
		}
		if (FMath::Abs(CalfRPitch) > 0.5f)
		{
			ApplyCSBoneDeltaRotation(CSPose, CalfRIdx, FQuat(MeshRight, FMath::DegreesToRadians(-CalfRPitch)));
		}
		if (FMath::Abs(ThighLPitch) > 0.5f)
		{
			ApplyCSBoneDeltaRotation(CSPose, ThighLIdx, FQuat(MeshRight, FMath::DegreesToRadians(-ThighLPitch)));
		}
		if (FMath::Abs(CalfLPitch) > 0.5f)
		{
			ApplyCSBoneDeltaRotation(CSPose, CalfLIdx, FQuat(MeshRight, FMath::DegreesToRadians(-CalfLPitch)));
		}
		// Keep feet grounded flat against the floor during crouch
		if (CurrentPoseState.CrouchAlpha > 0.05f)
		{
			const float FootCounterDeg = CurrentPoseState.CrouchAlpha * 18.0f;
			ApplyCSBoneDeltaRotation(CSPose, FootRIdx, FQuat(MeshRight, FMath::DegreesToRadians(-FootCounterDeg)));
			ApplyCSBoneDeltaRotation(CSPose, FootLIdx, FQuat(MeshRight, FMath::DegreesToRadians(-FootCounterDeg)));
		}
	}

	// Step D: Distribute Spine Pitch / Yaw / Roll naturally across spine_01 -> spine_02 -> spine_03
	auto MakeCharEulerQuat = [&MeshForward, &MeshRight, &MeshUp](float PitchDeg, float YawDeg, float RollDeg) -> FQuat
	{
		const FQuat QYaw(MeshUp, FMath::DegreesToRadians(YawDeg));
		const FQuat QPitch(MeshRight, FMath::DegreesToRadians(PitchDeg));
		const FQuat QRoll(MeshForward, FMath::DegreesToRadians(RollDeg));
		return (QYaw * QPitch * QRoll).GetNormalized();
	};

	const FCompactPoseBoneIndex SpineBones[3] = {Spine01Idx, Spine02Idx, Spine03Idx};
	const float SpineWeights[3] = {0.28f, 0.36f, 0.36f};
	for (int32 i = 0; i < 3; ++i)
	{
		const FQuat SpineDelta = MakeCharEulerQuat(CurrentPoseState.SpinePitchDeg * SpineWeights[i],
		                                           CurrentPoseState.SpineYawDeg * SpineWeights[i],
		                                           CurrentPoseState.SpineRollDeg * SpineWeights[i]);
		ApplyCSBoneDeltaRotation(CSPose, SpineBones[i], SpineDelta);
	}

	// Counter-rotate head gently so gaze stays focused forward during bow draw, combat twist, or crouch
	if (FMath::Abs(CurrentPoseState.HeadPitchDeg) > 0.25f || FMath::Abs(CurrentPoseState.HeadYawDeg) > 0.25f)
	{
		ApplyCSBoneDeltaRotation(CSPose, HeadIdx,
		                         MakeCharEulerQuat(CurrentPoseState.HeadPitchDeg, CurrentPoseState.HeadYawDeg, 0.0f));
	}

	// Step E: Clavicle reach / recoil offsets
	if (FMath::Abs(CurrentPoseState.ClavicleRReachDeg) > 0.25f)
	{
		ApplyCSBoneDeltaRotation(CSPose, ClavicleRIdx,
		                         FQuat(MeshUp, FMath::DegreesToRadians(-CurrentPoseState.ClavicleRReachDeg)));
	}
	if (FMath::Abs(CurrentPoseState.ClavicleLReachDeg) > 0.25f)
	{
		ApplyCSBoneDeltaRotation(CSPose, ClavicleLIdx,
		                         FQuat(MeshUp, FMath::DegreesToRadians(CurrentPoseState.ClavicleLReachDeg)));
	}

	// Step F: Align Right Arm (upperarm_r -> lowerarm_r -> hand_r) in Component Space
	// On UE Mannequin right arm, lowerarm_r -Y matches hand_r +Z (thumb/grip-top); align forearm & hand cleanly!
	const FVector UpperR_CS = CharToMeshCS(CurrentPoseState.UpperArmRDir);
	const FVector LowerR_CS = CharToMeshCS(CurrentPoseState.LowerArmRDir);
	const FVector ThumbR_CS = CharToMeshCS(CurrentPoseState.HandRThumbUp);
	const FVector NegThumbR_CS = -ThumbR_CS;
	AlignLimbSegmentCS(CSPose, UpperArmRIdx, LowerArmRIdx, UpperR_CS);
	AlignLimbSegmentCS(CSPose, LowerArmRIdx, HandRIdx, LowerR_CS, &NegThumbR_CS, EAxis::Y);

	// Align hand_r forward (-X) and thumb (+Z) axes cleanly so attached weapons (especially Spear thrusts) stay
	// locked straight along the forward aim line without inheriting UE Mannequin RefPose wrist cant.
	{
		FTransform HandRCS = CSPose.GetComponentSpaceTransform(HandRIdx);
		bool bHandRModified = false;

		if (!CurrentPoseState.HandRForwardDir.IsNearlyZero())
		{
			const FVector DesiredHandFwdCS = CharToMeshCS(CurrentPoseState.HandRForwardDir);
			const FVector CurrentHandFwdCS = (-HandRCS.GetUnitAxis(EAxis::X)).GetSafeNormal();
			if (!DesiredHandFwdCS.IsNearlyZero() && !CurrentHandFwdCS.IsNearlyZero())
			{
				const FQuat HandSwing = FQuat::FindBetweenNormals(CurrentHandFwdCS, DesiredHandFwdCS);
				HandRCS.SetRotation((HandSwing * HandRCS.GetRotation()).GetNormalized());
				bHandRModified = true;
			}
		}

		const FVector FingersDir = (-HandRCS.GetUnitAxis(EAxis::X)).GetSafeNormal();
		const FVector CurrentThumb = HandRCS.GetUnitAxis(EAxis::Z);
		const FVector DesiredThumbProj =
		    (ThumbR_CS - FingersDir * FVector::DotProduct(ThumbR_CS, FingersDir)).GetSafeNormal();
		const FVector CurrentThumbProj =
		    (CurrentThumb - FingersDir * FVector::DotProduct(CurrentThumb, FingersDir)).GetSafeNormal();
		if (!DesiredThumbProj.IsNearlyZero() && !CurrentThumbProj.IsNearlyZero())
		{
			const FQuat HandTwist = FQuat::FindBetweenNormals(CurrentThumbProj, DesiredThumbProj);
			HandRCS.SetRotation((HandTwist * HandRCS.GetRotation()).GetNormalized());
			bHandRModified = true;
		}

		if (bHandRModified)
		{
			const FBoneTransform HandRUpdate(HandRIdx, HandRCS);
			CSPose.SafeSetCSBoneTransforms(MakeArrayView(&HandRUpdate, 1));
		}
	}

	// Step G: Align Left Arm (upperarm_l -> lowerarm_l -> hand_l) in Component Space
	// On UE Mannequin left arm (exact mirror of right arm): lowerarm_l +Y and hand_l -Z point toward thumb/grip-top.
	const FVector UpperL_CS = CharToMeshCS(CurrentPoseState.UpperArmLDir);
	const FVector LowerL_CS = CharToMeshCS(CurrentPoseState.LowerArmLDir);
	const FVector ThumbL_CS = CharToMeshCS(CurrentPoseState.HandLThumbUp);
	AlignLimbSegmentCS(CSPose, UpperArmLIdx, LowerArmLIdx, UpperL_CS);
	AlignLimbSegmentCS(CSPose, LowerArmLIdx, HandLIdx, LowerL_CS, &ThumbL_CS, EAxis::Y);

	// For two-handed Polearms (Spear/Trident), BattleAxe, and Blowgun, lock hand_l onto Grip_Secondary via Two-Bone IK
	if (bCachedLeftHandIKValid &&
	    (CachedAnimWeaponGroup == ECornucopiaAnimWeaponGroup::Polearm ||
	     CachedAnimWeaponGroup == ECornucopiaAnimWeaponGroup::HeavyMelee ||
	     CachedAnimWeaponGroup == ECornucopiaAnimWeaponGroup::Blowgun) &&
	    !bCachedIsPoiseBroken && !bCachedIsParryStaggered && !bCachedIsDodging && !bCachedIsMantling &&
	    !bCachedIsBlocking && !bCachedIsParryWindowActive)
	{
		const FVector LeftShoulderCS = CSPose.GetComponentSpaceTransform(UpperArmLIdx).GetLocation();
		const FVector LeftElbowPoleCS =
		    (CachedAnimWeaponGroup == ECornucopiaAnimWeaponGroup::Blowgun)
		        ? (LeftShoulderCS + (-MeshForward * 10.0f - MeshRight * 26.0f - MeshUp * 36.0f))
		        : (LeftShoulderCS + (-MeshForward * 22.0f - MeshRight * 34.0f - MeshUp * 18.0f));
		SolveTwoBoneIKCS(CSPose, UpperArmLIdx, LowerArmLIdx, HandLIdx, CachedLeftHandIKTargetCS, LeftElbowPoleCS);
		AlignLimbSegmentCS(CSPose, LowerArmLIdx, HandLIdx,
		                   (CachedLeftHandIKTargetCS - CSPose.GetComponentSpaceTransform(LowerArmLIdx).GetLocation()),
		                   &ThumbL_CS, EAxis::Y);
	}

	{
		FTransform HandLCS = CSPose.GetComponentSpaceTransform(HandLIdx);
		const FVector FingersDir = HandLCS.GetUnitAxis(EAxis::X).GetSafeNormal();
		const FVector CurrentThumb = (-HandLCS.GetUnitAxis(EAxis::Z)).GetSafeNormal();
		const FVector DesiredThumbProj =
		    (ThumbL_CS - FingersDir * FVector::DotProduct(ThumbL_CS, FingersDir)).GetSafeNormal();
		const FVector CurrentThumbProj =
		    (CurrentThumb - FingersDir * FVector::DotProduct(CurrentThumb, FingersDir)).GetSafeNormal();
		if (!DesiredThumbProj.IsNearlyZero() && !CurrentThumbProj.IsNearlyZero())
		{
			const FQuat HandTwist = FQuat::FindBetweenNormals(CurrentThumbProj, DesiredThumbProj);
			HandLCS.SetRotation((HandTwist * HandLCS.GetRotation()).GetNormalized());
			const FBoneTransform HandLUpdate(HandLIdx, HandLCS);
			CSPose.SafeSetCSBoneTransforms(MakeArrayView(&HandLUpdate, 1));
		}
	}

	// Step H: Convert Component-Space pose safely back to Local Space
	FCSPose<FCompactPose>::ConvertComponentPosesToLocalPosesSafe(CSPose, Output.Pose);

	// Step H2: Mirror Phase 1 UE5 twist-bone rules LAST (right before OutputPose):
	//   - lowerarm_twist_01_l/r = +0.50 * local-X roll of hand_l/r
	//   - upperarm_twist_01_l/r = -0.50 * local-X roll of upperarm_l/r, clamped +/-40 deg
	auto DistributeForearmTwist = [&Output](FCompactPoseBoneIndex HandIdxLocal, FCompactPoseBoneIndex TwistIdxLocal)
	{
		if (HandIdxLocal == INDEX_NONE || TwistIdxLocal == INDEX_NONE || !Output.Pose.IsValidIndex(HandIdxLocal) ||
		    !Output.Pose.IsValidIndex(TwistIdxLocal))
		{
			return;
		}
		const FQuat HandLocalRot = Output.Pose[HandIdxLocal].GetRotation();
		FQuat TwistQ, SwingQ;
		HandLocalRot.ToSwingTwist(FVector::ForwardVector, SwingQ, TwistQ);
		const float TwistDeg =
		    FMath::Clamp(FMath::RadiansToDegrees(TwistQ.GetTwistAngle(FVector::ForwardVector)), -75.0f, 75.0f);
		const FQuat HalfTwist(FVector::ForwardVector,
		                      FMath::DegreesToRadians(TwistDeg * FWeaponGripManifest::LowerArmTwistInfluence));
		Output.Pose[TwistIdxLocal].SetRotation((Output.Pose[TwistIdxLocal].GetRotation() * HalfTwist).GetNormalized());
	};
	auto DistributeUpperArmTwist = [&Output](FCompactPoseBoneIndex UpperIdxLocal, FCompactPoseBoneIndex TwistIdxLocal)
	{
		if (UpperIdxLocal == INDEX_NONE || TwistIdxLocal == INDEX_NONE || !Output.Pose.IsValidIndex(UpperIdxLocal) ||
		    !Output.Pose.IsValidIndex(TwistIdxLocal))
		{
			return;
		}
		const FQuat UpperLocalRot = Output.Pose[UpperIdxLocal].GetRotation();
		FQuat TwistQ, SwingQ;
		UpperLocalRot.ToSwingTwist(FVector::ForwardVector, SwingQ, TwistQ);
		const float TwistAngleDeg = FMath::RadiansToDegrees(TwistQ.GetTwistAngle(FVector::ForwardVector));
		const float CounterRollDeg =
		    FMath::Clamp(TwistAngleDeg * FWeaponGripManifest::UpperArmTwistInfluence,
		                 -FWeaponGripManifest::UpperArmTwistClampDeg, FWeaponGripManifest::UpperArmTwistClampDeg);
		const FQuat CounterQ(FVector::ForwardVector, FMath::DegreesToRadians(CounterRollDeg));
		Output.Pose[TwistIdxLocal].SetRotation((Output.Pose[TwistIdxLocal].GetRotation() * CounterQ).GetNormalized());
	};
	DistributeForearmTwist(HandRIdx, LowerTwistRIdx);
	DistributeForearmTwist(HandLIdx, LowerTwistLIdx);
	DistributeUpperArmTwist(UpperArmRIdx, UpperTwistRIdx);
	DistributeUpperArmTwist(UpperArmLIdx, UpperTwistLIdx);

	// Step H3: Procedural finger grip curl scaled by RightHandGripAlpha / LeftHandGripAlpha (Phase 4 verified 52/58/34
	// deg)
	auto ApplyFingerCurl = [&Output, &BoneContainer](const TCHAR* Suffix, float GripAlpha)
	{
		if (GripAlpha <= 0.05f)
		{
			return;
		}
		const TCHAR* FingerNames[4] = {TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky")};
		const float CurlDegs[3] = {52.0f, 58.0f, 34.0f};
		for (int32 f = 0; f < 4; ++f)
		{
			for (int32 seg = 0; seg < 3; ++seg)
			{
				const FName BoneName(*FString::Printf(TEXT("%s_0%d_%s"), FingerNames[f], seg + 1, Suffix));
				const FCompactPoseBoneIndex BIdx = ResolveCompactBoneIndex(BoneContainer, BoneName);
				if (BIdx != INDEX_NONE && Output.Pose.IsValidIndex(BIdx))
				{
					const FQuat CurlQ(FVector::UpVector, FMath::DegreesToRadians(CurlDegs[seg] * GripAlpha));
					Output.Pose[BIdx].SetRotation((Output.Pose[BIdx].GetRotation() * CurlQ).GetNormalized());
				}
			}
		}
	};
	ApplyFingerCurl(TEXT("r"), CurrentPoseState.RightHandGripAlpha);
	ApplyFingerCurl(TEXT("l"), CurrentPoseState.LeftHandGripAlpha);

	// Blend back toward original pose if an external montage is partially active
	if (ProceduralWeight < 1.0f - KINDA_SMALL_NUMBER && OriginalPose.GetNumBones() == Output.Pose.GetNumBones())
	{
		const float InvWeight = 1.0f - ProceduralWeight;
		for (const FCompactPoseBoneIndex BoneIdx : Output.Pose.ForEachBoneIndex())
		{
			Output.Pose[BoneIdx].BlendWith(OriginalPose[BoneIdx], InvWeight);
		}
	}
}

UTributeAnimInstance::UTributeAnimInstance() : TributeAnimProxy(this)
{
	TrajectoryGenerationData.RotateTowardsMovementSpeed = 10.0f;
	TrajectoryGenerationData.MaxControllerYawRate = 70.0f;
	TrajectoryGenerationData.BendVelocityTowardsAcceleration = 0.25f;
}

void UTributeAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();

	CachedTribute = Cast<ATributeCharacter>(TryGetPawnOwner());
	CachedMovement = CachedTribute.IsValid() ? CachedTribute->GetCharacterMovement() : nullptr;
	bHasPoseSearchDatabase = (ActivePoseSearchDatabase != nullptr);
	TryBindFallbackSequences();
}

void UTributeAnimInstance::TryBindFallbackSequences()
{
	if (TributeAnimProxy.FallbackIdleSequence && TributeAnimProxy.FallbackLocomotionSequence)
	{
		return;
	}

	const USkeleton* MySkeleton = CurrentSkeleton;
	if (!MySkeleton)
	{
		return;
	}

	auto TryLoadCompatibleSeq = [MySkeleton](const TCHAR* ObjectPath, bool bCheckPackageExists) -> UAnimSequenceBase*
	{
		const FSoftObjectPath SoftPath(ObjectPath);
		if (bCheckPackageExists)
		{
			const FString PkgName = SoftPath.GetLongPackageName();
			if (PkgName.IsEmpty() || !FPackageName::DoesPackageExist(PkgName))
			{
				return nullptr;
			}
		}
		if (UAnimSequenceBase* Seq = Cast<UAnimSequenceBase>(SoftPath.TryLoad()))
		{
			bool bCompatible = (Seq->GetSkeleton() == MySkeleton);
#if WITH_EDITOR
			if (!bCompatible && Seq->GetSkeleton())
			{
				bCompatible = MySkeleton->IsCompatibleForEditor(Seq->GetSkeleton());
			}
#endif
			if (bCompatible)
			{
				return Seq;
			}
		}
		return nullptr;
	};

	// 1. Primary cooked project-owned animation sequences (/Game/Cornucopia/Character/*) for Editor + Packaged builds
	if (!TributeAnimProxy.FallbackIdleSequence)
	{
		TributeAnimProxy.FallbackIdleSequence =
		    TryLoadCompatibleSeq(TEXT("/Game/Cornucopia/Character/Tutorial_Idle.Tutorial_Idle"), false);
	}
	if (!TributeAnimProxy.FallbackLocomotionSequence)
	{
		TributeAnimProxy.FallbackLocomotionSequence =
		    TryLoadCompatibleSeq(TEXT("/Game/Cornucopia/Character/Tutorial_Walk_Fwd.Tutorial_Walk_Fwd"), false);
	}

	// 2. Editor-only fallback to UE 5.6 Engine Tutorial sequences if cooked assets have not been staged yet
#if WITH_EDITOR
	if (!TributeAnimProxy.FallbackIdleSequence)
	{
		TributeAnimProxy.FallbackIdleSequence = TryLoadCompatibleSeq(
		    TEXT("/Engine/Tutorial/SubEditors/TutorialAssets/Character/Tutorial_Idle.Tutorial_Idle"), true);
	}
	if (!TributeAnimProxy.FallbackLocomotionSequence)
	{
		TributeAnimProxy.FallbackLocomotionSequence = TryLoadCompatibleSeq(
		    TEXT("/Engine/Tutorial/SubEditors/TutorialAssets/Character/Tutorial_Walk_Fwd.Tutorial_Walk_Fwd"), true);
	}
#endif
}

void UTributeAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	if (!CachedTribute.IsValid())
	{
		CachedTribute = Cast<ATributeCharacter>(TryGetPawnOwner());
		CachedMovement = CachedTribute.IsValid() ? CachedTribute->GetCharacterMovement() : nullptr;
	}

	ATributeCharacter* Tribute = CachedTribute.Get();
	UCharacterMovementComponent* MoveComp = CachedMovement.Get();
	if (!Tribute || !MoveComp)
	{
		return;
	}

	if (!TributeAnimProxy.FallbackIdleSequence)
	{
		TryBindFallbackSequences();
	}

	// Gather Game-Thread state safely before NativeThreadSafeUpdateAnimation runs on worker threads
	Velocity = MoveComp->Velocity;
	Velocity2D = FVector(Velocity.X, Velocity.Y, 0.0f);
	const FVector Accel = MoveComp->GetCurrentAcceleration();
	Acceleration2D = FVector(Accel.X, Accel.Y, 0.0f);

	CachedActorRotation = Tribute->GetActorRotation();
	CachedAimRotation = Tribute->GetBaseAimRotation();

	bIsStrafeOriented = Tribute->IsStrafeOriented();
	bIsFalling = MoveComp->IsFalling();
	bIsCrouching = Tribute->bIsCrouched;
	bIsSprinting = Tribute->IsSprinting();
	bIsSliding = Tribute->IsSliding();
	bIsMantling = Tribute->IsMantling();
	bIsPodiumLocked = Tribute->IsPodiumLocked();
	bIsDead = Tribute->IsDead();

	EquippedWeaponArchetype = Tribute->GetEquippedWeaponArchetype();
	AnimWeaponGroup = Tribute->ResolveAnimWeaponGroup();
	MeleeAnimStyle = Tribute->ResolveMeleeAnimStyle();
	RangedAnimState = Tribute->GetRangedAnimState();
	RangedHoldTimeSeconds = Tribute->GetRangedHoldTimeSeconds();
	MeleeAttackPhase = Tribute->GetMeleeAttackPhase();
	MeleeAttackPhaseAlpha = Tribute->GetMeleeAttackPhaseAlpha();
	MeleeSwingDirection = Tribute->GetMeleeSwingDirection();
	bIsHeavyAttack = Tribute->IsHeavyMeleeAttack();
	bIsBlocking = Tribute->IsBlocking();
	bIsParryWindowActive = Tribute->IsParryWindowActive();
	ParryWindowAlpha = Tribute->GetParryWindowAlpha();
	bIsAttacking = Tribute->IsAttacking();
	bIsBowDrawing = Tribute->IsBowDrawing();
	BowDrawAlpha = Tribute->GetBowDrawAlpha();
	BowReleaseAlpha = Tribute->GetBowReleaseAlpha();
	bIsThrowingWeapon = Tribute->IsThrowingWeapon();
	ThrowAnimationProgress = Tribute->GetThrowAnimationProgress();
	bIsDeployingTrap = Tribute->IsDeployingTrap();
	TrapDeployProgress = Tribute->GetTrapDeployProgress();
	CombatRecoilAlpha = Tribute->GetCombatRecoilAlpha();

	bCachedRightHandIKValid = ((AnimWeaponGroup == ECornucopiaAnimWeaponGroup::RecurveBow ||
	                            AnimWeaponGroup == ECornucopiaAnimWeaponGroup::Slingshot) &&
	                           bIsBowDrawing && !bIsDead);
	if (bCachedRightHandIKValid)
	{
		const FVector NockWorld = Tribute->GetBowStringNockWorldLocation();
		if (const USkeletalMeshComponent* SkelComp = GetSkelMeshComponent())
		{
			CachedRightHandIKTargetCS = SkelComp->GetComponentTransform().InverseTransformPosition(NockWorld);
		}
		else
		{
			CachedRightHandIKTargetCS = Tribute->GetActorTransform().InverseTransformPosition(NockWorld);
		}
	}
	else
	{
		CachedRightHandIKTargetCS = FVector::ZeroVector;
	}

	CachedEquippedWeaponId = Tribute->GetEquippedWeaponId();
	CachedWallPullbackAlpha = Tribute->GetWallPullbackAlpha();
	CachedWallPullbackOffsetCS = Tribute->GetWallPullbackOffsetCS();
	const FWeaponGripManifestEntry* ManifestEntry = FWeaponGripManifest::FindEntry(CachedEquippedWeaponId);

	// Pelvis/ribcage-space JointTargetL / JointTargetR elbow pole hints from WeaponGripManifest.json
	const FVector RibcageOriginCS = FVector(0.0f, 0.0f, 118.0f);
	CachedJointTargetRightCS =
	    RibcageOriginCS + (ManifestEntry ? ManifestEntry->JointTargetRightUE5Cm : FVector(-12.0f, 38.0f, -18.0f));
	CachedJointTargetLeftCS =
	    RibcageOriginCS + (ManifestEntry ? ManifestEntry->JointTargetLeftUE5Cm : FVector(-12.0f, -38.0f, -18.0f));

	// State-driven off-hand IK: 2H Polearms/Axes, Blowgun, and ImprovisedSling (1.0 load/ready -> 0.0 windup/release)
	const bool bSlingLoadReady = (ManifestEntry && ManifestEntry->bIsFlexibleCord &&
	                              RangedAnimState == ERangedAnimState::Idle && !bIsBowDrawing);
	const bool bBlowgunEquipped = (CachedEquippedWeaponId == FName(TEXT("WPN_Blowgun")));
	bCachedLeftHandIKValid =
	    ((AnimWeaponGroup == ECornucopiaAnimWeaponGroup::Polearm ||
	      CachedEquippedWeaponId == FName(TEXT("WPN_BattleAxe")) || bBlowgunEquipped || bSlingLoadReady) &&
	     !bIsDead);
	if (bCachedLeftHandIKValid)
	{
		const FVector LeadWorld = Tribute->GetEquippedWeaponSecondaryGripWorldLocation();
		if (const USkeletalMeshComponent* SkelComp = GetSkelMeshComponent())
		{
			CachedLeftHandIKTargetCS =
			    SkelComp->GetComponentTransform().InverseTransformPosition(LeadWorld) + CachedWallPullbackOffsetCS;
		}
		else
		{
			CachedLeftHandIKTargetCS =
			    Tribute->GetActorTransform().InverseTransformPosition(LeadWorld) + CachedWallPullbackOffsetCS;
		}
	}
	else
	{
		CachedLeftHandIKTargetCS = FVector::ZeroVector;
	}

	// Hand-anchored Blowgun Aim_Ref mouthpiece target for Head/Neck Look-At IK
	bCachedBlowgunLookAtValid = (bBlowgunEquipped && !bIsDead);
	if (bCachedBlowgunLookAtValid)
	{
		const FVector AimRefW = Tribute->GetEquippedWeaponAimRefWorldLocation();
		if (const USkeletalMeshComponent* SkelComp = GetSkelMeshComponent())
		{
			CachedBlowgunAimRefCS = SkelComp->GetComponentTransform().InverseTransformPosition(AimRefW);
		}
		else
		{
			CachedBlowgunAimRefCS = Tribute->GetActorTransform().InverseTransformPosition(AimRefW);
		}
	}
	else
	{
		CachedBlowgunAimRefCS = FVector::ZeroVector;
	}
	// Phase 6: Drive right-shoulder draw corrective morph target for RecurveBow & Slingshot draws
	const bool bDrawMorphWeapon = (AnimWeaponGroup == ECornucopiaAnimWeaponGroup::RecurveBow ||
	                               AnimWeaponGroup == ECornucopiaAnimWeaponGroup::Slingshot);
	SetMorphTarget(FName(TEXT("Corr_ShoulderR_Draw")),
	               bDrawMorphWeapon ? FMath::Clamp(BowDrawAlpha, 0.0f, 1.0f) : 0.0f);
	bIsDodging = Tribute->IsDodging();
	bIsPoiseBroken = Tribute->IsPoiseBroken();
	bIsParryStaggered = Tribute->IsParryStaggered();
	bHasActiveMontage = IsAnyMontagePlaying();
	CurrentGait = Tribute->GetCurrentGait();
	CurrentCameraMode = Tribute->GetCameraMode();
	bHasPoseSearchDatabase = (ActivePoseSearchDatabase != nullptr);

	// Keep PoseSearch trajectory prediction aligned with natural orient-to-movement vs BowADS/Block strafe-lock
	TrajectoryGenerationData.RotateTowardsMovementSpeed = bIsStrafeOriented ? 0.0f : 10.0f;
	TrajectoryGenerationData.MaxControllerYawRate = bIsStrafeOriented ? 140.0f : 70.0f;

	// Generate UE 5.6 FTransformTrajectory for GASP PoseSearch Motion Matching
	if (DeltaSeconds > SMALL_NUMBER)
	{
		UPoseSearchTrajectoryLibrary::PoseSearchGenerateTransformTrajectory(
		    this, TrajectoryGenerationData, DeltaSeconds, Trajectory, DesiredControllerYawLastUpdate, Trajectory,
		    HistorySamplingInterval, TrajectoryHistoryCount, PredictionSamplingInterval, TrajectoryPredictionCount);
	}
}

void UTributeAnimInstance::NativeThreadSafeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeThreadSafeUpdateAnimation(DeltaSeconds);

	GroundSpeed = static_cast<float>(Velocity2D.Size());
	bHasVelocity = GroundSpeed > 5.0f;
	bHasAcceleration = Acceleration2D.SizeSquared() > 25.0f;

	if (bHasVelocity)
	{
		const FRotator VelRot = Velocity2D.Rotation();
		MovementDirectionAngle = FMath::FindDeltaAngleDegrees(CachedActorRotation.Yaw, VelRot.Yaw);
	}
	else
	{
		MovementDirectionAngle = 0.0f;
	}

	const FRotator DeltaAim = (CachedAimRotation - CachedActorRotation).GetNormalized();
	AimYawOffset = static_cast<float>(DeltaAim.Yaw);
	AimPitch = static_cast<float>(FMath::Clamp(DeltaAim.Pitch, -85.0, 85.0));

	IKTargets.AimOffsetYawClamped = FMath::Clamp(AimYawOffset, -90.0f, 90.0f);
	IKTargets.AimOffsetPitchClamped = FMath::Clamp(AimPitch, -75.0f, 75.0f);
	IKTargets.RecoilKickAlpha = CombatRecoilAlpha;
	IKTargets.JointTargetRightCS = CachedJointTargetRightCS;
	IKTargets.JointTargetLeftCS = CachedJointTargetLeftCS;
	IKTargets.WallPullbackAlpha = CachedWallPullbackAlpha;
	// Phase 5/6 validated +6.0 cm walk-carry Z-lift for 2H polearms/axes + +5.0 cm forward clearance (disabled on
	// Blowgun so left-hand reach stays <= 94% of arm length)
	const bool bIsPolearmMoving = bHasVelocity && (EquippedWeaponArchetype == ECornucopiaWeaponArchetype::Spear ||
	                                               CachedEquippedWeaponId == FName(TEXT("SM_WPN_BattleAxe")));
	const float CarryFwdCm = (AnimWeaponGroup == ECornucopiaAnimWeaponGroup::Blowgun) ? 0.0f : 5.0f;
	const FVector CarryClearanceOffsetCS(CarryFwdCm, 0.0f, bIsPolearmMoving ? 6.0f : 0.0f);
	IKTargets.IKHandGunOffsetCS = CachedWallPullbackOffsetCS + CarryClearanceOffsetCS;
	IKTargets.HeadLookAtTargetCS = CachedBlowgunAimRefCS;
	IKTargets.HeadLookAtAlpha = bCachedBlowgunLookAtValid ? 1.0f : 0.0f;
	IKTargets.LowerArmTwistInfluence = FWeaponGripManifest::LowerArmTwistInfluence;
	IKTargets.UpperArmTwistInfluence = FWeaponGripManifest::UpperArmTwistInfluence;

	IKTargets.bEnableRightHandIK = bCachedRightHandIKValid;
	IKTargets.RightHandIKTargetCS = CachedRightHandIKTargetCS + IKTargets.IKHandGunOffsetCS;
	IKTargets.RightHandIKAlpha =
	    bCachedRightHandIKValid ? FMath::Clamp(BowDrawAlpha * 0.95f + 0.05f, 0.0f, 1.0f) : 0.0f;
	const bool bTwoHandedLeftIK = bCachedLeftHandIKValid;
	IKTargets.bEnableLeftHandIK = bTwoHandedLeftIK;
	IKTargets.LeftHandIKTargetCS = CachedLeftHandIKTargetCS + CarryClearanceOffsetCS;
	IKTargets.LeftHandIKAlpha = bTwoHandedLeftIK ? 1.0f : 0.0f;
	const bool bUpperBodyActive =
	    (bIsAttacking || bIsBlocking || bIsParryWindowActive || bIsBowDrawing || BowReleaseAlpha > KINDA_SMALL_NUMBER ||
	     bIsThrowingWeapon || bIsDeployingTrap || bCachedBlowgunLookAtValid ||
	     EquippedWeaponArchetype != ECornucopiaWeaponArchetype::Unarmed) &&
	    !bIsDead;
	IKTargets.UpperBodyBlendWeight = bUpperBodyActive ? FWeaponGripManifest::UpperBodyBlendWeight : 0.0f;

	TributeAnimProxy.CachedWallPullbackAlpha = CachedWallPullbackAlpha;
	TributeAnimProxy.CachedWallPullbackOffsetCS = CachedWallPullbackOffsetCS;
	TributeAnimProxy.CachedEquippedWeaponId = CachedEquippedWeaponId;

	// Advance fallback sequence clock scaled proportionally to locomotion speed
	const float PlayRate = bHasVelocity ? FMath::Clamp(GroundSpeed / 220.0f, 0.65f, 2.4f) : 1.0f;
	TributeAnimProxy.FallbackEvalTime += DeltaSeconds * PlayRate;
	TributeAnimProxy.CachedGroundSpeed = GroundSpeed;
	TributeAnimProxy.CachedAimPitch = AimPitch;
	TributeAnimProxy.CachedAimYawOffset = AimYawOffset;
	TributeAnimProxy.CachedBowDrawAlpha = BowDrawAlpha;
	TributeAnimProxy.CachedBowReleaseAlpha = BowReleaseAlpha;
	TributeAnimProxy.CachedRangedHoldTimeSeconds = RangedHoldTimeSeconds;
	TributeAnimProxy.CachedMeleePhase = MeleeAttackPhase;
	TributeAnimProxy.CachedMeleePhaseAlpha = MeleeAttackPhaseAlpha;
	TributeAnimProxy.CachedSwingDirection = MeleeSwingDirection;
	TributeAnimProxy.CachedParryWindowAlpha = ParryWindowAlpha;
	TributeAnimProxy.CachedThrowProgress = ThrowAnimationProgress;
	TributeAnimProxy.CachedTrapDeployProgress = TrapDeployProgress;
	TributeAnimProxy.CachedRecoilAlpha = CombatRecoilAlpha;
	TributeAnimProxy.CachedGait = CurrentGait;
	TributeAnimProxy.CachedWeaponArchetype = EquippedWeaponArchetype;
	TributeAnimProxy.CachedAnimWeaponGroup = AnimWeaponGroup;
	TributeAnimProxy.CachedMeleeAnimStyle = MeleeAnimStyle;
	TributeAnimProxy.CachedRangedAnimState = RangedAnimState;

	TributeAnimProxy.bCachedHasVelocity = bHasVelocity;
	TributeAnimProxy.bCachedIsPodiumLocked = bIsPodiumLocked;
	TributeAnimProxy.bCachedIsDead = bIsDead;
	TributeAnimProxy.bCachedIsCrouching = bIsCrouching;
	TributeAnimProxy.bCachedIsSprinting = bIsSprinting;
	TributeAnimProxy.bCachedIsSliding = bIsSliding;
	TributeAnimProxy.bCachedIsMantling = bIsMantling;
	TributeAnimProxy.bCachedIsFalling = bIsFalling;
	TributeAnimProxy.bCachedIsBlocking = bIsBlocking;
	TributeAnimProxy.bCachedIsParryWindowActive = bIsParryWindowActive;
	TributeAnimProxy.bCachedIsAttacking = bIsAttacking;
	TributeAnimProxy.bCachedIsHeavyAttack = bIsHeavyAttack;
	TributeAnimProxy.bCachedIsBowDrawing = bIsBowDrawing;
	TributeAnimProxy.bCachedIsDodging = bIsDodging;
	TributeAnimProxy.bCachedIsPoiseBroken = bIsPoiseBroken;
	TributeAnimProxy.bCachedIsParryStaggered = bIsParryStaggered;
	TributeAnimProxy.bCachedIsThrowing = bIsThrowingWeapon;
	TributeAnimProxy.bCachedIsDeployingTrap = bIsDeployingTrap;
	TributeAnimProxy.bCachedLeftHandIKValid = bCachedLeftHandIKValid;
	TributeAnimProxy.CachedLeftHandIKTargetCS = CachedLeftHandIKTargetCS;
	TributeAnimProxy.bCachedHasActiveMontage = bHasActiveMontage;

	TributeAnimProxy.UpdateProceduralPoseTargets(DeltaSeconds);
}
