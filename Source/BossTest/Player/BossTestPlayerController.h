// The player controller: the menus on screen (one CommonUI stack, showing the screen for the shell's stage), the
// fight's mapping context (built from the player's bindings and rebuilt when they change), the pause key, the camera's
// pitch range, and the debug keys and text (fight only, never in a shipping build).
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "BossTestPlayerController.generated.h"

class ABossCharacter;
class APlayerCharacter;
class UCinderRootLayout;
class UCommonActivatableWidget;
class UInputMappingContext;

UCLASS()
class BOSSTEST_API ABossTestPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	ABossTestPlayerController();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void PlayerTick(float DeltaTime) override;

	// A screen on top of the current one (Settings, Credits); Back takes it off again.
	UCommonActivatableWidget* PushScreen(TSubclassOf<UCommonActivatableWidget> ScreenClass);
	// The screen on top, for the tests.
	UCommonActivatableWidget* GetActiveScreen() const;

	// The fight's mappings as they are now, for the tests.
	const UInputMappingContext* GetFightContext() const { return FightContext; }

private:
	void SyncScreens();
	void RebuildFightContext();
	void HandleDebugKeys();
	void DrawDebugText() const;
	ABossCharacter* Boss() const;

	bool bShowDebug = false; // H: the keys, his state and yours, and the event line; off so a fight starts on a clean screen
	mutable TWeakObjectPtr<ABossCharacter> CachedBoss;

	UPROPERTY()
	TObjectPtr<UCinderRootLayout> RootLayout;

	UPROPERTY()
	TObjectPtr<UInputMappingContext> FightContext;

	FDelegateHandle BindingsChangedHandle;

	TSubclassOf<UCommonActivatableWidget> BaseScreen; // the screen the shell's stage called for last
};
