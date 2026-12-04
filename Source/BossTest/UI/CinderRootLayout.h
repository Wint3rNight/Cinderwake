// The one widget on the viewport: a CommonUI stack that shows one screen at a time. The player controller puts the
// screen for the shell's stage at the bottom; menus push their sub-screens (Controls, Credits) on top, and Back pops them.
#pragma once

#include "CoreMinimal.h"
#include "CommonUserWidget.h"
#include "CinderRootLayout.generated.h"

class UCommonActivatableWidgetStack;

UCLASS()
class BOSSTEST_API UCinderRootLayout : public UCommonUserWidget
{
	GENERATED_BODY()

public:
	virtual bool Initialize() override;
	UCommonActivatableWidgetStack* GetStack() const { return Stack; }

private:
	UPROPERTY()
	TObjectPtr<UCommonActivatableWidgetStack> Stack;
};
