#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Engine/TimerHandle.h"
#include "Types/SlateEnums.h"
#include "SteamLobbyTypes.h"
#include "SteamLobbyWidget.generated.h"

class APlayerState;
class ASteamLobbyGameMode;
class ASteamLobbyPlayerState;
class UButton;
class UEditableTextBox;
class UPanelWidget;
class UScrollBox;
class UTextBlock;
class USteamLobbyPlayerRowWidget;

/**
 * Lobby screen (on the lobby map): players with ready state, Ready / Start / Invite / Leave.
 * Builds its own layout. To restyle, make a WBP from this class and name your widgets:
 *   PlayerList (any panel, filled with Player Row Class), ReadyButton, LeaveButton, StartButton (host only),
 *   InviteButton (Button), ReadyButtonText (Text inside ReadyButton), LobbyNameText, LobbyIdText,
 *   CopyLobbyIdButton (Button) + CopyLobbyIdButtonText (Text inside it), ChatList (Scroll Box),
 *   ChatInput (Editable Text Box), ChatSendButton (Button),
 *   PlayerCountText, StatusText (Text)
 * Start goes to Match Map (Project Settings > Steam Lobbies), or the Game Default Map when unset.
 */
UCLASS()
class STEAMLOBBIES_API USteamLobbyWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	USteamLobbyWidget(const FObjectInitializer& ObjectInitializer);

	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void ToggleReady();

	/** Host only: starts the countdown (Start Countdown Seconds in Project Settings) then the match; during the countdown, cancels it. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void StartGame();

	/** Host only: next (+1) or previous (-1) map of Match Map Choices (Project Settings). */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void CycleMatchMap(int32 Direction = 1);

	/** Host only: next (+1) or previous (-1) mode of Match Mode Choices (Project Settings). */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void CycleMatchMode(int32 Direction = 1);

	/** Host only: max players up or down by Delta. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void ChangeMaxPlayers(int32 Delta);

	/** Asks for the next (+1) or previous (-1) team (the host just switches). Lobbies with teams only. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void CycleTeam(int32 Direction = 1);

	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void InviteFriends();

	/** Puts the lobby ID on the clipboard, for friends to paste into Join by ID. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void CopyLobbyId();

	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void LeaveLobby();

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	bool IsHost() const;

	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void SetStatus(const FText& Text, bool bIsError = false);

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	/** Called after every refresh of the player list and buttons. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Steam Lobbies")
	void OnLobbyRefreshed();

	UFUNCTION(BlueprintImplementableEvent, Category = "Steam Lobbies")
	void OnStatusChanged(const FText& Text, bool bIsError);

	/** Widget created for each connected player. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steam Lobbies")
	TSubclassOf<USteamLobbyPlayerRowWidget> PlayerRowClass;

	/** Seconds between refreshes of the player list. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steam Lobbies", meta = (ClampMin = "0.05"))
	float RefreshInterval = 0.25f;

	/** Start stays disabled until every player is ready. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steam Lobbies")
	bool bRequireAllReady = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steam Lobbies")
	FText ReadyButtonLabel = NSLOCTEXT("SteamLobbiesUI", "ReadyButton", "Ready");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steam Lobbies")
	FText UnreadyButtonLabel = NSLOCTEXT("SteamLobbiesUI", "UnreadyButton", "Not ready");

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UPanelWidget> PlayerList;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> ReadyButton;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> LeaveButton;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> StartButton;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> InviteButton;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> ReadyButtonText;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> LobbyNameText;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> PlayerCountText;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> StatusText;

	/** Shows "Lobby ID: <id>" so friends can use Join by ID. */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> LobbyIdText;

	/** Copies the lobby ID to the clipboard. Its text (CopyLobbyIdButtonText) briefly reads "Copied". */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> CopyLobbyIdButton;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> CopyLobbyIdButtonText;

	/** Lobby chat: lines are added here (Steam lobby chat). */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UScrollBox> ChatList;

	/** Enter sends. */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UEditableTextBox> ChatInput;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> ChatSendButton;

	/** Text inside StartButton: "Start match", or "Cancel" during the host's countdown. */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> StartButtonText;

	/** Match map name; PrevMapButton / NextMapButton show for the host when Match Map Choices are set. */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> MatchMapText;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> PrevMapButton;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> NextMapButton;

	/** Match mode; PrevModeButton / NextModeButton show for the host when Match Mode Choices are set. */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> MatchModeText;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> PrevModeButton;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> NextModeButton;

	/** Max players; FewerPlayersButton / MorePlayersButton show for the host. */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> MaxPlayersText;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> FewerPlayersButton;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> MorePlayersButton;

	/** Teams (only shown when the lobby has teams): MyTeamText + PrevTeamButton / NextTeamButton, TeamCountsText, AutoBalanceButton (host). */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> MyTeamText;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> PrevTeamButton;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> NextTeamButton;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TeamCountsText;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> AutoBalanceButton;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steam Lobbies")
	FText StartButtonLabel = NSLOCTEXT("SteamLobbiesUI", "StartButton", "Start match");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steam Lobbies")
	FText CancelCountdownLabel = NSLOCTEXT("SteamLobbiesUI", "CancelCountdown", "Cancel");

