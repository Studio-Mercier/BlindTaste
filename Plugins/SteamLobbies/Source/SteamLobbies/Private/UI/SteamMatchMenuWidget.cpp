#include "UI/SteamMatchMenuWidget.h"
#include "UI/SteamLobbyPlayerRowWidget.h"
#include "SteamLobbySubsystem.h"
#include "GameFramework/PlayerController.h"
#include "SteamLobbySettings.h"
#include "Components/Button.h"
#include "Components/EditableTextBox.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "SteamLobbyUIBuilder.h"

#define LOCTEXT_NAMESPACE "SteamLobbiesUI"

USteamMatchMenuWidget::USteamMatchMenuWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PlayerRowClass = USteamLobbyPlayerRowWidget::StaticClass();
}

void USteamMatchMenuWidget::BuildDefaultLayout()
{
	using namespace SteamLobbyUI;
	UWidgetTree* Tree = WidgetTree;

	// Dimmed game behind a centered panel: players on the left, chat on the right, buttons below.
	UOverlay* Root = Tree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("Root"));
	Tree->RootWidget = Root;
	UOverlaySlot* DimSlot = Root->AddChildToOverlay(MakeBorder(Tree, FLinearColor(0.f, 0.f, 0.f, 0.6f), FMargin(0.f)));
	DimSlot->SetHorizontalAlignment(HAlign_Fill);
	DimSlot->SetVerticalAlignment(VAlign_Fill);

	USizeBox* Size = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	Size->SetWidthOverride(1000.f);
	Size->SetHeightOverride(560.f);
	UOverlaySlot* PanelSlot = Root->AddChildToOverlay(Size);
	PanelSlot->SetHorizontalAlignment(HAlign_Center);
	PanelSlot->SetVerticalAlignment(VAlign_Center);

	UVerticalBox* Content = Tree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Size->SetContent(MakeBorder(Tree, Panel, FMargin(28.f, 24.f), Content));

	TitleText = MakeText(Tree, FText::GetEmpty(), 26, Text, TEXT("TitleText"));
	AddRow(Content, TitleText, FMargin(0.f, 0.f, 0.f, 16.f));

	UHorizontalBox* Columns = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());

	UVerticalBox* PlayersColumn = Tree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	AddRow(PlayersColumn, MakeText(Tree, LOCTEXT("PlayersHeader", "Players"), 19), FMargin(0.f, 0.f, 0.f, 8.f));
	UScrollBox* Players = Tree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("PlayerList"));
	PlayerList = Players;
	AddRow(PlayersColumn, MakeBorder(Tree, Background, FMargin(8.f), Players), FMargin(0.f), true);
	UHorizontalBoxSlot* PlayersSlot = Columns->AddChildToHorizontalBox(PlayersColumn);
	PlayersSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	PlayersSlot->SetPadding(FMargin(0.f, 0.f, 18.f, 0.f));

	UVerticalBox* ChatColumn = Tree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	AddRow(ChatColumn, MakeText(Tree, LOCTEXT("ChatHeader", "Chat"), 19), FMargin(0.f, 0.f, 0.f, 8.f));
	ChatList = Tree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("ChatList"));
	AddRow(ChatColumn, MakeBorder(Tree, Background, FMargin(10.f, 8.f), ChatList), FMargin(0.f, 0.f, 0.f, 8.f), true);
	UHorizontalBox* ChatInputRow = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	ChatInput = MakeInput(Tree, LOCTEXT("ChatHint", "Say something... (Enter to send)"), TEXT("ChatInput"));
	AddColumn(ChatInputRow, ChatInput, FMargin(0.f, 0.f, 8.f, 0.f), true);
	ChatSendButton = MakeButton(Tree, LOCTEXT("SendButton", "Send"), TEXT("ChatSendButton"));
	AddColumn(ChatInputRow, ChatSendButton, FMargin(0.f));
	AddRow(ChatColumn, ChatInputRow, FMargin(0.f));
	UHorizontalBoxSlot* ChatSlot = Columns->AddChildToHorizontalBox(ChatColumn);
	FSlateChildSize ChatSize(ESlateSizeRule::Fill);
	ChatSize.Value = 0.8f;
	ChatSlot->SetSize(ChatSize);

	AddRow(Content, Columns, FMargin(0.f, 0.f, 0.f, 16.f), true);

	UHorizontalBox* Buttons = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	ResumeButton = MakeButton(Tree, LOCTEXT("Resume", "Resume"), TEXT("ResumeButton"), nullptr, Accent);
	AddColumn(Buttons, MinWidth(Tree, ResumeButton, 140.f));
	ReturnToLobbyButton = MakeButton(Tree, LOCTEXT("BackToLobby", "End match - back to lobby"), TEXT("ReturnToLobbyButton"));
	AddColumn(Buttons, ReturnToLobbyButton);
	AddColumn(Buttons, MakeSpacer(Tree, 1.f, 1.f), FMargin(0.f), true);
	UTextBlock* LeaveLabel = nullptr;
	LeaveButton = MakeButton(Tree, FText::GetEmpty(), TEXT("LeaveButton"), &LeaveLabel, ErrorColor * FLinearColor(0.45f, 0.45f, 0.45f, 1.f));
	LeaveButtonText = LeaveLabel;
	AddColumn(Buttons, LeaveButton, FMargin(0.f));
	AddRow(Content, Buttons, FMargin(0.f, 0.f, 0.f, 10.f));

	StatusText = MakeText(Tree, LOCTEXT("EscHint", "Esc to close"), 13, Muted, TEXT("StatusText"));
	AddRow(Content, StatusText, FMargin(0.f));
}

