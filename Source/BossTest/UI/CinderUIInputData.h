// CommonUI's confirm and back for every menu: Enter or A to choose, Esc or B to go back. CommonUI reads them from a
// data table; this one is built in code, so there's no asset to keep in step. Named in Config/DefaultGame.ini.
#pragma once

#include "CoreMinimal.h"
#include "CommonInputBaseTypes.h"
#include "CinderUIInputData.generated.h"

class UDataTable;

UCLASS()
class BOSSTEST_API UCinderUIInputData : public UCommonUIInputData
{
	GENERATED_BODY()

public:
	UCinderUIInputData();

private:
	UPROPERTY()
	TObjectPtr<UDataTable> Actions;
};
