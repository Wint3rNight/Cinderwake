// One setting on the Settings screen: its name, then its value between two arrows. Left and right (keys, D-pad or stick)
// step through the values; Enter or A steps forward; a click on an arrow steps that way. Each row reads its value
// through a getter, so the screen can refresh every row after a change that moves others (a quality preset).
#pragma once

#include "CoreMinimal.h"
#include "CommonButtonBase.h"
#include "CinderOptionRow.generated.h"

class SWidget;
class UTextBlock;
class UWidget;

UCLASS()
class BOSSTEST_API UCinderOptionRow : public UCommonButtonBase
{
	GENERATED_BODY()

public:
	UCinderOptionRow(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
	virtual bool Initialize() override;

	// Getter returns the current value's index, or INDEX_NONE for one that isn't in the list (shown as CustomText).
	// Setter is called with the new index after a step. Two-value rows (Off, On) wrap around; longer ones stop at the ends.
	void Setup(const FText& Name, TArray<FText> Values, TFunction<int32()> Getter, TFunction<void(int32)> Setter,
		const FText& CustomText = FText::GetEmpty());

	// Reads the value again through the getter.
	void Refresh();

	// Steps the value by Direction (+1 or -1), as left, right or a click would.
	void Step(int32 Direction);

	// Called after any step, so the screen can refresh rows the change moved.
	TFunction<void()> OnStepped;

	int32 GetIndex() const { return Index; }
	FText GetName() const;
	FText GetValueText() const;

protected:
	virtual FNavigationReply NativeOnNavigation(const FGeometry& MyGeometry, const FNavigationEvent& InNavigationEvent,
		const FNavigationReply& InDefaultReply) override;
	virtual void NativeOnClicked() override;
	virtual void NativeOnHovered() override;
	virtual void NativeOnUnhovered() override;

private:
	TSharedPtr<SWidget> HandleNavigation(EUINavigation Direction);
	void Paint();

	UPROPERTY()
	TObjectPtr<UWidget> Bar;

	UPROPERTY()
	TObjectPtr<UTextBlock> NameText;

	UPROPERTY()
	TObjectPtr<UTextBlock> ValueText;

	UPROPERTY()
	TObjectPtr<UTextBlock> LeftArrow;

	UPROPERTY()
	TObjectPtr<UTextBlock> RightArrow;

	FNavigationDelegate StepOnNavigation;
	TArray<FText> Values;
	TFunction<int32()> Getter;
	TFunction<void(int32)> Setter;
	FText CustomText;
	int32 Index = 0;
	bool bHovered = false;
	bool bFocused = false;
};
