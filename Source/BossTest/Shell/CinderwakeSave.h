// The save file: the records from FRunRecords, in the slot named by BossTest.SaveSlot ("Cinderwake"; the tests use their
// own slot so they never touch yours).
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "Shell/RunRecords.h"
#include "CinderwakeSave.generated.h"

UCLASS()
class BOSSTEST_API UCinderwakeSave : public USaveGame
{
	GENERATED_BODY()

public:
	UPROPERTY()
	float BestTime = 0.f;

	UPROPERTY()
	int32 Attempts = 0;

	UPROPERTY()
	int32 Victories = 0;

	UPROPERTY()
	int32 AttemptsToFirstWin = 0;

	UPROPERTY()
	int32 AttemptsSinceWin = 0;

	// The records in the save slot, or empty ones when there's no save yet.
	static FRunRecords LoadRecords();
	static bool SaveRecords(const FRunRecords& Records);
	static FString SlotName();
};
