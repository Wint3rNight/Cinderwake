#include "UI/CinderRootLayout.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Widgets/CommonActivatableWidgetContainer.h"

bool UCinderRootLayout::Initialize()
{
	if (!WidgetTree)
	{
		WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);
	}
	if (!WidgetTree->RootWidget)
	{
		UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>();
		Stack = WidgetTree->ConstructWidget<UCommonActivatableWidgetStack>();
		// Screens switch at once: a cross-fade waits on Slate's timers, and the big changes fade to black anyway.
		Stack->SetTransitionDuration(0.f);
		UOverlaySlot* Slot = Root->AddChildToOverlay(Stack);
		Slot->SetHorizontalAlignment(HAlign_Fill);
		Slot->SetVerticalAlignment(VAlign_Fill);
		WidgetTree->RootWidget = Root;
	}
	return Super::Initialize();
}
