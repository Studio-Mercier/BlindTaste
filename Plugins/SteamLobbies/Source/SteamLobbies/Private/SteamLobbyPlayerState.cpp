#include "SteamLobbyPlayerState.h"
#include "SteamLobbySubsystem.h"
#include "GameFramework/GameStateBase.h"
#include "Net/UnrealNetwork.h"

void ASteamLobbyPlayerState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ASteamLobbyPlayerState, bIsReady);
}

bool ASteamLobbyPlayerState::AreAllPlayersReady(const AGameStateBase* GameState)
{
	if (!GameState || GameState->PlayerArray.IsEmpty())
	{
		return false;
	}
	for (const APlayerState* PlayerState : GameState->PlayerArray)
	{
		const ASteamLobbyPlayerState* LobbyPlayerState = Cast<ASteamLobbyPlayerState>(PlayerState);
		if (LobbyPlayerState && !LobbyPlayerState->IsReady())
		{
			return false;
		}
	}
	return true;
}

// The subsystem's On Players Changed: someone connected, left, or their Steam ID replicated in.

void ASteamLobbyPlayerState::BeginPlay()
{
	Super::BeginPlay();
	if (USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this))
	{
		Lobbies->NotifyPlayersChanged();
	}
}

void ASteamLobbyPlayerState::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Super::EndPlay(EndPlayReason);
	// Only a player leaving; not the whole map going away.
	if (EndPlayReason == EEndPlayReason::Destroyed)
	{
		if (USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this))
		{
			Lobbies->NotifyPlayersChanged();
		}
	}
}

void ASteamLobbyPlayerState::OnRep_UniqueId()
{
	Super::OnRep_UniqueId();
	if (USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this))
	{
		Lobbies->NotifyPlayersChanged();
	}
}

void ASteamLobbyPlayerState::SetReady(bool bReady)
{
	if (HasAuthority())
	{
		if (bIsReady != bReady)
		{
			bIsReady = bReady;
			OnRep_IsReady(); // RepNotify doesn't run on the server
		}
	}
	else
	{
		ServerSetReady(bReady);
	}
}

void ASteamLobbyPlayerState::ServerSetReady_Implementation(bool bReady)
{
	SetReady(bReady);
}

void ASteamLobbyPlayerState::OnRep_IsReady()
{
	OnReadyChanged.Broadcast();
	if (USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this))
	{
		Lobbies->NotifyReadyChanged(GetSteamId(), bIsReady);
	}
}

FString ASteamLobbyPlayerState::GetSteamId() const
{
	return USteamLobbySubsystem::GetSteamIdOfPlayer(this);
}
