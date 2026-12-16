#include "UI/SteamLobbyWidget.h"
#include "UI/SteamLobbyPlayerRowWidget.h"
#include "SteamLobbyGameMode.h"
#include "SteamLobbyPlayerState.h"
#include "SteamLobbySettings.h"
#include "SteamLobbySubsystem.h"
#include "Misc/PackageName.h"
#include "Components/Button.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Components/ScrollBox.h"
#include "TimerManager.h"
#include "SteamLobbyUIBuilder.h"

#define LOCTEXT_NAMESPACE "SteamLobbiesUI"


USteamLobbyWidget::USteamLobbyWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PlayerRowClass = USteamLobbyPlayerRowWidget::StaticClass();
}

void USteamLobbyWidget::BuildDefaultLayout()
{
	using namespace SteamLobbyUI;
	UWidgetTree* Tree = WidgetTree;
	UVerticalBox* Content = MakeScreen(Tree, 1120.f, 700.f);

	LobbyNameText = MakeText(Tree, FText::GetEmpty(), 32, Text, TEXT("LobbyNameText"));
	AddRow(Content, LobbyNameText, FMargin(0.f, 0.f, 0.f, 4.f));

	UHorizontalBox* InfoRow = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	PlayerCountText = MakeText(Tree, FText::GetEmpty(), 15, Muted, TEXT("PlayerCountText"));
	AddColumn(InfoRow, PlayerCountText, FMargin(0.f, 0.f, 24.f, 0.f));
	LobbyIdText = MakeText(Tree, FText::GetEmpty(), 13, Muted, TEXT("LobbyIdText"));
	AddColumn(InfoRow, LobbyIdText, FMargin(0.f, 0.f, 6.f, 0.f));

	// Small icon button with the usual copy icon; shows "Copied" for a moment after a click.
	CopyLobbyIdButton = MakeButton(Tree, FText::GetEmpty(), TEXT("CopyLobbyIdButton"));
	FButtonStyle CopyStyle = CopyLobbyIdButton->GetStyle();
	CopyStyle.SetNormalPadding(FMargin(7.f, 4.f));
	CopyStyle.SetPressedPadding(FMargin(7.f, 5.f, 7.f, 3.f));
	CopyLobbyIdButton->SetStyle(CopyStyle);
	CopyLobbyIdButton->SetToolTipText(LOCTEXT("CopyLobbyIdTooltip", "Copy lobby ID"));

	UOverlay* CopyContent = Tree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	CopyIconWidget = MakeCopyIcon(Tree);
	UOverlaySlot* IconSlot = CopyContent->AddChildToOverlay(CopyIconWidget);
	IconSlot->SetHorizontalAlignment(HAlign_Center);
	IconSlot->SetVerticalAlignment(VAlign_Center);
	CopyLobbyIdButtonText = MakeText(Tree, FText::GetEmpty(), 12, ReadyColor, TEXT("CopyLobbyIdButtonText"));
	CopyLobbyIdButtonText->SetVisibility(ESlateVisibility::Collapsed);
	UOverlaySlot* TextSlot = CopyContent->AddChildToOverlay(CopyLobbyIdButtonText);
	TextSlot->SetHorizontalAlignment(HAlign_Center);
	TextSlot->SetVerticalAlignment(VAlign_Center);
	CopyLobbyIdButton->SetContent(CopyContent);
	AddColumn(InfoRow, CopyLobbyIdButton, FMargin(0.f));
	AddColumn(InfoRow, MakeSpacer(Tree, 1.f, 1.f), FMargin(0.f), true);
	AddRow(Content, InfoRow, FMargin(0.f, 0.f, 0.f, 14.f));

	// Match settings: "Map < name >   Mode < name >   Max players - 4 +" (arrows for the host only).
	UHorizontalBox* SettingsRow = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	auto AddPicker = [&](UHorizontalBox* PickerRow, const FText& Label, const FText& Prev, const FText& Next, FName PrevName, FName NextName, FName TextName,
		TObjectPtr<UButton>& OutPrev, TObjectPtr<UButton>& OutNext, TObjectPtr<UTextBlock>& OutText, float TextWidth)
	{
		AddColumn(PickerRow, MakeText(Tree, Label, 15, Muted), FMargin(0.f, 0.f, 8.f, 0.f));
		OutPrev = MakeButton(Tree, Prev, PrevName);
		AddColumn(PickerRow, OutPrev, FMargin(0.f, 0.f, 4.f, 0.f));
		OutText = MakeText(Tree, FText::GetEmpty(), 16, Text, TextName);
		OutText->SetJustification(ETextJustify::Center);
		AddColumn(PickerRow, MinWidth(Tree, OutText, TextWidth), FMargin(0.f, 0.f, 4.f, 0.f));
		OutNext = MakeButton(Tree, Next, NextName);
		AddColumn(PickerRow, OutNext, FMargin(0.f, 0.f, 24.f, 0.f));
	};
	AddPicker(SettingsRow, LOCTEXT("MapLabel", "Map"), LOCTEXT("Prev", "<"), LOCTEXT("Next", ">"), TEXT("PrevMapButton"), TEXT("NextMapButton"), TEXT("MatchMapText"),
		PrevMapButton, NextMapButton, MatchMapText, 150.f);
	UHorizontalBox* ModeBox = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddPicker(ModeBox, LOCTEXT("ModeLabel", "Mode"), LOCTEXT("Prev", "<"), LOCTEXT("Next", ">"), TEXT("PrevModeButton"), TEXT("NextModeButton"), TEXT("MatchModeText"),
		PrevModeButton, NextModeButton, MatchModeText, 120.f);
	ModeGroup = ModeBox;
	AddColumn(SettingsRow, ModeBox, FMargin(0.f));
	AddPicker(SettingsRow, LOCTEXT("MaxPlayersLabel", "Max players"), LOCTEXT("Fewer", "-"), LOCTEXT("More", "+"), TEXT("FewerPlayersButton"), TEXT("MorePlayersButton"), TEXT("MaxPlayersText"),
		FewerPlayersButton, MorePlayersButton, MaxPlayersText, 30.f);
	AddColumn(SettingsRow, MakeSpacer(Tree, 1.f, 1.f), FMargin(0.f), true);
	AddRow(Content, SettingsRow, FMargin(0.f, 0.f, 0.f, 10.f));

	// Teams (only when the lobby has some): "Team < Team 1 >   Team 1: 2/5   Team 2: 1/5   (Auto-balance)"
	UHorizontalBox* TeamRow = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddPicker(TeamRow, LOCTEXT("TeamLabel", "Team"), LOCTEXT("Prev", "<"), LOCTEXT("Next", ">"), TEXT("PrevTeamButton"), TEXT("NextTeamButton"), TEXT("MyTeamText"),
		PrevTeamButton, NextTeamButton, MyTeamText, 150.f);
	TeamCountsText = MakeText(Tree, FText::GetEmpty(), 15, Muted, TEXT("TeamCountsText"));
	AddColumn(TeamRow, TeamCountsText, FMargin(0.f, 0.f, 16.f, 0.f), true);
	AutoBalanceButton = MakeButton(Tree, LOCTEXT("AutoBalance", "Auto-balance"), TEXT("AutoBalanceButton"));
	AddColumn(TeamRow, AutoBalanceButton, FMargin(0.f));
	TeamGroup = TeamRow;
	AddRow(Content, TeamRow, FMargin(0.f, 0.f, 0.f, 20.f));

	// Players on the left, chat on the right.
	UHorizontalBox* Columns = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());

	UVerticalBox* PlayersColumn = Tree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	AddRow(PlayersColumn, MakeText(Tree, LOCTEXT("PlayersHeader", "Players"), 19), FMargin(0.f, 0.f, 0.f, 8.f));
	UScrollBox* List = Tree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("PlayerList"));
	PlayerList = List;
	AddRow(PlayersColumn, MakeBorder(Tree, Background, FMargin(8.f), List), FMargin(0.f), true);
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
	ChatSize.Value = 0.8f; // a bit narrower than the players column
	ChatSlot->SetSize(ChatSize);

	AddRow(Content, Columns, FMargin(0.f, 0.f, 0.f, 18.f), true);

	UHorizontalBox* Buttons = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UTextBlock* ReadyLabel = nullptr;
	ReadyButton = MakeButton(Tree, ReadyButtonLabel, TEXT("ReadyButton"), &ReadyLabel, ReadyColor * FLinearColor(0.55f, 0.55f, 0.55f, 1.f));
	ReadyButtonText = ReadyLabel;
	AddColumn(Buttons, MinWidth(Tree, ReadyButton, 150.f));
	UTextBlock* StartLabel = nullptr;
	StartButton = MakeButton(Tree, StartButtonLabel, TEXT("StartButton"), &StartLabel, Accent);
	StartButtonText = StartLabel;
	AddColumn(Buttons, MinWidth(Tree, StartButton, 150.f));
	InviteButton = MakeButton(Tree, LOCTEXT("InviteButton", "Invite friends"), TEXT("InviteButton"));
	AddColumn(Buttons, MinWidth(Tree, InviteButton, 150.f));
	AddColumn(Buttons, MakeSpacer(Tree, 1.f, 1.f), FMargin(0.f), true);
	LeaveButton = MakeButton(Tree, LOCTEXT("LeaveButton", "Leave"), TEXT("LeaveButton"));
	AddColumn(Buttons, MinWidth(Tree, LeaveButton, 120.f), FMargin(0.f));
	AddRow(Content, Buttons, FMargin(0.f, 0.f, 0.f, 12.f));

	StatusText = MakeText(Tree, FText::GetEmpty(), 15, Muted, TEXT("StatusText"));
	StatusText->SetAutoWrapText(true);
	AddRow(Content, StatusText, FMargin(0.f));
}

