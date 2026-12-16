#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Engine/World.h"
#include "SteamLobbyTypes.h"
#include "SteamLobbySettings.generated.h"

class UUserWidget;

/** Project Settings > Plugins > Steam Lobbies. Saved to DefaultGame.ini. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Steam Lobbies"))
class STEAMLOBBIES_API USteamLobbySettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	USteamLobbySettings();

	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

	/**
	 * Tag stored on every lobby you create. Searches only return lobbies with the same tag,
	 * so on the shared test App ID 480 you only see your own game's lobbies.
	 * Empty uses this project's Project ID (Project Settings > Description), which is unique per project,
	 * or the project name if no Project ID was saved.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Filtering")
	FString GameTag;

	/** Optional. When set, only lobbies made by a build with the same value are listed and joinable. Bump it when you change replicated code. */
	UPROPERTY(Config, EditAnywhere, Category = "Filtering")
	FString BuildVersion;

	// Everything below works when left empty: the menu and the lobby then run on the engine's
	// empty Entry map with the plugin's own game modes and screens.

	/** Map the host opens as a listen server when a lobby is created. Empty: the engine's Entry map with SteamLobbyGameMode. */
	UPROPERTY(Config, EditAnywhere, Category = "Maps", meta = (AllowedClasses = "/Script/Engine.World"))
	TSoftObjectPtr<UWorld> DefaultLobbyMap;

	/** Map of the main menu. Empty: the engine's Entry map with SteamMenuGameMode. */
	UPROPERTY(Config, EditAnywhere, Category = "Maps", meta = (AllowedClasses = "/Script/Engine.World"))
	TSoftObjectPtr<UWorld> MainMenuMap;

	/** Map the lobby screen's Start button takes everyone to. Empty: the Game Default Map (Project Settings > Maps & Modes). */
	UPROPERTY(Config, EditAnywhere, Category = "Maps", meta = (AllowedClasses = "/Script/Engine.World"))
	TSoftObjectPtr<UWorld> MatchMap;

	/** Maps the host can pick from on the built-in lobby screen. Empty: no picker, the match uses Match Map. */
	UPROPERTY(Config, EditAnywhere, Category = "Maps", meta = (AllowedClasses = "/Script/Engine.World"))
	TArray<TSoftObjectPtr<UWorld>> MatchMapChoices;

	/** Match modes the host can pick from on the built-in lobby screen ("Deathmatch", "Coop"...). Empty: no mode picker. */
	UPROPERTY(Config, EditAnywhere, Category = "Maps")
	TArray<FString> MatchModeChoices;

	/** Seconds of "Match starts in..." after the host presses Start on the built-in lobby screen. 0 starts at once. */
	UPROPERTY(Config, EditAnywhere, Category = "Match", meta = (ClampMin = "0", ClampMax = "60"))
	float StartCountdownSeconds = 5.f;

	/**
	 * Teams (optional). 0: no teams, and nothing team-related happens. 2 or more: every player gets a team in the
	 * lobby (Get Team), kept through the match, rejoins and host migrations; your game mode reads it.
	 * A lobby's create settings can override this (e.g. no teams for a free-for-all mode).
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Teams", meta = (ClampMin = "0", ClampMax = "16"))
	int32 TeamCount = 0;

	/** Max players per team (5 for 5v5). 0: no limit. */
	UPROPERTY(Config, EditAnywhere, Category = "Teams", meta = (ClampMin = "0"))
	int32 MaxPlayersPerTeam = 0;

	UPROPERTY(Config, EditAnywhere, Category = "Teams")
	ESteamLobbyTeamAssignment TeamAssignment = ESteamLobbyTeamAssignment::FreeChoice;

	/** Start Match (and its countdown) needs every player on a team and team sizes at most 1 apart. */
	UPROPERTY(Config, EditAnywhere, Category = "Teams")
	bool bRequireBalancedTeams = false;

	/** Display names (Get Team Name). Empty or missing: "Team 1", "Team 2"... */
	UPROPERTY(Config, EditAnywhere, Category = "Teams")
	TArray<FString> TeamNames;

	/** Lobbies hosted from the built-in menu let players join once the match started. Nodes use the create settings' own flag. */
	UPROPERTY(Config, EditAnywhere, Category = "Match")
	bool bAllowJoinInProgress = false;

	/**
	 * Shipping / Test packages get a steam_appid.txt next to the game exe (with SteamDevAppId), so Steam starts
	 * when the game isn't launched by the Steam client. Turn off for a real Steam release, where Steam launches
	 * the game. Read at build time: rebuild after changing it.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Packaging")
	bool bStageSteamAppIdFile = true;

	/**
	 * When the host leaves or crashes, the player with the best ping to everyone becomes host, opens the same
	 * map and everyone reconnects (a few seconds). The match restarts on that map: restore it from the
	 * subsystem's save data (Is Migrated Match). Off: everyone goes back to the main menu.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Match")
	bool bHostMigration = true;

	/**
	 * The plugin's own screens, drawn in code. Off: they never show; only the Widget Blueprints you set below do
	 * (main menu, lobby, match menu, loading, chat), still filled and run by the plugin. A screen with no Widget
	 * Blueprint set is then not shown at all. On: a screen with no Widget Blueprint uses the code-drawn one.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "UI")
	bool bUseDefaultUI = true;

	/** Loading screen while joining, during map loads and host migrations (Loading Widget Class, else the code-drawn one). */
	UPROPERTY(Config, EditAnywhere, Category = "UI")
	bool bShowLoadingScreen = true;

	/**
	 * Optional custom loading screen (a WBP, best based on SteamLoadingWidget): the overlay for joins and migrations, and the
	 * map-load screen. During a map load it's only drawn (no tick, timers or animations: the game thread is busy). Empty: built-in.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "UI")
	TSoftClassPtr<UUserWidget> LoadingWidgetClass;

	/** During the match, Enter opens a chat line at the bottom of the screen; messages fade out after a few seconds. Needs Show Built In Screens. */
	UPROPERTY(Config, EditAnywhere, Category = "UI")
	bool bInMatchChat = true;

	/** Optional custom in-match chat (a WBP based on SteamChatOverlayWidget). */
	UPROPERTY(Config, EditAnywhere, Category = "UI")
	TSoftClassPtr<UUserWidget> ChatOverlayWidgetClass;

	/** Lobby chat goes through Steam's text filter (each player's own Steam profanity settings). */
	UPROPERTY(Config, EditAnywhere, Category = "Chat")
	bool bFilterChat = true;

	/** A join gives up when the connection to the host isn't made after this many seconds. */
	UPROPERTY(Config, EditAnywhere, Category = "Match", meta = (ClampMin = "5", ClampMax = "120"))
	float ConnectTimeoutSeconds = 30.f;

	/**
	 * Send the game to the main menu when it starts: the Main Menu Map, else (built-in screens only) the Entry map with the
	 * built-in menu. Standalone and packaged games only (never in PIE); skip once with -NoSteamMenu.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "UI")
	bool bOpenMenuOnStartup = true;

	/** Show the main menu screen on the menu map and the lobby screen on the lobby map: your Main Menu / Lobby Widget Class, else the code-drawn one (Use Default UI). */
	UPROPERTY(Config, EditAnywhere, Category = "UI")
	bool bShowBuiltInScreens = true;

	/** Optional custom main menu (a WBP based on SteamMainMenuWidget). Empty: the built-in one. */
	UPROPERTY(Config, EditAnywhere, Category = "UI")
	TSoftClassPtr<UUserWidget> MainMenuWidgetClass;

	/** Optional custom lobby screen (a WBP based on SteamLobbyWidget). Empty: the built-in one. */
	UPROPERTY(Config, EditAnywhere, Category = "UI")
	TSoftClassPtr<UUserWidget> LobbyWidgetClass;

	/** During the match, Escape (or the gamepad's Start/Menu button) opens the match menu. Turn off if your game has its own pause menu: call Set Match Menu Open from it instead. */
	UPROPERTY(Config, EditAnywhere, Category = "UI")
	bool bMatchMenuOnEscape = true;

	/** Optional custom match menu (a WBP based on SteamMatchMenuWidget). Empty: the built-in one. */
	UPROPERTY(Config, EditAnywhere, Category = "UI")
	TSoftClassPtr<UUserWidget> MatchMenuWidgetClass;

	/** Join automatically when the player accepts a Steam invite (overlay or friends list). Otherwise only On Invite Accepted fires. */
	UPROPERTY(Config, EditAnywhere, Category = "Invites")
	bool bAutoJoinInvites = true;

	/** The tag actually used: GameTag, or the Project ID when empty. */
	FString GetEffectiveGameTag() const;

	// What actually shows. A screen needs its Widget Blueprint, or Use Default UI for the code-drawn one.
	bool HasScreen(const TSoftClassPtr<UUserWidget>& WidgetClass) const { return bUseDefaultUI || !WidgetClass.IsNull(); }
	bool ShowsMainMenuScreen() const { return bShowBuiltInScreens && HasScreen(MainMenuWidgetClass); }
	bool ShowsLobbyScreen() const { return bShowBuiltInScreens && HasScreen(LobbyWidgetClass); }
	bool ShowsLoadingScreen() const { return bShowLoadingScreen && HasScreen(LoadingWidgetClass); }
	bool ShowsInMatchChat() const { return bShowBuiltInScreens && bInMatchChat && HasScreen(ChatOverlayWidgetClass); }
	bool OpensMatchMenuOnEscape() const { return bShowBuiltInScreens && bMatchMenuOnEscape && HasScreen(MatchMenuWidgetClass); }
};
