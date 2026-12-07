#include "UI/CinderScreens.h"

#include "Audio/CinderAudio.h"
#include "Audio/CinderAudioSettings.h"
#include "Blueprint/WidgetTree.h"
#include "BossTestGameMode.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Input/UIActionBindingHandle.h"
#include "Player/BossTestPlayerController.h"
#include "Settings/CinderBindings.h"
#include "Settings/CinderSettings.h"
#include "UI/CinderButton.h"
#include "UI/CinderControlsCard.h"
#include "UI/CinderSettingsScreen.h"
#include "UI/CinderStyle.h"

#define LOCTEXT_NAMESPACE "Cinderwake"

// ---- What every screen shares ----

bool UCinderScreen::Initialize()
{
	// The widgets are made here, before the base class finishes, so they exist by the time the screen first shows.
	if (!WidgetTree)
	{
		WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);
	}
	if (!WidgetTree->RootWidget)
	{
		UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>();
		WidgetTree->RootWidget = Root;
		Build(*Root);
	}
	return Super::Initialize();
}

TOptional<FUIInputConfig> UCinderScreen::GetDesiredInputConfig() const
{
	return FUIInputConfig(ECommonInputMode::Menu, EMouseCaptureMode::NoCapture);
}

UWidget* UCinderScreen::NativeGetDesiredFocusTarget() const
{
	return Buttons.Num() > 0 ? Buttons[0].Get() : nullptr;
}

bool UCinderScreen::NativeOnHandleBackAction()
{
	if (!bIsBackHandler)
	{
		return false;
	}
	CinderAudio::PlayMenu(this, ECinderMenuSound::Back);
	OnBack();
	return true;
}

UCinderButton* UCinderScreen::FindButton(const FString& Label) const
{
	for (UCinderButton* Button : Buttons)
	{
		if (Button && Button->GetLabel().ToString() == Label)
		{
			return Button;
		}
	}
	return nullptr;
}

UVerticalBox* UCinderScreen::AddColumn(UOverlay& Root, EHorizontalAlignment Across, EVerticalAlignment Down, const FMargin& Padding)
{
	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>();
	UOverlaySlot* Slot = Root.AddChildToOverlay(Column);
	Slot->SetHorizontalAlignment(Across);
	Slot->SetVerticalAlignment(Down);
	Slot->SetPadding(Padding);
	return Column;
}

UTextBlock* UCinderScreen::AddText(UPanelWidget& To, const FText& Text, const FSlateFontInfo& Font, const FLinearColor& Colour, const FMargin& Padding)
{
	UTextBlock* Block = CinderStyle::MakeText(*WidgetTree, Text, Font, Colour);
	UPanelSlot* Slot = To.AddChild(Block);
	if (UVerticalBoxSlot* V = Cast<UVerticalBoxSlot>(Slot))
	{
		V->SetPadding(Padding);
	}
	else if (UHorizontalBoxSlot* H = Cast<UHorizontalBoxSlot>(Slot))
	{
		H->SetPadding(Padding);
	}
	return Block;
}

UCinderButton* UCinderScreen::AddButton(UPanelWidget& To, const FText& Label, TFunction<void()> OnClick, const FMargin& Padding)
{
	UCinderButton* Button = WidgetTree->ConstructWidget<UCinderButton>(UCinderButton::StaticClass());
	Button->SetLabel(Label);
	Button->OnClicked().AddWeakLambda(this, [OnClick = MoveTemp(OnClick)]() { OnClick(); });
	UPanelSlot* Slot = To.AddChild(Button);
	if (UVerticalBoxSlot* V = Cast<UVerticalBoxSlot>(Slot))
	{
		V->SetPadding(Padding);
		V->SetHorizontalAlignment(HAlign_Left);
	}
	else if (UHorizontalBoxSlot* H = Cast<UHorizontalBoxSlot>(Slot))
	{
		H->SetPadding(Padding);
	}
	Buttons.Add(Button);
	return Button;
}

UCinderPromptBar* UCinderScreen::AddPrompts(UOverlay& Root, TArray<FCinderPrompt> InPrompts)
{
	Prompts = WidgetTree->ConstructWidget<UCinderPromptBar>(UCinderPromptBar::StaticClass());
	Prompts->SetPrompts(MoveTemp(InPrompts));
	UOverlaySlot* Slot = Root.AddChildToOverlay(Prompts);
	Slot->SetHorizontalAlignment(HAlign_Left);
	Slot->SetVerticalAlignment(VAlign_Bottom);
	Slot->SetPadding(FMargin(150.f, 0.f, 0.f, 56.f));
	return Prompts;
}

