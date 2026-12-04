#include "UI/CinderSettingsScreen.h"

#include "Blueprint/WidgetTree.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Player/BossTestPlayerController.h"
#include "Settings/CinderSettings.h"
#include "UI/CinderButton.h"
#include "UI/CinderOptionRow.h"
#include "UI/CinderStyle.h"

#define LOCTEXT_NAMESPACE "Cinderwake"

namespace
{
	constexpr float SettingsPanelWidth = 1180.f;
	constexpr float BindNameWidth = 360.f;
	constexpr float BindCellWidth = 200.f;
	constexpr int32 BindFont = 22;

	UCinderSettings* CinderSettingsNow()
	{
		return UCinderSettings::Get();
	}

	TArray<FText> SettingsOffOn()
	{
		return { LOCTEXT("Off", "Off"), LOCTEXT("On", "On") };
	}

	// From..100 in steps of 5, with a percent sign or without.
	TArray<FText> PercentSteps(int32 From, bool bSign)
	{
		TArray<FText> Values;
		for (int32 V = From; V <= 100; V += CinderOptions::PercentStep)
		{
			Values.Add(bSign ? FText::Format(LOCTEXT("Percent", "{0}%"), FText::AsNumber(V)) : FText::AsNumber(V));
		}
		return Values;
	}

	// 0.1 to 3.0 in steps of 0.1.
	TArray<FText> SensitivitySteps()
	{
		FNumberFormattingOptions OneDecimal;
		OneDecimal.MinimumFractionalDigits = 1;
		OneDecimal.MaximumFractionalDigits = 1;
		TArray<FText> Values;
		for (int32 Tenths = 1; Tenths <= 30; ++Tenths)
		{
			Values.Add(FText::AsNumber(Tenths / 10.f, &OneDecimal));
		}
		return Values;
	}

	int32 SensitivityIndex(float Value)
	{
		return FMath::Clamp(FMath::RoundToInt32(Value * 10.f) - 1, 0, 29);
	}

	TArray<FText> QualitySteps()
	{
		return { CinderOptions::QualityName(0), CinderOptions::QualityName(1), CinderOptions::QualityName(2), CinderOptions::QualityName(3) };
	}

	FText SettingsResolutionText(const FIntPoint& R)
	{
		return FText::Format(LOCTEXT("Resolution", "{0} x {1}"), FText::AsNumber(R.X, &FNumberFormattingOptions::DefaultNoGrouping()),
			FText::AsNumber(R.Y, &FNumberFormattingOptions::DefaultNoGrouping()));
	}

	const EWindowMode::Type SettingsWindowModes[] = { EWindowMode::Fullscreen, EWindowMode::WindowedFullscreen, EWindowMode::Windowed };
}

// ---- Settings ----

UCinderSettingsScreen::UCinderSettingsScreen(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bIsBackHandler = true;
	bAutoRestoreFocus = true; // back from the key capture, the slot that opened it has the focus again
}

void UCinderSettingsScreen::Build(UOverlay& Root)
{
	AddShade(Root, 0.82f);
	USizeBox* PanelBox = WidgetTree->ConstructWidget<USizeBox>();
	PanelBox->SetWidthOverride(SettingsPanelWidth);
	UOverlaySlot* PanelSlot = Root.AddChildToOverlay(PanelBox);
	PanelSlot->SetHorizontalAlignment(HAlign_Center);
	PanelSlot->SetVerticalAlignment(VAlign_Fill);
	PanelSlot->SetPadding(FMargin(0.f, 70.f, 0.f, 120.f));
	UVerticalBox* Panel = WidgetTree->ConstructWidget<UVerticalBox>();
	PanelBox->SetContent(Panel);

	AddText(*Panel, LOCTEXT("SettingsTitle", "SETTINGS"), CinderStyle::Title(52), CinderStyle::Ember, FMargin(0.f, 0.f, 0.f, 20.f));
	UHorizontalBox* TabRow = WidgetTree->ConstructWidget<UHorizontalBox>();
	Panel->AddChildToVerticalBox(TabRow)->SetPadding(FMargin(0.f, 0.f, 0.f, 26.f));
	const FText TabNames[] = { LOCTEXT("TabGraphics", "Graphics"), LOCTEXT("TabDisplay", "Display"), LOCTEXT("TabAudio", "Audio"),
		LOCTEXT("TabControls", "Controls") };
	for (int32 T = 0; T < static_cast<int32>(ECinderSettingsTab::Count); ++T)
	{
		UCinderButton* TabButton = AddButton(*TabRow, TabNames[T], [this, T]() { ShowTab(static_cast<ECinderSettingsTab>(T), false); },
			FMargin(0.f, 0.f, 44.f, 0.f));
		TabButton->SetFontSize(26);
		TabButtons.Add(TabButton);
	}

	Scroll = WidgetTree->ConstructWidget<UScrollBox>();
	Scroll->SetScrollWhenFocusChanges(EScrollWhenFocusChanges::InstantScroll);
	Body = WidgetTree->ConstructWidget<UVerticalBox>();
	Scroll->AddChild(Body);
	UVerticalBoxSlot* ScrollSlot = Panel->AddChildToVerticalBox(Scroll);
	ScrollSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

	AddPrompts(Root, {
		{ LOCTEXT("KeyArrows", "Arrows"), LOCTEXT("KeyDPad", "D-pad"), LOCTEXT("PromptChange", "Change") },
		UCinderPromptBar::Select(),
		UCinderPromptBar::Back(),
		{ FText::GetEmpty(), LOCTEXT("KeyShoulders", "LB RB"), LOCTEXT("PromptTabs", "Tabs") },
	});
	ShowTab(ECinderSettingsTab::Graphics, false);
}

