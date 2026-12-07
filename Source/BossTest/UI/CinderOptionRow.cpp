#include "UI/CinderOptionRow.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Framework/Application/SlateApplication.h"
#include "UI/CinderButton.h"
#include "Audio/CinderAudio.h"
#include "UI/CinderStyle.h"

namespace
{
	constexpr int32 OptionRowFont = 22;
	constexpr float OptionNameWidth = 430.f;
	constexpr float OptionValueWidth = 240.f;
	constexpr float OptionArrowWidth = 44.f;

	// A fixed-width box holding a text, centred or left-aligned.
	UTextBlock* AddOptionText(UWidgetTree& Tree, UHorizontalBox& Row, float Width, bool bCentred, const FLinearColor& Colour)
	{
		USizeBox* Box = Tree.ConstructWidget<USizeBox>();
		Box->SetWidthOverride(Width);
		UTextBlock* Text = CinderStyle::MakeText(Tree, FText::GetEmpty(), CinderStyle::Body(OptionRowFont), Colour);
		Text->SetJustification(bCentred ? ETextJustify::Center : ETextJustify::Left);
		Box->SetContent(Text);
		Row.AddChildToHorizontalBox(Box)->SetVerticalAlignment(VAlign_Center);
		return Text;
	}
}

UCinderOptionRow::UCinderOptionRow(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	Style = UCinderButtonStyle::StaticClass();
	SetIsFocusable(true);
}

bool UCinderOptionRow::Initialize()
{
	// Built before CommonUI's Initialize, which wraps the tree in its button (as in UCinderButton).
	if (!WidgetTree)
	{
		WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);
	}
	if (!WidgetTree->RootWidget)
	{
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		USizeBox* BarBox = WidgetTree->ConstructWidget<USizeBox>();
		BarBox->SetWidthOverride(4.f);
		BarBox->SetHeightOverride(24.f);
		UBorder* BarFill = WidgetTree->ConstructWidget<UBorder>();
		BarFill->SetBrushColor(CinderStyle::Ember);
		BarBox->SetContent(BarFill);
		Bar = BarBox;
		UHorizontalBoxSlot* BarSlot = Row->AddChildToHorizontalBox(BarBox);
		BarSlot->SetVerticalAlignment(VAlign_Center);
		BarSlot->SetPadding(FMargin(0.f, 0.f, 14.f, 0.f));
		NameText = AddOptionText(*WidgetTree, *Row, OptionNameWidth, false, CinderStyle::Ash);
		LeftArrow = AddOptionText(*WidgetTree, *Row, OptionArrowWidth, true, CinderStyle::Dim);
		ValueText = AddOptionText(*WidgetTree, *Row, OptionValueWidth, true, CinderStyle::Ash);
		RightArrow = AddOptionText(*WidgetTree, *Row, OptionArrowWidth, true, CinderStyle::Dim);
		LeftArrow->SetText(INVTEXT("<"));
		RightArrow->SetText(INVTEXT(">"));
		WidgetTree->RootWidget = Row;
	}
	const bool bFirstTime = Super::Initialize();
	if (bFirstTime)
	{
		OnFocusReceived().AddWeakLambda(this, [this]() { bFocused = true; Paint(); CinderAudio::PlayMenu(this, ECinderMenuSound::Move); });
		OnFocusLost().AddWeakLambda(this, [this]() { bFocused = false; Paint(); });
		StepOnNavigation.BindUObject(this, &UCinderOptionRow::HandleNavigation);
	}
	Paint();
	return bFirstTime;
}

void UCinderOptionRow::Setup(const FText& Name, TArray<FText> InValues, TFunction<int32()> InGetter, TFunction<void(int32)> InSetter,
	const FText& InCustomText)
{
	Values = MoveTemp(InValues);
	Getter = MoveTemp(InGetter);
	Setter = MoveTemp(InSetter);
	CustomText = InCustomText;
	if (NameText)
	{
		NameText->SetText(Name);
	}
	Refresh();
}

