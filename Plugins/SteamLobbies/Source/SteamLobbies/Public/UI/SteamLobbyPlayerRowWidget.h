#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "SteamLobbyPlayerRowWidget.generated.h"

class APlayerState;
class UButton;
class UImage;
class UPanelWidget;
class UTextBlock;

/**
 * One player on the lobby screen and in the match menu. Builds its own layout; to restyle, make a WBP from
 * this class with any of: PlayerNameText (Text), ReadyText (Text, lobby only), AvatarImage (Image),
 * HostBadge (any widget, hidden unless host), PingText (Text), MuteButton + MuteButtonText (other players' rows),
 * KickButton (Button, only shown to the host) + KickButtonText (Text inside it)
 */
UCLASS()
class STEAMLOBBIES_API USteamLobbyPlayerRowWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetPlayer(APlayerState* InPlayer);

	/**
	 * Keeps List's rows in step with the current map's players: rebuilds them when someone connected or
	 * left, else refreshes each row. Rows and ShownPlayers are the caller's to keep between calls.
	 */
	static void SyncPlayerRows(UUserWidget* Owner, UPanelWidget* List, TSubclassOf<USteamLobbyPlayerRowWidget> RowClass,
		TArray<TWeakObjectPtr<APlayerState>>& ShownPlayers, TArray<TObjectPtr<USteamLobbyPlayerRowWidget>>& Rows);

	/** Updates name, ready state, host badge and avatar. The lobby screen calls it a few times a second. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void Refresh();

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	APlayerState* GetPlayer() const { return Player.Get(); }

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	/** Called after each Refresh, for custom visuals. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Steam Lobbies")
	void OnPlayerRefreshed(APlayerState* InPlayer, bool bIsReady, bool bIsHost);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steam Lobbies")
	FText ReadyLabel = NSLOCTEXT("SteamLobbiesUI", "Ready", "Ready");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steam Lobbies")
	FText NotReadyLabel = NSLOCTEXT("SteamLobbiesUI", "NotReady", "Not ready");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steam Lobbies")
	FLinearColor ReadyColor = FLinearColor(0.3f, 1.f, 0.4f);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steam Lobbies")
	FLinearColor NotReadyColor = FLinearColor(0.6f, 0.6f, 0.6f);

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> PlayerNameText;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> ReadyText;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UImage> AvatarImage;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UWidget> HostBadge;

	/** Host only, not on the host's own row. First click arms it ("Sure?"), second click kicks. */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> KickButton;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> KickButtonText;

	/** Ping to the host in ms (empty on the host's own row). */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> PingText;

	/** Hides this player's chat messages (Set Player Muted). Not on your own row. */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> MuteButton;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> MuteButtonText;

	/** Opens this player's Steam profile (overlay). The built-in row wraps avatar and name in it. */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> ProfileButton;

	/** Steam friend request (overlay). Shown for other players who aren't friends yet. */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> AddFriendButton;

	/** The player's team name, in the team's color (lobbies with teams only). */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TeamText;

	/** Host only, on other players' rows: next team with room, or "Accept <team>" when the player asked for one. */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> MoveTeamButton;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> MoveTeamButtonText;

private:
	UFUNCTION()
	void HandleMoveTeamClicked();

	UFUNCTION()
	void HandleProfileClicked();

	UFUNCTION()
	void HandleAddFriendClicked();

	UFUNCTION()
	void HandleAvatarLoaded(const FString& LoadedSteamId);

	UFUNCTION()
	void HandleMuteClicked();

	UFUNCTION()
	void HandleKickClicked();

	/** When the armed "Sure?" state ends (3 s after the first click). */
	double KickArmedUntil = 0.0;

	void TryLoadAvatar();

	TWeakObjectPtr<APlayerState> Player;
	FString SteamId;
	bool bHasAvatar = false;
};
