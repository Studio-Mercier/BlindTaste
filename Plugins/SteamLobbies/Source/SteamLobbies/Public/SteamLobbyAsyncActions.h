#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintAsyncActionBase.h"
#include "SteamLobbyTypes.h"
#include "SteamLobbyAsyncActions.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FSteamLobbyIdResult, const FString&, LobbyId, const FString&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FSteamLobbyFindResult, const TArray<FSteamLobbyResult>&, Lobbies, const FString&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FSteamLobbyQuickPlayResult, const FString&, LobbyId, bool, bCreatedLobby, const FString&, Error);

/** Create Steam Lobby: creates the lobby, opens its map as listen server, then fires On Success (after the map load). */
UCLASS()
class STEAMLOBBIES_API USteamLobbyCreateAsync : public UBlueprintAsyncActionBase
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable)
	FSteamLobbyIdResult OnSuccess;

	UPROPERTY(BlueprintAssignable)
	FSteamLobbyIdResult OnFailure;

	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Create Steam Lobby"))
	static USteamLobbyCreateAsync* CreateSteamLobby(UObject* WorldContextObject, const FSteamLobbyCreateSettings& Settings);

	virtual void Activate() override;

private:
	TWeakObjectPtr<UObject> WorldContext;
	FSteamLobbyCreateSettings Settings;
};

/** Find Steam Lobbies: lists joinable lobbies of this game (filtered by game tag on Steam's side). */
UCLASS()
class STEAMLOBBIES_API USteamLobbyFindAsync : public UBlueprintAsyncActionBase
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable)
	FSteamLobbyFindResult OnSuccess;

	UPROPERTY(BlueprintAssignable)
	FSteamLobbyFindResult OnFailure;

	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Find Steam Lobbies"))
	static USteamLobbyFindAsync* FindSteamLobbies(UObject* WorldContextObject, const FSteamLobbySearchSettings& Settings);

	virtual void Activate() override;

private:
	TWeakObjectPtr<UObject> WorldContext;
	FSteamLobbySearchSettings Settings;
};

/** Join Steam Lobby: enters the lobby and connects to its host. On Success fires once the host's map is loaded. Password: for lobbies that have one (Has Password in the search result). */
UCLASS()
class STEAMLOBBIES_API USteamLobbyJoinAsync : public UBlueprintAsyncActionBase
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable)
	FSteamLobbyIdResult OnSuccess;

	UPROPERTY(BlueprintAssignable)
	FSteamLobbyIdResult OnFailure;

	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Join Steam Lobby", AdvancedDisplay = "Password"))
	static USteamLobbyJoinAsync* JoinSteamLobby(UObject* WorldContextObject, const FString& LobbyId, const FString& Password);

	virtual void Activate() override;

private:
	TWeakObjectPtr<UObject> WorldContext;
	FString LobbyId;
	FString Password;
};

/**
 * Quick Play Steam Lobby: joins the best open lobby (free slot, lowest ping, fullest first), or creates one
 * with Create Settings when none fits. On Success fires once on the host's map (joined) or the lobby map (created).
 */
UCLASS()
class STEAMLOBBIES_API USteamLobbyQuickPlayAsync : public UBlueprintAsyncActionBase
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable)
	FSteamLobbyQuickPlayResult OnSuccess;

	UPROPERTY(BlueprintAssignable)
	FSteamLobbyQuickPlayResult OnFailure;

	/** MaxPingMs > 0 skips lobbies with a higher (or unknown) ping. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Quick Play Steam Lobby", AdvancedDisplay = "MaxPingMs"))
	static USteamLobbyQuickPlayAsync* QuickPlaySteamLobby(UObject* WorldContextObject, const FSteamLobbySearchSettings& SearchSettings, const FSteamLobbyCreateSettings& CreateSettings, int32 MaxPingMs = 0);

	virtual void Activate() override;

private:
	TWeakObjectPtr<UObject> WorldContext;
	FSteamLobbySearchSettings SearchSettings;
	FSteamLobbyCreateSettings CreateSettings;
	int32 MaxPingMs = 0;
};