void UCinderSettingsScreen::ShowTab(ECinderSettingsTab NewTab, bool bFocusBody)
{
	Tab = NewTab;
	for (int32 T = 0; T < TabButtons.Num(); ++T)
	{
		TabButtons[T]->SetChosen(T == static_cast<int32>(Tab));
	}
	// The last tab's rows go; only the tabs stay in the screen's button list.
	Buttons.RemoveAll([this](const TObjectPtr<UCinderButton>& B) { return !TabButtons.Contains(B); });
	Rows.Reset();
	SlotButtons.Reset();
	SlotFor.Reset();
	Body->ClearChildren();
	switch (Tab)
	{
	case ECinderSettingsTab::Graphics: BuildGraphics(); break;
	case ECinderSettingsTab::Display: BuildDisplay(); break;
	case ECinderSettingsTab::Audio: BuildAudio(); break;
	case ECinderSettingsTab::Controls: BuildControls(); break;
	default: break;
	}
	Scroll->ScrollToStart();
	if (bFocusBody)
	{
		if (UWidget* First = NativeGetDesiredFocusTarget())
		{
			First->SetFocus();
		}
	}
}

UCinderOptionRow* UCinderSettingsScreen::AddRow(const FText& Name, TArray<FText> Values, TFunction<int32()> Getter, TFunction<void(int32)> Setter,
	const FText& CustomText)
{
	UCinderOptionRow* Row = WidgetTree->ConstructWidget<UCinderOptionRow>(UCinderOptionRow::StaticClass());
	Row->Setup(Name, MoveTemp(Values), MoveTemp(Getter), MoveTemp(Setter), CustomText);
	Row->OnStepped = [this]() { RefreshRows(); };
	Body->AddChildToVerticalBox(Row)->SetPadding(FMargin(0.f, 3.f));
	Rows.Add(Row);
	return Row;
}

void UCinderSettingsScreen::AddHeading(const FText& Text)
{
	AddText(*Body, Text, CinderStyle::Body(15, true), CinderStyle::Dim, FMargin(18.f, 18.f, 0.f, 6.f));
}