void UCinderScreen::AddShade(UOverlay& Root, float Opacity)
{
	UBorder* Shade = WidgetTree->ConstructWidget<UBorder>();
	Shade->SetBrushColor(FLinearColor(0.f, 0.f, 0.f, Opacity));
	UOverlaySlot* ShadeSlot = Root.AddChildToOverlay(Shade);
	ShadeSlot->SetHorizontalAlignment(HAlign_Fill);
	ShadeSlot->SetVerticalAlignment(VAlign_Fill);
}

ABossTestGameMode* UCinderScreen::Mode() const
{
	return GetWorld() ? GetWorld()->GetAuthGameMode<ABossTestGameMode>() : nullptr;
}

ABossTestPlayerController* UCinderScreen::Controller() const
{
	return Cast<ABossTestPlayerController>(GetOwningPlayer());
}

// ---- The title ----

UCinderTitleScreen::UCinderTitleScreen(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetIsFocusable(true); // it takes the keys itself: any of them goes on
}

void UCinderTitleScreen::Build(UOverlay& Root)
{
	SetVisibility(ESlateVisibility::Visible); // so a click lands on it
	UVerticalBox* Middle = AddColumn(Root, HAlign_Center, VAlign_Center, FMargin(0.f, 0.f, 0.f, 120.f));
	UTextBlock* Name = AddText(*Middle, LOCTEXT("Title", "CINDERWAKE"), CinderStyle::Title(118), CinderStyle::Ember);
	Name->SetShadowOffset(FVector2D(0.f, 3.f));
	Name->SetShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.7f));
	UVerticalBox* Bottom = AddColumn(Root, HAlign_Center, VAlign_Bottom, FMargin(0.f, 0.f, 0.f, 110.f));
	AddText(*Bottom, LOCTEXT("PressAny", "Press any button"), CinderStyle::Body(24), CinderStyle::Ash);
}

UWidget* UCinderTitleScreen::NativeGetDesiredFocusTarget() const
{
	return const_cast<UCinderTitleScreen*>(this);
}

FReply UCinderTitleScreen::NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& KeyEvent)
{
	if (ABossTestGameMode* M = Mode())
	{
		M->PressAnyKey();
	}
	return FReply::Handled();
}

FReply UCinderTitleScreen::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& MouseEvent)
{
	if (ABossTestGameMode* M = Mode())
	{
		M->PressAnyKey();
	}
	return FReply::Handled();
}

// ---- The main menu ----

void UCinderMainMenu::Build(UOverlay& Root)
{
	UVerticalBox* Column = AddColumn(Root, HAlign_Left, VAlign_Center, FMargin(150.f, 0.f, 0.f, 0.f));
	AddText(*Column, LOCTEXT("Title", "CINDERWAKE"), CinderStyle::Title(76), CinderStyle::Ember, FMargin(0.f, 0.f, 0.f, 40.f));
	AddButton(*Column, LOCTEXT("Play", "Play"), [this]() { Play(); });
	AddButton(*Column, LOCTEXT("Settings", "Settings"), [this]() { if (ABossTestPlayerController* C = Controller()) C->PushScreen(UCinderSettingsScreen::StaticClass()); });
	AddButton(*Column, LOCTEXT("Credits", "Credits"), [this]() { if (ABossTestPlayerController* C = Controller()) C->PushScreen(UCinderCreditsScreen::StaticClass()); });
	AddButton(*Column, LOCTEXT("Quit", "Quit"), [this]() { if (ABossTestGameMode* M = Mode()) M->PressQuitGame(); });
	AddPrompts(Root, { UCinderPromptBar::Select() });
}

void UCinderMainMenu::Play()
{
	// Until the player has pressed OK on the controls card once, Play shows it first.
	const UCinderSettings* Settings = UCinderSettings::Get();
	ABossTestPlayerController* C = Controller();
	if (Settings && !Settings->HasSeenControls() && C)
	{
		if (UCinderControlsCard* Card = Cast<UCinderControlsCard>(C->PushScreen(UCinderControlsCard::StaticClass())))
		{
			Card->SetStartsFight(true);
			return;
		}
	}
	if (ABossTestGameMode* M = Mode())
	{
		M->PressPlay();
	}
}

