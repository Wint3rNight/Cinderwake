// The encounter from start to finish: waiting for the player, the fight, a death and its reset, the victory and its
// choice. Plain C++, so it's unit tested; the game mode feeds it what it sees and carries out its commands.
#pragma once

#include "CoreMinimal.h"

enum class EEncounterStage : uint8 { Dormant, Intro, PhaseOne, Transformation, PhaseTwo, Victory, PlayerDead };

// What the boss is doing, as far as the encounter cares.
enum class EBossSituation : uint8 { Dormant, Intro, Fighting, Transforming, Dead };

enum class EEncounterCommand : uint8 { WakeBoss, ResetAll, Quit };

struct FEncounterTuning
{
	float DeathMessageAt = 1.5f;    // seconds after you die, the message shows
	float DeathFadeAt = 4.0f;       // ...and the fade to black starts
	float FadeTime = 0.6f;          // seconds to black, and the same back
	float VictoryMessageAt = 2.5f;  // seconds after he dies, the message shows
	float VictoryChoiceAt = 4.5f;   // ...and the fight-again-or-quit choice
};

// What the game sees this frame.
struct FEncounterView
{
	bool bPlayerNear = false;       // close enough to his spot to wake him
	EBossSituation Boss = EBossSituation::Dormant;
	bool bPhaseTwo = false;
	bool bPlayerDead = false;
	bool bFightAgainPressed = false;
	bool bQuitPressed = false;
};

class BOSSTEST_API FEncounterFlow
{
public:
	FEncounterTuning Tuning;

	// Commands for this frame go into Out, in order.
	void Tick(float Dt, const FEncounterView& View, TArray<EEncounterCommand>& Out);
	// An instant reset from outside (the debug key): back to Dormant with no fade, counted as a retry.
	void ResetNow();

	EEncounterStage GetStage() const { return Stage; }
	float GetStageTime() const { return StageTime; }
	float GetFade() const { return Fade; }           // 0 clear, 1 black
	float GetMessageAlpha() const;                    // the death or victory message
	bool IsChoiceShown() const;
	int32 GetAttempt() const { return Attempt; }      // 1 on the first try
	static const TCHAR* StageName(EEncounterStage S);

private:
	void Enter(EEncounterStage To);
	void StartFadeOut();

	EEncounterStage Stage = EEncounterStage::Dormant;
	float StageTime = 0.f;
	float Fade = 0.f;
	bool bFadingOut = false;
	int32 Attempt = 1;
};
