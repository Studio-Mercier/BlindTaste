#include "SteamLobbySubsystem.h"
#include "SteamLobbyListener.h"
#include "SteamLobbySettings.h"
#include "SteamSharedModule.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/NetDriver.h"
#include "Engine/Texture2D.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameMapsSettings.h"
#include "HAL/IConsoleManager.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameSession.h"
#include "UI/SteamMatchMenuWidget.h"
#include "SteamLobbyGameMode.h"
#include "SteamLobbyPlayerState.h"
#include "GameFramework/GameStateBase.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Blueprint/UserWidget.h"
#include "UI/SteamLobbyWidget.h"
#include "UI/SteamMainMenuWidget.h"
#include "UI/SteamChatOverlayWidget.h"
#include "UI/SteamLoadingWidget.h"
#include "MoviePlayer.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SThrobber.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Kismet/GameplayStatics.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "Misc/SecureHash.h"
#include "UObject/UObjectGlobals.h"

namespace SteamLobbyKeys
{
	// Lobby data keys written by this plugin. Your own ExtraData keys can be anything else.
	static const char* Game = "slk_game";
	static const char* Build = "slk_build";
	static const char* Name = "slk_name";
	static const char* HostName = "slk_hostname";
	static const char* HostId = "slk_host";
	static const char* Port = "slk_port";
	static const char* Map = "slk_map";
	static const char* State = "slk_state";   // "lobby" or "match"
	static const char* Ping = "slk_ping";     // host's Steam relay ping location
	static const char* Kicked = "slk_kicked"; // comma-separated Steam IDs the host kicked
	static const char* MatchMap = "slk_matchmap"; // object path of the match map picked in the lobby
	static const char* MatchMode = "slk_mode";
	static const char* MaxMembers = "slk_max"; // copy of the member limit, written when the host changes it
	static const char* Locked = "slk_locked"; // "1" when joining needs a password (the password itself stays on the host)
	static const char* JoinInProgress = "slk_jip"; // "1" when players can join during the match
	static const char* PasswordProof = "slk_pw"; // member data: MakePasswordProof() of the password the member gave
	static const char* Countdown = "slk_countdown"; // "go:<seq>:<seconds>", "stop:<seq>:<reason>" or empty
	static const char* Open = "slk_open"; // "1" when new players may join (searches filter on it); the lobby stays joinable for Rejoin
	static const char* Roster = "slk_roster"; // comma-separated Steam IDs of the match's players (they may rejoin)
	static const char* CurrentMapUrl = "slk_curmap"; // map URL the host runs now, for a successor to open
	static const char* Successor = "slk_successor"; // Steam ID of the next host
	static const char* MatchSavePrefix = "slkm_"; // match save data (host migration)
	static const char* PlayerSavePrefix = "slkp_"; // player save data: slkp_<SteamId>_<Key>
	static const char* TeamCount = "slk_teams"; // number of teams ("" or 0: no teams)
	static const char* TeamMax = "slk_teammax"; // max players per team (0: no limit)
	static const char* TeamMode = "slk_teammode"; // ESteamLobbyTeamAssignment as a number
	static const char* TeamBalanced = "slk_teambal"; // "1": Start needs balanced teams
	static const char* TeamPrefix = "slk_team_"; // slk_team_<SteamId> = team index, written by the host
	static const char* TeamRequest = "slk_teamreq"; // member data: the team this player asked for
}

namespace SteamLobbyErrors
{
	// Also sent by the host as the connection refusal, and recognized by the client.
	static const TCHAR* Kicked = TEXT("You were kicked from this lobby.");
	static const TCHAR* WrongPassword = TEXT("Wrong password.");
	static const TCHAR* NeedsPassword = TEXT("This lobby needs a password.");
}

namespace SteamLobbyMaps
{
	/** Empty map shipped with every engine install; used for the menu and lobby when no map is set. */
	static const TCHAR* Entry = TEXT("/Engine/Maps/Entry");
}

namespace
{
	constexpr float HostWaitTimeoutSeconds = 20.f;

	FString IdToString(uint64 Id)
	{
		return FString::Printf(TEXT("%llu"), Id);
	}

	uint64 StringToId(const FString& Str)
	{
		return FCString::Strtoui64(*Str.TrimStartAndEnd(), nullptr, 10);
	}

	FString KeyName(const char* Key)
	{
		return FString(UTF8_TO_TCHAR(Key));
	}

	const FString& SteamUnavailableError()
	{
		static const FString Error = TEXT("Steam is not available. Run as Standalone or packaged with the Steam client running.");
		return Error;
	}

	// Console commands for testing without any UI. Results go to the log (LogSteamLobbies).
	USteamLobbySubsystem* SubsystemFor(UWorld* World)
	{
		USteamLobbySubsystem* Subsystem = World ? USteamLobbySubsystem::Get(World) : nullptr;
		UE_CLOG(!Subsystem, LogSteamLobbies, Warning, TEXT("No Steam lobby subsystem for this world."));
		return Subsystem;
	}

	void LogResult(const TCHAR* What, bool bSuccess, const FString& LobbyId, const FString& Error)
	{
		if (bSuccess)
		{
			UE_LOG(LogSteamLobbies, Display, TEXT("%s succeeded: lobby %s"), What, *LobbyId);
		}
		else
		{
			UE_LOG(LogSteamLobbies, Error, TEXT("%s failed: %s"), What, *Error);
		}
	}

