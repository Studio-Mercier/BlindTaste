#include "UI/SteamMainMenuWidget.h"
#include "UI/SteamLobbyRowWidget.h"
#include "SteamLobbySettings.h"
#include "SteamLobbySubsystem.h"
#include "Components/Button.h"
#include "Components/CheckBox.h"
#include "Components/EditableTextBox.h"
#include "Components/PanelWidget.h"
#include "Components/SpinBox.h"
#include "Components/TextBlock.h"
#include "Components/ScrollBox.h"
#include "Kismet/KismetSystemLibrary.h"
#include "TimerManager.h"
#include "SteamLobbyUIBuilder.h"

#define LOCTEXT_NAMESPACE "SteamLobbiesUI"

USteamMainMenuWidget::USteamMainMenuWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	LobbyRowClass = USteamLobbyRowWidget::StaticClass();
}

void USteamMainMenuWidget::BuildDefaultLayout()
{
	using namespace SteamLobbyUI;
	UWidgetTree* Tree = WidgetTree;
	UVerticalBox* Content = MakeScreen(Tree, 1060.f, 720.f);

	// Title on the left, Quick Play on the right.
	UHorizontalBox* TitleRow = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UVerticalBox* Titles = Tree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	AddRow(Titles, MakeText(Tree, LOCTEXT("Title", "MULTIPLAYER"), 34), FMargin(0.f, 0.f, 0.f, 2.f));
	AddRow(Titles, MakeText(Tree, LOCTEXT("Subtitle", "Host a Steam lobby or join one"), 15, Muted), FMargin(0.f));
	AddColumn(TitleRow, Titles, FMargin(0.f), true);
	UTextBlock* RejoinLabel = nullptr;
	RejoinButton = MakeButton(Tree, FText::GetEmpty(), TEXT("RejoinButton"), &RejoinLabel, ReadyColor * FLinearColor(0.55f, 0.55f, 0.55f, 1.f));
	RejoinButtonText = RejoinLabel;
	RejoinButton->SetVisibility(ESlateVisibility::Collapsed);
	AddColumn(TitleRow, RejoinButton, FMargin(0.f, 0.f, 10.f, 0.f));
	QuickPlayButton =MakeButton(Tree, LOCTEXT("QuickPlayButton", "Quick play"), TEXT("QuickPlayButton"), nullptr, Accent);
	QuickPlayButton->SetToolTipText(LOCTEXT("QuickPlayTooltip", "Join the best open lobby, or host one if there is none"));
	AddColumn(TitleRow, MinWidth(Tree, QuickPlayButton, 150.f), FMargin(0.f));
	AddRow(Content, TitleRow, FMargin(0.f, 0.f, 0.f, 22.f));

	// Host row: name, players, friends only, Host
	AddRow(Content, MakeText(Tree, LOCTEXT("HostHeader", "Host"), 19), FMargin(0.f, 0.f, 0.f, 8.f));
	UHorizontalBox* HostRow = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	LobbyNameInput = MakeInput(Tree, LOCTEXT("LobbyNameHint", "Lobby name (optional)"), TEXT("LobbyNameInput"));
	AddColumn(HostRow, LobbyNameInput, FMargin(0.f, 0.f, 8.f, 0.f), true);
	LobbyPasswordInput = MakeInput(Tree, LOCTEXT("LobbyPasswordHint", "Password (optional)"), TEXT("LobbyPasswordInput"));
	LobbyPasswordInput->SetIsPassword(true);
	AddColumn(HostRow, MinWidth(Tree, LobbyPasswordInput, 160.f), FMargin(0.f, 0.f, 16.f, 0.f));
	AddColumn(HostRow, MakeText(Tree, LOCTEXT("PlayersLabel", "Players"), 15, Muted), FMargin(0.f, 0.f, 8.f, 0.f));
	UButton* FewerButton = MakeButton(Tree, LOCTEXT("Fewer", "-"), TEXT("FewerPlayersButton"));
	FewerButton->OnClicked.AddDynamic(this, &USteamMainMenuWidget::HandleFewerPlayersClicked);
	AddColumn(HostRow, FewerButton, FMargin(0.f, 0.f, 4.f, 0.f));
	MaxPlayersValueText = MakeText(Tree, FText::GetEmpty(), 16);
	MaxPlayersValueText->SetJustification(ETextJustify::Center);
	AddColumn(HostRow, MinWidth(Tree, MaxPlayersValueText, 30.f), FMargin(0.f, 0.f, 4.f, 0.f));
	UButton* MoreButton = MakeButton(Tree, LOCTEXT("More", "+"), TEXT("MorePlayersButton"));
	MoreButton->OnClicked.AddDynamic(this, &USteamMainMenuWidget::HandleMorePlayersClicked);
	AddColumn(HostRow, MoreButton, FMargin(0.f, 0.f, 16.f, 0.f));
	SetMaxPlayersValue(DefaultMaxPlayers);
	FriendsOnlyCheckBox = Tree->ConstructWidget<UCheckBox>(UCheckBox::StaticClass(), TEXT("FriendsOnlyCheckBox"));
	AddColumn(HostRow, FriendsOnlyCheckBox, FMargin(0.f, 0.f, 6.f, 0.f));
	AddColumn(HostRow, MakeText(Tree, LOCTEXT("FriendsOnly", "Friends only"), 15, Muted), FMargin(0.f, 0.f, 16.f, 0.f));
	HostButton = MakeButton(Tree, LOCTEXT("HostButton", "Host lobby"), TEXT("HostButton"), nullptr, Accent);
	AddColumn(HostRow, MinWidth(Tree, HostButton, 150.f), FMargin(0.f));
	AddRow(Content, HostRow, FMargin(0.f, 0.f, 0.f, 26.f));

	// Lobby list header + list
	UHorizontalBox* ListHeader = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddColumn(ListHeader, MakeText(Tree, LOCTEXT("LobbiesHeader", "Lobbies"), 19), FMargin(0.f), true);
	AddColumn(ListHeader, MakeText(Tree, LOCTEXT("RegionLabel", "Region"), 15, Muted), FMargin(0.f, 0.f, 8.f, 0.f));
	UTextBlock* DistanceLabel = nullptr;
	DistanceButton = MakeButton(Tree, FText::GetEmpty(), TEXT("DistanceButton"), &DistanceLabel);
	DistanceButtonText = DistanceLabel;
	AddColumn(ListHeader, MinWidth(Tree, DistanceButton, 120.f), FMargin(0.f, 0.f, 18.f, 0.f));
	HideFullCheckBox = Tree->ConstructWidget<UCheckBox>(UCheckBox::StaticClass(), TEXT("HideFullCheckBox"));
	AddColumn(ListHeader, HideFullCheckBox, FMargin(0.f, 0.f, 6.f, 0.f));
	AddColumn(ListHeader, MakeText(Tree, LOCTEXT("HideFull", "Hide full"), 15, Muted), FMargin(0.f, 0.f, 18.f, 0.f));
	SortByPingCheckBox = Tree->ConstructWidget<UCheckBox>(UCheckBox::StaticClass(), TEXT("SortByPingCheckBox"));
	AddColumn(ListHeader, SortByPingCheckBox, FMargin(0.f, 0.f, 6.f, 0.f));
	AddColumn(ListHeader, MakeText(Tree, LOCTEXT("SortByPing", "Sort by ping"), 15, Muted), FMargin(0.f, 0.f, 18.f, 0.f));
	RefreshButton = MakeButton(Tree, LOCTEXT("RefreshButton", "Refresh"), TEXT("RefreshButton"));
	AddColumn(ListHeader, MinWidth(Tree, RefreshButton, 120.f), FMargin(0.f));
	AddRow(Content, ListHeader, FMargin(0.f, 0.f, 0.f, 8.f));

	UScrollBox* List = Tree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("LobbyList"));
	LobbyList = List;
	AddRow(Content, MakeBorder(Tree, Background, FMargin(8.f), List), FMargin(0.f, 0.f, 0.f, 16.f), true);

	// Password prompt, shown when joining a lobby that has one: [lock] Password for X: [____] (Join) (Cancel)
	UHorizontalBox* PromptRow = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddColumn(PromptRow, MakeLockIcon(Tree, Text, 16.f), FMargin(0.f, 0.f, 10.f, 0.f));
	PasswordPromptText = MakeText(Tree, FText::GetEmpty(), 15, Text, TEXT("PasswordPromptText"));
	AddColumn(PromptRow, PasswordPromptText, FMargin(0.f, 0.f, 10.f, 0.f));
	JoinPasswordInput = MakeInput(Tree, LOCTEXT("JoinPasswordHint", "Password"), TEXT("JoinPasswordInput"));
	JoinPasswordInput->SetIsPassword(true);
	AddColumn(PromptRow, JoinPasswordInput, FMargin(0.f, 0.f, 8.f, 0.f), true);
	JoinPasswordButton = MakeButton(Tree, LOCTEXT("JoinPassword", "Join"), TEXT("JoinPasswordButton"), nullptr, Accent);
	AddColumn(PromptRow, MinWidth(Tree, JoinPasswordButton, 100.f));
	CancelPasswordButton = MakeButton(Tree, LOCTEXT("CancelPassword", "Cancel"), TEXT("CancelPasswordButton"));
	AddColumn(PromptRow, MinWidth(Tree, CancelPasswordButton, 100.f), FMargin(0.f));
	PasswordPrompt = MakeBorder(Tree, Row, FMargin(12.f, 8.f), PromptRow);
	PasswordPrompt->SetVisibility(ESlateVisibility::Collapsed);
	AddRow(Content, PasswordPrompt, FMargin(0.f, 0.f, 0.f, 12.f));

	// Join by ID + Quit
	UHorizontalBox* BottomRow = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	JoinIdInput = MakeInput(Tree, LOCTEXT("JoinIdHint", "Lobby ID"), TEXT("JoinIdInput"));
	AddColumn(BottomRow, MinWidth(Tree, JoinIdInput, 260.f));
	JoinIdButton = MakeButton(Tree, LOCTEXT("JoinIdButton", "Join by ID"), TEXT("JoinIdButton"));
	AddColumn(BottomRow, MinWidth(Tree, JoinIdButton, 120.f));
	AddColumn(BottomRow, MakeSpacer(Tree, 1.f, 1.f), FMargin(0.f), true);
	QuitButton = MakeButton(Tree, LOCTEXT("QuitButton", "Quit"), TEXT("QuitButton"));
	AddColumn(BottomRow, MinWidth(Tree, QuitButton, 120.f), FMargin(0.f));
	AddRow(Content, BottomRow, FMargin(0.f, 0.f, 0.f, 12.f));

	StatusText = MakeText(Tree, FText::GetEmpty(), 15, Muted, TEXT("StatusText"));
	StatusText->SetAutoWrapText(true);
	AddRow(Content, StatusText, FMargin(0.f));
}

