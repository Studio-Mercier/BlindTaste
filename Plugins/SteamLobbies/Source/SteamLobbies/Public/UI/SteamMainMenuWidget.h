#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Engine/TimerHandle.h"
#include "Types/SlateEnums.h"
#include "SteamLobbyTypes.h"
#include "SteamMainMenuWidget.generated.h"

class UButton;
class UCheckBox;
class UEditableTextBox;
class UPanelWidget;
class USpinBox;
class UTextBlock;
class USteamLobbyRowWidget;
class USteamLobbySubsystem;

/**
 * Main menu: host a lobby, browse lobbies, join one. Works as is: without a Widget Blueprint it
 * builds its own layout. To restyle it, make a WBP from this class and name your widgets:
 *   HostButton, RefreshButton (Button), LobbyList (any panel, filled with Lobby Row Class)
 *   StatusText (Text), LobbyNameInput (Editable Text Box), MaxPlayersInput (Spin Box),
 *   FriendsOnlyCheckBox (Check Box), JoinIdInput (Editable Text Box) + JoinIdButton (Button), QuitButton (Button),
 *   QuickPlayButton (Button), DistanceButton (Button) + DistanceButtonText (Text), HideFullCheckBox, SortByPingCheckBox (Check Box),
 *   LobbyPasswordInput (Editable Text Box), PasswordPrompt (any widget) with PasswordPromptText, JoinPasswordInput, JoinPasswordButton, CancelPasswordButton
 */
UCLASS()
class STEAMLOBBIES_API USteamMainMenuWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	USteamMainMenuWidget(const FObjectInitializer& ObjectInitializer);

	/** Creates a lobby with the name, max players and visibility from the inputs, then opens the lobby map. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void HostLobby();

	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void RefreshLobbies();

	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void JoinLobby(const FString& LobbyId);

	/** Joins a lobby that has a password. JoinLobby asks for it (password prompt) when the lobby needs one. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void JoinLobbyWithPassword(const FString& LobbyId, const FString& Password);

	/** Joins the best open lobby, or hosts one with the host inputs when none fits. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void QuickPlay();

	/** Search options (the list refreshes). */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void SetSearchDistance(ESteamLobbyDistance Distance);

	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void SetHideFullLobbies(bool bHide);

	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void SetSortByPing(bool bSort);

	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void SetStatus(const FText& Text, bool bIsError = false);

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	bool IsBusy() const { return bBusy; }

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	/** Fired with every status message, e.g. to play an animation or show a popup for errors. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Steam Lobbies")
	void OnStatusChanged(const FText& Text, bool bIsError);

	/** Fired when a create, search or join starts or ends (buttons are disabled meanwhile). */
	UFUNCTION(BlueprintImplementableEvent, Category = "Steam Lobbies")
	void OnBusyChanged(bool bIsBusy);

	/** Widget created for each lobby found. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steam Lobbies")
	TSubclassOf<USteamLobbyRowWidget> LobbyRowClass;

	/** Search for lobbies when the menu opens. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steam Lobbies")
	bool bRefreshOnOpen = true;

	/** Refresh the list quietly every this many seconds (rows update in place). 0 = only with the Refresh button. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steam Lobbies", meta = (ClampMin = "0"))
	float AutoRefreshSeconds = 5.f;

	/** Max players when there is no MaxPlayersInput. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steam Lobbies", meta = (ClampMin = "1", ClampMax = "250"))
	int32 DefaultMaxPlayers = 4;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steam Lobbies")
	FSteamLobbySearchSettings SearchSettings;

	/** Lowest ping first (unknown ping last). Off: Steam's order (nearest region first). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steam Lobbies")
	bool bSortByPing = true;

	/** Quick Play skips lobbies above this ping. 0 = any. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steam Lobbies", meta = (ClampMin = "0"))
	int32 QuickPlayMaxPingMs = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> QuickPlayButton;

	/** Shown after losing the connection during a match (Can Rejoin): goes back into it. RejoinButtonText names the lobby. */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> RejoinButton;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> RejoinButtonText;

	/** Cycles the search distance (Close / Default / Far / Worldwide); its text is DistanceButtonText. */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> DistanceButton;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> DistanceButtonText;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UCheckBox> HideFullCheckBox;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UCheckBox> SortByPingCheckBox;

	/** Optional password when hosting. */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UEditableTextBox> LobbyPasswordInput;

	/** Shown when joining a lobby that needs a password: PasswordPromptText, JoinPasswordInput, JoinPasswordButton, CancelPasswordButton. */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UWidget> PasswordPrompt;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> PasswordPromptText;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UEditableTextBox> JoinPasswordInput;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> JoinPasswordButton;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> CancelPasswordButton;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> HostButton;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> RefreshButton;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UPanelWidget> LobbyList;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> StatusText;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UEditableTextBox> LobbyNameInput;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<USpinBox> MaxPlayersInput;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UCheckBox> FriendsOnlyCheckBox;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UEditableTextBox> JoinIdInput;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> JoinIdButton;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> QuitButton;

