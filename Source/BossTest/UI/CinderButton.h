// A menu entry: a CommonUI button built in code, so a mouse, the keyboard and a controller all work it. It shows its
// state through its label: ember, with a bar beside it, while it has focus (a hovered button takes the focus, so only
// one entry is ever lit).
#pragma once

#include "CoreMinimal.h"
#include "CommonButtonBase.h"
#include "CinderButton.generated.h"

class UTextBlock;
class UWidget;

// The button's style draws nothing: no box, no frame.
UCLASS()
class BOSSTEST_API UCinderButtonStyle : public UCommonButtonStyle
{
	GENERATED_BODY()

public:
	UCinderButtonStyle();
};

UCLASS()
class BOSSTEST_API UCinderButton : public UCommonButtonBase
{
	GENERATED_BODY()

public:
	UCinderButton(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
	virtual bool Initialize() override;

	void SetLabel(const FText& Text);
	FText GetLabel() const;
	// Smaller entries (the settings' tabs and key slots) use a smaller font and no bar.
	void SetFontSize(int32 Size);
	void SetBarShown(bool bShown);
	// A chosen entry (the open tab) stays ember even without the focus.
	void SetChosen(bool bChosen);
	bool IsLit() const { return bFocused || bHovered; }
	// Presses it the way a click, Enter or A would, through CommonUI's own handling (the tests use this).
	void Press() { HandleButtonClicked(); }

protected:
	virtual void NativeOnHovered() override;
	virtual void NativeOnUnhovered() override;
	virtual void NativeOnClicked() override;

private:
	void Refresh();

	UPROPERTY()
	TObjectPtr<UWidget> Bar;

	UPROPERTY()
	TObjectPtr<UTextBlock> Label;

	bool bHovered = false;
	bool bFocused = false;
	bool bChosen = false;
	bool bBarShown = true;
};
