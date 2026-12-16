#pragma once

#include "CoreMinimal.h"
#include "Engine/World.h"
#include "SteamLobbyTypes.generated.h"

DECLARE_LOG_CATEGORY_EXTERN(LogSteamLobbies, Log, All);

/** Who can find and join the lobby. Matches Steam's ELobbyType. */
UENUM(BlueprintType)
enum class ESteamLobbyVisibility : uint8
{
	/** Shows up in lobby searches. */
	Public,
	/** Only friends can see it (in the friends list) and join. */
	FriendsOnly,
	/** Only joinable through an invite. */
	Private,
	/** Hidden from everyone, joinable by ID only. */
	Invisible
};

/** How players get their team (when the lobby has teams). The host's game always has the final word. */
UENUM(BlueprintType)
enum class ESteamLobbyTeamAssignment : uint8
{
	/** Players switch freely to any team with room (Request Team). */
	FreeChoice,
	/** Players ask (Request Team); the host accepts with Set Player Team. */
	HostApproves,
	/** Players are placed on the smallest team; only the host moves them (Set Player Team, Auto Balance Teams). */
	AutoBalance
};

/** How far away (Steam region) lobbies can be. */
UENUM(BlueprintType)
enum class ESteamLobbyDistance : uint8
{
	/** Same region only. */
	Close,
	/** Same or nearby regions (Steam's default). */
	Default,
	/** About half the world away. */
	Far,
	/** No distance limit. Best for testing with App ID 480. */
	Worldwide
};

USTRUCT(BlueprintType)
struct STEAMLOBBIES_API FSteamLobbyCreateSettings
{
	GENERATED_BODY()

	/** Display name shown in lobby searches. Empty uses "<host name>'s lobby". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steam Lobbies")
	FString Name;

	/** Max players, host included (Steam allows up to 250). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steam Lobbies", meta = (ClampMin = "1", ClampMax = "250"))
	int32 MaxMembers = 4;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steam Lobbies")
	ESteamLobbyVisibility Visibility = ESteamLobbyVisibility::Public;

	/** Map to open as listen server. Empty uses the Default Lobby Map from Project Settings, else the engine's Entry map. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steam Lobbies")
	TSoftObjectPtr<UWorld> Map;

	/** Map the match starts on. The host can change it in the lobby (Set Match Map). Empty: Match Map from Project Settings, else the Game Default Map. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steam Lobbies")
	TSoftObjectPtr<UWorld> MatchMap;

	/** Free-form match mode ("deathmatch", "coop"...), shown in searches and passed to the match map as ?mode=. The host can change it in the lobby. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steam Lobbies")
	FString MatchMode;

	/** Players must give this password to join (Join Steam Lobby's Password). Empty: no password. Never stored on the lobby itself. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steam Lobbies")
	FString Password;

	/** Players can still join once the match started (they go straight to the match map). Off: Start Match closes the lobby. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steam Lobbies")
	bool bAllowJoinInProgress = false;

	/** Number of teams. -1: Team Count from Project Settings. 0: no teams (nothing team-related happens). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steam Lobbies|Teams", meta = (ClampMin = "-1", ClampMax = "16"))
	int32 TeamCount = -1;

	/** Max players per team. -1: Project Settings. 0: no limit. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steam Lobbies|Teams", meta = (ClampMin = "-1"))
	int32 MaxPlayersPerTeam = -1;

	/** Your own key/value pairs stored on the lobby (difficulty, region...). Readable in search results and filterable. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steam Lobbies")
	TMap<FString, FString> ExtraData;
};

/** Where a join is. Join Steam Lobby / Quick Play report these through On Join Stage Changed (e.g. for a loading screen). */
UENUM(BlueprintType)
enum class ESteamLobbyJoinStage : uint8
{
	/** No join in progress. */
	None,
	/** Asking Steam to enter the lobby. */
	Entering,
	/** In the Steam lobby, waiting for the host's address (the host is still opening the lobby). */
	WaitingForHost,
	/** Connecting to the host through Steam's relays. Times out after Connect Timeout (Project Settings). */
	Connecting,
	/** Connected; loading the host's map. */
	Loading,
	/** Done: on the host's map. */
	Joined,
	/** The join failed (On Lobby Error / the node's On Failure gives the reason). */
	Failed
};

USTRUCT(BlueprintType)
struct STEAMLOBBIES_API FSteamLobbySearchSettings
{
	GENERATED_BODY()

	/** Max lobbies Steam returns. Your game tag is filtered on Steam's side, so this only counts your own game's lobbies. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steam Lobbies", meta = (ClampMin = "1", ClampMax = "500"))
	int32 MaxResults = 50;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steam Lobbies")
	ESteamLobbyDistance Distance = ESteamLobbyDistance::Worldwide;

	/** Skip lobbies with no free slot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steam Lobbies")
	bool bOnlyWithFreeSlots = true;

	/** Only return lobbies whose ExtraData has exactly these values. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steam Lobbies")
	TMap<FString, FString> RequiredData;
};

USTRUCT(BlueprintType)
struct STEAMLOBBIES_API FSteamLobbyResult
{
	GENERATED_BODY()

	/** Steam lobby ID (64-bit, as a string because Blueprint has no uint64). Pass it to Join Steam Lobby. */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies")
	FString LobbyId;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies")
	FString Name;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies")
	FString HostName;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies")
	int32 NumMembers = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies")
	int32 MaxMembers = 0;

	/** Package path of the map the match starts on (empty: the host's project default). */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies")
	FString MatchMap;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies")
	FString MatchMode;

	/** Joining needs a password (give it to Join Steam Lobby). */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies")
	bool bHasPassword = false;

	/** The match is running (only listed when the host allows joining in progress). */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies")
	bool bInMatch = false;

	/** Estimated ping to the host in milliseconds, through Steam's relays. -1 when unknown (host's location not published yet). */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies")
	int32 PingMs = -1;

	/** Every key/value pair on the lobby, including ExtraData. */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies")
	TMap<FString, FString> Data;
};

USTRUCT(BlueprintType)
struct STEAMLOBBIES_API FSteamLobbyMember
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies")
	FString SteamId;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies")
	FString Name;

	/** Hosts the lobby's listen server. */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies")
	bool bIsOwner = false;

	/** Connected to the host's current map (has a player state there). Members are in the Steam lobby a moment before. */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies")
	bool bIsConnected = false;

	/** Ready flag on the lobby map. False while not connected, and during the match. */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies")
	bool bIsReady = false;

	/** Team index (0, 1...), -1 when the lobby has no teams or the host hasn't placed them yet. */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies")
	int32 Team = -1;
};

USTRUCT(BlueprintType)
struct STEAMLOBBIES_API FSteamLobbyChatMessage
{
	GENERATED_BODY()

	/** Empty for system messages ("X joined the lobby"). */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies")
	FString SenderSteamId;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies")
	FString SenderName;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies")
	FString Message;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies")
	bool bIsSystem = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FSteamLobbyEvent);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSteamLobbyChatEvent, const FSteamLobbyChatMessage&, Message);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSteamLobbyStringEvent, const FString&, Value);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FSteamLobbyReadyEvent, const FString&, SteamId, bool, bIsReady);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSteamLobbyJoinStageEvent, ESteamLobbyJoinStage, Stage);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSteamLobbyCountdownEvent, int32, SecondsLeft);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FSteamLobbyHostMigratedEvent, const FString&, NewHostSteamId, bool, bIsLocalPlayerHost);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FSteamLobbyOnlineEvent, bool, bOnline, const FString&, Reason);
