#include "Encounter/EncounterFlow.h"

const TCHAR* FEncounterFlow::StageName(EEncounterStage S)
{
	switch (S)
	{
	case EEncounterStage::Dormant: return TEXT("dormant");
	case EEncounterStage::Intro: return TEXT("intro");
	case EEncounterStage::PhaseOne: return TEXT("phase one");
	case EEncounterStage::Transformation: return TEXT("transformation");
	case EEncounterStage::PhaseTwo: return TEXT("phase two");
	case EEncounterStage::Victory: return TEXT("victory");
	case EEncounterStage::PlayerDead: return TEXT("player dead");
	}
	return TEXT("?");
}

void FEncounterFlow::Enter(EEncounterStage To)
{
	Stage = To;
	StageTime = 0.f;
}

void FEncounterFlow::StartFadeOut()
{
	bFadingOut = true;
}

void FEncounterFlow::ResetNow()
{
	Enter(EEncounterStage::Dormant);
	Fade = 0.f;
	bFadingOut = false;
	++Attempt;
}

float FEncounterFlow::GetMessageAlpha() const
{
	const float From = Stage == EEncounterStage::PlayerDead ? Tuning.DeathMessageAt : Stage == EEncounterStage::Victory ? Tuning.VictoryMessageAt : -1.f;
	if (From < 0.f)
	{
		return 0.f;
	}
	return FMath::Clamp((StageTime - From) / 0.5f, 0.f, 1.f);
}

bool FEncounterFlow::IsChoiceShown() const
{
	const float At = Stage == EEncounterStage::Victory ? Tuning.VictoryChoiceAt : Stage == EEncounterStage::PlayerDead ? Tuning.DeathCardAt : -1.f;
	return At >= 0.f && StageTime >= At && !bFadingOut;
}

void FEncounterFlow::Tick(float Dt, const FEncounterView& View, TArray<EEncounterCommand>& Out)
{
	StageTime += Dt;
	const float FadeStep = Dt / FMath::Max(Tuning.FadeTime, 0.01f);

	// A fade to black ends in the reset, then fades back in.
	if (bFadingOut)
	{
		Fade = FMath::Min(1.f, Fade + FadeStep);
		if (Fade >= 1.f)
		{
			Out.Add(EEncounterCommand::ResetAll);
			bFadingOut = false;
			++Attempt;
			Enter(EEncounterStage::Dormant);
		}
		return;
	}
	Fade = FMath::Max(0.f, Fade - FadeStep);

	switch (Stage)
	{
	case EEncounterStage::Dormant:
		if (View.bPlayerNear)
		{
			Out.Add(EEncounterCommand::WakeBoss);
			Enter(EEncounterStage::Intro);
		}
		return;
	case EEncounterStage::PlayerDead:
		// The card waits for Retry (Main menu is the shell's).
		if (IsChoiceShown() && View.bFightAgainPressed)
		{
			StartFadeOut();
		}
		return;
	case EEncounterStage::Victory:
		if (IsChoiceShown() && View.bQuitPressed)
		{
			Out.Add(EEncounterCommand::Quit);
		}
		else if (IsChoiceShown() && View.bFightAgainPressed)
		{
			StartFadeOut();
		}
		return;
	default:
		break;
	}

	// In the fight: his death wins even if you fall in the same moment; your death ends it; otherwise follow him.
	if (View.Boss == EBossSituation::Dead)
	{
		Enter(EEncounterStage::Victory);
		return;
	}
	if (View.bPlayerDead)
	{
		Enter(EEncounterStage::PlayerDead);
		return;
	}
	EEncounterStage Want = Stage;
	switch (View.Boss)
	{
	case EBossSituation::Intro: Want = EEncounterStage::Intro; break;
	case EBossSituation::Fighting: Want = View.bPhaseTwo ? EEncounterStage::PhaseTwo : EEncounterStage::PhaseOne; break;
	case EBossSituation::Transforming: Want = EEncounterStage::Transformation; break;
	case EBossSituation::Dead: Want = EEncounterStage::Victory; break;
	case EBossSituation::Dormant:
		// Reset from outside. In the intro he may not have taken the wake yet, so that waits.
		Want = Stage == EEncounterStage::Intro ? Stage : EEncounterStage::Dormant;
		break;
	default: break;
	}
	if (Want != Stage)
	{
		Enter(Want);
	}
}
