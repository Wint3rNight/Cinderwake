// The controls card: every action next to the player's own keys for the device they're using. It opens the first time
// Play is pressed (OK starts the fight and it doesn't open again) and from the pause menu's Controls button. The list
// itself is plain C++, so it's unit tested.
#pragma once

#include "CoreMinimal.h"
#include "CommonInputTypeEnum.h"
#include "Settings/CinderBindings.h"
#include "UI/CinderScreens.h"
#include "CinderControlsCard.generated.h"

class UTextBlock;

// One line of the card: "Heavy attack", "RMB / F", "hold to charge".
struct FCinderControlLine
{
	FText What;
	FText Keys;
	FText Hint; // empty on most lines
};

// The card's lines in order: move, camera, the two attacks, guard, dodge, sprint, heal, lock on, pause. On the keyboard
// an action with two keys shows both; on the gamepad it shows its button.
TArray<FCinderControlLine> CinderControlLines(const FCinderBindings& Bindings, bool bPad);

UCLASS()
class BOSSTEST_API UCinderControlsCard : public UCinderScreen
{
	GENERATED_BODY()

public:
	UCinderControlsCard(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	// Opened from Play: OK marks the card as seen and starts the fight. Back still goes back to the menu without either.
	// Cleared each time the card closes, since CommonUI reuses closed screens.
	void SetStartsFight(bool bInStartsFight) { bStartsFight = bInStartsFight; }
	bool StartsFight() const { return bStartsFight; }

	// For the tests: the keys on the line named What ("Light attack"), and which device the card is showing.
	FString GetKeysShown(const FString& What) const;
	bool IsShowingPad() const { return bPad; }

protected:
	virtual void Build(UOverlay& Root) override;
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;
	virtual void NativeDestruct() override;

private:
	void Confirm();
	void Refresh();
	void HandleInputMethod(ECommonInputType Type);
	void StopListening();

	bool bStartsFight = false;
	bool bPad = false;
	FDelegateHandle InputMethodHandle;

	UPROPERTY()
	TArray<TObjectPtr<UTextBlock>> WhatTexts;

	UPROPERTY()
	TArray<TObjectPtr<UTextBlock>> KeyTexts;

	UPROPERTY()
	TArray<TObjectPtr<UTextBlock>> HintTexts;
};