	FAutoConsoleCommandWithWorldAndArgs CreateCommand(
		TEXT("SteamLobbies.Create"),
		TEXT("Create a public Steam lobby. Args: [MaxMembers] [MapPath|-] [Password]. Without a map (or -), uses Default Lobby Map."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (USteamLobbySubsystem* Subsystem = SubsystemFor(World))
			{
				FSteamLobbyCreateSettings Settings;
				if (Args.Num() > 0)
				{
					Settings.MaxMembers = FCString::Atoi(*Args[0]);
				}
				if (Args.Num() > 1 && Args[1] != TEXT("-"))
				{
					Settings.Map = TSoftObjectPtr<UWorld>(FSoftObjectPath(Args[1]));
				}
				if (Args.Num() > 2)
				{
					Settings.Password = Args[2];
				}
				Subsystem->CreateLobby(Settings, [](bool bSuccess, const FString& LobbyId, const FString& Error) { LogResult(TEXT("Create"), bSuccess, LobbyId, Error); });
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs FindCommand(
		TEXT("SteamLobbies.Find"),
		TEXT("List joinable lobbies of this game (worldwide)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (USteamLobbySubsystem* Subsystem = SubsystemFor(World))
			{
				Subsystem->FindLobbies(FSteamLobbySearchSettings(), [](bool bSuccess, const TArray<FSteamLobbyResult>& Lobbies, const FString& Error)
				{
					if (!bSuccess)
					{
						UE_LOG(LogSteamLobbies, Error, TEXT("Find failed: %s"), *Error);
						return;
					}
					UE_LOG(LogSteamLobbies, Display, TEXT("Find: %d lobbies"), Lobbies.Num());
					for (const FSteamLobbyResult& Lobby : Lobbies)
					{
						UE_LOG(LogSteamLobbies, Display, TEXT("  %s  '%s'  host %s  %d/%d"), *Lobby.LobbyId, *Lobby.Name, *Lobby.HostName, Lobby.NumMembers, Lobby.MaxMembers);
					}
				});
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs JoinCommand(
		TEXT("SteamLobbies.Join"),
		TEXT("Join a lobby by ID. Args: LobbyId [Password]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			USteamLobbySubsystem* Subsystem = SubsystemFor(World);
			if (Subsystem && Args.Num() > 0)
			{
				Subsystem->JoinLobby(Args[0], [](bool bSuccess, const FString& LobbyId, const FString& Error) { LogResult(TEXT("Join"), bSuccess, LobbyId, Error); },
					Args.Num() > 1 ? Args[1] : FString());
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs TeamCommand(
		TEXT("SteamLobbies.Team"),
		TEXT("Teams: no args logs them; <N> asks for team N (0-based); set <SteamId> <N> (host); balance (host)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			USteamLobbySubsystem* Subsystem = SubsystemFor(World);
			if (!Subsystem)
			{
				return;
			}
			bool bOk = true;
			if (Args.Num() == 1 && Args[0] == TEXT("balance"))
			{
				bOk = Subsystem->AutoBalanceTeams();
			}
			else if (Args.Num() == 3 && Args[0] == TEXT("set"))
			{
				bOk = Subsystem->SetPlayerTeam(Args[1], FCString::Atoi(*Args[2]));
			}
			else if (Args.Num() == 1)
			{
				bOk = Subsystem->RequestTeam(FCString::Atoi(*Args[0]));
			}
			UE_CLOG(!bOk, LogSteamLobbies, Warning, TEXT("Team: refused (no teams, full team, not the host, or Auto Balance)."));
			UE_LOG(LogSteamLobbies, Display, TEXT("Teams: %d, max %d per team, balanced %s"), Subsystem->GetTeamCount(), Subsystem->GetMaxPlayersPerTeam(),
				Subsystem->AreTeamsBalanced() ? TEXT("yes") : TEXT("no"));
			for (const FSteamLobbyMember& Member : Subsystem->GetLobbyMembers())
			{
				UE_LOG(LogSteamLobbies, Display, TEXT("  %s '%s': team %d (asked %d)"), *Member.SteamId, *Member.Name, Member.Team, Subsystem->GetRequestedTeam(Member.SteamId));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs RejoinCommand(
		TEXT("SteamLobbies.Rejoin"),
		TEXT("Rejoin the match this player lost the connection to."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (USteamLobbySubsystem* Subsystem = SubsystemFor(World))
			{
				Subsystem->Rejoin([](bool bSuccess, const FString& LobbyId, const FString& Error) { LogResult(TEXT("Rejoin"), bSuccess, LobbyId, Error); });
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs MuteCommand(
		TEXT("SteamLobbies.Mute"),
		TEXT("Hide a player's chat messages. Args: SteamId [1|0]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			USteamLobbySubsystem* Subsystem = SubsystemFor(World);
			if (Subsystem && Args.Num() > 0)
			{
				Subsystem->SetPlayerMuted(Args[0], Args.Num() < 2 || Args[1] != TEXT("0"));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs SelfTestCommand(
		TEXT("SteamLobbies.SelfTest"),
		TEXT("Host-side check with one Steam account: create a lobby on the current map, search for it, then leave. Args: [MapPath]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			USteamLobbySubsystem* Subsystem = SubsystemFor(World);
			if (!Subsystem)
			{
				return;
			}
			FSteamLobbyCreateSettings Settings;
			Settings.Name = TEXT("SteamLobbies self test");
			if (Args.Num() > 0)
			{
				Settings.Map = TSoftObjectPtr<UWorld>(FSoftObjectPath(Args[0]));
			}
			TWeakObjectPtr<USteamLobbySubsystem> WeakSubsystem = Subsystem;
			Subsystem->CreateLobby(Settings, [WeakSubsystem](bool bCreated, const FString& LobbyId, const FString& Error)
			{
				LogResult(TEXT("SelfTest create"), bCreated, LobbyId, Error);
				if (!bCreated)
				{
					return;
				}
				// Steam's lobby list takes a few seconds to include a new lobby.
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakSubsystem, LobbyId](float)
				{
					USteamLobbySubsystem* SearchingSubsystem = WeakSubsystem.Get();
					if (!SearchingSubsystem)
					{
						return false;
					}
					SearchingSubsystem->FindLobbies(FSteamLobbySearchSettings(), [WeakSubsystem, LobbyId](bool bFound, const TArray<FSteamLobbyResult>& Results, const FString& FindError)
					{
						const bool bListed = Results.ContainsByPredicate([&LobbyId](const FSteamLobbyResult& Result) { return Result.LobbyId == LobbyId; });
						UE_LOG(LogSteamLobbies, Display, TEXT("SelfTest find: %s, %d lobbies with our tag, own lobby listed: %s"),
							bFound ? TEXT("ok") : *FindError, Results.Num(), bListed ? TEXT("YES") : TEXT("NO"));
						if (USteamLobbySubsystem* Lobbies = WeakSubsystem.Get())
						{
							UE_LOG(LogSteamLobbies, Display, TEXT("SelfTest lobby: name '%s', host %s, max %d, members %d"),
								*Lobbies->GetCurrentLobbyName(), *Lobbies->GetHostSteamId(), Lobbies->GetLobbyMaxMembers(), Lobbies->GetLobbyMembers().Num());
							Lobbies->LeaveLobby(false);
						}
						UE_LOG(LogSteamLobbies, Display, TEXT("SelfTest done."));
					});
					return false;
				}), 5.f);
			});
		}));

	void RunAfter(float Seconds, TFunction<void()> Step)
	{
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Step = MoveTemp(Step)](float) { Step(); return false; }), Seconds);
	}

	/** Polls Condition twice a second, then runs Step (or logs a timeout). */
	void RunWhen(TFunction<bool()> Condition, TFunction<void()> Step, const TCHAR* What, double TimeoutSeconds = 60.0)
	{
		const double Deadline = FPlatformTime::Seconds() + TimeoutSeconds;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Condition = MoveTemp(Condition), Step = MoveTemp(Step), What, Deadline](float)
		{
			if (Condition())
			{
				Step();
				return false;
			}
			if (FPlatformTime::Seconds() > Deadline)
			{
				UE_LOG(LogSteamLobbies, Error, TEXT("FlowTest: timed out waiting for %s."), What);
				return false;
			}
			return true;
		}), 0.5f);
	}

	FAutoConsoleCommandWithWorldAndArgs SayCommand(
		TEXT("SteamLobbies.Say"),
		TEXT("Send a lobby chat message. Args: text"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (USteamLobbySubsystem* Subsystem = SubsystemFor(World))
			{
				Subsystem->SendChatMessage(FString::Join(Args, TEXT(" ")));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs FlowTestCommand(
		TEXT("SteamLobbies.FlowTest"),
		TEXT("Host flow with one Steam account: create, chat, start the match (ready not required), back to the lobby, leave. Logs 'FlowTest:' steps."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			USteamLobbySubsystem* Subsystem = SubsystemFor(World);
			if (!Subsystem)
			{
				return;
			}
			TWeakObjectPtr<USteamLobbySubsystem> Weak = Subsystem;
			FSteamLobbyCreateSettings Settings;
			Settings.Name = TEXT("Flow test");
			Settings.TeamCount = 2; // teams on for this lobby only (Project Settings may say 0)
			Settings.MaxPlayersPerTeam = 1;
			Subsystem->CreateLobby(Settings, [Weak](bool bCreated, const FString& LobbyId, const FString& Error)
			{
				LogResult(TEXT("FlowTest create"), bCreated, LobbyId, Error);
				if (!bCreated || !Weak.IsValid())
				{
					return;
				}
				UE_LOG(LogSteamLobbies, Display, TEXT("FlowTest: lobby open, host %s"), Weak->IsLobbyOwner() ? TEXT("is us") : TEXT("is NOT us"));
				Weak->SendChatMessage(TEXT("Chat works!"));
				Weak->SetMemberData(TEXT("flowtest"), TEXT("hello"));
				const int32 TeamAtCreate = Weak->GetLocalTeam();
				const bool bRequested = Weak->RequestTeam(1);
				UE_LOG(LogSteamLobbies, Display, TEXT("FlowTest: teams %d, our team %d (expected 0), request team 1: %s"),
					Weak->GetTeamCount(), TeamAtCreate, bRequested ? TEXT("ok") : TEXT("FAILED"));
				UE_LOG(LogSteamLobbies, Display, TEXT("FlowTest: our team %d (expected 1), balanced %s (expected yes), team 1 members %d"),
					Weak->GetLocalTeam(), Weak->AreTeamsBalanced() ? TEXT("yes") : TEXT("NO"), Weak->GetTeamMembers(1).Num());
				UE_LOG(LogSteamLobbies, Display, TEXT("FlowTest: before ready: all ready %s, can start %s"),
					Weak->AreAllPlayersReady() ? TEXT("yes") : TEXT("no"), Weak->CanStartMatch(true) ? TEXT("yes") : TEXT("no"));
				UE_LOG(LogSteamLobbies, Display, TEXT("FlowTest: set ready: %s"), Weak->SetReady(true) ? TEXT("ok") : TEXT("FAILED"));

				RunAfter(6.f, [Weak]()
				{
					USteamLobbySubsystem* Lobbies = Weak.Get();
					if (!Lobbies)
					{
						return;
					}
					const FString LocalId = Lobbies->GetLocalSteamId();
					UE_LOG(LogSteamLobbies, Display, TEXT("FlowTest: member data '%s' (expected 'hello'), local ready %s, ready by ID %s, all ready %s, can start %s"),
						*Lobbies->GetMemberData(LocalId, TEXT("flowtest")),
						Lobbies->IsLocalPlayerReady() ? TEXT("yes") : TEXT("no"), Lobbies->IsPlayerReady(LocalId) ? TEXT("yes") : TEXT("no"),
						Lobbies->AreAllPlayersReady() ? TEXT("yes") : TEXT("no"), Lobbies->CanStartMatch(true) ? TEXT("yes") : TEXT("no"));
					for (const FSteamLobbyMember& Member : Lobbies->GetLobbyMembers())
					{
						UE_LOG(LogSteamLobbies, Display, TEXT("FlowTest: member %s '%s' host %d connected %d ready %d"),
							*Member.SteamId, *Member.Name, Member.bIsOwner, Member.bIsConnected, Member.bIsReady);
					}
					// Lobby settings, then a countdown cancelled on purpose (un-ready), then the real one.
					Lobbies->SetMatchMode(TEXT("flowtest"));
					Lobbies->SetMaxMembers(6);
					Lobbies->SetLobbyPassword(TEXT("secret"));
					Lobbies->SetAllowJoinInProgress(true);
					UE_LOG(LogSteamLobbies, Display, TEXT("FlowTest: settings: map %s, mode '%s' (expected 'flowtest'), max %d (expected 6), password %s, join in progress %s"),
						*Lobbies->GetMatchMap().GetLongPackageName(), *Lobbies->GetMatchMode(), Lobbies->GetLobbyMaxMembers(),
						Lobbies->IsLobbyPasswordProtected() ? TEXT("yes") : TEXT("NO"), Lobbies->IsJoinInProgressAllowed() ? TEXT("yes") : TEXT("NO"));
					if (!Lobbies->StartMatchCountdown(3.f, true))
					{
						UE_LOG(LogSteamLobbies, Error, TEXT("FlowTest: could not start the countdown."));
						return;
					}
					UE_LOG(LogSteamLobbies, Display, TEXT("FlowTest: countdown started, un-readying in 1 s should cancel it"));
					RunAfter(1.f, [Weak]()
					{
						if (!Weak.IsValid())
						{
							return;
						}
						Weak->SetReady(false);
						RunWhen([Weak]() { return Weak.IsValid() && !Weak->IsCountdownActive(); }, [Weak]()
						{
							UE_LOG(LogSteamLobbies, Display, TEXT("FlowTest: countdown cancelled as expected"));
							Weak->SetReady(true);
							RunAfter(1.f, [Weak]()
							{
								const bool bStarted = Weak.IsValid() && Weak->StartMatchCountdown(3.f, true);
								UE_LOG(LogSteamLobbies, Display, TEXT("FlowTest: countdown restarted: %s"), bStarted ? TEXT("ok") : TEXT("FAILED"));
							});
						}, TEXT("the countdown to cancel"), 5.0);
					});

					RunWhen([Weak]() { return Weak.IsValid() && Weak->IsInMatch(); }, [Weak]()
					{
						// Join in progress: friends keep "Join Game" (the lobby stays joinable) during the match.
						const FString Connect = Weak->IsSteamAvailable() ? FString(UTF8_TO_TCHAR(SteamFriends()->GetFriendRichPresence(SteamUser()->GetSteamID(), "connect"))) : FString();
						UE_LOG(LogSteamLobbies, Display, TEXT("FlowTest: in match, Join Game connect string '%s' (expected +connect_lobby ...)"), *Connect);
						Weak->SetMatchMenuOpen(true);
						UE_LOG(LogSteamLobbies, Display, TEXT("FlowTest: match menu %s"), Weak->IsMatchMenuOpen() ? TEXT("open") : TEXT("NOT open"));
						// Host migration bits: save data round trip, roster, successor (none when alone).
						Weak->SetMatchSaveData(TEXT("score"), TEXT("42"));
						Weak->SetPlayerSaveData(Weak->GetLocalSteamId(), TEXT("hp"), TEXT("77"));
						RunAfter(2.f, [Weak]()
						{
							if (Weak.IsValid())
							{
								UE_LOG(LogSteamLobbies, Display, TEXT("FlowTest: save data score '%s' (expected 42), hp '%s' (expected 77), roster '%s', successor '%s' (expected empty), migrated %s"),
									*Weak->GetMatchSaveData(TEXT("score")), *Weak->GetPlayerSaveData(Weak->GetLocalSteamId(), TEXT("hp")),
									*Weak->GetLobbyData(TEXT("slk_roster")), *Weak->GetSuccessorSteamId(), Weak->IsMigratedMatch() ? TEXT("YES") : TEXT("no"));
								Weak->SendChatMessage(TEXT("Chat during the match"));
								Weak->SetMatchMenuOpen(false); // the chat overlay shows the line
							}
						});
						RunAfter(10.f, [Weak]()
						{
							if (!Weak.IsValid() || !Weak->ReturnToLobby())
							{
								UE_LOG(LogSteamLobbies, Error, TEXT("FlowTest: Return To Lobby failed."));
								return;
							}
							UE_LOG(LogSteamLobbies, Display, TEXT("FlowTest: returning to lobby"));
							RunWhen([Weak]() { return Weak.IsValid() && Weak->IsInLobby() && !Weak->IsInMatch() && Weak->GetCurrentScreen(); }, [Weak]()
							{
								UE_LOG(LogSteamLobbies, Display, TEXT("FlowTest: back in lobby (state %s, joinable again)"), *Weak->GetLobbyData(TEXT("slk_state")));
								RunAfter(6.f, [Weak]()
								{
									if (Weak.IsValid())
									{
										Weak->LeaveLobby(true);
									}
									UE_LOG(LogSteamLobbies, Display, TEXT("FlowTest done."));
								});
							}, TEXT("the lobby screen"));
						});
					}, TEXT("the match map"));
				});
			});
		}));

	FAutoConsoleCommandWithWorldAndArgs ReadyCommand(
		TEXT("SteamLobbies.Ready"),
		TEXT("Set the local player's ready flag. Args: [1|0] (default 1)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (USteamLobbySubsystem* Subsystem = SubsystemFor(World))
			{
				const bool bReady = Args.IsEmpty() || Args[0] != TEXT("0");
				UE_CLOG(!Subsystem->SetReady(bReady), LogSteamLobbies, Warning, TEXT("Ready: this map's game mode doesn't use SteamLobbyPlayerState."));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs MemberDataCommand(
		TEXT("SteamLobbies.MemberData"),
		TEXT("Set member data on the local player. Args: Key Value"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			USteamLobbySubsystem* Subsystem = SubsystemFor(World);
			if (Subsystem && Args.Num() >= 2)
			{
				TArray<FString> ValueWords = Args;
				ValueWords.RemoveAt(0);
				Subsystem->SetMemberData(Args[0], FString::Join(ValueWords, TEXT(" ")));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs MembersCommand(
		TEXT("SteamLobbies.Members"),
		TEXT("Log the lobby members (host, connected, ready). Args: [MemberDataKey] to also log that key"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (USteamLobbySubsystem* Subsystem = SubsystemFor(World))
			{
				UE_LOG(LogSteamLobbies, Display, TEXT("Lobby %s: %d members, we are %s, all ready %s"), *Subsystem->GetCurrentLobbyId(), Subsystem->GetLobbyMembers().Num(),
					Subsystem->IsLobbyOwner() ? TEXT("host") : TEXT("client"), Subsystem->AreAllPlayersReady() ? TEXT("yes") : TEXT("no"));
				for (const FSteamLobbyMember& Member : Subsystem->GetLobbyMembers())
				{
					UE_LOG(LogSteamLobbies, Display, TEXT("  %s '%s' host %d connected %d ready %d%s"), *Member.SteamId, *Member.Name, Member.bIsOwner, Member.bIsConnected, Member.bIsReady,
						Args.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" %s='%s'"), *Args[0], *Subsystem->GetMemberData(Member.SteamId, Args[0])));
				}
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs QuickPlayCommand(
		TEXT("SteamLobbies.QuickPlay"),
		TEXT("Join the best open lobby, or create one. Args: [MaxPingMs]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (USteamLobbySubsystem* Subsystem = SubsystemFor(World))
			{
				const int32 MaxPing = Args.IsEmpty() ? 0 : FCString::Atoi(*Args[0]);
				Subsystem->QuickPlay(FSteamLobbySearchSettings(), FSteamLobbyCreateSettings(), MaxPing, [](bool bSuccess, const FString& LobbyId, bool bCreated, const FString& Error)
				{
					LogResult(!bSuccess ? TEXT("QuickPlay") : (bCreated ? TEXT("QuickPlay (created)") : TEXT("QuickPlay (joined)")), bSuccess, LobbyId, Error);
				});
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CountdownCommand(
		TEXT("SteamLobbies.Countdown"),
		TEXT("Host: start the match countdown, or cancel it. Args: [Seconds (default 5) | cancel]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (USteamLobbySubsystem* Subsystem = SubsystemFor(World))
			{
				if (!Args.IsEmpty() && Args[0] == TEXT("cancel"))
				{
					UE_CLOG(!Subsystem->CancelMatchCountdown(), LogSteamLobbies, Warning, TEXT("Countdown: nothing to cancel (host only)."));
					return;
				}
				const float Seconds = Args.IsEmpty() ? 5.f : FCString::Atof(*Args[0]);
				UE_CLOG(!Subsystem->StartMatchCountdown(Seconds, true), LogSteamLobbies, Warning, TEXT("Countdown: can't start (host only, on the lobby map, everyone ready)."));
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs LobbySettingsCommand(
		TEXT("SteamLobbies.LobbySettings"),
		TEXT("Host: change the lobby. Args: map <MapPath> | mode <Mode> | max <MaxPlayers> | password <Password or -> | jip <1|0>. No args: log them."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			USteamLobbySubsystem* Subsystem = SubsystemFor(World);
			if (!Subsystem)
			{
				return;
			}
			if (Args.Num() >= 2)
			{
				bool bOk = false;
				if (Args[0] == TEXT("map"))
				{
					FString Path = Args[1];
					if (!Path.Contains(TEXT(".")))
					{
						Path += TEXT(".") + FPackageName::GetShortName(Path); // /Game/Maps/Arena -> /Game/Maps/Arena.Arena
					}
					bOk = Subsystem->SetMatchMap(TSoftObjectPtr<UWorld>(FSoftObjectPath(Path)));
				}
				else if (Args[0] == TEXT("mode"))
				{
					bOk = Subsystem->SetMatchMode(Args[1]);
				}
				else if (Args[0] == TEXT("max"))
				{
					bOk = Subsystem->SetMaxMembers(FCString::Atoi(*Args[1]));
				}
				else if (Args[0] == TEXT("password"))
				{
					bOk = Subsystem->SetLobbyPassword(Args[1] == TEXT("-") ? FString() : Args[1]);
				}
				else if (Args[0] == TEXT("jip"))
				{
					bOk = Subsystem->SetAllowJoinInProgress(Args[1] != TEXT("0"));
				}
				UE_CLOG(!bOk, LogSteamLobbies, Warning, TEXT("LobbySettings: not changed (host only)."));
			}
			UE_LOG(LogSteamLobbies, Display, TEXT("Lobby settings: map %s, mode '%s', max %d, password %s, join in progress %s"),
				*Subsystem->GetMatchMap().GetLongPackageName(), *Subsystem->GetMatchMode(), Subsystem->GetLobbyMaxMembers(),
				Subsystem->IsLobbyPasswordProtected() ? TEXT("yes") : TEXT("no"), Subsystem->IsJoinInProgressAllowed() ? TEXT("yes") : TEXT("no"));
		}));

	FAutoConsoleCommandWithWorldAndArgs LeaveCommand(
		TEXT("SteamLobbies.Leave"),
		TEXT("Leave the current lobby and open the main menu map."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (USteamLobbySubsystem* Subsystem = SubsystemFor(World))
			{
				Subsystem->LeaveLobby(true);
			}
		}));

	FString EnterResponseToString(uint32 Response)
	{
		switch ((EChatRoomEnterResponse)Response)
		{
		case k_EChatRoomEnterResponseDoesntExist: return TEXT("The lobby no longer exists.");
		case k_EChatRoomEnterResponseNotAllowed: return TEXT("You are not allowed to join this lobby.");
		case k_EChatRoomEnterResponseFull: return TEXT("The lobby is full.");
		case k_EChatRoomEnterResponseBanned: return TEXT("You are banned from this lobby.");
		case k_EChatRoomEnterResponseLimited: return TEXT("Limited Steam accounts cannot join lobbies.");
		case k_EChatRoomEnterResponseCommunityBan: return TEXT("Your account has a Steam Community ban.");
		case k_EChatRoomEnterResponseMemberBlockedYou: return TEXT("A lobby member has blocked you.");
		case k_EChatRoomEnterResponseYouBlockedMember: return TEXT("You have blocked a lobby member.");
		case k_EChatRoomEnterResponseRatelimitExceeded: return TEXT("Too many join attempts, try again shortly.");
		default: return FString::Printf(TEXT("Could not enter the lobby (Steam response %u)."), Response);
		}
	}

	ELobbyType ToSteamLobbyType(ESteamLobbyVisibility Visibility)
	{
		switch (Visibility)
		{
		case ESteamLobbyVisibility::FriendsOnly: return k_ELobbyTypeFriendsOnly;
		case ESteamLobbyVisibility::Private: return k_ELobbyTypePrivate;
		case ESteamLobbyVisibility::Invisible: return k_ELobbyTypeInvisible;
		default: return k_ELobbyTypePublic;
		}
	}

	ELobbyDistanceFilter ToSteamDistance(ESteamLobbyDistance Distance)
	{
		switch (Distance)
		{
		case ESteamLobbyDistance::Close: return k_ELobbyDistanceFilterClose;
		case ESteamLobbyDistance::Far: return k_ELobbyDistanceFilterFar;
		case ESteamLobbyDistance::Worldwide: return k_ELobbyDistanceFilterWorldwide;
		default: return k_ELobbyDistanceFilterDefault;
		}
	}
}

/** Sees keys before the game does, so Escape opens the match menu without touching the game's player controller. */
class FSteamMatchMenuInput : public IInputProcessor
{
public:
	explicit FSteamMatchMenuInput(USteamLobbySubsystem* InOwner) : Owner(InOwner) {}

	virtual void Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override {}

	virtual bool HandleKeyDownEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent) override
	{
		const FKey Key = InKeyEvent.GetKey();
		USteamLobbySubsystem* Subsystem = Owner.Get();
		if (!Subsystem || InKeyEvent.IsRepeat())
		{
			return false;
		}
		// Enter opens the in-match chat line; Escape closes it before it would open the match menu.
		const bool bEnter = Key == EKeys::Enter;
		const bool bEscape = Key == EKeys::Escape || Key == EKeys::Gamepad_Special_Right;
		if ((bEnter || bEscape) && Subsystem->HandleChatKey(bEnter, bEscape))
		{
			return true;
		}
		if (!bEscape || !Subsystem->CanOpenMatchMenu())
		{
			return false;
		}
		Subsystem->SetMatchMenuOpen(!Subsystem->IsMatchMenuOpen());
		return true;
	}

	virtual const TCHAR* GetDebugName() const override { return TEXT("SteamLobbiesMatchMenu"); }

private:
	TWeakObjectPtr<USteamLobbySubsystem> Owner;
};

void USteamLobbySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// Registering Steam callbacks calls into steam_api, which is delay-loaded: only do it once SteamShared loaded the DLL.
	if (FSteamSharedModule::IsAvailable() && FSteamSharedModule::Get().AreSteamDllsLoaded())
	{
		Listener = MakeShared<FSteamLobbyListener>(this);
	}
	if (IsSteamAvailable() && GetDefault<USteamLobbySettings>()->bFilterChat && SteamUtils())
	{
		// False only means no filter for this language: FilterText then passes text through.
		SteamUtils()->InitFilterText(0);
		bChatFilterReady = true;
	}
	GameModePreLoginHandle = FGameModeEvents::OnGameModePreLoginEvent().AddUObject(this, &USteamLobbySubsystem::HandleGameModePreLogin);

	PreLoadMapHandle = FCoreUObjectDelegates::PreLoadMapWithContext.AddUObject(this, &USteamLobbySubsystem::HandlePreLoadMap);
	PostLoadMapHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &USteamLobbySubsystem::HandlePostLoadMap);
	if (GEngine)
	{
		NetworkFailureHandle = GEngine->OnNetworkFailure().AddUObject(this, &USteamLobbySubsystem::HandleNetworkFailure);
		TravelFailureHandle = GEngine->OnTravelFailure().AddUObject(this, &USteamLobbySubsystem::HandleTravelFailure);
	}

	// A game launched by accepting a Steam invite gets "+connect_lobby <id>". Joined once the first map is loaded.
	TArray<FString> Tokens, Switches;
	FCommandLine::Parse(FCommandLine::Get(), Tokens, Switches);
	const int32 ConnectIndex = Tokens.IndexOfByPredicate([](const FString& Token) { return Token.Equals(TEXT("+connect_lobby"), ESearchCase::IgnoreCase); });
	if (ConnectIndex != INDEX_NONE && Tokens.IsValidIndex(ConnectIndex + 1))
	{
		LaunchLobbyId = StringToId(Tokens[ConnectIndex + 1]);
	}

	// Escape / gamepad Menu during the match opens the match menu, whatever the game's own controller does.
	if (FSlateApplication::IsInitialized())
	{
		MatchMenuInput = MakeShared<FSteamMatchMenuInput>(this);
		FSlateApplication::Get().RegisterInputPreProcessor(MatchMenuInput);
	}

	bLastKnownSteamOnline = IsSteamOnline();
	UE_LOG(LogSteamLobbies, Log, TEXT("Steam lobbies ready: Steam %s, game tag '%s'."),
		!IsSteamAvailable() ? TEXT("NOT available (needs Standalone/packaged game with Steam running)")
			: (bLastKnownSteamOnline ? TEXT("available") : TEXT("running but OFFLINE (not connected to Steam's servers: account signed in elsewhere?)")),
		*GetDefault<USteamLobbySettings>()->GetEffectiveGameTag());

	// PIE fallback: no Steam in the editor (SteamSockets only starts in a game process), so the game net
	// driver falls back to IpNetDriver (plugin Config/Engine.ini). Lobby features stay off and step aside.
	if (GIsEditor)
	{
		UE_LOG(LogSteamLobbies, Display, TEXT("PIE: Steam lobbies are off in the editor. Multiplayer still works over IP: Play > Net Mode 'Play As Listen Server' with 2+ players."));
	}
}

void USteamLobbySubsystem::Deinitialize()
{
	FGameModeEvents::OnGameModePreLoginEvent().Remove(GameModePreLoginHandle);
	FCoreUObjectDelegates::PreLoadMapWithContext.Remove(PreLoadMapHandle);
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadMapHandle);
	if (GEngine)
	{
		GEngine->OnNetworkFailure().Remove(NetworkFailureHandle);
		GEngine->OnTravelFailure().Remove(TravelFailureHandle);
	}
	FTSTicker::GetCoreTicker().RemoveTicker(HostWaitTimeout);
	FTSTicker::GetCoreTicker().RemoveTicker(ConnectTimeout);
	FTSTicker::GetCoreTicker().RemoveTicker(MigrationTicker);
	FTSTicker::GetCoreTicker().RemoveTicker(SuccessorTicker);
	FTSTicker::GetCoreTicker().RemoveTicker(FindTimeout);
	FTSTicker::GetCoreTicker().RemoveTicker(SteamCallTimeout);
	StopCountdown();
	FTSTicker::GetCoreTicker().RemoveTicker(ScreenTicker);
	RemoveScreen();
	RemoveMatchMenu(false);
	if (MatchMenuInput.IsValid() && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().UnregisterInputPreProcessor(MatchMenuInput);
	}
	MatchMenuInput.Reset();

	LeaveSteamLobby();
	if (Listener.IsValid())
	{
		Listener->CancelAll();
		Listener.Reset();
	}

	Super::Deinitialize();
}

USteamLobbySubsystem* USteamLobbySubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull) : nullptr;
	const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	return GameInstance ? GameInstance->GetSubsystem<USteamLobbySubsystem>() : nullptr;
}

bool USteamLobbySubsystem::IsSteamAvailable() const
{
	return Listener.IsValid() && SteamUser() != nullptr && SteamMatchmaking() != nullptr && SteamFriends() != nullptr;
}

bool USteamLobbySubsystem::IsSteamOnline() const
{
	return IsSteamAvailable() && SteamUser()->BLoggedOn();
}

FString USteamLobbySubsystem::GetSteamOfflineReason() const
{
	if (!IsSteamAvailable())
	{
		return SteamUnavailableError();
	}
	if (SteamUser()->BLoggedOn())
	{
		return FString();
	}
	if (LastSteamDisconnectResult == k_EResultLoggedInElsewhere)
	{
		return TEXT("Steam went offline: this Steam account signed in somewhere else (another PC, or a Steam in a sandbox). Sign out there, then restart Steam.");
	}
	return TEXT("Steam is offline (not connected to Steam's servers). If this account is signed in somewhere else (another PC, or a Steam in a sandbox), sign out there. Then restart Steam.");
}

void USteamLobbySubsystem::HandleSteamConnectionChanged(bool bOnline, int32 Result)
{
	if (!bOnline)
	{
		LastSteamDisconnectResult = Result;
	}
	const bool bNowOnline = IsSteamOnline();
	if (bNowOnline == bLastKnownSteamOnline)
	{
		return;
	}
	bLastKnownSteamOnline = bNowOnline;
	const FString Reason = GetSteamOfflineReason();
	if (bNowOnline)
	{
		UE_LOG(LogSteamLobbies, Log, TEXT("Steam is connected to its servers again."));
	}
	else
	{
		UE_LOG(LogSteamLobbies, Warning, TEXT("Steam lost its connection to Steam's servers (EResult %d): %s"), Result, *Reason);
	}
	OnSteamOnlineChanged.Broadcast(bNowOnline, Reason);
}

// ---------------------------------------------------------------------------------------------
// Create
// ---------------------------------------------------------------------------------------------

void USteamLobbySubsystem::CreateLobby(const FSteamLobbyCreateSettings& Settings, FLobbyIdCallback OnComplete)
{
	auto Fail = [this, &OnComplete](const FString& Error)
	{
		UE_LOG(LogSteamLobbies, Warning, TEXT("Create lobby failed: %s"), *Error);
		LastError = Error;
		if (OnComplete)
		{
			OnComplete(false, FString(), Error);
		}
		else
		{
			OnLobbyError.Broadcast(Error);
		}
	};

	if (!IsSteamOnline()) // also catches "Steam running but offline" (account signed in elsewhere)
	{
		Fail(GetSteamOfflineReason());
		return;
	}
	if (PendingOp != EPendingOp::None)
	{
		Fail(TEXT("Another lobby create or join is already in progress."));
		return;
	}

	LeaveSteamLobby();

	const int32 MaxMembers = FMath::Clamp(Settings.MaxMembers, 1, 250);
	const SteamAPICall_t Call = SteamMatchmaking()->CreateLobby(ToSteamLobbyType(Settings.Visibility), MaxMembers);
	if (Call == k_uAPICallInvalid)
	{
		Fail(TEXT("Steam refused the create lobby request."));
		return;
	}

	PendingCreateSettings = Settings;
	PendingCreateCallback = MoveTemp(OnComplete);
	PendingOp = EPendingOp::Creating;
	Listener->WatchCreate(Call);
	StartSteamCallTimeout(EPendingOp::Creating);
	UpdateLoadingOverlay();
}

void USteamLobbySubsystem::HandleLobbyCreated(int32 Result, uint64 LobbyId, bool bIOFailure)
{
	if (PendingOp != EPendingOp::Creating)
	{
		// Cancelled while Steam was working on it.
		if (!bIOFailure && Result == k_EResultOK && IsSteamAvailable())
		{
			SteamMatchmaking()->LeaveLobby(CSteamID(LobbyId));
		}
		return;
	}
	if (bIOFailure || Result != k_EResultOK)
	{
		FinishCreate(false, FString::Printf(TEXT("Steam could not create the lobby (EResult %d)."), Result));
		return;
	}

	CurrentLobbyId = LobbyId;
	ISteamMatchmaking* Matchmaking = SteamMatchmaking();
	const CSteamID Lobby(LobbyId);

	// Hidden until the listen server is up and the host address is stored, so nobody joins too early.
	Matchmaking->SetLobbyJoinable(Lobby, false);

	const USteamLobbySettings* Settings = GetDefault<USteamLobbySettings>();
	const FString HostName = UTF8_TO_TCHAR(SteamFriends()->GetPersonaName());
	const FString LobbyName = PendingCreateSettings.Name.IsEmpty() ? FString::Printf(TEXT("%s's lobby"), *HostName) : PendingCreateSettings.Name;

	Matchmaking->SetLobbyData(Lobby, SteamLobbyKeys::Game, TCHAR_TO_UTF8(*Settings->GetEffectiveGameTag()));
	Matchmaking->SetLobbyData(Lobby, SteamLobbyKeys::Build, TCHAR_TO_UTF8(*Settings->BuildVersion));
	Matchmaking->SetLobbyData(Lobby, SteamLobbyKeys::Name, TCHAR_TO_UTF8(*LobbyName));
	Matchmaking->SetLobbyData(Lobby, SteamLobbyKeys::HostName, TCHAR_TO_UTF8(*HostName));
	Matchmaking->SetLobbyData(Lobby, SteamLobbyKeys::State, "lobby");

	// Match map / mode: from the create settings, else the first of the project's choices (if any).
	TSoftObjectPtr<UWorld> MatchMap = PendingCreateSettings.MatchMap;
	if (MatchMap.IsNull() && !Settings->MatchMapChoices.IsEmpty())
	{
		MatchMap = Settings->MatchMapChoices[0];
	}
	if (!MatchMap.IsNull())
	{
		Matchmaking->SetLobbyData(Lobby, SteamLobbyKeys::MatchMap, TCHAR_TO_UTF8(*MatchMap.ToSoftObjectPath().ToString()));
	}
	Matchmaking->SetLobbyData(Lobby, SteamLobbyKeys::Open, "1");
	HostPassword = PendingCreateSettings.Password;
	LobbyPassword = HostPassword;
	if (!HostPassword.IsEmpty())
	{
		Matchmaking->SetLobbyData(Lobby, SteamLobbyKeys::Locked, "1");
	}
	if (PendingCreateSettings.bAllowJoinInProgress)
	{
		Matchmaking->SetLobbyData(Lobby, SteamLobbyKeys::JoinInProgress, "1");
	}

	// Teams (optional): the create settings, else the project's. Stored on the lobby so every player (and a
	// future host after a migration) follows the same rules.
	const int32 Teams = PendingCreateSettings.TeamCount >= 0 ? PendingCreateSettings.TeamCount : Settings->TeamCount;
	if (Teams > 0)
	{
		const int32 TeamMax = PendingCreateSettings.MaxPlayersPerTeam >= 0 ? PendingCreateSettings.MaxPlayersPerTeam : Settings->MaxPlayersPerTeam;
		Matchmaking->SetLobbyData(Lobby, SteamLobbyKeys::TeamCount, TCHAR_TO_UTF8(*FString::FromInt(FMath::Min(Teams, 16))));
		Matchmaking->SetLobbyData(Lobby, SteamLobbyKeys::TeamMax, TCHAR_TO_UTF8(*FString::FromInt(FMath::Max(TeamMax, 0))));
		Matchmaking->SetLobbyData(Lobby, SteamLobbyKeys::TeamMode, TCHAR_TO_UTF8(*FString::FromInt((int32)Settings->TeamAssignment)));
		Matchmaking->SetLobbyData(Lobby, SteamLobbyKeys::TeamBalanced, Settings->bRequireBalancedTeams ? "1" : "0");
		Matchmaking->SetLobbyData(Lobby, TCHAR_TO_UTF8(*(KeyName(SteamLobbyKeys::TeamPrefix) + IdToString(SteamUser()->GetSteamID().ConvertToUint64()))), "0");
	}
	FString MatchMode = PendingCreateSettings.MatchMode;
	if (MatchMode.IsEmpty() && !Settings->MatchModeChoices.IsEmpty())
	{
		MatchMode = Settings->MatchModeChoices[0];
	}
	if (!MatchMode.IsEmpty())
	{
		Matchmaking->SetLobbyData(Lobby, SteamLobbyKeys::MatchMode, TCHAR_TO_UTF8(*MatchMode));
	}
	for (const TPair<FString, FString>& Pair : PendingCreateSettings.ExtraData)
	{
		Matchmaking->SetLobbyData(Lobby, TCHAR_TO_UTF8(*Pair.Key), TCHAR_TO_UTF8(*Pair.Value));
	}

	const FString Map = ResolveLobbyMap(PendingCreateSettings.Map);
	if (Map.IsEmpty())
	{
		FinishCreate(false, TEXT("No lobby map: pass one to Create Steam Lobby or set Default Lobby Map in Project Settings."));
		return;
	}

	// Clients compare their loaded map with this to know when to show the lobby screen.
	Matchmaking->SetLobbyData(Lobby, SteamLobbyKeys::Map, TCHAR_TO_UTF8(*Map));

	// The engine's empty Entry map has no game mode of its own: give it the lobby one.
	FString Options = TEXT("listen");
	if (Map == SteamLobbyMaps::Entry)
	{
		Options += TEXT("?game=/Script/SteamLobbies.SteamLobbyGameMode");
	}

	UE_LOG(LogSteamLobbies, Log, TEXT("Lobby %llu created, opening %s as listen server."), LobbyId, *Map);
	PendingOp = EPendingOp::OpeningListen;
	UGameplayStatics::OpenLevel(GetGameInstance(), FName(*Map), true, Options);
}

void USteamLobbySubsystem::FinishCreate(bool bSuccess, const FString& Error)
{
	const FString LobbyId = GetCurrentLobbyId();
	const bool bLeftMenu = PendingOp == EPendingOp::OpeningListen;
	PendingOp = EPendingOp::None;
	UpdateLoadingOverlay();
	FLobbyIdCallback Callback = MoveTemp(PendingCreateCallback);
	PendingCreateCallback = nullptr;

	if (!bSuccess)
	{
		UE_LOG(LogSteamLobbies, Warning, TEXT("Create lobby failed: %s"), *Error);
		LastError = Error;
		LeaveSteamLobby();
		if (bLeftMenu)
		{
			OpenMenuAfterLosingLobby(true); // the lobby map was loading as a listen server: go back, the menu shows LastError
		}
	}

	if (Callback)
	{
		Callback(bSuccess, bSuccess ? LobbyId : FString(), Error);
	}
	else if (!bSuccess)
	{
		OnLobbyError.Broadcast(Error);
	}
}

// ---------------------------------------------------------------------------------------------
// Find
// ---------------------------------------------------------------------------------------------

void USteamLobbySubsystem::FindLobbies(const FSteamLobbySearchSettings& Settings, FFindCallback OnComplete)
{
	if (!OnComplete)
	{
		OnComplete = [](bool, const TArray<FSteamLobbyResult>&, const FString&) {};
	}
	if (!IsSteamOnline()) // also catches "Steam running but offline" (account signed in elsewhere)
	{
		OnComplete(false, {}, GetSteamOfflineReason());
		return;
	}
	if (PendingFindCallback)
	{
		// Steam runs one search at a time (filters apply to the next request): this one runs after it.
		QueuedFinds.Add({ Settings, MoveTemp(OnComplete) });
		return;
	}

	// Filters apply to the next RequestLobbyList only, and are evaluated by Steam's servers.
	ISteamMatchmaking* Matchmaking = SteamMatchmaking();
	const USteamLobbySettings* LobbySettings = GetDefault<USteamLobbySettings>();
	Matchmaking->AddRequestLobbyListStringFilter(SteamLobbyKeys::Game, TCHAR_TO_UTF8(*LobbySettings->GetEffectiveGameTag()), k_ELobbyComparisonEqual);
	// Running matches stay joinable for Rejoin, but only list when they take new players.
	Matchmaking->AddRequestLobbyListStringFilter(SteamLobbyKeys::Open, "1", k_ELobbyComparisonEqual);
	if (!LobbySettings->BuildVersion.IsEmpty())
	{
		Matchmaking->AddRequestLobbyListStringFilter(SteamLobbyKeys::Build, TCHAR_TO_UTF8(*LobbySettings->BuildVersion), k_ELobbyComparisonEqual);
	}
	for (const TPair<FString, FString>& Pair : Settings.RequiredData)
	{
		Matchmaking->AddRequestLobbyListStringFilter(TCHAR_TO_UTF8(*Pair.Key), TCHAR_TO_UTF8(*Pair.Value), k_ELobbyComparisonEqual);
	}
	if (Settings.bOnlyWithFreeSlots)
	{
		Matchmaking->AddRequestLobbyListFilterSlotsAvailable(1);
	}
	Matchmaking->AddRequestLobbyListDistanceFilter(ToSteamDistance(Settings.Distance));
	Matchmaking->AddRequestLobbyListResultCountFilter(FMath::Clamp(Settings.MaxResults, 1, 500));

	const SteamAPICall_t Call = Matchmaking->RequestLobbyList();
	if (Call == k_uAPICallInvalid)
	{
		OnComplete(false, {}, TEXT("Steam refused the lobby search request."));
		return;
	}

	PendingFindCallback = MoveTemp(OnComplete);
	Listener->WatchFind(Call);

	// Steam answers in well under a second; when its backend is in trouble it may never answer.
	FTSTicker::GetCoreTicker().RemoveTicker(FindTimeout);
	FindTimeout = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
	{
		FindTimeout.Reset();
		if (PendingFindCallback)
		{
			UE_LOG(LogSteamLobbies, Warning, TEXT("Lobby search: no answer from Steam after 10 s."));
			Listener->CancelFind();
			HandleLobbyList(0, true); // fails it and starts the next queued search
		}
		return false;
	}), 10.f);
}

void USteamLobbySubsystem::StartSteamCallTimeout(EPendingOp Op)
{
	FTSTicker::GetCoreTicker().RemoveTicker(SteamCallTimeout);
	SteamCallTimeout = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this, Op](float)
	{
		SteamCallTimeout.Reset();
		if (PendingOp != Op)
		{
			return false;
		}
		// A late answer is handled as "cancelled" (the lobby is left right away).
		UE_LOG(LogSteamLobbies, Warning, TEXT("No answer from Steam after 15 s."));
		const FString Error = TEXT("Steam didn't answer. Steam may be having trouble: try again in a moment.");
		if (Op == EPendingOp::Creating)
		{
			Listener->CancelCreate();
			FinishCreate(false, Error);
		}
		else if (Op == EPendingOp::Entering)
		{
			Listener->CancelJoin();
			FinishJoin(false, Error);
		}
		return false;
	}), 15.f);
}

void USteamLobbySubsystem::HandleLobbyList(uint32 NumLobbies, bool bIOFailure)
{
	FFindCallback Callback = MoveTemp(PendingFindCallback);
	PendingFindCallback = nullptr;
	FTSTicker::GetCoreTicker().RemoveTicker(FindTimeout);
	FindTimeout.Reset();

	// Then start the next queued search, if any (unless the callback started one itself).
	ON_SCOPE_EXIT
	{
		if (!PendingFindCallback && !QueuedFinds.IsEmpty())
		{
			FQueuedFind Next = MoveTemp(QueuedFinds[0]);
			QueuedFinds.RemoveAt(0);
			FindLobbies(Next.Settings, MoveTemp(Next.Callback));
		}
	};

	if (!Callback)
	{
		return;
	}
	if (bIOFailure || !IsSteamAvailable())
	{
		Callback(false, {}, TEXT("Lobby search failed (Steam connection problem)."));
		return;
	}

	ISteamMatchmaking* Matchmaking = SteamMatchmaking();
	TArray<ANSICHAR> KeyBuffer, ValueBuffer;
	KeyBuffer.SetNumZeroed(k_nMaxLobbyKeyLength);
	ValueBuffer.SetNumZeroed(k_cubChatMetadataMax);

	TArray<FSteamLobbyResult> Results;
	Results.Reserve(NumLobbies);
	for (uint32 Index = 0; Index < NumLobbies; ++Index)
	{
		const CSteamID Lobby = Matchmaking->GetLobbyByIndex(Index);
		if (!Lobby.IsValid())
		{
			continue;
		}

		FSteamLobbyResult& Result = Results.AddDefaulted_GetRef();
		Result.LobbyId = IdToString(Lobby.ConvertToUint64());
		Result.NumMembers = Matchmaking->GetNumLobbyMembers(Lobby);
		Result.MaxMembers = Matchmaking->GetLobbyMemberLimit(Lobby);

		const int32 DataCount = Matchmaking->GetLobbyDataCount(Lobby);
		for (int32 DataIndex = 0; DataIndex < DataCount; ++DataIndex)
		{
			if (Matchmaking->GetLobbyDataByIndex(Lobby, DataIndex, KeyBuffer.GetData(), KeyBuffer.Num(), ValueBuffer.GetData(), ValueBuffer.Num()))
			{
				Result.Data.Add(UTF8_TO_TCHAR(KeyBuffer.GetData()), UTF8_TO_TCHAR(ValueBuffer.GetData()));
			}
		}
		if (const FString* Name = Result.Data.Find(KeyName(SteamLobbyKeys::Name)))
		{
			Result.Name = *Name;
		}
		if (const FString* HostName = Result.Data.Find(KeyName(SteamLobbyKeys::HostName)))
		{
			Result.HostName = *HostName;
		}
		if (const FString* MatchMap = Result.Data.Find(KeyName(SteamLobbyKeys::MatchMap)))
		{
			Result.MatchMap = FSoftObjectPath(*MatchMap).GetLongPackageName();
		}
		if (const FString* MatchMode = Result.Data.Find(KeyName(SteamLobbyKeys::MatchMode)))
		{
			Result.MatchMode = *MatchMode;
		}
		Result.bHasPassword = Result.Data.FindRef(KeyName(SteamLobbyKeys::Locked)) == TEXT("1");
		Result.bInMatch = Result.Data.FindRef(KeyName(SteamLobbyKeys::State)) == TEXT("match");

		// Ping estimate from the host's published relay location to ours (no packets sent).
		ISteamNetworkingUtils* NetworkingUtils = SteamNetworkingUtils();
		const FString* PingLocation = Result.Data.Find(KeyName(SteamLobbyKeys::Ping));
		SteamNetworkPingLocation_t HostLocation;
		if (NetworkingUtils && PingLocation && NetworkingUtils->ParsePingLocationString(TCHAR_TO_UTF8(**PingLocation), HostLocation))
		{
			const int32 Estimate = NetworkingUtils->EstimatePingTimeFromLocalHost(HostLocation);
			Result.PingMs = Estimate >= 0 ? Estimate : -1;
		}
	}

	UE_LOG(LogSteamLobbies, Log, TEXT("Lobby search found %d lobbies."), Results.Num());
	Callback(true, Results, FString());
}

// ---------------------------------------------------------------------------------------------
// Join
// ---------------------------------------------------------------------------------------------

void USteamLobbySubsystem::JoinLobby(const FString& LobbyIdString, FLobbyIdCallback OnComplete, const FString& Password)
{
	bLastJoinNeedsPassword = false;
	LastJoinLobbyId = LobbyIdString.TrimStartAndEnd();
	auto Fail = [this, &OnComplete](const FString& Error)
	{
		UE_LOG(LogSteamLobbies, Warning, TEXT("Join lobby failed: %s"), *Error);
		LastError = Error;
		bLastJoinFailedBeforeTravel = true;
		if (OnComplete)
		{
			OnComplete(false, FString(), Error);
		}
		else
		{
			OnLobbyError.Broadcast(Error);
		}
	};

	if (!IsSteamOnline()) // also catches "Steam running but offline" (account signed in elsewhere)
	{
		Fail(GetSteamOfflineReason());
		return;
	}
	if (PendingOp != EPendingOp::None)
	{
		Fail(TEXT("Another lobby create or join is already in progress."));
		return;
	}
	const CSteamID Lobby(StringToId(LobbyIdString));
	if (!Lobby.IsValid() || !Lobby.IsLobby())
	{
		Fail(FString::Printf(TEXT("'%s' is not a Steam lobby ID."), *LobbyIdString));
		return;
	}
	if (Lobby.ConvertToUint64() == CurrentLobbyId)
	{
		Fail(TEXT("Already in this lobby."));
		return;
	}

	LeaveSteamLobby();

	const SteamAPICall_t Call = SteamMatchmaking()->JoinLobby(Lobby);
	if (Call == k_uAPICallInvalid)
	{
		Fail(TEXT("Steam refused the join lobby request."));
		return;
	}

	PendingJoinCallback = MoveTemp(OnComplete);
	PendingJoinPassword = Password;
	PendingOp = EPendingOp::Entering;
	Listener->WatchJoin(Call);
	StartSteamCallTimeout(EPendingOp::Entering);
	SetJoinStage(ESteamLobbyJoinStage::Entering);
}

void USteamLobbySubsystem::SetJoinStage(ESteamLobbyJoinStage Stage)
{
	if (JoinStage == Stage)
	{
		return;
	}
	JoinStage = Stage;
	UE_LOG(LogSteamLobbies, Log, TEXT("Join stage: %s."), *StaticEnum<ESteamLobbyJoinStage>()->GetNameStringByValue((int64)Stage));
	UpdateLoadingOverlay();
	OnJoinStageChanged.Broadcast(Stage);
}

void USteamLobbySubsystem::HandlePreLoadMap(const FWorldContext& WorldContext, const FString& MapName)
{
	if (WorldContext.OwningGameInstance != GetGameInstance())
	{
		return;
	}
	// The connection to the host is made: the client starts loading its map.
	if (PendingOp == EPendingOp::Travelling)
	{
		FTSTicker::GetCoreTicker().RemoveTicker(ConnectTimeout);
		ConnectTimeout.Reset();
		SetJoinStage(ESteamLobbyJoinStage::Loading);
	}
	SetupMovieLoadingScreen(MapName);
}

// ---------------------------------------------------------------------------------------------
// Quick Play
// ---------------------------------------------------------------------------------------------

void USteamLobbySubsystem::QuickPlay(const FSteamLobbySearchSettings& SearchSettings, const FSteamLobbyCreateSettings& CreateSettings, int32 MaxPingMs, FQuickPlayCallback OnComplete)
{
	if (!OnComplete)
	{
		OnComplete = [](bool, const FString&, bool, const FString&) {};
	}
	if (PendingOp != EPendingOp::None)
	{
		OnComplete(false, FString(), false, TEXT("Another lobby create or join is already in progress."));
		return;
	}

	FSteamLobbySearchSettings Search = SearchSettings;
	Search.bOnlyWithFreeSlots = true;
	TWeakObjectPtr<USteamLobbySubsystem> WeakThis = this;
	FindLobbies(Search, [WeakThis, CreateSettings, MaxPingMs, OnComplete](bool bFound, const TArray<FSteamLobbyResult>& Lobbies, const FString& Error)
	{
		USteamLobbySubsystem* This = WeakThis.Get();
		if (!This)
		{
			return;
		}
		if (!bFound)
		{
			OnComplete(false, FString(), false, Error);
			return;
		}

		// No password lobbies; running matches only when they take players in progress.
		TArray<FSteamLobbyResult> Candidates = Lobbies.FilterByPredicate([MaxPingMs](const FSteamLobbyResult& Lobby)
		{
			const bool bOpen = !Lobby.bInMatch || Lobby.Data.FindRef(KeyName(SteamLobbyKeys::JoinInProgress)) == TEXT("1");
			const bool bPingOk = MaxPingMs <= 0 || (Lobby.PingMs >= 0 && Lobby.PingMs <= MaxPingMs);
			return bOpen && bPingOk && !Lobby.bHasPassword && Lobby.NumMembers < Lobby.MaxMembers;
		});
		// Lobbies before running matches; known ping first, lowest first; then the fullest (closest to starting).
		Candidates.Sort([](const FSteamLobbyResult& A, const FSteamLobbyResult& B)
		{
			if (A.bInMatch != B.bInMatch)
			{
				return !A.bInMatch;
			}
			if ((A.PingMs >= 0) != (B.PingMs >= 0))
			{
				return A.PingMs >= 0;
			}
			if (A.PingMs != B.PingMs)
			{
				return A.PingMs < B.PingMs;
			}
			return A.NumMembers > B.NumMembers;
		});

		TArray<FString> LobbyIds;
		for (const FSteamLobbyResult& Lobby : Candidates)
		{
			LobbyIds.Add(Lobby.LobbyId);
		}
		UE_LOG(LogSteamLobbies, Log, TEXT("Quick Play: %d open lobbies of %d found."), LobbyIds.Num(), Lobbies.Num());
		This->QuickPlayTryJoin(MoveTemp(LobbyIds), 0, CreateSettings, OnComplete);
	});
}

void USteamLobbySubsystem::QuickPlayTryJoin(TArray<FString> Candidates, int32 Index, FSteamLobbyCreateSettings CreateSettings, FQuickPlayCallback OnComplete)
{
	constexpr int32 MaxJoinAttempts = 3;
	if (!Candidates.IsValidIndex(Index) || Index >= MaxJoinAttempts)
	{
		UE_LOG(LogSteamLobbies, Log, TEXT("Quick Play: no lobby to join, creating one."));
		CreateLobby(CreateSettings, [OnComplete](bool bSuccess, const FString& LobbyId, const FString& Error)
		{
			OnComplete(bSuccess, LobbyId, true, Error);
		});
		return;
	}

	const FString LobbyId = Candidates[Index];
	TWeakObjectPtr<USteamLobbySubsystem> WeakThis = this;
	JoinLobby(LobbyId, [WeakThis, Candidates, Index, CreateSettings, OnComplete](bool bSuccess, const FString& JoinedLobbyId, const FString& Error)
	{
		USteamLobbySubsystem* This = WeakThis.Get();
		if (bSuccess || !This || !This->bLastJoinFailedBeforeTravel)
		{
			// Joined, or failed after leaving this map (nothing left to try from here).
			OnComplete(bSuccess, JoinedLobbyId, false, Error);
			return;
		}
		UE_LOG(LogSteamLobbies, Log, TEXT("Quick Play: could not join (%s), trying the next lobby."), *Error);
		This->LastError.Reset(); // not the final outcome
		This->QuickPlayTryJoin(Candidates, Index + 1, CreateSettings, OnComplete);
	});
}

void USteamLobbySubsystem::HandleLobbyEntered(uint64 LobbyId, uint32 Response, bool bIOFailure)
{
	if (PendingOp != EPendingOp::Entering)
	{
		if (!bIOFailure && Response == k_EChatRoomEnterResponseSuccess && IsSteamAvailable())
		{
			SteamMatchmaking()->LeaveLobby(CSteamID(LobbyId));
		}
		return;
	}
	if (bIOFailure)
	{
		FinishJoin(false, TEXT("Could not enter the lobby (Steam connection problem)."));
		return;
	}
	if (Response != k_EChatRoomEnterResponseSuccess)
	{
		FinishJoin(false, EnterResponseToString(Response));
		return;
	}

	CurrentLobbyId = LobbyId;

	// Invites and raw IDs skip the search filters, so check the lobby really is this game and build.
	const USteamLobbySettings* Settings = GetDefault<USteamLobbySettings>();
	if (GetLobbyData(KeyName(SteamLobbyKeys::Game)) != Settings->GetEffectiveGameTag())
	{
		FinishJoin(false, TEXT("This lobby belongs to a different game."));
		return;
	}
	const FString LobbyBuild = GetLobbyData(KeyName(SteamLobbyKeys::Build));
	if (LobbyBuild != Settings->BuildVersion)
	{
		FinishJoin(false, FString::Printf(TEXT("Version mismatch: the lobby runs '%s', you have '%s'."), *LobbyBuild, *Settings->BuildVersion));
		return;
	}
	if (IsLocalPlayerKicked())
	{
		FinishJoin(false, SteamLobbyErrors::Kicked);
		return;
	}
	if (GetLobbyData(KeyName(SteamLobbyKeys::State)) == TEXT("match") && !IsJoinInProgressAllowed())
	{
		// Players of this match may come back (Rejoin); nobody else.
		TArray<FString> Roster;
		GetLobbyData(KeyName(SteamLobbyKeys::Roster)).ParseIntoArray(Roster, TEXT(","));
		if (!Roster.Contains(GetLocalSteamId()))
		{
			FinishJoin(false, TEXT("The match has already started."));
			return;
		}
	}
	if (IsLobbyPasswordProtected())
	{
		if (PendingJoinPassword.IsEmpty())
		{
			bLastJoinNeedsPassword = true;
			FinishJoin(false, SteamLobbyErrors::NeedsPassword);
			return;
		}
		// The host checks this proof when we connect (the password itself never goes on the lobby).
		SetMemberData(KeyName(SteamLobbyKeys::PasswordProof), MakePasswordProof(PendingJoinPassword, CurrentLobbyId, GetLocalSteamId()));
	}

	PendingOp = EPendingOp::WaitingForHost;
	SetJoinStage(ESteamLobbyJoinStage::WaitingForHost);
	HostWaitTimeout =FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
	{
		HostWaitTimeout.Reset();
		if (PendingOp == EPendingOp::WaitingForHost)
		{
			FinishJoin(false, TEXT("The host never finished opening the lobby."));
		}
		return false;
	}), HostWaitTimeoutSeconds);

	TryTravelToHost();
}

void USteamLobbySubsystem::TryTravelToHost()
{
	const FString HostId = GetLobbyData(KeyName(SteamLobbyKeys::HostId));
	if (HostId.IsEmpty())
	{
		// The host is still loading its listen map; HandleLobbyDataUpdate retries when the address arrives.
		UE_LOG(LogSteamLobbies, Log, TEXT("Lobby %llu entered, waiting for the host's address."), CurrentLobbyId);
		return;
	}
	if (HostId == GetLocalSteamId())
	{
		FinishJoin(false, TEXT("You are the host of this lobby."));
		return;
	}
	if (IsLobbyPasswordProtected()
		&& GetMemberData(GetLocalSteamId(), KeyName(SteamLobbyKeys::PasswordProof)) != MakePasswordProof(PendingJoinPassword, CurrentLobbyId, GetLocalSteamId()))
	{
		// Our proof isn't on the lobby yet: connecting now could reach the host before it does.
		UE_LOG(LogSteamLobbies, Log, TEXT("Lobby %llu entered, waiting for Steam to store the password proof."), CurrentLobbyId);
		return;
	}

	FString Port = GetLobbyData(KeyName(SteamLobbyKeys::Port));
	if (Port.IsEmpty())
	{
		Port = FString::FromInt(FURL::UrlConfig.DefaultPort);
	}

	// SteamSockets resolves "steam.<SteamID64>" to a P2P connection through Steam's relays (no port forwarding needed).
	const FString Url = FString::Printf(TEXT("steam.%s:%s"), *HostId, *Port);
	UE_LOG(LogSteamLobbies, Log, TEXT("Lobby %llu entered, travelling to %s."), CurrentLobbyId, *Url);

	PendingOp = EPendingOp::Travelling;
	FTSTicker::GetCoreTicker().RemoveTicker(HostWaitTimeout);
	HostWaitTimeout.Reset();
	SetJoinStage(ESteamLobbyJoinStage::Connecting);

	// Steam's own connect timeout is long; give up sooner with a clear reason (the map load stops this).
	const float TimeoutSeconds = GetDefault<USteamLobbySettings>()->ConnectTimeoutSeconds;
	FTSTicker::GetCoreTicker().RemoveTicker(ConnectTimeout);
	ConnectTimeout = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this, TimeoutSeconds](float)
	{
		ConnectTimeout.Reset();
		if (PendingOp == EPendingOp::Travelling && JoinStage == ESteamLobbyJoinStage::Connecting)
		{
			if (UWorld* World = GetGameInstance()->GetWorld())
			{
				GEngine->CancelPending(World); // drops the connection attempt, the player stays on this map
			}
			FinishJoin(false, FString::Printf(TEXT("Could not reach the host (no answer after %.0f s)."), TimeoutSeconds));
		}
		return false;
	}), TimeoutSeconds);

	if (APlayerController* PlayerController = GetGameInstance()->GetFirstLocalPlayerController())
	{
		PlayerController->ClientTravel(Url, TRAVEL_Absolute);
	}
	else
	{
		GEngine->SetClientTravel(GetGameInstance()->GetWorld(), *Url, TRAVEL_Absolute);
	}
}

void USteamLobbySubsystem::FinishJoin(bool bSuccess, const FString& Error)
{
	const FString LobbyId = GetCurrentLobbyId();
	const bool bLeftMenu = PendingOp == EPendingOp::Travelling;
	PendingOp = EPendingOp::None;
	bLastJoinFailedBeforeTravel = !bSuccess && !bLeftMenu;
	FTSTicker::GetCoreTicker().RemoveTicker(HostWaitTimeout);
	HostWaitTimeout.Reset();
	FTSTicker::GetCoreTicker().RemoveTicker(ConnectTimeout);
	ConnectTimeout.Reset();
	SetJoinStage(bSuccess ? ESteamLobbyJoinStage::Joined : ESteamLobbyJoinStage::Failed);
	JoinStage = ESteamLobbyJoinStage::None; // the next join starts over (no event for this)
	const bool bAfterMigration = bJoiningAfterMigration;
	bJoiningAfterMigration = false;
	if (bSuccess)
	{
		LobbyPassword = PendingJoinPassword;
		// Our relay location, for picking the host successor.
		FTSTicker::GetCoreTicker().RemoveTicker(PingTicker);
		PingTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &USteamLobbySubsystem::TickPublishPingLocation), 1.f);
		if (bAfterMigration)
		{
			UE_LOG(LogSteamLobbies, Log, TEXT("Host migration done: reconnected to %s."), *GetPersonaName(GetHostSteamId()));
			OnHostMigrated.Broadcast(GetHostSteamId(), false);
		}
	}
	else if (bAfterMigration)
	{
		bMigratedMatch = false;
	}
	UpdateLoadingOverlay();
	FLobbyIdCallback Callback = MoveTemp(PendingJoinCallback);
	PendingJoinCallback = nullptr;

	if (!bSuccess)
	{
		UE_LOG(LogSteamLobbies, Warning, TEXT("Join lobby failed: %s"), *Error);
		LastError = Error;
		LeaveSteamLobby();
		if (bLeftMenu)
		{
			OpenMenuAfterLosingLobby(false); // the engine would drop us on the Game Default Map; the menu shows LastError
		}
	}

	if (Callback)
	{
		Callback(bSuccess, bSuccess ? LobbyId : FString(), Error);
	}
	else if (!bSuccess)
	{
		OnLobbyError.Broadcast(Error);
	}
}

// ---------------------------------------------------------------------------------------------
// Engine events
// ---------------------------------------------------------------------------------------------

bool USteamLobbySubsystem::IsOurWorld(const UWorld* World) const
{
	return World && World->GetGameInstance() == GetGameInstance();
}

void USteamLobbySubsystem::HandlePostLoadMap(UWorld* World)
{
	if (!IsOurWorld(World))
	{
		return;
	}

	CurrentMapPath = UWorld::RemovePIEPrefix(World->GetPackage()->GetName());
	RemoveMatchMenu(false); // belonged to the previous map
	MapLoadWidget = nullptr; // the movie player is done with it

	if (!bStartupHandled)
	{
		bStartupHandled = true;
		if (ShouldOpenMenuAtStartup(World))
		{
			UE_LOG(LogSteamLobbies, Log, TEXT("Opening the main menu at startup (turn off with Open Menu On Startup, or launch with -NoSteamMenu)."));
			OpenMainMenu(); // the launch invite, if any, is joined from the menu
			return;
		}
	}

	HandleLobbyMapLoaded(World);

	// Host back on the lobby map (after Create, or Return To Lobby from a match): lobby open again.
	if (PendingOp == EPendingOp::None && IsLobbyOwner() && CurrentMapPath == GetLobbyMapPath())
	{
		const AGameModeBase* GameMode = World->GetAuthGameMode();
		UE_CLOG(!Cast<ASteamLobbyGameMode>(GameMode), LogSteamLobbies, Warning,
			TEXT("The lobby map %s runs game mode %s, not SteamLobbyGameMode: no ready flags, no Start. Set its GameMode Override (World Settings) to SteamLobbyGameMode or a child."),
			*CurrentMapPath, GameMode ? *GameMode->GetClass()->GetName() : TEXT("none"));
		SetLobbyData(KeyName(SteamLobbyKeys::State), TEXT("lobby"));
		SetLobbyData(KeyName(SteamLobbyKeys::Open), TEXT("1"));
		SetLobbyData(KeyName(SteamLobbyKeys::Roster), FString());
		PublishCurrentMapUrl(GetLobbyMapUrl());
		SetLobbyJoinable(true);
		bMigratedMatch = false;
		UpdateRichPresence();
	}

	UpdateScreen(World);
}

FString USteamLobbySubsystem::GetLobbyMapUrl() const
{
	const FString LobbyMap = GetLobbyMapPath();
	FString Url = LobbyMap + TEXT("?listen");
	if (LobbyMap == SteamLobbyMaps::Entry)
	{
		Url += TEXT("?game=/Script/SteamLobbies.SteamLobbyGameMode"); // the empty Entry map has no game mode of its own
	}
	return Url;
}

void USteamLobbySubsystem::HandleLobbyMapLoaded(UWorld* World)
{
	if (PendingOp == EPendingOp::OpeningListen)
	{
		const UNetDriver* NetDriver = World->GetNetDriver();
		if (World->GetNetMode() != NM_ListenServer || !NetDriver)
		{
			FinishCreate(false, TEXT("The lobby map did not open as a listen server."));
			return;
		}
		if (!NetDriver->GetClass()->GetName().Contains(TEXT("SteamSockets")))
		{
			// The IpNetDriver fallback still listens, but nobody could reach it through steam.<id>.
			FinishCreate(false, FString::Printf(TEXT("The listen server uses %s instead of SteamSocketsNetDriver. Check the NetDriverDefinitions in DefaultEngine.ini (see the plugin README)."),
				*NetDriver->GetClass()->GetName()));
			return;
		}

		ISteamMatchmaking* Matchmaking = SteamMatchmaking();
		const CSteamID Lobby(CurrentLobbyId);
		Matchmaking->SetLobbyData(Lobby, SteamLobbyKeys::HostId, TCHAR_TO_UTF8(*GetLocalSteamId()));
		Matchmaking->SetLobbyData(Lobby, SteamLobbyKeys::Port, TCHAR_TO_UTF8(*FString::FromInt(World->URL.Port)));
		Matchmaking->SetLobbyJoinable(Lobby, true);

		UE_LOG(LogSteamLobbies, Log, TEXT("Lobby %llu is open (listening on steam.%s:%d)."), CurrentLobbyId, *GetLocalSteamId(), World->URL.Port);

		// Ping for the lobby list: Steam needs a few seconds after startup to measure the relays.
		FTSTicker::GetCoreTicker().RemoveTicker(PingTicker);
		PingTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &USteamLobbySubsystem::TickPublishPingLocation), 1.f);
		TickPublishPingLocation(0.f);
		PublishCurrentMapUrl(GetLobbyMapUrl());
		StartSuccessorElection();

		FinishCreate(true, FString());
		UpdateRichPresence();
		return;
	}

	if (PendingOp == EPendingOp::Migrating && bReHosting)
	{
		// Host migration: we opened the map as the new host. Point everyone here.
		const UNetDriver* NetDriver = World->GetNetDriver();
		if (World->GetNetMode() != NM_ListenServer || !NetDriver)
		{
			FinishMigrationFailed(TEXT("The new host could not open the map as a listen server."));
			return;
		}
		ISteamMatchmaking* Matchmaking = SteamMatchmaking();
		const CSteamID Lobby(CurrentLobbyId);
		Matchmaking->SetLobbyData(Lobby, SteamLobbyKeys::HostId, TCHAR_TO_UTF8(*GetLocalSteamId()));
		Matchmaking->SetLobbyData(Lobby, SteamLobbyKeys::HostName, SteamFriends()->GetPersonaName());
		Matchmaking->SetLobbyData(Lobby, SteamLobbyKeys::Port, TCHAR_TO_UTF8(*FString::FromInt(World->URL.Port)));
		Matchmaking->SetLobbyJoinable(Lobby, true);

		FTSTicker::GetCoreTicker().RemoveTicker(MigrationTicker);
		MigrationTicker.Reset();
		PendingOp = EPendingOp::None;
		bReHosting = false;
		UE_LOG(LogSteamLobbies, Log, TEXT("Host migration done: we host lobby %llu now (steam.%s:%d)."), CurrentLobbyId, *GetLocalSteamId(), World->URL.Port);

		FTSTicker::GetCoreTicker().RemoveTicker(PingTicker);
		PingTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &USteamLobbySubsystem::TickPublishPingLocation), 1.f);
		TickPublishPingLocation(0.f);
		StartSuccessorElection();
		ProcessTeams(); // teams are on the lobby: they carry over; requests made meanwhile get handled
		UpdateRichPresence();
		UpdateLoadingOverlay();
		OnHostMigrated.Broadcast(GetLocalSteamId(), true);
		return;
	}

	if (PendingOp == EPendingOp::Travelling)
	{
		if (World->GetNetMode() == NM_Client)
		{
			UE_LOG(LogSteamLobbies, Log, TEXT("Connected to the host of lobby %llu."), CurrentLobbyId);
			FinishJoin(true, FString());
			UpdateRichPresence();
		}
		return;
	}

	if (LaunchLobbyId != 0 && PendingOp == EPendingOp::None)
	{
		const FString LobbyId = IdToString(LaunchLobbyId);
		LaunchLobbyId = 0;
		UE_LOG(LogSteamLobbies, Log, TEXT("Joining lobby %s from the launch invite."), *LobbyId);
		OnInviteAccepted.Broadcast(LobbyId);
		JoinLobby(LobbyId, nullptr);
	}
}

