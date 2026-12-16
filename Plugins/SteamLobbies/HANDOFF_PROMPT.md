# Prompt for a new Claude session (paste everything below the line)

---

I'm continuing work on **SteamLobbies**, an Unreal Engine 5.8 C++ plugin I built with Claude on another PC.
The plugin folder (with this file and `README.md`) has been copied to this PC. Read `README.md` and the
source before changing anything. Here's what you need to know.

## What it is

Zero-setup Steam multiplayer: drop the plugin in a C++ project's `Plugins/` folder, run Standalone with
Steam open, and you get a main menu, lobby list (with ping, auto-refresh), lobby screen (avatars, ready,
host kick, chat, copy lobby ID), match start, an Escape match menu, and "back to lobby". No maps, WBPs,
game modes or config to set up. That built-in UI is my developer test UI; designers will build the real
UI in Blueprint on top of the C++ API (see "How I want you to work").

## Architecture (don't change these decisions without asking me)

- **Lobbies go straight through Steamworks** (`ISteamMatchmaking`), not Online Subsystem sessions, not
  Advanced Sessions. I explicitly don't want OSS sessions.
- **Game traffic over SteamSockets** (P2P via Steam relays). Clients `ClientTravel` to `steam.<HostSteamID64>:<Port>`.
- The **OnlineSubsystemSteam plugin stays enabled** only because it calls `SteamAPI_Init`, pumps callbacks,
  and SteamSockets refuses to start without it.
- **Steam callbacks run on the Steam OSS online thread** (`FOnlineAsyncTaskManagerSteam`), not the game
  thread. `Private/SteamLobbyListener.*` receives them and forwards copies to the game thread with `AsyncTask`.
  Keep that pattern for any new callback.
- **Config ships in the plugin**: `Config/Engine.ini` (Steam OSS on, App ID 480, SteamSockets net driver).
  Verified working with an empty project DefaultEngine.ini.
- **App ID 480 filtering**: every lobby has `slk_game` = game tag (Project ID by default) and searches filter
  on it on Steam's side, so only our own lobbies show up. Other lobby data keys: `slk_build`, `slk_name`,
  `slk_hostname`, `slk_host`, `slk_port`, `slk_map`, `slk_state` (lobby/match), `slk_ping`, `slk_kicked`,
  `slk_matchmap`, `slk_mode`, `slk_max`, `slk_countdown` (`go:<seq>:<seconds>` / `stop:<seq>:<reason>`).
- **The host is whoever is in `slk_host`**, not Steam's lobby owner (Steam hands ownership to a client when the host leaves).
- **All UI is built in C++** (`Private/UI/SteamLobbyUIBuilder.h` helpers; each widget builds its layout in
  `NativeOnInitialized` when no WBP provides one; all bindings are `BindWidgetOptional` so WBPs can override).
- **`USteamLobbySubsystem` (GameInstanceSubsystem) shows the screens itself** on `PostLoadMapWithWorld`:
  main menu on the menu map, lobby screen on the lobby map (`slk_map`), nothing during the match.
  Menu and lobby default to the engine's `/Engine/Maps/Entry` with `?game=/Script/SteamLobbies.SteamMenuGameMode`
  / `SteamLobbyGameMode`. Startup redirects to the menu (not in PIE; `-NoSteamMenu` skips it).
- **Match menu** opens via a Slate `IInputProcessor` (Escape / gamepad Menu), so it works with any game's
  player controller.

## Engine findings (already handled, don't regress)

- `ServerTravel` must be **absolute** (`ServerTravel(Url, true)`): relative travel carries the lobby's
  `?game=` over and replaces the match map's own GameMode.
- Return to lobby forces `bUseSeamlessTravel = true` on the match GameMode: a hard reload fails with
  "Already have a listen socket on P2P vport 7777" (SteamSockets keeps the old socket).
