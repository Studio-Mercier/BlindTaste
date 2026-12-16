#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerState.h"
#include "SteamLobbyTypes.h"
#include "SteamLobbyPlayerState.generated.h"

class AGameStateBase;

/** Player state for the lobby map: a replicated ready flag plus the player's Steam ID. */
UCLASS()
class STEAMLOBBIES_API ASteamLobbyPlayerState : public APlayerState
{
	GENERATED_BODY()

public:
	/** Call on the owning client (or the server). Replicates to everyone. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void SetReady(bool bReady);

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	bool IsReady() const { return bIsReady; }

	/** This player's Steam ID, usable with Get Avatar / Get Persona Name on the lobby subsystem. */
	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	FString GetSteamId() const;

	/** Fires on every machine when this player's ready flag changes. */
	UPROPERTY(BlueprintAssignable, Category = "Steam Lobbies")
	FSteamLobbyEvent OnReadyChanged;

	/** True when every player of this game state is ready (players without a SteamLobbyPlayerState count as ready). */
	static bool AreAllPlayersReady(const AGameStateBase* GameState);

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void OnRep_UniqueId() override;

protected:
	UPROPERTY(ReplicatedUsing = OnRep_IsReady, BlueprintReadOnly, Category = "Steam Lobbies")
	bool bIsReady = false;

	UFUNCTION()
	void OnRep_IsReady();

	UFUNCTION(Server, Reliable)
	void ServerSetReady(bool bReady);
};