void UCinderSettingsScreen::BuildGraphics()
{
	AddRow(LOCTEXT("Quality", "Overall quality"), QualitySteps(),
		[]() { const int32 Level = CinderSettingsNow()->GetOverallScalabilityLevel(); return Level >= 0 && Level <= 3 ? Level : INDEX_NONE; },
		[](int32 I) { CinderSettingsNow()->SetOverallScalabilityLevel(I); CinderSettingsNow()->ApplyNonResolutionSettings(); },
		CinderOptions::QualityName(INDEX_NONE));

	struct FGroup
	{
		FText Name;
		int32 (UGameUserSettings::*Get)() const;
		void (UGameUserSettings::*Set)(int32);
	};
	const FGroup Groups[] = {
		{ LOCTEXT("Shadows", "Shadows"), &UGameUserSettings::GetShadowQuality, &UGameUserSettings::SetShadowQuality },
		{ LOCTEXT("Lighting", "Lighting"), &UGameUserSettings::GetGlobalIlluminationQuality, &UGameUserSettings::SetGlobalIlluminationQuality },
		{ LOCTEXT("Reflections", "Reflections"), &UGameUserSettings::GetReflectionQuality, &UGameUserSettings::SetReflectionQuality },
		{ LOCTEXT("Effects", "Effects"), &UGameUserSettings::GetVisualEffectQuality, &UGameUserSettings::SetVisualEffectQuality },
		{ LOCTEXT("PostProcessing", "Post-processing"), &UGameUserSettings::GetPostProcessingQuality, &UGameUserSettings::SetPostProcessingQuality },
		{ LOCTEXT("Textures", "Textures"), &UGameUserSettings::GetTextureQuality, &UGameUserSettings::SetTextureQuality },
		{ LOCTEXT("AntiAliasing", "Anti-aliasing"), &UGameUserSettings::GetAntiAliasingQuality, &UGameUserSettings::SetAntiAliasingQuality },
	};
	for (const FGroup& Group : Groups)
	{
		AddRow(Group.Name, QualitySteps(),
			[Get = Group.Get]() { return FMath::Clamp((CinderSettingsNow()->*Get)(), 0, 3); },
			[Set = Group.Set](int32 I) { (CinderSettingsNow()->*Set)(I); CinderSettingsNow()->ApplyNonResolutionSettings(); });
	}

	AddRow(LOCTEXT("RenderResolution", "Render resolution"), PercentSteps(CinderOptions::MinRenderScale, true),
		[]()
		{
			float Normalized = 0.f, Value = 100.f, Min = 0.f, Max = 100.f;
			CinderSettingsNow()->GetResolutionScaleInformationEx(Normalized, Value, Min, Max);
			return FMath::Clamp(FMath::RoundToInt32((Value - CinderOptions::MinRenderScale) / CinderOptions::PercentStep), 0, 10);
		},
		[](int32 I)
		{
			CinderSettingsNow()->SetResolutionScaleValueEx(static_cast<float>(CinderOptions::MinRenderScale + I * CinderOptions::PercentStep));
			CinderSettingsNow()->ApplyNonResolutionSettings();
		});
	AddRow(LOCTEXT("MotionBlur", "Motion blur"), SettingsOffOn(),
		[]() { return CinderSettingsNow()->IsMotionBlurOn() ? 1 : 0; },
		[](int32 I) { CinderSettingsNow()->SetMotionBlur(I == 1); });
}