private:
	UFUNCTION()
	void HandleHostClicked();

	UFUNCTION()
	void HandleRefreshClicked();

	UFUNCTION()
	void HandleJoinIdClicked();

	UFUNCTION()
	void HandleQuitClicked();

	UFUNCTION()
	void HandleFewerPlayersClicked();

	UFUNCTION()
	void HandleMorePlayersClicked();

	UFUNCTION()
	void HandleLobbyError(const FString& Error);

	UFUNCTION()
	void HandleInviteAccepted(const FString& LobbyId);

	UFUNCTION()
	void HandleQuickPlayClicked();

	UFUNCTION()
	void HandleRejoinClicked();

	/** Steam lost / got back its servers: greys out or re-enables everything online, says why. */
	UFUNCTION()
	void HandleSteamOnlineChanged(bool bOnline, const FString& Reason);
	bool bSteamOnline = true;

	void UpdateRejoinButton();

	UFUNCTION()
	void HandleDistanceClicked();

	UFUNCTION()
	void HandleHideFullChanged(bool bIsChecked);

	UFUNCTION()
	void HandleSortByPingChanged(bool bIsChecked);

	UFUNCTION()
	void HandleJoinStageChanged(ESteamLobbyJoinStage Stage);

	UFUNCTION()
	void HandleJoinPasswordClicked();

	UFUNCTION()
	void HandleCancelPasswordClicked();

	UFUNCTION()
	void HandleJoinPasswordCommitted(const FText& Text, ETextCommit::Type CommitMethod);

	/** Shows the password prompt for this lobby (or hides it with an empty ID). */
	void ShowPasswordPrompt(const FString& LobbyId);
	FString PromptLobbyId;

	void SetBusy(bool bInBusy);
	FSteamLobbyCreateSettings MakeCreateSettings() const;
	void UpdateSearchOptionWidgets();
	/** Last search results, kept to re-sort without searching again. */
	TArray<FSteamLobbyResult> LastResults;
	USteamLobbySubsystem* GetLobbies() const;

	/** Layout used when no Widget Blueprint provides one. */
	void BuildDefaultLayout();
	void SetMaxPlayersValue(int32 Value);

	/** bQuiet: auto-refresh, no busy state or status message. */
	void SearchLobbies(bool bQuiet);
	void ShowLobbies(const TArray<FSteamLobbyResult>& Results);
	void AutoRefresh();

	/** Rows by lobby ID, so a refresh updates them instead of rebuilding the list. */
	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<USteamLobbyRowWidget>> RowsByLobbyId;
	FTimerHandle AutoRefreshTimer;
	bool bSearching = false;

	/** The WBP handles RefreshButton's On Clicked itself: it owns the lobby list, the C++ never searches. */
	bool bWidgetOwnsLobbyList = false;

	/** Built-in layout's "- 4 +" player count (a WBP can use MaxPlayersInput instead). */
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> MaxPlayersValueText;
	int32 MaxPlayersValue = 4;

	bool bBusy = false;
};