void USteamLobbyWidget::NativeOnInitialized()
{
	// No Widget Blueprint: the layout drawn in code, unless Use Default UI is off.
	if (!WidgetTree->RootWidget && SteamLobbyUI::UsesDefaultUI())
	{
		BuildDefaultLayout();
	}
	Super::NativeOnInitialized();

	// WBPs: the label inside the button works even when it isn't named <Button>Text.
	SteamLobbyUI::FindButtonLabel(ReadyButton, ReadyButtonText);
	SteamLobbyUI::FindButtonLabel(StartButton, StartButtonText);
	SteamLobbyUI::FindButtonLabel(CopyLobbyIdButton, CopyLobbyIdButtonText);

	if (SteamLobbyUI::IsClickFree(ReadyButton))
	{
		ReadyButton->OnClicked.AddDynamic(this, &USteamLobbyWidget::HandleReadyClicked);
	}
	if (SteamLobbyUI::IsClickFree(LeaveButton))
	{
		LeaveButton->OnClicked.AddDynamic(this, &USteamLobbyWidget::HandleLeaveClicked);
	}
	if (SteamLobbyUI::IsClickFree(StartButton))
	{
		StartButton->OnClicked.AddDynamic(this, &USteamLobbyWidget::HandleStartClicked);
	}
	if (SteamLobbyUI::IsClickFree(InviteButton))
	{
		InviteButton->OnClicked.AddDynamic(this, &USteamLobbyWidget::HandleInviteClicked);
	}
	if (SteamLobbyUI::IsClickFree(CopyLobbyIdButton))
	{
		CopyLobbyIdButton->OnClicked.AddDynamic(this, &USteamLobbyWidget::HandleCopyLobbyIdClicked);
	}
	if (SteamLobbyUI::IsClickFree(ChatSendButton))
	{
		ChatSendButton->OnClicked.AddDynamic(this, &USteamLobbyWidget::HandleChatSendClicked);
	}
	if (ChatInput)
	{
		ChatInput->OnTextCommitted.AddDynamic(this, &USteamLobbyWidget::HandleChatCommitted);
	}
	if (SteamLobbyUI::IsClickFree(PrevMapButton))
	{
		PrevMapButton->OnClicked.AddDynamic(this, &USteamLobbyWidget::HandlePrevMapClicked);
	}
	if (SteamLobbyUI::IsClickFree(NextMapButton))
	{
		NextMapButton->OnClicked.AddDynamic(this, &USteamLobbyWidget::HandleNextMapClicked);
	}
	if (SteamLobbyUI::IsClickFree(PrevModeButton))
	{
		PrevModeButton->OnClicked.AddDynamic(this, &USteamLobbyWidget::HandlePrevModeClicked);
	}
	if (SteamLobbyUI::IsClickFree(NextModeButton))
	{
		NextModeButton->OnClicked.AddDynamic(this, &USteamLobbyWidget::HandleNextModeClicked);
	}
	if (SteamLobbyUI::IsClickFree(FewerPlayersButton))
	{
		FewerPlayersButton->OnClicked.AddDynamic(this, &USteamLobbyWidget::HandleFewerPlayersClicked);
	}
	if (SteamLobbyUI::IsClickFree(MorePlayersButton))
	{
		MorePlayersButton->OnClicked.AddDynamic(this, &USteamLobbyWidget::HandleMorePlayersClicked);
	}
	if (SteamLobbyUI::IsClickFree(PrevTeamButton))
	{
		PrevTeamButton->OnClicked.AddDynamic(this, &USteamLobbyWidget::HandlePrevTeamClicked);
	}
	if (SteamLobbyUI::IsClickFree(NextTeamButton))
	{
		NextTeamButton->OnClicked.AddDynamic(this, &USteamLobbyWidget::HandleNextTeamClicked);
	}
	if (SteamLobbyUI::IsClickFree(AutoBalanceButton))
	{
		AutoBalanceButton->OnClicked.AddDynamic(this, &USteamLobbyWidget::HandleAutoBalanceClicked);
	}
}

