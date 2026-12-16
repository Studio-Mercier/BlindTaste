#include "SteamLobbyGameMode.h"
#include "SteamLobbyPlayerState.h"
#include "SteamLobbySubsystem.h"
#include "SteamLobbySettings.h"
#include "GameFramework/GameStateBase.h"
#include "GameMapsSettings.h"

ASteamLobbyGameMode::ASteamLobbyGameMode()
{
	PlayerStateClass = ASteamLobbyPlayerState::StaticClass();
	// No pawn: the lobby subsystem shows the lobby screen. A Blueprint child can set its own pawn.
	DefaultPawnClass = nullptr;
	bUseSeamlessTravel = true;
}

bool ASteamLobbyGameMode::AreAllPlayersReady() const
{
	return ASteamLobbyPlayerState::AreAllPlayersReady(GameState);
}

bool ASteamLobbyGameMode::StartGame(TSoftObjectPtr<UWorld> Map, bool bRequireAllReady, bool bCloseLobby)
{
	USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this);

	// No map given: the map picked in the lobby, else Match Map from Project Settings, else the Game Default Map.
	FString MapPath = Map.GetLongPackageName();
	if (MapPath.IsEmpty() && Lobbies)
	{
		MapPath = Lobbies->GetMatchMap().GetLongPackageName();
	}
	if (MapPath.IsEmpty())
	{
		MapPath = GetDefault<USteamLobbySettings>()->MatchMap.GetLongPackageName();
	}
	if (MapPath.IsEmpty())
	{
		MapPath = FSoftObjectPath(UGameMapsSettings::GetGameDefaultMap()).GetLongPackageName();
	}
	if (MapPath.IsEmpty())
	{
		UE_LOG(LogSteamLobbies, Warning, TEXT("Start Game: no map (set Match Map in Project Settings > Plugins > Steam Lobbies)."));
		return false;
	}
	if (bRequireAllReady && !AreAllPlayersReady())
	{
		return false;
	}

	// The lobby's match mode reaches the match map's game mode as ?mode= (Parse Option on its Options String).
	FString Url = MapPath + TEXT("?listen");
	const FString Mode = Lobbies ? Lobbies->GetMatchMode() : FString();
	if (!Mode.IsEmpty())
	{
		Url += TEXT("?mode=") + Mode.Replace(TEXT("?"), TEXT("")).Replace(TEXT(" "), TEXT("_"));
	}

	// Marks the lobby "in match": no Join Game for friends, the match menu works, Back to lobby is possible.
	if (Lobbies)
	{
		Lobbies->NotifyMatchStarting(bCloseLobby, Url);
	}

	UE_LOG(LogSteamLobbies, Log, TEXT("Starting the match: %s."), *Url);
	// Absolute: a relative travel would carry the lobby's "?game=" over and replace the match map's own game mode.
	return GetWorld()->ServerTravel(Url, true);
}

void ASteamLobbyGameMode::HandleSeamlessTravelPlayer(AController*& C)
{
	Super::HandleSeamlessTravelPlayer(C);
	if (ASteamLobbyPlayerState* LobbyPlayerState = C ? C->GetPlayerState<ASteamLobbyPlayerState>() : nullptr)
	{
		LobbyPlayerState->SetReady(false);
	}
}
