#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "SteamLoadingWidget.generated.h"

class UTextBlock;

/**
 * Loading overlay shown while joining (entering, waiting for the host, connecting) and during host
 * migrations. Set as Loading Widget Class, it's also the map-load screen ("Loading <map>..."); the game
 * thread is blocked during a map load, so the widget is drawn but its tick and animations wait.
 * Builds its own layout; to restyle, make a WBP from this class with: LoadingText (Text).
 */
UCLASS()
class STEAMLOBBIES_API USteamLoadingWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Shows this text now (also fires On Loading Text Changed). The overlay keeps it in sync with Get Loading Text by itself. */
	UFUNCTION(BlueprintCallable, Category = "Steam Lobbies")
	void SetLoadingText(const FText& Text);

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	/** Fires when the text changes (the subsystem's Get Loading Text), for custom visuals. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Steam Lobbies")
	void OnLoadingTextChanged(const FText& Text);

	UPROPERTY(BlueprintReadOnly, Category = "Steam Lobbies", meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> LoadingText;

private:
	FText ShownText;
};