void USteamLobbyWidget::NativeConstruct()
{
	Super::NativeConstruct();
	// Chat so far (since this player entered the lobby), then live messages.
	if (USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this))
	{
		for (const FSteamLobbyChatMessage& Message : Lobbies->GetChatHistory())
		{
			HandleChatMessage(Message);
		}
		Lobbies->OnChatMessage.AddUniqueDynamic(this, &USteamLobbyWidget::HandleChatMessage);
		Lobbies->OnCountdownTick.AddUniqueDynamic(this, &USteamLobbyWidget::HandleCountdownTick);
		Lobbies->OnCountdownCancelled.AddUniqueDynamic(this, &USteamLobbyWidget::HandleCountdownCancelled);
		Lobbies->OnSteamOnlineChanged.AddUniqueDynamic(this, &USteamLobbyWidget::HandleSteamOnlineChanged);
	}

	// Player states replicate in over time and have no "added" event, so poll at a low rate.
	RefreshLobby();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(RefreshTimer, this, &USteamLobbyWidget::RefreshLobby, RefreshInterval, true);
	}
}

void USteamLobbyWidget::NativeDestruct()
{
	if (USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this))
	{
		Lobbies->OnChatMessage.RemoveDynamic(this, &USteamLobbyWidget::HandleChatMessage);
		Lobbies->OnCountdownTick.RemoveDynamic(this, &USteamLobbyWidget::HandleCountdownTick);
		Lobbies->OnCountdownCancelled.RemoveDynamic(this, &USteamLobbyWidget::HandleCountdownCancelled);
		Lobbies->OnSteamOnlineChanged.RemoveDynamic(this, &USteamLobbyWidget::HandleSteamOnlineChanged);
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RefreshTimer);
		World->GetTimerManager().ClearTimer(CopyFeedbackTimer);
	}
	Super::NativeDestruct();
}

