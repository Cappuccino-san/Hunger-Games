#include "Character/WireTributeAnimBlueprintCommandlet.h"

#if WITH_EDITOR
#include "AnimGraphNode_BlendListByBool.h"
#include "AnimGraphNode_BoneDrivenController.h"
#include "AnimGraphNode_ComponentToLocalSpace.h"
#include "AnimGraphNode_LayeredBoneBlend.h"
#include "AnimGraphNode_LocalToComponentSpace.h"
#include "AnimGraphNode_Root.h"
#include "AnimGraphNode_RotationOffsetBlendSpace.h"
#include "AnimGraphNode_SequencePlayer.h"
#include "AnimGraphNode_Slot.h"
#include "AnimGraphNode_TwoBoneIK.h"
#include "Animation/AimOffsetBlendSpace.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Character/TributeAnimInstance.h"
#include "EdGraphSchema_K2.h"
#include "Factories/AimOffsetBlendSpaceFactoryNew.h"
#include "Factories/AnimBlueprintFactory.h"
#include "K2Node_BreakStruct.h"
#include "K2Node_VariableGet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"

namespace
{
UEdGraphPin* FindPinByNameOrSub(UEdGraphNode* Node, const FName& PinName, EEdGraphPinDirection Dir)
{
	if (!Node)
	{
		return nullptr;
	}
	for (UEdGraphPin* Pin : Node->Pins)
	{
		if (Pin && Pin->Direction == Dir && Pin->PinName == PinName)
		{
			return Pin;
		}
	}
	return nullptr;
}

UEdGraphPin* FindFirstPosePin(UEdGraphNode* Node, EEdGraphPinDirection Dir)
{
	if (!Node)
	{
		return nullptr;
	}
	for (UEdGraphPin* Pin : Node->Pins)
	{
		if (Pin && Pin->Direction == Dir && Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Struct)
		{
			return Pin;
		}
	}
	return nullptr;
}
} // namespace
#endif