void USteamMainMenuWidget::NativeOnInitialized()
{
	// No Widget Blueprint: the layout drawn in code, unless Use Default UI is off.
	if (!WidgetTree->RootWidget && SteamLobbyUI::UsesDefaultUI())
	{
		BuildDefaultLayout();
	}
	Super::NativeOnInitialized();

	// WBPs: the label inside the button works even when it isn't named <Button>Text.
	SteamLobbyUI::FindButtonLabel(RejoinButton, RejoinButtonText);
	SteamLobbyUI::FindButtonLabel(DistanceButton, DistanceButtonText);

	if (SteamLobbyUI::IsClickFree(HostButton))
	{
		HostButton->OnClicked.AddDynamic(this, &USteamMainMenuWidget::HandleHostClicked);
	}
	// A WBP that handles Refresh itself searches and fills its own list: the C++ then never searches
	// (on open, auto-refresh, back online) nor touches LobbyList, so the two lists don't replace each other.
	bWidgetOwnsLobbyList = RefreshButton && !SteamLobbyUI::IsClickFree(RefreshButton);
	if (SteamLobbyUI::IsClickFree(RefreshButton))
	{
		RefreshButton->OnClicked.AddDynamic(this, &USteamMainMenuWidget::HandleRefreshClicked);
	}
	if (SteamLobbyUI::IsClickFree(JoinIdButton))
	{
		JoinIdButton->OnClicked.AddDynamic(this, &USteamMainMenuWidget::HandleJoinIdClicked);
	}
	if (SteamLobbyUI::IsClickFree(QuitButton))
	{
		QuitButton->OnClicked.AddDynamic(this, &USteamMainMenuWidget::HandleQuitClicked);
	}
	if (MaxPlayersInput)
	{
		MaxPlayersInput->SetMinValue(1.f);
		MaxPlayersInput->SetMaxValue(250.f);
		MaxPlayersInput->SetDelta(1.f);
		MaxPlayersInput->SetValue((float)DefaultMaxPlayers);
	}
	if (SteamLobbyUI::IsClickFree(QuickPlayButton))
	{
		QuickPlayButton->OnClicked.AddDynamic(this, &USteamMainMenuWidget::HandleQuickPlayClicked);
	}
	if (SteamLobbyUI::IsClickFree(RejoinButton))
	{
		RejoinButton->OnClicked.AddDynamic(this, &USteamMainMenuWidget::HandleRejoinClicked);
	}
	if (SteamLobbyUI::IsClickFree(DistanceButton))
	{
		DistanceButton->OnClicked.AddDynamic(this, &USteamMainMenuWidget::HandleDistanceClicked);
	}
	if (HideFullCheckBox)
	{
		HideFullCheckBox->OnCheckStateChanged.AddDynamic(this, &USteamMainMenuWidget::HandleHideFullChanged);
	}
	if (SortByPingCheckBox)
	{
		SortByPingCheckBox->OnCheckStateChanged.AddDynamic(this, &USteamMainMenuWidget::HandleSortByPingChanged);
	}
	if (SteamLobbyUI::IsClickFree(JoinPasswordButton))
	{
		JoinPasswordButton->OnClicked.AddDynamic(this, &USteamMainMenuWidget::HandleJoinPasswordClicked);
	}
	if (SteamLobbyUI::IsClickFree(CancelPasswordButton))
	{
		CancelPasswordButton->OnClicked.AddDynamic(this, &USteamMainMenuWidget::HandleCancelPasswordClicked);
	}
	if (JoinPasswordInput)
	{
		JoinPasswordInput->OnTextCommitted.AddDynamic(this, &USteamMainMenuWidget::HandleJoinPasswordCommitted);
	}
	UpdateSearchOptionWidgets();
}

