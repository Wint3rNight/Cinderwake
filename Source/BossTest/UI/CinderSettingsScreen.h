// The Settings screen, from the main menu or the pause menu: four tabs (Graphics, Display, Audio, Controls) of rows that
// change a value at once. LB and RB switch tabs; Back saves and closes. On the Controls tab each action has a key, an
// alternate key and a gamepad button; choosing one opens the key capture, which waits for the next key or button.
#pragma once

#include "CoreMinimal.h"
#include "Settings/CinderBindings.h"
#include "UI/CinderScreens.h"
#include "CinderSettingsScreen.generated.h"

class UCinderOptionRow;
class UScrollBox;
class UTextBlock;

enum class ECinderSettingsTab : uint8
{
	Graphics,
	Display,
	Audio,
	Controls,
	Count
};

UCLASS()
class BOSSTEST_API UCinderSettingsScreen : public UCinderScreen
{
	GENERATED_BODY()

public:
	UCinderSettingsScreen(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	// Opens a tab: its rows replace the last tab's, and the focus goes to its first row when bFocusBody.
	void ShowTab(ECinderSettingsTab Tab, bool bFocusBody = true);
	ECinderSettingsTab GetTab() const { return Tab; }

	// Every row reads its value again (after a change that moves others, or a binding made in the capture).
	void RefreshRows();

	// For the tests: the row with this name on the open tab, and a binding slot's button on the Controls tab.
	UCinderOptionRow* FindRow(const FString& Name) const;
	UCinderButton* FindSlot(ECinderAction Action, EBindSlot InSlot) const;

protected:
	virtual void Build(UOverlay& Root) override;
	virtual void OnBack() override;
	virtual void NativeOnActivated() override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	virtual FReply NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& KeyEvent) override;

private:
	void BuildGraphics();
	void BuildDisplay();
	void BuildAudio();
	void BuildControls();
	UCinderOptionRow* AddRow(const FText& Name, TArray<FText> Values, TFunction<int32()> Getter, TFunction<void(int32)> Setter,
		const FText& CustomText = FText::GetEmpty());
	void AddHeading(const FText& Text);
	void OpenCapture(ECinderAction Action, EBindSlot InSlot);

	UPROPERTY()
	TArray<TObjectPtr<UCinderButton>> TabButtons;

	UPROPERTY()
	TObjectPtr<UScrollBox> Scroll;

	UPROPERTY()
	TObjectPtr<UVerticalBox> Body;

	UPROPERTY()
	TArray<TObjectPtr<UCinderOptionRow>> Rows;

	// The binding slots, in the order of SlotFor.
	UPROPERTY()
	TArray<TObjectPtr<UCinderButton>> SlotButtons;

	TArray<TPair<ECinderAction, EBindSlot>> SlotFor;

	ECinderSettingsTab Tab = ECinderSettingsTab::Graphics;
};

// Waits for the key or button to bind: the next one pressed and let go goes in the slot (swapping with wherever it
// was). Esc or Start cancels, and so does B while a keyboard slot is waiting. A key the slot can't hold says so.
// While it waits it sees every key and button before the rest of Slate, through an input preprocessor: otherwise
// CommonUI turns the gamepad's A into a click, and A could never be bound.
UCLASS()
class BOSSTEST_API UCinderKeyCapture : public UCinderScreen
{
	GENERATED_BODY()

public:
	UCinderKeyCapture(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	void Begin(ECinderAction Action, EBindSlot InSlot);

	// A key pressed and let go, as the screen would take it (the tests use this). True when it closed the capture.
	bool OfferKey(const FKey& Key);

	ECinderAction GetTargetAction() const { return TargetAction; }
	EBindSlot GetTargetSlot() const { return TargetSlot; }
	FText GetHint() const;

	// A key or button going down and up, from the preprocessor. It acts on a key when it's let go, and only on one
	// pressed while this screen was up: the press that opened it (Enter, A, a click) can't bind itself, and the key that
	// binds can't reach the screen underneath.
	void KeyPressed(const FKey& Key);
	void KeyReleased(const FKey& Key);

protected:
	virtual void Build(UOverlay& Root) override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;
	virtual void NativeDestruct() override;

private:
	void StopListening();

	TSharedPtr<class IInputProcessor> Listener;

	UPROPERTY()
	TObjectPtr<UTextBlock> Line;

	UPROPERTY()
	TObjectPtr<UTextBlock> Hint;

	TSet<FKey> Down;
	ECinderAction TargetAction = ECinderAction::Light;
	EBindSlot TargetSlot = EBindSlot::Key;
};