ASteamLobbyPlayerState* USteamLobbyWidget::GetLocalLobbyPlayerState() const
{
	const APlayerController* PlayerController = GetOwningPlayer();
	return PlayerController ? PlayerController->GetPlayerState<ASteamLobbyPlayerState>() : nullptr;
}

ASteamLobbyGameMode* USteamLobbyWidget::GetLobbyGameMode() const
{
	// The game mode only exists on the host (listen server).
	const UWorld* World = GetWorld();
	return World ? World->GetAuthGameMode<ASteamLobbyGameMode>() : nullptr;
}

bool USteamLobbyWidget::IsHost() const
{
	return GetLobbyGameMode() != nullptr;
}

void USteamLobbyWidget::SetStatus(const FText& Text, bool bIsError)
{
	if (StatusText)
	{
		StatusText->SetText(Text);
		StatusText->SetColorAndOpacity(FSlateColor(bIsError ? SteamLobbyUI::ErrorColor : SteamLobbyUI::Muted));
	}
	OnStatusChanged(Text, bIsError);
}

void USteamLobbyWidget::RefreshLobby()
{
	const UWorld* World = GetWorld();
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	if (!GameState)
	{
		return;
	}

	const TArray<TObjectPtr<APlayerState>>& Players = GameState->PlayerArray;
	USteamLobbyPlayerRowWidget::SyncPlayerRows(this, PlayerList, PlayerRowClass, ShownPlayers, PlayerRows);

	const USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this);
	if (LobbyNameText && Lobbies)
	{
		LobbyNameText->SetText(FText::FromString(Lobbies->GetCurrentLobbyName()));
	}
	if (LobbyIdText && Lobbies)
	{
		LobbyIdText->SetText(FText::Format(LOCTEXT("LobbyId", "Lobby ID: {0}"), FText::FromString(Lobbies->GetCurrentLobbyId())));
	}
	if (PlayerCountText)
	{
		const int32 MaxMembers = Lobbies ? Lobbies->GetLobbyMaxMembers() : 0;
		PlayerCountText->SetText(MaxMembers > 0
			? FText::Format(LOCTEXT("PlayerCountMax", "{0} / {1}"), Players.Num(), MaxMembers)
			: FText::AsNumber(Players.Num()));
	}

	if (ReadyButton)
	{
		ReadyButton->SetIsEnabled(GetLocalLobbyPlayerState() != nullptr);
	}
	// The usual setup mistake: a lobby map whose game mode isn't SteamLobbyGameMode has no ready flags.
	const APlayerController* OwningPlayer = GetOwningPlayer();
	if (!bWarnedWrongGameMode && OwningPlayer && OwningPlayer->PlayerState && !GetLocalLobbyPlayerState())
	{
		bWarnedWrongGameMode = true;
		SetStatus(LOCTEXT("WrongLobbyGameMode", "Ready and Start can't work here: this lobby map's game mode isn't SteamLobbyGameMode. Set the map's GameMode Override (World Settings) to SteamLobbyGameMode or a child."), true);
	}
	if (ReadyButtonText)
	{
		ReadyButtonText->SetText(Lobbies && Lobbies->IsLocalPlayerReady() ? UnreadyButtonLabel : ReadyButtonLabel);
	}

	const bool bHost = IsHost();
	const bool bCountdown = Lobbies && Lobbies->IsCountdownActive();
	if (StartButton)
	{
		StartButton->SetVisibility(bHost ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		StartButton->SetIsEnabled(Lobbies && (bCountdown || Lobbies->CanStartMatch(bRequireAllReady)));
	}
	if (StartButtonText)
	{
		StartButtonText->SetText(bHost && bCountdown ? CancelCountdownLabel : StartButtonLabel);
	}

	// Match settings: everyone sees them, the host gets the arrows.
	const USteamLobbySettings* Settings = GetDefault<USteamLobbySettings>();
	auto ShowFor = [](UWidget* Widget, bool bVisible)
	{
		if (Widget)
		{
			Widget->SetVisibility(bVisible ? ESlateVisibility::Visible : ESlateVisibility::Hidden); // hidden keeps the row from jumping
		}
	};
	if (MatchMapText && Lobbies)
	{
		const FString MapPath = Lobbies->GetMatchMap().GetLongPackageName();
		MatchMapText->SetText(MapPath.IsEmpty() ? LOCTEXT("NoMap", "-") : FText::FromString(FPackageName::GetShortName(MapPath)));
	}
	ShowFor(PrevMapButton, bHost && !bCountdown && Settings->MatchMapChoices.Num() > 1);
	ShowFor(NextMapButton, bHost && !bCountdown && Settings->MatchMapChoices.Num() > 1);

	const FString Mode = Lobbies ? Lobbies->GetMatchMode() : FString();
	if (MatchModeText)
	{
		MatchModeText->SetText(Mode.IsEmpty() ? LOCTEXT("NoMode", "-") : FText::FromString(Mode));
	}
	if (ModeGroup)
	{
		ModeGroup->SetVisibility(!Mode.IsEmpty() || !Settings->MatchModeChoices.IsEmpty() ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
	ShowFor(PrevModeButton, bHost && !bCountdown && Settings->MatchModeChoices.Num() > 1);
	ShowFor(NextModeButton, bHost && !bCountdown && Settings->MatchModeChoices.Num() > 1);

	if (MaxPlayersText && Lobbies)
	{
		MaxPlayersText->SetText(FText::AsNumber(Lobbies->GetLobbyMaxMembers()));
	}
	ShowFor(FewerPlayersButton, bHost && !bCountdown);
	ShowFor(MorePlayersButton, bHost && !bCountdown);

	// Teams: hidden entirely when the lobby has none.
	const bool bTeams = Lobbies && Lobbies->AreTeamsEnabled();
	if (TeamGroup)
	{
		TeamGroup->SetVisibility(bTeams ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (bTeams)
	{
		const FString LocalId = Lobbies->GetLocalSteamId();
		const int32 MyTeam = Lobbies->GetTeam(LocalId);
		const int32 Requested = Lobbies->GetRequestedTeam(LocalId);
		if (MyTeamText)
		{
			FText Text = MyTeam >= 0 ? FText::FromString(Lobbies->GetTeamName(MyTeam)) : LOCTEXT("NoTeam", "-");
			if (!bHost && Requested >= 0 && Requested != MyTeam && Lobbies->GetTeamAssignment() == ESteamLobbyTeamAssignment::HostApproves)
			{
				Text = FText::Format(LOCTEXT("TeamRequested", "{0} (asked: {1})"), Text, FText::FromString(Lobbies->GetTeamName(Requested)));
			}
			MyTeamText->SetText(Text);
			MyTeamText->SetColorAndOpacity(FSlateColor(MyTeam >= 0 ? SteamLobbyUI::TeamColor(MyTeam) : SteamLobbyUI::Muted));
		}
		if (TeamCountsText)
		{
			const int32 Max = Lobbies->GetMaxPlayersPerTeam();
			TArray<FString> Parts;
			for (int32 Team = 0; Team < Lobbies->GetTeamCount(); ++Team)
			{
				const int32 Count = Lobbies->GetTeamMembers(Team).Num();
				Parts.Add(Max > 0 ? FString::Printf(TEXT("%s: %d/%d"), *Lobbies->GetTeamName(Team), Count, Max) : FString::Printf(TEXT("%s: %d"), *Lobbies->GetTeamName(Team), Count));
			}
			TeamCountsText->SetText(FText::FromString(FString::Join(Parts, TEXT("   "))));
		}
		// Players switch with the arrows unless the host places everyone (Auto Balance); the host always can.
		const bool bCanSwitch = !bCountdown && (bHost || Lobbies->GetTeamAssignment() != ESteamLobbyTeamAssignment::AutoBalance);
		ShowFor(PrevTeamButton, bCanSwitch && Lobbies->GetTeamCount() > 1);
		ShowFor(NextTeamButton, bCanSwitch && Lobbies->GetTeamCount() > 1);
		if (AutoBalanceButton)
		{
			AutoBalanceButton->SetVisibility(bHost && !bCountdown ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		}
	}
	if (InviteButton)
	{
		InviteButton->SetIsEnabled(Lobbies && Lobbies->IsInLobby());
	}

	OnLobbyRefreshed();
}

void USteamLobbyWidget::ToggleReady()
{
	USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this);
	if (!Lobbies || !Lobbies->SetReady(!Lobbies->IsLocalPlayerReady()))
	{
		SetStatus(LOCTEXT("NoLobbyPlayerState", "This map's game mode must use SteamLobbyPlayerState (use SteamLobbyGameMode)."), true);
	}
}

void USteamLobbyWidget::StartGame()
{
	USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this);
	if (!Lobbies || !IsHost())
	{
		return;
	}
	if (Lobbies->IsCountdownActive())
	{
		Lobbies->CancelMatchCountdown();
		RefreshLobby();
		return;
	}
	if (bRequireAllReady && !Lobbies->AreAllPlayersReady())
	{
		SetStatus(LOCTEXT("NotAllReady", "Everyone must be ready."), true);
		return;
	}
	// Countdown first (0 starts at once); the match uses the map picked here, else Match Map, else the Game Default Map.
	if (!Lobbies->StartMatchCountdown(GetDefault<USteamLobbySettings>()->StartCountdownSeconds, bRequireAllReady))
	{
		SetStatus(LOCTEXT("StartFailed", "Could not start the match."), true);
		return;
	}
	RefreshLobby();
}

void USteamLobbyWidget::CycleMatchMap(int32 Direction)
{
	USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this);
	const TArray<TSoftObjectPtr<UWorld>>& Choices = GetDefault<USteamLobbySettings>()->MatchMapChoices;
	if (!Lobbies || !Lobbies->IsLobbyOwner() || Choices.IsEmpty())
	{
		return;
	}
	const FString Current = Lobbies->GetMatchMap().GetLongPackageName();
	const int32 Index = Choices.IndexOfByPredicate([&Current](const TSoftObjectPtr<UWorld>& Map) { return Map.GetLongPackageName() == Current; });
	const int32 Next = Index == INDEX_NONE ? 0 : (Index + Direction % Choices.Num() + Choices.Num()) % Choices.Num();
	Lobbies->SetMatchMap(Choices[Next]);
	RefreshLobby();
}

void USteamLobbyWidget::CycleMatchMode(int32 Direction)
{
	USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this);
	const TArray<FString>& Choices = GetDefault<USteamLobbySettings>()->MatchModeChoices;
	if (!Lobbies || !Lobbies->IsLobbyOwner() || Choices.IsEmpty())
	{
		return;
	}
	const int32 Index = Choices.IndexOfByKey(Lobbies->GetMatchMode());
	const int32 Next = Index == INDEX_NONE ? 0 : (Index + Direction % Choices.Num() + Choices.Num()) % Choices.Num();
	Lobbies->SetMatchMode(Choices[Next]);
	RefreshLobby();
}

void USteamLobbyWidget::ChangeMaxPlayers(int32 Delta)
{
	if (USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this))
	{
		Lobbies->SetMaxMembers(Lobbies->GetLobbyMaxMembers() + Delta);
		RefreshLobby();
	}
}

