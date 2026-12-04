// The footer of a menu screen: which key does what, for the device the player touched last. "Enter Select   Esc Back"
// after a key or the mouse, "A Select   B Back" after a gamepad button; it switches the moment they do.
#pragma once

#include "CoreMinimal.h"
#include "CommonInputTypeEnum.h"
#include "CommonUserWidget.h"
#include "CinderPromptBar.generated.h"

class UHorizontalBox;

// One prompt: the key's name on each device and what it does. An empty name hides the prompt on that device.
struct FCinderPrompt
{
	FText Keyboard;
	FText Pad;
	FText What;
};

UCLASS()
class BOSSTEST_API UCinderPromptBar : public UCommonUserWidget
{
	GENERATED_BODY()

public:
	virtual bool Initialize() override;

	void SetPrompts(TArray<FCinderPrompt> InPrompts);

	// The prompts as shown, for the tests: "Enter Select   Esc Back".
	FString GetShownText() const;
	bool IsShowingPad() const { return bPad; }

	// The usual prompts.
	static FCinderPrompt Select();
	static FCinderPrompt Back();

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	void HandleInputMethod(ECommonInputType Type);
	void Rebuild();

	UPROPERTY()
	TObjectPtr<UHorizontalBox> Row;

	TArray<FCinderPrompt> Prompts;
	FDelegateHandle InputMethodHandle;
	bool bPad = false;
};
