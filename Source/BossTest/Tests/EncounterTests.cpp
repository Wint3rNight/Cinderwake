// The encounter flow: waking him, following the fight, a death and its reset, the victory and its choice.
#include "Misc/AutomationTest.h"
#include "Encounter/EncounterFlow.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr EAutomationTestFlags EncounterTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;
	constexpr float EncounterDt = 1.f / 60.f;

	int32 Count(const TArray<EEncounterCommand>& Commands, EEncounterCommand C)
	{
		return Commands.FilterByPredicate([C](EEncounterCommand X) { return X == C; }).Num();
	}

	// Runs the flow for Seconds with the same view, collecting every command.
	TArray<EEncounterCommand> Run(FEncounterFlow& F, const FEncounterView& View, float Seconds)
	{
		TArray<EEncounterCommand> All;
		for (float T = 0.f; T < Seconds - 0.0001f; T += EncounterDt)
		{
			F.Tick(EncounterDt, View, All);
		}
		return All;
	}

	// Awake and fighting in phase one.
	FEncounterFlow Fighting()
	{
		FEncounterFlow F;
		FEncounterView V;
		V.bPlayerNear = true;
		Run(F, V, 0.1f);
		V.Boss = EBossSituation::Fighting;
		Run(F, V, 0.1f);
		return F;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEncounterWake, "BossTest.Encounter.WakesWhenYouComeClose", EncounterTestFlags)
bool FEncounterWake::RunTest(const FString& Parameters)
{
	// Nothing happens until you come close; then he wakes once, and the stages follow what he does.
	FEncounterFlow F;
	FEncounterView V;
	TestEqual(TEXT("far away: nothing"), Run(F, V, 5.f).Num(), 0);
	TestTrue(TEXT("still dormant"), F.GetStage() == EEncounterStage::Dormant);
	V.bPlayerNear = true;
	TestEqual(TEXT("close: he wakes once"), Count(Run(F, V, 1.f), EEncounterCommand::WakeBoss), 1);
	TestTrue(TEXT("the intro"), F.GetStage() == EEncounterStage::Intro);
	V.Boss = EBossSituation::Intro;
	Run(F, V, 1.f);
	TestTrue(TEXT("still the intro while he rises"), F.GetStage() == EEncounterStage::Intro);
	V.Boss = EBossSituation::Fighting;
	Run(F, V, 0.1f);
	TestTrue(TEXT("phase one"), F.GetStage() == EEncounterStage::PhaseOne);
	V.Boss = EBossSituation::Transforming;
	Run(F, V, 0.1f);
	TestTrue(TEXT("the transformation"), F.GetStage() == EEncounterStage::Transformation);
	V.Boss = EBossSituation::Fighting;
	V.bPhaseTwo = true;
	Run(F, V, 0.1f);
	TestTrue(TEXT("phase two"), F.GetStage() == EEncounterStage::PhaseTwo);
	TestEqual(TEXT("first try"), F.GetAttempt(), 1);
	V.Boss = EBossSituation::Dormant;
	V.bPlayerNear = false;
	Run(F, V, 0.1f);
	TestTrue(TEXT("reset from outside: dormant again"), F.GetStage() == EEncounterStage::Dormant);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEncounterDeath, "BossTest.Encounter.DeathWaitsForRetry", EncounterTestFlags)