void USteamMainMenuWidget::ShowPasswordPrompt(const FString& LobbyId)
{
	PromptLobbyId = LobbyId;
	if (PasswordPrompt)
	{
		PasswordPrompt->SetVisibility(LobbyId.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	}
	if (LobbyId.IsEmpty())
	{
		return;
	}
	const FSteamLobbyResult* Known = LastResults.FindByPredicate([&LobbyId](const FSteamLobbyResult& Result) { return Result.LobbyId == LobbyId; });
	if (PasswordPromptText)
	{
		PasswordPromptText->SetText(FText::Format(LOCTEXT("PasswordFor", "Password for {0}:"),
			FText::FromString(Known && !Known->Name.IsEmpty() ? Known->Name : LobbyId)));
	}
	if (JoinPasswordInput)
	{
		JoinPasswordInput->SetText(FText::GetEmpty());
		JoinPasswordInput->SetKeyboardFocus();
	}
}

void USteamMainMenuWidget::HandleJoinPasswordClicked()
{
	if (!PromptLobbyId.IsEmpty() && JoinPasswordInput)
	{
		JoinLobbyWithPassword(PromptLobbyId, JoinPasswordInput->GetText().ToString());
	}
}

void USteamMainMenuWidget::HandleJoinPasswordCommitted(const FText& Text, ETextCommit::Type CommitMethod)
{
	if (CommitMethod == ETextCommit::OnEnter)
	{
		HandleJoinPasswordClicked();
	}
}

void USteamMainMenuWidget::HandleCancelPasswordClicked()
{
	ShowPasswordPrompt(FString());
	SetStatus(FText::GetEmpty());
}

void USteamMainMenuWidget::UpdateSearchOptionWidgets()
{
	if (DistanceButtonText)
	{
		const UEnum* DistanceEnum = StaticEnum<ESteamLobbyDistance>();
		DistanceButtonText->SetText(DistanceEnum->GetDisplayNameTextByValue((int64)SearchSettings.Distance));
	}
	if (HideFullCheckBox)
	{
		HideFullCheckBox->SetIsChecked(SearchSettings.bOnlyWithFreeSlots);
	}
	if (SortByPingCheckBox)
	{
		SortByPingCheckBox->SetIsChecked(bSortByPing);
	}
}

void USteamMainMenuWidget::SetSearchDistance(ESteamLobbyDistance Distance)
{
	SearchSettings.Distance = Distance;
	UpdateSearchOptionWidgets();
	RefreshLobbies();
}

void USteamMainMenuWidget::SetHideFullLobbies(bool bHide)
{
	SearchSettings.bOnlyWithFreeSlots = bHide;
	UpdateSearchOptionWidgets();
	RefreshLobbies();
}

void USteamMainMenuWidget::SetSortByPing(bool bSort)
{
	bSortByPing = bSort;
	UpdateSearchOptionWidgets();
	ShowLobbies(LastResults); // no new search needed
}

void USteamMainMenuWidget::HandleDistanceClicked()
{
	const int32 Count = StaticEnum<ESteamLobbyDistance>()->NumEnums() - 1; // minus the _MAX entry
	SetSearchDistance((ESteamLobbyDistance)(((int32)SearchSettings.Distance + 1) % Count));
}

void USteamMainMenuWidget::HandleHideFullChanged(bool bIsChecked)
{
	SetHideFullLobbies(bIsChecked);
}

void USteamMainMenuWidget::HandleSortByPingChanged(bool bIsChecked)
{
	SetSortByPing(bIsChecked);
}

void USteamMainMenuWidget::HandleQuickPlayClicked()
{
	QuickPlay();
}

void USteamMainMenuWidget::UpdateRejoinButton()
{
	const USteamLobbySubsystem* Lobbies = GetLobbies();
	const bool bCanRejoin = Lobbies && Lobbies->CanRejoin();
	if (RejoinButton)
	{
		RejoinButton->SetVisibility(bCanRejoin ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (RejoinButtonText && bCanRejoin)
	{
		RejoinButtonText->SetText(FText::Format(LOCTEXT("RejoinButton", "Rejoin {0}"), FText::FromString(Lobbies->GetRejoinLobbyName())));
	}
}

void USteamMainMenuWidget::HandleRejoinClicked()
{
	USteamLobbySubsystem* Lobbies = GetLobbies();
	if (!Lobbies || bBusy)
	{
		return;
	}
	SetBusy(true);
	SetStatus(LOCTEXT("Rejoining", "Rejoining the match..."));
	Lobbies->Rejoin([WeakThis = TWeakObjectPtr<USteamMainMenuWidget>(this)](bool bSuccess, const FString& LobbyId, const FString& Error)
	{
		USteamMainMenuWidget* This = WeakThis.Get();
		USteamLobbySubsystem* LobbySubsystem = This ? This->GetLobbies() : nullptr;
		if (!This || !LobbySubsystem || bSuccess)
		{
			return;
		}
		This->SetBusy(false);
		This->SetStatus(FText::FromString(Error), true);
		if (LobbySubsystem->LastJoinFailedBeforeTravel())
		{
			LobbySubsystem->ConsumeLastError();
		}
		This->UpdateRejoinButton();
	});
}

void USteamMainMenuWidget::HandleJoinStageChanged(ESteamLobbyJoinStage Stage)
{
	switch (Stage)
	{
	case ESteamLobbyJoinStage::Entering: SetStatus(LOCTEXT("StageEntering", "Joining lobby...")); break;
	case ESteamLobbyJoinStage::WaitingForHost: SetStatus(LOCTEXT("StageWaiting", "Waiting for the host...")); break;
	case ESteamLobbyJoinStage::Connecting: SetStatus(LOCTEXT("StageConnecting", "Connecting to the host...")); break;
	case ESteamLobbyJoinStage::Loading: SetStatus(LOCTEXT("StageLoading", "Loading the host's map...")); break;
	default: break; // Joined: this menu goes away. Failed: the join callback shows why.
	}
}

FSteamLobbyCreateSettings USteamMainMenuWidget::MakeCreateSettings() const
{
	FSteamLobbyCreateSettings Settings;
	Settings.MaxMembers = MaxPlayersInput ? FMath::RoundToInt(MaxPlayersInput->GetValue()) : (MaxPlayersValueText ? MaxPlayersValue : DefaultMaxPlayers);
	Settings.Visibility = FriendsOnlyCheckBox && FriendsOnlyCheckBox->IsChecked() ? ESteamLobbyVisibility::FriendsOnly : ESteamLobbyVisibility::Public;
	if (LobbyNameInput)
	{
		Settings.Name = LobbyNameInput->GetText().ToString().TrimStartAndEnd();
	}
	if (LobbyPasswordInput)
	{
		Settings.Password = LobbyPasswordInput->GetText().ToString();
	}
	Settings.bAllowJoinInProgress = GetDefault<USteamLobbySettings>()->bAllowJoinInProgress;
	return Settings;
}

void USteamMainMenuWidget::QuickPlay()
{
	USteamLobbySubsystem* Lobbies = GetLobbies();
	if (!Lobbies || bBusy)
	{
		return;
	}
	SetBusy(true);
	SetStatus(LOCTEXT("QuickPlaySearching", "Looking for an open lobby..."));
	Lobbies->QuickPlay(SearchSettings, MakeCreateSettings(), QuickPlayMaxPingMs, [WeakThis = TWeakObjectPtr<USteamMainMenuWidget>(this)](bool bSuccess, const FString& LobbyId, bool bCreated, const FString& Error)
	{
		// On success this menu is already gone (lobby map loaded).
		USteamMainMenuWidget* This = WeakThis.Get();
		if (This && !bSuccess)
		{
			This->SetBusy(false);
			This->SetStatus(FText::FromString(Error), true);
			// Not when a join had started connecting: the menu reopens and shows the error itself.
			USteamLobbySubsystem* LobbySubsystem = This->GetLobbies();
			if (LobbySubsystem && (bCreated || LobbySubsystem->LastJoinFailedBeforeTravel()))
			{
				LobbySubsystem->ConsumeLastError(); // shown already
			}
		}
	});
}

void USteamMainMenuWidget::NativeConstruct()
{
	Super::NativeConstruct();
	USteamLobbySubsystem* Lobbies = GetLobbies();
	if (!Lobbies || !Lobbies->IsSteamAvailable())
	{
		SetStatus(LOCTEXT("NoSteam", "Steam is not available. Start the Steam client and run the game standalone (not in PIE)."), true);
		SetBusy(false);
		for (UWidget* Widget : TArray<UWidget*>{ HostButton, RefreshButton, JoinIdButton, QuickPlayButton })
		{
			if (Widget)
			{
				Widget->SetIsEnabled(false);
			}
		}
		return;
	}

	// Invites (and joins started without this menu) report here too.
	Lobbies->OnLobbyError.AddUniqueDynamic(this, &USteamMainMenuWidget::HandleLobbyError);
	Lobbies->OnInviteAccepted.AddUniqueDynamic(this, &USteamMainMenuWidget::HandleInviteAccepted);
	Lobbies->OnJoinStageChanged.AddUniqueDynamic(this, &USteamMainMenuWidget::HandleJoinStageChanged);
	Lobbies->OnSteamOnlineChanged.AddUniqueDynamic(this, &USteamMainMenuWidget::HandleSteamOnlineChanged);

	// A failed join or a lost host usually lands back here on a fresh menu: show why.
	const FString LastError = Lobbies->ConsumeLastError();
	if (!LastError.IsEmpty())
	{
		SetStatus(FText::FromString(LastError), true);
		if (Lobbies->LastJoinNeedsPassword())
		{
			ShowPasswordPrompt(Lobbies->GetLastJoinLobbyId()); // wrong password: ask again
		}
	}

	UpdateRejoinButton();

	// Steam running but not connected to its servers (e.g. the account signed in elsewhere): say so up front.
	// Searches wait (the auto-refresh skips them); everything comes back on On Steam Online Changed.
	bSteamOnline = Lobbies->IsSteamOnline();
	if (!bSteamOnline)
	{
		SetBusy(false);
		SetStatus(FText::FromString(Lobbies->GetSteamOfflineReason()), true);
	}
	if (bRefreshOnOpen)
	{
		RefreshLobbies();
	}
	if (AutoRefreshSeconds > 0.f)
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().SetTimer(AutoRefreshTimer, this, &USteamMainMenuWidget::AutoRefresh, AutoRefreshSeconds, true);
		}
	}
}

void USteamMainMenuWidget::NativeDestruct()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(AutoRefreshTimer);
	}
	if (USteamLobbySubsystem* Lobbies = GetLobbies())
	{
		Lobbies->OnLobbyError.RemoveDynamic(this, &USteamMainMenuWidget::HandleLobbyError);
		Lobbies->OnInviteAccepted.RemoveDynamic(this, &USteamMainMenuWidget::HandleInviteAccepted);
		Lobbies->OnJoinStageChanged.RemoveDynamic(this, &USteamMainMenuWidget::HandleJoinStageChanged);
		Lobbies->OnSteamOnlineChanged.RemoveDynamic(this, &USteamMainMenuWidget::HandleSteamOnlineChanged);
	}
	Super::NativeDestruct();
}