void UCinderOptionRow::Refresh()
{
	Index = Getter ? Getter() : 0;
	if (Index != INDEX_NONE)
	{
		Index = FMath::Clamp(Index, 0, FMath::Max(0, Values.Num() - 1));
	}
	Paint();
}

void UCinderOptionRow::Step(int32 Direction)
{
	if (Values.Num() == 0 || Direction == 0)
	{
		return;
	}
	// A value outside the list (Custom) steps from the middle of it.
	const int32 From = Index == INDEX_NONE ? Values.Num() / 2 - (Direction > 0 ? 1 : 0) : Index;
	int32 To = From + (Direction > 0 ? 1 : -1);
	if (Values.Num() == 2)
	{
		To = (To + 2) % 2;
	}
	To = FMath::Clamp(To, 0, Values.Num() - 1);
	if (To == Index)
	{
		return;
	}
	if (Setter)
	{
		Setter(To);
	}
	CinderAudio::PlayMenu(this, ECinderMenuSound::Move); // after the setter, so a volume row is heard at its new level
	Refresh();
	if (OnStepped)
	{
		OnStepped();
	}
}

FText UCinderOptionRow::GetName() const
{
	return NameText ? NameText->GetText() : FText::GetEmpty();
}

FText UCinderOptionRow::GetValueText() const
{
	return ValueText ? ValueText->GetText() : FText::GetEmpty();
}

FNavigationReply UCinderOptionRow::NativeOnNavigation(const FGeometry& MyGeometry, const FNavigationEvent& InNavigationEvent,
	const FNavigationReply& InDefaultReply)
{
	// Left and right change the value instead of moving the focus; up and down move as usual.
	const EUINavigation Direction = InNavigationEvent.GetNavigationType();
	if (Direction == EUINavigation::Left || Direction == EUINavigation::Right)
	{
		return FNavigationReply::Custom(StepOnNavigation);
	}
	return InDefaultReply;
}

TSharedPtr<SWidget> UCinderOptionRow::HandleNavigation(EUINavigation Direction)
{
	Step(Direction == EUINavigation::Right ? 1 : -1);
	return nullptr; // the focus stays on this row
}

void UCinderOptionRow::NativeOnClicked()
{
	Super::NativeOnClicked();
	// A click on the left arrow steps back; any other click, Enter or A steps forward.
	const bool bOnLeft = LeftArrow && FSlateApplication::IsInitialized()
		&& LeftArrow->GetCachedGeometry().IsUnderLocation(FSlateApplication::Get().GetCursorPos());
	Step(bOnLeft ? -1 : 1);
}

void UCinderOptionRow::NativeOnHovered()
{
	Super::NativeOnHovered();
	bHovered = true;
	SetFocus(); // the mouse moves the focus, as on the menu buttons
	Paint();
}

void UCinderOptionRow::NativeOnUnhovered()
{
	Super::NativeOnUnhovered();
	bHovered = false;
	Paint();
}

void UCinderOptionRow::Paint()
{
	const bool bLit = bFocused || bHovered;
	if (Bar)
	{
		Bar->SetRenderOpacity(bLit ? 1.f : 0.f);
	}
	if (NameText)
	{
		NameText->SetColorAndOpacity(FSlateColor(bLit ? CinderStyle::Ember : CinderStyle::Ash));
	}
	if (ValueText)
	{
		ValueText->SetText(Values.IsValidIndex(Index) ? Values[Index] : CustomText);
	}
	// The arrows show which ways the value can still go.
	const bool bWraps = Values.Num() == 2;
	if (LeftArrow)
	{
		LeftArrow->SetRenderOpacity(bLit && (bWraps || Index != 0) ? 1.f : 0.25f);
	}
	if (RightArrow)
	{
		RightArrow->SetRenderOpacity(bLit && (bWraps || Index != Values.Num() - 1) ? 1.f : 0.25f);
	}
}
