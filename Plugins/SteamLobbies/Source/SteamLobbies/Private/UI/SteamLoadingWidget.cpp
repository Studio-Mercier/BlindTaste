#include "UI/SteamLoadingWidget.h"
#include "SteamLobbySubsystem.h"
#include "Components/CircularThrobber.h"
#include "Components/TextBlock.h"
#include "SteamLobbyUIBuilder.h"

void USteamLoadingWidget::NativeOnInitialized()
{
	// No Widget Blueprint: the layout drawn in code, unless Use Default UI is off.
	if (!WidgetTree->RootWidget && SteamLobbyUI::UsesDefaultUI())
	{
		// Default layout: dark screen, throbber, one line of text.
		using namespace SteamLobbyUI;
		UWidgetTree* Tree = WidgetTree;
		UOverlay* Root = Tree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("Root"));
		Tree->RootWidget = Root;
		UOverlaySlot* BackdropSlot = Root->AddChildToOverlay(MakeBorder(Tree, FLinearColor(0.006f, 0.007f, 0.009f, 0.97f), FMargin(0.f)));
		BackdropSlot->SetHorizontalAlignment(HAlign_Fill);
		BackdropSlot->SetVerticalAlignment(VAlign_Fill);

		UVerticalBox* Column = Tree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		UCircularThrobber* Throbber = Tree->ConstructWidget<UCircularThrobber>(UCircularThrobber::StaticClass());
		UVerticalBoxSlot* ThrobberSlot = Column->AddChildToVerticalBox(Throbber);
		ThrobberSlot->SetHorizontalAlignment(HAlign_Center);
		ThrobberSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 18.f));
		LoadingText = MakeText(Tree, FText::GetEmpty(), 22, Text, TEXT("LoadingText"));
		LoadingText->SetJustification(ETextJustify::Center);
		UVerticalBoxSlot* TextSlot = Column->AddChildToVerticalBox(LoadingText);
		TextSlot->SetHorizontalAlignment(HAlign_Center);

		UOverlaySlot* ColumnSlot = Root->AddChildToOverlay(Column);
		ColumnSlot->SetHorizontalAlignment(HAlign_Center);
		ColumnSlot->SetVerticalAlignment(VAlign_Center);
	}
	Super::NativeOnInitialized();
}

void USteamLoadingWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	const USteamLobbySubsystem* Lobbies = USteamLobbySubsystem::Get(this);
	const FText Text = Lobbies ? Lobbies->GetLoadingText() : FText::GetEmpty();
	if (!Text.EqualTo(ShownText))
	{
		SetLoadingText(Text);
	}
}

void USteamLoadingWidget::SetLoadingText(const FText& Text)
{
	ShownText = Text;
	if (LoadingText)
	{
		LoadingText->SetText(Text);
	}
	OnLoadingTextChanged(Text);
}