void UCinderSettingsScreen::BuildDisplay()
{
	// The resolutions on offer depend on the window mode: the monitor's own modes in fullscreen, sizes that fit the
	// desktop in a window, and only the desktop's size borderless.
	const EWindowMode::Type Mode = CinderSettingsNow()->GetFullscreenMode();
	TArray<FIntPoint> Sizes;
	if (Mode == EWindowMode::Fullscreen)
	{
		UKismetSystemLibrary::GetSupportedFullscreenResolutions(Sizes);
	}
	else if (Mode == EWindowMode::Windowed)
	{
		UKismetSystemLibrary::GetConvenientWindowedResolutions(Sizes);
	}
	const FIntPoint Current = Mode == EWindowMode::WindowedFullscreen ? CinderSettingsNow()->GetDesktopResolution() : CinderSettingsNow()->GetScreenResolution();
	if (Mode == EWindowMode::WindowedFullscreen)
	{
		Sizes = { Current };
	}
	Sizes.AddUnique(Current);
	Sizes.Sort([](const FIntPoint& A, const FIntPoint& B) { return A.X != B.X ? A.X < B.X : A.Y < B.Y; });
	TArray<FText> SizeNames;
	for (const FIntPoint& Size : Sizes)
	{
		SizeNames.Add(SettingsResolutionText(Size));
	}
	AddRow(LOCTEXT("ResolutionRow", "Resolution"), SizeNames,
		[Sizes]() { return Sizes.IndexOfByKey(CinderSettingsNow()->GetScreenResolution()); },
		[Sizes](int32 I) { CinderSettingsNow()->SetScreenResolution(Sizes[I]); CinderSettingsNow()->ApplyResolutionSettings(false); },
		SettingsResolutionText(Current));

	UCinderOptionRow* WindowRow = AddRow(LOCTEXT("WindowMode", "Window mode"),
		{ LOCTEXT("Fullscreen", "Fullscreen"), LOCTEXT("Borderless", "Borderless"), LOCTEXT("Windowed", "Windowed") },
		[]()
		{
			const EWindowMode::Type Now = CinderSettingsNow()->GetFullscreenMode();
			for (int32 I = 0; I < static_cast<int32>(UE_ARRAY_COUNT(SettingsWindowModes)); ++I)
			{
				if (SettingsWindowModes[I] == Now)
				{
					return I;
				}
			}
			return 0;
		},
		[](int32 I)
		{
			CinderSettingsNow()->SetFullscreenMode(SettingsWindowModes[I]);
			if (SettingsWindowModes[I] == EWindowMode::WindowedFullscreen)
			{
				CinderSettingsNow()->SetScreenResolution(CinderSettingsNow()->GetDesktopResolution());
			}
			CinderSettingsNow()->ApplyResolutionSettings(false);
		});
	// A new window mode offers other resolutions: the tab is rebuilt, with the focus kept on this row.
	WindowRow->OnStepped = [this]()
	{
		ShowTab(ECinderSettingsTab::Display, false);
		if (UCinderOptionRow* Row = FindRow(TEXT("Window mode")))
		{
			Row->SetFocus();
		}
	};

	AddRow(LOCTEXT("VSync", "Vsync"), SettingsOffOn(),
		[]() { return CinderSettingsNow()->IsVSyncEnabled() ? 1 : 0; },
		[](int32 I) { CinderSettingsNow()->SetVSyncEnabled(I == 1); CinderSettingsNow()->ApplyNonResolutionSettings(); });

	TArray<FText> CapNames;
	for (const int32 Cap : CinderOptions::FrameCaps())
	{
		CapNames.Add(Cap > 0 ? FText::AsNumber(Cap) : LOCTEXT("Unlimited", "Unlimited"));
	}
	AddRow(LOCTEXT("FrameCap", "Frame cap"), CapNames,
		[]() { return CinderOptions::FrameCaps().IndexOfByKey(FMath::RoundToInt32(CinderSettingsNow()->GetFrameRateLimit())); },
		[](int32 I) { CinderSettingsNow()->SetFrameRateLimit(static_cast<float>(CinderOptions::FrameCaps()[I])); CinderSettingsNow()->ApplyNonResolutionSettings(); },
		FText::AsNumber(FMath::RoundToInt32(CinderSettingsNow()->GetFrameRateLimit())));
	AddRow(LOCTEXT("Brightness", "Brightness"), PercentSteps(0, false),
		[]() { return CinderSettingsNow()->GetBrightness() / CinderOptions::PercentStep; },
		[](int32 I) { CinderSettingsNow()->SetBrightness(I * CinderOptions::PercentStep); });
}

void UCinderSettingsScreen::BuildAudio()
{
	const TPair<FText, ECinderVolume> Volumes[] = {
		{ LOCTEXT("Master", "Master volume"), ECinderVolume::Master },
		{ LOCTEXT("Music", "Music"), ECinderVolume::Music },
		{ LOCTEXT("EffectsVolume", "Effects"), ECinderVolume::Effects },
		{ LOCTEXT("Voice", "Voice"), ECinderVolume::Voice },
	};
	for (const TPair<FText, ECinderVolume>& Volume : Volumes)
	{
		AddRow(Volume.Key, PercentSteps(0, false),
			[Which = Volume.Value]() { return CinderSettingsNow()->GetVolume(Which) / CinderOptions::PercentStep; },
			[Which = Volume.Value](int32 I) { CinderSettingsNow()->SetVolume(Which, I * CinderOptions::PercentStep); });
	}
}

