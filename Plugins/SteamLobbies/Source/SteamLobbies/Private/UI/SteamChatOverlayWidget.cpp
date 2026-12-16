#include "UI/SteamChatOverlayWidget.h"
#include "SteamLobbySubsystem.h"
#include "Components/EditableTextBox.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "GameFramework/PlayerController.h"
#include "SteamLobbyUIBuilder.h"

#define LOCTEXT_NAMESPACE "SteamLobbiesUI"

void USteamChatOverlayWidget::NativeOnInitialized()
{
	// No Widget Blueprint: the layout drawn in code, unless Use Default UI is off.
	if (!WidgetTree->RootWidget && SteamLobbyUI::UsesDefaultUI())
	{
		// Default layout: bottom left, above where games usually put their HUD.
		using namespace SteamLobbyUI;
		UWidgetTree* Tree = WidgetTree;
		UOverlay* Root = Tree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("Root"));
		Tree->RootWidget = Root;

		USizeBox* Size = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		Size->SetWidthOverride(560.f);
		UOverlaySlot* SizeSlot = Root->AddChildToOverlay(Size);
		SizeSlot->SetHorizontalAlignment(HAlign_Left);
		SizeSlot->SetVerticalAlignment(VAlign_Bottom);
		SizeSlot->SetPadding(FMargin(24.f, 0.f, 0.f, 140.f));

		UVerticalBox* Column = Tree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		Size->SetContent(Column);
		UVerticalBox* List = Tree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("MessageList"));
		MessageList = List;
		AddRow(Column, List, FMargin(0.f, 0.f, 0.f, 6.f));

		UHorizontalBox* InputLine = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		AddColumn(InputLine, MakeText(Tree, LOCTEXT("SayLabel", "Say:"), 15, Muted), FMargin(0.f, 0.f, 8.f, 0.f));
		ChatInput = MakeInput(Tree, LOCTEXT("OverlayChatHint", "Enter to send, Esc to cancel"), TEXT("ChatInput"));
		AddColumn(InputLine, ChatInput, FMargin(0.f), true);
		InputRow = MakeBorder(Tree, FLinearColor(0.f, 0.f, 0.f, 0.6f), FMargin(8.f, 6.f), InputLine);
		AddRow(Column, InputRow, FMargin(0.f));
	}
	Super::NativeOnInitialized();

	// Only the chat line takes clicks, and only while typing.
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	if (MessageList)
	{
		MessageList->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	if (InputRow)
	{
		InputRow->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (ChatInput)
	{
		ChatInput->OnTextCommitted.AddDynamic(this, &USteamChatOverlayWidget::HandleChatCommitted);
	}
}

void USteamChatOverlayWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this))
	{
		Lobbies->OnChatMessage.AddUniqueDynamic(this, &USteamChatOverlayWidget::HandleChatMessage);
	}
}

void USteamChatOverlayWidget::NativeDestruct()
{
	if (USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this))
	{
		Lobbies->OnChatMessage.RemoveDynamic(this, &USteamChatOverlayWidget::HandleChatMessage);
	}
	Super::NativeDestruct();
}

void USteamChatOverlayWidget::HandleChatMessage(const FSteamLobbyChatMessage& Message)
{
	if (!MessageList)
	{
		return;
	}
	const USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this);
	const bool bOwnMessage = Lobbies && Message.SenderSteamId == Lobbies->GetLocalSteamId();
	const FText LineText = Message.bIsSystem
		? FText::FromString(Message.Message)
		: FText::Format(LOCTEXT("OverlayChatLine", "{0}: {1}"), FText::FromString(Message.SenderName), FText::FromString(Message.Message));
	UTextBlock* Text = SteamLobbyUI::MakeText(WidgetTree, LineText, 15,
		Message.bIsSystem ? SteamLobbyUI::Muted : (bOwnMessage ? SteamLobbyUI::Accent : SteamLobbyUI::Text));
	Text->SetAutoWrapText(true);
	Text->SetShadowOffset(FVector2D(1.f, 1.f));
	Text->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.8f));
	UWidget* Line = SteamLobbyUI::MakeBorder(WidgetTree, FLinearColor(0.f, 0.f, 0.f, 0.35f), FMargin(8.f, 3.f), Text);
	MessageList->AddChild(Line);
	Lines.Add({ Line, FPlatformTime::Seconds() });

	while (Lines.Num() > MaxLines)
	{
		if (UWidget* Oldest = Lines[0].Widget.Get())
		{
			Oldest->RemoveFromParent();
		}
		Lines.RemoveAt(0);
	}
}

void USteamChatOverlayWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	// New lines show, then fade; while typing, every kept line shows.
	const double Now = FPlatformTime::Seconds();
	for (const FLine& Line : Lines)
	{
		UWidget* Widget = Line.Widget.Get();
		if (!Widget)
		{
			continue;
		}
		const double Age = Now - Line.Time;
		const float Opacity = bTyping ? 1.f : FMath::Clamp(1.f - (float)(Age - VisibleSeconds) / FMath::Max(FadeSeconds, 0.01f), 0.f, 1.f);
		Widget->SetRenderOpacity(Opacity);
		Widget->SetVisibility(Opacity > 0.f ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
}

void USteamChatOverlayWidget::NativeOnAddedToFocusPath(const FFocusEvent& InFocusEvent)
{
	Super::NativeOnAddedToFocusPath(InFocusEvent);
	// Clicking the chat line opens it, like Enter. Focus set by code (HUD, input mode) doesn't
	if (InFocusEvent.GetCause() == EFocusCause::Mouse)
	{
		BeginTyping();
	}
}

void USteamChatOverlayWidget::BeginTyping()
{
	APlayerController* PlayerController = GetOwningPlayer();
	if (bTyping || !ChatInput || !PlayerController)
	{
		return;
	}
	bTyping = true;
	if (InputRow)
	{
		InputRow->SetVisibility(ESlateVisibility::Visible);
	}
	ChatInput->SetText(FText::GetEmpty());

	FInputModeUIOnly InputMode;
	InputMode.SetWidgetToFocus(ChatInput->TakeWidget());
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	PlayerController->SetInputMode(InputMode);
	ChatInput->SetKeyboardFocus();
}

void USteamChatOverlayWidget::EndTyping(bool bRestoreGameInput)
{
	if (!bTyping)
	{
		return;
	}
	bTyping = false;
	if (InputRow)
	{
		InputRow->SetVisibility(ESlateVisibility::Collapsed);
	}
	// Lines that already faded stay hidden; the rest keep fading from where they are.
	APlayerController* PlayerController = GetOwningPlayer();
	if (bRestoreGameInput && PlayerController)
	{
		PlayerController->SetInputMode(FInputModeGameOnly());
	}
}

void USteamChatOverlayWidget::HandleChatCommitted(const FText& Text, ETextCommit::Type CommitMethod)
{
	if (CommitMethod != ETextCommit::OnEnter || !bTyping)
	{
		return;
	}
	if (USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this))
	{
		Lobbies->SendChatMessage(Text.ToString()); // empty: nothing sent, the line just closes
	}
	EndTyping(true);
}

#undef LOCTEXT_NAMESPACE
