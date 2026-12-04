// The boss's phase-one director: distance bands, scoring, combos, the rhythm and fallbacks.
#include "Misc/AutomationTest.h"
#include "Boss/BossDirector.h"
#include "Boss/BossMovement.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr EAutomationTestFlags DirectorTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	enum EIds { Swing, Delayed, Reverse, Crushing, Double, Punish, Judgment, SoulMark, Advance };

	FBossOption Opt(int32 Id, float Min, float Max, EBossAngleRule Angle, FBossBandWeights W, float Cooldown = 0.f)
	{
		FBossOption O;
		O.Id = Id;
		O.MinRange = Min;
		O.MaxRange = Max;
		O.Angle = Angle;
		O.Weights = W;
		O.Cooldown = Cooldown;
		return O;
	}

	// His actions' ranges, angles and weights.
	TArray<FBossOption> PhaseOne()
	{
		TArray<FBossOption> O = {
			Opt(Swing, 0.f, 430.f, EBossAngleRule::FrontAndSides, { 1.0f, 0.2f, 0.f, 0.f }),
			Opt(Delayed, 0.f, 490.f, EBossAngleRule::FrontAndSides, { 0.5f, 0.1f, 0.f, 0.f }),
			Opt(Reverse, 0.f, 320.f, EBossAngleRule::FrontSidesAndRear, { 0.8f, 0.f, 0.f, 0.f }),
			Opt(Crushing, 0.f, 400.f, EBossAngleRule::FrontAndSides, { 0.6f, 0.5f, 0.f, 0.f }),
			Opt(Double, 0.f, 430.f, EBossAngleRule::FrontAndSides, { 1.0f, 0.2f, 0.f, 0.f }),
			Opt(Punish, 0.f, 350.f, EBossAngleRule::FrontAndSides, { 0.6f, 0.f, 0.f, 0.f }),
			Opt(Judgment, 0.f, 800.f, EBossAngleRule::FrontOnly, { 0.3f, 0.8f, 0.2f, 0.f }, 12.f),
			Opt(SoulMark, 250.f, 1200.f, EBossAngleRule::FrontOnly, { 0.f, 0.5f, 0.7f, 0.5f }, 10.f),
			Opt(Advance, 400.f, 1150.f, EBossAngleRule::Any, { 0.f, 0.3f, 0.8f, 1.2f }, 7.f),
		};
		O[Reverse].RearWeight = 1.5f;
		O[Punish].bNeedsPunishTrigger = true;
		return O;
	}

	FBossComboOption Combo(int32 Id, int32 Opener, TArray<int32> FollowUps)
	{
		FBossComboOption C;
		C.Id = Id;
		C.Opener = Opener;
		C.FollowUps = MoveTemp(FollowUps);
		return C;
	}

	// His combos.
	TArray<FBossComboOption> CombosAF()
	{
		return { Combo(0, Swing, { Punish }), Combo(1, Swing, { Delayed }), Combo(2, Reverse, { Crushing }),
			Combo(3, Crushing, { Delayed }), Combo(4, Swing, { Reverse, Judgment }), Combo(5, SoulMark, { Advance }) };
	}

	FBossDirector Make(TArray<FBossComboOption> Combos = TArray<FBossComboOption>())
	{
		FBossDirector D;
		D.Init(PhaseOne(), MoveTemp(Combos), FBossDirectorTuning());
		return D;
	}

	FBossPerception See(float Edge, float Angle = 0.f)
	{
		FBossPerception P;
		P.EdgeCm = Edge;
		P.AngleDeg = Angle;
		return P;
	}

	// Attack picks over many rolls from one situation (the director's state is copied for each roll).
	TMap<int32, int32> Picks(const FBossDirector& Base, const FBossPerception& P, int32 Count = 3000)
	{
		FRandomStream Rng(77);
		TMap<int32, int32> Out;
		for (int32 i = 0; i < Count; ++i)
		{
			FBossDirector D = Base;
			const FBossDecision R = D.Decide(P, Rng);
			Out.FindOrAdd(R.Move == EBossMove::Attack ? R.Action : -1 - static_cast<int32>(R.Move))++;
		}
		return Out;
	}

	constexpr int32 ApproachKey = -1 - static_cast<int32>(EBossMove::Approach);
	constexpr int32 CircleKey = -1 - static_cast<int32>(EBossMove::Circle);
	constexpr int32 RepositionKey = -1 - static_cast<int32>(EBossMove::Reposition);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorBandHysteresis, "BossTest.Boss.Director.BandHysteresis", DirectorTestFlags)
bool FDirectorBandHysteresis::RunTest(const FString& Parameters)
{
	// The distance bands, with a little slack at every edge so standing on one doesn't flicker.
	FBossDirector D = Make();
	D.Observe(See(240.f), true, 0.1f);
	TestTrue(TEXT("2.4 m: close"), D.GetBand() == EBossBand::Close);
	TestFalse(TEXT("2.6 m: still close (inside the hysteresis)"), D.Observe(See(260.f), true, 0.1f));
	TestTrue(TEXT("still close"), D.GetBand() == EBossBand::Close);
	TestTrue(TEXT("2.75 m: medium, and the change is reported"), D.Observe(See(275.f), true, 0.1f) && D.GetBand() == EBossBand::Medium);
	TestFalse(TEXT("back to 2.4 m: still medium"), D.Observe(See(240.f), true, 0.1f));
	TestTrue(TEXT("2.25 m: close again"), D.Observe(See(225.f), true, 0.1f) && D.GetBand() == EBossBand::Close);
	TestTrue(TEXT("12 m: extreme"), D.Observe(See(1200.f), true, 0.1f) && D.GetBand() == EBossBand::Extreme);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorAngleHysteresis, "BossTest.Boss.Director.AngleHysteresis", DirectorTestFlags)
bool FDirectorAngleHysteresis::RunTest(const FString& Parameters)
{
	FBossDirector D = Make();
	D.Observe(See(200.f, 40.f), true, 0.1f);
	TestTrue(TEXT("40 deg: front"), D.GetAngleBand() == EBossAngleBand::Front);
	D.Observe(See(200.f, 48.f), true, 0.1f);
	TestTrue(TEXT("48 deg: still front"), D.GetAngleBand() == EBossAngleBand::Front);
	D.Observe(See(200.f, 52.f), true, 0.1f);
	TestTrue(TEXT("52 deg: side"), D.GetAngleBand() == EBossAngleBand::Side);
	D.Observe(See(200.f, 42.f), true, 0.1f);
	TestTrue(TEXT("42 deg: still side"), D.GetAngleBand() == EBossAngleBand::Side);
	D.Observe(See(200.f, 150.f), true, 0.1f);
	TestTrue(TEXT("150 deg: behind"), D.GetAngleBand() == EBossAngleBand::Behind);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorWeightTables, "BossTest.Boss.Director.WeightTables", DirectorTestFlags)
bool FDirectorWeightTables::RunTest(const FString& Parameters)
{
	// Close, in front: the close-range weights. Punishment Sweep needs its trigger and Soul Mark its minimum range.
	FBossDirector D = Make();
	D.Observe(See(150.f), true, 0.1f);
	const TMap<int32, int32> R = Picks(D, See(150.f), 6000);
	const float Total = 1.0f + 1.0f + 0.8f + 0.5f + 0.6f + 0.3f + 0.8f + 0.25f;
	auto Share = [&R](int32 K) { return R.FindRef(K) / 6000.f; };
	TestTrue(FString::Printf(TEXT("the swing about %.2f (%.2f)"), 1.f / Total, Share(Swing)), FMath::Abs(Share(Swing) - 1.f / Total) < 0.03f);
	TestTrue(FString::Printf(TEXT("Judgment Slam about %.2f (%.2f)"), 0.3f / Total, Share(Judgment)), FMath::Abs(Share(Judgment) - 0.3f / Total) < 0.02f);
	TestTrue(FString::Printf(TEXT("circling about %.2f (%.2f)"), 0.8f / Total, Share(CircleKey)), FMath::Abs(Share(CircleKey) - 0.8f / Total) < 0.03f);
	TestFalse(TEXT("no approach when close"), R.Contains(ApproachKey));
	TestTrue(FString::Printf(TEXT("backing off about %.2f (%.2f)"), 0.25f / Total, Share(RepositionKey)), FMath::Abs(Share(RepositionKey) - 0.25f / Total) < 0.02f);
	TestFalse(TEXT("no Soul Mark inside 2.5 m"), R.Contains(SoulMark));
	FBossDirector Far = Make();
	Far.Observe(See(800.f), true, 0.1f);
	const TMap<int32, int32> F = Picks(Far, See(800.f));
	TestTrue(TEXT("8 m: the Advance, Soul Mark, the slam, approach, circling; no melee"), F.Contains(Advance) && F.Contains(SoulMark) && F.Contains(ApproachKey)
		&& !F.Contains(Swing) && !F.Contains(Crushing));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorRangeAndAngle, "BossTest.Boss.Director.RangeAndAngle", DirectorTestFlags)
bool FDirectorRangeAndAngle::RunTest(const FString& Parameters)
{
	FBossDirector D = Make();
	D.Observe(See(300.f, 70.f), true, 0.1f);
	TestFalse(TEXT("at his side, Judgment Slam (front only) isn't valid"), D.IsValidNow(Judgment, See(300.f, 70.f), false));
	TestTrue(TEXT("the swing is"), D.IsValidNow(Swing, See(300.f, 70.f), false));
	TestFalse(TEXT("out of range is invalid"), D.IsValidNow(Swing, See(500.f, 0.f), false));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorRearQuarter, "BossTest.Boss.Director.RearQuarterSweep", DirectorTestFlags)