void USteamLobbySubsystem::HandleNetworkFailure(UWorld* World, UNetDriver* NetDriver, ENetworkFailure::Type FailureType, const FString& Error)
{
	// While connecting, failures come from the pending net game driver with no world.
	bool bOurs = IsOurWorld(World);
	if (!World && NetDriver && GEngine)
	{
		const FWorldContext* Context = GEngine->GetWorldContextFromPendingNetGameNetDriver(NetDriver);
		bOurs = Context && Context->OwningGameInstance == GetGameInstance();
	}
	if (!bOurs || (NetDriver && NetDriver->NetDriverName != NAME_GameNetDriver && NetDriver->NetDriverName != NAME_PendingNetDriver))
	{
		return;
	}

	const FString Reason = FString::Printf(TEXT("%s: %s"), ENetworkFailure::ToString(FailureType), *Error);
	if (PendingOp == EPendingOp::Travelling || PendingOp == EPendingOp::WaitingForHost)
	{
		// The host's own refusals (HandleGameModePreLogin) come back as the error text.
		if (Error.Contains(SteamLobbyErrors::WrongPassword))
		{
			bLastJoinNeedsPassword = true;
			FinishJoin(false, SteamLobbyErrors::WrongPassword);
		}
		else if (Error.Contains(SteamLobbyErrors::Kicked))
		{
			FinishJoin(false, SteamLobbyErrors::Kicked);
		}
		else
		{
			FinishJoin(false, FString::Printf(TEXT("Could not connect to the host (%s)."), *Reason));
		}
	}
	else if (PendingOp == EPendingOp::OpeningListen)
	{
		FinishCreate(false, FString::Printf(TEXT("The listen server failed (%s)."), *Reason));
	}
	else if (IsInLobby() && IsLocalPlayerKicked())
	{
		// The engine already sends the player back to the default map; just drop the Steam lobby too.
		LeaveSteamLobby();
		LastError = TEXT("You were kicked from the lobby by the host.");
		OnLobbyError.Broadcast(LastError);
		OpenMenuAfterLosingLobby(false); // the engine already leaves the map (to the Game Default Map)
	}
	else if (IsInLobby())
	{
		// Host crashed or left, or our own connection dropped: host migration sorts out which (or back to the menu).
		BeginHostLost(Reason);
	}
}

