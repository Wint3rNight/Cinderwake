// The game mode: Feng Mao, the debug controller, the HUD, and a boss spawned on levels that don't place one.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "BossTestGameMode.generated.h"

UCLASS()
class BOSSTEST_API ABossTestGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ABossTestGameMode();
	virtual void StartPlay() override;
};
