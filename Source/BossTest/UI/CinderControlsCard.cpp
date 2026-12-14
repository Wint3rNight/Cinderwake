#include "UI/CinderControlsCard.h"

#include "Blueprint/WidgetTree.h"
#include "BossTestGameMode.h"
#include "CommonInputSubsystem.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Settings/CinderSettings.h"
#include "UI/CinderStyle.h"

#define LOCTEXT_NAMESPACE "Cinderwake"

namespace
{
	// The keyboard keys of an action: "RMB / F" with two, "LMB" with one, "-" with none.
	FText ControlKeyboardKeys(const FCinderBindings& Bindings, ECinderAction Action)
	{
		const FKey& Key = Bindings.Get(Action, EBindSlot::Key);
		const FKey& Alt = Bindings.Get(Action, EBindSlot::AltKey);
		if (Key.IsValid() && Alt.IsValid())
		{
			return FText::Format(INVTEXT("{0} / {1}"), CinderKeyLabel(Key), CinderKeyLabel(Alt));
		}
		return CinderKeyLabel(Key.IsValid() ? Key : Alt);
	}

	FText ControlKeys(const FCinderBindings& Bindings, ECinderAction Action, bool bPad)
	{
		return bPad ? CinderKeyLabel(Bindings.Get(Action, EBindSlot::Pad)) : ControlKeyboardKeys(Bindings, Action);
	}
}

TArray<FCinderControlLine> CinderControlLines(const FCinderBindings& Bindings, bool bPad)
{
	// The move keys in the order players say them: forward, left, back, right ("W A S D").
	auto MoveKey = [&Bindings](ECinderAction Action) { return CinderKeyLabel(Bindings.Get(Action, EBindSlot::Key)); };
	const FText MoveKeys = bPad ? LOCTEXT("LeftStick", "Left stick")
		: FText::Format(INVTEXT("{0} {1} {2} {3}"), MoveKey(ECinderAction::MoveForward), MoveKey(ECinderAction::MoveLeft),
			MoveKey(ECinderAction::MoveBack), MoveKey(ECinderAction::MoveRight));

	auto Line = [&Bindings, bPad](ECinderAction Action, const FText& Hint)
	{
		return FCinderControlLine{ CinderActionLabel(Action), ControlKeys(Bindings, Action, bPad), Hint };
	};
	return {
		{ LOCTEXT("CardMove", "Move"), MoveKeys, FText::GetEmpty() },
		{ LOCTEXT("CardCamera", "Camera"), bPad ? LOCTEXT("RightStick", "Right stick") : LOCTEXT("Mouse", "Mouse"), FText::GetEmpty() },
		Line(ECinderAction::Light, FText::GetEmpty()),
		Line(ECinderAction::Heavy, LOCTEXT("HintCharge", "press with light for a charged heavy")),
		Line(ECinderAction::Guard, LOCTEXT("HintPerfect", "press it just before a hit lands for a perfect guard")),
		Line(ECinderAction::Dodge, FText::GetEmpty()),
		Line(ECinderAction::Sprint, LOCTEXT("HintHold", "hold")),
		Line(ECinderAction::Heal, FText::GetEmpty()),
		Line(ECinderAction::LockOn, FText::GetEmpty()),
		{ LOCTEXT("CardPause", "Pause"), CinderKeyLabel(bPad ? EKeys::Gamepad_Special_Right : EKeys::Escape), FText::GetEmpty() },
	};
}

UCinderControlsCard::UCinderControlsCard(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bIsBackHandler = true;
}