void USteamLobbySubsystem::HandleTravelFailure(UWorld* World, ETravelFailure::Type FailureType, const FString& Error)
{
	if (World && !IsOurWorld(World))
	{
		return;
	}

	const FString Reason = FString::Printf(TEXT("%s: %s"), ETravelFailure::ToString(FailureType), *Error);
	if (PendingOp == EPendingOp::Travelling || PendingOp == EPendingOp::WaitingForHost)
	{
		FinishJoin(false, FString::Printf(TEXT("Could not travel to the host (%s)."), *Reason));
	}
	else if (PendingOp == EPendingOp::OpeningListen)
	{
		FinishCreate(false, FString::Printf(TEXT("Could not open the lobby map (%s)."), *Reason));
	}
	else if (PendingOp == EPendingOp::Migrating && bReHosting)
	{
		FinishMigrationFailed(FString::Printf(TEXT("The new host could not open the map (%s)."), *Reason));
	}
}

// ---------------------------------------------------------------------------------------------
// Steam lobby events
// ---------------------------------------------------------------------------------------------

void USteamLobbySubsystem::HandleLobbyChatUpdate(uint64 LobbyId, uint64 ChangedUser, uint32 StateChange)
{
	if (LobbyId != CurrentLobbyId)
	{
		return;
	}

	// "X joined / left" lines in the chat.
	FSteamLobbyChatMessage Line;
	Line.bIsSystem = true;
	const FString Name = GetPersonaName(IdToString(ChangedUser));
	if (StateChange & k_EChatMemberStateChangeEntered)
	{
		Line.Message = FString::Printf(TEXT("%s joined the lobby."), *Name);
	}
	else if (StateChange & (k_EChatMemberStateChangeLeft | k_EChatMemberStateChangeDisconnected | k_EChatMemberStateChangeKicked | k_EChatMemberStateChangeBanned))
	{
		Line.Message = FString::Printf(TEXT("%s left the lobby."), *Name);
	}
	if (!Line.Message.IsEmpty())
	{
		AddChatMessage(Line);
	}

	const FString ChangedId = IdToString(ChangedUser);
	const bool bLeft = (StateChange & (k_EChatMemberStateChangeLeft | k_EChatMemberStateChangeDisconnected)) != 0;
	if (bLeft && ChangedId == GetHostSteamId() && !IsLobbyOwner() && PendingOp == EPendingOp::None)
	{
		// The host left Steam's lobby (or its Steam dropped): usually before our game connection notices.
		BeginHostLost(TEXT("the host left"));
	}
	else if ((StateChange & k_EChatMemberStateChangeEntered) && IsLobbyOwner() && IsInMatch())
	{
		// Joined during the match (join in progress): they may rejoin later too.
		TArray<FString> Roster;
		GetLobbyData(KeyName(SteamLobbyKeys::Roster)).ParseIntoArray(Roster, TEXT(","));
		if (!Roster.Contains(ChangedId))
		{
			Roster.Add(ChangedId);
			SetLobbyData(KeyName(SteamLobbyKeys::Roster), FString::Join(Roster, TEXT(",")));
		}
	}

	ProcessTeams(); // host: newcomers get a team (a leaver's slot frees up by itself)
	CheckTeamsChanged();
	OnLobbyMembersChanged.Broadcast();
}