int32 UWireTributeAnimBlueprintCommandlet::Main(const FString& /*Params*/)
{
#if WITH_EDITOR
	const FString SkeletonPath = TEXT("/Game/Cornucopia/Character/TutorialTPP_Skeleton.TutorialTPP_Skeleton");
	USkeleton* Skeleton = LoadObject<USkeleton>(nullptr, *SkeletonPath);
	if (!Skeleton)
	{
		UE_LOG(LogTemp, Error, TEXT("WireTributeAnimBlueprint: Failed to load %s"), *SkeletonPath);
		return 1;
	}

	UAnimSequence* IdleSeq =
	    LoadObject<UAnimSequence>(nullptr, TEXT("/Game/Cornucopia/Character/Tutorial_Idle.Tutorial_Idle"));
	UAnimSequence* WalkSeq =
	    LoadObject<UAnimSequence>(nullptr, TEXT("/Game/Cornucopia/Character/Tutorial_Walk_Fwd.Tutorial_Walk_Fwd"));

	// 1. Ensure /Game/Cornucopia/Character/AO_TributeAimOffset exists
	const FString AOPackageName = TEXT("/Game/Cornucopia/Character/AO_TributeAimOffset");
	UAimOffsetBlendSpace* AimOffsetAsset =
	    LoadObject<UAimOffsetBlendSpace>(nullptr, *(AOPackageName + TEXT(".AO_TributeAimOffset")));
	if (!AimOffsetAsset)
	{
		UPackage* AOPackage = CreatePackage(*AOPackageName);
		UAimOffsetBlendSpaceFactoryNew* AOFactory = NewObject<UAimOffsetBlendSpaceFactoryNew>();
		AOFactory->TargetSkeleton = Skeleton;
		AimOffsetAsset = Cast<UAimOffsetBlendSpace>(
		    AOFactory->FactoryCreateNew(UAimOffsetBlendSpace::StaticClass(), AOPackage,
		                                FName(TEXT("AO_TributeAimOffset")), RF_Public | RF_Standalone, nullptr, GWarn));
		if (AimOffsetAsset)
		{
			FAssetRegistryModule::AssetCreated(AimOffsetAsset);
			AOPackage->MarkPackageDirty();
			const FString AOFilename =
			    FPackageName::LongPackageNameToFilename(AOPackageName, FPackageName::GetAssetPackageExtension());
			FSavePackageArgs SaveArgs;
			SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
			UPackage::SavePackage(AOPackage, AimOffsetAsset, *AOFilename, SaveArgs);
		}
	}

	// 2. Create or load /Game/Cornucopia/Character/ABP_TributeCharacter
	const FString ABPPackageName = TEXT("/Game/Cornucopia/Character/ABP_TributeCharacter");
	UAnimBlueprint* AnimBP = LoadObject<UAnimBlueprint>(nullptr, *(ABPPackageName + TEXT(".ABP_TributeCharacter")));
	if (!AnimBP)
	{
		UPackage* ABPPackage = CreatePackage(*ABPPackageName);
		UAnimBlueprintFactory* Factory = NewObject<UAnimBlueprintFactory>();
		Factory->BlueprintType = BPTYPE_Normal;
		Factory->ParentClass = UTributeAnimInstance::StaticClass();
		Factory->TargetSkeleton = Skeleton;
		AnimBP = Cast<UAnimBlueprint>(Factory->FactoryCreateNew(UAnimBlueprint::StaticClass(), ABPPackage,
		                                                        FName(TEXT("ABP_TributeCharacter")),
		                                                        RF_Public | RF_Standalone, nullptr, GWarn));
		if (AnimBP)
		{
			FAssetRegistryModule::AssetCreated(AnimBP);
		}
	}

	if (!AnimBP)
	{
		UE_LOG(LogTemp, Error, TEXT("WireTributeAnimBlueprint: Failed to create/load ABP_TributeCharacter"));
		return 1;
	}

	// Find AnimGraph
	UEdGraph* AnimGraph = nullptr;
	for (UEdGraph* Graph : AnimBP->FunctionGraphs)
	{
		if (Graph && Graph->GetFName() == UEdGraphSchema_K2::GN_AnimGraph)
		{
			AnimGraph = Graph;
			break;
		}
	}
	if (!AnimGraph && AnimBP->FunctionGraphs.Num() > 0)
	{
		AnimGraph = AnimBP->FunctionGraphs[0];
	}
	if (!AnimGraph)
	{
		UE_LOG(LogTemp, Error, TEXT("WireTributeAnimBlueprint: AnimGraph not found"));
		return 1;
	}

	// Locate Root node and clear any non-root nodes so re-running is idempotent
	UAnimGraphNode_Root* RootNode = nullptr;
	TArray<UEdGraphNode*> NodesToRemove;
	for (UEdGraphNode* Node : AnimGraph->Nodes)
	{
		if (UAnimGraphNode_Root* CandidateRoot = Cast<UAnimGraphNode_Root>(Node))
		{
			RootNode = CandidateRoot;
		}
		else if (Node)
		{
			NodesToRemove.Add(Node);
		}
	}
	for (UEdGraphNode* OldNode : NodesToRemove)
	{
		AnimGraph->RemoveNode(OldNode);
	}
	if (!RootNode)
	{
		UE_LOG(LogTemp, Error, TEXT("WireTributeAnimBlueprint: Root node missing"));
		return 1;
	}

	auto SpawnNode = [AnimGraph](auto* Template) -> decltype(Template)
	{
		AnimGraph->AddNode(Template, false, false);
		Template->CreateNewGuid();
		Template->PostPlacedNewNode();
		Template->AllocateDefaultPins();
		return Template;
	};

	// Base Locomotion: Idle / Walk_Fwd BlendListByBool (bHasVelocity)
	UAnimGraphNode_SequencePlayer* IdleNode = SpawnNode(NewObject<UAnimGraphNode_SequencePlayer>(AnimGraph));
	IdleNode->Node.SetSequence(IdleSeq);
	IdleNode->NodePosX = -1100;
	IdleNode->NodePosY = -120;

	UAnimGraphNode_SequencePlayer* WalkNode = SpawnNode(NewObject<UAnimGraphNode_SequencePlayer>(AnimGraph));
	WalkNode->Node.SetSequence(WalkSeq);
	WalkNode->NodePosX = -1100;
	WalkNode->NodePosY = 40;

	UAnimGraphNode_BlendListByBool* LocoBlend = SpawnNode(NewObject<UAnimGraphNode_BlendListByBool>(AnimGraph));
	LocoBlend->NodePosX = -820;
	LocoBlend->NodePosY = -40;

	UK2Node_VariableGet* GetHasVel = NewObject<UK2Node_VariableGet>(AnimGraph);
	GetHasVel->VariableReference.SetSelfMember(FName(TEXT("bHasVelocity")));
	AnimGraph->AddNode(GetHasVel, false, false);
	GetHasVel->CreateNewGuid();
	GetHasVel->PostPlacedNewNode();
	GetHasVel->AllocateDefaultPins();
	GetHasVel->NodePosX = -1050;
	GetHasVel->NodePosY = 180;

	// Slot 'UpperBody'
	UAnimGraphNode_Slot* UpperBodySlot = SpawnNode(NewObject<UAnimGraphNode_Slot>(AnimGraph));
	UpperBodySlot->Node.SlotName = FName(TEXT("UpperBody"));
	UpperBodySlot->NodePosX = -560;
	UpperBodySlot->NodePosY = 140;

	// Layered Blend per Bone (spine_01, Blend Depth 3, Mesh-Space Rotation Blend = true for Phase 5 sightline lock)
	UAnimGraphNode_LayeredBoneBlend* LayeredBlend = SpawnNode(NewObject<UAnimGraphNode_LayeredBoneBlend>(AnimGraph));
	LayeredBlend->Node.LayerSetup.SetNum(1);
	FBranchFilter SpineFilter;
	SpineFilter.BoneName = FName(TEXT("spine_01"));
	SpineFilter.BlendDepth = 3;
	LayeredBlend->Node.LayerSetup[0].BranchFilters.Add(SpineFilter);
	LayeredBlend->Node.bMeshSpaceRotationBlend = true;
	LayeredBlend->ReconstructNode();
	LayeredBlend->NodePosX = -320;
	LayeredBlend->NodePosY = 0;

	// AimOffset (AimOffsetYawClamped / AimOffsetPitchClamped)
	UAnimGraphNode_RotationOffsetBlendSpace* AimOffsetNode =
	    SpawnNode(NewObject<UAnimGraphNode_RotationOffsetBlendSpace>(AnimGraph));
	AimOffsetNode->Node.SetBlendSpace(AimOffsetAsset);
	AimOffsetNode->ReconstructNode();
	AimOffsetNode->NodePosX = -40;
	AimOffsetNode->NodePosY = 0;

	// Get IKTargets & BreakStruct FTributeAnimIKTargets
	UK2Node_VariableGet* GetIKTargets = NewObject<UK2Node_VariableGet>(AnimGraph);
	GetIKTargets->VariableReference.SetSelfMember(FName(TEXT("IKTargets")));
	AnimGraph->AddNode(GetIKTargets, false, false);
	GetIKTargets->CreateNewGuid();
	GetIKTargets->PostPlacedNewNode();
	GetIKTargets->AllocateDefaultPins();
	GetIKTargets->NodePosX = -320;
	GetIKTargets->NodePosY = 300;

	UK2Node_BreakStruct* BreakIKTargets = NewObject<UK2Node_BreakStruct>(AnimGraph);
	BreakIKTargets->StructType = FTributeAnimIKTargets::StaticStruct();
	AnimGraph->AddNode(BreakIKTargets, false, false);
	BreakIKTargets->CreateNewGuid();
	BreakIKTargets->PostPlacedNewNode();
	BreakIKTargets->AllocateDefaultPins();
	BreakIKTargets->NodePosX = -80;
	BreakIKTargets->NodePosY = 300;

	// Local -> Component Space
	UAnimGraphNode_LocalToComponentSpace* LocalToCS =
	    SpawnNode(NewObject<UAnimGraphNode_LocalToComponentSpace>(AnimGraph));
	LocalToCS->NodePosX = 220;
	LocalToCS->NodePosY = 0;

	// Two Bone IK (Right Hand): hand_r -> RightHandIKTargetCS + pelvis/ribcage-space JointTargetRightCS
	UAnimGraphNode_TwoBoneIK* TwoBoneIKRight = SpawnNode(NewObject<UAnimGraphNode_TwoBoneIK>(AnimGraph));
	TwoBoneIKRight->Node.IKBone.BoneName = FName(TEXT("hand_r"));
	TwoBoneIKRight->Node.EffectorLocationSpace = BCS_ComponentSpace;
	TwoBoneIKRight->Node.JointTargetLocationSpace = BCS_ComponentSpace;
	TwoBoneIKRight->ReconstructNode();
	TwoBoneIKRight->NodePosX = 460;
	TwoBoneIKRight->NodePosY = 0;

	// Two Bone IK (Left Hand): hand_l -> LeftHandIKTargetCS + pelvis/ribcage-space JointTargetLeftCS
	UAnimGraphNode_TwoBoneIK* TwoBoneIKLeft = SpawnNode(NewObject<UAnimGraphNode_TwoBoneIK>(AnimGraph));
	TwoBoneIKLeft->Node.IKBone.BoneName = FName(TEXT("hand_l"));
	TwoBoneIKLeft->Node.EffectorLocationSpace = BCS_ComponentSpace;
	TwoBoneIKLeft->Node.JointTargetLocationSpace = BCS_ComponentSpace;
	TwoBoneIKLeft->ReconstructNode();
	TwoBoneIKLeft->NodePosX = 720;
	TwoBoneIKLeft->NodePosY = 0;

	// Phase 1/6 Twist-Bone Bone Driven Controllers (evaluated LAST right before CSToLocal -> OutputPose):
	//   lowerarm_twist_01_l/r = +0.50 * local-X roll of hand_l/r
	//   upperarm_twist_01_l/r = -0.50 * local-X roll of upperarm_l/r, clamped +/-40 deg
	auto MakeTwistNode =
	    [&](const TCHAR* SourceBoneName, const TCHAR* TargetBoneName, float Mult, bool bClamp40, int32 PosX)
	{
		UAnimGraphNode_BoneDrivenController* TwistNode =
		    SpawnNode(NewObject<UAnimGraphNode_BoneDrivenController>(AnimGraph));
		TwistNode->Node.SourceBone.BoneName = FName(SourceBoneName);
		TwistNode->Node.TargetBone.BoneName = FName(TargetBoneName);
		TwistNode->Node.SourceComponent = EComponentType::RotationX;
		TwistNode->Node.DestinationMode = EDrivenDestinationMode::Bone;
		TwistNode->Node.ModificationMode = EDrivenBoneModificationMode::AddToInput;
		TwistNode->Node.bAffectTargetRotationX = 1;
		TwistNode->Node.Multiplier = Mult;
		if (bClamp40)
		{
			TwistNode->Node.bUseRange = 1;
			TwistNode->Node.RangeMin = FMath::DegreesToRadians(-80.0);
			TwistNode->Node.RangeMax = FMath::DegreesToRadians(80.0);
			TwistNode->Node.RemappedMin = FMath::DegreesToRadians(40.0);
			TwistNode->Node.RemappedMax = FMath::DegreesToRadians(-40.0);
		}
		TwistNode->ReconstructNode();
		TwistNode->NodePosX = PosX;
		TwistNode->NodePosY = 0;
		return TwistNode;
	};
	UAnimGraphNode_BoneDrivenController* TwistLowerR =
	    MakeTwistNode(TEXT("hand_r"), TEXT("lowerarm_twist_01_r"), 0.50f, false, 980);
	UAnimGraphNode_BoneDrivenController* TwistLowerL =
	    MakeTwistNode(TEXT("hand_l"), TEXT("lowerarm_twist_01_l"), 0.50f, false, 1220);
	UAnimGraphNode_BoneDrivenController* TwistUpperR =
	    MakeTwistNode(TEXT("upperarm_r"), TEXT("upperarm_twist_01_r"), -0.50f, true, 1460);
	UAnimGraphNode_BoneDrivenController* TwistUpperL =
	    MakeTwistNode(TEXT("upperarm_l"), TEXT("upperarm_twist_01_l"), -0.50f, true, 1700);

	// Component -> Local Space
	UAnimGraphNode_ComponentToLocalSpace* CSToLocal =
	    SpawnNode(NewObject<UAnimGraphNode_ComponentToLocalSpace>(AnimGraph));
	CSToLocal->NodePosX = 1960;
	CSToLocal->NodePosY = 0;

	RootNode->NodePosX = 2200;
	RootNode->NodePosY = 0;

	// Wire pins
	const UEdGraphSchema_K2* K2Schema = GetDefault<UEdGraphSchema_K2>();
	auto Connect = [K2Schema](UEdGraphPin* A, UEdGraphPin* B)
	{
		if (A && B)
		{
			K2Schema->TryCreateConnection(A, B);
		}
	};

	// Locomotion -> LocoBlend
	Connect(FindFirstPosePin(WalkNode, EGPD_Output),
	        FindPinByNameOrSub(LocoBlend, FName(TEXT("BlendPose_0")), EGPD_Input));
	Connect(FindFirstPosePin(IdleNode, EGPD_Output),
	        FindPinByNameOrSub(LocoBlend, FName(TEXT("BlendPose_1")), EGPD_Input));
	Connect(GetHasVel->GetValuePin(), FindPinByNameOrSub(LocoBlend, FName(TEXT("bActiveValue")), EGPD_Input));

	// LocoBlend -> UpperBodySlot -> LayeredBlend
	Connect(FindFirstPosePin(LocoBlend, EGPD_Output),
	        FindPinByNameOrSub(UpperBodySlot, FName(TEXT("Source")), EGPD_Input));
	Connect(FindFirstPosePin(LocoBlend, EGPD_Output),
	        FindPinByNameOrSub(LayeredBlend, FName(TEXT("BasePose")), EGPD_Input));
	Connect(FindFirstPosePin(UpperBodySlot, EGPD_Output),
	        FindPinByNameOrSub(LayeredBlend, FName(TEXT("BlendPoses_0")), EGPD_Input));

	// GetIKTargets -> BreakIKTargets
	UEdGraphPin* BreakInputPin = nullptr;
	for (UEdGraphPin* Pin : BreakIKTargets->Pins)
	{
		if (Pin && Pin->Direction == EGPD_Input)
		{
			BreakInputPin = Pin;
			break;
		}
	}
	Connect(GetIKTargets->GetValuePin(), BreakInputPin);

	// LayeredBlend (BlendWeights_0 = UpperBodyBlendWeight = 0.90) -> AimOffset
	Connect(FindPinByNameOrSub(BreakIKTargets, FName(TEXT("UpperBodyBlendWeight")), EGPD_Output),
	        FindPinByNameOrSub(LayeredBlend, FName(TEXT("BlendWeights_0")), EGPD_Input));
	Connect(FindFirstPosePin(LayeredBlend, EGPD_Output),
	        FindPinByNameOrSub(AimOffsetNode, FName(TEXT("BasePose")), EGPD_Input));
	Connect(FindPinByNameOrSub(BreakIKTargets, FName(TEXT("AimOffsetYawClamped")), EGPD_Output),
	        FindPinByNameOrSub(AimOffsetNode, FName(TEXT("X")), EGPD_Input));
	Connect(FindPinByNameOrSub(BreakIKTargets, FName(TEXT("AimOffsetPitchClamped")), EGPD_Output),
	        FindPinByNameOrSub(AimOffsetNode, FName(TEXT("Y")), EGPD_Input));

	// AimOffset -> LocalToCS -> TwoBoneIK (R) -> TwoBoneIK (L) -> Twist Controllers -> CSToLocal -> Root
	Connect(FindFirstPosePin(AimOffsetNode, EGPD_Output), FindFirstPosePin(LocalToCS, EGPD_Input));
	Connect(FindFirstPosePin(LocalToCS, EGPD_Output),
	        FindPinByNameOrSub(TwoBoneIKRight, FName(TEXT("ComponentPose")), EGPD_Input));
	Connect(FindPinByNameOrSub(BreakIKTargets, FName(TEXT("RightHandIKTargetCS")), EGPD_Output),
	        FindPinByNameOrSub(TwoBoneIKRight, FName(TEXT("EffectorLocation")), EGPD_Input));
	Connect(FindPinByNameOrSub(BreakIKTargets, FName(TEXT("JointTargetRightCS")), EGPD_Output),
	        FindPinByNameOrSub(TwoBoneIKRight, FName(TEXT("JointTargetLocation")), EGPD_Input));
	Connect(FindPinByNameOrSub(BreakIKTargets, FName(TEXT("RightHandIKAlpha")), EGPD_Output),
	        FindPinByNameOrSub(TwoBoneIKRight, FName(TEXT("Alpha")), EGPD_Input));

	Connect(FindFirstPosePin(TwoBoneIKRight, EGPD_Output),
	        FindPinByNameOrSub(TwoBoneIKLeft, FName(TEXT("ComponentPose")), EGPD_Input));
	Connect(FindPinByNameOrSub(BreakIKTargets, FName(TEXT("LeftHandIKTargetCS")), EGPD_Output),
	        FindPinByNameOrSub(TwoBoneIKLeft, FName(TEXT("EffectorLocation")), EGPD_Input));
	Connect(FindPinByNameOrSub(BreakIKTargets, FName(TEXT("JointTargetLeftCS")), EGPD_Output),
	        FindPinByNameOrSub(TwoBoneIKLeft, FName(TEXT("JointTargetLocation")), EGPD_Input));
	Connect(FindPinByNameOrSub(BreakIKTargets, FName(TEXT("LeftHandIKAlpha")), EGPD_Output),
	        FindPinByNameOrSub(TwoBoneIKLeft, FName(TEXT("Alpha")), EGPD_Input));

	Connect(FindFirstPosePin(TwoBoneIKLeft, EGPD_Output),
	        FindPinByNameOrSub(TwistLowerR, FName(TEXT("ComponentPose")), EGPD_Input));
	Connect(FindFirstPosePin(TwistLowerR, EGPD_Output),
	        FindPinByNameOrSub(TwistLowerL, FName(TEXT("ComponentPose")), EGPD_Input));
	Connect(FindFirstPosePin(TwistLowerL, EGPD_Output),
	        FindPinByNameOrSub(TwistUpperR, FName(TEXT("ComponentPose")), EGPD_Input));
	Connect(FindFirstPosePin(TwistUpperR, EGPD_Output),
	        FindPinByNameOrSub(TwistUpperL, FName(TEXT("ComponentPose")), EGPD_Input));
	Connect(FindFirstPosePin(TwistUpperL, EGPD_Output), FindFirstPosePin(CSToLocal, EGPD_Input));
	Connect(FindFirstPosePin(CSToLocal, EGPD_Output), FindPinByNameOrSub(RootNode, FName(TEXT("Result")), EGPD_Input));

	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(AnimBP);
	FKismetEditorUtilities::CompileBlueprint(AnimBP);

	AnimBP->GetOutermost()->MarkPackageDirty();
	const FString ABPFilename =
	    FPackageName::LongPackageNameToFilename(ABPPackageName, FPackageName::GetAssetPackageExtension());
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	if (!UPackage::SavePackage(AnimBP->GetOutermost(), AnimBP, *ABPFilename, SaveArgs))
	{
		UE_LOG(LogTemp, Error, TEXT("WireTributeAnimBlueprint: Failed to save %s"), *ABPFilename);
		return 1;
	}

	UE_LOG(LogTemp, Display, TEXT("WireTributeAnimBlueprint: Successfully wired and saved %s"), *ABPPackageName);
	return 0;
#else
	return 0;
#endif
}
