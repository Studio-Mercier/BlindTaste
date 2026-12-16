#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "SteamLobbyTypes.h"
#include "SteamLobbyRowWidget.generated.h"

class UButton;
class UTextBlock;

DECLARE_DELEGATE_OneParam(FSteamLobbyRowJoinRequested, const FString& /*LobbyId*/);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSteamLobbyRowJoinClicked, const FSteamLobbyResult&, Lobby);

/**
 * One lobby in the main menu's list. Builds its own layout; to restyle, make a WBP from this
 * class with JoinButton (Button) and LobbyNameText, HostNameText, PlayerCountText, PingText (Text).
 *
 * In your own menu: Find Steam Lobbies -> for each result, Create Widget (this class or your WBP) with
 * Lobby set on spawn -> add it to your list. Join Button then joins by itself, or bind On Join Clicked
 * to do it yourself (e.g. to ask for a password first).
 */
UCLASS()
class STEAMLOBBIES_API USteamLobbyRowWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Fills the row with this lobby (name, host, players, ping...). Also how to refresh it later. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void SetLobby(const FSteamLobbyResult& InLobby);

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	const FSteamLobbyResult& GetLobby() const { return Lobby; }

	/**
	 * What Join Button does: the built-in menu's join when the row is in it, else On Join Clicked when
	 * bound, else joins the lobby directly (failures come as the subsystem's On Lobby Error; for a lobby
	 * with a password, use Join Steam Lobby with its Password pin instead).
	 */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void RequestJoin();

	/** Join Button was clicked (your own menu handles the join). When bound, the row doesn't join by itself. */
	UPROPERTY(BlueprintAssignable, Category = "Steam Lobbies")
	FSteamLobbyRowJoinClicked OnJoinClicked;

	FSteamLobbyRowJoinRequested OnJoinRequested;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;

	/** Called after the row is filled, to show anything else from Lobby.Data. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Steam Lobbies")
	void OnLobbySet(const FSteamLobbyResult& InLobby);

	/** The lobby this row shows. Expose on spawn: set it on Create Widget and the row fills itself when added. */
	UPROPERTY(BlueprintReadWrite, Category = "Steam Lobbies", meta = (ExposeOnSpawn = "true"))
	FSteamLobbyResult Lobby;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> JoinButton;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> LobbyNameText;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> HostNameText;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> PlayerCountText;

	/** "Map - Mode" of the lobby's match, plus "in match" when it's running (empty when the host set neither). */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> MatchText;

	/** Any widget, shown only when the lobby needs a password. */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UWidget> LockIcon;

	/** "45 ms", colored green / yellow / red. */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> PingText;

private:
	UFUNCTION()
	void HandleJoinClicked();

	/** Set Lobby ran (from code or on construct), so construct doesn't fill the row twice. */
	bool bLobbyApplied = false;

	/** The WBP handles Join Button's On Clicked in its own graph. */
	bool bWidgetHandlesJoin = false;
};
