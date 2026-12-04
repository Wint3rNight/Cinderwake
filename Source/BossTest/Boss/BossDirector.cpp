#include "Boss/BossDirector.h"

#include "Misc/ScopeExit.h"

FBossPerception FBossDirector::Touching(FBossPerception P)
{
	// Pressed right against him the gap can read slightly below zero; treat that as zero.
	P.EdgeCm = FMath::Max(0.f, P.EdgeCm);
	return P;
}

void FBossDirector::Init(TArray<FBossOption> InOptions, TArray<FBossComboOption> InCombos, const FBossDirectorTuning& InTuning)
{
	Options = MoveTemp(InOptions);
	Combos = MoveTemp(InCombos);
	Tuning = InTuning;
	Reset();
}

void FBossDirector::Reset()
{
	Cooldowns.Reset();
	Seen.Reset();
	History.Reset();
	LastCombo = -1;
	Majors = 0;
	NeutralTime = 0.f;
	FarTime = 0.f;
	bFleeing = false;
	Band = EBossBand::Close;
	AngleBand = EBossAngleBand::Front;
	bBandKnown = false;
	bLastChangeCloser = false;
	bJustHit = false;
	ExcludeOnce = EBossMove::Wait;
	Habits = FHabitSnapshot();
	for (float& Left : ReadingLeft)
	{
		Left = 0.f;
	}
}

const FBossOption* FBossDirector::Find(int32 Action) const
{
	return Options.FindByPredicate([Action](const FBossOption& O) { return O.Id == Action; });
}

EBossBand FBossDirector::RawBand(float Edge) const
{
	return Edge <= Tuning.CloseMax ? EBossBand::Close : Edge <= Tuning.MediumMax ? EBossBand::Medium : Edge <= Tuning.FarMax ? EBossBand::Far : EBossBand::Extreme;
}

EBossAngleBand FBossDirector::RawAngleBand(float Angle) const
{
	return Angle <= Tuning.FrontAngle ? EBossAngleBand::Front : Angle <= Tuning.SideAngle ? EBossAngleBand::Side
		: Angle <= Tuning.RearAngle ? EBossAngleBand::RearQuarter : EBossAngleBand::Behind;
}

bool FBossDirector::Observe(const FBossPerception& InP, bool bNeutral, float Dt)
{
	const FBossPerception P = Touching(InP);
	// Bands only change once you're a bit past the edge, so standing right on an edge can't make him flicker
	// between decisions.
	const EBossBand OldBand = Band;
	if (!bBandKnown)
	{
		Band = RawBand(P.EdgeCm);
		AngleBand = RawAngleBand(P.AngleDeg);
		bBandKnown = true;
	}
	else
	{
		const float Edges[] = { Tuning.CloseMax, Tuning.MediumMax, Tuning.FarMax };
		const int32 Current = static_cast<int32>(Band);
		const float Low = Current > 0 ? Edges[Current - 1] - Tuning.BandHysteresis : -1.f;
		const float High = Current < 3 ? Edges[Current] + Tuning.BandHysteresis : TNumericLimits<float>::Max();
		if (P.EdgeCm < Low || P.EdgeCm > High)
		{
			Band = RawBand(P.EdgeCm);
		}
		const float AngleEdges[] = { Tuning.FrontAngle, Tuning.SideAngle, Tuning.RearAngle };
		const int32 A = static_cast<int32>(AngleBand);
		const float ALow = A > 0 ? AngleEdges[A - 1] - Tuning.AngleHysteresis : -1.f;
		const float AHigh = A < 3 ? AngleEdges[A] + Tuning.AngleHysteresis : 1000.f;
		if (P.AngleDeg < ALow || P.AngleDeg > AHigh)
		{
			AngleBand = RawAngleBand(P.AngleDeg);
		}
	}

	for (TPair<int32, float>& C : Cooldowns)
	{
		C.Value = FMath::Max(0.f, C.Value - Dt);
	}
	for (float& Left : ReadingLeft)
	{
		Left = FMath::Max(0.f, Left - Dt);
	}
	Habits = P.Habits;
	if (bNeutral)
	{
		NeutralTime += Dt;
		if (NeutralTime >= Tuning.NeutralClearsMajors)
		{
			Majors = 0; // a long enough pause counts as a breather
		}
	}
	// The chase timer fills while you're far, twice as fast while you're running away from him. At medium range it holds
	// while you're still running away, so a chase that has caught up with you carries on; otherwise it drains, leaky so a
	// one-frame dip into Medium can't reset it.
	const bool bFar = Band == EBossBand::Far || Band == EBossBand::Extreme;
	const bool bRunningAway = P.AwaySpeed >= Tuning.FleeingSpeed;
	bFleeing = Band == EBossBand::Medium && bRunningAway;
	FarTime = bFar ? FMath::Min(FarTime + (bRunningAway ? 2.f : 1.f) * Dt, Tuning.PursuitAfter)
		: bFleeing ? FarTime
		: FMath::Max(0.f, FarTime - 2.f * Dt); // capped, so coming back ends a long chase at once
	if (OldBand != Band)
	{
		bLastChangeCloser = static_cast<int32>(Band) < static_cast<int32>(OldBand);
	}
	return bBandKnown && OldBand != Band;
}

