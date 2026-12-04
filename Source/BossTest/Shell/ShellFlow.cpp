#include "Shell/ShellFlow.h"

const TCHAR* FShellFlow::StageName(EShellStage S)
{
	switch (S)
	{
	case EShellStage::Title: return TEXT("title");
	case EShellStage::Menu: return TEXT("menu");
	case EShellStage::Starting: return TEXT("starting");
	case EShellStage::Fight: return TEXT("fight");
	case EShellStage::Paused: return TEXT("paused");
	case EShellStage::Restarting: return TEXT("restarting");
	case EShellStage::Leaving: return TEXT("leaving");
	}
	return TEXT("?");
}

void FShellFlow::Enter(EShellStage To)
{
	Stage = To;
	StageTime = 0.f;
}

void FShellFlow::Start(bool bSkipTitle)
{
	Enter(bSkipTitle ? EShellStage::Fight : EShellStage::Title);
	Fade = 0.f;
}

void FShellFlow::Tick(float Dt, const FShellInput& In, TArray<EShellCommand>& Out)
{
	StageTime += Dt;
	const float FadeStep = Dt / FMath::Max(Tuning.FadeTime, 0.01f);

	// The two fades to black: the game stays as it was (paused, or on a card) until the screen is black, then the
	// reset happens out of sight and the screen fades back in.
	if (Stage == EShellStage::Restarting || Stage == EShellStage::Leaving)
	{
		Fade = FMath::Min(1.f, Fade + FadeStep);
		if (Fade >= 1.f)
		{
			const bool bToTitle = Stage == EShellStage::Leaving;
			Out.Add(bToTitle ? EShellCommand::ResetToTitle : EShellCommand::ResetFight);
			Enter(bToTitle ? EShellStage::Title : EShellStage::Fight);
		}
		return;
	}
	Fade = FMath::Max(0.f, Fade - FadeStep);

	switch (Stage)
	{
	case EShellStage::Title:
		if (In.bAnyKey)
		{
			Enter(EShellStage::Menu);
		}
		break;
	case EShellStage::Menu:
		if (In.bQuit)
		{
			Out.Add(EShellCommand::Quit);
		}
		else if (In.bPlay)
		{
			Out.Add(EShellCommand::StartPlay);
			Enter(EShellStage::Starting);
		}
		break;
	case EShellStage::Starting:
		if (StageTime >= Tuning.BlendTime)
		{
			Enter(EShellStage::Fight);
		}
		break;
	case EShellStage::Fight:
		if (In.bToMenu)
		{
			Enter(EShellStage::Leaving);
		}
		else if (In.bPause && !In.bCardUp)
		{
			Out.Add(EShellCommand::Pause);
			Enter(EShellStage::Paused);
		}
		break;
	case EShellStage::Paused:
		// Leaving and restarting keep the game paused through the fade; the reset at black lets it run again.
		if (In.bToMenu)
		{
			Enter(EShellStage::Leaving);
		}
		else if (In.bRestart)
		{
			Enter(EShellStage::Restarting);
		}
		else if (In.bResume || In.bPause)
		{
			Out.Add(EShellCommand::Unpause);
			Enter(EShellStage::Fight);
		}
		break;
	default:
		break;
	}
}
