#include "Shell/CinderwakeSave.h"

#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	TAutoConsoleVariable<FString> CVarSaveSlot(TEXT("BossTest.SaveSlot"), TEXT("Cinderwake"),
		TEXT("The save slot for the records (best time, attempts). The tests set their own so they never touch yours"));
}

FString UCinderwakeSave::SlotName()
{
	return CVarSaveSlot.GetValueOnGameThread();
}

FRunRecords UCinderwakeSave::LoadRecords()
{
	FRunRecords R;
	if (!UGameplayStatics::DoesSaveGameExist(SlotName(), 0))
	{
		return R; // no save yet: the first time the game runs
	}
	if (const UCinderwakeSave* Save = Cast<UCinderwakeSave>(UGameplayStatics::LoadGameFromSlot(SlotName(), 0)))
	{
		R.BestTime = Save->BestTime;
		R.Attempts = Save->Attempts;
		R.Victories = Save->Victories;
		R.AttemptsToFirstWin = Save->AttemptsToFirstWin;
		R.AttemptsSinceWin = Save->AttemptsSinceWin;
	}
	return R;
}

bool UCinderwakeSave::SaveRecords(const FRunRecords& Records)
{
	UCinderwakeSave* Save = NewObject<UCinderwakeSave>();
	Save->BestTime = Records.BestTime;
	Save->Attempts = Records.Attempts;
	Save->Victories = Records.Victories;
	Save->AttemptsToFirstWin = Records.AttemptsToFirstWin;
	Save->AttemptsSinceWin = Records.AttemptsSinceWin;
	return UGameplayStatics::SaveGameToSlot(Save, SlotName(), 0);
}
