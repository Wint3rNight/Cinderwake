// The game's screens, each a CommonUI activatable widget built in code: the title, the main menu, credits, the pause
// menu, the death and victory cards, and an empty layer that hands input back to the fight (Settings is in
// UI/CinderSettingsScreen.h, the controls card in UI/CinderControlsCard.h). The player controller shows one at a time on its stack (UI/CinderRootLayout.h), following
// the shell's stage.
#pragma once

#include "CoreMinimal.h"
#include "CommonActivatableWidget.h"
#include "UI/CinderPromptBar.h"
#include "CinderScreens.generated.h"

class ABossTestGameMode;
class ABossTestPlayerController;
class UCinderButton;
class UHorizontalBoxSlot;
class UOverlay;
class UPanelWidget;
class UTextBlock;
class UVerticalBox;

// What every menu screen shares: its widgets are built in Build(), the cursor is free and the game gets no input, the
// first button has the focus, and Back (Esc or B) calls OnBack() on screens that allow it.
UCLASS(Abstract)
class BOSSTEST_API UCinderScreen : public UCommonActivatableWidget
{
	GENERATED_BODY()

public:
	virtual bool Initialize() override;
	virtual TOptional<FUIInputConfig> GetDesiredInputConfig() const override;

	// The button with this label, for the tests (and for anything that wants to press one in code).
	UCinderButton* FindButton(const FString& Label) const;
	UCinderPromptBar* GetPrompts() const { return Prompts; }

protected:
	virtual void Build(UOverlay& Root) {}
	virtual void OnBack() { DeactivateWidget(); }
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	virtual bool NativeOnHandleBackAction() override;

	UVerticalBox* AddColumn(UOverlay& Root, EHorizontalAlignment Across, EVerticalAlignment Down, const FMargin& Padding);
	UTextBlock* AddText(UPanelWidget& To, const FText& Text, const FSlateFontInfo& Font, const FLinearColor& Colour,
		const FMargin& Padding = FMargin());
	UCinderButton* AddButton(UPanelWidget& To, const FText& Label, TFunction<void()> OnClick, const FMargin& Padding = FMargin(0.f, 4.f));
	// The footer naming the keys for these prompts, at the bottom left.
	UCinderPromptBar* AddPrompts(UOverlay& Root, TArray<FCinderPrompt> InPrompts);
	// A full-screen dark layer, so the screen reads over the arena.
	void AddShade(UOverlay& Root, float Opacity);
	ABossTestGameMode* Mode() const;
	ABossTestPlayerController* Controller() const;

	UPROPERTY()
	TArray<TObjectPtr<UCinderButton>> Buttons;

	UPROPERTY()
	TObjectPtr<UCinderPromptBar> Prompts;
};

// CINDERWAKE over the arena, waiting for any key, click or button.
UCLASS()
class BOSSTEST_API UCinderTitleScreen : public UCinderScreen
{
	GENERATED_BODY()

public:
	UCinderTitleScreen(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

protected:
	virtual void Build(UOverlay& Root) override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	virtual FReply NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& KeyEvent) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& MouseEvent) override;
};

// Play, Settings, Credits, Quit. The first Play opens the controls card instead, and its OK starts the fight.
UCLASS()
class BOSSTEST_API UCinderMainMenu : public UCinderScreen
{
	GENERATED_BODY()

protected:
	virtual void Build(UOverlay& Root) override;

private:
	void Play();
};

UCLASS()
class BOSSTEST_API UCinderCreditsScreen : public UCinderScreen
{
	GENERATED_BODY()

public:
	UCinderCreditsScreen(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

protected:
	virtual void Build(UOverlay& Root) override;
};

// Over the stopped game. Back resumes, and so does Start, the button that opened it.
UCLASS()
class BOSSTEST_API UCinderPauseMenu : public UCinderScreen
{
	GENERATED_BODY()

public:
	UCinderPauseMenu(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

protected:
	virtual void Build(UOverlay& Root) override;
	virtual void OnBack() override;
	virtual FReply NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& KeyEvent) override;
};

// After a death: the attempt's numbers, his health left, Retry (focused) or Main menu. Filled in when it shows.
UCLASS()
class BOSSTEST_API UCinderDeathCard : public UCinderScreen
{
	GENERATED_BODY()

protected:
	virtual void Build(UOverlay& Root) override;
	virtual void NativeOnActivated() override;

private:
	UPROPERTY()
	TObjectPtr<UTextBlock> AttemptValue;

	UPROPERTY()
	TObjectPtr<UTextBlock> TimeValue;

	UPROPERTY()
	TObjectPtr<UTextBlock> DamageValue;

	UPROPERTY()
	TObjectPtr<UTextBlock> PhaseLine;

	UPROPERTY()
	TObjectPtr<UHorizontalBoxSlot> HealthFill; // his health left, as a share of the bar

	UPROPERTY()
	TObjectPtr<UHorizontalBoxSlot> HealthGone;
};

// After the victory: the time, the attempts it took, the damage taken and the best time; Fight again, Main menu or Quit.
UCLASS()
class BOSSTEST_API UCinderVictoryCard : public UCinderScreen
{
	GENERATED_BODY()

protected:
	virtual void Build(UOverlay& Root) override;
	virtual void NativeOnActivated() override;

private:
	UPROPERTY()
	TObjectPtr<UTextBlock> TimeValue;

	UPROPERTY()
	TObjectPtr<UTextBlock> AttemptsValue;

	UPROPERTY()
	TObjectPtr<UTextBlock> DamageValue;

	UPROPERTY()
	TObjectPtr<UTextBlock> BestLine;
};

// Nothing on screen: while it's the active screen, input goes to the fight and the cursor is hidden and captured.
UCLASS()
class BOSSTEST_API UCinderFightLayer : public UCommonActivatableWidget
{
	GENERATED_BODY()

public:
	UCinderFightLayer(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
	virtual TOptional<FUIInputConfig> GetDesiredInputConfig() const override;
};