float FBossDirector::GetCooldownLeft(int32 Action) const
{
	return Cooldowns.FindRef(Action);
}

bool FBossDirector::PursuitActive() const
{
	// The timer starts a chase; a keeping-away habit starts it the moment you're far, or running away at medium range.
	const bool bFar = Band == EBossBand::Far || Band == EBossBand::Extreme;
	return FarTime >= Tuning.PursuitAfter || ((bFar || bFleeing) && Habits.Get(EBossHabit::Disengaged) >= Tuning.PursuitHabit);
}

bool FBossDirector::AngleFits(const FBossOption& O) const
{
	switch (O.Angle)
	{
	case EBossAngleRule::FrontOnly: return AngleBand == EBossAngleBand::Front;
	case EBossAngleRule::FrontAndSides: return AngleBand == EBossAngleBand::Front || AngleBand == EBossAngleBand::Side;
	case EBossAngleRule::FrontSidesAndRear: return AngleBand != EBossAngleBand::Behind;
	default: return true;
	}
}

float FBossDirector::AngleScale(const FBossOption& O) const
{
	if (!AngleFits(O))
	{
		return 0.f;
	}
	return O.Angle == EBossAngleRule::FrontSidesAndRear && AngleBand == EBossAngleBand::RearQuarter ? O.RearWeight : 1.f;
}

bool FBossDirector::IsValidNow(int32 Action, const FBossPerception& InP, bool bAsFollowUp) const
{
	const FBossPerception P = Touching(InP);
	const FBossOption* O = Find(Action);
	if (!O || P.EdgeCm < O->MinRange || P.EdgeCm > O->MaxRange || !SoulsFit(*O, P))
	{
		return false;
	}
	if (bAsFollowUp)
	{
		// He can't turn while recovering, so a follow-up only needs you roughly in front. Never while you're knocked down.
		return !P.bPlayerDown && P.AngleDeg <= 90.f;
	}
	if (!AngleFits(*O) || !StepFits(*O, P))
	{
		return false;
	}
	return GetCooldownLeft(Action) <= 0.f && (!O->bNeedsPunishTrigger || P.bPunishTrigger);
}

bool FBossDirector::SoulsFit(const FBossOption& O, const FBossPerception& P) const
{
	// He summons only when he's nearly out, and has been for a while, so he never refills right after his last throw.
	// While souls he let go are on their way, nothing of his can land within the hit gap after the last one arrives, so
	// one dodge never has to cover a soul and a swing.
	if (O.bSummonsSouls && (P.SoulsReady >= Tuning.SummonBelow || P.SoulsLowFor < Tuning.SummonAfterLow))
	{
		return false;
	}
	return P.SoulsBusyFor <= 0.f || O.FirstHit >= P.SoulsBusyFor + Tuning.SoulHitGap;
}

bool FBossDirector::StepFits(const FBossOption& O, const FBossPerception& P) const
{
	// A step only ever opens one of its combos, so it needs a combo that can play with its follow-up in reach. Never while
	// you're attacking (it would look like he reads your buttons), never right after a hit broke his beat (that gets an
	// answer), never while you're running from him (what follows couldn't reach you), and only with room to go.
	if (!O.bIsStep)
	{
		return true;
	}
	if (P.bPlayerAttacking || bJustHit || !P.bStepRoom || P.AwaySpeed > Tuning.StepAwaySpeed)
	{
		return false;
	}
	for (const FBossComboOption& C : Combos)
	{
		if (C.Opener == O.Id && ComboValid(C) && C.FollowUps.Num() > 0 && IsValidNow(C.FollowUps[0], P, true))
		{
			return true;
		}
	}
	for (const FBossChainOption& L : O.Chains)
	{
		if (GetCooldownLeft(L.Action) <= 0.f && IsValidNow(L.Action, P, true))
		{
			return true; // or a move its string can go on into
		}
	}
	return false;
}

