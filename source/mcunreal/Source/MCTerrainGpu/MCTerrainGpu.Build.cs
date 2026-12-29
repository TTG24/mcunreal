using System.IO;
using UnrealBuildTool;

// The terrain on the graphics card. A module of its own because vertex factories and shaders must be registered before the engine starts (LoadingPhase PostConfigInit in MCUnreal.uproject).
public class MCTerrainGpu : ModuleRules
{
	public MCTerrainGpu(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicIncludePaths.Add(ModuleDirectory);
		PrivateIncludePaths.Add(Path.Combine(GetModuleDirectory("Renderer"), "Internal")); // PostProcess/PostProcessInputs.h: the depth of the picture for the culling
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "RenderCore", "RHI", "Renderer" });
		if (Target.Platform == UnrealTargetPlatform.Win64) PublicSystemLibraries.Add("dxgi.lib"); // how much graphics memory there is
	}
}