void USteamLobbySubsystem::HandleLobbyDataUpdate(uint64 LobbyId, uint64 Member, bool bSuccess)
{
	if (LobbyId != CurrentLobbyId || !bSuccess)
	{
		return;
	}
	if (LobbyId != Member)
	{
		// A member changed their own data (Set Member Data).
		UE_LOG(LogSteamLobbies, Log, TEXT("Member data changed: %llu."), Member);
		if (PendingOp == EPendingOp::WaitingForHost && IdToString(Member) == GetLocalSteamId())
		{
			TryTravelToHost(); // our password proof may have arrived
		}
		ProcessTeams(); // host: a team request may have come in
		CheckTeamsChanged();
		OnMemberDataChanged.Broadcast(IdToString(Member));
		return;
	}
	if (CheckKicked())
	{
		return;
	}
	if (PendingOp == EPendingOp::WaitingForHost)
	{
		TryTravelToHost();
	}
	if (PendingOp == EPendingOp::None)
	{
		ApplyCountdown(GetLobbyData(KeyName(SteamLobbyKeys::Countdown)));
	}
	CheckTeamsChanged();
	UpdateRichPresence(); // the lobby may have switched between "lobby" and "match"
	OnLobbyDataChanged.Broadcast();
}

void USteamLobbySubsystem::HandleJoinRequested(uint64 LobbyId)
{
	const FString LobbyIdString = IdToString(LobbyId);
	UE_LOG(LogSteamLobbies, Log, TEXT("Steam invite accepted for lobby %s."), *LobbyIdString);
	OnInviteAccepted.Broadcast(LobbyIdString);
	if (GetDefault<USteamLobbySettings>()->bAutoJoinInvites)
	{
		JoinLobby(LobbyIdString, nullptr);
	}
}

void USteamLobbySubsystem::HandleAvatarLoaded(uint64 SteamId)
{
	const FString SteamIdString = IdToString(SteamId);
	AvatarCache.Remove(SteamIdString);
	OnAvatarLoaded.Broadcast(SteamIdString);
}

// ---------------------------------------------------------------------------------------------
// Lobby state
// ---------------------------------------------------------------------------------------------

FString USteamLobbySubsystem::GetCurrentLobbyId() const
{
	return CurrentLobbyId != 0 ? IdToString(CurrentLobbyId) : FString();
}

bool USteamLobbySubsystem::IsLobbyOwner() const
{
	if (!IsInLobby() || !IsSteamAvailable())
	{
		return false;
	}
	// The host address is only stored once the listen server is up; until then the creator is the host.
	const FString HostId = GetHostSteamId();
	if (HostId.IsEmpty())
	{
		return SteamMatchmaking()->GetLobbyOwner(CSteamID(CurrentLobbyId)) == SteamUser()->GetSteamID();
	}
	return HostId == GetLocalSteamId();
}

TArray<FSteamLobbyMember> USteamLobbySubsystem::GetLobbyMembers() const
{
	TArray<FSteamLobbyMember> Members;
	if (!IsInLobby() || !IsSteamAvailable())
	{
		return Members;
	}

	ISteamMatchmaking* Matchmaking = SteamMatchmaking();
	const CSteamID Lobby(CurrentLobbyId);
	FString HostId = GetHostSteamId();
	if (HostId.IsEmpty())
	{
		HostId = IdToString(Matchmaking->GetLobbyOwner(Lobby).ConvertToUint64());
	}
	const int32 Count = Matchmaking->GetNumLobbyMembers(Lobby);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const CSteamID MemberId = Matchmaking->GetLobbyMemberByIndex(Lobby, Index);
		FSteamLobbyMember& Member = Members.AddDefaulted_GetRef();
		Member.SteamId = IdToString(MemberId.ConvertToUint64());
		Member.Name = GetPersonaName(Member.SteamId);
		Member.bIsOwner = Member.SteamId == HostId;
		Member.Team = GetTeam(Member.SteamId);
		if (const APlayerState* PlayerState = FindPlayerState(Member.SteamId))
		{
			Member.bIsConnected = true;
			const ASteamLobbyPlayerState* LobbyPlayerState = Cast<ASteamLobbyPlayerState>(PlayerState);
			Member.bIsReady = LobbyPlayerState && LobbyPlayerState->IsReady();
		}
	}
	return Members;
}

FString USteamLobbySubsystem::GetLobbyData(const FString& Key) const
{
	if (!IsInLobby() || !IsSteamAvailable())
	{
		return FString();
	}
	return UTF8_TO_TCHAR(SteamMatchmaking()->GetLobbyData(CSteamID(CurrentLobbyId), TCHAR_TO_UTF8(*Key)));
}

FString USteamLobbySubsystem::GetCurrentLobbyName() const
{
	return GetLobbyData(KeyName(SteamLobbyKeys::Name));
}

FString USteamLobbySubsystem::GetHostSteamId() const
{
	return GetLobbyData(KeyName(SteamLobbyKeys::HostId));
}

int32 USteamLobbySubsystem::GetLobbyMaxMembers() const
{
	return IsInLobby() && IsSteamAvailable() ? SteamMatchmaking()->GetLobbyMemberLimit(CSteamID(CurrentLobbyId)) : 0;
}

FString USteamLobbySubsystem::ConsumeLastError()
{
	FString Error = MoveTemp(LastError);
	LastError.Reset();
	return Error;
}

bool USteamLobbySubsystem::SetLobbyData(const FString& Key, const FString& Value)
{
	if (!IsLobbyOwner())
	{
		return false;
	}
	return SteamMatchmaking()->SetLobbyData(CSteamID(CurrentLobbyId), TCHAR_TO_UTF8(*Key), TCHAR_TO_UTF8(*Value));
}

bool USteamLobbySubsystem::SetLobbyJoinable(bool bJoinable)
{
	if (!IsLobbyOwner())
	{
		return false;
	}
	return SteamMatchmaking()->SetLobbyJoinable(CSteamID(CurrentLobbyId), bJoinable);
}

void USteamLobbySubsystem::LeaveLobby(bool bOpenMainMenu)
{
	if (PendingOp == EPendingOp::Creating || PendingOp == EPendingOp::OpeningListen)
	{
		FinishCreate(false, TEXT("Cancelled."));
	}
	else if (PendingOp != EPendingOp::None)
	{
		FinishJoin(false, TEXT("Cancelled."));
	}
	LastError.Reset(); // leaving on purpose is not an error to show

	LeaveSteamLobby();
	if (bOpenMainMenu)
	{
		OpenMainMenu();
	}
}

void USteamLobbySubsystem::LeaveSteamLobby()
{
	if (CurrentLobbyId != 0)
	{
		if (IsSteamAvailable())
		{
			SteamMatchmaking()->LeaveLobby(CSteamID(CurrentLobbyId));
		}
		UE_LOG(LogSteamLobbies, Log, TEXT("Left lobby %llu."), CurrentLobbyId);
		CurrentLobbyId = 0;
	}
	FTSTicker::GetCoreTicker().RemoveTicker(PingTicker);
	PingTicker.Reset();
	StopCountdown();
	AppliedCountdownValue.Reset();
	HostPassword.Reset();
	LastTeamsSignature.Reset();
	FTSTicker::GetCoreTicker().RemoveTicker(SuccessorTicker);
	SuccessorTicker.Reset();
	FTSTicker::GetCoreTicker().RemoveTicker(MigrationTicker);
	MigrationTicker.Reset();
	bMigratedMatch = false;
	bReHosting = false;
	ChatHistory.Reset();
	UpdateRichPresence(); // clears "Join Game"
}

FString USteamLobbySubsystem::GetMainMenuMapPath() const
{
	const TSoftObjectPtr<UWorld>& MainMenu = GetDefault<USteamLobbySettings>()->MainMenuMap;
	return MainMenu.IsNull() ? FString(SteamLobbyMaps::Entry) : MainMenu.GetLongPackageName();
}

void USteamLobbySubsystem::OpenMainMenu()
{
	const FString Map = GetMainMenuMapPath();
	// The engine's empty Entry map has no game mode of its own: give it the menu one.
	const FString Options = Map == SteamLobbyMaps::Entry ? TEXT("game=/Script/SteamLobbies.SteamMenuGameMode") : FString();
	UGameplayStatics::OpenLevel(GetGameInstance(), FName(*Map), true, Options);
}

FString USteamLobbySubsystem::ResolveLobbyMap(const TSoftObjectPtr<UWorld>& Map) const
{
	if (!Map.IsNull())
	{
		return Map.GetLongPackageName();
	}
	const TSoftObjectPtr<UWorld>& DefaultLobbyMap = GetDefault<USteamLobbySettings>()->DefaultLobbyMap;
	return DefaultLobbyMap.IsNull() ? FString(SteamLobbyMaps::Entry) : DefaultLobbyMap.GetLongPackageName();
}

// ---------------------------------------------------------------------------------------------
// Built-in screens
// ---------------------------------------------------------------------------------------------

bool USteamLobbySubsystem::ShouldOpenMenuAtStartup(const UWorld* World) const
{
	const USteamLobbySettings* Settings = GetDefault<USteamLobbySettings>();
	// Without the built-in screens, the menu is your own Main Menu Map: open it if there is one (the
	// empty Entry map would show nothing).
	if (!Settings->bOpenMenuOnStartup || (!Settings->ShowsMainMenuScreen() && Settings->MainMenuMap.IsNull()))
	{
		return false;
	}
	// PIE has no Steam anyway, and servers have no screen.
	if (GIsEditor || IsRunningDedicatedServer() || World->GetNetMode() == NM_DedicatedServer || FParse::Param(FCommandLine::Get(), TEXT("NoSteamMenu")))
	{
		return false;
	}
	if (IsInLobby() || PendingOp != EPendingOp::None)
	{
		return false;
	}
	return UWorld::RemovePIEPrefix(World->GetPackage()->GetName()) != GetMainMenuMapPath();
}

void USteamLobbySubsystem::RemoveScreen()
{
	if (UUserWidget* Screen = CurrentScreen.Get())
	{
		Screen->RemoveFromParent();
	}
	CurrentScreen.Reset();
}

void USteamLobbySubsystem::UpdateScreen(UWorld* World)
{
	RemoveScreen();
	if (USteamChatOverlayWidget* Chat = ChatOverlay.Get())
	{
		Chat->RemoveFromParent();
	}
	ChatOverlay.Reset();
	FTSTicker::GetCoreTicker().RemoveTicker(ScreenTicker);
	ScreenTicker.Reset();

	const USteamLobbySettings* Settings = GetDefault<USteamLobbySettings>();
	// The loading overlay (a migration in progress) and the in-match chat also need the player controller.
	const bool bWantsOverlays = (Settings->ShowsLoadingScreen() && !GetLoadingText().IsEmpty())
		|| (Settings->ShowsInMatchChat() && IsInMatch());

	const FString MapPath = UWorld::RemovePIEPrefix(World->GetPackage()->GetName());
	TSubclassOf<UUserWidget> ScreenClass;
	if (!Settings->bShowBuiltInScreens || PendingOp == EPendingOp::Migrating)
	{
		// No screens (or none while the match moves to a new host).
	}
	else if (IsInLobby())
	{
		// Only on the lobby map: after Start the match map gets no screen.
		if (Settings->ShowsLobbyScreen() && MapPath == GetLobbyData(KeyName(SteamLobbyKeys::Map)))
		{
			ScreenClass = Settings->LobbyWidgetClass.IsNull() ? USteamLobbyWidget::StaticClass() : Settings->LobbyWidgetClass.LoadSynchronous();
		}
	}
	else if (Settings->ShowsMainMenuScreen() && MapPath == GetMainMenuMapPath())
	{
		ScreenClass = Settings->MainMenuWidgetClass.IsNull() ? USteamMainMenuWidget::StaticClass() : Settings->MainMenuWidgetClass.LoadSynchronous();
	}

	if (!ScreenClass && !bScreenInputActive && !bWantsOverlays)
	{
		return;
	}

	// Clients get their player controller from the server a moment after the map loads.
	PendingScreenClass = ScreenClass;
	ScreenWorld = World;
	ScreenWaitStart = FPlatformTime::Seconds();
	ScreenTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &USteamLobbySubsystem::TickShowScreen));
}

bool USteamLobbySubsystem::TickShowScreen(float DeltaTime)
{
	UWorld* World = ScreenWorld.Get();
	APlayerController* PlayerController = World ? GetGameInstance()->GetFirstLocalPlayerController(World) : nullptr;
	if (!PlayerController)
	{
		const bool bKeepWaiting = World && FPlatformTime::Seconds() - ScreenWaitStart < 30.0;
		if (!bKeepWaiting)
		{
			ScreenTicker.Reset();
		}
		return bKeepWaiting;
	}

	if (PendingScreenClass)
	{
		UUserWidget* Screen = CreateWidget<UUserWidget>(PlayerController, PendingScreenClass);
		Screen->SetIsFocusable(true); // UI-only input mode needs a focusable widget
		Screen->AddToViewport(10);
		CurrentScreen = Screen;

		FInputModeUIOnly InputMode;
		InputMode.SetWidgetToFocus(Screen->TakeWidget());
		InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		PlayerController->SetInputMode(InputMode);
		PlayerController->SetShowMouseCursor(true);
		bScreenInputActive = true;
	}
	else if (bScreenInputActive)
	{
		// Leaving the menu/lobby for the match: give the game its input back.
		PlayerController->SetInputMode(FInputModeGameOnly());
		PlayerController->SetShowMouseCursor(false);
		bScreenInputActive = false;
	}

	const USteamLobbySettings* Settings = GetDefault<USteamLobbySettings>();
	if (Settings->ShowsInMatchChat() && IsInMatch())
	{
		ShowChatOverlay(PlayerController);
	}
	UpdateLoadingOverlay();

	PendingScreenClass = nullptr;
	ScreenTicker.Reset();
	return false;
}

void USteamLobbySubsystem::ShowChatOverlay(APlayerController* PlayerController)
{
	if (ChatOverlay.IsValid() || !PlayerController)
	{
		return;
	}
	const TSoftClassPtr<UUserWidget>& CustomClass = GetDefault<USteamLobbySettings>()->ChatOverlayWidgetClass;
	const TSubclassOf<USteamChatOverlayWidget> OverlayClass = CustomClass.IsNull()
		? TSubclassOf<USteamChatOverlayWidget>(USteamChatOverlayWidget::StaticClass())
		: TSubclassOf<USteamChatOverlayWidget>(CustomClass.LoadSynchronous());
	if (!OverlayClass)
	{
		UE_LOG(LogSteamLobbies, Warning, TEXT("Chat Overlay Widget Class must be based on SteamChatOverlayWidget."));
		return;
	}
	USteamChatOverlayWidget* Overlay = CreateWidget<USteamChatOverlayWidget>(PlayerController, OverlayClass);
	Overlay->AddToViewport(20); // under the match menu
	ChatOverlay = Overlay;
}

bool USteamLobbySubsystem::HandleChatKey(bool bEnter, bool bEscape)
{
	USteamChatOverlayWidget* Chat = ChatOverlay.Get();
	if (!Chat)
	{
		// A chat overlay the game added itself (built-in screens off).
		TArray<UUserWidget*> Found;
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(GetGameInstance(), Found, USteamChatOverlayWidget::StaticClass(), true);
		Chat = Found.Num() > 0 ? Cast<USteamChatOverlayWidget>(Found[0]) : nullptr;
	}
	if (!Chat || !IsInMatch())
	{
		return false;
	}
	if (Chat->IsTyping())
	{
		// Enter goes to the text box (it sends); Escape only closes the chat line, not the game's menu.
		if (bEscape)
		{
			Chat->EndTyping(true);
			return true;
		}
		return false;
	}
	if (bEnter && !IsMatchMenuOpen())
	{
		Chat->BeginTyping();
		return true;
	}
	return false;
}

FText USteamLobbySubsystem::GetLoadingText() const
{
	const FString HostName = GetLobbyData(KeyName(SteamLobbyKeys::HostName));
	if (PendingOp == EPendingOp::Migrating)
	{
		if (bReHosting)
		{
			return NSLOCTEXT("SteamLobbies", "LoadingNewHostSelf", "The host left. You're the new host: reopening the match...");
		}
		if (!bMigrationHostConfirmedGone)
		{
			return NSLOCTEXT("SteamLobbies", "LoadingLostHost", "Lost the connection to the host...");
		}
		const FString Successor = GetSuccessorSteamId();
		return Successor.IsEmpty()
			? NSLOCTEXT("SteamLobbies", "LoadingNewHostUnknown", "The host left. Moving the match to a new host...")
			: FText::Format(NSLOCTEXT("SteamLobbies", "LoadingNewHost", "The host left. Moving the match to {0}..."), FText::FromString(GetPersonaName(Successor)));
	}
	if (PendingOp == EPendingOp::Creating || PendingOp == EPendingOp::OpeningListen)
	{
		return NSLOCTEXT("SteamLobbies", "LoadingCreating", "Creating the lobby...");
	}
	switch (JoinStage)
	{
	case ESteamLobbyJoinStage::Entering:
		return NSLOCTEXT("SteamLobbies", "LoadingEntering", "Joining the lobby...");
	case ESteamLobbyJoinStage::WaitingForHost:
		return bJoiningAfterMigration
			? NSLOCTEXT("SteamLobbies", "LoadingWaitingNewHost", "Waiting for the new host...")
			: FText::Format(NSLOCTEXT("SteamLobbies", "LoadingWaiting", "Waiting for {0} to open the lobby..."), FText::FromString(HostName.IsEmpty() ? TEXT("the host") : HostName));
	case ESteamLobbyJoinStage::Connecting:
		return FText::Format(NSLOCTEXT("SteamLobbies", "LoadingConnecting", "Connecting to {0}..."), FText::FromString(HostName.IsEmpty() ? TEXT("the host") : HostName));
	case ESteamLobbyJoinStage::Loading:
		return NSLOCTEXT("SteamLobbies", "LoadingMap", "Loading the map...");
	default:
		return FText::GetEmpty();
	}
}

void USteamLobbySubsystem::UpdateLoadingOverlay()
{
	const USteamLobbySettings* Settings = GetDefault<USteamLobbySettings>();
	const bool bShow = Settings->ShowsLoadingScreen() && !GetLoadingText().IsEmpty();
	UUserWidget* Existing = LoadingOverlay.Get();
	if (!bShow)
	{
		if (Existing)
		{
			Existing->RemoveFromParent();
		}
		LoadingOverlay.Reset();
		return;
	}
	if (Existing && Existing->IsInViewport())
	{
		return; // it reads Get Loading Text itself
	}

	UWorld* World = GetGameInstance()->GetWorld();
	APlayerController* PlayerController = World ? GetGameInstance()->GetFirstLocalPlayerController(World) : nullptr;
	if (!PlayerController)
	{
		return; // after the map load (TickShowScreen calls this again)
	}
	const TSubclassOf<UUserWidget> OverlayClass = Settings->LoadingWidgetClass.IsNull()
		? TSubclassOf<UUserWidget>(USteamLoadingWidget::StaticClass())
		: TSubclassOf<UUserWidget>(Settings->LoadingWidgetClass.LoadSynchronous());
	if (!OverlayClass)
	{
		return;
	}
	UUserWidget* Overlay = CreateWidget<UUserWidget>(PlayerController, OverlayClass);
	Overlay->AddToViewport(200); // over everything
	LoadingOverlay = Overlay;
}

