#pragma once

#include "CoreMinimal.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "SteamLobbyTypes.h"
#include "SteamLobbySettings.h"

/** Helpers that build the default (no Widget Blueprint) layouts of the lobby screens in code. */
namespace SteamLobbyUI
{
	/**
	 * Use Default UI (Project Settings). Off: the classes never draw their own layout in code, so only your
	 * Widget Blueprints show. Their logic (texts, buttons, lists) runs either way.
	 */
	inline bool UsesDefaultUI()
	{
		return GetDefault<USteamLobbySettings>()->bUseDefaultUI;
	}

	// Linear colors: 0.03 already reads as a dark grey on screen.
	inline const FLinearColor Background(0.006f, 0.007f, 0.009f, 0.98f);
	inline const FLinearColor Panel(0.022f, 0.024f, 0.03f, 1.f);
	inline const FLinearColor Row(0.045f, 0.05f, 0.06f, 1.f);
	inline const FLinearColor Text(0.92f, 0.93f, 0.95f, 1.f);
	inline const FLinearColor Muted(0.55f, 0.58f, 0.64f, 1.f);
	inline const FLinearColor Accent(0.30f, 0.62f, 1.f, 1.f);
	inline const FLinearColor ErrorColor(1.f, 0.35f, 0.35f, 1.f);
	inline const FLinearColor ReadyColor(0.35f, 0.95f, 0.45f, 1.f);

	/** A distinct color per team index (blue, red, green, yellow, then repeats with a different shade). */
	inline FLinearColor TeamColor(int32 Team)
	{
		static const FLinearColor Colors[] = {
			FLinearColor(0.30f, 0.62f, 1.f), FLinearColor(1.f, 0.38f, 0.32f), FLinearColor(0.35f, 0.9f, 0.45f), FLinearColor(1.f, 0.82f, 0.25f),
			FLinearColor(0.75f, 0.45f, 1.f), FLinearColor(0.25f, 0.9f, 0.9f), FLinearColor(1.f, 0.55f, 0.85f), FLinearColor(0.9f, 0.9f, 0.9f) };
		return Team < 0 ? Muted : Colors[Team % UE_ARRAY_COUNT(Colors)];
	}

	inline UTextBlock* MakeText(UWidgetTree* Tree, const FText& Value, int32 Size = 16, const FLinearColor& Color = Text, FName Name = NAME_None)
	{
		UTextBlock* Block = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
		Block->SetText(Value);
		FSlateFontInfo Font = Block->GetFont();
		Font.Size = Size;
		Block->SetFont(Font);
		Block->SetColorAndOpacity(FSlateColor(Color));
		return Block;
	}

	/** Button with a centered label. OutLabel receives the label if you need to change it later. */
	inline UButton* MakeButton(UWidgetTree* Tree, const FText& Label, FName Name, UTextBlock** OutLabel = nullptr, const FLinearColor& Tint = FLinearColor(0.22f, 0.24f, 0.29f, 1.f))
	{
		UButton* Button = Tree->ConstructWidget<UButton>(UButton::StaticClass(), Name);
		Button->SetBackgroundColor(Tint);
		FButtonStyle Style = Button->GetStyle();
		Style.SetNormalPadding(FMargin(18.f, 9.f));
		Style.SetPressedPadding(FMargin(18.f, 10.f, 18.f, 8.f));
		Button->SetStyle(Style);
		UTextBlock* LabelBlock = MakeText(Tree, Label, 15);
		LabelBlock->SetJustification(ETextJustify::Center);
		Button->SetContent(LabelBlock);
		if (OutLabel)
		{
			*OutLabel = LabelBlock;
		}
		return Button;
	}