void UCinderSettingsScreen::BuildControls()
{
	AddHeading(LOCTEXT("Camera", "CAMERA"));
	AddRow(LOCTEXT("MouseSensitivity", "Mouse sensitivity"), SensitivitySteps(),
		[]() { return SensitivityIndex(CinderSettingsNow()->GetMouseSensitivity()); },
		[](int32 I) { CinderSettingsNow()->SetMouseSensitivity((I + 1) / 10.f); });
	AddRow(LOCTEXT("InvertY", "Invert Y"), SettingsOffOn(),
		[]() { return CinderSettingsNow()->IsInvertY() ? 1 : 0; },
		[](int32 I) { CinderSettingsNow()->SetInvertY(I == 1); });
	AddRow(LOCTEXT("StickSensitivity", "Stick sensitivity"), SensitivitySteps(),
		[]() { return SensitivityIndex(CinderSettingsNow()->GetStickSensitivity()); },
		[](int32 I) { CinderSettingsNow()->SetStickSensitivity((I + 1) / 10.f); });
	AddRow(LOCTEXT("ScreenShake", "Screen shake"), SettingsOffOn(),
		[]() { return CinderSettingsNow()->IsScreenShakeOn() ? 1 : 0; },
		[](int32 I) { CinderSettingsNow()->SetScreenShake(I == 1); });

	AddHeading(LOCTEXT("ButtonsHeading", "BUTTONS"));
	auto AddCell = [this](UHorizontalBox& Line, UWidget* Content)
	{
		USizeBox* Cell = WidgetTree->ConstructWidget<USizeBox>();
		Cell->SetWidthOverride(BindCellWidth);
		Cell->SetContent(Content);
		Line.AddChildToHorizontalBox(Cell)->SetVerticalAlignment(VAlign_Center);
	};
	auto AddLine = [this](const FText& Name, const FLinearColor& NameColour)
	{
		UHorizontalBox* Line = WidgetTree->ConstructWidget<UHorizontalBox>();
		USizeBox* NameBox = WidgetTree->ConstructWidget<USizeBox>();
		NameBox->SetWidthOverride(BindNameWidth);
		NameBox->SetContent(CinderStyle::MakeText(*WidgetTree, Name, CinderStyle::Body(BindFont), NameColour));
		Line->AddChildToHorizontalBox(NameBox)->SetVerticalAlignment(VAlign_Center);
		Body->AddChildToVerticalBox(Line)->SetPadding(FMargin(18.f, 2.f, 0.f, 2.f));
		return Line;
	};

	UHorizontalBox* Header = AddLine(FText::GetEmpty(), CinderStyle::Dim);
	for (const FText& Column : { LOCTEXT("ColKey", "Key"), LOCTEXT("ColAlt", "Alternate"), LOCTEXT("ColPad", "Gamepad") })
	{
		AddCell(*Header, CinderStyle::MakeText(*WidgetTree, Column, CinderStyle::Body(15, true), CinderStyle::Dim));
	}
	for (int32 A = 0; A < FCinderBindings::NumActions; ++A)
	{
		const ECinderAction Action = static_cast<ECinderAction>(A);
		UHorizontalBox* Line = AddLine(CinderActionLabel(Action), CinderStyle::Ash);
		for (const EBindSlot BindSlot : { EBindSlot::Key, EBindSlot::AltKey, EBindSlot::Pad })
		{
			if (BindSlot == EBindSlot::Pad && !FCinderBindings::HasPadSlot(Action))
			{
				AddCell(*Line, CinderStyle::MakeText(*WidgetTree, LOCTEXT("LeftStick", "Left stick"), CinderStyle::Body(BindFont), CinderStyle::Dim));
				continue;
			}
			UCinderButton* Button = WidgetTree->ConstructWidget<UCinderButton>(UCinderButton::StaticClass());
			Button->SetFontSize(BindFont);
			Button->SetBarShown(false);
			Button->OnClicked().AddWeakLambda(this, [this, Action, BindSlot]() { OpenCapture(Action, BindSlot); });
			AddCell(*Line, Button);
			SlotButtons.Add(Button);
			SlotFor.Add({ Action, BindSlot });
		}
	}
	AddButton(*Body, LOCTEXT("ResetControls", "Reset controls"), [this]()
	{
		CinderSettingsNow()->ResetControls();
		RefreshRows();
	}, FMargin(0.f, 22.f, 0.f, 8.f))->SetFontSize(24);
	RefreshRows();
}

void UCinderSettingsScreen::RefreshRows()
{
	for (UCinderOptionRow* Row : Rows)
	{
		Row->Refresh();
	}
	if (const UCinderSettings* S = CinderSettingsNow())
	{
		for (int32 I = 0; I < SlotButtons.Num(); ++I)
		{
			SlotButtons[I]->SetLabel(CinderKeyLabel(S->GetBindings().Get(SlotFor[I].Key, SlotFor[I].Value)));
		}
	}
}