void USteamLobbyWidget::HandlePrevMapClicked()
{
	CycleMatchMap(-1);
}

void USteamLobbyWidget::HandleNextMapClicked()
{
	CycleMatchMap(1);
}

void USteamLobbyWidget::HandlePrevModeClicked()
{
	CycleMatchMode(-1);
}

void USteamLobbyWidget::HandleNextModeClicked()
{
	CycleMatchMode(1);
}

void USteamLobbyWidget::HandleFewerPlayersClicked()
{
	ChangeMaxPlayers(-1);
}

void USteamLobbyWidget::HandleMorePlayersClicked()
{
	ChangeMaxPlayers(1);
}

void USteamLobbyWidget::HandleCountdownTick(int32 SecondsLeft)
{
	SetStatus(SecondsLeft > 0
		? FText::Format(LOCTEXT("CountdownTick", "Match starts in {0}..."), SecondsLeft)
		: LOCTEXT("Starting", "Starting..."));
}

void USteamLobbyWidget::CycleTeam(int32 Direction)
{
	USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this);
	const int32 Count = Lobbies ? Lobbies->GetTeamCount() : 0;
	if (Count <= 0)
	{
		return;
	}
	// From the pending request if there is one, so clicking twice goes two teams on.
	const FString LocalId = Lobbies->GetLocalSteamId();
	const int32 Requested = Lobbies->GetRequestedTeam(LocalId);
	const int32 From = Requested >= 0 && !Lobbies->IsLobbyOwner() ? Requested : FMath::Max(Lobbies->GetTeam(LocalId), 0);
	const int32 To = (From + Direction % Count + Count) % Count;
	if (!Lobbies->RequestTeam(To))
	{
		SetStatus(FText::Format(LOCTEXT("TeamFull", "Can't join {0} (full?)."), FText::FromString(Lobbies->GetTeamName(To))), true);
	}
	RefreshLobby();
}