// ---- Credits ----

UCinderCreditsScreen::UCinderCreditsScreen(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bIsBackHandler = true;
}

void UCinderCreditsScreen::Build(UOverlay& Root)
{
	UVerticalBox* Column = AddColumn(Root, HAlign_Left, VAlign_Center, FMargin(150.f, 0.f, 0.f, 0.f));
	AddText(*Column, LOCTEXT("CreditsTitle", "CREDITS"), CinderStyle::Title(56), CinderStyle::Ember, FMargin(0.f, 0.f, 0.f, 30.f));
	const FText Lines[] = {
		LOCTEXT("MadeBy", "Made by Wint3rNight"),
		LOCTEXT("Epic", "Characters, animations and effects by Epic Games"),
		LOCTEXT("Engine", "Made with Unreal Engine"),
		LOCTEXT("Cinzel", "The Cinzel typeface by The Cinzel Project Authors, under the SIL Open Font License 1.1"),
	};
	for (const FText& Line : Lines)
	{
		AddText(*Column, Line, CinderStyle::Body(22), CinderStyle::Ash, FMargin(0.f, 6.f));
	}
	// Each sound pack and track with its author and licence, from Project Settings > Cinderwake Audio.
	const TArray<FString>& SoundCredits = GetDefault<UCinderAudioSettings>()->SoundCredits;
	if (SoundCredits.Num() > 0)
	{
		AddText(*Column, LOCTEXT("SoundCredits", "Sound and music"), CinderStyle::Body(26), CinderStyle::Ember, FMargin(0.f, 20.f, 0.f, 4.f));
		for (const FString& Line : SoundCredits)
		{
			AddText(*Column, FText::FromString(Line), CinderStyle::Body(20), CinderStyle::Ash, FMargin(0.f, 4.f));
		}
	}
	Column->AddChildToVerticalBox(WidgetTree->ConstructWidget<USizeBox>())->SetPadding(FMargin(0.f, 18.f));
	AddButton(*Column, LOCTEXT("Back", "Back"), [this]() { OnBack(); });
	AddPrompts(Root, { UCinderPromptBar::Select(), UCinderPromptBar::Back() });
}

// ---- Pause ----

UCinderPauseMenu::UCinderPauseMenu(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bIsBackHandler = true;
}

void UCinderPauseMenu::Build(UOverlay& Root)
{
	// The stopped game shows through, darkened.
	AddShade(Root, CinderStyle::Shade.A);
	UVerticalBox* Column = AddColumn(Root, HAlign_Left, VAlign_Center, FMargin(150.f, 0.f, 0.f, 0.f));
	AddText(*Column, LOCTEXT("Paused", "PAUSED"), CinderStyle::Title(64), CinderStyle::Ember, FMargin(0.f, 0.f, 0.f, 36.f));
	AddButton(*Column, LOCTEXT("Resume", "Resume"), [this]() { OnBack(); });
	AddButton(*Column, LOCTEXT("Restart", "Restart the fight"), [this]() { if (ABossTestGameMode* M = Mode()) M->PressRestart(); });
	AddButton(*Column, LOCTEXT("Controls", "Controls"), [this]() { if (ABossTestPlayerController* C = Controller()) C->PushScreen(UCinderControlsCard::StaticClass()); });
	AddButton(*Column, LOCTEXT("Settings", "Settings"), [this]() { if (ABossTestPlayerController* C = Controller()) C->PushScreen(UCinderSettingsScreen::StaticClass()); });
	AddButton(*Column, LOCTEXT("ToMenu", "Quit to menu"), [this]() { if (ABossTestGameMode* M = Mode()) M->PressToMenu(); });
	AddPrompts(Root, { UCinderPromptBar::Select(), { CinderKeyLabel(EKeys::Escape), CinderKeyLabel(EKeys::Gamepad_FaceButton_Right), LOCTEXT("PromptResume", "Resume") } });
}

void UCinderPauseMenu::OnBack()
{
	if (ABossTestGameMode* M = Mode())
	{
		M->PressResume();
	}
}