UCinderOptionRow* UCinderSettingsScreen::FindRow(const FString& Name) const
{
	for (UCinderOptionRow* Row : Rows)
	{
		if (Row && Row->GetName().ToString() == Name)
		{
			return Row;
		}
	}
	return nullptr;
}

UCinderButton* UCinderSettingsScreen::FindSlot(ECinderAction Action, EBindSlot InSlot) const
{
	const int32 Index = SlotFor.IndexOfByKey(TPair<ECinderAction, EBindSlot>(Action, InSlot));
	return SlotButtons.IsValidIndex(Index) ? SlotButtons[Index].Get() : nullptr;
}

void UCinderSettingsScreen::OpenCapture(ECinderAction Action, EBindSlot InSlot)
{
	if (ABossTestPlayerController* C = Controller())
	{
		if (UCinderKeyCapture* Capture = Cast<UCinderKeyCapture>(C->PushScreen(UCinderKeyCapture::StaticClass())))
		{
			Capture->Begin(Action, InSlot);
		}
	}
}

void UCinderSettingsScreen::OnBack()
{
	// Everything already took effect; leaving writes it to the settings file.
	if (UCinderSettings* S = CinderSettingsNow())
	{
		S->SaveSettings();
	}
	DeactivateWidget();
}

void UCinderSettingsScreen::NativeOnActivated()
{
	Super::NativeOnActivated();
	RefreshRows(); // back from the key capture, a binding may have moved
}

UWidget* UCinderSettingsScreen::NativeGetDesiredFocusTarget() const
{
	if (Rows.Num() > 0)
	{
		return Rows[0];
	}
	if (SlotButtons.Num() > 0)
	{
		return SlotButtons[0];
	}
	return TabButtons.IsValidIndex(static_cast<int32>(Tab)) ? TabButtons[static_cast<int32>(Tab)].Get() : nullptr;
}

