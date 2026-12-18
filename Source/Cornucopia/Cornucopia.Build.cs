using UnrealBuildTool;

public class Cornucopia : ModuleRules
{
	public Cornucopia(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		CppStandard = CppStandardVersion.Cpp20;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"EnhancedInput",
			"GameplayAbilities",
			"GameplayTags",
			"GameplayTasks",
			"AIModule",
			"NavigationSystem",
			"GeometryCore",
			"GeometryFramework",
			"DynamicMesh",
			"PCG",
			"Niagara",
			"UMG",
			"Slate",
			"SlateCore",
			"PoseSearch",
			"Chooser",
			"MotionTrajectory"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Json",
			"JsonUtilities",
			"MetasoundEngine",
			"AudioModulation",
			"Chaos",
			"PhysicsCore",
			"RenderCore",
			"RHI",
			"DeveloperSettings"
		});

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(new string[]
			{
				"UnrealEd",
				"BlueprintGraph",
				"AnimGraph",
				"AnimGraphRuntime"
			});
		}
	}
}
