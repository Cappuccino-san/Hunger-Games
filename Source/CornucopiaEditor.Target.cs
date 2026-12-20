using UnrealBuildTool;
using System.Collections.Generic;

public class CornucopiaEditorTarget : TargetRules
{
	public CornucopiaEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.V8;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
		CppStandard = CppStandardVersion.Cpp20;
		ExtraModuleNames.Add("Cornucopia");
	}
}