void UCinderControlsCard::Build(UOverlay& Root)
{
	AddShade(Root, CinderStyle::Shade.A);
	UVerticalBox* Column = AddColumn(Root, HAlign_Left, VAlign_Center, FMargin(150.f, 0.f, 0.f, 0.f));
	AddText(*Column, LOCTEXT("ControlsTitle", "CONTROLS"), CinderStyle::Title(56), CinderStyle::Ember, FMargin(0.f, 0.f, 0.f, 30.f));

	// One row per line: the action, its keys in ember, then the hint. The text is filled in by Refresh.
	auto Cell = [this](UHorizontalBox& Row, float Width, const FSlateFontInfo& Font, const FLinearColor& Colour)
	{
		UTextBlock* Text = CinderStyle::MakeText(*WidgetTree, FText::GetEmpty(), Font, Colour);
		if (Width > 0.f)
		{
			USizeBox* Box = WidgetTree->ConstructWidget<USizeBox>();
			Box->SetWidthOverride(Width);
			Box->SetContent(Text);
			Row.AddChildToHorizontalBox(Box)->SetVerticalAlignment(VAlign_Center);
		}
		else
		{
			Row.AddChildToHorizontalBox(Text)->SetVerticalAlignment(VAlign_Center);
		}
		return Text;
	};
	const int32 NumLines = CinderControlLines(FCinderBindings::Defaults(), false).Num();
	for (int32 I = 0; I < NumLines; ++I)
	{
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		Column->AddChildToVerticalBox(Row)->SetPadding(FMargin(0.f, 5.f));
		WhatTexts.Add(Cell(*Row, 260.f, CinderStyle::Body(22), CinderStyle::Ash));
		KeyTexts.Add(Cell(*Row, 260.f, CinderStyle::Body(22, true), CinderStyle::Ember));
		HintTexts.Add(Cell(*Row, 0.f, CinderStyle::Body(18), CinderStyle::Dim));
	}

	Column->AddChildToVerticalBox(WidgetTree->ConstructWidget<USizeBox>())->SetPadding(FMargin(0.f, 14.f));
	AddButton(*Column, LOCTEXT("OK", "OK"), [this]() { Confirm(); });
	AddPrompts(Root, { UCinderPromptBar::Select(), UCinderPromptBar::Back() });
}

void UCinderControlsCard::NativeOnActivated()
{
	Super::NativeOnActivated();
	// The keys can change between showings (rebinding), and so can the device.
	if (UCommonInputSubsystem* Input = UCommonInputSubsystem::Get(GetOwningLocalPlayer()))
	{
		if (!InputMethodHandle.IsValid())
		{
			InputMethodHandle = Input->OnInputMethodChangedNative.AddUObject(this, &UCinderControlsCard::HandleInputMethod);
		}
		bPad = Input->GetCurrentInputType() == ECommonInputType::Gamepad;
	}
	Refresh();
}

void UCinderControlsCard::NativeOnDeactivated()
{
	StopListening();
	bStartsFight = false;
	Super::NativeOnDeactivated();
}

void UCinderControlsCard::NativeDestruct()
{
	StopListening();
	Super::NativeDestruct();
}

void UCinderControlsCard::StopListening()
{
	if (InputMethodHandle.IsValid())
	{
		if (UCommonInputSubsystem* Input = UCommonInputSubsystem::Get(GetOwningLocalPlayer()))
		{
			Input->OnInputMethodChangedNative.Remove(InputMethodHandle);
		}
		InputMethodHandle.Reset();
	}
}

void UCinderControlsCard::HandleInputMethod(ECommonInputType Type)
{
	const bool bNowPad = Type == ECommonInputType::Gamepad;
	if (bNowPad != bPad)
	{
		bPad = bNowPad;
		Refresh();
	}
}

void UCinderControlsCard::Refresh()
{
	const UCinderSettings* Settings = UCinderSettings::Get();
	static const FCinderBindings DefaultBindings = FCinderBindings::Defaults();
	const TArray<FCinderControlLine> Lines = CinderControlLines(Settings ? Settings->GetBindings() : DefaultBindings, bPad);
	for (int32 I = 0; I < Lines.Num() && I < KeyTexts.Num(); ++I)
	{
		WhatTexts[I]->SetText(Lines[I].What);
		KeyTexts[I]->SetText(Lines[I].Keys);
		HintTexts[I]->SetText(Lines[I].Hint);
	}
}

FString UCinderControlsCard::GetKeysShown(const FString& What) const
{
	for (int32 I = 0; I < WhatTexts.Num(); ++I)
	{
		if (WhatTexts[I] && WhatTexts[I]->GetText().ToString() == What)
		{
			return KeyTexts[I]->GetText().ToString();
		}
	}
	return FString();
}

void UCinderControlsCard::Confirm()
{
	if (!bStartsFight)
	{
		DeactivateWidget();
		return;
	}
	if (UCinderSettings* Settings = UCinderSettings::Get())
	{
		Settings->SetSeenControls(true);
		Settings->SaveSettings();
	}
	// The fight's stage change swaps this card for the fight on its own.
	if (ABossTestGameMode* M = Mode())
	{
		M->PressPlay();
	}
}

#undef LOCTEXT_NAMESPACE