void USteamMainMenuWidget::SetMaxPlayersValue(int32 Value)
{
	MaxPlayersValue = FMath::Clamp(Value, 2, 64);
	if (MaxPlayersValueText)
	{
		MaxPlayersValueText->SetText(FText::AsNumber(MaxPlayersValue));
	}
}

void USteamMainMenuWidget::HandleFewerPlayersClicked()
{
	SetMaxPlayersValue(MaxPlayersValue - 1);
}

void USteamMainMenuWidget::HandleMorePlayersClicked()
{
	SetMaxPlayersValue(MaxPlayersValue + 1);
}

void USteamMainMenuWidget::HandleLobbyError(const FString& Error)
{
	SetBusy(false);
	SetStatus(FText::FromString(Error), true);
	if (USteamLobbySubsystem* Lobbies = GetLobbies())
	{
		Lobbies->ConsumeLastError(); // shown already
	}
}

void USteamMainMenuWidget::HandleInviteAccepted(const FString& LobbyId)
{
	SetBusy(true);
	SetStatus(LOCTEXT("JoiningInvite", "Joining your friend's lobby..."));
}

USteamLobbySubsystem* USteamMainMenuWidget::GetLobbies() const
{
	return USteamLobbySubsystem::Get(this);
}

void USteamMainMenuWidget::SetStatus(const FText& Text, bool bIsError)
{
	if (StatusText)
	{
		StatusText->SetText(Text);
		StatusText->SetColorAndOpacity(FSlateColor(bIsError ? SteamLobbyUI::ErrorColor : SteamLobbyUI::Muted));
	}
	OnStatusChanged(Text, bIsError);
}