void USteamLobbyWidget::HandlePrevTeamClicked()
{
	CycleTeam(-1);
}

void USteamLobbyWidget::HandleNextTeamClicked()
{
	CycleTeam(1);
}

void USteamLobbyWidget::HandleAutoBalanceClicked()
{
	if (USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this))
	{
		Lobbies->AutoBalanceTeams();
		RefreshLobby();
	}
}

void USteamLobbyWidget::HandleSteamOnlineChanged(bool bOnline, const FString& Reason)
{
	SetStatus(bOnline ? LOCTEXT("LobbySteamBack", "Steam is online again.") : FText::FromString(Reason), !bOnline);
}

void USteamLobbyWidget::HandleCountdownCancelled(const FString& Reason)
{
	SetStatus(FText::Format(LOCTEXT("CountdownCancelled", "Start cancelled: {0}"), FText::FromString(Reason)), true);
}

void USteamLobbyWidget::InviteFriends()
{
	if (USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this))
	{
		if (!Lobbies->ShowInviteOverlay())
		{
			SetStatus(LOCTEXT("NoOverlay", "Could not open the Steam overlay."), true);
		}
	}
}

void USteamLobbyWidget::LeaveLobby()
{
	if (USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this))
	{
		Lobbies->LeaveLobby(true);
	}
}