void USteamMatchMenuWidget::NativeOnInitialized()
{
	// No Widget Blueprint: the layout drawn in code, unless Use Default UI is off.
	if (!WidgetTree->RootWidget && SteamLobbyUI::UsesDefaultUI())
	{
		BuildDefaultLayout();
	}
	Super::NativeOnInitialized();

	// WBPs: the label inside the button works even when it isn't named <Button>Text.
	SteamLobbyUI::FindButtonLabel(LeaveButton, LeaveButtonText);

	if (SteamLobbyUI::IsClickFree(ResumeButton))
	{
		ResumeButton->OnClicked.AddDynamic(this, &USteamMatchMenuWidget::HandleResumeClicked);
	}
	if (SteamLobbyUI::IsClickFree(ReturnToLobbyButton))
	{
		ReturnToLobbyButton->OnClicked.AddDynamic(this, &USteamMatchMenuWidget::HandleReturnToLobbyClicked);
	}
	if (SteamLobbyUI::IsClickFree(LeaveButton))
	{
		LeaveButton->OnClicked.AddDynamic(this, &USteamMatchMenuWidget::HandleLeaveClicked);
	}
	if (SteamLobbyUI::IsClickFree(ChatSendButton))
	{
		ChatSendButton->OnClicked.AddDynamic(this, &USteamMatchMenuWidget::HandleChatSendClicked);
	}
	if (ChatInput)
	{
		ChatInput->OnTextCommitted.AddDynamic(this, &USteamMatchMenuWidget::HandleChatCommitted);
	}
}

void USteamMatchMenuWidget::NativeConstruct()
{
	Super::NativeConstruct();
	USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this);
	const bool bIsHost = Lobbies && Lobbies->IsLobbyOwner();
	if (TitleText && Lobbies)
	{
		TitleText->SetText(FText::FromString(Lobbies->GetCurrentLobbyName()));
	}
	if (ReturnToLobbyButton)
	{
		ReturnToLobbyButton->SetVisibility(bIsHost ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (LeaveButtonText)
	{
		const bool bMigration = GetDefault<USteamLobbySettings>()->bHostMigration && Lobbies && Lobbies->GetLobbyMembers().Num() > 1;
		LeaveButtonText->SetText(!bIsHost ? LOCTEXT("LeaveClient", "Leave match")
			: (bMigration ? LOCTEXT("LeaveHostMigrate", "Leave (another player becomes host)") : LOCTEXT("LeaveHost", "Leave (ends the match for everyone)")));
	}

	// Chat so far (lobby and match), then live messages.
	if (Lobbies)
	{
		for (const FSteamLobbyChatMessage& Message : Lobbies->GetChatHistory())
		{
			HandleChatMessage(Message);
		}
		Lobbies->OnChatMessage.AddUniqueDynamic(this, &USteamMatchMenuWidget::HandleChatMessage);
	}

	// Pings and joins change while the menu is open.
	RefreshPlayers();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(RefreshTimer, this, &USteamMatchMenuWidget::RefreshPlayers, 0.5f, true);
	}
}

void USteamMatchMenuWidget::NativeDestruct()
{
	if (USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this))
	{
		Lobbies->OnChatMessage.RemoveDynamic(this, &USteamMatchMenuWidget::HandleChatMessage);
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RefreshTimer);
	}
	Super::NativeDestruct();
}

void USteamMatchMenuWidget::RefreshPlayers()
{
	USteamLobbyPlayerRowWidget::SyncPlayerRows(this, PlayerList, PlayerRowClass, ShownPlayers, PlayerRows);
}

void USteamMatchMenuWidget::Resume()
{
	USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this);
	if (Lobbies && Lobbies->IsMatchMenuOpen())
	{
		Lobbies->SetMatchMenuOpen(false);
		return;
	}
	// A menu the game opened itself: close it and give the game its input back.
	RemoveFromParent();
	if (APlayerController* PlayerController = GetOwningPlayer())
	{
		PlayerController->SetInputMode(FInputModeGameOnly());
	}
}

void USteamMatchMenuWidget::ReturnToLobby()
{
	USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this);
	if (Lobbies && !Lobbies->ReturnToLobby() && StatusText)
	{
		StatusText->SetText(LOCTEXT("ReturnFailed", "Could not go back to the lobby."));
		StatusText->SetColorAndOpacity(FSlateColor(SteamLobbyUI::ErrorColor));
	}
}

void USteamMatchMenuWidget::LeaveMatch()
{
	if (USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this))
	{
		Lobbies->LeaveLobby(true);
	}
}

void USteamMatchMenuWidget::SendChat()
{
	USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this);
	if (!ChatInput || !Lobbies)
	{
		return;
	}
	if (Lobbies->SendChatMessage(ChatInput->GetText().ToString()))
	{
		ChatInput->SetText(FText::GetEmpty());
	}
	ChatInput->SetKeyboardFocus(); // keep typing
}

void USteamMatchMenuWidget::HandleChatMessage(const FSteamLobbyChatMessage& Message)
{
	const USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this);
	SteamLobbyUI::AddChatLine(WidgetTree, ChatList, Message, Lobbies && Message.SenderSteamId == Lobbies->GetLocalSteamId());
}

void USteamMatchMenuWidget::HandleChatSendClicked()
{
	SendChat();
}

void USteamMatchMenuWidget::HandleChatCommitted(const FText& Text, ETextCommit::Type CommitMethod)
{
	if (CommitMethod == ETextCommit::OnEnter)
	{
		SendChat();
	}
}

void USteamMatchMenuWidget::HandleResumeClicked()
{
	Resume();
}

void USteamMatchMenuWidget::HandleReturnToLobbyClicked()
{
	ReturnToLobby();
}

void USteamMatchMenuWidget::HandleLeaveClicked()
{
	LeaveMatch();
}

#undef LOCTEXT_NAMESPACE