private:
	UFUNCTION()
	void HandlePrevMapClicked();

	UFUNCTION()
	void HandleNextMapClicked();

	UFUNCTION()
	void HandlePrevModeClicked();

	UFUNCTION()
	void HandleNextModeClicked();

	UFUNCTION()
	void HandleFewerPlayersClicked();

	UFUNCTION()
	void HandleMorePlayersClicked();

	UFUNCTION()
	void HandleCountdownTick(int32 SecondsLeft);

	UFUNCTION()
	void HandleCountdownCancelled(const FString& Reason);

	UFUNCTION()
	void HandleSteamOnlineChanged(bool bOnline, const FString& Reason);

	UFUNCTION()
	void HandlePrevTeamClicked();

	UFUNCTION()
	void HandleNextTeamClicked();

	UFUNCTION()
	void HandleAutoBalanceClicked();

	/** Built-in layout's team row, hidden when the lobby has no teams. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> TeamGroup;

	/** Built-in layout's mode label + picker, hidden when the lobby has no mode. */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> ModeGroup;

	/** Layout used when no Widget Blueprint provides one. */
	void BuildDefaultLayout();

	UFUNCTION()
	void HandleReadyClicked();

	UFUNCTION()
	void HandleStartClicked();

	UFUNCTION()
	void HandleInviteClicked();

	UFUNCTION()
	void HandleLeaveClicked();

	UFUNCTION()
	void HandleCopyLobbyIdClicked();

	UFUNCTION()
	void HandleChatSendClicked();

	UFUNCTION()
	void HandleChatCommitted(const FText& Text, ETextCommit::Type CommitMethod);

	UFUNCTION()
	void HandleChatMessage(const FSteamLobbyChatMessage& Message);

	void SendChat();

	void ResetCopyIcon();

	void RefreshLobby();
	ASteamLobbyPlayerState* GetLocalLobbyPlayerState() const;
	ASteamLobbyGameMode* GetLobbyGameMode() const;

	/** Player states the rows were built for, to rebuild only when someone joins or leaves. */
	TArray<TWeakObjectPtr<APlayerState>> ShownPlayers;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USteamLobbyPlayerRowWidget>> PlayerRows;

	FTimerHandle RefreshTimer;
	FTimerHandle CopyFeedbackTimer;

	/** Built-in layout's copy icon (hidden while "Copied" shows). */
	UPROPERTY(Transient)
	TObjectPtr<UWidget> CopyIconWidget;
	FText CopyButtonOriginalText;
	FSlateColor CopyButtonOriginalColor;
	ESlateVisibility CopyButtonOriginalVisibility = ESlateVisibility::Visible;
	bool bShowingCopied = false;
	/** The "wrong game mode on the lobby map" hint was shown. */
	bool bWarnedWrongGameMode = false;
};