int32 FBossDirector::PickChain(int32 From, int32 Length, const FBossPerception& InP, FRandomStream& Rng, int32* OutLink) const
{
	const FBossPerception P = Touching(InP);
	const FBossOption* O = Find(From);
	const float Roll = Rng.FRand(); // rolled every time, so what fits never shifts his later rolls
	if (!O || O->Chains.Num() == 0 || P.bPlayerDown)
	{
		return -1;
	}
	const float Go = O->bIsStep ? 1.f : Tuning.ChainChances.IsValidIndex(Length - 1) ? Tuning.ChainChances[Length - 1] : 0.f;
	if (Roll >= Go)
	{
		return -1;
	}
	TArray<TPair<int32, float>, TInlineAllocator<8>> Choices;
	float Total = 0.f;
	auto Gather = [&](bool bAnyRange)
	{
		for (int32 i = 0; i < O->Chains.Num(); ++i)
		{
			const FBossChainOption& L = O->Chains[i];
			const FBossOption* Next = Find(L.Action);
			if (!Next || L.Action == From || GetCooldownLeft(L.Action) > 0.f)
			{
				continue;
			}
			// Out of reach counts as in reach at its edge: every other rule still holds.
			FBossPerception Check = P;
			if (bAnyRange)
			{
				Check.EdgeCm = FMath::Clamp(P.EdgeCm, Next->MinRange, Next->MaxRange);
			}
			if (!IsValidNow(L.Action, Check, true))
			{
				continue;
			}
			// In phase one a string only goes on into moves you've met, so every new move first comes on its own.
			if (Tuning.bChainOnlySeen && !Seen.Contains(L.Action))
			{
				continue;
			}
			// A step in a string keeps the step's own rules: room to go, never in answer to your attack or as you run.
			if (Next->bIsStep && (!P.bStepRoom || P.bPlayerAttacking || P.AwaySpeed > Tuning.StepAwaySpeed))
			{
				continue;
			}
			// His distance weight steers it (a gap closer when you're far), but anything that fits can come up.
			const float W = FMath::Max(0.f, L.Weight) * (0.25f + Next->Weights.Get(Band)) * RepetitionScale(ActionKey(L.Action))
				* HabitScale(Next->Habits, P.Habits, Tuning.HabitCaps);
			if (W > 0.f)
			{
				Choices.Add({ i, W });
				Total += W;
			}
		}
	};
	Gather(false);
	if (Total <= 0.f && O->bIsStep)
	{
		// A step never ends a string: with you out of every follow-up's reach he goes on anyway. They press in, so a
		// real escape just makes it miss, which reads as you getting away rather than him dodging for nothing.
		Gather(true);
	}
	if (Total <= 0.f)
	{
		return -1;
	}
	float Pick = Rng.FRand() * Total;
	int32 Chosen = Choices.Last().Key;
	for (const TPair<int32, float>& C : Choices)
	{
		Pick -= C.Value;
		if (Pick <= 0.f)
		{
			Chosen = C.Key;
			break;
		}
	}
	if (OutLink)
	{
		*OutLink = O->Chains[Chosen].Link >= 0 ? O->Chains[Chosen].Link : Chosen;
	}
	return O->Chains[Chosen].Action;
}

void FBossDirector::NoteChained(int32 Action)
{
	History.Add(ActionKey(Action));
	while (History.Num() > Tuning.RepetitionWindow)
	{
		History.RemoveAt(0);
	}
	const FBossOption* O = Find(Action);
	Majors += O ? FMath::Max(1, O->Majors) : 1;
	NeutralTime = 0.f;
}

float FBossDirector::RepetitionScale(int32 Key) const
{
	int32 Uses = 0;
	for (const int32 H : History)
	{
		Uses += H == Key ? 1 : 0;
	}
	return FMath::Max(0.4f, 1.f - 0.2f * Uses);
}

bool FBossDirector::ComboValid(const FBossComboOption& C) const
{
	if (C.Id == LastCombo)
	{
		return false; // never the same combo twice in a row
	}
	if ((C.bNeedsFreshBeat && Majors > 0) || GetCooldownLeft(ComboKey(C.Id)) > 0.f)
	{
		return false;
	}
	if (C.bNeedsSeen)
	{
		// A long combo only uses moves you've already seen, so it tests whether you know him, not surprise.
		if (!Seen.Contains(C.Opener))
		{
			return false;
		}
		for (const int32 F : C.FollowUps)
		{
			if (!Seen.Contains(F))
			{
				return false;
			}
		}
	}
	for (const int32 F : C.FollowUps)
	{
		if (GetCooldownLeft(F) > 0.f || !Find(F))
		{
			return false;
		}
	}
	return true;
}

