#include "UI/SteamLobbyRowWidget.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Misc/PackageName.h"
#include "SteamLobbySubsystem.h"
#include "SteamLobbyUIBuilder.h"

#define LOCTEXT_NAMESPACE "SteamLobbiesUI"

void USteamLobbyRowWidget::NativeOnInitialized()
{
	// No Widget Blueprint: the layout drawn in code, unless Use Default UI is off.
	if (!WidgetTree->RootWidget && SteamLobbyUI::UsesDefaultUI())
	{
		// Default layout: [name ......... host   2 / 4   (Join)]
		using namespace SteamLobbyUI;
		UWidgetTree* Tree = WidgetTree;
		UHorizontalBox* Columns = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());

		LockIcon = MakeLockIcon(Tree, Muted, 14.f);
		LockIcon->SetVisibility(ESlateVisibility::Collapsed);
		AddColumn(Columns, LockIcon, FMargin(0.f, 0.f, 8.f, 0.f));
		LobbyNameText = MakeText(Tree, FText::GetEmpty(), 17, Text, TEXT("LobbyNameText"));
		AddColumn(Columns, LobbyNameText, FMargin(0.f, 0.f, 20.f, 0.f), true);
		MatchText = MakeText(Tree, FText::GetEmpty(), 14, Muted, TEXT("MatchText"));
		AddColumn(Columns, MatchText, FMargin(0.f, 0.f, 24.f, 0.f));
		HostNameText = MakeText(Tree, FText::GetEmpty(), 14, Muted, TEXT("HostNameText"));
		AddColumn(Columns, HostNameText, FMargin(0.f, 0.f, 24.f, 0.f));
		PingText = MakeText(Tree, FText::GetEmpty(), 14, Muted, TEXT("PingText"));
		PingText->SetJustification(ETextJustify::Right);
		AddColumn(Columns, MinWidth(Tree, PingText, 64.f), FMargin(0.f, 0.f, 20.f, 0.f));
		PlayerCountText = MakeText(Tree, FText::GetEmpty(), 15, Text, TEXT("PlayerCountText"));
		AddColumn(Columns, MinWidth(Tree, PlayerCountText, 60.f), FMargin(0.f, 0.f, 16.f, 0.f));
		JoinButton = MakeButton(Tree, LOCTEXT("Join", "Join"), TEXT("JoinButton"), nullptr, Accent);
		AddColumn(Columns, MinWidth(Tree, JoinButton, 100.f), FMargin(0.f));

		UBorder* RowBorder = MakeBorder(Tree, Row, FMargin(14.f, 8.f), Columns);
		UVerticalBox* Outer = Tree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Root"));
		AddRow(Outer, RowBorder, FMargin(0.f, 0.f, 0.f, 6.f));
		Tree->RootWidget = Outer;
	}
	Super::NativeOnInitialized();

	if (JoinButton)
	{
		// Always bound: HandleJoinClicked decides whether the C++ acts (see there).
		bWidgetHandlesJoin = !SteamLobbyUI::IsClickFree(JoinButton);
		JoinButton->OnClicked.AddDynamic(this, &USteamLobbyRowWidget::HandleJoinClicked);
	}
}

void USteamLobbyRowWidget::NativeConstruct()
{
	Super::NativeConstruct();
	// Lobby set on spawn (Create Widget's pin) arrives after initialization: fill the row now.
	if (!bLobbyApplied && !Lobby.LobbyId.IsEmpty())
	{
		SetLobby(Lobby);
	}
}

void USteamLobbyRowWidget::SetLobby(const FSteamLobbyResult& InLobby)
{
	Lobby = InLobby;
	bLobbyApplied = true;

	if (LobbyNameText)
	{
		LobbyNameText->SetText(FText::FromString(Lobby.Name.IsEmpty() ? Lobby.LobbyId : Lobby.Name));
	}
	if (HostNameText)
	{
		HostNameText->SetText(FText::FromString(Lobby.HostName));
	}
	if (MatchText)
	{
		TArray<FString> Parts;
		if (!Lobby.MatchMap.IsEmpty())
		{
			Parts.Add(FPackageName::GetShortName(Lobby.MatchMap));
		}
		if (!Lobby.MatchMode.IsEmpty())
		{
			Parts.Add(Lobby.MatchMode);
		}
		if (Lobby.bInMatch)
		{
			Parts.Add(LOCTEXT("InMatch", "in match").ToString());
		}
		MatchText->SetText(FText::FromString(FString::Join(Parts, TEXT(" - "))));
	}
	if (LockIcon)
	{
		LockIcon->SetVisibility(Lobby.bHasPassword ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		LockIcon->SetToolTipText(LOCTEXT("LockTooltip", "Needs a password"));
	}
	if (PlayerCountText)
	{
		PlayerCountText->SetText(FText::FromString(FString::Printf(TEXT("%d / %d"), Lobby.NumMembers, Lobby.MaxMembers)));
	}
	if (PingText)
	{
		if (Lobby.PingMs < 0)
		{
			PingText->SetText(LOCTEXT("PingUnknown", "? ms"));
			PingText->SetColorAndOpacity(FSlateColor(SteamLobbyUI::Muted));
		}
		else
		{
			PingText->SetText(FText::Format(LOCTEXT("PingMs", "{0} ms"), Lobby.PingMs));
			const FLinearColor PingColor = Lobby.PingMs < 80 ? SteamLobbyUI::ReadyColor
				: Lobby.PingMs < 150 ? FLinearColor(1.f, 0.8f, 0.25f) : SteamLobbyUI::ErrorColor;
			PingText->SetColorAndOpacity(FSlateColor(PingColor));
		}
	}
	if (JoinButton)
	{
		JoinButton->SetIsEnabled(Lobby.MaxMembers <= 0 || Lobby.NumMembers < Lobby.MaxMembers);
	}

	OnLobbySet(Lobby);
}

void USteamLobbyRowWidget::RequestJoin()
{
	if (Lobby.LobbyId.IsEmpty())
	{
		return;
	}
	if (OnJoinRequested.IsBound())
	{
		OnJoinRequested.Execute(Lobby.LobbyId); // the built-in main menu (password prompt, status line)
	}
	else if (OnJoinClicked.IsBound())
	{
		OnJoinClicked.Broadcast(Lobby);
	}
	else if (USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this))
	{
		Lobbies->JoinLobby(Lobby.LobbyId, nullptr);
	}
}

void USteamLobbyRowWidget::HandleJoinClicked()
{
	// A row made by the built-in main menu always joins through it: a WBP's own click logic (e.g. an event
	// dispatcher) has nobody listening on those rows. A row your own menu made, whose WBP handles the click
	// itself, is left to that logic so the join doesn't happen twice.
	if (OnJoinRequested.IsBound() || !bWidgetHandlesJoin)
	{
		RequestJoin();
	}
}

#undef LOCTEXT_NAMESPACE
