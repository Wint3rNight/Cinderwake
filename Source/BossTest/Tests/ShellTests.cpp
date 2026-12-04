// The game shell's rules: the flow from the title to the fight and back, and the records.
#include "Misc/AutomationTest.h"
#include "Shell/RunRecords.h"
#include "Shell/ShellFlow.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr EAutomationTestFlags ShellTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;
	constexpr float ShellDt = 1.f / 60.f;

	int32 Count(const TArray<EShellCommand>& Commands, EShellCommand C)
	{
		return Commands.FilterByPredicate([C](EShellCommand X) { return X == C; }).Num();
	}

	// One tick with these presses, then Seconds more with none.
	TArray<EShellCommand> Press(FShellFlow& F, const FShellInput& In, float Seconds = 0.f)
	{
		TArray<EShellCommand> All;
		F.Tick(ShellDt, In, All);
		const FShellInput None{ false, false, false, false, false, false, false, In.bCardUp };
		for (float T = 0.f; T < Seconds - 0.0001f; T += ShellDt)
		{
			F.Tick(ShellDt, None, All);
		}
		return All;
	}

	FShellInput AnyKey() { FShellInput I; I.bAnyKey = true; return I; }
	FShellInput Play() { FShellInput I; I.bPlay = true; return I; }
	FShellInput PauseKey() { FShellInput I; I.bPause = true; return I; }

	// Past the title and the camera move: in the fight.
	FShellFlow Fighting()
	{
		FShellFlow F;
		F.Start(false);
		Press(F, AnyKey());
		Press(F, Play(), 2.f);
		return F;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellFlowTest, "BossTest.UI.ShellFlow", ShellTestFlags)