void USteamLobbySubsystem::SetupMovieLoadingScreen(const FString& MapName)
{
	// A blocking map load freezes the game thread: the movie player draws this on its own thread meanwhile.
	if (GIsEditor || !GetDefault<USteamLobbySettings>()->ShowsLoadingScreen() || !IsMoviePlayerEnabled() || !GetMoviePlayer())
	{
		return;
	}
	FText Text = GetLoadingText();
	if (Text.IsEmpty() || JoinStage == ESteamLobbyJoinStage::Loading)
	{
		Text = FText::Format(NSLOCTEXT("SteamLobbies", "LoadingMapName", "Loading {0}..."), FText::FromString(FPackageName::GetShortName(MapName)));
	}

	FLoadingScreenAttributes LoadingScreen;
	LoadingScreen.bAutoCompleteWhenLoadingCompletes = true;
	LoadingScreen.bMoviesAreSkippable = false;
	LoadingScreen.MinimumLoadingScreenDisplayTime = -1.f;

	// Your Loading Widget Class, when set, is the map-load screen too. The game thread is blocked while the
	// map loads: the widget is drawn, but Blueprint tick, timers and UMG animations don't run until it's done.
	const TSoftClassPtr<UUserWidget>& CustomClass = GetDefault<USteamLobbySettings>()->LoadingWidgetClass;
	MapLoadWidget = nullptr;
	if (UClass* WidgetClass = CustomClass.IsNull() ? nullptr : CustomClass.LoadSynchronous())
	{
		// With a player controller (the map being left) the widget gets On Initialized; the very first load has none.
		if (APlayerController* PlayerController = GetGameInstance()->GetFirstLocalPlayerController())
		{
			MapLoadWidget = CreateWidget<UUserWidget>(PlayerController, WidgetClass);
		}
		else
		{
			MapLoadWidget = CreateWidget<UUserWidget>(GetGameInstance(), WidgetClass);
		}
	}
	if (MapLoadWidget)
	{
		if (USteamLoadingWidget* SteamLoading = Cast<USteamLoadingWidget>(MapLoadWidget))
		{
			SteamLoading->SetLoadingText(Text);
		}
		TSharedRef<SWidget> SlateWidget = MapLoadWidget->TakeWidget();
		SlateWidget->SetCanTick(false); // drawn from the loading thread: no UObject tick there
		LoadingScreen.WidgetLoadingScreen = SlateWidget;
		GetMoviePlayer()->SetupLoadingScreen(LoadingScreen);
		UE_LOG(LogSteamLobbies, Verbose, TEXT("Map-load screen: %s (\"%s\")."), *MapLoadWidget->GetClass()->GetName(), *Text.ToString());
		return;
	}

	LoadingScreen.WidgetLoadingScreen =
		SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
		.BorderBackgroundColor(FLinearColor(0.006f, 0.007f, 0.009f, 1.f))
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 0.f, 0.f, 18.f)
			[
				SNew(SThrobber)
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
			[
				SNew(STextBlock)
				.Text(Text)
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 22))
				.ColorAndOpacity(FLinearColor(0.92f, 0.93f, 0.95f, 1.f))
			]
		];
	GetMoviePlayer()->SetupLoadingScreen(LoadingScreen);
}

bool USteamLobbySubsystem::ShowInviteOverlay()
{
	if (!IsInLobby() || !IsSteamAvailable())
	{
		return false;
	}
	SteamFriends()->ActivateGameOverlayInviteDialog(CSteamID(CurrentLobbyId));
	return true;
}

bool USteamLobbySubsystem::ShowPlayerProfile(const FString& SteamId)
{
	if (SteamId.IsEmpty() || !IsSteamAvailable())
	{
		return false;
	}
	SteamFriends()->ActivateGameOverlayToUser("steamid", CSteamID(StringToId(SteamId)));
	return true;
}

bool USteamLobbySubsystem::ShowAddFriend(const FString& SteamId)
{
	if (SteamId.IsEmpty() || SteamId == GetLocalSteamId() || !IsSteamAvailable())
	{
		return false;
	}
	SteamFriends()->ActivateGameOverlayToUser("friendadd", CSteamID(StringToId(SteamId)));
	return true;
}

bool USteamLobbySubsystem::IsFriend(const FString& SteamId) const
{
	return !SteamId.IsEmpty() && IsSteamAvailable()
		&& SteamFriends()->GetFriendRelationship(CSteamID(StringToId(SteamId))) == k_EFriendRelationshipFriend;
}

bool USteamLobbySubsystem::CanRejoin() const
{
	return !RejoinLobbyId.IsEmpty() && !IsInLobby() && FPlatformTime::Seconds() - RejoinTime < 600.0;
}

void USteamLobbySubsystem::RejoinLastMatch()
{
	Rejoin(nullptr);
}

void USteamLobbySubsystem::Rejoin(FLobbyIdCallback OnComplete)
{
	if (!CanRejoin())
	{
		if (OnComplete)
		{
			OnComplete(false, FString(), TEXT("There is no match to rejoin."));
		}
		return;
	}
	const FString LobbyId = RejoinLobbyId;
	TWeakObjectPtr<USteamLobbySubsystem> WeakThis = this;
	JoinLobby(LobbyId, [WeakThis, OnComplete](bool bSuccess, const FString& JoinedLobbyId, const FString& Error)
	{
		if (bSuccess && WeakThis.IsValid())
		{
			WeakThis->ForgetRejoin();
		}
		if (OnComplete)
		{
			OnComplete(bSuccess, JoinedLobbyId, Error);
		}
		else if (!bSuccess && WeakThis.IsValid())
		{
			WeakThis->OnLobbyError.Broadcast(Error);
		}
	}, RejoinPassword);
}

void USteamLobbySubsystem::ForgetRejoin()
{
	RejoinLobbyId.Reset();
	RejoinLobbyName.Reset();
	RejoinPassword.Reset();
}

void USteamLobbySubsystem::RememberForRejoin()
{
	RejoinLobbyId = GetCurrentLobbyId();
	RejoinLobbyName = GetCurrentLobbyName();
	RejoinPassword = LobbyPassword;
	RejoinTime = FPlatformTime::Seconds();
}

bool USteamLobbySubsystem::CopyLobbyIdToClipboard()
{
	const FString LobbyId = GetCurrentLobbyId();
	if (LobbyId.IsEmpty())
	{
		return false;
	}
	FPlatformApplicationMisc::ClipboardCopy(*LobbyId);
	return true;
}

// ---------------------------------------------------------------------------------------------
// Steam users
// ---------------------------------------------------------------------------------------------

FString USteamLobbySubsystem::GetLocalSteamId() const
{
	return IsSteamAvailable() ? IdToString(SteamUser()->GetSteamID().ConvertToUint64()) : FString();
}

FString USteamLobbySubsystem::GetPersonaName(const FString& SteamId) const
{
	if (!IsSteamAvailable())
	{
		return FString();
	}
	const CSteamID User(StringToId(SteamId));
	if (User == SteamUser()->GetSteamID())
	{
		return UTF8_TO_TCHAR(SteamFriends()->GetPersonaName());
	}
	return UTF8_TO_TCHAR(SteamFriends()->GetFriendPersonaName(User));
}

UTexture2D* USteamLobbySubsystem::GetAvatar(const FString& SteamId)
{
	if (const TObjectPtr<UTexture2D>* Cached = AvatarCache.Find(SteamId))
	{
		return *Cached;
	}
	if (!IsSteamAvailable())
	{
		return nullptr;
	}

	const CSteamID User(StringToId(SteamId));
	const int32 Image = SteamFriends()->GetLargeFriendAvatar(User);
	if (Image == -1)
	{
		return nullptr; // Downloading: AvatarImageLoaded_t follows.
	}
	if (Image == 0)
	{
		// Unknown user (not a friend, never seen). Fetch their profile: PersonaStateChange_t follows.
		SteamFriends()->RequestUserInformation(User, false);
		return nullptr;
	}

	uint32 Width = 0, Height = 0;
	if (!SteamUtils()->GetImageSize(Image, &Width, &Height) || Width == 0 || Height == 0)
	{
		return nullptr;
	}
	TArray<uint8> Pixels;
	Pixels.SetNumUninitialized(Width * Height * 4);
	if (!SteamUtils()->GetImageRGBA(Image, Pixels.GetData(), Pixels.Num()))
	{
		return nullptr;
	}

	UTexture2D* Texture = UTexture2D::CreateTransient(Width, Height, PF_R8G8B8A8);
	if (!Texture)
	{
		return nullptr;
	}
	void* MipData = Texture->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE);
	FMemory::Memcpy(MipData, Pixels.GetData(), Pixels.Num());
	Texture->GetPlatformData()->Mips[0].BulkData.Unlock();
	Texture->UpdateResource();

	AvatarCache.Add(SteamId, Texture);
	return Texture;
}

FString USteamLobbySubsystem::GetSteamIdOfPlayer(const APlayerState* PlayerState)
{
	if (!PlayerState)
	{
		return FString();
	}
	const FUniqueNetIdRepl& UniqueId = PlayerState->GetUniqueId();
	if (!UniqueId.IsValid() || UniqueId.GetType() != FName(TEXT("STEAM")))
	{
		return FString();
	}
	return UniqueId.ToString();
}

// ---------------------------------------------------------------------------------------------
// Rich presence ("Join Game" in the Steam friends list)
// ---------------------------------------------------------------------------------------------

void USteamLobbySubsystem::UpdateRichPresence()
{
	if (!IsSteamAvailable())
	{
		return;
	}
	ISteamFriends* Friends = SteamFriends();
	if (!IsInLobby())
	{
		Friends->ClearRichPresence();
		return;
	}

	// "connect" is what Steam passes back when a friend clicks Join Game: the running game gets
	// GameRichPresenceJoinRequested_t, a game launched by it gets the string on its command line.
	if (GetLobbyData(KeyName(SteamLobbyKeys::State)) == TEXT("match"))
	{
		// Join Game stays during the match only when the host lets players join in progress.
		if (IsJoinInProgressAllowed())
		{
			Friends->SetRichPresence("connect", TCHAR_TO_UTF8(*FString::Printf(TEXT("+connect_lobby %s"), *GetCurrentLobbyId())));
		}
		else
		{
			Friends->SetRichPresence("connect", nullptr);
		}
		Friends->SetRichPresence("status", "In a match");
	}
	else
	{
		Friends->SetRichPresence("connect", TCHAR_TO_UTF8(*FString::Printf(TEXT("+connect_lobby %s"), *GetCurrentLobbyId())));
		Friends->SetRichPresence("status", "In a lobby");
	}
}

void USteamLobbySubsystem::HandleRichPresenceJoinRequested(const FString& ConnectString)
{
	TArray<FString> Tokens;
	ConnectString.ParseIntoArrayWS(Tokens);
	const int32 Index = Tokens.IndexOfByPredicate([](const FString& Token) { return Token.Equals(TEXT("+connect_lobby"), ESearchCase::IgnoreCase); });
	const uint64 LobbyId = Index != INDEX_NONE && Tokens.IsValidIndex(Index + 1) ? StringToId(Tokens[Index + 1]) : 0;
	if (LobbyId == 0)
	{
		UE_LOG(LogSteamLobbies, Warning, TEXT("Join Game from Steam with an unknown connect string: '%s'."), *ConnectString);
		return;
	}
	UE_LOG(LogSteamLobbies, Log, TEXT("Join Game from the Steam friends list: lobby %llu."), LobbyId);
	HandleJoinRequested(LobbyId);
}

// ---------------------------------------------------------------------------------------------
// Ping
// ---------------------------------------------------------------------------------------------

bool USteamLobbySubsystem::TickPublishPingLocation(float DeltaTime)
{
	ISteamNetworkingUtils* NetworkingUtils = IsSteamAvailable() ? SteamNetworkingUtils() : nullptr;
	if (!NetworkingUtils || !IsInLobby())
	{
		PingTicker.Reset();
		return false;
	}

	SteamNetworkPingLocation_t Location;
	if (NetworkingUtils->GetLocalPingLocation(Location) < 0.f)
	{
		return true; // relays not measured yet, try again in a second
	}
	char Buffer[k_cchMaxSteamNetworkingPingLocationString];
	NetworkingUtils->ConvertPingLocationToString(Location, Buffer, sizeof(Buffer));
	// Everyone: member data, for picking the host successor. The host: also on the lobby, for the lobby list's ping.
	SteamMatchmaking()->SetLobbyMemberData(CSteamID(CurrentLobbyId), SteamLobbyKeys::Ping, Buffer);
	if (IsLobbyOwner())
	{
		SteamMatchmaking()->SetLobbyData(CSteamID(CurrentLobbyId), SteamLobbyKeys::Ping, Buffer);
	}
	UE_LOG(LogSteamLobbies, Log, TEXT("Published our ping location%s."), IsLobbyOwner() ? TEXT(" (host: also for the lobby list)") : TEXT(""));

	FTSTicker::GetCoreTicker().RemoveTicker(PingTicker);
	PingTicker.Reset();
	return false;
}

// ---------------------------------------------------------------------------------------------
// Chat
// ---------------------------------------------------------------------------------------------

void USteamLobbySubsystem::SetPlayerMuted(const FString& SteamId, bool bMuted)
{
	if (SteamId.IsEmpty() || SteamId == GetLocalSteamId())
	{
		return;
	}
	if (bMuted)
	{
		MutedPlayers.Add(SteamId);
	}
	else
	{
		MutedPlayers.Remove(SteamId);
	}
	UE_LOG(LogSteamLobbies, Log, TEXT("%s %s."), *GetPersonaName(SteamId), bMuted ? TEXT("muted") : TEXT("unmuted"));
}

bool USteamLobbySubsystem::SendChatMessage(const FString& Message)
{
	const FString Text = Message.TrimStartAndEnd().Left(512);
	if (Text.IsEmpty() || !IsInLobby() || !IsSteamAvailable())
	{
		return false;
	}
	const FTCHARToUTF8 Utf8(*Text);
	return SteamMatchmaking()->SendLobbyChatMsg(CSteamID(CurrentLobbyId), Utf8.Get(), Utf8.Length() + 1);
}

void USteamLobbySubsystem::HandleLobbyChatMessage(uint64 LobbyId, uint64 Sender, int32 ChatId)
{
	if (LobbyId != CurrentLobbyId || !IsSteamAvailable())
	{
		return;
	}

	ANSICHAR Buffer[4096];
	CSteamID User;
	EChatEntryType EntryType = k_EChatEntryTypeInvalid;
	const int32 Length = SteamMatchmaking()->GetLobbyChatEntry(CSteamID(LobbyId), ChatId, &User, Buffer, sizeof(Buffer) - 1, &EntryType);
	if (EntryType != k_EChatEntryTypeChatMsg || Length <= 0)
	{
		return;
	}
	Buffer[FMath::Min(Length, (int32)sizeof(Buffer) - 1)] = 0;

	FSteamLobbyChatMessage Line;
	Line.SenderSteamId = IdToString(User.ConvertToUint64());
	if (IsPlayerMuted(Line.SenderSteamId))
	{
		return;
	}
	Line.SenderName = GetPersonaName(Line.SenderSteamId);
	Line.Message = UTF8_TO_TCHAR(Buffer);

	// Other players' messages go through Steam's filter, with this player's own Steam settings.
	if (bChatFilterReady && User != SteamUser()->GetSteamID())
	{
		ANSICHAR Filtered[4096];
		if (SteamUtils()->FilterText(k_ETextFilteringContextChat, User, Buffer, Filtered, sizeof(Filtered)) >= 0)
		{
			Line.Message = UTF8_TO_TCHAR(Filtered);
		}
	}
	AddChatMessage(Line);
}

void USteamLobbySubsystem::AddChatMessage(const FSteamLobbyChatMessage& Message)
{
	ChatHistory.Add(Message);
	if (ChatHistory.Num() > 200)
	{
		ChatHistory.RemoveAt(0, ChatHistory.Num() - 200);
	}
	OnChatMessage.Broadcast(Message);
}

// ---------------------------------------------------------------------------------------------
// Kick
// ---------------------------------------------------------------------------------------------

bool USteamLobbySubsystem::KickPlayer(const FString& SteamId)
{
	if (!IsLobbyOwner() || SteamId.IsEmpty() || SteamId == GetLocalSteamId())
	{
		return false;
	}

	// The kicked list lives on the lobby: their game leaves when it sees it, joins check it,
	// and SteamLobbyGameMode refuses their connection.
	TArray<FString> Kicked;
	GetLobbyData(KeyName(SteamLobbyKeys::Kicked)).ParseIntoArray(Kicked, TEXT(","));
	Kicked.AddUnique(SteamId);
	SetLobbyData(KeyName(SteamLobbyKeys::Kicked), FString::Join(Kicked, TEXT(",")));

	FSteamLobbyChatMessage Line;
	Line.bIsSystem = true;
	Line.Message = FString::Printf(TEXT("%s was kicked."), *GetPersonaName(SteamId));
	AddChatMessage(Line);

	// Give their game a moment to see the lobby data and leave on its own (with the right message),
	// then drop the connection in case it didn't.
	TWeakObjectPtr<UWorld> WeakWorld = GetGameInstance()->GetWorld();
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakWorld, SteamId](float)
	{
		UWorld* World = WeakWorld.Get();
		AGameModeBase* GameMode = World ? World->GetAuthGameMode() : nullptr;
		if (!GameMode || !GameMode->GameSession)
		{
			return false;
		}
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			APlayerController* PlayerController = It->Get();
			if (PlayerController && !PlayerController->IsLocalController() && GetSteamIdOfPlayer(PlayerController->PlayerState) == SteamId)
			{
				GameMode->GameSession->KickPlayer(PlayerController, NSLOCTEXT("SteamLobbies", "Kicked", "You were kicked by the host."));
			}
		}
		return false;
	}), 1.5f);
	return true;
}

bool USteamLobbySubsystem::IsLocalPlayerKicked() const
{
	if (!IsInLobby())
	{
		return false;
	}
	TArray<FString> Kicked;
	GetLobbyData(KeyName(SteamLobbyKeys::Kicked)).ParseIntoArray(Kicked, TEXT(","));
	return Kicked.Contains(GetLocalSteamId());
}

bool USteamLobbySubsystem::CheckKicked()
{
	if (IsLobbyOwner() || !IsLocalPlayerKicked() || PendingOp != EPendingOp::None)
	{
		return false;
	}
	UE_LOG(LogSteamLobbies, Log, TEXT("Kicked from lobby %llu by the host."), CurrentLobbyId);
	LeaveSteamLobby();
	LastError = TEXT("You were kicked from the lobby by the host.");
	OnLobbyError.Broadcast(LastError);
	OpenMenuAfterLosingLobby(true); // still connected to the host: leave its map ourselves
	return true;
}

void USteamLobbySubsystem::OpenMenuAfterLosingLobby(bool bMustLeaveMap)
{
	const USteamLobbySettings* Settings = GetDefault<USteamLobbySettings>();
	if (Settings->ShowsMainMenuScreen() || !Settings->MainMenuMap.IsNull())
	{
		OpenMainMenu(); // replaces the engine's return to the Game Default Map
		return;
	}
	if (!bMustLeaveMap)
	{
		return; // no menu of ours to show: the engine's own handling stands
	}
	// No built-in screens and no Main Menu Map: same place the engine sends a lost connection to.
	const FString DefaultMap = UGameMapsSettings::GetGameDefaultMap();
	if (DefaultMap.IsEmpty())
	{
		OpenMainMenu();
		return;
	}
	UGameplayStatics::OpenLevel(GetGameInstance(), FName(*DefaultMap), true);
}

// ---------------------------------------------------------------------------------------------
// Lobby settings
// ---------------------------------------------------------------------------------------------

bool USteamLobbySubsystem::SetMatchMap(TSoftObjectPtr<UWorld> Map)
{
	return SetLobbyData(KeyName(SteamLobbyKeys::MatchMap), Map.IsNull() ? FString() : Map.ToSoftObjectPath().ToString());
}

TSoftObjectPtr<UWorld> USteamLobbySubsystem::GetMatchMap() const
{
	const FString LobbyChoice = GetLobbyData(KeyName(SteamLobbyKeys::MatchMap));
	if (!LobbyChoice.IsEmpty())
	{
		return TSoftObjectPtr<UWorld>(FSoftObjectPath(LobbyChoice));
	}
	const TSoftObjectPtr<UWorld>& ProjectMatchMap = GetDefault<USteamLobbySettings>()->MatchMap;
	if (!ProjectMatchMap.IsNull())
	{
		return ProjectMatchMap;
	}
	const FString DefaultMap = UGameMapsSettings::GetGameDefaultMap();
	return DefaultMap.IsEmpty() ? TSoftObjectPtr<UWorld>() : TSoftObjectPtr<UWorld>(FSoftObjectPath(DefaultMap));
}