void USteamMainMenuWidget::SetBusy(bool bInBusy)
{
	bBusy = bInBusy;
	// Everything that needs Steam's servers: off while busy, and while Steam is offline.
	for (UWidget* Widget : TArray<UWidget*>{ HostButton, RefreshButton, LobbyList, JoinIdButton, QuickPlayButton, RejoinButton })
	{
		if (Widget)
		{
			Widget->SetIsEnabled(!bBusy && bSteamOnline);
		}
	}
	OnBusyChanged(bBusy);
}

void USteamMainMenuWidget::HandleSteamOnlineChanged(bool bOnline, const FString& Reason)
{
	bSteamOnline = bOnline;
	SetBusy(bBusy); // re-applies the enabled state
	if (bOnline)
	{
		SetStatus(LOCTEXT("SteamBackOnline", "Steam is online again."));
		RefreshLobbies();
	}
	else
	{
		SetStatus(FText::FromString(Reason), true);
	}
}

void USteamMainMenuWidget::HostLobby()
{
	USteamLobbySubsystem* Lobbies = GetLobbies();
	if (!Lobbies || bBusy)
	{
		return;
	}

	SetBusy(true);
	SetStatus(LOCTEXT("Creating", "Creating lobby..."));
	Lobbies->CreateLobby(MakeCreateSettings(),[WeakThis = TWeakObjectPtr<USteamMainMenuWidget>(this)](bool bSuccess, const FString& LobbyId, const FString& Error)
	{
		// On success the lobby map is already loading and this menu is going away.
		USteamMainMenuWidget* This = WeakThis.Get();
		if (This && !bSuccess)
		{
			This->SetBusy(false);
			This->SetStatus(FText::FromString(Error), true);
		}
	});
}

