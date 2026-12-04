// The game mode: Feng Mao, the controller, the HUD, a boss spawned on levels that don't place one, the encounter from
// start to finish (FEncounterFlow: waking him, protecting you during his transformation, a death and its card, the
// victory and its card, the music), and the game around it (FShellFlow: the title, the menu, the pause, restarting,
// back to the title), with each attempt's numbers and the saved records.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "Encounter/EncounterFlow.h"
#include "Shell/RunRecords.h"
#include "Shell/ShellFlow.h"
#include "BossTestGameMode.generated.h"

class ABossCharacter;
class ACameraActor;
class UCombatantComponent;
struct FHitOutcome;
class APlayerCharacter;
class UAudioComponent;
class USoundBase;

UCLASS()
class BOSSTEST_API ABossTestGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ABossTestGameMode();
	virtual void StartPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(EditAnywhere, Category = "Encounter", meta = (ToolTip = "Camera arm length while he transforms (cm)"))
	float TransformationArmLength = 800.f;

	UPROPERTY(EditAnywhere, Category = "Encounter|Music", meta = (ToolTip = "Plays from his intro until the transformation. Empty: no music"))
	TObjectPtr<USoundBase> PhaseOneMusic;

	UPROPERTY(EditAnywhere, Category = "Encounter|Music", meta = (ToolTip = "Takes over at the transformation"))
	TObjectPtr<USoundBase> PhaseTwoMusic;

	UPROPERTY(EditAnywhere, Category = "Encounter|Music", meta = (ToolTip = "Seconds the music takes to fade in or out"))
	float MusicFade = 2.f;

	UPROPERTY(EditAnywhere, Category = "Shell", meta = (ToolTip = "The title shot: how far behind your starting point the camera sits (cm)"))
	float TitleCameraBack = 650.f;

	UPROPERTY(EditAnywhere, Category = "Shell", meta = (ToolTip = "The title shot: the camera's height (cm)"))
	float TitleCameraHeight = 320.f;

	UPROPERTY(EditAnywhere, Category = "Shell", meta = (ToolTip = "The title shot drifts this many degrees either way around his spot"))
	float TitleDriftDegrees = 7.f;

	UPROPERTY(EditAnywhere, Category = "Shell", meta = (ToolTip = "Seconds for one drift there and back"))
	float TitleDriftSeconds = 50.f;

	// Both fighters back at once, him dormant (the debug reset, and the shell's resets at black).
	void ResetEncounter();
	// The cards' choices; ignored until a card shows. Fight again is also the death card's Retry.
	void PressFightAgain() { bFightAgainPressed = true; }
	void PressQuit() { bQuitPressed = true; }
	// The menus' presses, read at the next tick.
	void PressAnyKey() { Presses.bAnyKey = true; }
	void PressPlay() { Presses.bPlay = true; }
	void PressQuitGame() { Presses.bQuit = true; }
	void PressPause() { Presses.bPause = true; }
	void PressResume() { Presses.bResume = true; }
	void PressRestart() { Presses.bRestart = true; }
	void PressToMenu() { Presses.bToMenu = true; }

	const FEncounterFlow& GetEncounter() const { return Flow; }
	const FShellFlow& GetShell() const { return Shell; }
	const FRunStats& GetLastRun() const { return LastRun; }   // the attempt that ended last (the cards show it)
	const FRunRecords& GetRecords() const { return Records; }
	ACameraActor* GetTitleCamera() const { return TitleCamera; }

private:
	ABossCharacter* FindBoss();
	APlayerCharacter* FindPlayer() const;
	void Execute(EEncounterCommand Command, ABossCharacter* Boss, APlayerCharacter* Player);
	void OnStageChanged(EEncounterStage From, EEncounterStage To);
	void StopMusic(float FadeSeconds);
	void TickShell(float DeltaSeconds, APlayerCharacter* Player);
	void ExecuteShell(EShellCommand Command, APlayerCharacter* Player);
	void ShowTitleShot();
	void PlaceTitleCamera();
	void WatchPlayer(APlayerCharacter* Player);
	void HandlePlayerHit(const FHitOutcome& Outcome, AActor* Attacker);
	void BeginRun();
	void EndRun(bool bVictory, ABossCharacter* Boss);

	FEncounterFlow Flow;
	FShellFlow Shell;
	FShellInput Presses;
	FRunRecords Records;
	FRunStats Run;            // the attempt under way
	FRunStats LastRun;
	bool bRunActive = false;
	float TitleClock = 0.f;
	TOptional<FVector> TitleAnchor; // where you start, found once: the title shot sits behind it
	TWeakObjectPtr<UCombatantComponent> WatchedPlayer;
	bool bFightAgainPressed = false;
	bool bQuitPressed = false;
	bool bPlayerShielded = false;      // this mode made the player immune for the transformation
	TWeakObjectPtr<ABossCharacter> CachedBoss;

	UPROPERTY()
	TObjectPtr<UAudioComponent> MusicOne;

	UPROPERTY()
	TObjectPtr<UAudioComponent> MusicTwo;

	UPROPERTY()
	TObjectPtr<ACameraActor> TitleCamera;
};