void USteamLobbyWidget::HandleReadyClicked()
{
	ToggleReady();
}

void USteamLobbyWidget::HandleStartClicked()
{
	StartGame();
}

void USteamLobbyWidget::HandleInviteClicked()
{
	InviteFriends();
}

void USteamLobbyWidget::HandleLeaveClicked()
{
	LeaveLobby();
}

void USteamLobbyWidget::CopyLobbyId()
{
	USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this);
	if (!Lobbies || !Lobbies->CopyLobbyIdToClipboard())
	{
		return;
	}

	SetStatus(LOCTEXT("LobbyIdCopied", "Lobby ID copied. Friends can paste it into Join by ID."));

	// Feedback: "Copied" replaces the icon (or the button's own text in a custom WBP) for a moment.
	if (CopyLobbyIdButtonText)
	{
		if (!bShowingCopied)
		{
			CopyButtonOriginalText = CopyLobbyIdButtonText->GetText();
			CopyButtonOriginalColor = CopyLobbyIdButtonText->GetColorAndOpacity();
			CopyButtonOriginalVisibility = CopyLobbyIdButtonText->GetVisibility();
		}
		CopyLobbyIdButtonText->SetText(LOCTEXT("Copied", "Copied"));
		CopyLobbyIdButtonText->SetColorAndOpacity(FSlateColor(SteamLobbyUI::ReadyColor));
		CopyLobbyIdButtonText->SetVisibility(ESlateVisibility::HitTestInvisible);
		if (CopyIconWidget)
		{
			CopyIconWidget->SetVisibility(ESlateVisibility::Hidden); // keeps its size under the text
		}
		bShowingCopied = true;
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(CopyFeedbackTimer, this, &USteamLobbyWidget::ResetCopyIcon, 1.5f, false);
	}
}

