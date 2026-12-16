#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Types/SlateEnums.h"
#include "SteamLobbyTypes.h"
#include "SteamChatOverlayWidget.generated.h"

class UEditableTextBox;
class UPanelWidget;
class UTextBlock;

/**
 * In-match chat at the bottom of the screen: new messages show for a few seconds then fade; Enter opens
 * the chat line (Escape or Enter on an empty line closes it). Shown during the match by the subsystem.
 * Builds its own layout; to restyle, make a WBP from this class with: MessageList (Vertical Box or any panel),
 * InputRow (any widget, shown while typing) and ChatInput (Editable Text Box inside it).
 */
UCLASS()
class STEAMLOBBIES_API USteamChatOverlayWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Shows the chat line and gives it the keyboard (the game gets no input meanwhile). */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void BeginTyping();

	/** Hides the chat line; bRestoreGameInput gives the game its input back. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void EndTyping(bool bRestoreGameInput = true);

	UFUNCTION(BlueprintPure, Category = "Steam Lobbies")
	bool IsTyping() const { return bTyping; }

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual void NativeOnAddedToFocusPath(const FFocusEvent& InFocusEvent) override;

	/** Seconds a message stays fully visible, then FadeSeconds to fade out. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steam Lobbies")
	float VisibleSeconds = 7.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steam Lobbies")
	float FadeSeconds = 1.f;

	/** Messages kept in the list (all of them show while typing). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Steam Lobbies", meta = (ClampMin = "1"))
	int32 MaxLines = 8;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UPanelWidget> MessageList;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UWidget> InputRow;

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UEditableTextBox> ChatInput;

private:
	UFUNCTION()
	void HandleChatMessage(const FSteamLobbyChatMessage& Message);

	UFUNCTION()
	void HandleChatCommitted(const FText& Text, ETextCommit::Type CommitMethod);

	struct FLine
	{
		TWeakObjectPtr<UWidget> Widget;
		double Time = 0.0;
	};
	TArray<FLine> Lines;
	bool bTyping = false;
};
