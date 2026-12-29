using UnrealBuildTool;

public class MCUnreal : ModuleRules
{
	public MCUnreal(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bUseUnity = false; // files reuse helper names in anonymous namespaces; unity grouping makes them collide

		PublicIncludePaths.Add(ModuleDirectory);

		PrivateIncludePathModuleNames.Add("TargetPlatform"); // Interfaces/IAudioFormat.h
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"ProceduralMeshComponent",
			"RenderCore",
			"RHI",
			"ImageWrapper", "MCTerrainGpu",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Slate",
			"SlateCore", "ApplicationCore",
			"UMG",
			"HTTP", "Sockets", "WebSockets", // WebSockets: Net/MCSignaling.cpp
			"Json",
			"JsonUtilities",
			"VorbisAudioDecoder", // .ogg decoding for Sound/MCSoundEngine
			"zlib", // direct inflate for MC inbound decompression (FCompression sanity-checks exact size)
		});

		AddEngineThirdPartyPrivateStaticDependencies(Target, "ICU", "OpenSSL"); // OpenSSL: login encryption (Net/MCCrypto.cpp); ICU: // right-to-left text (Gui/MCRichText.cpp)
		AddEngineThirdPartyPrivateStaticDependencies(Target, "FreeType2", "UElibPNG"); // TrueType fonts of resource packs (Gui/MCGuiDraw.cpp)

		// The build for everyone (dev/release/build.sh): no test commands, no console, no places of the maker's computer
		PublicDefinitions.Add("MC_PUBLIC=" + (System.Environment.GetEnvironmentVariable("MC_PUBLIC") == "1" ? "1" : "0"));

		// Winsock for the raw TCP transport (26.4 protocol is plain TCP, no RakNet)
		PublicSystemLibraries.Add("ws2_32.lib");
	}
}
