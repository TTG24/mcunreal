using UnrealBuildTool;
using System.Collections.Generic;

public class MCUnrealEditorTarget : TargetRules
{
	public MCUnrealEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.V8;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
		bOverrideBuildEnvironment = true;
		ExtraModuleNames.Add("MCUnreal");
	}
}