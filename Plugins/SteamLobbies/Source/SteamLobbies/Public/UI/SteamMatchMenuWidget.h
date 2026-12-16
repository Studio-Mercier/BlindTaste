#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Engine/TimerHandle.h"
#include "Types/SlateEnums.h"
#include "SteamLobbyTypes.h"
#include "SteamMatchMenuWidget.generated.h"

class APlayerState;
class UButton;
class UEditableTextBox;
class UPanelWidget;
class UScrollBox;
class UTextBlock;
class USteamLobbyPlayerRowWidget;

/**
 * Menu shown with Escape (or the gamepad's Menu button) during the match. The game keeps running.
 * Builds its own layout; to restyle, make a WBP from this class with any of:
 *   ResumeButton, ReturnToLobbyButton (host only), LeaveButton (Button), LeaveButtonText, TitleText, StatusText (Text),
 *   PlayerList (any panel, filled with Player Row Class: avatar, name, ping, Mute, Kick for the host),
 *   ChatList (Scroll Box), ChatInput (Editable Text Box), ChatSendButton (Button)
 */
UCLASS()
class STEAMLOBBIES_API USteamMatchMenuWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	USteamMatchMenuWidget(const FObjectInitializer& ObjectInitializer);

	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void Resume();

	/** Host only: ends the match and takes everyone back to the lobby screen. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void ReturnToLobby();

	/** Leaves the lobby and goes to the main menu. When the host leaves, the match ends for everyone. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void LeaveMatch();

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	/** Widget created for each player in the match. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steam Lobbies")
	TSubclassOf<USteamLobbyPlayerRowWidget> PlayerRowClass;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> ResumeButton;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> ReturnToLobbyButton;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> LeaveButton;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> LeaveButtonText;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> TitleText;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> StatusText;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UPanelWidget> PlayerList;

	/** Lobby chat, the same as on the lobby screen (the Steam lobby stays open during the match). */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UScrollBox> ChatList;

	/** Enter sends. */
	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UEditableTextBox> ChatInput;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UButton> ChatSendButton;

private:
	void BuildDefaultLayout();
	void RefreshPlayers();
	void SendChat();

	UFUNCTION()
	void HandleResumeClicked();

	UFUNCTION()
	void HandleReturnToLobbyClicked();

	UFUNCTION()
	void HandleLeaveClicked();

	UFUNCTION()
	void HandleChatSendClicked();

	UFUNCTION()
	void HandleChatCommitted(const FText& Text, ETextCommit::Type CommitMethod);

	UFUNCTION()
	void HandleChatMessage(const FSteamLobbyChatMessage& Message);

	TArray<TWeakObjectPtr<APlayerState>> ShownPlayers;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USteamLobbyPlayerRowWidget>> PlayerRows;

	FTimerHandle RefreshTimer;
};
