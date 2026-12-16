#include "UI/SteamLobbyPlayerRowWidget.h"
#include "SteamLobbyPlayerState.h"
#include "SteamLobbySubsystem.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/GameStateBase.h"
#include "Components/PanelWidget.h"
#include "SteamLobbyUIBuilder.h"

#define LOCTEXT_NAMESPACE "SteamLobbiesUI"

void USteamLobbyPlayerRowWidget::NativeOnInitialized()
{
	// No Widget Blueprint: the layout drawn in code, unless Use Default UI is off.
	if (!WidgetTree->RootWidget && SteamLobbyUI::UsesDefaultUI())
	{
		// Default layout: [avatar  name  HOST ............ Ready]
		using namespace SteamLobbyUI;
		UWidgetTree* Tree = WidgetTree;
		UHorizontalBox* Columns = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());

		// Avatar + name are one flat button: click opens the player's Steam profile.
		UHorizontalBox* Identity = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		AvatarImage = Tree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("AvatarImage"));
		AvatarImage->SetColorAndOpacity(FLinearColor::White);
		AvatarImage->SetBrushTintColor(FSlateColor(FLinearColor(0.25f, 0.27f, 0.32f, 1.f))); // placeholder until loaded
		USizeBox* AvatarSize = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		AvatarSize->SetWidthOverride(44.f);
		AvatarSize->SetHeightOverride(44.f);
		AvatarSize->SetContent(AvatarImage);
		AddColumn(Identity, AvatarSize, FMargin(0.f, 0.f, 14.f, 0.f));
		PlayerNameText = MakeText(Tree, FText::GetEmpty(), 17, Text, TEXT("PlayerNameText"));
		AddColumn(Identity, PlayerNameText, FMargin(0.f));

		ProfileButton = Tree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("ProfileButton"));
		FButtonStyle FlatStyle = ProfileButton->GetStyle();
		FSlateBrush NoBrush;
		NoBrush.DrawAs = ESlateBrushDrawType::NoDrawType;
		FlatStyle.SetNormal(NoBrush);
		FlatStyle.SetHovered(NoBrush);
		FlatStyle.SetPressed(NoBrush);
		FlatStyle.SetNormalPadding(FMargin(0.f));
		FlatStyle.SetPressedPadding(FMargin(0.f));
		ProfileButton->SetStyle(FlatStyle);
		ProfileButton->SetToolTipText(LOCTEXT("ProfileTooltip", "Open Steam profile"));
		ProfileButton->SetContent(Identity);
		AddColumn(Columns, ProfileButton, FMargin(0.f, 0.f, 12.f, 0.f));

		UTextBlock* HostLabel = MakeText(Tree, LOCTEXT("HostBadge", "HOST"), 12, FLinearColor::White);
		HostBadge = MakeBorder(Tree, Accent * FLinearColor(0.7f, 0.7f, 0.7f, 1.f), FMargin(8.f, 2.f), HostLabel);
		AddColumn(Columns, HostBadge, FMargin(0.f, 0.f, 8.f, 0.f), false);
		TeamText = MakeText(Tree, FText::GetEmpty(), 13, Muted, TEXT("TeamText"));
		TeamText->SetVisibility(ESlateVisibility::Collapsed);
		AddColumn(Columns, TeamText, FMargin(0.f), false);

		AddColumn(Columns, MakeSpacer(Tree, 1.f, 1.f), FMargin(0.f), true);
		ReadyText = MakeText(Tree, FText::GetEmpty(), 16, Muted, TEXT("ReadyText"));
		AddColumn(Columns, ReadyText, FMargin(0.f, 0.f, 12.f, 0.f));
		PingText = MakeText(Tree, FText::GetEmpty(), 14, Muted, TEXT("PingText"));
		PingText->SetJustification(ETextJustify::Right);
		AddColumn(Columns, MinWidth(Tree, PingText, 56.f), FMargin(0.f, 0.f, 10.f, 0.f));

		auto SmallButton = [&](const FText& Label, FName Name, UTextBlock** OutLabel, const FLinearColor& Tint)
		{
			UButton* Button = MakeButton(Tree, Label, Name, OutLabel, Tint);
			FButtonStyle Style = Button->GetStyle();
			Style.SetNormalPadding(FMargin(10.f, 4.f));
			Style.SetPressedPadding(FMargin(10.f, 5.f, 10.f, 3.f));
			Button->SetStyle(Style);
			Button->SetVisibility(ESlateVisibility::Collapsed);
			return Button;
		};
		UTextBlock* MoveLabel = nullptr;
		MoveTeamButton = SmallButton(LOCTEXT("MoveTeam", "Move"), TEXT("MoveTeamButton"), &MoveLabel, FLinearColor(0.22f, 0.24f, 0.29f, 1.f));
		MoveTeamButtonText = MoveLabel;
		MoveTeamButton->SetToolTipText(LOCTEXT("MoveTeamTooltip", "Host: put this player on the next team (or accept their request)"));
		AddColumn(Columns, MoveTeamButton, FMargin(0.f, 0.f, 8.f, 0.f));

		AddFriendButton = SmallButton(LOCTEXT("AddFriend", "+ Friend"), TEXT("AddFriendButton"), nullptr, FLinearColor(0.22f, 0.24f, 0.29f, 1.f));
		AddFriendButton->SetToolTipText(LOCTEXT("AddFriendTooltip", "Send a Steam friend request"));
		AddColumn(Columns, AddFriendButton, FMargin(0.f, 0.f, 8.f, 0.f));

		UTextBlock* MuteLabel = nullptr;
		MuteButton = SmallButton(LOCTEXT("Mute", "Mute"), TEXT("MuteButton"), &MuteLabel, FLinearColor(0.22f, 0.24f, 0.29f, 1.f));
		MuteButtonText = MuteLabel;
		AddColumn(Columns, MinWidth(Tree, MuteButton, 72.f), FMargin(0.f, 0.f, 8.f, 0.f));

		UTextBlock* KickLabel = nullptr;
		KickButton = MakeButton(Tree, LOCTEXT("Kick", "Kick"), TEXT("KickButton"), &KickLabel, ErrorColor * FLinearColor(0.45f, 0.45f, 0.45f, 1.f));
		KickButtonText = KickLabel;
		FButtonStyle KickStyle = KickButton->GetStyle();
		KickStyle.SetNormalPadding(FMargin(10.f, 4.f));
		KickStyle.SetPressedPadding(FMargin(10.f, 5.f, 10.f, 3.f));
		KickButton->SetStyle(KickStyle);
		KickButton->SetVisibility(ESlateVisibility::Collapsed);
		AddColumn(Columns, MinWidth(Tree, KickButton, 64.f), FMargin(0.f));

		UVerticalBox* Outer = Tree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Root"));
		AddRow(Outer, MakeBorder(Tree, Row, FMargin(12.f, 8.f), Columns), FMargin(0.f, 0.f, 0.f, 6.f));
		Tree->RootWidget = Outer;
	}
	Super::NativeOnInitialized();

	// WBPs: the label inside the button works even when it isn't named <Button>Text.
	SteamLobbyUI::FindButtonLabel(KickButton, KickButtonText);
	SteamLobbyUI::FindButtonLabel(MuteButton, MuteButtonText);
	SteamLobbyUI::FindButtonLabel(MoveTeamButton, MoveTeamButtonText);

	if (SteamLobbyUI::IsClickFree(KickButton))
	{
		KickButton->OnClicked.AddDynamic(this, &USteamLobbyPlayerRowWidget::HandleKickClicked);
	}
	if (SteamLobbyUI::IsClickFree(MuteButton))
	{
		MuteButton->OnClicked.AddDynamic(this, &USteamLobbyPlayerRowWidget::HandleMuteClicked);
	}
	if (SteamLobbyUI::IsClickFree(ProfileButton))
	{
		ProfileButton->OnClicked.AddDynamic(this, &USteamLobbyPlayerRowWidget::HandleProfileClicked);
	}
	if (SteamLobbyUI::IsClickFree(AddFriendButton))
	{
		AddFriendButton->OnClicked.AddDynamic(this, &USteamLobbyPlayerRowWidget::HandleAddFriendClicked);
	}
	if (SteamLobbyUI::IsClickFree(MoveTeamButton))
	{
		MoveTeamButton->OnClicked.AddDynamic(this, &USteamLobbyPlayerRowWidget::HandleMoveTeamClicked);
	}
}