- SteamSockets is disabled in the editor/PIE; Steam only works Standalone/packaged.
- `steam_api64.dll` is delay-loaded: never call steam_api before `FSteamSharedModule::Get().AreSteamDllsLoaded()`.
- A new lobby takes ~5 s to appear in `RequestLobbyList` results.
- Unreal's default font has no ⧉ or ✓ glyph (renders a box): the copy icon is drawn with two outlined squares.
- Native `UUserWidget`s only get `NativeOnInitialized` with a player context: create them with a PlayerController owner.
- Module deps that were needed: `CoreOnline` (FUniqueNetIdWrapper), `ApplicationCore` (clipboard),
  `InputCore` (EKeys), `UMG`, `Slate`, `SlateCore`, `SteamShared`, `EngineSettings`, Steamworks third party.
- Windows MAX_PATH: build test projects in a short path (deep temp folders fail).

## How I want you to work

- Build and test in a **separate small test host project** (C++ project + this plugin copied into its
  `Plugins/`), never in a project I have open in the editor (Live Coding).
  Build: `"<UE_5.8>\Engine\Build\BatchFiles\Build.bat" <Project>Editor Win64 Development "-Project=<path>.uproject" -WaitMutex -NoHotReloadFromIDE`.
  Run: `UnrealEditor.exe "<path>.uproject" /Engine/Maps/Entry -game -windowed -ResX=1280 -ResY=720`.
- Verify in the real game, not just compile: log category `LogSteamLobbies`; screenshots of the game
  window with `PrintWindow` (call `SetProcessDPIAware` first or the capture is cropped); keys can be sent
  with `PostMessage` (WM_KEYDOWN/UP) without touching my real keyboard.
- Console commands for testing: `SteamLobbies.Create [Max] [Map]`, `.Find`, `.Join <id>`, `.Leave`,
  `.Say <text>`, `.SelfTest`, `.FlowTest` (host flow: create, chat, start match, back to lobby, leave).
- Never create virtual drives (subst) or other system mappings. Don't propose version control.
- The zero-setup built-in UI is for **me, as a developer, to test** the multiplayer flow quickly. The real
  game UI will be made by **game designers** in their own Widget Blueprints, using my C++: the async
  Blueprint nodes (Create / Find / Join Steam Lobby), the subsystem's BlueprintCallable functions and
  events, and the widget base classes (`BindWidgetOptional` names). So every feature must be usable from
  Blueprint without the built-in screens: expose it as a BlueprintCallable function / async node / event,
  keep the logic in C++ (not in the built-in widgets), and keep `Show Built In Screens` off working cleanly.
  Testing on my side should still need no assets or config.
- I write short messages (English or French). Do the whole job and tell me plainly what's verified and what isn't.

## Status

Verified on a single Steam account: host flow end to end, lobby screen, chat (own messages), match menu
via a real Escape keypress, back to lobby (ready reset, lobby reopened), ping in the lobby list (second
game instance on the same PC showed 36 ms), startup redirect, editor + Game target builds.

**Never tested (needs two PCs / two Steam accounts) — this is why I'm on this PC:**

1. Joining from the lobby list and with Join by ID (copy button → paste).
2. Lobby screen on the client: host badge, avatars, ready state replicating both ways, Start match
   enabling only when everyone is ready.
3. Chat between two players; join/leave lines.
4. Kick from the host: client goes to the menu with "You were kicked", can't rejoin.
5. "Join Game" from the Steam friends list (on App ID 480 the friend's game must already be running).
6. Steam overlay invites (Invite friends button), including launching from an invite (`+connect_lobby`).
7. Start match with a client connected (seamless travel), match menu on the client, host's
   "End match - back to lobby" bringing the client back, host leaving (client returns to the menu).
8. A **packaged build**: check `/Engine/Maps/Entry` gets cooked (the menu and lobby run on it, and nothing
   references it directly). If it doesn't, make the plugin force it into the cook without me doing setup.

Start by helping me set up this PC for the two-PC test (test project, build, run), then go through the
list with me and fix whatever breaks.