void USteamMainMenuWidget::RefreshLobbies()
{
	SearchLobbies(false);
}

void USteamMainMenuWidget::AutoRefresh()
{
	SearchLobbies(true);
	UpdateRejoinButton(); // it expires after a while
}

void USteamMainMenuWidget::SearchLobbies(bool bQuiet)
{
	USteamLobbySubsystem* Lobbies = GetLobbies();
	if (!Lobbies || bBusy || bSearching || !bSteamOnline || bWidgetOwnsLobbyList)
	{
		return;
	}

	// A search doesn't lock the menu (Host, Quick play and Join by ID stay usable); only Refresh waits.
	bSearching = true;
	if (RefreshButton)
	{
		RefreshButton->SetIsEnabled(false);
	}
	if (!bQuiet)
	{
		SetStatus(LOCTEXT("Searching", "Searching for lobbies..."));
	}
	Lobbies->FindLobbies(SearchSettings, [WeakThis = TWeakObjectPtr<USteamMainMenuWidget>(this), bQuiet](bool bSuccess, const TArray<FSteamLobbyResult>& Results, const FString& Error)
	{
		USteamMainMenuWidget* This = WeakThis.Get();
		if (!This)
		{
			return;
		}
		This->bSearching = false;
		if (This->RefreshButton)
		{
			This->RefreshButton->SetIsEnabled(!This->bBusy);
		}
		if (!bSuccess)
		{
			if (!bQuiet)
			{
				This->SetStatus(FText::FromString(Error), true);
			}
			return;
		}
		This->ShowLobbies(Results);
		if (!bQuiet)
		{
			This->SetStatus(Results.IsEmpty()
				? LOCTEXT("NoneFound", "No lobbies found.")
				: FText::Format(LOCTEXT("Found", "{0} {0}|plural(one=lobby,other=lobbies) found."), Results.Num()));
		}
	});
}