float FBossDirector::ComboWeight(int32 Combo) const
{
	const FBossComboOption* C = Combos.FindByPredicate([Combo](const FBossComboOption& X) { return X.Id == Combo; });
	return C ? C->Weight * FMath::Min(RepetitionScale(ComboKey(C->Id)), RepetitionScale(ActionKey(C->Opener))) : 0.f;
}

int32 FBossDirector::RollCombo(int32 Opener, FRandomStream& Rng) const
{
	if (Pinned >= 0)
	{
		return -1;
	}
	TArray<TPair<int32, float>, TInlineAllocator<8>> Choices;
	Choices.Add({ -1, 0.f });
	float Base = 0.f;
	float Total = 0.f;
	for (const FBossComboOption& C : Combos)
	{
		if (C.Opener == Opener && ComboValid(C))
		{
			const float W = ComboWeight(C.Id) * HabitScale(C.Habits, Habits, Tuning.HabitCaps);
			Choices.Add({ C.Id, W });
			Base += FMath::Max(0.f, C.Weight);
			Total += W;
		}
	}
	if (Choices.Num() == 1)
	{
		return -1; // nothing valid to chain
	}
	const FBossOption* First = Find(Opener);
	Choices[0].Value = First && First->bIsStep ? 0.f : Tuning.StopShare * Base; // a step never stops alone
	Total += Choices[0].Value;
	float Roll = Rng.FRand() * Total;
	for (const TPair<int32, float>& Choice : Choices)
	{
		Roll -= Choice.Value;
		if (Roll <= 0.f)
		{
			return Choice.Key;
		}
	}
	return Choices.Last().Key;
}