bool FDirectorRearQuarter::RunTest(const FString& Parameters)
{
	FBossDirector D = Make();
	D.Observe(See(150.f, 110.f), true, 0.1f);
	const TMap<int32, int32> R = Picks(D, See(150.f, 110.f));
	TestTrue(TEXT("rear quarter: Reverse Sweep is the only attack"), R.Contains(Reverse) && !R.Contains(Swing) && !R.Contains(Double));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorCooldown, "BossTest.Boss.Director.Cooldown", DirectorTestFlags)
bool FDirectorCooldown::RunTest(const FString& Parameters)
{
	FBossDirector D = Make();
	D.Observe(See(800.f), true, 0.1f);
	D.NoteStepStarted(Advance);
	TestTrue(TEXT("the cooldown starts when it plays"), FMath::IsNearlyEqual(D.GetCooldownLeft(Advance), 7.f));
	TestFalse(TEXT("on cooldown: not valid"), D.IsValidNow(Advance, See(800.f), false));
	D.Observe(See(800.f), true, 7.f);
	TestTrue(TEXT("7 s later: valid again"), D.IsValidNow(Advance, See(800.f), false));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorRepetition, "BossTest.Boss.Director.RepetitionLastFive", DirectorTestFlags)
bool FDirectorRepetition::RunTest(const FString& Parameters)
{
	// Repetition: each recent use lowers a move's weight, down to a floor.
	FBossDirector D = Make();
	TestEqual(TEXT("unused: 1"), D.RepetitionScale(FBossDirector::ActionKey(Swing)), 1.f);
	D.NoteCommitted(Swing, -1);
	D.NoteCommitted(Swing, -1);
	TestEqual(TEXT("twice: 0.6"), D.RepetitionScale(FBossDirector::ActionKey(Swing)), 0.6f, 0.001f);
	D.NoteCommitted(Swing, -1);
	D.NoteCommitted(Swing, -1);
	TestEqual(TEXT("four times: floored at 0.4"), D.RepetitionScale(FBossDirector::ActionKey(Swing)), 0.4f, 0.001f);
	for (int32 i = 0; i < 5; ++i)
	{
		D.NoteCommitted(Reverse, -1);
	}
	TestEqual(TEXT("pushed out of the last five: 1 again"), D.RepetitionScale(FBossDirector::ActionKey(Swing)), 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorComboStop, "BossTest.Boss.Director.ComboStopWeight", DirectorTestFlags)
bool FDirectorComboStop::RunTest(const FString& Parameters)
{
	// At commit: stopping weighs half the opener's valid combos' weights, so it stops alone about a third of the time
	// whether it opens three combos or one.
	FBossDirector D = Make(CombosAF());
	FRandomStream Rng(5);
	TMap<int32, int32> R;
	int32 ReverseStops = 0;
	for (int32 i = 0; i < 6000; ++i)
	{
		R.FindOrAdd(D.RollCombo(Swing, Rng))++;
		ReverseStops += D.RollCombo(Reverse, Rng) == -1 ? 1 : 0;
	}
	const float Stop = R.FindRef(-1) / 6000.f;
	TestTrue(FString::Printf(TEXT("the swing stops about a third of the time (%.3f)"), Stop), FMath::Abs(Stop - 1.f / 3.f) < 0.02f);
	TestTrue(FString::Printf(TEXT("Reverse Sweep too (%.3f)"), ReverseStops / 6000.f), FMath::Abs(ReverseStops / 6000.f - 1.f / 3.f) < 0.02f);
	TestTrue(TEXT("A, B and E all come out, never C, D or F"), R.Contains(0) && R.Contains(1) && R.Contains(4) && !R.Contains(2) && !R.Contains(3) && !R.Contains(5));
	TestEqual(TEXT("an opener with no combo always stops"), D.RollCombo(Punish, Rng), -1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorComboStopBase, "BossTest.Boss.Director.ComboStopUsesBaseWeights", DirectorTestFlags)
bool FDirectorComboStopBase::RunTest(const FString& Parameters)
{
	// The stop weighs the combos' base weights, not their repetition-lowered ones: after several swings every swing
	// combo is lowered, so stopping wins more often. Lowering the stop with them would cancel that (and the habit boosts).
	FBossDirector D = Make(CombosAF());
	D.NoteCommitted(Swing, -1);
	D.NoteCommitted(Swing, -1);
	D.NoteCommitted(Swing, -1);
	FRandomStream Rng(17);
	int32 Stops = 0;
	for (int32 i = 0; i < 6000; ++i)
	{
		Stops += D.RollCombo(Swing, Rng) == -1 ? 1 : 0;
	}
	const float Stop = Stops / 6000.f;
	TestTrue(FString::Printf(TEXT("stops about 1.5/2.7 of the time (%.3f)"), Stop), FMath::Abs(Stop - 1.5f / 2.7f) < 0.02f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorMustAttack, "BossTest.Boss.Director.MustAttackAfterNeutral", DirectorTestFlags)
bool FDirectorMustAttack::RunTest(const FString& Parameters)
{
	// After too long without attacking, no movement is picked while any attack fits; with none fitting he still moves.
	FBossDirector D = Make();
	D.Observe(See(150.f), true, 2.6f);
	const TMap<int32, int32> R = Picks(D, See(150.f), 2000);
	TestFalse(TEXT("close, 2.6 s of neutral: no circling or backing off"), R.Contains(CircleKey) || R.Contains(RepositionKey) || R.Contains(ApproachKey));
	FBossDirector Far = Make();
	Far.Observe(See(1300.f, 0.f), true, 2.6f);
	Far.NoteStepStarted(Advance); // the Advance cools down: nothing fits from this far
	const TMap<int32, int32> F = Picks(Far, See(1300.f, 0.f), 200);
	TestTrue(TEXT("nothing scoring: he still moves"), F.Contains(ApproachKey) || F.Contains(CircleKey));
	FBossDirector Hit = Make();
	Hit.Observe(See(150.f), true, 0.1f);
	Hit.NoteBeatBroken();
	const TMap<int32, int32> H = Picks(Hit, See(150.f), 2000);
	TestFalse(TEXT("right after a hit he never backs off"), H.Contains(RepositionKey));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorComboGGates, "BossTest.Boss.Director.ComboGGates", DirectorTestFlags)
bool FDirectorComboGGates::RunTest(const FString& Parameters)
{
	// Combo G: Double Execution, Crushing Overhead, Delayed Execution. Only once all three have played this attempt,
	// only right after a breather, not too often, and it counts as two big attacks.
	TArray<FBossComboOption> Combos = CombosAF();
	FBossComboOption G = Combo(6, Double, { Crushing, Delayed });
	G.Cooldown = 25.f;
	G.bNeedsFreshBeat = true;
	G.bNeedsSeen = true;
	G.Majors = 2;
	Combos.Add(G);
	FBossDirector D = Make(Combos);
	FRandomStream Rng(21);
	auto Rolls = [&D, &Rng]() { bool bG = false; for (int32 i = 0; i < 400; ++i) { bG |= D.RollCombo(Double, Rng) == 6; } return bG; };
	TestFalse(TEXT("not before its moves have played"), Rolls());
	D.NoteStepStarted(Double);
	D.NoteStepStarted(Crushing);
	TestFalse(TEXT("not with one still unseen"), Rolls());
	D.NoteStepStarted(Delayed);
	TestTrue(TEXT("once all three have played"), Rolls());
	D.NoteCommitted(Swing, -1);
	TestFalse(TEXT("not right after another major"), Rolls());
	TestEqual(TEXT("one major: a pause, not a breather"), D.PauseAfterAttack(), 0.25f, 0.001f);
	D.NoteCommitted(Swing, -1);
	TestEqual(TEXT("two majors: the breather resets the count"), D.PauseAfterAttack(), 1.f, 0.001f);
	TestTrue(TEXT("after a breather it can come"), Rolls());
	D.NoteCommitted(Double, 6);
	TestEqual(TEXT("it counts as two majors: a breather follows at once"), D.PauseAfterAttack(), 1.f, 0.001f);
	D.Observe(See(200.f), true, 24.f);
	TestFalse(TEXT("24 s later, still cooling down"), Rolls());
	D.Observe(See(200.f), true, 1.1f);
	D.NoteCommitted(Reverse, 2); // another combo in between, so G isn't "the same combo twice"
	D.PauseAfterAttack();
	D.Observe(See(200.f), true, 1.1f); // a long enough pause counts as a breather
	TestTrue(TEXT("after 25 s it can come again"), Rolls());
	D.Reset();
	TestFalse(TEXT("a retry forgets what he has shown"), Rolls());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorComboNoRepeat, "BossTest.Boss.Director.ComboNoRepeat", DirectorTestFlags)
bool FDirectorComboNoRepeat::RunTest(const FString& Parameters)
{
	FBossDirector D = Make(CombosAF());
	D.NoteCommitted(Reverse, 2); // Combo C
	FRandomStream Rng(9);
	bool bRepeat = false;
	for (int32 i = 0; i < 500; ++i)
	{
		bRepeat |= D.RollCombo(Reverse, Rng) == 2;
	}
	TestFalse(TEXT("never the same combo twice in a row"), bRepeat);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorComboCooldown, "BossTest.Boss.Director.ComboCooldownInvalid", DirectorTestFlags)
bool FDirectorComboCooldown::RunTest(const FString& Parameters)
{
	// Combo E ends in Judgment Slam: while the slam cools down, E can't be rolled.
	FBossDirector D = Make(CombosAF());
	D.NoteStepStarted(Judgment);
	FRandomStream Rng(11);
	bool bE = false;
	for (int32 i = 0; i < 500; ++i)
	{
		bE |= D.RollCombo(Swing, Rng) == 4;
	}
	TestFalse(TEXT("a combo with an attack on cooldown is invalid"), bE);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorComboRepetition, "BossTest.Boss.Director.ComboRepetitionUsesLower", DirectorTestFlags)
bool FDirectorComboRepetition::RunTest(const FString& Parameters)
{
	// A combo's weight uses the lower of its own and its opener's repetition multipliers.
	FBossDirector D = Make(CombosAF());
	D.NoteCommitted(Swing, -1);
	D.NoteCommitted(Swing, -1);
	D.NoteCommitted(Swing, -1); // the swing used recently
	TestEqual(TEXT("Combo A's weight is the opener's 0.4"), D.ComboWeight(0), 0.4f, 0.001f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorBreather, "BossTest.Boss.Director.BreatherAfterTwo", DirectorTestFlags)
bool FDirectorBreather::RunTest(const FString& Parameters)
{
	// The punish windows: a short pause after each action, a longer breather after every second big attack.
	FBossDirector D = Make();
	D.NoteCommitted(Swing, -1);
	TestEqual(TEXT("after one: the 0.25 s commitment pause"), D.PauseAfterAttack(), 0.25f);
	D.NoteCommitted(Reverse, -1);
	TestEqual(TEXT("after the second: the 1.0 s breather"), D.PauseAfterAttack(), 1.0f);
	D.NoteCommitted(Swing, -1);
	TestEqual(TEXT("the count starts again"), D.PauseAfterAttack(), 0.25f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorHitEndsBreather, "BossTest.Boss.Director.HitEndsBreather", DirectorTestFlags)
bool FDirectorHitEndsBreather::RunTest(const FString& Parameters)
{
	// A hit during the breather ends it (the character leaves Neutral); the breather still counts as taken.
	FBossDirector D = Make();
	D.NoteCommitted(Swing, -1);
	D.NoteCommitted(Swing, -1);
	TestEqual(TEXT("the breather"), D.PauseAfterAttack(), 1.0f);
	D.NoteBeatBroken();
	D.NoteCommitted(Swing, -1);
	TestEqual(TEXT("broken by a hit, it still reset the count"), D.PauseAfterAttack(), 0.25f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorNeutralClears, "BossTest.Boss.Director.NeutralTimeClearsMajors", DirectorTestFlags)
bool FDirectorNeutralClears::RunTest(const FString& Parameters)
{
	// A long enough stretch without attacking counts as a breather too: the next action counts as the first again.
	FBossDirector D = Make();
	D.NoteCommitted(Swing, -1);
	D.PauseAfterAttack();
	D.Observe(See(300.f), true, 1.0f);
	D.NoteCommitted(Swing, -1);
	TestEqual(TEXT("one second of neutral cleared the count"), D.PauseAfterAttack(), 0.25f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorChainValidity, "BossTest.Boss.Director.ChainPointValidity", DirectorTestFlags)
bool FDirectorChainValidity::RunTest(const FString& Parameters)
{
	// At the chain point a follow-up checks range and angle (its cooldown was checked at commit).
	FBossDirector D = Make(CombosAF());
	D.Observe(See(200.f), true, 0.1f);
	TestTrue(TEXT("Crushing Overhead after Reverse Sweep at 2 m: valid"), D.IsValidNow(Crushing, See(200.f), true));
	TestFalse(TEXT("at 5 m: out of range, the opener's full recovery plays"), D.IsValidNow(Crushing, See(500.f), true));
	D.Observe(See(200.f, 150.f), true, 0.1f);
	TestFalse(TEXT("behind him: invalid"), D.IsValidNow(Crushing, See(200.f, 150.f), true));
	D.NoteStepStarted(Judgment);
	D.Observe(See(200.f), true, 0.1f);
	D.Observe(See(200.f), true, 0.1f);
	TestTrue(TEXT("a follow-up ignores its own cooldown (checked at commit)"), D.IsValidNow(Judgment, See(200.f), true));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorFallbacks, "BossTest.Boss.Director.Fallbacks", DirectorTestFlags)
bool FDirectorFallbacks::RunTest(const FString& Parameters)
{
	FRandomStream Rng(3);
	FBossDirector Down = Make();
	FBossPerception P = See(200.f);
	P.bPlayerDown = true;
	TestTrue(TEXT("player down: wait"), Down.Decide(P, Rng).Move == EBossMove::Wait);
	FBossDirector Behind = Make();
	Behind.Observe(See(150.f, 160.f), true, 0.1f);
	const EBossMove BehindClose = Behind.Decide(See(150.f, 160.f), Rng).Move;
	TestTrue(TEXT("behind and close: he repositions (the backstab spot moves)"), BehindClose == EBossMove::Reposition);
	FBossDirector BehindMid = Make();
	BehindMid.Observe(See(350.f, 160.f), true, 0.1f);
	const EBossMove Mid = BehindMid.Decide(See(350.f, 160.f), Rng).Move;
	TestTrue(TEXT("behind at medium: he turns, or moves"), Mid == EBossMove::Turn || Mid == EBossMove::Approach || Mid == EBossMove::Circle);
	FBossDirector Empty;
	Empty.Init(TArray<FBossOption>(), TArray<FBossComboOption>(), FBossDirectorTuning());
	Empty.Observe(See(150.f), true, 0.1f);
	const EBossMove None = Empty.Decide(See(150.f), Rng).Move;
	TestTrue(TEXT("nothing valid: he repositions or circles, never stands still forever"), None == EBossMove::Reposition || None == EBossMove::Circle);
	const FBossDecision C = Make().Decide(See(150.f), Rng);
	TestTrue(TEXT("every decision explains itself"), !C.Why.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorPursuit, "BossTest.Boss.Director.PursuitAfterFour", DirectorTestFlags)
bool FDirectorPursuit::RunTest(const FString& Parameters)
{
	// He starts chasing once you stay far away long enough, twice as soon while you're running away from him (a
	// keeping-away habit starts it sooner still: HabitStartsPursuit).
	FBossDirector D = Make();
	D.Observe(See(900.f), true, 3.9f);
	TestFalse(TEXT("3.9 s far, standing: not yet"), D.PursuitActive());
	D.Observe(See(900.f), true, 0.2f);
	TestTrue(TEXT("4.1 s: pursuit"), D.PursuitActive());
	D.Observe(See(500.f), true, 0.1f);
	TestFalse(TEXT("back to medium, standing: over"), D.PursuitActive());

	FBossPerception Running = See(900.f);
	Running.AwaySpeed = 480.f;
	FBossDirector R = Make();
	R.Observe(Running, true, 1.9f);
	TestFalse(TEXT("1.9 s far, running away: not yet"), R.PursuitActive());
	R.Observe(Running, true, 0.2f);
	TestTrue(TEXT("2.1 s running away: pursuit"), R.PursuitActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorPursuitCarriesOn, "BossTest.Boss.Director.PursuitCarriesOnWhileYouRun", DirectorTestFlags)
bool FDirectorPursuitCarriesOn::RunTest(const FString& Parameters)
{
	// A chase that has caught up to medium range carries on while you're still running away from him, and ends once you
	// stop, turn back, or he reaches you.
	auto Running = [](float Edge, float Away)
	{
		FBossPerception P = See(Edge);
		P.AwaySpeed = Away;
		return P;
	};
	FBossDirector D = Make();
	D.Observe(See(900.f), true, 5.f);
	D.Observe(Running(500.f, 480.f), true, 2.f);
	TestTrue(TEXT("caught up to 5 m while you run away at 4.8 m/s: still chasing"), D.PursuitActive());
	D.Observe(Running(500.f, 100.f), true, 0.1f);
	TestFalse(TEXT("you slow to 1 m/s away: over"), D.PursuitActive());

	FBossDirector Back = Make();
	Back.Observe(See(900.f), true, 5.f);
	Back.Observe(Running(500.f, -300.f), true, 0.1f);
	TestFalse(TEXT("you turn back toward him: over"), Back.PursuitActive());

	FBossDirector Reached = Make();
	Reached.Observe(See(900.f), true, 5.f);
	Reached.Observe(Running(150.f, 480.f), true, 0.1f);
	TestFalse(TEXT("he reaches close range: over (he attacks instead)"), Reached.PursuitActive());

	FBossDirector Fresh = Make();
	Fresh.Observe(Running(500.f, 480.f), true, 5.f);
	TestFalse(TEXT("running away at medium range alone doesn't start a chase"), Fresh.PursuitActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorSeed, "BossTest.Boss.Director.SameSeedSameDecisions", DirectorTestFlags)
bool FDirectorSeed::RunTest(const FString& Parameters)
{
	FBossDirector A = Make(CombosAF());
	FBossDirector B = Make(CombosAF());
	FRandomStream RA(42), RB(42);
	bool bSame = true;
	for (int32 i = 0; i < 60; ++i)
	{
		const FBossPerception P = See(100.f + (i % 9) * 120.f, (i * 37) % 180);
		A.Observe(P, true, 0.3f);
		B.Observe(P, true, 0.3f);
		const FBossDecision X = A.Decide(P, RA);
		const FBossDecision Y = B.Decide(P, RB);
		bSame &= X.Move == Y.Move && X.Action == Y.Action && FMath::IsNearlyEqual(X.Duration, Y.Duration);
		if (X.Move == EBossMove::Attack)
		{
			const int32 CA = A.RollCombo(X.Action, RA);
			bSame &= CA == B.RollCombo(Y.Action, RB);
			A.NoteCommitted(X.Action, CA);
			B.NoteCommitted(Y.Action, CA);
		}
	}
	TestTrue(TEXT("the same seed gives the same 60 decisions"), bSame);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorPin, "BossTest.Boss.Director.PinAction", DirectorTestFlags)
bool FDirectorPin::RunTest(const FString& Parameters)
{
	// Tests (the guard smoke tests) pin him to one action: that action whenever it fits, and no combos.
	FBossDirector D = Make(CombosAF());
	D.PinAction(Swing);
	D.Observe(See(200.f), true, 0.1f);
	const TMap<int32, int32> R = Picks(D, See(200.f), 300);
	TestTrue(TEXT("only the pinned action"), R.Num() == 1 && R.Contains(Swing));
	FRandomStream Rng(1);
	TestEqual(TEXT("no combos"), D.RollCombo(Swing, Rng), -1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovementArena, "BossTest.Boss.Movement.ArenaClampAndCircle", DirectorTestFlags)
bool FMovementArena::RunTest(const FString& Parameters)
{
	const FVector Centre(1000.f, 0.f, 0.f);
	TestTrue(TEXT("inside: unchanged"), ClampToArena(FVector(1500.f, 0.f, 0.f), Centre, 1300.f).Equals(FVector(1500.f, 0.f, 0.f)));
	TestTrue(TEXT("outside: pulled onto the 13 m edge"), ClampToArena(FVector(3000.f, 0.f, 50.f), Centre, 1300.f).Equals(FVector(2300.f, 0.f, 50.f), 0.1));
	const FVector Tangent = CircleDirection(FVector(0.f, 0.f, 0.f), FVector(500.f, 0.f, 0.f), 1);
	TestTrue(TEXT("circling: across the line to the player"), FMath::IsNearlyZero(Tangent.X, 0.001) && FMath::IsNearlyEqual(FMath::Abs(Tangent.Y), 1.0, 0.001));
	TestTrue(TEXT("the other way flips it"), CircleDirection(FVector::ZeroVector, FVector(500.f, 0.f, 0.f), -1).Equals(-Tangent, 0.001));
	TestTrue(TEXT("heading out of the disc within 0.5 s"), LeavesArena(FVector(2250.f, 0.f, 0.f), FVector(1.f, 0.f, 0.f), 200.f, 0.5f, Centre, 1300.f));
	TestFalse(TEXT("heading inward: fine"), LeavesArena(FVector(2250.f, 0.f, 0.f), FVector(-1.f, 0.f, 0.f), 200.f, 0.5f, Centre, 1300.f));
	const FVector Slide = SlideAlongWall(FVector(2290.f, 0.f, 0.f), FVector(1.f, 0.f, 0.f), Centre, 1300.f);
	TestTrue(TEXT("backing into the wall: slides along it instead"), FMath::Abs(Slide.X) < 0.01f);
	return true;
}

// ---- Edge cases and exploits ----

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorHitInPause, "BossTest.Boss.Director.HitInPauseFloors", DirectorTestFlags)
bool FDirectorHitInPause::RunTest(const FString& Parameters)
{
	// A hit in his pause cuts it, but never below the minimum, or the punish answers miss their margin.
	const FBossDirector D = Make();
	TestEqual(TEXT("breather from 10.0, hit at 10.1: ends at 10.25"), D.PauseEndAfterHit(10.f, 1.f, 10.1f), 10.25f, 0.001f);
	TestEqual(TEXT("hit at 10.6: ends now"), D.PauseEndAfterHit(10.f, 1.f, 10.6f), 10.6f, 0.001f);
	TestEqual(TEXT("the short pause can't be cut"), D.PauseEndAfterHit(10.f, 0.25f, 10.05f), 10.25f, 0.001f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorNoMoveLoop, "BossTest.Boss.Director.NoMovementLoopAfterHit", DirectorTestFlags)
bool FDirectorNoMoveLoop::RunTest(const FString& Parameters)
{
	// A hit that ends a movement means the next decision doesn't circle, so hits can't farm interrupted movements.
	FBossDirector D = Make();
	D.Observe(See(150.f), true, 0.1f);
	D.NoteBeatBroken();
	const TMap<int32, int32> R = Picks(D, See(150.f), 2000);
	TestFalse(TEXT("no circling right after a hit"), R.Contains(CircleKey));
	FRandomStream Rng(4);
	D.Decide(See(150.f), Rng);
	TestTrue(TEXT("only for that one decision"), Picks(D, See(150.f), 2000).Contains(CircleKey));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorFollowUpAngle, "BossTest.Boss.Director.FollowUpAngle90", DirectorTestFlags)
bool FDirectorFollowUpAngle::RunTest(const FString& Parameters)
{
	// He can't turn in recovery and a sidestep leaves you well off to his side, so follow-ups accept anything roughly
	// in front. One sidestep can't skip Combo E's front-only finisher.
	FBossDirector D = Make();
	D.Observe(See(300.f, 70.f), true, 0.1f);
	TestTrue(TEXT("Judgment Slam as a follow-up at 70 deg"), D.IsValidNow(Judgment, See(300.f, 70.f), true));
	TestFalse(TEXT("but not as an opener"), D.IsValidNow(Judgment, See(300.f, 70.f), false));
	D.Observe(See(300.f, 110.f), true, 0.1f);
	TestFalse(TEXT("at 110 deg: refused"), D.IsValidNow(Judgment, See(300.f, 110.f), true));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorFollowUpDown, "BossTest.Boss.Director.FollowUpRefusedWhenDown", DirectorTestFlags)
bool FDirectorFollowUpDown::RunTest(const FString& Parameters)
{
	// Combo D's chain point can come while a landed Overhead still has you down: never then.
	FBossDirector D = Make();
	FBossPerception P = See(200.f);
	D.Observe(P, true, 0.1f);
	P.bPlayerDown = true;
	TestFalse(TEXT("knocked down: no follow-up"), D.IsValidNow(Delayed, P, true));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorBandWiggle, "BossTest.Boss.Director.BandWiggle", DirectorTestFlags)
bool FDirectorBandWiggle::RunTest(const FString& Parameters)
{
	// Wiggling back and forth across a band edge while he circles: a movement only rethinks after a short time in the
	// new band, so he can't be made to flicker between decisions.
	FBossDirector D = Make();
	D.Observe(See(600.f), true, 0.1f);
	float InMove = 0.f;
	int32 Decisions = 0;
	for (int32 i = 0; i < 600; ++i)
	{
		const float T = i / 60.f;
		const float Edge = 600.f + 30.f * FMath::Sin(T * 2.f * PI / 0.3f);
		InMove += 1.f / 60.f;
		if (D.Observe(See(Edge), true, 1.f / 60.f) && D.ShouldRedecide(EBossMove::Circle, InMove))
		{
			++Decisions;
			InMove = 0.f;
		}
	}
	TestTrue(FString::Printf(TEXT("%d re-decisions in 10 s (at most 30)"), Decisions), Decisions <= 30);
	FBossDirector A = Make();
	A.Observe(See(700.f), true, 0.1f);
	TestTrue(TEXT("an approach re-decides at once when the band gets closer"), A.Observe(See(570.f), true, 0.05f) && A.ShouldRedecide(EBossMove::Approach, 0.05f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorComboOneMajor, "BossTest.Boss.Director.ComboIsOneMajor", DirectorTestFlags)
bool FDirectorComboOneMajor::RunTest(const FString& Parameters)
{
	// Combo E is one big attack: the opener and the combo each count once in his recent history.
	FBossDirector D = Make(CombosAF());
	D.NoteCommitted(Swing, 4);
	TestEqual(TEXT("one major: the short pause"), D.PauseAfterAttack(), 0.25f);
	TestEqual(TEXT("the swing counted once"), D.RepetitionScale(FBossDirector::ActionKey(Swing)), 0.8f, 0.001f);
	TestEqual(TEXT("the combo counted once"), D.RepetitionScale(FBossDirector::ComboKey(4)), 0.8f, 0.001f);
	TestEqual(TEXT("its follow-ups not at all"), D.RepetitionScale(FBossDirector::ActionKey(Judgment)), 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorNoProgress, "BossTest.Boss.Director.NoProgressExcluded", DirectorTestFlags)
bool FDirectorNoProgress::RunTest(const FString& Parameters)
{
	// A movement that got nowhere (pinned at the wall) sits out the next roll.
	FBossDirector D = Make();
	D.Observe(See(150.f), true, 0.1f);
	D.NoteNoProgress(EBossMove::Circle);
	TestFalse(TEXT("no circling on the next roll"), Picks(D, See(150.f), 2000).Contains(CircleKey));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorPursuitLeaks, "BossTest.Boss.Director.PursuitLeaks", DirectorTestFlags)
bool FDirectorPursuitLeaks::RunTest(const FString& Parameters)
{
	// A one-frame dip into Medium doesn't reset the chase timer, and while chasing he never picks circling.
	FBossDirector D = Make();
	D.Observe(See(900.f), true, 3.0f);
	D.Observe(See(560.f), true, 0.05f);
	D.Observe(See(900.f), true, 1.2f);
	TestTrue(TEXT("pursuit despite the dip"), D.PursuitActive());
	TestFalse(TEXT("no circling while pursuing"), Picks(D, See(900.f), 2000).Contains(CircleKey));
	return true;
}

// ---- More edge cases ----

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorPursuitEnds, "BossTest.Boss.Director.PursuitEnds", DirectorTestFlags)
bool FDirectorPursuitEnds::RunTest(const FString& Parameters)
{
	// After a long chase the counter is capped, so coming back to Medium ends the pursuit at once.
	FBossDirector D = Make();
	D.Observe(See(900.f), true, 20.f);
	TestTrue(TEXT("20 s far: pursuit"), D.PursuitActive());
	D.Observe(See(500.f), true, 0.1f);
	TestFalse(TEXT("0.1 s back in medium: over"), D.PursuitActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorFarBehind, "BossTest.Boss.Director.FarBehindTurns", DirectorTestFlags)
bool FDirectorFarBehind::RunTest(const FString& Parameters)
{
	// Right after an Advance you run past him: far, behind, the Advance cooling. He turns, never backs away from you.
	FBossDirector D = Make();
	D.NoteStepStarted(Advance);
	D.Observe(See(900.f, 160.f), true, 0.1f);
	FRandomStream Rng(2);
	TestTrue(TEXT("far behind: turn"), D.Decide(See(900.f, 160.f), Rng).Move == EBossMove::Turn);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorNeutralCap, "BossTest.Boss.Director.NeutralCapThreeSeconds", DirectorTestFlags)
bool FDirectorNeutralCap::RunTest(const FString& Parameters)
{
	// Any stretch without an attack has a cap. Past a point he won't start a circle, and a movement never runs past the cap.
	FBossDirector D = Make();
	D.Observe(See(450.f), true, 2.0f);
	FRandomStream Rng(6);
	bool bCircle = false;
	bool bWithinCap = true;
	for (int32 i = 0; i < 300; ++i)
	{
		FBossDirector Copy = D;
		const FBossDecision R = Copy.Decide(See(450.f), Rng);
		bCircle |= R.Move == EBossMove::Circle;
		bWithinCap &= R.Move == EBossMove::Attack || R.Duration <= 1.0f + 0.001f;
	}
	TestFalse(TEXT("no new circle after 2 s of neutral"), bCircle);
	TestTrue(TEXT("movements end by the 3 s cap"), bWithinCap);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorTouching, "BossTest.Boss.Director.TouchingStillAttacks", DirectorTestFlags)
bool FDirectorTouching::RunTest(const FString& Parameters)
{
	// Pressed against him, the gap between capsules can read a little below zero. That's close, not out of range;
	// otherwise every attack's 0 cm minimum would refuse it and he'd reposition forever.
	FBossDirector D = Make();
	D.Observe(See(-5.f, 20.f), true, 0.1f);
	TestTrue(TEXT("touching: close"), D.GetBand() == EBossBand::Close);
	TestTrue(TEXT("the swing fits"), D.IsValidNow(Swing, See(-5.f, 20.f), false));
	TestTrue(TEXT("and he attacks"), Picks(D, See(-5.f, 20.f), 200).Contains(Swing));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorPostureRule, "BossTest.Boss.Director.PostureIsEarnedAndRare", DirectorTestFlags)
bool FDirectorPostureRule::RunTest(const FString& Parameters)
{
	// The aura circle: only after he's been winning, at Medium or Far in front, with you holding back, not while
	// chasing or right after a hit broke his pause, rarely, and only some of the time when all that holds.
	FPostureInputs In;
	In.RecentHitsOnPlayer = 2;
	In.Band = EBossBand::Medium;
	In.Angle = EBossAngleBand::Front;
	In.Roll = 0.2f;
	const FPostureRules R;
	TestTrue(TEXT("two hits, mid range, in front, quiet: yes"), ShouldPosture(In, R));
	FPostureInputs X = In; X.RecentHitsOnPlayer = 1;
	TestFalse(TEXT("one hit: not earned"), ShouldPosture(X, R));
	X.bRecentKnockdown = true;
	TestTrue(TEXT("a knockdown earns it too"), ShouldPosture(X, R));
	X = In; X.Band = EBossBand::Close;
	TestFalse(TEXT("never close"), ShouldPosture(X, R));
	X = In; X.Angle = EBossAngleBand::RearQuarter;
	TestFalse(TEXT("never with you round his back"), ShouldPosture(X, R));
	X = In; X.SincePlayerAttack = 1.9f;
	TestFalse(TEXT("not when you attacked 1.9 s ago"), ShouldPosture(X, R));
	X = In; X.bPursuit = true;
	TestFalse(TEXT("not while chasing"), ShouldPosture(X, R));
	X = In; X.bBeatBroken = true;
	TestFalse(TEXT("not right after a hit broke his beat"), ShouldPosture(X, R));
	X = In; X.SinceLastPosture = 59.f;
	TestFalse(TEXT("at most once a minute"), ShouldPosture(X, R));
	X = In; X.Roll = 0.6f;
	TestFalse(TEXT("only half the time"), ShouldPosture(X, R));
	return true;
}

// ---- Habits ----

namespace
{
	// The real data's habit tags: delayed attacks answer dodging and hit and run, Punishment Sweep attacking, Reverse
	// Sweep circling, the gap closers keeping away and heals at range, Soul Mark keeping away.
	TArray<FBossOption> TaggedPhaseOne()
	{
		TArray<FBossOption> O = PhaseOne();
		O[Delayed].Habits = HabitBit(EBossHabit::Dodging) | HabitBit(EBossHabit::HitAndRun);
		O[Punish].Habits = HabitBit(EBossHabit::Attacking);
		O[Reverse].Habits = HabitBit(EBossHabit::Circling);
		O[Judgment].Habits = HabitBit(EBossHabit::Disengaged) | HabitBit(EBossHabit::HealingAtRange);
		O[SoulMark].Habits = HabitBit(EBossHabit::Disengaged);
		O[Advance].Habits = HabitBit(EBossHabit::Disengaged) | HabitBit(EBossHabit::HealingAtRange);
		return O;
	}

	FBossPerception SeeWith(float Edge, EBossHabit H, float Score, float Angle = 0.f)
	{
		FBossPerception P = See(Edge, Angle);
		P.Habits.Set(H, Score);
		return P;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorHabitCounter, "BossTest.Boss.Director.HabitRaisesItsCounter", DirectorTestFlags)
bool FDirectorHabitCounter::RunTest(const FString& Parameters)
{
	// Score = distance weight x habit boost x repetition. A full dodging habit makes Delayed Execution come out more
	// at Close, but it never becomes certain.
	FBossDirector D;
	D.Init(TaggedPhaseOne(), {}, FBossDirectorTuning());
	D.Observe(See(150.f), true, 0.1f);
	const float Plain = Picks(D, See(150.f), 6000).FindRef(Delayed) / 6000.f;
	const FBossPerception Dodger = SeeWith(150.f, EBossHabit::Dodging, 1.f);
	D.Observe(Dodger, true, 0.1f);
	const float Raised = Picks(D, Dodger, 6000).FindRef(Delayed) / 6000.f;
	TestTrue(FString::Printf(TEXT("no habit: about 0.5/5.25 (%.3f)"), Plain), FMath::Abs(Plain - 0.5f / 5.25f) < 0.015f);
	TestTrue(FString::Printf(TEXT("a dodger: about 0.8/5.55 (%.3f)"), Raised), FMath::Abs(Raised - 0.8f / 5.55f) < 0.015f);
	const FBossPerception Circler = SeeWith(150.f, EBossHabit::Circling, 1.f);
	const float Swept = Picks(D, Circler, 6000).FindRef(Reverse) / 6000.f;
	TestTrue(FString::Printf(TEXT("a circler: Reverse Sweep about 1.12/5.57 (%.3f)"), Swept), FMath::Abs(Swept - 1.12f / 5.57f) < 0.015f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorReadingBeat, "BossTest.Boss.Director.ReadingBeatOnARealHabit", DirectorTestFlags)
bool FDirectorReadingBeat::RunTest(const FString& Parameters)
{
	// The beat comes when a strong enough habit drove the pick, at most once per habit per cooldown; never for a heal
	// answer or a pinned action. Only Delayed Execution fits here, so every decision picks it.
	TArray<FBossOption> Only = { TaggedPhaseOne()[Delayed] };
	FBossDirectorTuning T;
	T.CircleWeights = {};
	T.RepositionWeights = {};
	FRandomStream Rng(3);
	FBossDirector D;
	D.Init(Only, {}, T);
	const FBossPerception Dodger = SeeWith(150.f, EBossHabit::Dodging, 0.8f);
	D.Observe(Dodger, true, 0.1f);
	const FBossDecision First = D.Decide(Dodger, Rng);
	TestTrue(TEXT("a dodger, Delayed Execution: he reads it first"), First.Move == EBossMove::Attack && First.Action == Delayed && First.bReadingBeat);
	TestEqual(TEXT("and dodging drove it"), First.Habit, static_cast<int32>(EBossHabit::Dodging));
	TestFalse(TEXT("right after: he counters without announcing it"), D.Decide(Dodger, Rng).bReadingBeat);
	D.Observe(Dodger, true, 19.f);
	TestFalse(TEXT("19 s later: still not"), D.Decide(Dodger, Rng).bReadingBeat);
	D.Observe(Dodger, true, 1.1f);
	TestTrue(TEXT("20 s later: again"), D.Decide(Dodger, Rng).bReadingBeat);

	FBossDirector Mild;
	Mild.Init(Only, {}, T);
	const FBossPerception Some = SeeWith(150.f, EBossHabit::Dodging, 0.5f);
	Mild.Observe(Some, true, 0.1f);
	const FBossDecision M = Mild.Decide(Some, Rng);
	TestTrue(TEXT("a dodging score of 0.5 raises the counter (x1.3)..."), FMath::IsNearlyEqual(M.HabitModifier, 1.3f, 0.001f));
	TestFalse(TEXT("...but isn't a habit worth a beat"), M.bReadingBeat);

	FBossDirector Heal;
	Heal.Init(Only, {}, T);
	FBossPerception Healing = Dodger;
	Healing.bAnswerHeal = true;
	Heal.Observe(Healing, true, 0.1f);
	TestFalse(TEXT("answering a heal: no beat"), Heal.Decide(Healing, Rng).bReadingBeat);

	FBossDirector Pinned;
	Pinned.Init(Only, {}, T);
	Pinned.PinAction(Delayed);
	Pinned.Observe(Dodger, true, 0.1f);
	TestFalse(TEXT("a pinned action: no beat"), Pinned.Decide(Dodger, Rng).bReadingBeat);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorHabitCombos, "BossTest.Boss.Director.HabitRaisesItsCombo", DirectorTestFlags)
bool FDirectorHabitCombos::RunTest(const FString& Parameters)
{
	// A combo whose purpose matches a habit gets its boost (B, swing into Delayed Execution, is for panic dodging);
	// stopping still weighs the base weights, so the habit doesn't shrink it.
	TArray<FBossComboOption> Combos = CombosAF();
	Combos[1].Habits = HabitBit(EBossHabit::Dodging);
	FBossDirector D;
	D.Init(TaggedPhaseOne(), MoveTemp(Combos), FBossDirectorTuning());
	D.Observe(SeeWith(150.f, EBossHabit::Dodging, 1.f), true, 0.1f);
	FRandomStream Rng(11);
	TMap<int32, int32> R;
	for (int32 i = 0; i < 6000; ++i)
	{
		R.FindOrAdd(D.RollCombo(Swing, Rng))++;
	}
	const float B = R.FindRef(1) / 6000.f;
	const float Stop = R.FindRef(-1) / 6000.f;
	TestTrue(FString::Printf(TEXT("B about 1.6/5.1 (%.3f)"), B), FMath::Abs(B - 1.6f / 5.1f) < 0.02f);
	TestTrue(FString::Printf(TEXT("stopping about 1.5/5.1 (%.3f)"), Stop), FMath::Abs(Stop - 1.5f / 5.1f) < 0.02f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorHabitPursuit, "BossTest.Boss.Director.HabitStartsPursuit", DirectorTestFlags)
bool FDirectorHabitPursuit::RunTest(const FString& Parameters)
{
	// A strong keeping-away habit starts the chase the moment you're far, without the usual wait.
	FBossDirector D = Make();
	D.Observe(SeeWith(900.f, EBossHabit::Disengaged, 0.5f), true, 0.1f);
	TestFalse(TEXT("keeping away at 0.5: not yet"), D.PursuitActive());
	D.Observe(SeeWith(900.f, EBossHabit::Disengaged, 0.7f), true, 0.1f);
	TestTrue(TEXT("at 0.7, far away: at once"), D.PursuitActive());
	D.Observe(SeeWith(500.f, EBossHabit::Disengaged, 0.7f), true, 0.1f);
	TestFalse(TEXT("back in medium: over"), D.PursuitActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorHealAnswer, "BossTest.Boss.Director.HealGetsAnAnswer", DirectorTestFlags)
bool FDirectorHealAnswer::RunTest(const FString& Parameters)
{
	// A heal he can see gets an attack up close, and from far away an attack or a chase. Never a circle, a step back
	// or a wait.
	auto Healing = [](float Edge)
	{
		FBossPerception P = See(Edge);
		P.bAnswerHeal = true;
		return P;
	};
	FBossDirector Close = Make();
	Close.Observe(Healing(150.f), true, 0.1f);
	const TMap<int32, int32> C = Picks(Close, Healing(150.f), 2000);
	TestFalse(TEXT("close: no circle, step back or approach"), C.Contains(CircleKey) || C.Contains(RepositionKey) || C.Contains(ApproachKey));
	FBossDirector Medium = Make();
	Medium.Observe(Healing(500.f), true, 0.1f);
	const TMap<int32, int32> M = Picks(Medium, Healing(500.f), 2000);
	TestFalse(TEXT("5 m: attacks only"), M.Contains(CircleKey) || M.Contains(ApproachKey));
	TestTrue(TEXT("including the gap closers"), M.Contains(Advance) && M.Contains(Judgment));
	FBossDirector Far = Make();
	Far.Observe(Healing(900.f), true, 0.1f);
	const TMap<int32, int32> F = Picks(Far, Healing(900.f), 2000);
	TestTrue(TEXT("9 m: the Advance, Soul Mark or a chase"), F.Contains(Advance) && F.Contains(SoulMark) && F.Contains(ApproachKey));
	TestFalse(TEXT("never a circle"), F.Contains(CircleKey));
	return true;
}

namespace
{
	// Phase one plus a step (id 9) whose combos lead into the Swing (combo 6) and Crushing Overhead (combo 7).
	constexpr int32 StepId = 9;
	FBossDirector MakeWithStep()
	{
		TArray<FBossOption> O = PhaseOne();
		FBossOption S = Opt(StepId, 0.f, 380.f, EBossAngleRule::FrontAndSides, { 5.f, 5.f, 0.f, 0.f }, 8.f);
		S.bIsStep = true;
		O.Add(S);
		TArray<FBossComboOption> C = CombosAF();
		C.Add(Combo(6, StepId, { Swing }));
		C.Add(Combo(7, StepId, { Crushing }));
		FBossDirector D;
		D.Init(MoveTemp(O), MoveTemp(C), FBossDirectorTuning());
		return D;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorStepOnlyOpens, "BossTest.Boss.Director.StepOnlyOpens", DirectorTestFlags)
bool FDirectorStepOnlyOpens::RunTest(const FString& Parameters)
{
	// Soul Step's rules: it only ever opens one of its combos, so its roll never stops; it's never picked while you're
	// attacking (or were a quarter second ago), while you're running from him, right after a hit broke his beat, with
	// nowhere clear to go, or when none of its combos can play.
	FBossDirector D = MakeWithStep();
	FBossPerception P = See(150.f);
	D.Observe(P, true, 0.1f);
	TestTrue(TEXT("fits when you're not attacking and there's room"), D.IsValidNow(StepId, P, false));
	TestTrue(TEXT("and gets picked often with its big weight"), Picks(D, P, 600).FindRef(StepId) > 100);

	FBossPerception Attacking = P;
	Attacking.bPlayerAttacking = true;
	TestFalse(TEXT("never while you're attacking"), D.IsValidNow(StepId, Attacking, false));
	TestEqual(TEXT("never picked while you're attacking"), Picks(D, Attacking, 600).FindRef(StepId), 0);
	TestTrue(TEXT("other attacks still fit"), D.IsValidNow(Swing, Attacking, false));

	FBossPerception Leaving = P;
	Leaving.AwaySpeed = 480.f;
	TestFalse(TEXT("never while you're running away from him (what follows couldn't reach you)"), D.IsValidNow(StepId, Leaving, false));
	Leaving.AwaySpeed = 150.f;
	TestTrue(TEXT("drifting back slowly still allows it"), D.IsValidNow(StepId, Leaving, false));

	FBossPerception NoRoom = P;
	NoRoom.bStepRoom = false;
	TestEqual(TEXT("never picked with nowhere clear to go"), Picks(D, NoRoom, 600).FindRef(StepId), 0);

	{
		FBossDirector Hit = D;
		Hit.NoteBeatBroken();
		FRandomStream Rng(5);
		bool bStepped = false;
		for (int32 i = 0; i < 200; ++i)
		{
			FBossDirector Copy = Hit;
			const FBossDecision R = Copy.Decide(P, Rng);
			bStepped |= R.Move == EBossMove::Attack && R.Action == StepId;
		}
		TestFalse(TEXT("never right after a hit broke his beat"), bStepped);
	}

	FRandomStream Rng(11);
	bool bStopped = false;
	for (int32 i = 0; i < 500; ++i)
	{
		bStopped |= D.RollCombo(StepId, Rng) < 0;
	}
	TestFalse(TEXT("its combo roll never stops after it"), bStopped);

	// Both follow-ups cooling down: none of its combos can play, so it doesn't fit.
	{
		TArray<FBossOption> O = PhaseOne();
		O[Swing].Cooldown = 5.f;
		O[Crushing].Cooldown = 5.f;
		FBossOption S = Opt(StepId, 0.f, 380.f, EBossAngleRule::FrontAndSides, { 5.f, 5.f, 0.f, 0.f }, 8.f);
		S.bIsStep = true;
		O.Add(S);
		TArray<FBossComboOption> C = CombosAF();
		C.Add(Combo(6, StepId, { Swing }));
		C.Add(Combo(7, StepId, { Crushing }));
		FBossDirector Busy;
		Busy.Init(MoveTemp(O), MoveTemp(C), FBossDirectorTuning());
		Busy.Observe(P, true, 0.1f);
		Busy.NoteStepStarted(Swing);
		Busy.NoteStepStarted(Crushing);
		TestFalse(TEXT("with both follow-ups cooling down it doesn't fit"), Busy.IsValidNow(StepId, P, false));
		Busy.Observe(P, true, 6.f);
		TestTrue(TEXT("once they're ready it fits again"), Busy.IsValidNow(StepId, P, false));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorActionMajors, "BossTest.Boss.Director.ActionMajors", DirectorTestFlags)
bool FDirectorActionMajors::RunTest(const FString& Parameters)
{
	// A long action (the Harvest) can count as two big attacks on its own, so his breather follows it at once; an
	// ordinary one counts as one, and a combo counts as the bigger of its own count and its opener's.
	TArray<FBossOption> O = PhaseOne();
	O[Double].Majors = 2;
	FBossDirector D;
	D.Init(O, CombosAF(), FBossDirectorTuning());
	D.NoteCommitted(Double, -1);
	TestEqual(TEXT("a two-major action: the breather right after it"), D.PauseAfterAttack(), FBossDirectorTuning().Breather);
	D.NoteCommitted(Swing, -1);
	TestEqual(TEXT("an ordinary one: the short pause"), D.PauseAfterAttack(), FBossDirectorTuning().CommitPause);
	D.NoteCommitted(Swing, -1);
	TestEqual(TEXT("two ordinary ones: the breather"), D.PauseAfterAttack(), FBossDirectorTuning().Breather);
	return true;
}

namespace
{
	// Phase one's moves with strings: the Swing can go on into Reverse Sweep, Crushing Overhead, the Advance or a step
	// (id 9, which goes on into the Swing); Reverse Sweep ends a string. Phase two's chances: 95%, 80%, 60%, 40%.
	FBossDirector MakeChained(bool bCrushingCools = false)
	{
		TArray<FBossOption> O = PhaseOne();
		O[Crushing].Cooldown = bCrushingCools ? 5.f : 0.f;
		O[Swing].Chains = { { Reverse, 1.f }, { Crushing, 1.f }, { Advance, 1.f }, { Swing, 1.f }, { StepId, 1.f } };
		FBossOption S = Opt(StepId, 0.f, 380.f, EBossAngleRule::FrontAndSides, { 0.5f, 0.5f, 0.f, 0.f });
		S.bIsStep = true;
		S.Chains = { { Swing, 1.f } };
		O.Add(S);
		FBossDirectorTuning T;
		T.ChainChances = { 0.95f, 0.8f, 0.6f, 0.4f };
		FBossDirector D;
		D.Init(MoveTemp(O), TArray<FBossComboOption>(), T);
		return D;
	}

	// How often each result comes up over many chain points (the director's state is copied for each).
	TMap<int32, int32> ChainPicks(const FBossDirector& Base, int32 From, int32 Length, const FBossPerception& P, int32 Count = 2000)
	{
		FRandomStream Rng(31);
		TMap<int32, int32> Out;
		for (int32 i = 0; i < Count; ++i)
		{
			Out.FindOrAdd(Base.PickChain(From, Length, P, Rng))++;
		}
		return Out;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorChainPicksWhatFits, "BossTest.Boss.Director.ChainPicksWhatFits", DirectorTestFlags)
bool FDirectorChainPicksWhatFits::RunTest(const FString& Parameters)
{
	// Strings: at each chain point he goes on less often the longer the string is, only into moves that fit right then
	// (in reach, off cooldown, not the same move again), a step always goes on (even if you've got out of reach), and
	// never while you're down.
	FBossDirector D = MakeChained();
	const FBossPerception Close = See(150.f);
	D.Observe(Close, false, 0.1f);
	const int32 N = 2000;
	auto GoesOn = [&](int32 Length) { const TMap<int32, int32> R = ChainPicks(D, Swing, Length, Close, N); return 1.f - R.FindRef(-1) / static_cast<float>(N); };
	TestEqual(TEXT("after move 1 he goes on 95% of the time"), GoesOn(1), 0.95f, 0.02f);
	TestEqual(TEXT("after move 2, 80%"), GoesOn(2), 0.8f, 0.03f);
	TestEqual(TEXT("after move 4, 40%"), GoesOn(4), 0.4f, 0.03f);
	TestEqual(TEXT("never past 5 moves"), GoesOn(5), 0.f, 0.001f);

	const TMap<int32, int32> AtClose = ChainPicks(D, Swing, 1, Close, N);
	TestTrue(TEXT("up close: Reverse Sweep and Crushing Overhead come up"), AtClose.FindRef(Reverse) > 0 && AtClose.FindRef(Crushing) > 0);
	TestEqual(TEXT("never the Advance, which only fits from 4 m"), AtClose.FindRef(Advance), 0);
	TestEqual(TEXT("never the same move again"), AtClose.FindRef(Swing), 0);
	TestTrue(TEXT("a step comes up when you're not attacking"), AtClose.FindRef(StepId) > 0);

	FBossPerception Attacking = Close;
	Attacking.bPlayerAttacking = true;
	TestEqual(TEXT("never a step while you're attacking"), ChainPicks(D, Swing, 1, Attacking, N).FindRef(StepId), 0);
	FBossPerception NoRoom = Close;
	NoRoom.bStepRoom = false;
	TestEqual(TEXT("never a step with nowhere to go"), ChainPicks(D, Swing, 1, NoRoom, N).FindRef(StepId), 0);

	FBossDirector Far = MakeChained();
	const FBossPerception At7m = See(700.f);
	Far.Observe(At7m, false, 0.1f);
	const TMap<int32, int32> FromFar = ChainPicks(Far, Swing, 1, At7m, N);
	TestTrue(TEXT("you backed off to 7 m: only the Advance fits, so that's what he goes on into"),
		FromFar.FindRef(Advance) > 0 && FromFar.FindRef(Reverse) == 0 && FromFar.FindRef(Crushing) == 0);

	FBossDirector Cooling = MakeChained(true);
	Cooling.Observe(Close, false, 0.1f);
	Cooling.NoteStepStarted(Crushing);
	TestEqual(TEXT("not a move that's cooling down"), ChainPicks(Cooling, Swing, 1, Close, N).FindRef(Crushing), 0);

	FBossPerception Down = Close;
	Down.bPlayerDown = true;
	TestEqual(TEXT("never while you're down"), ChainPicks(D, Swing, 1, Down, N).FindRef(-1), N);
	TestEqual(TEXT("Reverse Sweep ends a string"), ChainPicks(D, Reverse, 1, Close, N).FindRef(-1), N);
	TestEqual(TEXT("a step always goes on, even as a string's fifth move"), ChainPicks(D, StepId, 5, Close, N).FindRef(Swing), N);
	{
		// You got out of the Swing's reach during the step: he still swings (it presses in, so a real escape just makes it
		// miss) rather than ending the string on the step alone.
		const FBossPerception At9m = See(900.f);
		FBossDirector Gone = MakeChained();
		Gone.Observe(At9m, false, 0.1f);
		TestFalse(TEXT("at 9 m the Swing is out of reach by the normal rules"), Gone.IsValidNow(Swing, At9m, true));
		TestEqual(TEXT("but after a step he swings anyway"), ChainPicks(Gone, StepId, 1, At9m, N).FindRef(Swing), N);
		FBossPerception DownFar = At9m;
		DownFar.bPlayerDown = true;
		TestEqual(TEXT("only never at you while you're down"), ChainPicks(Gone, StepId, 1, DownFar, N).FindRef(-1), N);
		TestEqual(TEXT("an ordinary move out of reach still ends the string"), ChainPicks(Gone, Reverse, 1, At9m, N).FindRef(-1), N);
	}
	FBossPerception Running = Close;
	Running.AwaySpeed = 480.f;
	TestEqual(TEXT("never a step into a string while you run from him"), ChainPicks(D, Swing, 1, Running, N).FindRef(StepId), 0);

	FRandomStream A(9), B(9);
	bool bSame = true;
	for (int32 i = 0; i < 200; ++i)
	{
		bSame &= D.PickChain(Swing, 1 + i % 4, Close, A) == D.PickChain(Swing, 1 + i % 4, Close, B);
	}
	TestTrue(TEXT("the same seed gives the same strings"), bSame);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorPhaseTwoRhythm, "BossTest.Boss.Director.PhaseTwoRhythm", DirectorTestFlags)
bool FDirectorPhaseTwoRhythm::RunTest(const FString& Parameters)
{
	// Phase two's rhythm: every move of a string counts, and the breather (0.6 s) only comes once he's done four moves.
	FBossDirectorTuning T;
	T.Breather = 0.6f;
	T.MajorsBeforeBreather = 4;
	FBossDirector D;
	D.Init(PhaseOne(), TArray<FBossComboOption>(), T);
	D.NoteCommitted(Swing, -1);
	D.NoteChained(Reverse);
	D.NoteChained(Crushing);
	TestEqual(TEXT("a three-move string: the short pause"), D.PauseAfterAttack(), T.CommitPause);
	D.NoteCommitted(Swing, -1);
	TestEqual(TEXT("the fourth move: the breather"), D.PauseAfterAttack(), 0.6f);
	D.NoteCommitted(Swing, -1);
	TestEqual(TEXT("and the count starts again"), D.PauseAfterAttack(), T.CommitPause);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorPhaseOneStrings, "BossTest.Boss.Director.PhaseOneStrings", DirectorTestFlags)
bool FDirectorPhaseOneStrings::RunTest(const FString& Parameters)
{
	// Phase one's strings: half the time after the first move, 30% after the second, never a fourth move, and only into
	// moves you've already seen, so every new move first comes on its own. The picked link's own index comes back.
	TArray<FBossOption> O = PhaseOne();
	O[Swing].Chains = { { Delayed, 1.f, 0 }, { Reverse, 1.f, 1 } };
	FBossDirectorTuning T;
	T.ChainChances = { 0.5f, 0.3f };
	T.bChainOnlySeen = true;
	FBossDirector D;
	D.Init(MoveTemp(O), TArray<FBossComboOption>(), T);
	const FBossPerception Close = See(150.f);
	D.Observe(Close, false, 0.1f);
	const int32 N = 2000;
	TestEqual(TEXT("nothing seen yet: the string never goes on"), ChainPicks(D, Swing, 1, Close, N).FindRef(-1), N);
	D.NoteStepStarted(Delayed);
	const TMap<int32, int32> Seen1 = ChainPicks(D, Swing, 1, Close, N);
	TestEqual(TEXT("only Delayed Execution seen: never Reverse Sweep"), Seen1.FindRef(Reverse), 0);
	TestEqual(TEXT("and it goes on about half the time"), Seen1.FindRef(Delayed) / static_cast<float>(N), 0.5f, 0.03f);
	D.NoteStepStarted(Reverse);
	TestTrue(TEXT("both seen: both come up"), ChainPicks(D, Swing, 1, Close, N).FindRef(Reverse) > 0);
	TestEqual(TEXT("after the second move, 30%"), 1.f - ChainPicks(D, Swing, 2, Close, N).FindRef(-1) / static_cast<float>(N), 0.3f, 0.03f);
	TestEqual(TEXT("never a fourth move"), ChainPicks(D, Swing, 3, Close, N).FindRef(-1), N);
	FRandomStream Rng(5);
	bool bLinks = true;
	for (int32 i = 0; i < 400; ++i)
	{
		int32 Link = -1;
		const int32 Next = D.PickChain(Swing, 1, Close, Rng, &Link);
		bLinks &= Next < 0 || (Next == Delayed && Link == 0) || (Next == Reverse && Link == 1);
	}
	TestTrue(TEXT("the picked link's index comes back with it"), bLinks);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorSoulRules, "BossTest.Boss.Director.SoulRules", DirectorTestFlags)
bool FDirectorSoulRules::RunTest(const FString& Parameters)
{
	// His souls: he summons only when he's down to one or none, and while souls he let go are on their way nothing of
	// his can land within 0.7 s after the last one arrives, as an opener or in a string.
	TArray<FBossOption> O = PhaseOne();
	O[Swing].FirstHit = 0.6f;
	O[Crushing].FirstHit = 1.6f;
	O[Delayed].FirstHit = 1.2f;
	O[Delayed].Chains = { { Swing, 1.f }, { Crushing, 1.f } };
	O[SoulMark].bSummonsSouls = true;
	O[SoulMark].Cooldown = 0.f;
	FBossDirectorTuning T;
	T.ChainChances = { 1.f };
	FBossDirector D;
	D.Init(MoveTemp(O), TArray<FBossComboOption>(), T);

	FBossPerception Mid = See(500.f);
	D.Observe(Mid, false, 0.1f);
	Mid.SoulsReady = 2;
	TestFalse(TEXT("two souls ready: no summon"), D.IsValidNow(SoulMark, Mid, false));
	Mid.SoulsReady = 1;
	TestTrue(TEXT("one left: he can summon"), D.IsValidNow(SoulMark, Mid, false));
	{
		// With a recast delay he also waits until he's been that low for a while (the boss counts phase two's start
		// as running low, so the first summon waits too).
		TArray<FBossOption> W = PhaseOne();
		W[SoulMark].bSummonsSouls = true;
		W[SoulMark].Cooldown = 0.f;
		FBossDirectorTuning Slow;
		Slow.SummonAfterLow = 15.f;
		FBossDirector Waits;
		Waits.Init(MoveTemp(W), TArray<FBossComboOption>(), Slow);
		FBossPerception Low = See(500.f);
		Waits.Observe(Low, false, 0.1f);
		Low.SoulsReady = 1;
		Low.SoulsLowFor = 14.f;
		TestFalse(TEXT("low for 14 s of 15: no summon yet"), Waits.IsValidNow(SoulMark, Low, false));
		Low.SoulsLowFor = 15.f;
		TestTrue(TEXT("low for 15 s: he can summon"), Waits.IsValidNow(SoulMark, Low, false));
		Low.SoulsReady = 2;
		TestFalse(TEXT("however long it's been, two ready means no summon"), Waits.IsValidNow(SoulMark, Low, false));
	}

	FBossPerception Close = See(150.f);
	D.Observe(Close, false, 0.1f);
	TestTrue(TEXT("no souls on the way: Executioner's Swing fits"), D.IsValidNow(Swing, Close, false));
	Close.SoulsBusyFor = 0.5f;
	TestFalse(TEXT("a soul lands in 0.5 s: a swing landing 0.6 s from now is too close after it"), D.IsValidNow(Swing, Close, false));
	TestTrue(TEXT("one landing 1.6 s from now is fine"), D.IsValidNow(Crushing, Close, false));
	TestFalse(TEXT("the same holds for a string's next move"), D.IsValidNow(Swing, Close, true));
	const TMap<int32, int32> Next = ChainPicks(D, Delayed, 1, Close, 500);
	TestTrue(TEXT("so a string goes on into the later one only"), Next.FindRef(Swing) == 0 && Next.FindRef(Crushing) == 500);
	FRandomStream Rng(3);
	bool bNoSwing = true;
	for (int32 i = 0; i < 300; ++i)
	{
		FBossDirector Copy = D;
		const FBossDecision Pick = Copy.Decide(Close, Rng);
		bNoSwing &= !(Pick.Move == EBossMove::Attack && Pick.Action == Swing);
	}
	TestTrue(TEXT("and he never opens with it either"), bNoSwing);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDirectorSoulVolley, "BossTest.Boss.Director.SoulVolley", DirectorTestFlags)
bool FDirectorSoulVolley::RunTest(const FString& Parameters)
{
	// Letting souls go: rarely up close, mostly at range, never at a string's end with you still close, never while
	// you're down, never on cooldown, never so soon after his own hit that the two land within 0.7 s; two instead of
	// one at the pair chance, if he has two.
	FSoulVolleyInputs In;
	In.Ready = 4;
	In.Arrival = 0.8f;
	In.PairRoll = 0.9f;
	auto Chance = [](FSoulVolleyInputs X, EBossBand Band)
	{
		X.Band = Band;
		int32 Yes = 0;
		for (int32 i = 0; i < 100; ++i)
		{
			X.Roll = (i + 0.5f) / 100.f;
			Yes += PlanSoulVolley(X) > 0 ? 1 : 0;
		}
		return Yes / 100.f;
	};
	TestEqual(TEXT("up close: 10%"), Chance(In, EBossBand::Close), 0.1f, 0.011f);
	TestEqual(TEXT("mid range: 40%"), Chance(In, EBossBand::Medium), 0.4f, 0.011f);
	TestEqual(TEXT("far: 75%"), Chance(In, EBossBand::Far), 0.75f, 0.011f);
	FSoulVolleyInputs Keeping = In;
	Keeping.HabitScale = 1.2f;
	TestEqual(TEXT("keeping away raises it (mid range: 48%)"), Chance(Keeping, EBossBand::Medium), 0.48f, 0.011f);
	FSoulVolleyInputs End = In;
	End.bStringEnd = true;
	TestEqual(TEXT("a string ends with you close: never"), Chance(End, EBossBand::Close), 0.f, 0.001f);
	TestEqual(TEXT("a string ends with you backed off: as usual"), Chance(End, EBossBand::Medium), 0.4f, 0.011f);
	FSoulVolleyInputs X = In;
	X.Band = EBossBand::Far;
	X.Roll = 0.f;
	TestEqual(TEXT("a sure roll: one"), PlanSoulVolley(X), 1);
	X.PairRoll = 0.2f;
	TestEqual(TEXT("under the pair chance: two"), PlanSoulVolley(X), 2);
	X.Ready = 1;
	TestEqual(TEXT("only one ready: one"), PlanSoulVolley(X), 1);
	X.Ready = 0;
	TestEqual(TEXT("none ready: none"), PlanSoulVolley(X), 0);
	X.Ready = 4;
	X.bPlayerDown = true;
	TestEqual(TEXT("you're down: none"), PlanSoulVolley(X), 0);
	X.bPlayerDown = false;
	X.CooldownLeft = 1.f;
	TestEqual(TEXT("on cooldown: none"), PlanSoulVolley(X), 0);
	X.CooldownLeft = 0.f;
	X.SinceOwnHit = 0.f;
	X.Arrival = 0.5f;
	TestEqual(TEXT("his hit just ended and a soul would land 0.5 s later: none"), PlanSoulVolley(X), 0);
	X.Arrival = 0.8f;
	TestTrue(TEXT("landing 0.8 s after it: fine"), PlanSoulVolley(X) > 0);
	return true;
}

#endif
