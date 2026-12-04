// The player controller: the menus on screen (one CommonUI stack, showing the screen for the shell's stage), the pause
// key, the camera's pitch range, and the debug keys and text (fight only, never in a shipping build).
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "BossTestPlayerController.generated.h"

class ABossCharacter;
class APlayerCharacter;
class UCinderRootLayout;
class UCommonActivatableWidget;

UCLASS()
class BOSSTEST_API ABossTestPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	ABossTestPlayerController();
	virtual void BeginPlay() override;
	virtual void PlayerTick(float DeltaTime) override;

	// A screen on top of the current one (Controls, Credits); Back takes it off again.
	UCommonActivatableWidget* PushScreen(TSubclassOf<UCommonActivatableWidget> ScreenClass);
	// The screen on top, for the tests.
	UCommonActivatableWidget* GetActiveScreen() const;

private:
	void SyncScreens();
	void HandleDebugKeys();
	void DrawDebugText() const;
	ABossCharacter* Boss() const;

	bool bShowHelp = true;
	mutable TWeakObjectPtr<ABossCharacter> CachedBoss;

	UPROPERTY()
	TObjectPtr<UCinderRootLayout> RootLayout;

	TSubclassOf<UCommonActivatableWidget> BaseScreen; // the screen the shell's stage called for last
};
