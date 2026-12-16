#pragma once

#include "CoreMinimal.h"
#include "UObject/WeakObjectPtrTemplates.h"

THIRD_PARTY_INCLUDES_START
#include "steam/steam_api.h"
THIRD_PARTY_INCLUDES_END

class USteamLobbySubsystem;

/**
 * Receives Steam callbacks and call results for the lobby subsystem.
 *
 * The Steam online subsystem runs SteamAPI_RunCallbacks on its own online thread, so every
 * handler here runs on that thread. Handlers only copy the data and hand it to the subsystem
 * on the game thread.
 */
class FSteamLobbyListener
{
public:
	explicit FSteamLobbyListener(USteamLobbySubsystem* InOwner);

	void WatchCreate(SteamAPICall_t Call) { CreateResult.Set(Call, this, &FSteamLobbyListener::OnLobbyCreated); }
	void WatchFind(SteamAPICall_t Call) { FindResult.Set(Call, this, &FSteamLobbyListener::OnLobbyMatchList); }
	void WatchJoin(SteamAPICall_t Call) { JoinResult.Set(Call, this, &FSteamLobbyListener::OnLobbyEntered); }

	void CancelAll()
	{
		CreateResult.Cancel();
		FindResult.Cancel();
		JoinResult.Cancel();
	}

	/** Stop waiting for one call result (Steam never answered it). */
	void CancelCreate() { CreateResult.Cancel(); }
	void CancelFind() { FindResult.Cancel(); }
	void CancelJoin() { JoinResult.Cancel(); }

private:
	template <typename FuncType>
	void RunOnGameThread(FuncType&& Func);

	void OnLobbyCreated(LobbyCreated_t* Data, bool bIOFailure);
	void OnLobbyMatchList(LobbyMatchList_t* Data, bool bIOFailure);
	void OnLobbyEntered(LobbyEnter_t* Data, bool bIOFailure);

	STEAM_CALLBACK(FSteamLobbyListener, OnLobbyChatUpdate, LobbyChatUpdate_t, LobbyChatUpdateCallback);
	STEAM_CALLBACK(FSteamLobbyListener, OnLobbyDataUpdate, LobbyDataUpdate_t, LobbyDataUpdateCallback);
	STEAM_CALLBACK(FSteamLobbyListener, OnLobbyJoinRequested, GameLobbyJoinRequested_t, LobbyJoinRequestedCallback);
	STEAM_CALLBACK(FSteamLobbyListener, OnAvatarImageLoaded, AvatarImageLoaded_t, AvatarImageLoadedCallback);
	STEAM_CALLBACK(FSteamLobbyListener, OnPersonaStateChange, PersonaStateChange_t, PersonaStateChangeCallback);
	STEAM_CALLBACK(FSteamLobbyListener, OnLobbyChatMessage, LobbyChatMsg_t, LobbyChatMessageCallback);
	STEAM_CALLBACK(FSteamLobbyListener, OnRichPresenceJoinRequested, GameRichPresenceJoinRequested_t, RichPresenceJoinRequestedCallback);
	// The Steam client's link to Steam's servers (lobbies need it): lost, failed, back.
	STEAM_CALLBACK(FSteamLobbyListener, OnSteamServersConnected, SteamServersConnected_t, ServersConnectedCallback);
	STEAM_CALLBACK(FSteamLobbyListener, OnSteamServersDisconnected, SteamServersDisconnected_t, ServersDisconnectedCallback);
	STEAM_CALLBACK(FSteamLobbyListener, OnSteamServerConnectFailure, SteamServerConnectFailure_t, ServerConnectFailureCallback);

	CCallResult<FSteamLobbyListener, LobbyCreated_t> CreateResult;
	CCallResult<FSteamLobbyListener, LobbyMatchList_t> FindResult;
	CCallResult<FSteamLobbyListener, LobbyEnter_t> JoinResult;

	TWeakObjectPtr<USteamLobbySubsystem> Owner;
};
