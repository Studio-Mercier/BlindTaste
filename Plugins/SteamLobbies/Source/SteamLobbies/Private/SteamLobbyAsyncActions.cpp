#include "SteamLobbyAsyncActions.h"
#include "SteamLobbySubsystem.h"

namespace
{
	const TCHAR* NoSubsystemError = TEXT("No Steam lobby subsystem (invalid world context).");
}

// Each node registers with the game instance, so it survives the map travel that Create and Join cause.

USteamLobbyCreateAsync* USteamLobbyCreateAsync::CreateSteamLobby(UObject* WorldContextObject, const FSteamLobbyCreateSettings& Settings)
{
	USteamLobbyCreateAsync* Action = NewObject<USteamLobbyCreateAsync>();
	Action->WorldContext = WorldContextObject;
	Action->Settings = Settings;
	Action->RegisterWithGameInstance(WorldContextObject);
	return Action;
}

void USteamLobbyCreateAsync::Activate()
{
	USteamLobbySubsystem* Subsystem = USteamLobbySubsystem::Get(WorldContext.Get());
	if (!Subsystem)
	{
		OnFailure.Broadcast(FString(), NoSubsystemError);
		SetReadyToDestroy();
		return;
	}

	Subsystem->CreateLobby(Settings, [WeakThis = TWeakObjectPtr<USteamLobbyCreateAsync>(this)](bool bSuccess, const FString& LobbyId, const FString& Error)
	{
		if (USteamLobbyCreateAsync* This = WeakThis.Get())
		{
			(bSuccess ? This->OnSuccess : This->OnFailure).Broadcast(LobbyId, Error);
			This->SetReadyToDestroy();
		}
	});
}

USteamLobbyFindAsync* USteamLobbyFindAsync::FindSteamLobbies(UObject* WorldContextObject, const FSteamLobbySearchSettings& Settings)
{
	USteamLobbyFindAsync* Action = NewObject<USteamLobbyFindAsync>();
	Action->WorldContext = WorldContextObject;
	Action->Settings = Settings;
	Action->RegisterWithGameInstance(WorldContextObject);
	return Action;
}

void USteamLobbyFindAsync::Activate()
{
	USteamLobbySubsystem* Subsystem = USteamLobbySubsystem::Get(WorldContext.Get());
	if (!Subsystem)
	{
		OnFailure.Broadcast({}, NoSubsystemError);
		SetReadyToDestroy();
		return;
	}

	Subsystem->FindLobbies(Settings, [WeakThis = TWeakObjectPtr<USteamLobbyFindAsync>(this)](bool bSuccess, const TArray<FSteamLobbyResult>& Lobbies, const FString& Error)
	{
		if (USteamLobbyFindAsync* This = WeakThis.Get())
		{
			(bSuccess ? This->OnSuccess : This->OnFailure).Broadcast(Lobbies, Error);
			This->SetReadyToDestroy();
		}
	});
}

USteamLobbyJoinAsync* USteamLobbyJoinAsync::JoinSteamLobby(UObject* WorldContextObject, const FString& LobbyId, const FString& Password)
{
	USteamLobbyJoinAsync* Action = NewObject<USteamLobbyJoinAsync>();
	Action->WorldContext = WorldContextObject;
	Action->LobbyId = LobbyId;
	Action->Password = Password;
	Action->RegisterWithGameInstance(WorldContextObject);
	return Action;
}

void USteamLobbyJoinAsync::Activate()
{
	USteamLobbySubsystem* Subsystem = USteamLobbySubsystem::Get(WorldContext.Get());
	if (!Subsystem)
	{
		OnFailure.Broadcast(FString(), NoSubsystemError);
		SetReadyToDestroy();
		return;
	}

	Subsystem->JoinLobby(LobbyId, [WeakThis = TWeakObjectPtr<USteamLobbyJoinAsync>(this)](bool bSuccess, const FString& JoinedLobbyId, const FString& Error)
	{
		if (USteamLobbyJoinAsync* This = WeakThis.Get())
		{
			(bSuccess ? This->OnSuccess : This->OnFailure).Broadcast(JoinedLobbyId, Error);
			This->SetReadyToDestroy();
		}
	}, Password);
}

USteamLobbyQuickPlayAsync* USteamLobbyQuickPlayAsync::QuickPlaySteamLobby(UObject* WorldContextObject, const FSteamLobbySearchSettings& SearchSettings, const FSteamLobbyCreateSettings& CreateSettings, int32 MaxPingMs)
{
	USteamLobbyQuickPlayAsync* Action = NewObject<USteamLobbyQuickPlayAsync>();
	Action->WorldContext = WorldContextObject;
	Action->SearchSettings = SearchSettings;
	Action->CreateSettings = CreateSettings;
	Action->MaxPingMs = MaxPingMs;
	Action->RegisterWithGameInstance(WorldContextObject);
	return Action;
}

void USteamLobbyQuickPlayAsync::Activate()
{
	USteamLobbySubsystem* Subsystem = USteamLobbySubsystem::Get(WorldContext.Get());
	if (!Subsystem)
	{
		OnFailure.Broadcast(FString(), false, NoSubsystemError);
		SetReadyToDestroy();
		return;
	}

	Subsystem->QuickPlay(SearchSettings, CreateSettings, MaxPingMs, [WeakThis = TWeakObjectPtr<USteamLobbyQuickPlayAsync>(this)](bool bSuccess, const FString& LobbyId, bool bCreatedLobby, const FString& Error)
	{
		if (USteamLobbyQuickPlayAsync* This = WeakThis.Get())
		{
			(bSuccess ? This->OnSuccess : This->OnFailure).Broadcast(LobbyId, bCreatedLobby, Error);
			This->SetReadyToDestroy();
		}
	});
}