	/** Dark single-line text box with a hint. */
	inline UEditableTextBox* MakeInput(UWidgetTree* Tree, const FText& Hint, FName Name)
	{
		UEditableTextBox* Box = Tree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), Name);
		FEditableTextBoxStyle Style = Box->GetWidgetStyle();
		FSlateFontInfo Font = Style.TextStyle.Font;
		Font.Size = 15;
		Style.SetFont(Font);
		Style.SetPadding(FMargin(10.f, 8.f));
		Style.SetBackgroundColor(FSlateColor(FLinearColor(0.012f, 0.013f, 0.017f, 1.f)));
		Style.SetForegroundColor(FSlateColor(Text));
		Style.SetFocusedForegroundColor(FSlateColor(Text));
		Box->SetWidgetStyle(Style);
		Box->SetHintText(Hint);
		return Box;
	}

	inline UBorder* MakeBorder(UWidgetTree* Tree, const FLinearColor& Color, const FMargin& Padding, UWidget* Content = nullptr)
	{
		UBorder* Border = Tree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Border->SetBrushColor(Color);
		Border->SetPadding(Padding);
		if (Content)
		{
			Border->SetContent(Content);
		}
		return Border;
	}

	inline USpacer* MakeSpacer(UWidgetTree* Tree, float Width, float Height)
	{
		USpacer* Spacer = Tree->ConstructWidget<USpacer>(USpacer::StaticClass());
		Spacer->SetSize(FVector2D(Width, Height));
		return Spacer;
	}

	inline UVerticalBoxSlot* AddRow(UVerticalBox* Box, UWidget* Child, const FMargin& Padding = FMargin(0.f, 0.f, 0.f, 10.f), bool bFill = false)
	{
		UVerticalBoxSlot* Slot = Box->AddChildToVerticalBox(Child);
		Slot->SetPadding(Padding);
		Slot->SetHorizontalAlignment(HAlign_Fill);
		Slot->SetSize(FSlateChildSize(bFill ? ESlateSizeRule::Fill : ESlateSizeRule::Automatic));
		return Slot;
	}

	inline UHorizontalBoxSlot* AddColumn(UHorizontalBox* Box, UWidget* Child, const FMargin& Padding = FMargin(0.f, 0.f, 10.f, 0.f), bool bFill = false)
	{
		UHorizontalBoxSlot* Slot = Box->AddChildToHorizontalBox(Child);
		Slot->SetPadding(Padding);
		Slot->SetVerticalAlignment(VAlign_Center);
		Slot->SetSize(FSlateChildSize(bFill ? ESlateSizeRule::Fill : ESlateSizeRule::Automatic));
		return Slot;
	}

	/**
	 * Full-screen dark background with a centered panel of the given size, returning the panel's
	 * vertical box to fill. Sets it as the tree's root.
	 */
	inline UVerticalBox* MakeScreen(UWidgetTree* Tree, float Width, float Height)
	{
		UOverlay* Root = Tree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("Root"));
		Tree->RootWidget = Root;

		UBorder* Backdrop = MakeBorder(Tree, Background, FMargin(0.f));
		UOverlaySlot* BackdropSlot = Root->AddChildToOverlay(Backdrop);
		BackdropSlot->SetHorizontalAlignment(HAlign_Fill);
		BackdropSlot->SetVerticalAlignment(VAlign_Fill);

		USizeBox* Size = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		Size->SetWidthOverride(Width);
		Size->SetHeightOverride(Height);
		UOverlaySlot* PanelSlot = Root->AddChildToOverlay(Size);
		PanelSlot->SetHorizontalAlignment(HAlign_Center);
		PanelSlot->SetVerticalAlignment(VAlign_Center);

		UVerticalBox* Content = Tree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		Size->SetContent(MakeBorder(Tree, Panel, FMargin(32.f, 28.f), Content));
		return Content;
	}

	/**
	 * The usual copy icon (two overlapping outlined squares, like the ⧉ glyph), drawn with widgets
	 * because the engine's default font has no ⧉ character.
	 */
	inline UWidget* MakeCopyIcon(UWidgetTree* Tree, const FLinearColor& Color = Text, float Size = 15.f)
	{
		UOverlay* Icon = Tree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
		const float SquareSize = FMath::RoundToFloat(Size * 0.68f);

		auto AddSquare = [&](EHorizontalAlignment HAlign, EVerticalAlignment VAlign)
		{
			FSlateBrush Brush;
			Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
			Brush.TintColor = FSlateColor(FLinearColor::Transparent); // outline only
			Brush.OutlineSettings = FSlateBrushOutlineSettings(FVector4(2.f, 2.f, 2.f, 2.f), FSlateColor(Color), 1.5f);
			Brush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;

			UBorder* Square = Tree->ConstructWidget<UBorder>(UBorder::StaticClass());
			Square->SetBrush(Brush);
			USizeBox* SquareBox = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
			SquareBox->SetWidthOverride(SquareSize);
			SquareBox->SetHeightOverride(SquareSize);
			SquareBox->SetContent(Square);

			UOverlaySlot* Slot = Icon->AddChildToOverlay(SquareBox);
			Slot->SetHorizontalAlignment(HAlign);
			Slot->SetVerticalAlignment(VAlign);
		};
		AddSquare(HAlign_Right, VAlign_Top);    // back sheet
		AddSquare(HAlign_Left, VAlign_Bottom);  // front sheet

		USizeBox* IconBox = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		IconBox->SetWidthOverride(Size);
		IconBox->SetHeightOverride(Size);
		IconBox->SetContent(Icon);
		return IconBox;
	}

	/** "Name: message" (own messages in the accent color), or a grey line for "joined / left / kicked". Keeps the last 200. */
	inline void AddChatLine(UWidgetTree* Tree, UScrollBox* ChatList, const FSteamLobbyChatMessage& Message, bool bOwnMessage)
	{
		if (!ChatList)
		{
			return;
		}
		const FText Line = Message.bIsSystem
			? FText::FromString(Message.Message)
			: FText::Format(NSLOCTEXT("SteamLobbiesUI", "ChatLine", "{0}: {1}"), FText::FromString(Message.SenderName), FText::FromString(Message.Message));
		UTextBlock* LineText = MakeText(Tree, Line, 14, Message.bIsSystem ? Muted : (bOwnMessage ? Accent : Text));
		LineText->SetAutoWrapText(true);
		ChatList->AddChild(LineText);
		while (ChatList->GetChildrenCount() > 200)
		{
			ChatList->RemoveChildAt(0);
		}
		ChatList->ScrollToEnd();
	}

	/** Small padlock (a shackle over a body), drawn with widgets because the default font has no lock glyph. */
	inline UWidget* MakeLockIcon(UWidgetTree* Tree, const FLinearColor& Color = Muted, float Size = 14.f)
	{
		UVerticalBox* Icon = Tree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());

		FSlateBrush ShackleBrush;
		ShackleBrush.DrawAs = ESlateBrushDrawType::RoundedBox;
		ShackleBrush.TintColor = FSlateColor(FLinearColor::Transparent);
		ShackleBrush.OutlineSettings = FSlateBrushOutlineSettings(FVector4(Size * 0.3f, Size * 0.3f, 0.f, 0.f), FSlateColor(Color), 1.5f);
		ShackleBrush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
		UBorder* Shackle = Tree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Shackle->SetBrush(ShackleBrush);
		USizeBox* ShackleBox = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		ShackleBox->SetWidthOverride(FMath::RoundToFloat(Size * 0.6f));
		ShackleBox->SetHeightOverride(FMath::RoundToFloat(Size * 0.45f));
		ShackleBox->SetContent(Shackle);
		UVerticalBoxSlot* ShackleSlot = Icon->AddChildToVerticalBox(ShackleBox);
		ShackleSlot->SetHorizontalAlignment(HAlign_Center);

		FSlateBrush BodyBrush;
		BodyBrush.DrawAs = ESlateBrushDrawType::RoundedBox;
		BodyBrush.TintColor = FSlateColor(Color);
		BodyBrush.OutlineSettings = FSlateBrushOutlineSettings(FVector4(2.f, 2.f, 2.f, 2.f), FSlateColor(Color), 0.f);
		BodyBrush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
		UBorder* Body = Tree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Body->SetBrush(BodyBrush);
		USizeBox* BodyBox = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		BodyBox->SetWidthOverride(Size * 0.85f);
		BodyBox->SetHeightOverride(FMath::RoundToFloat(Size * 0.55f));
		BodyBox->SetContent(Body);
		UVerticalBoxSlot* BodySlot = Icon->AddChildToVerticalBox(BodyBox);
		BodySlot->SetHorizontalAlignment(HAlign_Center);

		USizeBox* IconBox = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		IconBox->SetWidthOverride(Size);
		IconBox->SetHeightOverride(Size);
		IconBox->SetContent(Icon);
		return IconBox;
	}

	/** Button width so short labels don't make tiny buttons. */
	inline USizeBox* MinWidth(UWidgetTree* Tree, UWidget* Child, float Width)
	{
		USizeBox* Size = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		Size->SetMinDesiredWidth(Width);
		Size->SetContent(Child);
		return Size;
	}

	/**
	 * False when the WBP already handles this button's On Clicked in its graph (Blueprint events are bound
	 * before NativeOnInitialized): the C++ then leaves that click to the WBP instead of acting twice
	 * (e.g. Ready toggled by both, so it flips straight back).
	 */
	inline bool IsClickFree(const UButton* Button)
	{
		return Button && !Button->OnClicked.IsBound();
	}

	/**
	 * A WBP that has the button but didn't name its label "<Button>Text": use the first Text Block inside
	 * the button, so labels like Ready / Not ready still switch. Leaves an existing binding alone.
	 */
	inline void FindButtonLabel(UButton* Button, TObjectPtr<UTextBlock>& Label)
	{
		if (Label || !Button)
		{
			return;
		}
		TArray<UWidget*> Pending = { Button };
		for (int32 Index = 0; Index < Pending.Num(); ++Index)
		{
			if (UTextBlock* TextBlock = Cast<UTextBlock>(Pending[Index]))
			{
				Label = TextBlock;
				return;
			}
			if (const UPanelWidget* Container = Cast<UPanelWidget>(Pending[Index]))
			{
				for (int32 Child = 0; Child < Container->GetChildrenCount(); ++Child)
				{
					Pending.Add(Container->GetChildAt(Child));
				}
			}
		}
	}
}