FReply UCinderPauseMenu::NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& KeyEvent)
{
	if (KeyEvent.GetKey() == EKeys::Gamepad_Special_Right)
	{
		OnBack();
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(Geometry, KeyEvent);
}

// ---- The cards ----

namespace
{
	// A label over a value, centred: one number on a card.
	UTextBlock* AddStat(UWidgetTree& Tree, UHorizontalBox& Row, const FText& Label)
	{
		UVerticalBox* Stat = Tree.ConstructWidget<UVerticalBox>();
		Stat->AddChildToVerticalBox(CinderStyle::MakeText(Tree, Label, CinderStyle::Body(15, true), CinderStyle::Dim))->SetHorizontalAlignment(HAlign_Center);
		UTextBlock* Value = CinderStyle::MakeText(Tree, FText::GetEmpty(), CinderStyle::Body(36), CinderStyle::Ash);
		Stat->AddChildToVerticalBox(Value)->SetHorizontalAlignment(HAlign_Center);
		Row.AddChildToHorizontalBox(Stat)->SetPadding(FMargin(40.f, 0.f));
		return Value;
	}

	FText Number(float Value)
	{
		return FText::AsNumber(FMath::RoundToInt32(Value));
	}
}

void UCinderDeathCard::Build(UOverlay& Root)
{
	// Under the "YOUR SOUL IS HARVESTED" line the HUD draws.
	UVerticalBox* Column = AddColumn(Root, HAlign_Center, VAlign_Bottom, FMargin(0.f, 0.f, 0.f, 120.f));
	UHorizontalBox* Stats = WidgetTree->ConstructWidget<UHorizontalBox>();
	Column->AddChildToVerticalBox(Stats)->SetHorizontalAlignment(HAlign_Center);
	AttemptValue = AddStat(*WidgetTree, *Stats, LOCTEXT("Attempt", "ATTEMPT"));
	TimeValue = AddStat(*WidgetTree, *Stats, LOCTEXT("Time", "TIME"));
	DamageValue = AddStat(*WidgetTree, *Stats, LOCTEXT("Damage", "DAMAGE TAKEN"));

	// His health left, as a bar.
	AddText(*Column, LOCTEXT("HisHealth", "HIS HEALTH"), CinderStyle::Body(15, true), CinderStyle::Dim, FMargin(0.f, 28.f, 0.f, 6.f))
		->SetJustification(ETextJustify::Center);
	USizeBox* BarBox = WidgetTree->ConstructWidget<USizeBox>();
	BarBox->SetWidthOverride(480.f);
	BarBox->SetHeightOverride(8.f);
	UHorizontalBox* Bar = WidgetTree->ConstructWidget<UHorizontalBox>();
	UBorder* Left = WidgetTree->ConstructWidget<UBorder>();
	Left->SetBrushColor(CinderStyle::Ember);
	UBorder* Gone = WidgetTree->ConstructWidget<UBorder>();
	Gone->SetBrushColor(FLinearColor(0.2f, 0.19f, 0.18f, 0.8f));
	HealthFill = Bar->AddChildToHorizontalBox(Left);
	HealthGone = Bar->AddChildToHorizontalBox(Gone);
	BarBox->SetContent(Bar);
	Column->AddChildToVerticalBox(BarBox)->SetHorizontalAlignment(HAlign_Center);
	PhaseLine = AddText(*Column, FText::GetEmpty(), CinderStyle::Body(18), CinderStyle::Dim, FMargin(0.f, 8.f, 0.f, 30.f));
	PhaseLine->SetJustification(ETextJustify::Center);

	UHorizontalBox* Choices = WidgetTree->ConstructWidget<UHorizontalBox>();
	Column->AddChildToVerticalBox(Choices)->SetHorizontalAlignment(HAlign_Center);
	AddButton(*Choices, LOCTEXT("Retry", "Retry"), [this]() { if (ABossTestGameMode* M = Mode()) M->PressFightAgain(); }, FMargin(30.f, 0.f));
	AddButton(*Choices, LOCTEXT("MainMenu", "Main menu"), [this]() { if (ABossTestGameMode* M = Mode()) M->PressToMenu(); }, FMargin(30.f, 0.f));
	AddPrompts(Root, { UCinderPromptBar::Select() });
}

void UCinderDeathCard::NativeOnActivated()
{
	Super::NativeOnActivated();
	const ABossTestGameMode* M = Mode();
	if (!M)
	{
		return;
	}
	const FRunStats& Run = M->GetLastRun();
	AttemptValue->SetText(FText::AsNumber(M->GetEncounter().GetAttempt()));
	TimeValue->SetText(CinderStyle::Clock(Run.Time));
	DamageValue->SetText(Number(Run.DamageTaken));
	const float Left = FMath::Clamp(Run.BossHealthLeft, 0.f, 1.f);
	FSlateChildSize Fill(ESlateSizeRule::Fill);
	Fill.Value = Left;
	HealthFill->SetSize(Fill);
	Fill.Value = 1.f - Left;
	HealthGone->SetSize(Fill);
	PhaseLine->SetText(Run.Phase >= 2 ? LOCTEXT("PhaseTwo", "You reached his second phase") : LOCTEXT("PhaseOne", "In his first phase"));
}

void UCinderVictoryCard::Build(UOverlay& Root)
{
	UVerticalBox* Column = AddColumn(Root, HAlign_Center, VAlign_Bottom, FMargin(0.f, 0.f, 0.f, 120.f));
	UHorizontalBox* Stats = WidgetTree->ConstructWidget<UHorizontalBox>();
	Column->AddChildToVerticalBox(Stats)->SetHorizontalAlignment(HAlign_Center);
	TimeValue = AddStat(*WidgetTree, *Stats, LOCTEXT("Time", "TIME"));
	AttemptsValue = AddStat(*WidgetTree, *Stats, LOCTEXT("Attempts", "ATTEMPTS"));
	DamageValue = AddStat(*WidgetTree, *Stats, LOCTEXT("Damage", "DAMAGE TAKEN"));
	BestLine = AddText(*Column, FText::GetEmpty(), CinderStyle::Body(20), CinderStyle::Dim, FMargin(0.f, 18.f, 0.f, 30.f));
	BestLine->SetJustification(ETextJustify::Center);
	UHorizontalBox* Choices = WidgetTree->ConstructWidget<UHorizontalBox>();
	Column->AddChildToVerticalBox(Choices)->SetHorizontalAlignment(HAlign_Center);
	AddButton(*Choices, LOCTEXT("FightAgain", "Fight again"), [this]() { if (ABossTestGameMode* M = Mode()) M->PressFightAgain(); }, FMargin(30.f, 0.f));
	AddButton(*Choices, LOCTEXT("MainMenu", "Main menu"), [this]() { if (ABossTestGameMode* M = Mode()) M->PressToMenu(); }, FMargin(30.f, 0.f));
	AddButton(*Choices, LOCTEXT("Quit", "Quit"), [this]() { if (ABossTestGameMode* M = Mode()) M->PressQuit(); }, FMargin(30.f, 0.f));
	AddPrompts(Root, { UCinderPromptBar::Select() });
}

void UCinderVictoryCard::NativeOnActivated()
{
	Super::NativeOnActivated();
	const ABossTestGameMode* M = Mode();
	if (!M)
	{
		return;
	}
	const FRunStats& Run = M->GetLastRun();
	TimeValue->SetText(CinderStyle::Clock(Run.Time));
	AttemptsValue->SetText(FText::AsNumber(Run.AttemptsTaken));
	DamageValue->SetText(Number(Run.DamageTaken));
	if (Run.bNewBest)
	{
		BestLine->SetText(LOCTEXT("NewBest", "A new best time"));
		BestLine->SetColorAndOpacity(FSlateColor(CinderStyle::Ember));
	}
	else
	{
		BestLine->SetText(FText::Format(LOCTEXT("Best", "Your best: {0}"), CinderStyle::Clock(M->GetRecords().BestTime)));
		BestLine->SetColorAndOpacity(FSlateColor(CinderStyle::Dim));
	}
}

// ---- The fight ----

UCinderFightLayer::UCinderFightLayer(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// It has nothing to focus, so in Game mode CommonUI gives the focus to the game's viewport.
}

TOptional<FUIInputConfig> UCinderFightLayer::GetDesiredInputConfig() const
{
	return FUIInputConfig(ECommonInputMode::Game, EMouseCaptureMode::CapturePermanently_IncludingInitialMouseDown);
}

#undef LOCTEXT_NAMESPACE