void USteamLobbyPlayerRowWidget::HandleMoveTeamClicked()
{
	USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this);
	const int32 Count = Lobbies ? Lobbies->GetTeamCount() : 0;
	if (Count <= 0 || SteamId.IsEmpty())
	{
		return;
	}
	// A pending request first (Host Approves), else the next team that has room.
	const int32 Current = Lobbies->GetTeam(SteamId);
	const int32 Requested = Lobbies->GetRequestedTeam(SteamId);
	if (Requested >= 0 && Requested != Current && Lobbies->SetPlayerTeam(SteamId, Requested))
	{
		Refresh();
		return;
	}
	for (int32 Step = 1; Step < Count; ++Step)
	{
		if (Lobbies->SetPlayerTeam(SteamId, (FMath::Max(Current, 0) + Step) % Count))
		{
			break;
		}
	}
	Refresh();
}

void USteamLobbyPlayerRowWidget::HandleProfileClicked()
{
	if (USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this))
	{
		Lobbies->ShowPlayerProfile(SteamId);
	}
}

void USteamLobbyPlayerRowWidget::HandleAddFriendClicked()
{
	if (USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this))
	{
		Lobbies->ShowAddFriend(SteamId);
	}
}

void USteamLobbyPlayerRowWidget::SyncPlayerRows(UUserWidget* Owner, UPanelWidget* List, TSubclassOf<USteamLobbyPlayerRowWidget> RowClass,
	TArray<TWeakObjectPtr<APlayerState>>& ShownPlayers, TArray<TObjectPtr<USteamLobbyPlayerRowWidget>>& Rows)
{
	const UWorld* World = Owner ? Owner->GetWorld() : nullptr;
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	if (!GameState || !List)
	{
		return;
	}

	// Rebuild the rows only when the set of players changed.
	const TArray<TObjectPtr<APlayerState>>& Players = GameState->PlayerArray;
	bool bPlayersChanged = Players.Num() != ShownPlayers.Num();
	for (int32 Index = 0; !bPlayersChanged && Index < Players.Num(); ++Index)
	{
		bPlayersChanged = ShownPlayers[Index].Get() != Players[Index];
	}
	if (!bPlayersChanged)
	{
		for (USteamLobbyPlayerRowWidget* Row : Rows)
		{
			Row->Refresh();
		}
		return;
	}

	if (!RowClass)
	{
		RowClass = USteamLobbyPlayerRowWidget::StaticClass();
	}
	List->ClearChildren();
	Rows.Reset();
	ShownPlayers.Reset();
	for (APlayerState* PlayerState : Players)
	{
		USteamLobbyPlayerRowWidget* Row = CreateWidget<USteamLobbyPlayerRowWidget>(Owner, RowClass);
		List->AddChild(Row);
		Row->SetPlayer(PlayerState);
		Rows.Add(Row);
		ShownPlayers.Add(PlayerState);
	}
}

