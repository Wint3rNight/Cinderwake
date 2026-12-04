#include "UI/CinderPromptBar.h"

#include "Blueprint/WidgetTree.h"
#include "CommonInputSubsystem.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Settings/CinderBindings.h"
#include "UI/CinderStyle.h"

#define LOCTEXT_NAMESPACE "Cinderwake"

bool UCinderPromptBar::Initialize()
{
	if (!WidgetTree)
	{
		WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);
	}
	if (!WidgetTree->RootWidget)
	{
		Row = WidgetTree->ConstructWidget<UHorizontalBox>();
		WidgetTree->RootWidget = Row;
	}
	return Super::Initialize();
}

void UCinderPromptBar::SetPrompts(TArray<FCinderPrompt> InPrompts)
{
	Prompts = MoveTemp(InPrompts);
	Rebuild();
}

FString UCinderPromptBar::GetShownText() const
{
	TArray<FString> Parts;
	for (const FCinderPrompt& Prompt : Prompts)
	{
		const FText& Key = bPad ? Prompt.Pad : Prompt.Keyboard;
		if (!Key.IsEmpty())
		{
			Parts.Add(Key.ToString() + TEXT(" ") + Prompt.What.ToString());
		}
	}
	return FString::Join(Parts, TEXT("   "));
}

FCinderPrompt UCinderPromptBar::Select()
{
	return { CinderKeyLabel(EKeys::Enter), CinderKeyLabel(EKeys::Gamepad_FaceButton_Bottom), LOCTEXT("PromptSelect", "Select") };
}

FCinderPrompt UCinderPromptBar::Back()
{
	return { CinderKeyLabel(EKeys::Escape), CinderKeyLabel(EKeys::Gamepad_FaceButton_Right), LOCTEXT("PromptBack", "Back") };
}

void UCinderPromptBar::NativeConstruct()
{
	Super::NativeConstruct();
	if (UCommonInputSubsystem* Input = UCommonInputSubsystem::Get(GetOwningLocalPlayer()))
	{
		InputMethodHandle = Input->OnInputMethodChangedNative.AddUObject(this, &UCinderPromptBar::HandleInputMethod);
		bPad = Input->GetCurrentInputType() == ECommonInputType::Gamepad;
	}
	Rebuild();
}

void UCinderPromptBar::NativeDestruct()
{
	if (UCommonInputSubsystem* Input = UCommonInputSubsystem::Get(GetOwningLocalPlayer()))
	{
		Input->OnInputMethodChangedNative.Remove(InputMethodHandle);
	}
	Super::NativeDestruct();
}

void UCinderPromptBar::HandleInputMethod(ECommonInputType Type)
{
	const bool bNowPad = Type == ECommonInputType::Gamepad;
	if (bNowPad != bPad)
	{
		bPad = bNowPad;
		Rebuild();
	}
}

void UCinderPromptBar::Rebuild()
{
	if (!Row)
	{
		return;
	}
	Row->ClearChildren();
	for (const FCinderPrompt& Prompt : Prompts)
	{
		const FText& Key = bPad ? Prompt.Pad : Prompt.Keyboard;
		if (Key.IsEmpty())
		{
			continue;
		}
		// The key in ember, what it does in the dim colour, a gap before the next.
		Row->AddChildToHorizontalBox(CinderStyle::MakeText(*WidgetTree, Key, CinderStyle::Body(18, true), CinderStyle::Ember))
			->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
		Row->AddChildToHorizontalBox(CinderStyle::MakeText(*WidgetTree, Prompt.What, CinderStyle::Body(18), CinderStyle::Dim))
			->SetPadding(FMargin(0.f, 0.f, 36.f, 0.f));
	}
}

#undef LOCTEXT_NAMESPACE
