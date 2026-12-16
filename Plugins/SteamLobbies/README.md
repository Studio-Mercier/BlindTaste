# Steam Lobbies

Steam multiplayer for Unreal Engine 5.8, ready to play with **no setup**: main menu, lobby
browser, lobby screen with ready-up, Steam invites and avatars, then everyone travels to the match.
Lobbies go straight through the Steamworks API (`ISteamMatchmaking`) and game traffic goes over
**SteamSockets** (P2P through Steam's relays, so nobody opens ports). No Online Subsystem sessions,
no Advanced Sessions.

## Install

1. Put the `SteamLobbies` folder in your project's `Plugins/` folder (the project needs to be C++, or have at least one C++ module).
2. Run the game **Standalone** (or packaged) with the Steam client running.

That's it. No maps, Widget Blueprints, game modes or config to make:

- **Steam config** comes from the plugin's own `Config/Engine.ini`: Steam online subsystem, App ID 480 (Spacewar, Valve's shared test app) and the SteamSockets net driver. Override any of it in your project's `Config/DefaultEngine.ini`, e.g. `[OnlineSubsystemSteam] SteamDevAppId=<your app id>`.
- **At startup** the game goes to the main menu (on the engine's empty Entry map). Not in PIE: Steam doesn't run there anyway.
- **The screens are built in C++**, so no assets are needed.
- **Your lobbies only**: every lobby is tagged with your project's ID, and searches filter on it on Steam's side, so on App ID 480 you never see other developers' lobbies.

## What players see

**Main menu**: **Quick play** (joins the best open lobby, or hosts one if there's none); lobby name,
optional **password**, players (- 4 +), friends only, *Host lobby*; the list of lobbies with a **lock** on
the ones with a password (*Join* then asks for it), match map / mode ("in match" when it's running), host,
**ping** (green / yellow / red) and players, refreshed quietly every 5 s, with **Region** (Close /
Default / Far / Worldwide), **Hide full** and **Sort by ping**; *Join*; *Refresh*; *Join by ID*; *Quit*.
While joining, the status line follows the steps (joining, waiting for the host, connecting, loading).
Errors (why a join failed, "lost connection to the host", "you were kicked") show at the bottom.

**Lobby**: lobby name, players count, lobby ID with a copy button (for *Join by ID*). **Match settings**:
map, mode and max players; the host changes them with the arrows (map and mode pickers need *Match Map
Choices* / *Match Mode Choices* in the settings), everyone sees them live. On the left, each player with
Steam avatar, name, HOST badge, ready state, ping, **Mute** (hides their chat for you) and, for the host,
a **Kick** button (click twice: "Kick" then "Sure?"). On the right, **lobby chat** (Enter sends; joins,
leaves and kicks show as grey lines; other players' messages go through Steam's text filter).
*Ready* / *Not ready*, *Start match* (host only, enabled when everyone is ready), *Invite friends*
(Steam overlay), *Leave*.

**Start match** runs a **countdown** ("Match starts in 5...", 5 s by default) on every screen; the host's
button becomes *Cancel*. It stops by itself when someone joins, leaves or un-readies. Then everyone goes
to the **match map**: the one picked in the lobby, else *Match Map* from the settings, else your project's
*Game Default Map*, with its own game mode. The lobby's mode reaches it as `?mode=<mode>`.

**During the match**, Escape (or the gamepad's Menu button) opens the **match menu** over the
running game: the **players** (avatar, name, ping, *Mute*, *Kick* for the host), the **chat** (the same
lobby chat, history included), *Resume*, *End match - back to lobby* (host: brings everyone back to the
lobby screen, ready flags reset, lobby open to joins again), *Leave match*. Any game mode works on the
match map. **Enter** opens a chat line at the bottom of the screen without the menu; new messages show
there for a few seconds, then fade.

**Players**: click a player's avatar or name (lobby screen, match menu) to open their Steam profile;
*+ Friend* sends a friend request (both through the Steam overlay).

**Loading screen**: while joining ("Connecting to Rath...") and during host migrations a full-screen
overlay says what's happening; map loads show a built-in screen ("Loading LVL_GameMap...") instead of a
frozen frame (packaged / standalone only, not in PIE).

**Rejoin**: a player who loses the connection during a match finds *Rejoin <lobby>* on the main menu
(for 10 minutes) and goes straight back into the match, password included, even when join in progress
is off: the match keeps a roster of its players.

**Host migration** (on by default): while the match runs, the host keeps picking a successor, the player
with the best estimated ping to everyone else. If the host leaves or crashes, the successor opens the same
map as the new host and everyone reconnects to it (a few seconds, with the loading screen). The match map
starts over, so your game restores what it needs: during the match the host saves state with
`Set Match Save Data` / `Set Player Save Data` (every few seconds, not every frame: it's stored on the
Steam lobby), and after the migration the new host reads it back when `Is Migrated Match` is true (or the
`?migrated=1` URL option) and on **On Host Migrated**. Works in the lobby too (the successor re-hosts the
lobby map). If the host is still in the Steam lobby, it's your own connection that dropped: you go to the
menu with *Rejoin*.

**Teams** (optional, off by default: *Team Count* in the settings, or the create settings' *Team Count*): every player
is always on a team; the host's game decides. Players ask with *Request Team* (*Free Choice*: granted if the team
has room; *Host Approves*: the host accepts; *Auto Balance*: newcomers go to the smallest team and only the host
moves players). Optional *Max Players Per Team* and *Require Balanced Teams* (a Start condition). Teams carry over
through the match, rejoins and host migrations. The plugin never touches your game's team logic: your match game
mode reads `Get Team(Steam Id)` (in *Handle Starting New Player*: players arriving from the lobby come by seamless travel, which never fires *Post Login*) and applies it the way your game works (a GAS team tag, a
team ID, spawn points). With your own UI, use the nodes below and ignore the built-in team row. The built-in lobby
screen shows a team picker, team sizes, an *Auto-balance* button for the host, and a team label plus a *Move* /
*Accept* button (host) on each player.

**Join in progress** (off by default: *Allow Join In Progress* in the settings, or the create settings'
flag): the lobby stays listed during the match, and players who join go straight to the match map.

**Steam friends list**: while you're in a lobby, friends see *Join Game* on you in Steam and can
join without an invite (during the match only with join in progress).
**Kicked** players are sent back to the menu and can't rejoin that lobby, on the lobby map and during the match.

## Testing

**In the editor (PIE, no Steam):** Play > Net Mode **Play As Listen Server**, 2 players or more. Steam doesn't
run in PIE, so the game net driver falls back to the IP net driver (`DriverClassNameFallback` in the plugin's
`Config/Engine.ini`) and the players connect directly to the PIE host. You test your game's multiplayer this way
(any map, any game mode), but not the lobby itself: no menu or lobby screens, and Create / Find / Join fail with
"Steam is not available". The plugin steps aside: no screens, no Escape / Enter capture, no login checks.
Your own code should do the same: `Is In Lobby` is false in PIE, so skip lobby calls then (e.g.
`Set Match Save Data`), and when you need a player ID, use `Get Steam Id Of Player`, falling back to the
player's unique net ID or name when it's empty.

**With Steam:** you need **two PCs with two different Steam accounts** to join, because one account can't join its own lobby.
On one PC, the console (`~`) has two host-side checks:

- `SteamLobbies.SelfTest`: creates a lobby, waits 5 s, searches for it, leaves. A new lobby takes a few seconds to appear in searches.
- `SteamLobbies.FlowTest`: creates a lobby, sends a chat line, sets member data, ready, mode, max players, a password and join in progress, starts a countdown and cancels it by un-readying, starts it again, plays the match (checks "Join Game" stays on, opens the match menu), goes back to the lobby after 10 s, then leaves.

You can also run the game twice on one PC (same account): the second one lists the first one's
lobby with its ping, but can't join it.
The log category `LogSteamLobbies` says at startup whether Steam is available and which game tag is used.

Launch with `-NoSteamMenu` to skip the startup menu once (e.g. to test a map directly).

## Settings (all optional)

Project Settings > Plugins > Steam Lobbies:

| Setting | Empty / default |
|---|---|
| Game Tag | Project ID: only lobbies with the same tag are listed |
| Build Version | Empty: no version check. Set it so different builds can't see or join each other |
| Default Lobby Map | Engine Entry map with `SteamLobbyGameMode` |
| Main Menu Map | Engine Entry map with `SteamMenuGameMode` |
| Match Map | Game Default Map |
| Match Map Choices | Empty: no map picker on the lobby screen. The first one is the lobby's starting map |
| Match Mode Choices | Empty: no mode picker. The first one is the lobby's starting mode |
| Start Countdown Seconds | 5. 0 starts the match at once |
| Connect Timeout Seconds | 30: a join gives up when the host doesn't answer |
| Open Menu On Startup | On: the game starts on the main menu (your *Main Menu Map* when set, also with *Show Built In Screens* off) |
| Use Default UI | On: a screen with no Widget Blueprint set uses the plugin's code-drawn one. Off: the plugin's own screens drawn in code never show; only the Widget Blueprints you set (Main Menu, Lobby, Match Menu, Loading, Chat Overlay Widget Class) do, still filled and run by the plugin. A screen with no Widget Blueprint is then not shown at all. Your WBPs are filled and run the same either way |
| Show Built In Screens | On. Off: the plugin shows no screens; use the Blueprint nodes with your own UI. The loading screen is separate (*Show Loading Screen*) |
| Main Menu / Lobby / Match Menu Widget Class | Built-in screens. Set a WBP to use your own (see below) |
| Match Menu On Escape | On. Turn off if your game has its own pause menu, and call `Set Match Menu Open` from it |
| Team Count | 0: no teams (nothing team-related happens). 2+: teams, overridable per lobby in the create settings |
| Max Players Per Team | 0: no limit (5 for a 5v5) |
| Team Assignment | Free Choice, Host Approves or Auto Balance |
| Require Balanced Teams | Off. On: Start needs everyone on a team and team sizes at most 1 apart |
| Team Names | Empty: "Team 1", "Team 2"... |
| Allow Join In Progress | Off: Start match closes the lobby. On: lobbies hosted from the built-in menu take players during the match |
| Filter Chat | On: other players' chat goes through Steam's text filter (each player's Steam settings) |
| Host Migration | On: the best-ping player re-hosts when the host leaves or crashes. Off: everyone goes back to the menu |
| Show Loading Screen | On: overlay while joining / migrating, and a screen during map loads |
| Loading Widget Class | Built-in. Set a WBP based on `SteamLoadingWidget` (`LoadingText`) for your own loading screen: the overlay while joining / migrating and the map-load screen. During a map load it's only drawn: no tick, timers or animations (the game thread is busy loading) |
| In Match Chat | On: Enter opens a chat line during the match |
| Chat Overlay Widget Class | Built-in. Set a WBP based on `SteamChatOverlayWidget` (`MessageList`, `InputRow`, `ChatInput`) |
| Stage Steam App Id File | On: Shipping / Test packages ship `steam_appid.txt` so Steam starts outside the Steam client. Off for a real Steam release. Read when building |
| Auto Join Invites | On |

If you use your own lobby map, give it `SteamLobbyGameMode` (or a child) so the ready flags work.

## Custom look (optional)

To restyle a screen, make a Widget Blueprint whose parent is the screen's class, name your
widgets as below, and set it in the settings above. Widgets you leave out are just not used;
the C++ still does all the logic. A `...ButtonText` you don't name is found by itself: the first Text inside
the button (so *Ready* / *Not ready*, *Start* / *Cancel*, *Kick* / *Sure?* still switch).
If your WBP handles a button's *On Clicked* in its own graph, the C++ leaves that click to you (it no
longer acts too, which would e.g. toggle Ready twice); it still updates the button's label and visibility.
Same for the lobby list: if your `SteamMainMenuWidget` WBP handles *RefreshButton* itself, it owns `LobbyList`
(search with *Find Steam Lobbies* and add your rows); the C++ then never searches nor fills the list.

| Parent class | Widget names |
|---|---|
| `SteamMainMenuWidget` | `QuickPlayButton`, `RejoinButton` + `RejoinButtonText`, `HostButton`, `RefreshButton`, `LobbyList` (Scroll Box), `StatusText`, `LobbyNameInput`, `MaxPlayersInput` (Spin Box), `FriendsOnlyCheckBox`, `JoinIdInput`, `JoinIdButton`, `QuitButton`, `DistanceButton` + `DistanceButtonText`, `HideFullCheckBox`, `SortByPingCheckBox`, `LobbyPasswordInput`, `PasswordPrompt` (any widget, shown when a password is needed) with `PasswordPromptText`, `JoinPasswordInput`, `JoinPasswordButton`, `CancelPasswordButton` |
| `SteamLobbyRowWidget` | `JoinButton`, `LobbyNameText`, `HostNameText`, `PlayerCountText`, `PingText`, `MatchText`, `LockIcon` (any widget) |
| `SteamLobbyWidget` | `PlayerList` (Scroll Box), `ReadyButton`, `ReadyButtonText`, `StartButton` + `StartButtonText`, `InviteButton`, `LeaveButton`, `LobbyNameText`, `LobbyIdText`, `CopyLobbyIdButton` + `CopyLobbyIdButtonText` (shows "Copied" for 1.5 s), `ChatList` (Scroll Box), `ChatInput`, `ChatSendButton`, `PlayerCountText`, `StatusText`, `MatchMapText` + `PrevMapButton` / `NextMapButton`, `MatchModeText` + `PrevModeButton` / `NextModeButton`, `MaxPlayersText` + `FewerPlayersButton` / `MorePlayersButton`, `MyTeamText` + `PrevTeamButton` / `NextTeamButton`, `TeamCountsText`, `AutoBalanceButton` |
| `SteamLobbyPlayerRowWidget` (lobby and match menu) | `PlayerNameText`, `ReadyText` (lobby map only), `AvatarImage`, `HostBadge`, `TeamText`, `MoveTeamButton` + `MoveTeamButtonText`, `PingText`, `ProfileButton`, `AddFriendButton`, `MuteButton` + `MuteButtonText`, `KickButton` + `KickButtonText` |
| `SteamMatchMenuWidget` | `ResumeButton`, `ReturnToLobbyButton` (host only), `LeaveButton` + `LeaveButtonText`, `TitleText`, `StatusText`, `PlayerList` (Scroll Box), `ChatList` (Scroll Box), `ChatInput`, `ChatSendButton` |

Row classes are set in the menu's / lobby's Class Defaults (**Lobby Row Class**, **Player Row Class**).

**Lobby rows in your own menu**: after *Find Steam Lobbies*, for each result *Create Widget* (`SteamLobbyRowWidget` or
your WBP) with **Lobby** set on spawn, and add it to your list: the row fills itself. *Set Lobby* refills it later.
*Join Button* joins by itself; bind the row's **On Join Clicked** instead to handle it (e.g. ask for a password, then
*Join Steam Lobby* with the *Password* pin).
Blueprint events for extra visuals: `OnStatusChanged`, `OnBusyChanged`, `OnLobbySet`, `OnLobbyRefreshed`, `OnPlayerRefreshed`.

## Blueprint / C++ API

| Node | What it does |
|---|---|
| **Create Steam Lobby** (async) | Creates a hidden lobby, opens the lobby map as listen server, saves the host address, makes it joinable. *On Success* after the map loaded. |
| **Find Steam Lobbies** (async) | `FSteamLobbyResult` list: ID, name, host name, players/max, all lobby data. |
| **Join Steam Lobby** (async) | Enters the lobby, then `ClientTravel` to `steam.<HostSteamID>:<Port>`. *On Success* once the host's map loaded. *Password* (advanced pin) for lobbies with *Has Password*; on "needs a password" / "Wrong password." failures, `Last Join Needs Password` is true. |
| **Quick Play Steam Lobby** (async) | Joins the best open lobby (free slot, not in a match, lowest ping, then fullest), trying up to 3, or creates one with *Create Settings*. Gives the lobby ID and whether it created it. Optional *Max Ping Ms*. |

**Get Steam Lobby Subsystem** has everything a custom UI needs, with no casts:

| Area | Functions |
|---|---|
| Teams | `Are Teams Enabled`, `Get Team Count`, `Get Max Players Per Team`, `Get Team Assignment`, `Get Team Name`, `Get Team(SteamId)`, `Get Local Team`, `Get Requested Team`, `Get Team Members`, `Request Team`, `Set Player Team` (host), `Auto Balance Teams` (host), `Are Teams Balanced` |
| Steam state | `Is Steam Available` (client running), `Is Steam Online` (connected to Steam's servers), `Get Steam Offline Reason` |
| Lobby | `Open Main Menu`, `Leave Lobby`, `Show Invite Overlay`, `Copy Lobby Id To Clipboard`, `Get Lobby Members`, `Get Current Lobby Name`, `Get Current Lobby Id`, `Get Host Steam Id`, `Is Lobby Owner` (= is the host), `Get/Set Lobby Data` (host), `Set Lobby Joinable`, `Consume Last Error` |
| Per player | `Set Member Data` (your own key/value: team, character...), `Get Member Data(SteamId, Key)` |
| Lobby settings | `Set/Get Match Map`, `Set/Get Match Mode`, `Set Max Members`, `Set Lobby Password`, `Set Allow Join In Progress` (setters host only), `Get Lobby Max Members`, `Is Lobby Password Protected`, `Is Join In Progress Allowed` |
| Password joins | `Last Join Needs Password`, `Get Last Join Lobby Id` (to ask for the password and join again) |
| Ready / start | `Set Ready`, `Is Local Player Ready`, `Is Player Ready(SteamId)`, `Are All Players Ready`, `Can Start Match`, `Start Match(Map)` (host) |
| Countdown | `Start Match Countdown(Seconds)`, `Cancel Match Countdown` (host), `Is Countdown Active`, `Get Countdown Seconds Left` |
| Join progress | `Get Join Stage`: None, Entering, Waiting For Host, Connecting, Loading, Joined, Failed |
| Match | `Is In Match`, `Return To Lobby` (host), `Set Match Menu Open`, `Kick Player` (host) |
| Chat | `Send Chat Message`, `Get Chat History` (works during the match too), `Set Player Muted`, `Is Player Muted` |
| Players | `Show Player Profile`, `Show Add Friend`, `Is Friend` (Steam overlay) |
| Reconnect | `Can Rejoin`, `Get Rejoin Lobby Name`, `Rejoin Last Match`, `Forget Rejoin` |
| Host migration | `Set/Get Match Save Data`, `Set/Get Player Save Data` (setters host only), `Is Migrated Match`, `Is Host Migrating`, `Get Successor Steam Id` |
| Loading | `Get Loading Text` (what a join / migration is doing, for your own loading screen) |
| Steam users | `Get Avatar`, `Get Persona Name`, `Get Local Steam Id`, `Get Steam Id Of Player` |

`Get Lobby Members` gives each member's Steam ID, name, host flag, whether they're connected to the
host's map yet, and their ready flag.

Events: **On Lobby Members Changed** (joined/left the Steam lobby), **On Players Changed** (connected to /
left the current map), **On Ready Changed** (Steam ID, ready), **On Member Data Changed** (Steam ID),
**On Lobby Data Changed** (also for map / mode / max players), **On Countdown Tick** (seconds left, every
second), **On Countdown Cancelled** (reason), **On Join Stage Changed** (stage, for a loading screen),
**On Host Migration Started** (successor Steam ID), **On Host Migrated** (new host, whether it's you),
**On Teams Changed**, **On Steam Online Changed** (online, reason), **On Chat Message**, **On Invite Accepted**, **On Lobby Error**, **On Avatar Loaded**.

`SteamLobbyPlayerState` (`Set Ready`, `Is Ready`, `On Ready Changed`) and `SteamLobbyGameMode`
(`Are All Players Ready`, `Start Game(Map)`) still work; the subsystem calls them for you.

**Losing the lobby** (kicked, connection to the host lost, a create that failed after the map started
loading): On Lobby Error fires, then the player goes to the built-in main menu, or with *Show Built In Screens*
off to your *Main Menu Map*, or if you set none, to the Game Default Map. Same for all three cases.

**Restoring after a host migration** (in your match game mode, Blueprint or C++):

```
Every 3 s on the host:   Set Match Save Data("score_red", ...), Set Match Save Data("time_left", ...)
                         for each player: Set Player Save Data(SteamId, "pos", ...), ("hp", ...)
BeginPlay:               if Is Migrated Match -> read Get Match Save Data(...) back into the game state
Handle Starting New Player (call Parent first; not Post Login, which misses seamless travel):
                         if Is Migrated Match -> Get Steam Id Of Player(PlayerState)
                         -> Get Player Save Data(SteamId, "pos" / "hp") -> place the pawn, set health
```

**Passwords**: the password never goes on the lobby. The lobby only says it has one; a joining player
stores a hash of (password, lobby, their own Steam ID) as member data, and the host checks it when they
connect, on any map and with any game mode. Kicked players are refused the same way.

Console: `SteamLobbies.Create [MaxMembers] [MapPath|-] [Password]`, `SteamLobbies.Find`, `SteamLobbies.Join <LobbyId> [Password]`, `SteamLobbies.Mute <SteamId> [1|0]`, `SteamLobbies.Rejoin`, `SteamLobbies.Team [N | set <SteamId> <N> | balance]`,
`SteamLobbies.Leave`, `SteamLobbies.Say <text>`, `SteamLobbies.Ready [1|0]`, `SteamLobbies.MemberData <Key> <Value>`,
`SteamLobbies.Members [Key]`, `SteamLobbies.QuickPlay [MaxPingMs]`, `SteamLobbies.Countdown [Seconds|cancel]`,
`SteamLobbies.LobbySettings [map <Path> | mode <Mode> | max <N> | password <P or -> | jip <1|0>]`, `SteamLobbies.SelfTest [MapPath]`, `SteamLobbies.FlowTest`.

## How a connection works

```
Host                                   Client
CreateLobby (not joinable)
OpenLevel(LobbyMap?listen) -> SteamSockets P2P listen
SetLobbyData(slk_host, slk_port, slk_map)
SetLobbyJoinable(true)  ---------->    RequestLobbyList (filter slk_game[, slk_build])
                                       JoinLobby -> read slk_host/slk_port
                        <----------    ClientTravel steam.<host>:<port>
```

Lobby data keys written by the plugin start with `slk_`. Your own `ExtraData` keys show up in
`Data` and can be filtered with `RequiredData`.

## Known limits

- Host migration restarts the match map on the new host: actors, positions and scores come back only through your save data. The host is always the player in `slk_host` (Steam's lobby owner is only used to hand the lobby over).
- Lobby data (and so save data) is limited in size and update rate by Steam: save a few values every few seconds, not every frame.
- Joining a match in progress is off by default: Start match closes the lobby, and *Back to lobby* reopens it. Turn on *Allow Join In Progress* to keep it open.
- **Steam offline**: if the same Steam account signs in somewhere else (another PC, or a Steam in a Sandboxie sandbox when testing two accounts on one PC), Steam logs this client off and it stays offline until restarted. The menu then says so and greys out hosting, joining and searching; create / search / join fail at once with that reason instead of hanging. Use a second account for the second game.
- Mute is local and lasts until the game closes. Steam's text filter only changes other players' messages, following each player's own Steam settings.
- *Join Game* from the friends list needs the game running on the friend's side while you test on App ID 480 (Steam would launch Spacewar otherwise). With your own App ID, Steam launches your game and it joins by itself.
- Steam callbacks run on the Steam online subsystem's thread; the plugin forwards each one to the game thread.
- Shipping and Test packages get a `steam_appid.txt` next to the game exe (your `SteamDevAppId`, else 480), so Steam starts when you run the exe yourself; Development builds write that file themselves. For a real Steam release (Steam launches the game), turn off *Stage Steam App Id File*.
- Maps you add to the plugin's `Content/` folder and only open by name must be in Project Settings > Packaging > *List of maps to include in a packaged build*.
