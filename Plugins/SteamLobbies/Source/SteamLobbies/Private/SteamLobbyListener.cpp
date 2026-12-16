#include "SteamLobbyListener.h"
#include "SteamLobbySubsystem.h"
#include "Async/Async.h"

FSteamLobbyListener::FSteamLobbyListener(USteamLobbySubsystem* InOwner)
	: LobbyChatUpdateCallback(this, &FSteamLobbyListener::OnLobbyChatUpdate)
	, LobbyDataUpdateCallback(this, &FSteamLobbyListener::OnLobbyDataUpdate)
	, LobbyJoinRequestedCallback(this, &FSteamLobbyListener::OnLobbyJoinRequested)
	, AvatarImageLoadedCallback(this, &FSteamLobbyListener::OnAvatarImageLoaded)
	, PersonaStateChangeCallback(this, &FSteamLobbyListener::OnPersonaStateChange)
	, LobbyChatMessageCallback(this, &FSteamLobbyListener::OnLobbyChatMessage)
	, RichPresenceJoinRequestedCallback(this, &FSteamLobbyListener::OnRichPresenceJoinRequested)
	, ServersConnectedCallback(this, &FSteamLobbyListener::OnSteamServersConnected)
	, ServersDisconnectedCallback(this, &FSteamLobbyListener::OnSteamServersDisconnected)
	, ServerConnectFailureCallback(this, &FSteamLobbyListener::OnSteamServerConnectFailure)
	, Owner(InOwner)
{
}

template <typename FuncType>
void FSteamLobbyListener::RunOnGameThread(FuncType&& Func)
{
	AsyncTask(ENamedThreads::GameThread, [WeakOwner = Owner, Func = MoveTemp(Func)]()
	{
		if (USteamLobbySubsystem* Subsystem = WeakOwner.Get())
		{
			Func(Subsystem);
		}
	});
}

void FSteamLobbyListener::OnLobbyCreated(LobbyCreated_t* Data, bool bIOFailure)
{
	const int32 Result = (int32)Data->m_eResult;
	const uint64 LobbyId = Data->m_ulSteamIDLobby;
	RunOnGameThread([Result, LobbyId, bIOFailure](USteamLobbySubsystem* S) { S->HandleLobbyCreated(Result, LobbyId, bIOFailure); });
}

void FSteamLobbyListener::OnLobbyMatchList(LobbyMatchList_t* Data, bool bIOFailure)
{
	const uint32 NumLobbies = Data->m_nLobbiesMatching;
	RunOnGameThread([NumLobbies, bIOFailure](USteamLobbySubsystem* S) { S->HandleLobbyList(NumLobbies, bIOFailure); });
}

void FSteamLobbyListener::OnLobbyEntered(LobbyEnter_t* Data, bool bIOFailure)
{
	const uint64 LobbyId = Data->m_ulSteamIDLobby;
	const uint32 Response = Data->m_EChatRoomEnterResponse;
	RunOnGameThread([LobbyId, Response, bIOFailure](USteamLobbySubsystem* S) { S->HandleLobbyEntered(LobbyId, Response, bIOFailure); });
}

void FSteamLobbyListener::OnLobbyChatUpdate(LobbyChatUpdate_t* Data)
{
	const uint64 LobbyId = Data->m_ulSteamIDLobby;
	const uint64 ChangedUser = Data->m_ulSteamIDUserChanged;
	const uint32 StateChange = Data->m_rgfChatMemberStateChange;
	RunOnGameThread([LobbyId, ChangedUser, StateChange](USteamLobbySubsystem* S) { S->HandleLobbyChatUpdate(LobbyId, ChangedUser, StateChange); });
}

void FSteamLobbyListener::OnLobbyDataUpdate(LobbyDataUpdate_t* Data)
{
	const uint64 LobbyId = Data->m_ulSteamIDLobby;
	const uint64 Member = Data->m_ulSteamIDMember;
	const bool bSuccess = Data->m_bSuccess != 0;
	RunOnGameThread([LobbyId, Member, bSuccess](USteamLobbySubsystem* S) { S->HandleLobbyDataUpdate(LobbyId, Member, bSuccess); });
}

void FSteamLobbyListener::OnLobbyJoinRequested(GameLobbyJoinRequested_t* Data)
{
	const uint64 LobbyId = Data->m_steamIDLobby.ConvertToUint64();
	RunOnGameThread([LobbyId](USteamLobbySubsystem* S) { S->HandleJoinRequested(LobbyId); });
}

void FSteamLobbyListener::OnAvatarImageLoaded(AvatarImageLoaded_t* Data)
{
	const uint64 SteamId = Data->m_steamID.ConvertToUint64();
	RunOnGameThread([SteamId](USteamLobbySubsystem* S) { S->HandleAvatarLoaded(SteamId); });
}

void FSteamLobbyListener::OnPersonaStateChange(PersonaStateChange_t* Data)
{
	// Fires after RequestUserInformation for users who aren't friends; only the avatar matters here.
	if ((Data->m_nChangeFlags & k_EPersonaChangeAvatar) == 0)
	{
		return;
	}
	const uint64 SteamId = Data->m_ulSteamID;
	RunOnGameThread([SteamId](USteamLobbySubsystem* S) { S->HandleAvatarLoaded(SteamId); });
}

void FSteamLobbyListener::OnLobbyChatMessage(LobbyChatMsg_t* Data)
{
	// The text is read with GetLobbyChatEntry on the game thread; Steam keeps the entry.
	const uint64 LobbyId = Data->m_ulSteamIDLobby;
	const uint64 Sender = Data->m_ulSteamIDUser;
	const int32 ChatId = (int32)Data->m_iChatID;
	RunOnGameThread([LobbyId, Sender, ChatId](USteamLobbySubsystem* S) { S->HandleLobbyChatMessage(LobbyId, Sender, ChatId); });
}

void FSteamLobbyListener::OnRichPresenceJoinRequested(GameRichPresenceJoinRequested_t* Data)
{
	// "Join Game" in the friends list while the game runs; the connect string is the friend's rich presence "connect".
	const FString ConnectString = UTF8_TO_TCHAR(Data->m_rgchConnect);
	RunOnGameThread([ConnectString](USteamLobbySubsystem* S) { S->HandleRichPresenceJoinRequested(ConnectString); });
}

void FSteamLobbyListener::OnSteamServersConnected(SteamServersConnected_t* Data)
{
	RunOnGameThread([](USteamLobbySubsystem* S) { S->HandleSteamConnectionChanged(true, 1); });
}

void FSteamLobbyListener::OnSteamServersDisconnected(SteamServersDisconnected_t* Data)
{
	// k_EResultLoggedInElsewhere: the same account signed in on another PC (or in a sandbox).
	const int32 Result = (int32)Data->m_eResult;
	RunOnGameThread([Result](USteamLobbySubsystem* S) { S->HandleSteamConnectionChanged(false, Result); });
}

void FSteamLobbyListener::OnSteamServerConnectFailure(SteamServerConnectFailure_t* Data)
{
	const int32 Result = (int32)Data->m_eResult;
	RunOnGameThread([Result](USteamLobbySubsystem* S) { S->HandleSteamConnectionChanged(false, Result); });
}