void USteamLobbyWidget::ResetCopyIcon()
{
	if (CopyLobbyIdButtonText && bShowingCopied)
	{
		CopyLobbyIdButtonText->SetText(CopyButtonOriginalText);
		CopyLobbyIdButtonText->SetColorAndOpacity(CopyButtonOriginalColor);
		CopyLobbyIdButtonText->SetVisibility(CopyButtonOriginalVisibility);
	}
	if (CopyIconWidget)
	{
		CopyIconWidget->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	bShowingCopied = false;
}

void USteamLobbyWidget::HandleCopyLobbyIdClicked()
{
	CopyLobbyId();
}

void USteamLobbyWidget::SendChat()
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

void USteamLobbyWidget::HandleChatSendClicked()
{
	SendChat();
}

void USteamLobbyWidget::HandleChatCommitted(const FText& Text, ETextCommit::Type CommitMethod)
{
	if (CommitMethod == ETextCommit::OnEnter)
	{
		SendChat();
	}
}

void USteamLobbyWidget::HandleChatMessage(const FSteamLobbyChatMessage& Message)
{
	const USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this);
	SteamLobbyUI::AddChatLine(WidgetTree, ChatList, Message, Lobbies && Message.SenderSteamId == Lobbies->GetLocalSteamId());
}

#undef LOCTEXT_NAMESPACE