FBossDecision FBossDirector::Decide(const FBossPerception& InP, FRandomStream& Rng)
{
	const FBossPerception P = Touching(InP);
	FBossDecision D;
	ON_SCOPE_EXIT
	{
		bJustHit = false;
		ExcludeOnce = EBossMove::Wait;
	};
	if (P.bPlayerDown)
	{
		D.Move = EBossMove::Wait;
		D.Duration = 0.5f;
		D.Why = TEXT("player down: waiting");
		return D; // he doesn't commit to an attack while you're knocked down
	}

	// Score every valid attack, then the movement rows of the table.
	struct FScored { EBossMove Move; int32 Action; float Weight; float Habit = 1.f; int32 Driver = -1; };
	TArray<FScored, TInlineAllocator<16>> Scored;
	bool bAngleOnly = false;
	for (const FBossOption& O : Options)
	{
		if (Pinned >= 0 && O.Id != Pinned)
		{
			continue;
		}
		const bool bInRange = P.EdgeCm >= O.MinRange && P.EdgeCm <= O.MaxRange;
		const bool bAvailable = GetCooldownLeft(O.Id) <= 0.f && (!O.bNeedsPunishTrigger || P.bPunishTrigger) && StepFits(O, P) && SoulsFit(O, P);
		if (!bInRange || !bAvailable)
		{
			continue;
		}
		if (!AngleFits(O))
		{
			bAngleOnly = true;
			continue;
		}
		// Score = distance weight x habit boost x repetition penalty x angle.
		int32 Driver = -1;
		const float Habit = Pinned >= 0 ? 1.f : HabitScale(O.Habits, P.Habits, Tuning.HabitCaps, &Driver);
		const float W = (Pinned >= 0 ? 1.f : O.Weights.Get(Band)) * AngleScale(O) * RepetitionScale(ActionKey(O.Id)) * Habit;
		if (W > 0.f)
		{
			Scored.Add({ EBossMove::Attack, O.Id, W, Habit, Driver });
		}
	}
	if (Pinned < 0 && AngleBand != EBossAngleBand::Behind)
	{
		// If he's gone too long without attacking, a movement can't beat an attack that fits.
		// A heal he can see always gets an answer: an attack if one fits, or a chase if you're far.
		const bool bAttackScored = Scored.ContainsByPredicate([](const FScored& S) { return S.Move == EBossMove::Attack; });
		const bool bMustAttack = bAttackScored && (NeutralTime >= Tuning.MustAttackAfter || P.bAnswerHeal);
		const bool bHealChase = P.bAnswerHeal && P.EdgeCm > Tuning.HealChaseFrom;
		const float Approach = (bMustAttack && !bHealChase) || ExcludeOnce == EBossMove::Approach ? 0.f : Tuning.ApproachWeights.Get(Band);
		// No circling right after a hit broke his pause, while he's chasing, after a circle got nowhere, or after too long
		// without attacking.
		const bool bNoCircle = bMustAttack || P.bAnswerHeal || bJustHit || PursuitActive() || ExcludeOnce == EBossMove::Circle || NeutralTime >= 1.8f;
		const float Circle = bNoCircle ? 0.f : Tuning.CircleWeights.Get(Band);
		// Backing off on purpose (close only); never right after a hit, which must get an answer.
		const bool bNoReposition = bMustAttack || P.bAnswerHeal || bJustHit || ExcludeOnce == EBossMove::Reposition;
		const float Reposition = bNoReposition ? 0.f : Tuning.RepositionWeights.Get(Band);
		if (Approach > 0.f)
		{
			Scored.Add({ EBossMove::Approach, -1, Approach });
		}
		if (Circle > 0.f)
		{
			Scored.Add({ EBossMove::Circle, -1, Circle });
		}
		if (Reposition > 0.f)
		{
			Scored.Add({ EBossMove::Reposition, -1, Reposition });
		}
	}

	float Total = 0.f;
	for (const FScored& S : Scored)
	{
		Total += S.Weight;
		D.Why += S.Move == EBossMove::Attack ? FString::Printf(TEXT("%d:%.2f "), S.Action, S.Weight)
			: FString::Printf(TEXT("%s:%.2f "), S.Move == EBossMove::Approach ? TEXT("approach") : S.Move == EBossMove::Circle ? TEXT("circle") : TEXT("reposition"), S.Weight);
	}

	if (Total <= 0.f)
	{
		// Fallbacks: if an attack fits once he turns, he turns. Close and right behind him, he moves instead, so the backstab
		// spot moves. Far away with nothing fitting, he closes in. Otherwise he repositions.
		if (AngleBand == EBossAngleBand::Behind && Band != EBossBand::Close)
		{
			D.Move = EBossMove::Turn;
			D.Duration = 3.f;
			D.Why = TEXT("behind him, not close: turn");
		}
		else if (bAngleOnly && AngleBand != EBossAngleBand::Behind)
		{
			D.Move = EBossMove::Turn;
			D.Duration = 3.f;
			D.Why = TEXT("fits once he faces you: turn");
		}
		else if (Pinned >= 0 || (Band != EBossBand::Close && AngleBand != EBossAngleBand::Behind))
		{
			D.Move = EBossMove::Approach;
			D.Duration = Tuning.ApproachMax;
			D.Why = TEXT("nothing fits: approach");
		}
		else
		{
			D.Move = EBossMove::Reposition;
			D.Duration = Rng.FRandRange(Tuning.RepositionMin, Tuning.RepositionMax);
			D.Why = AngleBand == EBossAngleBand::Behind ? TEXT("behind and close: reposition") : TEXT("nothing fits: reposition");
		}
		return D;
	}

	float Roll = Rng.FRand() * Total;
	const FScored* Pick = &Scored.Last();
	for (const FScored& S : Scored)
	{
		Roll -= S.Weight;
		if (Roll <= 0.f)
		{
			Pick = &S;
			break;
		}
	}
	D.Move = Pick->Move;
	D.Action = Pick->Action;
	D.HabitModifier = Pick->Habit;
	D.Habit = Pick->Driver;
	// The reading beat: when a habit drove the pick he shows he noticed, at most once per habit per cooldown.
	// Never while answering a heal (that can't wait) or for a pinned test action.
	if (D.Move == EBossMove::Attack && D.Habit >= 0 && Pinned < 0 && !P.bAnswerHeal
		&& P.Habits.Scores[D.Habit] >= Tuning.ReadingScore && ReadingLeft[D.Habit] <= 0.f)
	{
		D.bReadingBeat = true;
		ReadingLeft[D.Habit] = Tuning.ReadingCooldown;
	}
	if (D.Move == EBossMove::Approach)
	{
		D.Duration = Tuning.ApproachMax;
	}
	else if (D.Move == EBossMove::Circle)
	{
		D.Duration = Rng.FRandRange(Tuning.CircleMin, Tuning.CircleMax);
		D.CircleSign = Rng.FRand() < 0.5f ? -1 : 1;
	}
	else if (D.Move == EBossMove::Reposition)
	{
		D.Duration = Rng.FRandRange(Tuning.RepositionMin, Tuning.RepositionMax);
	}
	if (D.Move != EBossMove::Attack)
	{
		D.Duration = FMath::Min(D.Duration, FMath::Max(0.4f, 3.f - NeutralTime)); // never past the limit on time without attacking
	}
	D.Why = FString::Printf(TEXT("picked from %s%s%s"), *D.Why.TrimEnd(),
		D.Habit >= 0 ? *FString::Printf(TEXT(" (x%.2f for %s %.2f)"), D.HabitModifier, HabitName(D.Habit), P.Habits.Scores[D.Habit]) : TEXT(""),
		P.bAnswerHeal ? TEXT(" [answering a heal]") : TEXT(""));
	return D;
}