bool USteamLobbySubsystem::SetMatchMode(const FString& Mode)
{
	return SetLobbyData(KeyName(SteamLobbyKeys::MatchMode), Mode);
}

FString USteamLobbySubsystem::GetMatchMode() const
{
	return GetLobbyData(KeyName(SteamLobbyKeys::MatchMode));
}

bool USteamLobbySubsystem::SetMaxMembers(int32 MaxMembers)
{
	if (!IsLobbyOwner())
	{
		return false;
	}
	const CSteamID Lobby(CurrentLobbyId);
	const int32 Clamped = FMath::Clamp(MaxMembers, FMath::Max(1, SteamMatchmaking()->GetNumLobbyMembers(Lobby)), 250);
	if (!SteamMatchmaking()->SetLobbyMemberLimit(Lobby, Clamped))
	{
		return false;
	}
	// Also stored as data, so everyone surely gets On Lobby Data Changed for it.
	SetLobbyData(KeyName(SteamLobbyKeys::MaxMembers), FString::FromInt(Clamped));
	return true;
}

bool USteamLobbySubsystem::SetLobbyPassword(const FString& Password)
{
	if (!SetLobbyData(KeyName(SteamLobbyKeys::Locked), Password.IsEmpty() ? FString() : FString(TEXT("1"))))
	{
		return false;
	}
	HostPassword = Password;
	return true;
}

bool USteamLobbySubsystem::IsLobbyPasswordProtected() const
{
	return GetLobbyData(KeyName(SteamLobbyKeys::Locked)) == TEXT("1");
}

bool USteamLobbySubsystem::SetAllowJoinInProgress(bool bAllow)
{
	if (!SetLobbyData(KeyName(SteamLobbyKeys::JoinInProgress), bAllow ? FString(TEXT("1")) : FString()))
	{
		return false;
	}
	if (IsInMatch())
	{
		SetLobbyData(KeyName(SteamLobbyKeys::Open), bAllow ? FString(TEXT("1")) : FString(TEXT("0"))); // list the running match or not
	}
	UpdateRichPresence();
	return true;
}

bool USteamLobbySubsystem::IsJoinInProgressAllowed() const
{
	return GetLobbyData(KeyName(SteamLobbyKeys::JoinInProgress)) == TEXT("1");
}

FString USteamLobbySubsystem::MakePasswordProof(const FString& Password, uint64 LobbyId, const FString& SteamId)
{
	const FTCHARToUTF8 Utf8(*FString::Printf(TEXT("slk:%s:%llu:%s"), *Password, LobbyId, *SteamId));
	FSHAHash Hash;
	FSHA1::HashBuffer(Utf8.Get(), Utf8.Length(), Hash.Hash);
	return Hash.ToString();
}

void USteamLobbySubsystem::HandleGameModePreLogin(AGameModeBase* GameMode, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
	// Any map the host runs (lobby or match, whatever its game mode), so kicks and passwords hold during the match too.
	if (!ErrorMessage.IsEmpty() || !GameMode || !IsOurWorld(GameMode->GetWorld()) || !IsLobbyOwner() || !UniqueId.IsValid())
	{
		return;
	}
	const FString SteamId = UniqueId.ToString();

	TArray<FString> Kicked;
	GetLobbyData(KeyName(SteamLobbyKeys::Kicked)).ParseIntoArray(Kicked, TEXT(","));
	TArray<FString> Roster;
	GetLobbyData(KeyName(SteamLobbyKeys::Roster)).ParseIntoArray(Roster, TEXT(","));
	if (Kicked.Contains(SteamId))
	{
		ErrorMessage = SteamLobbyErrors::Kicked;
	}
	else if (IsInMatch() && !IsJoinInProgressAllowed() && !Roster.Contains(SteamId))
	{
		ErrorMessage = TEXT("The match has already started.");
	}
	else if (!HostPassword.IsEmpty() && GetMemberData(SteamId, KeyName(SteamLobbyKeys::PasswordProof)) != MakePasswordProof(HostPassword, CurrentLobbyId, SteamId))
	{
		ErrorMessage = SteamLobbyErrors::WrongPassword;
	}
	UE_CLOG(!ErrorMessage.IsEmpty(), LogSteamLobbies, Log, TEXT("Refused %s: %s"), *GetPersonaName(SteamId), *ErrorMessage);
}

// ---------------------------------------------------------------------------------------------
// Teams
// ---------------------------------------------------------------------------------------------

int32 USteamLobbySubsystem::GetTeamCount() const
{
	return FMath::Max(FCString::Atoi(*GetLobbyData(KeyName(SteamLobbyKeys::TeamCount))), 0);
}

int32 USteamLobbySubsystem::GetMaxPlayersPerTeam() const
{
	return FMath::Max(FCString::Atoi(*GetLobbyData(KeyName(SteamLobbyKeys::TeamMax))), 0);
}

ESteamLobbyTeamAssignment USteamLobbySubsystem::GetTeamAssignment() const
{
	const int32 Mode = FCString::Atoi(*GetLobbyData(KeyName(SteamLobbyKeys::TeamMode)));
	return Mode >= 0 && Mode <= (int32)ESteamLobbyTeamAssignment::AutoBalance ? (ESteamLobbyTeamAssignment)Mode : ESteamLobbyTeamAssignment::FreeChoice;
}

FString USteamLobbySubsystem::GetTeamName(int32 Team) const
{
	if (Team < 0)
	{
		return FString();
	}
	const TArray<FString>& Names = GetDefault<USteamLobbySettings>()->TeamNames;
	return Names.IsValidIndex(Team) && !Names[Team].IsEmpty() ? Names[Team] : FString::Printf(TEXT("Team %d"), Team + 1);
}

int32 USteamLobbySubsystem::GetTeam(const FString& SteamId) const
{
	if (SteamId.IsEmpty() || !AreTeamsEnabled())
	{
		return -1;
	}
	const FString Value = GetLobbyData(KeyName(SteamLobbyKeys::TeamPrefix) + SteamId);
	const int32 Team = Value.IsEmpty() ? -1 : FCString::Atoi(*Value);
	return Team >= 0 && Team < GetTeamCount() ? Team : -1;
}

int32 USteamLobbySubsystem::GetRequestedTeam(const FString& SteamId) const
{
	const FString Value = AreTeamsEnabled() ? GetMemberData(SteamId, KeyName(SteamLobbyKeys::TeamRequest)) : FString();
	const int32 Team = Value.IsEmpty() ? -1 : FCString::Atoi(*Value);
	return Team >= 0 && Team < GetTeamCount() ? Team : -1;
}

TArray<FSteamLobbyMember> USteamLobbySubsystem::GetTeamMembers(int32 Team) const
{
	return GetLobbyMembers().FilterByPredicate([Team](const FSteamLobbyMember& Member) { return Member.Team == Team; });
}

int32 USteamLobbySubsystem::CountTeam(int32 Team, const FString& ExcludeSteamId) const
{
	int32 Count = 0;
	for (const FSteamLobbyMember& Member : GetLobbyMembers())
	{
		Count += Member.Team == Team && Member.SteamId != ExcludeSteamId ? 1 : 0;
	}
	return Count;
}

bool USteamLobbySubsystem::TeamHasRoom(int32 Team, const FString& ForSteamId) const
{
	const int32 Max = GetMaxPlayersPerTeam();
	return Team >= 0 && Team < GetTeamCount() && (Max <= 0 || CountTeam(Team, ForSteamId) < Max);
}

int32 USteamLobbySubsystem::PickTeamWithRoom(const FString& ForSteamId) const
{
	int32 Best = -1;
	int32 BestCount = TNumericLimits<int32>::Max();
	for (int32 Team = 0; Team < GetTeamCount(); ++Team)
	{
		const int32 Count = CountTeam(Team, ForSteamId);
		if (TeamHasRoom(Team, ForSteamId) && Count < BestCount)
		{
			Best = Team;
			BestCount = Count;
		}
	}
	return Best;
}

void USteamLobbySubsystem::WriteTeam(const FString& SteamId, int32 Team)
{
	if (GetTeam(SteamId) == Team)
	{
		return;
	}
	SetLobbyData(KeyName(SteamLobbyKeys::TeamPrefix) + SteamId, Team >= 0 ? FString::FromInt(Team) : FString());
	UE_LOG(LogSteamLobbies, Log, TEXT("%s is on %s."), *GetPersonaName(SteamId), Team >= 0 ? *GetTeamName(Team) : TEXT("no team (all teams full)"));
	CheckTeamsChanged();
}

bool USteamLobbySubsystem::RequestTeam(int32 Team)
{
	if (!AreTeamsEnabled() || Team < 0 || Team >= GetTeamCount())
	{
		return false;
	}
	if (IsLobbyOwner())
	{
		return SetPlayerTeam(GetLocalSteamId(), Team); // the host decides for itself
	}
	if (GetTeamAssignment() == ESteamLobbyTeamAssignment::AutoBalance)
	{
		return false;
	}
	// The host sees the request (member data) and applies it: at once with Free Choice, when it accepts otherwise.
	return SetMemberData(KeyName(SteamLobbyKeys::TeamRequest), FString::FromInt(Team));
}

bool USteamLobbySubsystem::SetPlayerTeam(const FString& SteamId, int32 Team)
{
	if (!IsLobbyOwner() || !IsLobbyMember(SteamId) || !TeamHasRoom(Team, SteamId))
	{
		return false;
	}
	WriteTeam(SteamId, Team);
	return true;
}

bool USteamLobbySubsystem::AutoBalanceTeams()
{
	const int32 TeamCount = GetTeamCount();
	if (!IsLobbyOwner() || TeamCount <= 0)
	{
		return false;
	}
	ProcessTeams(); // everyone on a team first
	// Move the newest member of the biggest team to the smallest, until sizes are at most 1 apart.
	for (int32 Guard = 0; Guard < 256; ++Guard)
	{
		TArray<FSteamLobbyMember> Members = GetLobbyMembers();
		TArray<int32> Counts;
		Counts.SetNumZeroed(TeamCount);
		for (const FSteamLobbyMember& Member : Members)
		{
			if (Member.Team >= 0)
			{
				++Counts[Member.Team];
			}
		}
		int32 Biggest = 0, Smallest = 0;
		for (int32 Team = 1; Team < TeamCount; ++Team)
		{
			Biggest = Counts[Team] > Counts[Biggest] ? Team : Biggest;
			Smallest = Counts[Team] < Counts[Smallest] ? Team : Smallest;
		}
		if (Counts[Biggest] - Counts[Smallest] <= 1)
		{
			break;
		}
		for (int32 Index = Members.Num() - 1; Index >= 0; --Index)
		{
			if (Members[Index].Team == Biggest)
			{
				WriteTeam(Members[Index].SteamId, Smallest);
				break;
			}
		}
	}
	return true;
}

bool USteamLobbySubsystem::AreTeamsBalanced() const
{
	const int32 TeamCount = GetTeamCount();
	if (TeamCount <= 0)
	{
		return true;
	}
	TArray<int32> Counts;
	Counts.SetNumZeroed(TeamCount);
	for (const FSteamLobbyMember& Member : GetLobbyMembers())
	{
		if (Member.Team < 0)
		{
			return false;
		}
		++Counts[Member.Team];
	}
	int32 Min = TNumericLimits<int32>::Max(), Max = 0;
	for (const int32 Count : Counts)
	{
		Min = FMath::Min(Min, Count);
		Max = FMath::Max(Max, Count);
	}
	return Max - Min <= 1;
}

void USteamLobbySubsystem::ProcessTeams()
{
	if (!IsLobbyOwner() || !AreTeamsEnabled())
	{
		return;
	}
	const bool bFreeChoice = GetTeamAssignment() == ESteamLobbyTeamAssignment::FreeChoice;
	for (const FSteamLobbyMember& Member : GetLobbyMembers())
	{
		// Nobody stays without a team; a rejoiner whose team filled up meanwhile goes to the smallest.
		if (Member.Team < 0 || !TeamHasRoom(Member.Team, Member.SteamId))
		{
			WriteTeam(Member.SteamId, PickTeamWithRoom(Member.SteamId));
			continue;
		}
		const int32 Requested = GetRequestedTeam(Member.SteamId);
		if (bFreeChoice && Requested >= 0 && Requested != Member.Team && TeamHasRoom(Requested, Member.SteamId))
		{
			WriteTeam(Member.SteamId, Requested);
		}
	}
	CheckTeamsChanged();
}

void USteamLobbySubsystem::CheckTeamsChanged()
{
	FString Signature;
	if (AreTeamsEnabled())
	{
		for (const FSteamLobbyMember& Member : GetLobbyMembers())
		{
			Signature += FString::Printf(TEXT("%s:%d:%d,"), *Member.SteamId, Member.Team, GetRequestedTeam(Member.SteamId));
		}
	}
	if (Signature != LastTeamsSignature)
	{
		LastTeamsSignature = Signature;
		OnTeamsChanged.Broadcast();
	}
}

// ---------------------------------------------------------------------------------------------
// Start countdown
// ---------------------------------------------------------------------------------------------

bool USteamLobbySubsystem::StartMatchCountdown(float Seconds, bool bRequireAllReady)
{
	if (!CanStartMatch(bRequireAllReady))
	{
		return false;
	}
	if (Seconds <= 0.f)
	{
		return StartMatch(TSoftObjectPtr<UWorld>(), bRequireAllReady, true);
	}

	bCountdownRequireAllReady = bRequireAllReady;
	const UWorld* World = GetGameInstance()->GetWorld();
	CountdownPlayerCount = World && World->GetGameState() ? World->GetGameState()->PlayerArray.Num() : 0;
	CountdownMemberCount = GetLobbyMembers().Num();

	// Everyone (host included) runs the countdown from the lobby value; the host also starts the match at 0.
	const FString Value = FString::Printf(TEXT("go:%d:%.1f"), ++CountdownSequence, Seconds);
	SetLobbyData(KeyName(SteamLobbyKeys::Countdown), Value);
	ApplyCountdown(Value);
	UE_LOG(LogSteamLobbies, Log, TEXT("Match countdown started (%.1f s)."), Seconds);
	return true;
}

bool USteamLobbySubsystem::CancelMatchCountdown()
{
	if (!IsLobbyOwner() || !IsCountdownActive())
	{
		return false;
	}
	CancelCountdownBecause(TEXT("Cancelled by the host."));
	return true;
}

void USteamLobbySubsystem::CancelCountdownBecause(const FString& Reason)
{
	const FString Value = FString::Printf(TEXT("stop:%d:%s"), ++CountdownSequence, *Reason);
	SetLobbyData(KeyName(SteamLobbyKeys::Countdown), Value);
	ApplyCountdown(Value);
}

float USteamLobbySubsystem::GetCountdownSecondsLeft() const
{
	return IsCountdownActive() ? FMath::Max(0.f, (float)(CountdownEndTime - FPlatformTime::Seconds())) : 0.f;
}

void USteamLobbySubsystem::ApplyCountdown(const FString& Value)
{
	if (Value == AppliedCountdownValue)
	{
		return;
	}
	AppliedCountdownValue = Value;

	TArray<FString> Parts;
	Value.ParseIntoArray(Parts, TEXT(":"), false);
	if (Parts.Num() >= 3 && Parts[0] == TEXT("go"))
	{
		CountdownEndTime = FPlatformTime::Seconds() + FCString::Atof(*Parts[2]);
		LastCountdownTick = -1;
		if (!CountdownTicker.IsValid())
		{
			CountdownTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &USteamLobbySubsystem::TickCountdown), 0.1f);
		}
		TickCountdown(0.f);
	}
	else if (Parts.Num() >= 3 && Parts[0] == TEXT("stop"))
	{
		const bool bWasActive = IsCountdownActive();
		StopCountdown();
		if (bWasActive)
		{
			// The reason may contain ':' itself.
			const FString Reason = Value.RightChop(Parts[0].Len() + Parts[1].Len() + 2);
			UE_LOG(LogSteamLobbies, Log, TEXT("Match countdown cancelled: %s"), *Reason);
			OnCountdownCancelled.Broadcast(Reason);
		}
	}
	else
	{
		StopCountdown(); // cleared: the match started (or the lobby reset)
	}
}

void USteamLobbySubsystem::StopCountdown()
{
	FTSTicker::GetCoreTicker().RemoveTicker(CountdownTicker);
	CountdownTicker.Reset();
}

FString USteamLobbySubsystem::GetCountdownCancelReason() const
{
	const UWorld* World = GetGameInstance()->GetWorld();
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	if (!GameState || GameState->PlayerArray.Num() != CountdownPlayerCount || GetLobbyMembers().Num() != CountdownMemberCount)
	{
		return TEXT("A player joined or left.");
	}
	if (GetLobbyData(KeyName(SteamLobbyKeys::TeamBalanced)) == TEXT("1") && !AreTeamsBalanced())
	{
		return TEXT("The teams aren't balanced.");
	}
	if (bCountdownRequireAllReady)
	{
		for (const APlayerState* PlayerState : GameState->PlayerArray)
		{
			const ASteamLobbyPlayerState* LobbyPlayerState = Cast<ASteamLobbyPlayerState>(PlayerState);
			if (LobbyPlayerState && !LobbyPlayerState->IsReady())
			{
				return FString::Printf(TEXT("%s is not ready."), *LobbyPlayerState->GetPlayerName());
			}
		}
	}
	return FString();
}

bool USteamLobbySubsystem::TickCountdown(float DeltaTime)
{
	if (!IsInLobby())
	{
		CountdownTicker.Reset();
		return false;
	}

	const bool bHost = IsLobbyOwner();
	if (bHost)
	{
		const FString Reason = GetCountdownCancelReason();
		if (!Reason.IsEmpty())
		{
			CancelCountdownBecause(Reason); // removes this ticker
			return false;
		}
	}

	const int32 SecondsLeft = FMath::CeilToInt(GetCountdownSecondsLeft());
	if (SecondsLeft != LastCountdownTick)
	{
		LastCountdownTick = SecondsLeft;
		OnCountdownTick.Broadcast(SecondsLeft);
	}
	if (SecondsLeft > 0)
	{
		return true;
	}

	// At 0: the host starts the match (which clears the lobby's countdown); clients just wait for the travel.
	if (bHost && !StartMatch(TSoftObjectPtr<UWorld>(), bCountdownRequireAllReady, true))
	{
		CancelCountdownBecause(TEXT("Could not start the match.")); // removes this ticker
		return false;
	}
	CountdownTicker.Reset();
	return false;
}

// ---------------------------------------------------------------------------------------------
// Member data
// ---------------------------------------------------------------------------------------------

bool USteamLobbySubsystem::SetMemberData(const FString& Key, const FString& Value)
{
	if (Key.IsEmpty() || !IsInLobby() || !IsSteamAvailable())
	{
		return false;
	}
	// Steam only lets each member set their own data; everyone gets LobbyDataUpdate_t for it.
	SteamMatchmaking()->SetLobbyMemberData(CSteamID(CurrentLobbyId), TCHAR_TO_UTF8(*Key), TCHAR_TO_UTF8(*Value));
	return true;
}

FString USteamLobbySubsystem::GetMemberData(const FString& SteamId, const FString& Key) const
{
	if (Key.IsEmpty() || !IsInLobby() || !IsSteamAvailable())
	{
		return FString();
	}
	return UTF8_TO_TCHAR(SteamMatchmaking()->GetLobbyMemberData(CSteamID(CurrentLobbyId), CSteamID(StringToId(SteamId)), TCHAR_TO_UTF8(*Key)));
}

// ---------------------------------------------------------------------------------------------
// Ready and match start
// ---------------------------------------------------------------------------------------------

APlayerState* USteamLobbySubsystem::FindPlayerState(const FString& SteamId) const
{
	const UWorld* World = GetGameInstance()->GetWorld();
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	if (!GameState || SteamId.IsEmpty())
	{
		return nullptr;
	}
	for (APlayerState* PlayerState : GameState->PlayerArray)
	{
		if (PlayerState && GetSteamIdOfPlayer(PlayerState) == SteamId)
		{
			return PlayerState;
		}
	}
	return nullptr;
}

ASteamLobbyPlayerState* USteamLobbySubsystem::GetLocalLobbyPlayerState() const
{
	const UWorld* World = GetGameInstance()->GetWorld();
	const APlayerController* PlayerController = World ? GetGameInstance()->GetFirstLocalPlayerController(World) : nullptr;
	return PlayerController ? PlayerController->GetPlayerState<ASteamLobbyPlayerState>() : nullptr;
}

bool USteamLobbySubsystem::SetReady(bool bReady)
{
	ASteamLobbyPlayerState* PlayerState = GetLocalLobbyPlayerState();
	if (!PlayerState)
	{
		return false;
	}
	PlayerState->SetReady(bReady);
	return true;
}

