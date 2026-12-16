#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Engine/EngineBaseTypes.h"
#include "Containers/Ticker.h"
#include "SteamLobbyTypes.h"
#include "SteamLobbySubsystem.generated.h"

class APlayerController;
class APlayerState;
class UNetDriver;
class UTexture2D;
class UUserWidget;
class FSteamLobbyListener;
struct FUniqueNetIdRepl;

/**
 * Steam lobbies through the Steamworks API (no Online Subsystem sessions).
 *
 * Create: Steam lobby is created hidden, the host opens the lobby map as a SteamSockets listen
 * server, then the lobby stores the host's Steam ID and port and becomes joinable.
 * Join: enter the Steam lobby, read the host address from it, ClientTravel to steam.<HostId>:<Port>.
 *
 * Every lobby carries your game tag (Project Settings > Plugins > Steam Lobbies) and searches
 * filter on it on Steam's side, so App ID 480 only returns your own game's lobbies.
 *
 * Steam only works in Standalone/packaged games with the Steam client running (not in PIE).
 */
UCLASS()
class STEAMLOBBIES_API USteamLobbySubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	using FLobbyIdCallback = TFunction<void(bool bSuccess, const FString& LobbyId, const FString& Error)>;
	using FFindCallback = TFunction<void(bool bSuccess, const TArray<FSteamLobbyResult>& Lobbies, const FString& Error)>;
	using FQuickPlayCallback = TFunction<void(bool bSuccess, const FString& LobbyId, bool bCreatedLobby, const FString& Error)>;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	static USteamLobbySubsystem* Get(const UObject* WorldContextObject);

	// --- Native API (Blueprint uses the async nodes in SteamLobbyAsyncActions.h) ---

	/** Creates a lobby and opens its map as listen server. Calls back once the lobby is joinable. */
	void CreateLobby(const FSteamLobbyCreateSettings& Settings, FLobbyIdCallback OnComplete);

	/** Lists joinable lobbies with your game tag (and build version, if set). */
	void FindLobbies(const FSteamLobbySearchSettings& Settings, FFindCallback OnComplete);

	/** Enters the lobby and travels to its host. Calls back once the game map is loaded as a client. Password: for lobbies that have one. */
	void JoinLobby(const FString& LobbyId, FLobbyIdCallback OnComplete, const FString& Password = FString());

	/**
	 * Joins the best open lobby (free slot, not in a match, lowest ping, fullest first), trying the next
	 * one if Steam refuses, or creates a lobby with CreateSettings when none fits.
	 * MaxPingMs > 0 skips lobbies with a higher (or unknown) ping.
	 */
	void QuickPlay(const FSteamLobbySearchSettings& SearchSettings, const FSteamLobbyCreateSettings& CreateSettings, int32 MaxPingMs, FQuickPlayCallback OnComplete);

	/** Where the current join is (None when no join is in progress). */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	ESteamLobbyJoinStage GetJoinStage() const { return JoinStage; }

	/** Each step of a join: entering, waiting for the host, connecting, loading, then joined or failed. */
	UPROPERTY(BlueprintAssignable, Category = "Steam Lobbies")
	FSteamLobbyJoinStageEvent OnJoinStageChanged;

	// --- Lobby state ---

	/** False in PIE, without the Steam client, or when the Steam online subsystem failed to start. */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	bool IsSteamAvailable() const;

	/**
	 * Steam is running and connected to Steam's servers (lobbies need both). False e.g. when this Steam account
	 * signed in somewhere else (another PC, a sandbox): Steam then stays offline until restarted.
	 */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	bool IsSteamOnline() const;

	/** Why Steam can't be used right now, for the player (empty when online). */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	FString GetSteamOfflineReason() const;

	/** Steam lost or got back its connection to Steam's servers. Gives the reason when offline. */
	UPROPERTY(BlueprintAssignable, Category = "Steam Lobbies")
	FSteamLobbyOnlineEvent OnSteamOnlineChanged;

	/** Called by FSteamLobbyListener (Steam's server connection callbacks). */
	void HandleSteamConnectionChanged(bool bOnline, int32 Result);

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	bool IsInLobby() const { return CurrentLobbyId != 0; }

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	FString GetCurrentLobbyId() const;

	/**
	 * True on the host (the player running the lobby's listen server). Based on the host Steam ID stored
	 * on the lobby, not on Steam's lobby owner: when the host leaves, Steam hands the lobby to another
	 * member, who must not act as host before its connection drops.
	 */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	bool IsLobbyOwner() const;

	/** Everyone in the Steam lobby, with their ready state once they are connected to the host's map. */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	TArray<FSteamLobbyMember> GetLobbyMembers() const;

	/** Display name of the current lobby. */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	FString GetCurrentLobbyName() const;

	/** Steam ID of the player hosting the current lobby's listen server. */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	FString GetHostSteamId() const;

	/** Max players of the current lobby, host included. 0 when not in a lobby. */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	int32 GetLobbyMaxMembers() const;

	/**
	 * Last lobby error (failed create/join, lost connection to the host), then clears it.
	 * A failed join usually ends on another map, so the main menu shows this when it opens.
	 */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	FString ConsumeLastError();

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	FString GetLobbyData(const FString& Key) const;

	/** Host only. Everyone in the lobby gets On Lobby Data Changed. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	bool SetLobbyData(const FString& Key, const FString& Value);

	/** Host only. A non-joinable lobby is hidden from searches and refuses joins (use it once the match starts). */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	bool SetLobbyJoinable(bool bJoinable);

	/** Leaves the Steam lobby. With bOpenMainMenu, also disconnects by opening the Main Menu Map (the host's listen server closes, kicking everyone). */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void LeaveLobby(bool bOpenMainMenu = true);

	/** Opens the Steam overlay invite dialog for the current lobby. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	bool ShowInviteOverlay();

	/** Puts the current lobby ID on the clipboard, for friends to paste into Join by ID. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	bool CopyLobbyIdToClipboard();

	/** Opens this player's Steam profile in the Steam overlay. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	bool ShowPlayerProfile(const FString& SteamId);

	/** Opens the Steam overlay's "add friend" dialog for this player. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	bool ShowAddFriend(const FString& SteamId);

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	bool IsFriend(const FString& SteamId) const;

	// --- Reconnect ---

	/** True after this player lost the connection during a match, while the lobby may still be there (for 10 minutes). */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	bool CanRejoin() const;

	/** Name of the lobby Rejoin goes back to. */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	FString GetRejoinLobbyName() const { return RejoinLobbyName; }

	/** Joins the lobby this player dropped from (same password), straight back into its match. Progress: On Join Stage Changed. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void RejoinLastMatch();
	/** Rejoin Last Match with a callback (native). */
	void Rejoin(FLobbyIdCallback OnComplete);

	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void ForgetRejoin();

	// --- Host migration (Project Settings: Host Migration) ---
	// While the match runs, the host keeps picking a successor: the player with the best ping to everyone else.
	// If the host leaves or crashes, the successor opens the same map as the new host and everyone reconnects.
	// The match map starts over: restore it from the save data below (Is Migrated Match tells you when).

	/** True on the map the new host opened after a migration (and for the players who followed). Also the ?migrated=1 URL option. */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	bool IsMigratedMatch() const { return bMigratedMatch; }

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	bool IsHostMigrating() const { return PendingOp == EPendingOp::Migrating; }

	/** Who becomes host if the host leaves (empty when alone). */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	FString GetSuccessorSteamId() const;

	/** Host: match state to keep through a migration (score, time left...). Stored on the lobby: save every few seconds, not every frame. Cleared when a match starts. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	bool SetMatchSaveData(const FString& Key, const FString& Value);

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	FString GetMatchSaveData(const FString& Key) const;

	/** Host: one player's state to keep through a migration (position, health, team...), by Steam ID. Same limits as Set Match Save Data. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	bool SetPlayerSaveData(const FString& SteamId, const FString& Key, const FString& Value);

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	FString GetPlayerSaveData(const FString& SteamId, const FString& Key) const;

	/** The host is gone: the match is moving to the new host (gives their Steam ID, or empty while it's being decided). */
	UPROPERTY(BlueprintAssignable, Category = "Steam Lobbies")
	FSteamLobbyStringEvent OnHostMigrationStarted;

	/** The match runs on its new host (fires on every player once on the new host's map). Restore from the save data here or in your game mode. */
	UPROPERTY(BlueprintAssignable, Category = "Steam Lobbies")
	FSteamLobbyHostMigratedEvent OnHostMigrated;

	/** Text for a loading screen: what the join, the travel or the migration is doing right now. */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	FText GetLoadingText() const;

	// --- Member data (per player, set by each player for themselves) ---

	/** Sets a key/value on the local player in the lobby (team, character, color...). Everyone gets On Member Data Changed. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	bool SetMemberData(const FString& Key, const FString& Value);

	/** A lobby member's value for Key (empty if unset). */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	FString GetMemberData(const FString& SteamId, const FString& Key) const;

	/** A lobby member changed their member data. Gives their Steam ID. */
	UPROPERTY(BlueprintAssignable, Category = "Steam Lobbies")
	FSteamLobbyStringEvent OnMemberDataChanged;

	// --- Ready and match start (on the lobby map, which needs SteamLobbyGameMode) ---

	/** Sets the local player's ready flag. False when this map's game mode doesn't use SteamLobbyPlayerState. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	bool SetReady(bool bReady);

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	bool IsLocalPlayerReady() const;

	/** Ready flag of a connected player. False if they aren't connected to this map yet. */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	bool IsPlayerReady(const FString& SteamId) const;

	/** True when every connected player (host included) is ready. Works on clients too. */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	bool AreAllPlayersReady() const;

	/** Host only: true when Start Match would work now (on the lobby map, and everyone ready if required). */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	bool CanStartMatch(bool bRequireAllReady = true) const;

	/**
	 * Host only: takes everyone to the match map. Empty Map: Match Map from Project Settings, else the Game Default Map.
	 * bCloseLobby hides the lobby from searches and stops new joins until Return To Lobby.
	 */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	bool StartMatch(TSoftObjectPtr<UWorld> Map, bool bRequireAllReady = true, bool bCloseLobby = true);

	// --- Lobby settings (host only; everyone gets On Lobby Data Changed) ---

	/** Host: the map Start Match takes everyone to. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	bool SetMatchMap(TSoftObjectPtr<UWorld> Map);

	/** The lobby's match map, else Match Map from Project Settings, else the Game Default Map. */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	TSoftObjectPtr<UWorld> GetMatchMap() const;

	/** Host: free-form match mode. The match map gets it as the ?mode= URL option (Parse Option on the game mode's Options String). */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	bool SetMatchMode(const FString& Mode);

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	FString GetMatchMode() const;

	/** Host: max players, host included. Can't go below the players already in the lobby. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	bool SetMaxMembers(int32 MaxMembers);

	/** Host: password new players must give. Empty removes it. Players already in stay. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	bool SetLobbyPassword(const FString& Password);

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	bool IsLobbyPasswordProtected() const;

	/** The last failed join needed a password (none given, or a wrong one): ask the player for it and join again. */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	bool LastJoinNeedsPassword() const { return bLastJoinNeedsPassword; }

	/** Lobby ID of the last join started (e.g. to join it again with a password). */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	FString GetLastJoinLobbyId() const { return LastJoinLobbyId; }

	/** The last failed join never left this map. False: it had started connecting, and the menu reopens (showing Consume Last Error). */
	bool LastJoinFailedBeforeTravel() const { return bLastJoinFailedBeforeTravel; }

	/** Host: whether players can still join once the match started. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	bool SetAllowJoinInProgress(bool bAllow);

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	bool IsJoinInProgressAllowed() const;

	// --- Teams (optional: Team Count in Project Settings or the create settings; 0 = no teams) ---
	// The host decides: players ask with Request Team, the host's game writes the final team on the lobby.
	// Every player always has a team (the host places newcomers on the smallest one). Your match game mode
	// reads Get Team(Steam Id) and applies it the way your game works (GAS tag, team ID...).

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies|Teams")
	bool AreTeamsEnabled() const { return GetTeamCount() > 0; }

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies|Teams")
	int32 GetTeamCount() const;

	/** 0: no limit. */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies|Teams")
	int32 GetMaxPlayersPerTeam() const;

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies|Teams")
	ESteamLobbyTeamAssignment GetTeamAssignment() const;

	/** Team Names from Project Settings, else "Team 1", "Team 2"... */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies|Teams")
	FString GetTeamName(int32 Team) const;

	/** A lobby member's team, -1 if none (no teams, or not placed yet). */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies|Teams")
	int32 GetTeam(const FString& SteamId) const;

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies|Teams")
	int32 GetLocalTeam() const { return GetTeam(GetLocalSteamId()); }

	/** The team this member asked for (-1: none). With Host Approves, a request different from Get Team is pending. */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies|Teams")
	int32 GetRequestedTeam(const FString& SteamId) const;

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies|Teams")
	TArray<FSteamLobbyMember> GetTeamMembers(int32 Team) const;

	/**
	 * The local player asks for a team. Free Choice: granted if it has room. Host Approves: waits for the host.
	 * Auto Balance: refused (only the host moves players). The host's own request is applied at once.
	 */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies|Teams")
	bool RequestTeam(int32 Team);

	/** Host: puts a player on a team (respects Max Players Per Team). Also how the host accepts a request. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies|Teams")
	bool SetPlayerTeam(const FString& SteamId, int32 Team);

	/** Host: moves players from the biggest teams to the smallest until sizes are at most 1 apart. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies|Teams")
	bool AutoBalanceTeams();

	/** Every member is on a team and team sizes are at most 1 apart. True when the lobby has no teams. */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies|Teams")
	bool AreTeamsBalanced() const;

	/** A team or a team request changed (fires on every machine). */
	UPROPERTY(BlueprintAssignable, Category = "Steam Lobbies|Teams")
	FSteamLobbyEvent OnTeamsChanged;

	// --- Start countdown (host starts it; every machine gets the ticks) ---

	/**
	 * Host: "Match starts in N...", then Start Match. Cancelled when someone joins or leaves, or (with
	 * bRequireAllReady) when someone isn't ready anymore.
	 */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	bool StartMatchCountdown(float Seconds = 5.f, bool bRequireAllReady = true);

	/** Host: stops the countdown. Everyone gets On Countdown Cancelled. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	bool CancelMatchCountdown();

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	bool IsCountdownActive() const { return CountdownTicker.IsValid(); }

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	float GetCountdownSecondsLeft() const;

	/** Every whole second of the countdown (5, 4, ... 0), on every machine. */
	UPROPERTY(BlueprintAssignable, Category = "Steam Lobbies")
	FSteamLobbyCountdownEvent OnCountdownTick;

	/** The countdown stopped before the match started. Gives a readable reason. */
	UPROPERTY(BlueprintAssignable, Category = "Steam Lobbies")
	FSteamLobbyStringEvent OnCountdownCancelled;

	/** A player connected to or left the current map, or their Steam ID arrived (players of SteamLobbyPlayerState). */
	UPROPERTY(BlueprintAssignable, Category = "Steam Lobbies")
	FSteamLobbyEvent OnPlayersChanged;

	/** A connected player's ready flag changed. Fires on every machine. */
	UPROPERTY(BlueprintAssignable, Category = "Steam Lobbies")
	FSteamLobbyReadyEvent OnReadyChanged;

	/** Called by SteamLobbyPlayerState. */
	void NotifyPlayersChanged();
	void NotifyReadyChanged(const FString& SteamId, bool bIsReady);

	// --- Built-in screens ---

	/** Opens the main menu: the Main Menu Map, or the engine's empty Entry map with the built-in menu. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void OpenMainMenu();

	/** The built-in screen currently shown (main menu or lobby), if any. */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	UUserWidget* GetCurrentScreen() const { return CurrentScreen.Get(); }

	// --- Match ---

	/** In a lobby but not on the lobby map: the match is running. */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	bool IsInMatch() const;

	/** Host only, during the match: takes everyone back to the lobby screen (ready flags reset, lobby joinable again). */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	bool ReturnToLobby();

	/**
	 * Called by SteamLobbyGameMode when the host starts the match: marks the lobby "in match", closes it to new
	 * players (they can still come back: the roster is kept for Rejoin), and remembers the map URL for host migration.
	 */
	void NotifyMatchStarting(bool bCloseLobby, const FString& MatchUrl);

	/** Opens or closes the match menu (Resume / Invite / Back to lobby / Leave). Escape does this during the match. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void SetMatchMenuOpen(bool bOpen);

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	bool IsMatchMenuOpen() const { return MatchMenu.IsValid(); }

	/** True when the match menu may open: during a match, with the built-in screens on. */
	bool CanOpenMatchMenu() const;

	/** Host only: removes a player from the lobby and the game. They can't come back to this lobby. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	bool KickPlayer(const FString& SteamId);

	// --- Chat ---

	/** Sends a lobby chat message (Steam lobby chat, up to 512 characters). */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	bool SendChatMessage(const FString& Message);

	/** Hides a player's chat messages from now on (this player only, until the game closes). */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void SetPlayerMuted(const FString& SteamId, bool bMuted);

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	bool IsPlayerMuted(const FString& SteamId) const { return MutedPlayers.Contains(SteamId); }

	/** Chat messages since this player entered the lobby, including "X joined/left" lines. */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	const TArray<FSteamLobbyChatMessage>& GetChatHistory() const { return ChatHistory; }

	UPROPERTY(BlueprintAssignable, Category = "Steam Lobbies")
	FSteamLobbyChatEvent OnChatMessage;

	// --- Steam users ---

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	FString GetLocalSteamId() const;

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	FString GetPersonaName(const FString& SteamId) const;

	/**
	 * Large Steam avatar (184x184) as a texture, cached per user. Returns null while Steam is still
	 * downloading it: On Avatar Loaded then fires with that Steam ID, call this again.
	 */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	UTexture2D* GetAvatar(const FString& SteamId);

	/** Steam ID of a connected player (from their unique net ID). Empty if not a Steam player. */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	static FString GetSteamIdOfPlayer(const APlayerState* PlayerState);

	// --- Events ---

	/** Someone joined or left the current lobby. */
	UPROPERTY(BlueprintAssignable, Category = "Steam Lobbies")
	FSteamLobbyEvent OnLobbyMembersChanged;

	/** Lobby data changed (host called Set Lobby Data). */
	UPROPERTY(BlueprintAssignable, Category = "Steam Lobbies")
	FSteamLobbyEvent OnLobbyDataChanged;

	/** The player accepted a Steam invite. Gives the lobby ID; joined automatically when Auto Join Invites is on. */
	UPROPERTY(BlueprintAssignable, Category = "Steam Lobbies")
	FSteamLobbyStringEvent OnInviteAccepted;

	/** Lost the lobby outside of a Create/Join call: connection to the host lost, invite join failed... Gives a readable reason. */
	UPROPERTY(BlueprintAssignable, Category = "Steam Lobbies")
	FSteamLobbyStringEvent OnLobbyError;

	/** A Steam avatar finished downloading. Gives the Steam ID. */
	UPROPERTY(BlueprintAssignable, Category = "Steam Lobbies")
	FSteamLobbyStringEvent OnAvatarLoaded;

	// --- Called by FSteamLobbyListener on the game thread ---

	void HandleLobbyCreated(int32 Result, uint64 LobbyId, bool bIOFailure);
	void HandleLobbyList(uint32 NumLobbies, bool bIOFailure);
	void HandleLobbyEntered(uint64 LobbyId, uint32 Response, bool bIOFailure);
	void HandleLobbyChatUpdate(uint64 LobbyId, uint64 ChangedUser, uint32 StateChange);
	void HandleLobbyDataUpdate(uint64 LobbyId, uint64 Member, bool bSuccess);
	void HandleJoinRequested(uint64 LobbyId);
	void HandleAvatarLoaded(uint64 SteamId);
	void HandleLobbyChatMessage(uint64 LobbyId, uint64 Sender, int32 ChatId);
	void HandleRichPresenceJoinRequested(const FString& ConnectString);