bool FShellFlowTest::RunTest(const FString& Parameters)
{
	// The title waits for any key, the menu for Play, the camera moves for 1.5 s, then the fight.
	FShellFlow F;
	F.Start(false);
	TestTrue(TEXT("it starts on the title"), F.GetStage() == EShellStage::Title);
	TestEqual(TEXT("the title waits"), Press(F, FShellInput(), 30.f).Num(), 0);
	TestTrue(TEXT("still the title"), F.GetStage() == EShellStage::Title);
	TestTrue(TEXT("Play does nothing on the title"), Press(F, Play()).Num() == 0 && F.GetStage() == EShellStage::Title);
	Press(F, AnyKey());
	TestTrue(TEXT("any key: the menu"), F.GetStage() == EShellStage::Menu);
	TestFalse(TEXT("the title and menu use the title shot"), F.IsPlaying());
	TArray<EShellCommand> Out = Press(F, Play(), 1.4f);
	TestEqual(TEXT("Play moves the camera once"), Count(Out, EShellCommand::StartPlay), 1);
	TestTrue(TEXT("starting"), F.GetStage() == EShellStage::Starting);
	TestTrue(TEXT("your camera from the start"), F.IsPlaying());
	TestEqual(TEXT("no pausing while the camera moves"), Press(F, PauseKey()).Num(), 0);
	Press(F, FShellInput(), 0.2f);
	TestTrue(TEXT("after 1.5 s: the fight"), F.GetStage() == EShellStage::Fight);
	FShellFlow Q;
	Q.Start(false);
	Press(Q, AnyKey());
	FShellInput Quit;
	Quit.bQuit = true;
	TestEqual(TEXT("Quit on the menu quits"), Count(Press(Q, Quit), EShellCommand::Quit), 1);
	FShellFlow S;
	S.Start(true);
	TestTrue(TEXT("skipping the title starts in the fight"), S.GetStage() == EShellStage::Fight && S.IsPlaying());

	// The pause key pauses, and again (or Resume) lets it run; never while a card is up.
	F = Fighting();
	Out = Press(F, PauseKey());
	TestTrue(TEXT("paused"), F.GetStage() == EShellStage::Paused && Count(Out, EShellCommand::Pause) == 1);
	Out = Press(F, PauseKey());
	TestTrue(TEXT("the pause key again resumes"), F.GetStage() == EShellStage::Fight && Count(Out, EShellCommand::Unpause) == 1);
	Press(F, PauseKey());
	FShellInput Resume;
	Resume.bResume = true;
	Out = Press(F, Resume);
	TestTrue(TEXT("Resume resumes"), F.GetStage() == EShellStage::Fight && Count(Out, EShellCommand::Unpause) == 1);
	FShellInput OnCard = PauseKey();
	OnCard.bCardUp = true;
	TestTrue(TEXT("no pause over a card"), Press(F, OnCard).Num() == 0 && F.GetStage() == EShellStage::Fight);

	// Restart: still paused while it fades to black, one reset at black, then the fight fades back in.
	Press(F, PauseKey());
	FShellInput Restart;
	Restart.bRestart = true;
	Out = Press(F, Restart, 0.4f);
	TestTrue(TEXT("restarting: fading, still paused"), F.GetStage() == EShellStage::Restarting && F.GetFade() > 0.5f && F.GetFade() < 1.f
		&& Count(Out, EShellCommand::Unpause) == 0);
	Out.Append(Press(F, FShellInput(), 1.f));
	TestEqual(TEXT("one reset of the fight, at black"), Count(Out, EShellCommand::ResetFight), 1);
	TestTrue(TEXT("back in the fight, faded in"), F.GetStage() == EShellStage::Fight && F.GetFade() == 0.f);

	// Quit to menu, from the pause menu or a card: a fade, one reset at black, the title.
	Press(F, PauseKey());
	FShellInput ToMenu;
	ToMenu.bToMenu = true;
	Out = Press(F, ToMenu, 1.f);
	TestEqual(TEXT("from the pause menu: one reset to the title"), Count(Out, EShellCommand::ResetToTitle), 1);
	TestEqual(TEXT("and no fight reset"), Count(Out, EShellCommand::ResetFight), 0);
	TestTrue(TEXT("the title, faded in"), F.GetStage() == EShellStage::Title && F.GetFade() < 0.5f);
	F = Fighting();
	ToMenu.bCardUp = true;
	Out = Press(F, ToMenu, 1.f);
	TestTrue(TEXT("from a card: the title"), F.GetStage() == EShellStage::Title && Count(Out, EShellCommand::ResetToTitle) == 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShellRecords, "BossTest.UI.RunRecords", ShellTestFlags)
bool FShellRecords::RunTest(const FString& Parameters)
{
	// Every attempt counts; a victory says how many it took since the last one and whether it's the best time.
	FRunRecords R;
	TestEqual(TEXT("no best time before a victory"), R.BestTime, 0.f);
	R.NoteAttempt();
	R.NoteAttempt();
	R.NoteAttempt();
	int32 Took = 0;
	TestTrue(TEXT("the first victory is a best"), R.NoteVictory(300.f, Took));
	TestEqual(TEXT("it took three attempts"), Took, 3);
	TestEqual(TEXT("three before the first win"), R.AttemptsToFirstWin, 3);
	TestEqual(TEXT("best time"), R.BestTime, 300.f);
	R.NoteAttempt();
	TestFalse(TEXT("a slower victory isn't"), R.NoteVictory(320.f, Took));
	TestEqual(TEXT("one attempt since the last win"), Took, 1);
	TestEqual(TEXT("best time kept"), R.BestTime, 300.f);
	R.NoteAttempt();
	R.NoteAttempt();
	TestTrue(TEXT("a faster one is"), R.NoteVictory(250.f, Took));
	TestEqual(TEXT("two since the last"), Took, 2);
	TestEqual(TEXT("the first win's count stays"), R.AttemptsToFirstWin, 3);
	TestEqual(TEXT("six attempts in all"), R.Attempts, 6);
	TestEqual(TEXT("three victories"), R.Victories, 3);
	return true;
}

#endif