bool USteamLobbySubsystem::IsLocalPlayerReady() const
{
	const ASteamLobbyPlayerState* PlayerState = GetLocalLobbyPlayerState();
	return PlayerState && PlayerState->IsReady();
}

bool USteamLobbySubsystem::IsPlayerReady(const FString& SteamId) const
{
	const ASteamLobbyPlayerState* PlayerState = Cast<ASteamLobbyPlayerState>(FindPlayerState(SteamId));
	return PlayerState && PlayerState->IsReady();
}

bool USteamLobbySubsystem::AreAllPlayersReady() const
{
	const UWorld* World = GetGameInstance()->GetWorld();
	return ASteamLobbyPlayerState::AreAllPlayersReady(World ? World->GetGameState() : nullptr);
}

bool USteamLobbySubsystem::CanStartMatch(bool bRequireAllReady) const
{
	const UWorld* World = GetGameInstance()->GetWorld();
	// With teams that must be balanced (lobby setting), that's a start condition too.
	const bool bTeamsOk = GetLobbyData(KeyName(SteamLobbyKeys::TeamBalanced)) != TEXT("1") || AreTeamsBalanced();
	return World && World->GetAuthGameMode<ASteamLobbyGameMode>() && IsLobbyOwner() && !IsInMatch() && PendingOp == EPendingOp::None
		&& (!bRequireAllReady || AreAllPlayersReady()) && bTeamsOk;
}

bool USteamLobbySubsystem::StartMatch(TSoftObjectPtr<UWorld> Map, bool bRequireAllReady, bool bCloseLobby)
{
	UWorld* World = GetGameInstance()->GetWorld();
	ASteamLobbyGameMode* GameMode = World ? World->GetAuthGameMode<ASteamLobbyGameMode>() : nullptr;
	if (!GameMode || !IsLobbyOwner())
	{
		UE_LOG(LogSteamLobbies, Warning, TEXT("Start Match: only the host can start, on a lobby map using SteamLobbyGameMode."));
		return false;
	}
	if (GetLobbyData(KeyName(SteamLobbyKeys::TeamBalanced)) == TEXT("1") && !AreTeamsBalanced())
	{
		UE_LOG(LogSteamLobbies, Warning, TEXT("Start Match: the teams aren't balanced (Require Balanced Teams)."));
		return false;
	}
	return GameMode->StartGame(Map, bRequireAllReady, bCloseLobby);
}

void USteamLobbySubsystem::NotifyPlayersChanged()
{
	UE_LOG(LogSteamLobbies, Verbose, TEXT("Players changed on this map."));
	OnPlayersChanged.Broadcast();
}

void USteamLobbySubsystem::NotifyReadyChanged(const FString& SteamId, bool bIsReady)
{
	UE_LOG(LogSteamLobbies, Log, TEXT("%s is %s."), *GetPersonaName(SteamId), bIsReady ? TEXT("ready") : TEXT("not ready"));
	OnReadyChanged.Broadcast(SteamId, bIsReady);
}

// ---------------------------------------------------------------------------------------------
// Match
// ---------------------------------------------------------------------------------------------

FString USteamLobbySubsystem::GetLobbyMapPath() const
{
	return GetLobbyData(KeyName(SteamLobbyKeys::Map));
}

bool USteamLobbySubsystem::IsInMatch() const
{
	return IsInLobby() && PendingOp == EPendingOp::None && !CurrentMapPath.IsEmpty() && CurrentMapPath != GetLobbyMapPath();
}

void USteamLobbySubsystem::NotifyMatchStarting(bool bCloseLobby, const FString& MatchUrl)
{
	if (!IsLobbyOwner())
	{
		return;
	}
	SetLobbyData(KeyName(SteamLobbyKeys::State), TEXT("match"));
	SetLobbyData(KeyName(SteamLobbyKeys::Countdown), FString());
	ApplyCountdown(FString());

	// The lobby stays joinable so this match's players can Rejoin; new players only with join in progress.
	TArray<FString> Roster;
	for (const FSteamLobbyMember& Member : GetLobbyMembers())
	{
		Roster.Add(Member.SteamId);
	}
	SetLobbyData(KeyName(SteamLobbyKeys::Roster), FString::Join(Roster, TEXT(",")));
	SetLobbyData(KeyName(SteamLobbyKeys::Open), bCloseLobby && !IsJoinInProgressAllowed() ? FString(TEXT("0")) : FString(TEXT("1")));
	PublishCurrentMapUrl(MatchUrl);

	// A new match: no save data from the last one.
	DeleteLobbyDataWithPrefix(KeyName(SteamLobbyKeys::MatchSavePrefix));
	DeleteLobbyDataWithPrefix(KeyName(SteamLobbyKeys::PlayerSavePrefix));
	bMigratedMatch = false;
	UpdateRichPresence();
}

void USteamLobbySubsystem::PublishCurrentMapUrl(const FString& Url)
{
	SetLobbyData(KeyName(SteamLobbyKeys::CurrentMapUrl), Url);
}

void USteamLobbySubsystem::DeleteLobbyDataWithPrefix(const FString& Prefix)
{
	if (!IsLobbyOwner())
	{
		return;
	}
	ISteamMatchmaking* Matchmaking = SteamMatchmaking();
	const CSteamID Lobby(CurrentLobbyId);
	TArray<ANSICHAR> KeyBuffer, ValueBuffer;
	KeyBuffer.SetNumZeroed(k_nMaxLobbyKeyLength);
	ValueBuffer.SetNumZeroed(k_cubChatMetadataMax);
	TArray<FString> Keys;
	const int32 Count = Matchmaking->GetLobbyDataCount(Lobby);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		if (Matchmaking->GetLobbyDataByIndex(Lobby, Index, KeyBuffer.GetData(), KeyBuffer.Num(), ValueBuffer.GetData(), ValueBuffer.Num()))
		{
			const FString Key = UTF8_TO_TCHAR(KeyBuffer.GetData());
			if (Key.StartsWith(Prefix))
			{
				Keys.Add(Key);
			}
		}
	}
	for (const FString& Key : Keys)
	{
		Matchmaking->DeleteLobbyData(Lobby, TCHAR_TO_UTF8(*Key));
	}
}

// ---------------------------------------------------------------------------------------------
// Host migration
// ---------------------------------------------------------------------------------------------

FString USteamLobbySubsystem::GetSuccessorSteamId() const
{
	return GetLobbyData(KeyName(SteamLobbyKeys::Successor));
}

bool USteamLobbySubsystem::SetMatchSaveData(const FString& Key, const FString& Value)
{
	return !Key.IsEmpty() && SetLobbyData(KeyName(SteamLobbyKeys::MatchSavePrefix) + Key, Value);
}

FString USteamLobbySubsystem::GetMatchSaveData(const FString& Key) const
{
	return GetLobbyData(KeyName(SteamLobbyKeys::MatchSavePrefix) + Key);
}

bool USteamLobbySubsystem::SetPlayerSaveData(const FString& SteamId, const FString& Key, const FString& Value)
{
	return !SteamId.IsEmpty() && !Key.IsEmpty() && SetLobbyData(FString::Printf(TEXT("%s%s_%s"), *KeyName(SteamLobbyKeys::PlayerSavePrefix), *SteamId, *Key), Value);
}

FString USteamLobbySubsystem::GetPlayerSaveData(const FString& SteamId, const FString& Key) const
{
	return GetLobbyData(FString::Printf(TEXT("%s%s_%s"), *KeyName(SteamLobbyKeys::PlayerSavePrefix), *SteamId, *Key));
}

bool USteamLobbySubsystem::IsLobbyMember(const FString& SteamId) const
{
	return !SteamId.IsEmpty() && GetLobbyMembers().ContainsByPredicate([&SteamId](const FSteamLobbyMember& Member) { return Member.SteamId == SteamId; });
}

void USteamLobbySubsystem::StartSuccessorElection()
{
	FTSTicker::GetCoreTicker().RemoveTicker(SuccessorTicker);
	SuccessorTicker.Reset();
	if (GetDefault<USteamLobbySettings>()->bHostMigration)
	{
		SuccessorTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &USteamLobbySubsystem::TickElectSuccessor), 5.f);
		TickElectSuccessor(0.f);
	}
}

bool USteamLobbySubsystem::TickElectSuccessor(float DeltaTime)
{
	ISteamNetworkingUtils* NetworkingUtils = IsSteamAvailable() ? SteamNetworkingUtils() : nullptr;
	if (!NetworkingUtils || !IsLobbyOwner())
	{
		SuccessorTicker.Reset();
		return false;
	}

	// Each player publishes their relay location (member data slk_ping). The successor is the player whose
	// estimated ping to all the others (the host excluded: it's the one gone) is lowest on average.
	struct FCandidate
	{
		FString SteamId;
		uint64 Id = 0;
		bool bHasLocation = false;
		SteamNetworkPingLocation_t Location;
	};
	TArray<FCandidate> Candidates;
	const FString LocalId = GetLocalSteamId();
	for (const FSteamLobbyMember& Member : GetLobbyMembers())
	{
		if (Member.SteamId == LocalId)
		{
			continue;
		}
		FCandidate& Candidate = Candidates.AddDefaulted_GetRef();
		Candidate.SteamId = Member.SteamId;
		Candidate.Id = StringToId(Member.SteamId);
		const FString LocationString = GetMemberData(Member.SteamId, KeyName(SteamLobbyKeys::Ping));
		Candidate.bHasLocation = !LocationString.IsEmpty() && NetworkingUtils->ParsePingLocationString(TCHAR_TO_UTF8(*LocationString), Candidate.Location);
	}

	FString Best;
	double BestScore = TNumericLimits<double>::Max();
	uint64 BestId = 0;
	for (const FCandidate& Candidate : Candidates)
	{
		// Unknown pings count as 250 ms: a player whose location isn't published yet is a poor pick.
		double Total = 0.0;
		int32 Count = 0;
		for (const FCandidate& Other : Candidates)
		{
			if (&Other == &Candidate)
			{
				continue;
			}
			int32 Ping = -1;
			if (Candidate.bHasLocation && Other.bHasLocation)
			{
				Ping = NetworkingUtils->EstimatePingTimeBetweenTwoLocations(Candidate.Location, Other.Location);
			}
			Total += Ping >= 0 ? Ping : 250;
			++Count;
		}
		const double Score = (Count > 0 ? Total / Count : 0.0) + (Candidate.bHasLocation ? 0.0 : 1000.0);
		if (Score < BestScore || (Score == BestScore && Candidate.Id < BestId))
		{
			Best = Candidate.SteamId;
			BestScore = Score;
			BestId = Candidate.Id;
		}
	}

	if (Best != GetSuccessorSteamId())
	{
		SetLobbyData(KeyName(SteamLobbyKeys::Successor), Best);
		UE_LOG(LogSteamLobbies, Log, TEXT("Host successor: %s."), Best.IsEmpty() ? TEXT("none (alone)") : *GetPersonaName(Best));
	}
	return true;
}

void USteamLobbySubsystem::BeginHostLost(const FString& Reason)
{
	if (PendingOp == EPendingOp::Migrating)
	{
		return;
	}
	if (!GetDefault<USteamLobbySettings>()->bHostMigration || IsLobbyOwner())
	{
		// No migration: back to the menu, as before.
		const bool bWasInMatch = IsInMatch();
		if (bWasInMatch)
		{
			RememberForRejoin();
		}
		LeaveSteamLobby();
		LastError = FString::Printf(TEXT("Lost connection to the host (%s)."), *Reason);
		OnLobbyError.Broadcast(LastError);
		OpenMenuAfterLosingLobby(false);
		return;
	}

	UE_LOG(LogSteamLobbies, Log, TEXT("Lost the host (%s): checking whether it left, then moving to the successor."), *Reason);
	MigrationOldHost = GetHostSteamId();
	MigrationStart = FPlatformTime::Seconds();
	bMigrationHostConfirmedGone = !IsLobbyMember(MigrationOldHost);
	bReHosting = false;
	bOwnerHandedOver = false;
	PendingOp = EPendingOp::Migrating;
	RemoveMatchMenu(false);
	OnHostMigrationStarted.Broadcast(bMigrationHostConfirmedGone ? GetSuccessorSteamId() : FString());
	UpdateLoadingOverlay();

	FTSTicker::GetCoreTicker().RemoveTicker(MigrationTicker);
	MigrationTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &USteamLobbySubsystem::TickMigration), 0.25f);
}

bool USteamLobbySubsystem::TickMigration(float DeltaTime)
{
	if (PendingOp != EPendingOp::Migrating || !IsInLobby() || !IsSteamAvailable())
	{
		MigrationTicker.Reset();
		return false;
	}
	const double Elapsed = FPlatformTime::Seconds() - MigrationStart;
	const float Timeout = GetDefault<USteamLobbySettings>()->ConnectTimeoutSeconds;

	// 1. A new host is up (someone else re-hosted): connect to it.
	const FString CurrentHost = GetHostSteamId();
	if (!CurrentHost.IsEmpty() && CurrentHost != MigrationOldHost && CurrentHost != GetLocalSteamId())
	{
		UE_LOG(LogSteamLobbies, Log, TEXT("Host migration: %s is the new host, reconnecting."), *GetPersonaName(CurrentHost));
		MigrationTicker.Reset();
		bJoiningAfterMigration = true;
		bMigratedMatch = true; // the game mode / BeginPlay of the map we're about to load can see it
		PendingOp = EPendingOp::WaitingForHost;
		TryTravelToHost();
		return false;
	}

	// 2. Is the old host really gone? If it's still in the Steam lobby, it's our own connection that dropped.
	if (!bMigrationHostConfirmedGone)
	{
		if (!IsLobbyMember(MigrationOldHost))
		{
			bMigrationHostConfirmedGone = true;
			OnHostMigrationStarted.Broadcast(GetSuccessorSteamId());
			UpdateLoadingOverlay();
		}
		else if (Elapsed > 8.0)
		{
			FinishMigrationFailed(TEXT("Lost connection to the host."));
			return false;
		}
		else
		{
			return true;
		}
	}

	// 3. The old host is gone: the successor takes over (or whoever Steam made the lobby owner, if the successor left too).
	const CSteamID Lobby(CurrentLobbyId);
	const FString SteamOwner = IdToString(SteamMatchmaking()->GetLobbyOwner(Lobby).ConvertToUint64());
	FString Successor = GetSuccessorSteamId();
	if (!IsLobbyMember(Successor))
	{
		Successor = SteamOwner;
	}
	const FString LocalId = GetLocalSteamId();

	// Steam gave the lobby to someone: that player hands it to the successor (only the owner can write lobby data).
	if (SteamOwner == LocalId && Successor != LocalId && !bOwnerHandedOver)
	{
		bOwnerHandedOver = SteamMatchmaking()->SetLobbyOwner(Lobby, CSteamID(StringToId(Successor)));
		UE_LOG(LogSteamLobbies, Log, TEXT("Host migration: handing the lobby to %s."), *GetPersonaName(Successor));
	}

	if (Successor == LocalId && SteamOwner == LocalId && !bReHosting)
	{
		// We're the new host: open the same map as a listen server (HandleLobbyMapLoaded finishes the job).
		FString Url = GetLobbyData(KeyName(SteamLobbyKeys::CurrentMapUrl));
		if (Url.IsEmpty())
		{
			Url = GetLobbyMapPath() + TEXT("?listen");
		}
		FString MapPath, Options;
		if (!Url.Split(TEXT("?"), &MapPath, &Options))
		{
			MapPath = Url;
		}
		if (!Options.Contains(TEXT("listen")))
		{
			Options = Options.IsEmpty() ? FString(TEXT("listen")) : Options + TEXT("?listen");
		}
		Options += TEXT("?migrated=1");
		UE_LOG(LogSteamLobbies, Log, TEXT("Host migration: we're the new host, opening %s?%s."), *MapPath, *Options);
		bReHosting = true;
		bMigratedMatch = true;
		HostPassword = LobbyPassword;
		UGameplayStatics::OpenLevel(GetGameInstance(), FName(*MapPath), true, Options);
		return true;
	}

	if (Elapsed > Timeout)
	{
		FinishMigrationFailed(TEXT("The match could not move to a new host."));
		return false;
	}
	return true;
}

void USteamLobbySubsystem::FinishMigrationFailed(const FString& Error)
{
	UE_LOG(LogSteamLobbies, Warning, TEXT("Host migration failed: %s"), *Error);
	FTSTicker::GetCoreTicker().RemoveTicker(MigrationTicker);
	MigrationTicker.Reset();
	PendingOp = EPendingOp::None;
	bReHosting = false;
	bMigratedMatch = false;
	RememberForRejoin();
	LeaveSteamLobby();
	UpdateLoadingOverlay();
	LastError = Error;
	OnLobbyError.Broadcast(Error);
	OpenMenuAfterLosingLobby(true);
}

bool USteamLobbySubsystem::ReturnToLobby()
{
	UWorld* World = GetGameInstance()->GetWorld();
	const FString LobbyMap = GetLobbyMapPath();
	if (!World || !IsLobbyOwner() || !IsInMatch() || LobbyMap.IsEmpty())
	{
		return false;
	}

	RemoveMatchMenu(true);
	const FString Url = GetLobbyMapUrl();
	UE_LOG(LogSteamLobbies, Log, TEXT("Match over: taking everyone back to the lobby (%s)."), *LobbyMap);
	// Seamless even if the match's game mode doesn't use it: everyone stays connected, and a hard
	// reload would fail to listen again (SteamSockets still holds the old P2P listen socket).
	if (AGameModeBase* MatchGameMode = World->GetAuthGameMode())
	{
		MatchGameMode->bUseSeamlessTravel = true;
	}
	// The lobby reopens (state "lobby", joinable) once the host has loaded the lobby map.
	// Absolute, so no option of the match URL comes along.
	return World->ServerTravel(Url, true);
}

bool USteamLobbySubsystem::CanOpenMatchMenu() const
{
	const USteamLobbySettings* Settings = GetDefault<USteamLobbySettings>();
	return Settings->OpensMatchMenuOnEscape() && IsInMatch();
}

void USteamLobbySubsystem::SetMatchMenuOpen(bool bOpen)
{
	if (!bOpen)
	{
		RemoveMatchMenu(true);
		return;
	}
	const USteamLobbySettings* MenuSettings = GetDefault<USteamLobbySettings>();
	if (MatchMenu.IsValid() || !IsInMatch() || !MenuSettings->HasScreen(MenuSettings->MatchMenuWidgetClass))
	{
		return; // Use Default UI off and no Match Menu Widget Class: nothing to show
	}
	if (USteamChatOverlayWidget* Chat = ChatOverlay.Get())
	{
		Chat->EndTyping(false); // the menu takes the input
	}
	UWorld* World = GetGameInstance()->GetWorld();
	APlayerController* PlayerController = World ? GetGameInstance()->GetFirstLocalPlayerController(World) : nullptr;
	if (!PlayerController)
	{
		return;
	}

	const TSoftClassPtr<UUserWidget>& CustomClass = GetDefault<USteamLobbySettings>()->MatchMenuWidgetClass;
	const TSubclassOf<UUserWidget> MenuClass = CustomClass.IsNull() ? TSubclassOf<UUserWidget>(USteamMatchMenuWidget::StaticClass()) : TSubclassOf<UUserWidget>(CustomClass.LoadSynchronous());
	if (!MenuClass)
	{
		return;
	}

	UUserWidget* Menu = CreateWidget<UUserWidget>(PlayerController, MenuClass);
	Menu->SetIsFocusable(true);
	Menu->AddToViewport(50);
	MatchMenu = Menu;

	// The game keeps running (it's multiplayer); only this player's input goes to the menu.
	bCursorVisibleBeforeMatchMenu = PlayerController->ShouldShowMouseCursor();
	FInputModeUIOnly InputMode;
	InputMode.SetWidgetToFocus(Menu->TakeWidget());
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	PlayerController->SetInputMode(InputMode);
	PlayerController->SetShowMouseCursor(true);
}

void USteamLobbySubsystem::RemoveMatchMenu(bool bRestoreGameInput)
{
	UUserWidget* Menu = MatchMenu.Get();
	MatchMenu.Reset();
	if (!Menu)
	{
		return;
	}
	Menu->RemoveFromParent();

	if (bRestoreGameInput)
	{
		UWorld* World = GetGameInstance()->GetWorld();
		if (APlayerController* PlayerController = World ? GetGameInstance()->GetFirstLocalPlayerController(World) : nullptr)
		{
			PlayerController->SetInputMode(FInputModeGameOnly());
			PlayerController->SetShowMouseCursor(bCursorVisibleBeforeMatchMenu);
		}
	}
}
