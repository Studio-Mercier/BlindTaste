using System.IO;
using EpicGames.Core;
using UnrealBuildTool;

public class SteamLobbies : ModuleRules
{
	public SteamLobbies(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"DeveloperSettings",
			"UMG"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"ApplicationCore",
			"CoreOnline",
			"EngineSettings",
			"InputCore",
			"MoviePlayer",
			"Slate",
			"SlateCore",
			"SteamShared"
		});

		// Steamworks SDK headers and steam_api64 import lib. Steam itself is started by the
		// Steam online subsystem, which also pumps the Steam callbacks on its own thread.
		AddEngineThirdPartyPrivateStaticDependencies(Target, "Steamworks");

		StageSteamAppIdFile(Target);
	}

	/**
	 * Shipping and Test builds don't write steam_appid.txt like Development builds do, so a packaged game
	 * started outside the Steam client gets no App ID and Steam fails to start ("Steam is not available").
	 * Ship the file next to the game exe, with the project's SteamDevAppId (the plugin's 480 when not set).
	 * Turn off with bStageSteamAppIdFile=False under [/Script/SteamLobbies.SteamLobbySettings] in DefaultGame.ini
	 * (for a real Steam release, where Steam launches the game).
	 */
	private void StageSteamAppIdFile(ReadOnlyTargetRules Target)
	{
		bool bGameTarget = Target.Type == TargetType.Game || Target.Type == TargetType.Client;
		bool bNoDevAppIdFile = Target.Configuration == UnrealTargetConfiguration.Shipping || Target.Configuration == UnrealTargetConfiguration.Test;
		if (!bGameTarget || !bNoDevAppIdFile || Target.ProjectFile == null)
		{
			return;
		}

		DirectoryReference ProjectDir = DirectoryReference.FromFile(Target.ProjectFile);
		ConfigHierarchy GameIni = ConfigCache.ReadHierarchy(ConfigHierarchyType.Game, ProjectDir, Target.Platform);
		bool bStage = true;
		GameIni.GetBool("/Script/SteamLobbies.SteamLobbySettings", "bStageSteamAppIdFile", out bStage);
		if (!bStage)
		{
			return;
		}

		// The plugin's own Config/Engine.ini isn't in this hierarchy: it sets 480, so that's the fallback.
		ConfigHierarchy EngineIni = ConfigCache.ReadHierarchy(ConfigHierarchyType.Engine, ProjectDir, Target.Platform);
		int AppId;
		if (!EngineIni.GetInt32("OnlineSubsystemSteam", "SteamDevAppId", out AppId) || AppId <= 0)
		{
			AppId = 480;
		}

		string SourceFile = Path.Combine(PluginDirectory, "Intermediate", "SteamAppId", Target.Name, "steam_appid.txt");
		Directory.CreateDirectory(Path.GetDirectoryName(SourceFile));
		if (!File.Exists(SourceFile) || File.ReadAllText(SourceFile) != AppId.ToString())
		{
			File.WriteAllText(SourceFile, AppId.ToString());
		}

		// Steam looks for it in the game's working directory: next to the exe (Binaries/<Platform>).
		RuntimeDependencies.Add("$(TargetOutputDir)/steam_appid.txt", SourceFile, StagedFileType.NonUFS);
	}
}
