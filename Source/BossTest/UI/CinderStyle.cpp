#include "UI/CinderStyle.h"

#include "Blueprint/WidgetTree.h"
#include "Components/TextBlock.h"
#include "Engine/FontFace.h"
#include "Fonts/CompositeFont.h"
#include "Styling/CoreStyle.h"

namespace
{
	// The title font, built once from the Cinzel font face (made by Docs/tools/create_ui_font.py). The face is kept
	// rooted so the font can be a plain shared pointer that outlives any one widget.
	TSharedPtr<const FCompositeFont> TitleFont()
	{
		static TSharedPtr<const FCompositeFont> Font;
		static bool bTried = false;
		if (!bTried)
		{
			bTried = true;
			if (UFontFace* Face = LoadObject<UFontFace>(nullptr, TEXT("/Game/BossTest/UI/Fonts/FF_Cinzel.FF_Cinzel")))
			{
				Face->AddToRoot();
				TSharedRef<FCompositeFont> Made = MakeShared<FCompositeFont>();
				Made->DefaultTypeface.Fonts.Emplace_GetRef(TEXT("Regular")).Font = FFontData(Face);
				Font = Made;
			}
		}
		return Font;
	}
}

FSlateFontInfo CinderStyle::Title(int32 Size)
{
	const TSharedPtr<const FCompositeFont> Font = TitleFont();
	return Font.IsValid() ? FSlateFontInfo(Font, Size, TEXT("Regular")) : FCoreStyle::GetDefaultFontStyle("Bold", Size);
}

FSlateFontInfo CinderStyle::Body(int32 Size, bool bBold)
{
	return FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size);
}

UTextBlock* CinderStyle::MakeText(UWidgetTree& Tree, const FText& Text, const FSlateFontInfo& Font, const FLinearColor& Colour)
{
	UTextBlock* Block = Tree.ConstructWidget<UTextBlock>();
	Block->SetText(Text);
	Block->SetFont(Font);
	Block->SetColorAndOpacity(FSlateColor(Colour));
	return Block;
}

FText CinderStyle::Clock(float Seconds)
{
	const int32 Whole = FMath::Max(0, FMath::FloorToInt32(Seconds));
	return FText::FromString(FString::Printf(TEXT("%d:%02d"), Whole / 60, Whole % 60));
}
