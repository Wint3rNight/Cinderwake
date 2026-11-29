// The game mode: Feng Mao, the debug controller, the HUD, a boss spawned on levels that don't place one, and the
// encounter from start to finish (FEncounterFlow): waking him, protecting you during his transformation, the reset
// after a death, the victory and its choice, and the music.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "Encounter/EncounterFlow.h"
#include "BossTestGameMode.generated.h"

class ABossCharacter;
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

	// The debug reset: both fighters back at once, him dormant.
	void ResetEncounter();
	// The victory's choice, from the controller's keys; ignored until the choice shows.
	void PressFightAgain() { bFightAgainPressed = true; }
	void PressQuit() { bQuitPressed = true; }
	const FEncounterFlow& GetEncounter() const { return Flow; }

private:
	ABossCharacter* FindBoss();
	APlayerCharacter* FindPlayer() const;
	void Execute(EEncounterCommand Command, ABossCharacter* Boss, APlayerCharacter* Player);
	void OnStageChanged(EEncounterStage From, EEncounterStage To);
	void StopMusic(float FadeSeconds);

	FEncounterFlow Flow;
	bool bFightAgainPressed = false;
	bool bQuitPressed = false;
	bool bPlayerShielded = false;      // this mode made the player immune for the transformation
	TWeakObjectPtr<ABossCharacter> CachedBoss;

	UPROPERTY()
	TObjectPtr<UAudioComponent> MusicOne;

	UPROPERTY()
	TObjectPtr<UAudioComponent> MusicTwo;
};