FReply UCinderSettingsScreen::NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& KeyEvent)
{
	// The shoulder buttons step through the tabs, wrapping around.
	const FKey Key = KeyEvent.GetKey();
	if (Key == EKeys::Gamepad_LeftShoulder || Key == EKeys::Gamepad_RightShoulder)
	{
		const int32 Count = static_cast<int32>(ECinderSettingsTab::Count);
		const int32 Delta = Key == EKeys::Gamepad_RightShoulder ? 1 : Count - 1;
		ShowTab(static_cast<ECinderSettingsTab>((static_cast<int32>(Tab) + Delta) % Count), true);
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(Geometry, KeyEvent);
}

// ---- The key capture ----

UCinderKeyCapture::UCinderKeyCapture(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetIsFocusable(true); // it takes the keys itself
}

void UCinderKeyCapture::Build(UOverlay& Root)
{
	SetVisibility(ESlateVisibility::Visible); // so a mouse button lands on it
	AddShade(Root, 0.86f);
	UVerticalBox* Middle = AddColumn(Root, HAlign_Center, VAlign_Center, FMargin(0.f, 0.f, 0.f, 60.f));
	Line = AddText(*Middle, FText::GetEmpty(), CinderStyle::Body(34), CinderStyle::Ash, FMargin(0.f, 0.f, 0.f, 14.f));
	Line->SetJustification(ETextJustify::Center);
	Hint = AddText(*Middle, FText::GetEmpty(), CinderStyle::Body(20), CinderStyle::Dim);
	Hint->SetJustification(ETextJustify::Center);
	AddPrompts(Root, { { CinderKeyLabel(EKeys::Escape), CinderKeyLabel(EKeys::Gamepad_Special_Right), LOCTEXT("PromptCancel", "Cancel") } });
}

void UCinderKeyCapture::Begin(ECinderAction Action, EBindSlot InSlot)
{
	TargetAction = Action;
	TargetSlot = InSlot;
	const bool bPad = TargetSlot == EBindSlot::Pad;
	Line->SetText(FText::Format(bPad ? LOCTEXT("PressButtonFor", "Press a button for {0}") : LOCTEXT("PressKeyFor", "Press a key for {0}"),
		CinderActionLabel(Action)));
	Hint->SetText(bPad ? LOCTEXT("PadHint", "Any button but Start") : LOCTEXT("KeyHint", "Any key or mouse button but Esc"));
	Hint->SetColorAndOpacity(FSlateColor(CinderStyle::Dim));
}

FText UCinderKeyCapture::GetHint() const
{
	return Hint ? Hint->GetText() : FText::GetEmpty();
}

bool UCinderKeyCapture::OfferKey(const FKey& Key)
{
	const bool bPad = TargetSlot == EBindSlot::Pad;
	// Esc and Start always cancel; B does too while a keyboard slot waits (it can't go there anyway).
	if (Key == EKeys::Escape || Key == EKeys::Gamepad_Special_Right || (!bPad && Key == EKeys::Gamepad_FaceButton_Right))
	{
		DeactivateWidget();
		return true;
	}
	if (UCinderSettings* S = UCinderSettings::Get(); S && S->Bind(TargetAction, TargetSlot, Key))
	{
		DeactivateWidget();
		return true;
	}
	Hint->SetText(bPad ? LOCTEXT("NotAButton", "That can't be used here: press a gamepad button") : LOCTEXT("NotAKey", "That can't be used here: press a key or mouse button"));
	Hint->SetColorAndOpacity(FSlateColor(CinderStyle::Ember));
	return false;
}

UWidget* UCinderKeyCapture::NativeGetDesiredFocusTarget() const
{
	return const_cast<UCinderKeyCapture*>(this);
}

namespace
{
	// Every key and mouse button goes to the waiting capture and nowhere else; the sticks do nothing meanwhile.
	class FCinderCaptureListener : public IInputProcessor
	{
	public:
		explicit FCinderCaptureListener(UCinderKeyCapture* InCapture) : Capture(InCapture) {}

		virtual void Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override {}
		virtual bool HandleKeyDownEvent(FSlateApplication& SlateApp, const FKeyEvent& Event) override { return Pass(Event.GetKey(), true, Event.IsRepeat()); }
		virtual bool HandleKeyUpEvent(FSlateApplication& SlateApp, const FKeyEvent& Event) override { return Pass(Event.GetKey(), false, false); }
		virtual bool HandleMouseButtonDownEvent(FSlateApplication& SlateApp, const FPointerEvent& Event) override { return Pass(Event.GetEffectingButton(), true, false); }
		virtual bool HandleMouseButtonUpEvent(FSlateApplication& SlateApp, const FPointerEvent& Event) override { return Pass(Event.GetEffectingButton(), false, false); }
		virtual bool HandleMouseButtonDoubleClickEvent(FSlateApplication& SlateApp, const FPointerEvent& Event) override { return Pass(Event.GetEffectingButton(), true, false); }
		virtual bool HandleAnalogInputEvent(FSlateApplication& SlateApp, const FAnalogInputEvent& Event) override { return Capture.IsValid(); }
		virtual const TCHAR* GetDebugName() const override { return TEXT("CinderKeyCapture"); }

	private:
		bool Pass(const FKey& Key, bool bDown, bool bRepeat)
		{
			UCinderKeyCapture* Waiting = Capture.Get();
			if (!Waiting)
			{
				return false;
			}
			if (!bRepeat)
			{
				bDown ? Waiting->KeyPressed(Key) : Waiting->KeyReleased(Key);
			}
			return true;
		}

		TWeakObjectPtr<UCinderKeyCapture> Capture;
	};
}

void UCinderKeyCapture::NativeOnActivated()
{
	Super::NativeOnActivated();
	Down.Reset();
	if (FSlateApplication::IsInitialized() && !Listener)
	{
		// Ahead of the engine's and CommonUI's own preprocessors.
		Listener = MakeShared<FCinderCaptureListener>(this);
		FSlateApplication::Get().RegisterInputPreProcessor(Listener, EInputPreProcessorType::PreEngine);
	}
}

void UCinderKeyCapture::NativeOnDeactivated()
{
	StopListening();
	Super::NativeOnDeactivated();
}

void UCinderKeyCapture::NativeDestruct()
{
	StopListening();
	Super::NativeDestruct();
}

void UCinderKeyCapture::StopListening()
{
	// Safe from inside the listener's own event: Slate removes it once the event is done.
	if (Listener && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().UnregisterInputPreProcessor(Listener);
	}
	Listener.Reset();
}

void UCinderKeyCapture::KeyPressed(const FKey& Key)
{
	Down.Add(Key);
}

void UCinderKeyCapture::KeyReleased(const FKey& Key)
{
	if (Down.Remove(Key) > 0)
	{
		OfferKey(Key);
	}
}

#undef LOCTEXT_NAMESPACE
