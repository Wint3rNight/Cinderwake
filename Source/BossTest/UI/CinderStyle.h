// The menus' look in one place: the fonts, the colours, and small helpers for building text in code.
#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"

class UPanelWidget;
class UTextBlock;
class UWidgetTree;

namespace CinderStyle
{
	inline const FLinearColor Ember(1.00f, 0.52f, 0.20f);  // the title, highlights, his health
	inline const FLinearColor Ash(0.86f, 0.83f, 0.76f);    // normal text
	inline const FLinearColor Dim(0.52f, 0.50f, 0.47f);    // labels and hints
	inline const FLinearColor Shade(0.f, 0.f, 0.f, 0.6f);  // behind the pause menu

	// Cinzel, the title font (falls back to the engine's bold font if its asset is missing).
	FSlateFontInfo Title(int32 Size);
	// Roboto, the engine's own font, for everything else.
	FSlateFontInfo Body(int32 Size, bool bBold = false);

	// A text block with this font and colour, added to the tree (not yet to a panel).
	UTextBlock* MakeText(UWidgetTree& Tree, const FText& Text, const FSlateFontInfo& Font, const FLinearColor& Colour);

	// Minutes and seconds, "4:07".
	FText Clock(float Seconds);
}