bool FEncounterDeath::RunTest(const FString& Parameters)
{
	// Your death: the message after a moment, then the card, which waits for Retry however long you leave it (a press
	// before the card does nothing). Retry fades to black, resets once at black, fades back, and he's dormant again
	// until you come close.
	FEncounterFlow F = Fighting();
	FEncounterView V;
	V.Boss = EBossSituation::Fighting;
	V.bPlayerDead = true;
	V.bFightAgainPressed = true;
	TArray<EEncounterCommand> Out = Run(F, V, 1.0f);
	TestTrue(TEXT("player dead"), F.GetStage() == EEncounterStage::PlayerDead);
	TestEqual(TEXT("no message yet"), F.GetMessageAlpha(), 0.f);
	Out.Append(Run(F, V, 1.5f));
	TestTrue(TEXT("the message is up"), F.GetMessageAlpha() > 0.9f);
	TestFalse(TEXT("no card yet"), F.IsChoiceShown());
	TestEqual(TEXT("a Retry before the card does nothing"), F.GetFade(), 0.f);
	V.bFightAgainPressed = false;
	Out.Append(Run(F, V, 30.f));
	TestTrue(TEXT("the card is up"), F.IsChoiceShown());
	TestEqual(TEXT("and it waits: no fade"), F.GetFade(), 0.f);
	TestEqual(TEXT("no reset by itself"), Count(Out, EEncounterCommand::ResetAll), 0);
	V.bFightAgainPressed = true;
	Out.Append(Run(F, V, 0.4f));
	TestTrue(TEXT("Retry: fading to black"), F.GetFade() > 0.5f && F.GetFade() < 1.f);
	TestFalse(TEXT("the card goes as the fade starts"), F.IsChoiceShown());
	Out.Append(Run(F, V, 0.3f));
	TestEqual(TEXT("one reset, at black"), Count(Out, EEncounterCommand::ResetAll), 1);
	TestTrue(TEXT("dormant again"), F.GetStage() == EEncounterStage::Dormant);
	TestEqual(TEXT("a retry"), F.GetAttempt(), 2);
	FEncounterView After;
	Out.Append(Run(F, After, 1.0f));
	TestEqual(TEXT("faded back in"), F.GetFade(), 0.f);
	TestEqual(TEXT("still one reset"), Count(Out, EEncounterCommand::ResetAll), 1);
	TestEqual(TEXT("he doesn't wake by himself"), Count(Out, EEncounterCommand::WakeBoss), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEncounterVictory, "BossTest.Encounter.VictoryOffersAChoice", EncounterTestFlags)
bool FEncounterVictory::RunTest(const FString& Parameters)
{
	// His death: the message, then the choice. Pressing early does nothing; quit quits, fight again fades and resets.
	FEncounterFlow F = Fighting();
	FEncounterView V;
	V.Boss = EBossSituation::Dead;
	V.bFightAgainPressed = true;
	V.bQuitPressed = true;
	TArray<EEncounterCommand> Out = Run(F, V, 3.f);
	TestTrue(TEXT("victory"), F.GetStage() == EEncounterStage::Victory);
	TestTrue(TEXT("the message is up"), F.GetMessageAlpha() > 0.9f);
	TestFalse(TEXT("no choice yet"), F.IsChoiceShown());
	TestEqual(TEXT("early presses do nothing"), Out.Num(), 0);
	FEncounterView Wait;
	Wait.Boss = EBossSituation::Dead;
	Run(F, Wait, 2.f);
	TestTrue(TEXT("the choice is up"), F.IsChoiceShown());
	FEncounterFlow Q = F;
	FEncounterView Quit = Wait;
	Quit.bQuitPressed = true;
	TestEqual(TEXT("quit quits"), Count(Run(Q, Quit, EncounterDt), EEncounterCommand::Quit), 1);
	FEncounterView Again = Wait;
	Again.bFightAgainPressed = true;
	Out = Run(F, Again, 1.f);
	TestEqual(TEXT("fight again resets once"), Count(Out, EEncounterCommand::ResetAll), 1);
	TestTrue(TEXT("dormant again"), F.GetStage() == EEncounterStage::Dormant);
	FEncounterView Dead;
	Dead.Boss = EBossSituation::Fighting;
	Dead.bPlayerDead = true;
	FEncounterFlow D = Fighting();
	Run(D, Dead, 0.1f);
	Dead.Boss = EBossSituation::Dead;
	Run(D, Dead, 0.5f);
	TestTrue(TEXT("dying first, his later death doesn't turn it into a victory"), D.GetStage() == EEncounterStage::PlayerDead);
	FEncounterFlow Both = Fighting();
	FEncounterView Trade;
	Trade.Boss = EBossSituation::Dead;
	Trade.bPlayerDead = true;
	Run(Both, Trade, 0.5f);
	TestTrue(TEXT("both falling in the same moment is a victory"), Both.GetStage() == EEncounterStage::Victory);
	return true;
}

#endif