void USteamMainMenuWidget::ShowLobbies(const TArray<FSteamLobbyResult>& Results)
{
	LastResults = Results;
	if (!LobbyList)
	{
		return;
	}

	// Drop rows of lobbies that are gone, update the others, add new ones at the end.
	TSet<FString> Found;
	for (const FSteamLobbyResult& Result : Results)
	{
		Found.Add(Result.LobbyId);
	}
	for (auto It = RowsByLobbyId.CreateIterator(); It; ++It)
	{
		if (!Found.Contains(It.Key()) || !It.Value())
		{
			if (It.Value())
			{
				It.Value()->RemoveFromParent();
			}
			It.RemoveCurrent();
		}
	}

	TArray<FSteamLobbyResult> Ordered = Results;
	if (bSortByPing)
	{
		// Known ping first, lowest first. Stable, so equal pings keep Steam's order.
		Ordered.StableSort([](const FSteamLobbyResult& A, const FSteamLobbyResult& B)
		{
			if ((A.PingMs >= 0) != (B.PingMs >= 0))
			{
				return A.PingMs >= 0;
			}
			return A.PingMs < B.PingMs;
		});
	}

	const TSubclassOf<USteamLobbyRowWidget> RowClass = LobbyRowClass ? LobbyRowClass : TSubclassOf<USteamLobbyRowWidget>(USteamLobbyRowWidget::StaticClass());
	TArray<USteamLobbyRowWidget*> RowOrder;
	for (const FSteamLobbyResult& Result : Ordered)
	{
		USteamLobbyRowWidget* Row = nullptr;
		if (TObjectPtr<USteamLobbyRowWidget>* Existing = RowsByLobbyId.Find(Result.LobbyId))
		{
			Row = *Existing;
		}
		else
		{
			Row = CreateWidget<USteamLobbyRowWidget>(this, RowClass);
			Row->OnJoinRequested.BindUObject(this, &USteamMainMenuWidget::JoinLobby);
			RowsByLobbyId.Add(Result.LobbyId, Row);
		}
		Row->SetLobby(Result);
		RowOrder.Add(Row);
	}

	// Re-add in order only when it changed, so a quiet refresh doesn't rebuild the list.
	bool bOrderChanged = LobbyList->GetChildrenCount() != RowOrder.Num();
	for (int32 Index = 0; !bOrderChanged && Index < RowOrder.Num(); ++Index)
	{
		bOrderChanged = LobbyList->GetChildAt(Index) != RowOrder[Index];
	}
	if (bOrderChanged)
	{
		LobbyList->ClearChildren();
		for (USteamLobbyRowWidget* Row : RowOrder)
		{
			LobbyList->AddChild(Row);
		}
	}
}