private:
	enum class EPendingOp : uint8 { None, Creating, OpeningListen, Entering, WaitingForHost, Travelling, Migrating };

	// Host migration
	/** The connection to the host dropped, or the host left the Steam lobby: find out which, then move to the successor. */
	void BeginHostLost(const FString& Reason);
	bool TickMigration(float DeltaTime);
	void FinishMigrationFailed(const FString& Error);
	/** Host: picks the successor (best average ping to the others) every few seconds. */
	bool TickElectSuccessor(float DeltaTime);
	void StartSuccessorElection();
	bool IsLobbyMember(const FString& SteamId) const;
	/** Lobby data keys starting with Prefix (save data). */
	void DeleteLobbyDataWithPrefix(const FString& Prefix);
	/** The map URL ("/Game/Map?listen?mode=x") the host runs now, for the successor to open. */
	void PublishCurrentMapUrl(const FString& Url);
	/** Rejoin memory, set when a client loses the match. */
	void RememberForRejoin();

	// Teams
	/** Host: places members without a (valid, non-full) team, applies Free Choice requests. */
	void ProcessTeams();
	void WriteTeam(const FString& SteamId, int32 Team);
	/** Members of Team right now, not counting ExcludeSteamId. */
	int32 CountTeam(int32 Team, const FString& ExcludeSteamId = FString()) const;
	bool TeamHasRoom(int32 Team, const FString& ForSteamId) const;
	/** Smallest team with room for this player (lowest index on ties), -1 if all full. */
	int32 PickTeamWithRoom(const FString& ForSteamId) const;
	/** Fires On Teams Changed when teams or requests differ from last time. */
	void CheckTeamsChanged();
	FString LastTeamsSignature;

	// Loading screen
	void UpdateLoadingOverlay();
	void SetupMovieLoadingScreen(const FString& MapName);

	// In-match chat overlay
	friend class FSteamMatchMenuInput;
	/** Enter opens the chat line during the match; Escape closes it. True when the key was used. */
	bool HandleChatKey(bool bEnter, bool bEscape);
	void ShowChatOverlay(APlayerController* PlayerController);

	void HandlePostLoadMap(UWorld* World);
	void HandleLobbyMapLoaded(UWorld* World);
	void HandleNetworkFailure(UWorld* World, UNetDriver* NetDriver, ENetworkFailure::Type FailureType, const FString& Error);
	void HandleTravelFailure(UWorld* World, ETravelFailure::Type FailureType, const FString& Error);

	void TryTravelToHost();
	void FinishCreate(bool bSuccess, const FString& Error);
	void FinishJoin(bool bSuccess, const FString& Error);
	void LeaveSteamLobby();
	FString ResolveLobbyMap(const TSoftObjectPtr<UWorld>& Map) const;
	FString GetMainMenuMapPath() const;
	bool IsOurWorld(const UWorld* World) const;

	/** Startup: send the game to the main menu unless disabled, in the editor, or on a server. */
	bool ShouldOpenMenuAtStartup(const UWorld* World) const;
	/** Picks the screen for this map (lobby screen on the lobby map, main menu on the menu map) and shows it once the local player controller exists. */
	void UpdateScreen(UWorld* World);
	bool TickShowScreen(float DeltaTime);
	void RemoveScreen();

	/** "Join Game" in the Steam friends list: connect string while in a joinable lobby, cleared otherwise. */
	void UpdateRichPresence();
	/** Host: stores its Steam relay ping location on the lobby so the lobby list can show ping. Retries until Steam has measured it. */
	bool TickPublishPingLocation(float DeltaTime);
	/** Client: leaves when the host put us on the lobby's kicked list. */
	bool CheckKicked();
	bool IsLocalPlayerKicked() const;
	void AddChatMessage(const FSteamLobbyChatMessage& Message);
	void RemoveMatchMenu(bool bRestoreGameInput);
	FString GetLobbyMapPath() const;
	/** The lobby map as a listen URL (with the lobby game mode for the engine's Entry map). */
	FString GetLobbyMapUrl() const;
	/**
	 * After losing the lobby (kicked, connection to the host lost, create failed): the built-in menu,
	 * else the project's Main Menu Map, else (only when we must leave the current map) the Game Default Map.
	 */
	void OpenMenuAfterLosingLobby(bool bMustLeaveMap);
	/** Host, on every map (any game mode): refuses kicked players and, with a password, players who didn't give it. */
	void HandleGameModePreLogin(class AGameModeBase* GameMode, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage);
	/** What a member must put in their slk_pw member data: a hash of the password, the lobby and their own Steam ID (so it can't be copied from another member). */
	static FString MakePasswordProof(const FString& Password, uint64 LobbyId, const FString& SteamId);

	void SetJoinStage(ESteamLobbyJoinStage Stage);
	void HandlePreLoadMap(const FWorldContext& WorldContext, const FString& MapName);
	void QuickPlayTryJoin(TArray<FString> Candidates, int32 Index, FSteamLobbyCreateSettings CreateSettings, FQuickPlayCallback OnComplete);

	/** Applies the lobby's countdown value (host and clients alike): starts, cancels or ends the local countdown. */
	void ApplyCountdown(const FString& Value);
	void StopCountdown();
	bool TickCountdown(float DeltaTime);
	void CancelCountdownBecause(const FString& Reason);
	/** Host: the countdown's player count changed, or someone isn't ready. Empty when it can go on. */
	FString GetCountdownCancelReason() const;

	/** Player state of a connected player on the current map, by Steam ID. */
	APlayerState* FindPlayerState(const FString& SteamId) const;
	class ASteamLobbyPlayerState* GetLocalLobbyPlayerState() const;

	TWeakObjectPtr<UUserWidget> CurrentScreen;
	TWeakObjectPtr<UUserWidget> MatchMenu;
	TSharedPtr<class IInputProcessor> MatchMenuInput;
	bool bCursorVisibleBeforeMatchMenu = false;
	FString CurrentMapPath;
	TArray<FSteamLobbyChatMessage> ChatHistory;
	FTSTicker::FDelegateHandle PingTicker;
	TWeakObjectPtr<UWorld> ScreenWorld;
	UPROPERTY(Transient)
	TSubclassOf<UUserWidget> PendingScreenClass;
	FTSTicker::FDelegateHandle ScreenTicker;
	double ScreenWaitStart = 0.0;
	bool bScreenInputActive = false;
	bool bStartupHandled = false;

	TSharedPtr<FSteamLobbyListener> Listener;

	uint64 CurrentLobbyId = 0;
	EPendingOp PendingOp = EPendingOp::None;
	FString LastError;

	FSteamLobbyCreateSettings PendingCreateSettings;
	FLobbyIdCallback PendingCreateCallback;
	FLobbyIdCallback PendingJoinCallback;
	FFindCallback PendingFindCallback;
	/** Searches asked for while another one runs (Steam handles one at a time). */
	struct FQueuedFind
	{
		FSteamLobbySearchSettings Settings;
		FFindCallback Callback;
	};
	TArray<FQueuedFind> QueuedFinds;

	/** Lobby ID from the "+connect_lobby" launch argument (game started from a Steam invite). */
	uint64 LaunchLobbyId = 0;

	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<UTexture2D>> AvatarCache;

	/** Host only: the lobby's password (never written to the lobby). */
	FString HostPassword;
	/** The password this player joined (or created) the lobby with: a successor becomes host with it. */
	FString LobbyPassword;

	FString RejoinLobbyId;
	FString RejoinLobbyName;
	FString RejoinPassword;
	double RejoinTime = 0.0;

	bool bMigratedMatch = false;
	/** Migration: the host we lost, when it started, whether the successor (us) is already re-hosting. */
	FString MigrationOldHost;
	double MigrationStart = 0.0;
	bool bMigrationHostConfirmedGone = false;
	bool bReHosting = false;
	bool bOwnerHandedOver = false;
	/** The join in progress follows a migration (On Host Migrated when it lands). */
	bool bJoiningAfterMigration = false;
	FTSTicker::FDelegateHandle MigrationTicker;
	FTSTicker::FDelegateHandle SuccessorTicker;

	TWeakObjectPtr<UUserWidget> LoadingOverlay;
	/** Loading Widget Class instance shown by the movie player during a map load (kept alive until the map is loaded). */
	UPROPERTY(Transient)
	TObjectPtr<UUserWidget> MapLoadWidget;
	TWeakObjectPtr<class USteamChatOverlayWidget> ChatOverlay;
	/** Client: password given to the join in progress. */
	FString PendingJoinPassword;
	bool bLastJoinNeedsPassword = false;
	FString LastJoinLobbyId;
	TSet<FString> MutedPlayers;
	bool bChatFilterReady = false;
	/** EResult of the last "disconnected from Steam's servers" (0: none seen). */
	int32 LastSteamDisconnectResult = 0;
	bool bLastKnownSteamOnline = true;
	FDelegateHandle GameModePreLoginHandle;

	ESteamLobbyJoinStage JoinStage = ESteamLobbyJoinStage::None;
	/** Set by FinishJoin: the last failed join never left this map (Quick Play then tries the next lobby). */
	bool bLastJoinFailedBeforeTravel = false;
	FTSTicker::FDelegateHandle ConnectTimeout;
	/** Steam sometimes never answers a call (backend trouble): give up on a search / create / enter after a while. */
	FTSTicker::FDelegateHandle FindTimeout;
	FTSTicker::FDelegateHandle SteamCallTimeout;
	void StartSteamCallTimeout(EPendingOp Op);

	FTSTicker::FDelegateHandle CountdownTicker;
	FString AppliedCountdownValue;
	double CountdownEndTime = 0.0;
	int32 LastCountdownTick = -1;
	int32 CountdownSequence = 0;
	bool bCountdownRequireAllReady = true;
	int32 CountdownPlayerCount = 0;
	int32 CountdownMemberCount = 0;

	FDelegateHandle PreLoadMapHandle;
	FDelegateHandle PostLoadMapHandle;
	FDelegateHandle NetworkFailureHandle;
	FDelegateHandle TravelFailureHandle;
	FTSTicker::FDelegateHandle HostWaitTimeout;
};