void USteamLobbyPlayerRowWidget::HandleMuteClicked()
{
	if (USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this))
	{
		Lobbies->SetPlayerMuted(SteamId, !Lobbies->IsPlayerMuted(SteamId));
		Refresh();
	}
}

void USteamLobbyPlayerRowWidget::HandleKickClicked()
{
	USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this);
	if (!Lobbies || SteamId.IsEmpty())
	{
		return;
	}
	const double Now = FPlatformTime::Seconds();
	if (Now > KickArmedUntil)
	{
		KickArmedUntil = Now + 3.0; // Refresh shows "Sure?" until then
		Refresh();
		return;
	}
	KickArmedUntil = 0.0;
	Lobbies->KickPlayer(SteamId);
}

void USteamLobbyPlayerRowWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this))
	{
		Lobbies->OnAvatarLoaded.AddUniqueDynamic(this, &USteamLobbyPlayerRowWidget::HandleAvatarLoaded);
	}
}

void USteamLobbyPlayerRowWidget::NativeDestruct()
{
	if (USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this))
	{
		Lobbies->OnAvatarLoaded.RemoveDynamic(this, &USteamLobbyPlayerRowWidget::HandleAvatarLoaded);
	}
	Super::NativeDestruct();
}

void USteamLobbyPlayerRowWidget::SetPlayer(APlayerState* InPlayer)
{
	Player = InPlayer;
	SteamId.Reset();
	bHasAvatar = false;
	Refresh();
}