void USteamMainMenuWidget::JoinLobby(const FString& LobbyId)
{
	// Listed lobbies say whether they need a password: ask for it first. (Join by ID finds out on entering.)
	const FSteamLobbyResult* Known = LastResults.FindByPredicate([&LobbyId](const FSteamLobbyResult& Result) { return Result.LobbyId == LobbyId; });
	if (Known && Known->bHasPassword)
	{
		ShowPasswordPrompt(LobbyId);
		SetStatus(FText::GetEmpty());
		return;
	}
	JoinLobbyWithPassword(LobbyId, FString());
}

void USteamMainMenuWidget::JoinLobbyWithPassword(const FString& InLobbyId, const FString& Password)
{
	// A copy: the prompt passes its own PromptLobbyId, which ShowPasswordPrompt(empty) below clears.
	const FString LobbyId = InLobbyId;
	USteamLobbySubsystem* Lobbies = GetLobbies();
	if (!Lobbies || bBusy || LobbyId.IsEmpty())
	{
		return;
	}

	ShowPasswordPrompt(FString());
	SetBusy(true);
	SetStatus(LOCTEXT("Joining", "Joining lobby..."));
	Lobbies->JoinLobby(LobbyId, [WeakThis = TWeakObjectPtr<USteamMainMenuWidget>(this), LobbyId](bool bSuccess, const FString& JoinedLobbyId, const FString& Error)
	{
		USteamMainMenuWidget* This = WeakThis.Get();
		USteamLobbySubsystem* LobbySubsystem = This ? This->GetLobbies() : nullptr;
		if (!This || !LobbySubsystem || bSuccess)
		{
			return;
		}
		This->SetBusy(false);
		This->SetStatus(FText::FromString(Error), true);
		// A join that had started connecting reopens the menu, which shows the error (and the password prompt) itself.
		if (LobbySubsystem->LastJoinFailedBeforeTravel())
		{
			LobbySubsystem->ConsumeLastError();
			if (LobbySubsystem->LastJoinNeedsPassword())
			{
				This->ShowPasswordPrompt(LobbyId);
			}
		}
	}, Password);
}

void USteamMainMenuWidget::HandleHostClicked()
{
	HostLobby();
}

void USteamMainMenuWidget::HandleRefreshClicked()
{
	RefreshLobbies();
}

void USteamMainMenuWidget::HandleJoinIdClicked()
{
	if (JoinIdInput)
	{
		JoinLobby(JoinIdInput->GetText().ToString().TrimStartAndEnd());
	}
}

void USteamMainMenuWidget::HandleQuitClicked()
{
	UKismetSystemLibrary::QuitGame(this, GetOwningPlayer(), EQuitPreference::Quit, false);
}

#undef LOCTEXT_NAMESPACE
