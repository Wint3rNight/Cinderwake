#include "UI/CinderUIInputData.h"

#include "CommonUITypes.h"
#include "Engine/DataTable.h"
#include "InputCoreTypes.h"

UCinderUIInputData::UCinderUIInputData()
{
	Actions = CreateDefaultSubobject<UDataTable>(TEXT("UIActions"));
	Actions->RowStruct = FCommonInputActionDataBase::StaticStruct();
	// The row's keys are protected properties with no setters, so they're set through reflection, by name.
	auto SetKey = [](FCommonInputActionDataBase& Action, const TCHAR* Field, const FKey& Key)
	{
		if (const FStructProperty* Info = FindFProperty<FStructProperty>(FCommonInputActionDataBase::StaticStruct(), Field))
		{
			Info->ContainerPtrToValuePtr<FCommonInputTypeInfo>(&Action)->SetKey(Key);
		}
	};
	auto Add = [this, &SetKey](FName Row, const FKey& Keyboard, const FKey& Gamepad)
	{
		FCommonInputActionDataBase Action;
		Action.DisplayName = FText::FromName(Row);
		SetKey(Action, TEXT("KeyboardInputTypeInfo"), Keyboard);
		SetKey(Action, TEXT("DefaultGamepadInputTypeInfo"), Gamepad);
		Actions->AddRow(Row, Action);
	};
	Add(TEXT("Confirm"), EKeys::Enter, EKeys::Gamepad_FaceButton_Bottom);
	Add(TEXT("Back"), EKeys::Escape, EKeys::Gamepad_FaceButton_Right);
	DefaultClickAction.DataTable = Actions;
	DefaultClickAction.RowName = TEXT("Confirm");
	DefaultBackAction.DataTable = Actions;
	DefaultBackAction.RowName = TEXT("Back");
}