void USteamLobbyPlayerRowWidget::Refresh()
{
	APlayerState* PlayerState = Player.Get();
	if (!PlayerState)
	{
		return;
	}

	// The unique net ID can replicate a bit after the player state itself.
	if (SteamId.IsEmpty())
	{
		SteamId = USteamLobbySubsystem::GetSteamIdOfPlayer(PlayerState);
	}

	const ASteamLobbyPlayerState* LobbyPlayerState = Cast<ASteamLobbyPlayerState>(PlayerState);
	const bool bIsReady = LobbyPlayerState && LobbyPlayerState->IsReady();
	const USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this);
	const bool bIsHost = Lobbies && !SteamId.IsEmpty() && SteamId == Lobbies->GetHostSteamId();

	if (PlayerNameText)
	{
		PlayerNameText->SetText(FText::FromString(PlayerState->GetPlayerName()));
	}
	if (ReadyText)
	{
		// Ready only means something on the lobby map (the match map has its own player states).
		ReadyText->SetVisibility(LobbyPlayerState ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		ReadyText->SetText(bIsReady ? ReadyLabel : NotReadyLabel);
		ReadyText->SetColorAndOpacity(FSlateColor(bIsReady ? ReadyColor : NotReadyColor));
	}
	if (PingText)
	{
		// The host runs the server: its own ping says nothing.
		const int32 Ping = FMath::RoundToInt(PlayerState->GetPingInMilliseconds());
		PingText->SetText(bIsHost ? FText::GetEmpty() : FText::Format(LOCTEXT("RowPing", "{0} ms"), Ping));
		PingText->SetColorAndOpacity(FSlateColor(Ping < 80 ? SteamLobbyUI::ReadyColor : (Ping < 150 ? FLinearColor(1.f, 0.8f, 0.25f) : SteamLobbyUI::ErrorColor)));
	}
	const bool bTeams = Lobbies && Lobbies->AreTeamsEnabled() && !SteamId.IsEmpty();
	const int32 Team = bTeams ? Lobbies->GetTeam(SteamId) : -1;
	if (TeamText)
	{
		TeamText->SetVisibility(bTeams ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (bTeams)
		{
			TeamText->SetText(Team >= 0 ? FText::FromString(Lobbies->GetTeamName(Team)) : LOCTEXT("RowNoTeam", "no team"));
			TeamText->SetColorAndOpacity(FSlateColor(SteamLobbyUI::TeamColor(Team)));
		}
	}
	if (MoveTeamButton)
	{
		// Host only, not on their own row: the host switches their own team with the lobby screen's arrows.
		const bool bCanMove = bTeams && Lobbies->IsLobbyOwner() && Lobbies->GetTeamCount() > 1 && SteamId != Lobbies->GetLocalSteamId();
		MoveTeamButton->SetVisibility(bCanMove ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		if (MoveTeamButtonText && bCanMove)
		{
			const int32 Requested = Lobbies->GetRequestedTeam(SteamId);
			MoveTeamButtonText->SetText(Requested >= 0 && Requested != Team
				? FText::Format(LOCTEXT("AcceptTeam", "Accept {0}"), FText::FromString(Lobbies->GetTeamName(Requested)))
				: LOCTEXT("MoveTeam", "Move"));
		}
	}
	if (AddFriendButton)
	{
		const bool bCanAdd = Lobbies && !SteamId.IsEmpty() && SteamId != Lobbies->GetLocalSteamId() && !Lobbies->IsFriend(SteamId);
		AddFriendButton->SetVisibility(bCanAdd ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (MuteButton)
	{
		const bool bOtherPlayer = Lobbies && !SteamId.IsEmpty() && SteamId != Lobbies->GetLocalSteamId();
		MuteButton->SetVisibility(bOtherPlayer ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		if (MuteButtonText && bOtherPlayer)
		{
			MuteButtonText->SetText(Lobbies->IsPlayerMuted(SteamId) ? LOCTEXT("Unmute", "Unmute") : LOCTEXT("Mute", "Mute"));
		}
	}
	if (HostBadge)
	{
		HostBadge->SetVisibility(bIsHost ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	if (KickButton)
	{
		// Only the host sees it, and not on their own row.
		const bool bCanKick = Lobbies && Lobbies->IsLobbyOwner() && !SteamId.IsEmpty() && SteamId != Lobbies->GetLocalSteamId();
		KickButton->SetVisibility(bCanKick ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		if (KickButtonText)
		{
			const bool bArmed = FPlatformTime::Seconds() < KickArmedUntil;
			KickButtonText->SetText(bArmed ? LOCTEXT("KickSure", "Sure?") : LOCTEXT("Kick", "Kick"));
		}
	}
	if (!bHasAvatar)
	{
		TryLoadAvatar();
	}

	OnPlayerRefreshed(PlayerState, bIsReady, bIsHost);
}

void USteamLobbyPlayerRowWidget::TryLoadAvatar()
{
	USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this);
	if (!AvatarImage || !Lobbies || SteamId.IsEmpty())
	{
		return;
	}
	if (UTexture2D* Avatar = Lobbies->GetAvatar(SteamId))
	{
		AvatarImage->SetBrushFromTexture(Avatar, false);
		AvatarImage->SetBrushTintColor(FSlateColor(FLinearColor::White));
		bHasAvatar = true;
	}
}

void USteamLobbyPlayerRowWidget::HandleAvatarLoaded(const FString& LoadedSteamId)
{
	if (!bHasAvatar && LoadedSteamId == SteamId)
	{
		TryLoadAvatar();
	}
}

#undef LOCTEXT_NAMESPACE
