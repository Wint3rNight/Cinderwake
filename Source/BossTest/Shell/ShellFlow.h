// The game around the fight: the title, the main menu, the start of play, the pause, restarting the fight and the way
// back to the title. Plain C++ like the encounter flow, so it's unit tested; the game mode feeds it presses and carries
// out its commands. The fight itself (waking him, a death, the victory) stays with FEncounterFlow.
#pragma once

#include "CoreMinimal.h"

enum class EShellStage : uint8
{
	Title,       // the title over the arena, waiting for any key
	Menu,        // the main menu (Controls and Credits open on top of it)
	Starting,    // the camera moving from the title shot to yours
	Fight,       // the fight, including its death and victory cards
	Paused,      // the game stopped under the pause menu
	Restarting,  // fading to black from the pause menu, to reset the fight
	Leaving      // fading to black on the way back to the title
};

enum class EShellCommand : uint8
{
	StartPlay,     // move the camera to the player
	Pause,         // stop the game
	Unpause,       // let it run again
	ResetFight,    // at black: unpause and put both fighters back as at the start
	ResetToTitle,  // at black: unpause, put both fighters back and show the title shot
	Quit
};

struct FShellTuning
{
	float BlendTime = 1.5f; // seconds the camera takes from the title shot to yours
	float FadeTime = 0.6f;  // seconds to black, and the same back
};

// What was pressed since the last tick, and what the fight is showing.
struct FShellInput
{
	bool bAnyKey = false;  // on the title: any key, click or button
	bool bPlay = false;
	bool bQuit = false;
	bool bPause = false;   // the pause key: pauses in the fight, resumes when paused
	bool bResume = false;
	bool bRestart = false;
	bool bToMenu = false;  // from the pause menu or a card
	bool bCardUp = false;  // a death or victory card is up: the pause key does nothing then
};

class BOSSTEST_API FShellFlow
{
public:
	FShellTuning Tuning;

	// Where play begins: the title, or straight in the fight (the smoke tests and quick runs skip the title).
	void Start(bool bSkipTitle);
	// Commands for this frame go into Out, in order.
	void Tick(float Dt, const FShellInput& In, TArray<EShellCommand>& Out);

	EShellStage GetStage() const { return Stage; }
	float GetStageTime() const { return StageTime; }
	float GetFade() const { return Fade; } // 0 clear, 1 black
	// The player's own camera and the HUD belong to these stages; the title shot to the others.
	bool IsPlaying() const { return Stage == EShellStage::Starting || Stage == EShellStage::Fight || Stage == EShellStage::Paused
		|| Stage == EShellStage::Restarting; }
	static const TCHAR* StageName(EShellStage S);

private:
	void Enter(EShellStage To);

	EShellStage Stage = EShellStage::Title;
	float StageTime = 0.f;
	float Fade = 0.f;
};