void FBossDirector::NoteCommitted(int32 Opener, int32 Combo)
{
	auto Push = [this](int32 Key)
	{
		History.Add(Key);
		while (History.Num() > Tuning.RepetitionWindow)
		{
			History.RemoveAt(0);
		}
	};
	Push(ActionKey(Opener));
	if (Combo >= 0)
	{
		Push(ComboKey(Combo));
	}
	LastCombo = Combo >= 0 ? Combo : LastCombo;
	const FBossComboOption* C = Combo >= 0 ? Combos.FindByPredicate([Combo](const FBossComboOption& X) { return X.Id == Combo; }) : nullptr;
	const FBossOption* O = Find(Opener);
	const int32 Own = O ? FMath::Max(1, O->Majors) : 1; // a long action (the Harvest) counts as more than one
	Majors += C ? FMath::Max(Own, C->Majors) : Own;
	if (C && C->Cooldown > 0.f)
	{
		Cooldowns.Add(ComboKey(Combo), C->Cooldown);
	}
	NeutralTime = 0.f;
}

void FBossDirector::NoteStepStarted(int32 Action)
{
	Seen.Add(Action);
	if (const FBossOption* O = Find(Action))
	{
		if (O->Cooldown > 0.f)
		{
			Cooldowns.Add(Action, O->Cooldown);
		}
	}
}

float FBossDirector::PauseAfterAttack()
{
	if (Majors >= Tuning.MajorsBeforeBreather)
	{
		Majors = 0;
		return Tuning.Breather;
	}
	return Tuning.CommitPause;
}

void FBossDirector::NoteBeatBroken()
{
	bJustHit = true;
}

float FBossDirector::PauseEndAfterHit(float PauseStart, float PauseLength, float Now) const
{
	return FMath::Min(PauseStart + PauseLength, FMath::Max(Now, PauseStart + Tuning.CommitPause));
}

bool FBossDirector::ShouldRedecide(EBossMove Move, float TimeInMove) const
{
	// Reaching a closer band ends an approach at once; anything else waits, so a wiggle on an edge can't flip him.
	return (Move == EBossMove::Approach && bLastChangeCloser) || TimeInMove >= Tuning.RedecideAfter;
}

bool ShouldPosture(const FPostureInputs& In, const FPostureRules& Rules)
{
	const bool bEarned = In.RecentHitsOnPlayer >= Rules.HitsNeeded || In.bRecentKnockdown; // he's been winning
	const bool bSpace = (In.Band == EBossBand::Medium || In.Band == EBossBand::Far)
		&& (In.Angle == EBossAngleBand::Front || In.Angle == EBossAngleBand::Side);
	const bool bQuiet = In.SincePlayerAttack >= Rules.QuietFor && !In.bPursuit && !In.bBeatBroken;
	return bEarned && bSpace && bQuiet && In.SinceLastPosture >= Rules.Cooldown && In.Roll < Rules.Chance;
}

int32 PlanSoulVolley(const FSoulVolleyInputs& In)
{
	if (In.Ready <= 0 || In.bPlayerDown || In.CooldownLeft > 0.f || (In.bStringEnd && In.Band == EBossBand::Close))
	{
		return 0;
	}
	if (In.SinceOwnHit + In.Arrival < In.HitGap)
	{
		return 0; // it would land too soon after his own hit for a second dodge
	}
	if (In.Roll >= FMath::Clamp(In.Chances.Get(In.Band) * In.HabitScale, 0.f, 1.f))
	{
		return 0;
	}
	return In.Ready >= 2 && In.PairRoll < In.PairChance ? 2 : 1;
}
