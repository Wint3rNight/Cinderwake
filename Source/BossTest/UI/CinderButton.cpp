#include "UI/CinderButton.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Audio/CinderAudio.h"
#include "UI/CinderStyle.h"

UCinderButtonStyle::UCinderButtonStyle()
{
	for (FSlateBrush* Brush : { &NormalBase, &NormalHovered, &NormalPressed, &SelectedBase, &SelectedHovered, &SelectedPressed, &Disabled })
	{
		Brush->DrawAs = ESlateBrushDrawType::NoDrawType;
	}
	ButtonPadding = FMargin(0.f, 5.f);
}

UCinderButton::UCinderButton(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Style = UCinderButtonStyle::StaticClass();
	SetIsFocusable(true);
}

bool UCinderButton::Initialize()
{
	// The label and its bar are built before CommonUI's Initialize, which wraps whatever the tree holds in its button.
	if (!WidgetTree)
	{
		WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);
	}
	if (!WidgetTree->RootWidget)
	{
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		USizeBox* BarBox = WidgetTree->ConstructWidget<USizeBox>();
		BarBox->SetWidthOverride(4.f);
		BarBox->SetHeightOverride(30.f);
		UBorder* BarFill = WidgetTree->ConstructWidget<UBorder>();
		BarFill->SetBrushColor(CinderStyle::Ember);
		BarBox->SetContent(BarFill);
		Bar = BarBox;
		UHorizontalBoxSlot* BarSlot = Row->AddChildToHorizontalBox(BarBox);
		BarSlot->SetVerticalAlignment(VAlign_Center);
		BarSlot->SetPadding(FMargin(0.f, 0.f, 16.f, 0.f));
		Label = CinderStyle::MakeText(*WidgetTree, FText::GetEmpty(), CinderStyle::Body(30), CinderStyle::Ash);
		Row->AddChildToHorizontalBox(Label)->SetVerticalAlignment(VAlign_Center);
		WidgetTree->RootWidget = Row;
	}
	const bool bFirstTime = Super::Initialize();
	if (bFirstTime)
	{
		OnFocusReceived().AddWeakLambda(this, [this]() { bFocused = true; Refresh(); CinderAudio::PlayMenu(this, ECinderMenuSound::Move); });
		OnFocusLost().AddWeakLambda(this, [this]() { bFocused = false; Refresh(); });
	}
	Refresh();
	return bFirstTime;
}

void UCinderButton::SetLabel(const FText& Text)
{
	if (Label)
	{
		Label->SetText(Text);
	}
}

FText UCinderButton::GetLabel() const
{
	return Label ? Label->GetText() : FText::GetEmpty();
}

void UCinderButton::SetFontSize(int32 Size)
{
	if (Label)
	{
		Label->SetFont(CinderStyle::Body(Size));
	}
}

void UCinderButton::SetBarShown(bool bShown)
{
	bBarShown = bShown;
	if (Bar)
	{
		Bar->SetVisibility(bShown ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	Refresh();
}

void UCinderButton::SetChosen(bool bNowChosen)
{
	bChosen = bNowChosen;
	Refresh();
}

void UCinderButton::NativeOnHovered()
{
	Super::NativeOnHovered();
	bHovered = true;
	SetFocus(); // the mouse moves the focus, so the lit entry is always the one a key or button would choose
	Refresh();
}

void UCinderButton::NativeOnClicked()
{
	CinderAudio::PlayMenu(this, ECinderMenuSound::Confirm); // first, so the next screen's focus doesn't tick over it
	Super::NativeOnClicked();
}

void UCinderButton::NativeOnUnhovered()
{
	Super::NativeOnUnhovered();
	bHovered = false;
	Refresh();
}

void UCinderButton::Refresh()
{
	const bool bLit = IsLit();
	if (Label)
	{
		Label->SetColorAndOpacity(FSlateColor(bLit || bChosen ? CinderStyle::Ember : CinderStyle::Ash));
	}
	if (Bar)
	{
		Bar->SetRenderOpacity(bLit ? 1.f : 0.f);
	}
}
