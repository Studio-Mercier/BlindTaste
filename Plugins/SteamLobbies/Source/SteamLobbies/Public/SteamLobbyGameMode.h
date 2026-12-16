#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "SteamLobbyGameMode.generated.h"

/**
 * Game mode for the lobby map (runs on the host). Uses ASteamLobbyPlayerState and seamless
 * travel, so everyone moves to the match map together when the host calls Start Game.
 */
UCLASS()
class STEAMLOBBIES_API ASteamLobbyGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ASteamLobbyGameMode();

	/** True when every connected player (host included) is ready. */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	bool AreAllPlayersReady() const;

	/**
	 * Takes everyone to the match map (seamless server travel). Empty Map: Match Map from Project Settings,
	 * else the Game Default Map.
	 * bCloseLobby hides the Steam lobby from searches and stops new joins; call Set Lobby Joinable to reopen it.
	 */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	bool StartGame(TSoftObjectPtr<UWorld> Map, bool bRequireAllReady = true, bool bCloseLobby = true);

	/** Coming back from a match: everyone starts not ready. */
	virtual void HandleSeamlessTravelPlayer(AController*& C) override;
};
