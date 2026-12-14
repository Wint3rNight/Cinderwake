#include "Player/PlayerActions.h"

namespace
{
	// Timers add up frame by frame and small float errors build up, so allow a tiny bit of slack.
	constexpr float TimeSlack = 1e-4f;
	bool Reached(float Time, float Mark) { return Time >= Mark - TimeSlack; }
}

void FPlayerActions::Press(EPlayerInput Input)
{
	// Sorted the moment it's pressed, so even a long frame right after the click can't lose it.
	const bool bAttackInput = Input == EPlayerInput::Light || Input == EPlayerInput::Heavy;
	if (bAttackInput && TryChord(Input))
	{
		return;
	}
	if (State == EPlayerState::Attacking)
	{
		if (bAttackInput)
		{
			Held = Input; // until the chain point, however early
			HeldAge = 0.f;
			if (Input == EPlayerInput::Heavy)
			{
				bChargeable = false; // any new press is a re-press: it queues a heavy, it never charges this one
			}
		}
		else if (Input == EPlayerInput::Dodge)
		{
			// Only after his own hit, and close enough to free that it won't fire long after he chose it.
			if (bLastPastActive && LastTimeToFree <= Tuning.DodgeHoldBeforeFree + TimeSlack)
			{
				Held = EPlayerInput::Dodge;
				HeldAge = 0.f;
			}
			else
			{
				Held = EPlayerInput::None; // dropped, and it takes back a held attack: a panic dodge never adds a slash
				bRefused = true;
			}
		}
		else
		{
			Held = EPlayerInput::None;
			Buffer.Press(Input); // a heal still only starts from free, within the buffer
		}
		return;
	}
	if (Input == EPlayerInput::Dodge && State == EPlayerState::Dodging)
	{
		// Held for the re-dodge point from DodgeHoldFrom (latest press wins); earlier it's dropped silently, since the
		// stamina flash means "can't afford", which would be the wrong lesson with a full bar.
		if (StateTime >= Tuning.DodgeHoldFrom - TimeSlack)
		{
			Held = EPlayerInput::Dodge;
			HeldAge = 0.f;
			bChainQueued = false;
			Buffer.Clear();
		}
		return;
	}
	if (Input == EPlayerInput::Dodge && State == EPlayerState::Knockdown)
	{
		bDodgeHeld = StateTime >= Tuning.KnockdownDodgeHoldFrom - TimeSlack; // held for the get-up, or dropped
		return;
	}
	if (Input == EPlayerInput::Dodge && State == EPlayerState::Healing && !bHealLanded)
	{
		// The committed heal: no dodging out before the health lands. Late presses wait for it; early ones are refused.
		if (StateTime >= Tuning.HealDodgeHoldFrom - TimeSlack)
		{
			bHealDodgeHeld = true;
		}
		else
		{
			bRefused = true;
		}
		return;
	}
	if (State == EPlayerState::Dodging)
	{
		if (bAttackInput)
		{
			if (Input == EPlayerInput::Light && Held == EPlayerInput::Light)
			{
				bChainQueued = true; // the double-click: the finisher after the dodge light
				return;
			}
			Held = Input; // until the lock: the dodge light or the slam
			HeldAge = 0.f;
			bChainQueued = false;
			Buffer.Clear(); // the latest press wins over a dodge waiting in the buffer
			return;
		}
		Held = EPlayerInput::None;
		bChainQueued = false;
	}
	Buffer.Press(Input);
}

// Light and heavy pressed together (within ChordWindow, in either order) are one press: the charged heavy. True if
// this press completed a chord, which then took the place of the first press.
bool FPlayerActions::TryChord(EPlayerInput Input)
{
	const bool bLight = Input == EPlayerInput::Light;
	++AttackPresses;
	const float SinceOther = bLight ? SinceHeavyPress : SinceLightPress;
	(bLight ? SinceLightPress : SinceHeavyPress) = 0.f;
	if (SinceOther > Tuning.ChordWindow + TimeSlack)
	{
		return false;
	}
	SinceLightPress = SinceHeavyPress = 100.f; // used up: a third press starts afresh
	// A press still waiting (held for a chain point or the dodge's lock, or in the buffer) is newer than the running
	// attack, so if there is one, it's the chord's first press: it becomes the heavy, and that heavy charges.
	if (Held == EPlayerInput::Light || Held == EPlayerInput::Heavy)
	{
		Held = EPlayerInput::Heavy;
		HeldAge = 0.f;
		bChainQueued = false;
		ChordPress = AttackPresses;
		return true;
	}
	if (Buffer.Peek() == EPlayerInput::Light || Buffer.Peek() == EPlayerInput::Heavy)
	{
		Buffer.Press(EPlayerInput::Heavy);
		ChordPress = AttackPresses;
		return true;
	}
	if (State == EPlayerState::Attacking && StateTime <= Tuning.ChordWindow + TimeSlack)
	{
		// Otherwise the first press already started its attack.
		if (Line == EAttackLine::Heavy)
		{
			bChargeable = true; // heavy 1: it charges at its decision point
			return true;
		}
		if (Line == EAttackLine::Light && LightIndex == 0)
		{
			bChordUpgrade = true; // Light 1: taken back before its hit, the heavy in its place (Tick)
			ChordPress = AttackPresses;
			return true;
		}
	}
	return false; // the first press was dropped: this one goes on as itself
}

void FPlayerActions::ApplyTuning()
{
	Stamina.Max = Tuning.StaminaMax;
	Stamina.RegenRate = Tuning.StaminaRegenRate;
	Stamina.RegenDelay = Tuning.StaminaRegenDelay;
	Stamina.ExhaustedRegenDelay = Tuning.ExhaustedRegenDelay;
	Stamina.ExhaustedUntil = Tuning.ExhaustedUntil;
	Stamina.SprintDrain = Tuning.SprintDrain;
	Stamina.Current = FMath::Min(Stamina.Current, Stamina.Max);
	Buffer.Window = Tuning.InputBuffer;
}

void FPlayerActions::Reset()
{
	ApplyTuning();
	Stamina.ResetRuntime();
	Buffer.Clear();
	State = EPlayerState::Free;
	StateTime = 0.f;
	SinceDodge = 100.f;
	LightIndex = 0;
	Line = EAttackLine::None;
	Held = EPlayerInput::None;
	HeldAge = 0.f;
	bChainQueued = false;
	bRefused = false;
	bLastPastActive = false;
	LastTimeToFree = 100.f;
	bChargeable = false;
	bChordUpgrade = false;
	ChordPress = -1;
	SinceLightPress = SinceHeavyPress = 100.f;
	AttackPresses = 0;
	SprintTime = 0.f;
	BlockStunTime = 0.f;
	bPerfectWindow = false;
	PerfectWindowAge = 0.f;
	PerfectLockoutLeft = 0.f;
	StunHeld = EPlayerInput::None;
	HealCharges = Tuning.HealCharges;
	HealRetryLeft = 0.f;
	bDodgeHeld = false;
	bSprinting = false;
	bBusy = false;
}

float FPlayerActions::GetHealProgress() const
{
	return State == EPlayerState::Healing && Tuning.HealLandAt > 0.f ? FMath::Clamp(StateTime / Tuning.HealLandAt, 0.f, 1.f) : 0.f; // full when the health lands
}

bool FPlayerActions::IsInvulnerable() const
{
	return (State == EPlayerState::Dodging && StateTime < Tuning.DodgeIFrames) || State == EPlayerState::Knockdown || IsRiposting();
}

bool FPlayerActions::CouldRiposte() const
{
	const bool bCanAct = State == EPlayerState::Free || State == EPlayerState::Guard || State == EPlayerState::Dodging
		|| (State == EPlayerState::Attacking && !bRiposte);
	return bCanAct && !Stamina.bExhausted;
}

void FPlayerActions::Enter(EPlayerState NewState)
{
	// Attacks and dodges chain into each other without regenerating; regeneration starts when the chain ends (a dodge
	// ends for this at its lock, see Tick).
	const bool bAction = NewState == EPlayerState::Attacking || NewState == EPlayerState::Dodging;
	if (bAction && !bBusy)
	{
		Stamina.BeginAction();
		bBusy = true;
	}
	else if (!bAction && bBusy)
	{
		Stamina.EndAction();
		bBusy = false;
	}
	State = NewState;
	StateTime = 0.f;
	bRiposte = false; // set again by TryStartRiposte, after it enters the attack
	bDodgeReleased = false;
	bHealLanded = false;
	bHealDodgeHeld = false;
	if (NewState == EPlayerState::Attacking)
	{
		// A new attack: presses until its first sample are early ones.
		bLastPastActive = false;
		LastTimeToFree = 100.f;
	}
}

void FPlayerActions::StopSprint(FPlayerCommands& Out)
{
	if (bSprinting)
	{
		bSprinting = false;
		Stamina.SetSprinting(false);
		Out.Add(EPlayerCommand::StopSprint);
	}
}

void FPlayerActions::UpdateSprint(const FPlayerFrame& Frame, FPlayerCommands& Out)
{
	const bool bWant = Frame.bSprintHeld && Frame.bMoveHeld && Stamina.CanStartAction();
	if (bSprinting && (!bWant || Stamina.bExhausted))
	{
		StopSprint(Out);
	}
	else if (!bSprinting && bWant)
	{
		bSprinting = true;
		SprintTime = 0.f;
		Stamina.SetSprinting(true);
		Out.Add(EPlayerCommand::StartSprint);
	}
}

bool FPlayerActions::TryStartAttack(float Cost, FPlayerCommands& Out)
{
	if (!Stamina.CanStartAction())
	{
		return false;
	}
	StopSprint(Out);
	DropGuard(Out);
	if (State == EPlayerState::Dodging)
	{
		Out.Add(EPlayerCommand::EndDodge);
	}
	Stamina.Spend(Cost);
	return true;
}

bool FPlayerActions::TryStartRiposte(const FPlayerFrame& Frame, FPlayerCommands& Out)
{
	if (!Frame.bRiposteReady || Stamina.bExhausted)
	{
		return false;
	}
	StopSprint(Out);
	DropGuard(Out);
	if (State == EPlayerState::Dodging)
	{
		Out.Add(EPlayerCommand::EndDodge);
	}
	Out.Add(EPlayerCommand::StartRiposte);
	Line = EAttackLine::Riposte;
	bChainQueued = false;
	bChargeable = false;
	Enter(EPlayerState::Attacking);
	bRiposte = true;
	return true;
}

bool FPlayerActions::TryStartBuffered(const FPlayerFrame& Frame, FPlayerCommands& Out)
{
	if ((Buffer.Peek() == EPlayerInput::Light || Buffer.Peek() == EPlayerInput::Heavy) && TryStartRiposte(Frame, Out))
	{
		Buffer.Consume();
		return true;
	}
	switch (Buffer.Peek())
	{
	case EPlayerInput::Dodge:
	{
		if (!Stamina.CanStartAction())
		{
			return false;
		}
		bChainQueued = false;
		StopSprint(Out);
		DropGuard(Out);
		if (State == EPlayerState::Dodging)
		{
			Out.Add(EPlayerCommand::EndDodge);
		}
		else if (State == EPlayerState::Healing && !bHealLanded)
		{
			Out.Add(EPlayerCommand::CancelHeal);
			HealRetryLeft = Tuning.HealRetryDelay;
		}
		Stamina.Spend(Frame.bMoveHeld ? Tuning.DodgeCost : Tuning.BackstepCost);
		Out.Add(Frame.bMoveHeld ? EPlayerCommand::StartDodge : EPlayerCommand::StartBackstep);
		Buffer.Consume();
		SinceDodge = 0.f;
		Enter(EPlayerState::Dodging);
		return true;
	}

	case EPlayerInput::Light:
	{
		const bool bDash = Reached(SinceDodge, Tuning.DodgeAttackFrom) && SinceDodge <= Tuning.DodgeAttackUntil + TimeSlack;
		if (bDash)
		{
			if (!TryStartAttack(Costs.DodgeLights.IsValidIndex(0) ? Costs.DodgeLights[0] : 0.f, Out))
			{
				return false;
			}
			LightIndex = 0;
			Out.Add(EPlayerCommand::StartDodgeLight);
			Line = EAttackLine::DodgeLight;
			bChargeable = false;
		}
		else if (bSprinting && Reached(SprintTime, Tuning.SprintAttackAfter))
		{
			// The sprint attack; a light at its chain point continues the normal string at Light 2.
			if (!TryStartAttack(Costs.SprintAttack, Out))
			{
				return false;
			}
			LightIndex = 0;
			Out.Add(EPlayerCommand::StartSprintAttack);
			Line = EAttackLine::Sprint;
			bChargeable = false;
		}
		else
		{
			if (!TryStartAttack(Costs.Lights.IsValidIndex(0) ? Costs.Lights[0] : 0.f, Out))
			{
				return false;
			}
			LightIndex = 0;
			Out.Add(EPlayerCommand::StartLight);
			Line = EAttackLine::Light;
			bChargeable = false;
		}
		Buffer.Consume();
		Enter(EPlayerState::Attacking);
		return true;
	}

	case EPlayerInput::Heavy:
	{
		// Out of a dodge, the heavy is the leaping slam.
		const bool bDodgeHeavy = Reached(SinceDodge, Tuning.DodgeAttackFrom) && SinceDodge <= Tuning.DodgeAttackUntil + TimeSlack;
		if (!TryStartAttack(bDodgeHeavy ? Costs.DodgeHeavy : Costs.Heavy, Out))
		{
			return false;
		}
		Out.Add(bDodgeHeavy ? EPlayerCommand::StartDodgeHeavy : EPlayerCommand::StartHeavy);
		Line = bDodgeHeavy ? EAttackLine::Slam : EAttackLine::Heavy;
		bChainQueued = false;
		bChargeable = !bDodgeHeavy && ChordPress == AttackPresses; // started from a chord: it charges
		ChordPress = -1;
		Buffer.Consume();
		Enter(EPlayerState::Attacking);
		return true;
	}

	case EPlayerInput::Heal:
		if (State != EPlayerState::Free || HealCharges <= 0 || HealRetryLeft > TimeSlack)
		{
			return false;
		}
		StopSprint(Out);
		bChainQueued = false;
		Out.Add(EPlayerCommand::StartHeal);
		Buffer.Consume();
		Enter(EPlayerState::Healing);
		return true;

	default:
		return false;
	}
}

void FPlayerActions::NoteAttack(bool bPastActive, float TimeToFree)
{
	bLastPastActive = bPastActive;
	LastTimeToFree = TimeToFree;
}

FPlayerCommands FPlayerActions::Tick(const FPlayerFrame& Frame)
{
	FPlayerCommands Out;
	const float Dt = FMath::Max(0.f, Frame.Dt);
	if (bRefused)
	{
		Out.Add(EPlayerCommand::RefuseInput);
		bRefused = false;
	}
	// The running attack's own clock, for classifying the presses that arrive before the next tick.
	bLastPastActive = Frame.bPastActive;
	LastTimeToFree = Frame.TimeToFree;
	HeldAge += Dt;

	// Age the buffer first, so a press is judged by how long ago it happened.
	Buffer.Tick(Dt);
	// The drain follows the state every tick, so no exit path can leave it running.
	Stamina.SetDrain(State == EPlayerState::Guard || State == EPlayerState::BlockStun ? Tuning.GuardDrain : bSprinting ? Tuning.SprintDrain : 0.f);
	Stamina.Tick(Dt);
	StateTime += Dt;
	SinceDodge += Dt;
	SinceLightPress += Dt;
	SinceHeavyPress += Dt;
	if (bSprinting)
	{
		SprintTime += Dt;
	}
	HealRetryLeft = FMath::Max(0.f, HealRetryLeft - Dt);
	PerfectLockoutLeft = FMath::Max(0.f, PerfectLockoutLeft - Dt);
	if (bPerfectWindow)
	{
		PerfectWindowAge += Dt;
		if (PerfectWindowAge > Tuning.PerfectGuardUntil + TimeSlack)
		{
			// Passed with no hit: a whiff. No new window for the lockout, counted from the window's end.
			bPerfectWindow = false;
			PerfectLockoutLeft = FMath::Max(0.f, Tuning.PerfectGuardLockout - (PerfectWindowAge - Tuning.PerfectGuardUntil));
		}
	}

	// When a state ends this tick, free runs straight away, so a buffered action comes out on the exact frame.
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		const EPlayerState Before = State;
		switch (State)
		{
		case EPlayerState::Free:
			if (TryStartBuffered(Frame, Out))
			{
				break;
			}
			if (Frame.bGuardHeld && Stamina.CanStartAction())
			{
				// The guard rises only from free, never while exhausted; holding it drains and blocks regeneration.
				StopSprint(Out);
				Stamina.SetDrain(Tuning.GuardDrain);
				Out.Add(EPlayerCommand::StartGuard);
				Enter(EPlayerState::Guard);
				// Only a press that raises it opens a perfect window (a guard rising because the key was held doesn't).
				if (Frame.bGuardPressed && PerfectLockoutLeft <= TimeSlack)
				{
					bPerfectWindow = true;
					PerfectWindowAge = 0.f;
				}
				break;
			}
			UpdateSprint(Frame, Out);
			break;

		case EPlayerState::Guard:
			if (Buffer.Peek() == EPlayerInput::Dodge || Buffer.Peek() == EPlayerInput::Light || Buffer.Peek() == EPlayerInput::Heavy)
			{
				if (TryStartBuffered(Frame, Out)) // drops the guard first
				{
					break;
				}
			}
			if (!Frame.bGuardHeld || Stamina.bExhausted)
			{
				// Released, or drained to 0 just by holding: down at once, with no stun.
				DropGuard(Out);
				Enter(EPlayerState::Free);
			}
			break;

		case EPlayerState::BlockStun:
			if (Buffer.Peek() == EPlayerInput::Dodge || Buffer.Peek() == EPlayerInput::Light || Buffer.Peek() == EPlayerInput::Heavy)
			{
				// Held, latest press wins, and it comes out the moment the stun ends, however long the stun is
				// (a heavy deflect-stun outlasts the buffer).
				StunHeld = Buffer.Peek();
				Buffer.Consume();
			}
			if (Reached(StateTime, BlockStunTime))
			{
				if (StunHeld != EPlayerInput::None)
				{
					Buffer.Press(StunHeld); // free runs again this tick and starts it
					StunHeld = EPlayerInput::None;
					DropGuard(Out);
					Enter(EPlayerState::Free);
				}
				else if (Frame.bGuardHeld && !Stamina.bExhausted)
				{
					Enter(EPlayerState::Guard);
					StateTime = Tuning.GuardRaiseTime; // still raised: it blocks straight away
				}
				else
				{
					DropGuard(Out);
					Enter(EPlayerState::Free);
				}
			}
			break;

		case EPlayerState::GuardBroken:
			if (Reached(StateTime, Tuning.GuardBreakStun))
			{
				Out.Add(EPlayerCommand::EndGuardBreak);
				Enter(EPlayerState::Free);
			}
			break;

		case EPlayerState::Attacking:
			if (bChordUpgrade)
			{
				bChordUpgrade = false;
				// The chord took Light 1 back before its hit: its stamina returns, and the heavy starts in its place,
				// charging at its decision point. (Exhausted by the light, the light just goes on.)
				if (!Stamina.bExhausted)
				{
					Stamina.Current = FMath::Min(Stamina.Max, Stamina.Current + (Costs.Lights.IsValidIndex(0) ? Costs.Lights[0] : 0.f));
					if (TryStartAttack(Costs.Heavy, Out))
					{
						Out.Add(EPlayerCommand::StartHeavy);
						Line = EAttackLine::Heavy;
						Held = EPlayerInput::None;
						bChainQueued = false;
						bChargeable = true;
						ChordPress = -1;
						Enter(EPlayerState::Attacking);
						break;
					}
				}
			}
			if (bChargeable && Frame.bAttackRunning && Frame.bAtChargeBranch)
			{
				// The heavy waits at its cocked pose for this: RMB still down since its start commits to the charge (if there's stamina).
				bChargeable = false;
				if (Stamina.CanStartAction())
				{
					Stamina.Spend(Tuning.ChargeExtraCost);
					Out.Add(EPlayerCommand::BeginCharge);
				}
			}
			if (Frame.bGuardPressed && Held != EPlayerInput::None)
			{
				Held = EPlayerInput::None; // a fresh guard press takes back a queued press
			}
			if (!Frame.bAttackRunning && (Held == EPlayerInput::Light || Held == EPlayerInput::Heavy))
			{
				// Pressed on the frame the attack ended (it ticks before input is read): free is past every chain
				// point, so it starts now, in this attack's line.
				const EPlayerInput Next = Held;
				Held = EPlayerInput::None;
				if (!TryStartChained(Next, Frame, Out))
				{
					Out.Add(EPlayerCommand::RefuseInput);
					bChainQueued = false;
					bChargeable = false;
					Line = EAttackLine::None;
					Enter(EPlayerState::Free);
				}
			}
			else if (!Frame.bAttackRunning)
			{
				// Free. A held dodge comes out now (the free pass below); a held attack that never chained is dropped.
				const bool bDodgeNow = Held == EPlayerInput::Dodge;
				Held = EPlayerInput::None;
				bChainQueued = false;
				bChargeable = false;
				Line = EAttackLine::None;
				Enter(EPlayerState::Free);
				if (bDodgeNow)
				{
					Buffer.Press(EPlayerInput::Dodge);
				}
			}
			else if (Frame.bChainOpen && (Held == EPlayerInput::Light || Held == EPlayerInput::Heavy))
			{
				const EPlayerInput Next = Held;
				Held = EPlayerInput::None;
				if (!TryStartChained(Next, Frame, Out))
				{
					Out.Add(EPlayerCommand::RefuseInput); // exhausted: dropped now, never fired later
				}
			}
			break;

		case EPlayerState::Dodging:
			// Once you're free to act, the dodge is over as far as stamina goes: its tail regenerates. A new action
			// started from here takes it back at once (Enter).
			if (bBusy && Reached(StateTime, Tuning.DodgeLock))
			{
				Stamina.EndAction();
				bBusy = false;
			}
			if (Frame.bGuardPressed && Held != EPlayerInput::None)
			{
				Held = EPlayerInput::None; // a fresh guard press takes back a held attack here too
				bChainQueued = false;
			}
			if (Reached(StateTime, Tuning.ReDodgeAt))
			{
				if (Held == EPlayerInput::Dodge)
				{
					// The held second dodge, from the same front-loaded profile (one distance to learn).
					Held = EPlayerInput::None;
					if (Stamina.CanStartAction())
					{
						Buffer.Press(EPlayerInput::Dodge);
						if (TryStartBuffered(Frame, Out))
						{
							break;
						}
					}
					else
					{
						Out.Add(EPlayerCommand::RefuseInput); // a held press meeting exhaustion: shown
					}
				}
			}
			if (Reached(StateTime, Tuning.DodgeSteerAt) && !bDodgeReleased && Frame.bMoveHeld)
			{
				bDodgeReleased = true; // the stick takes over; another dodge and attacks still wait for their points
				Out.Add(EPlayerCommand::ReleaseDodge);
			}
			if (Reached(StateTime, Tuning.DodgeLock))
			{
				if (Held == EPlayerInput::Light || Held == EPlayerInput::Heavy)
				{
					if (Stamina.CanStartAction())
					{
						Buffer.Press(Held); // the dodge light or the slam, now
					}
					else
					{
						Out.Add(EPlayerCommand::RefuseInput); // exhausted: dropped, shown
						bChainQueued = false;
					}
					Held = EPlayerInput::None;
				}
				if (TryStartBuffered(Frame, Out))
				{
					if (bChainQueued && State == EPlayerState::Attacking)
					{
						Held = EPlayerInput::Light; // the double-click's second light: the finisher at the dodge light's chain point
						HeldAge = 0.f;
					}
					bChainQueued = false;
					break;
				}
				// From the lock, a held guard or sprint or a pressed heal ends the dodge; the free pass starts it this tick.
				if (Frame.bGuardHeld || (Frame.bSprintHeld && Frame.bMoveHeld) || Buffer.Peek() == EPlayerInput::Heal)
				{
					Out.Add(EPlayerCommand::EndDodge);
					Enter(EPlayerState::Free);
					break;
				}
			}
			if (Reached(StateTime, Tuning.DodgeDuration))
			{
				Enter(EPlayerState::Free);
			}
			break;

		case EPlayerState::Healing:
			if (!bHealLanded && Reached(StateTime, Tuning.HealLandAt))
			{
				Out.Add(EPlayerCommand::FinishHeal);
				--HealCharges;
				bHealLanded = true;
				if (bHealDodgeHeld)
				{
					bHealDodgeHeld = false;
					Buffer.Press(EPlayerInput::Dodge); // the dodge pressed late in the cast, now the health is in
				}
			}
			if (!bHealLanded)
			{
				break; // committed: nothing ends the cast but a hit (OnHit) or death
			}
			// The tail: a dodge or the guard ends it at once; attacks wait for its end.
			if (Buffer.Peek() == EPlayerInput::Dodge && TryStartBuffered(Frame, Out))
			{
				break;
			}
			if (Frame.bGuardHeld && Stamina.CanStartAction())
			{
				Enter(EPlayerState::Free); // the free pass raises the guard this tick
				break;
			}
			if (Reached(StateTime, Tuning.HealCast))
			{
				Out.Add(EPlayerCommand::EndHeal);
				Enter(EPlayerState::Free);
			}
			break;

		case EPlayerState::HitReact:
			// A dodge pressed during the reaction is held until it ends; any later press replaces it.
			if (Buffer.Peek() == EPlayerInput::Dodge)
			{
				bDodgeHeld = true;
				Buffer.Consume();
			}
			else if (Buffer.Peek() != EPlayerInput::None)
			{
				bDodgeHeld = false;
			}
			if (Reached(StateTime, Tuning.HitReaction))
			{
				if (bDodgeHeld)
				{
					Buffer.Press(EPlayerInput::Dodge);
					bDodgeHeld = false;
				}
				Enter(EPlayerState::Free);
			}
			break;

		case EPlayerState::Knockdown:
			if (Reached(StateTime, Tuning.Knockdown))
			{
				if (bDodgeHeld)
				{
					bDodgeHeld = false;
					Buffer.Press(EPlayerInput::Dodge); // the get-up dodge, held since it was pressed late in the knockdown
				}
				Enter(EPlayerState::Free);
			}
			break;

		case EPlayerState::Dead:
			break;
		}

		if (State == Before || State != EPlayerState::Free)
		{
			break;
		}
	}
	return Out;
}

FPlayerCommands FPlayerActions::OnHit(bool bKnockdown)
{
	FPlayerCommands Out;
	if (State == EPlayerState::Dead || State == EPlayerState::Knockdown)
	{
		return Out;
	}
	if (State == EPlayerState::GuardBroken && !bKnockdown)
	{
		return Out; // the damage lands, but the break's stagger is neither restarted nor shortened
	}
	DropGuard(Out); // an unblocked hit (from behind, a projectile) drops a raised guard
	ClearPerfectWindow();
	bChargeable = false;
	bChordUpgrade = false;
	ChordPress = -1;
	switch (State)
	{
	case EPlayerState::Attacking:
		Out.Add(EPlayerCommand::StopAttack);
		break;
	case EPlayerState::Dodging:
		Out.Add(EPlayerCommand::EndDodge);
		break;
	case EPlayerState::Healing:
		if (!bHealLanded)
		{
			Out.Add(EPlayerCommand::CancelHeal); // the charge is kept
			HealRetryLeft = Tuning.HealRetryDelay;
		}
		break; // in the tail the health is already in: an ordinary hit
	default:
		break;
	}
	StopSprint(Out);
	SinceDodge = 100.f; // getting hit closes the dodge-attack window: a light after the reaction is Light 1
	bChainQueued = false;
	StunHeld = EPlayerInput::None;
	// Held attacks never come out after a hit; a held dodge does if it's fresh (it waits out the reaction).
	const bool bFreshDodge = Held == EPlayerInput::Dodge && HeldAge < Tuning.InputBuffer - TimeSlack;
	Held = EPlayerInput::None;
	if (bKnockdown)
	{
		bDodgeHeld = false; // only a hit reaction holds a dodge
		Out.Add(EPlayerCommand::PlayKnockdown);
		Enter(EPlayerState::Knockdown);
	}
	else
	{
		Out.Add(EPlayerCommand::PlayHitReact);
		Enter(EPlayerState::HitReact);
		if (bFreshDodge)
		{
			bDodgeHeld = true;
		}
	}
	return Out;
}

bool FPlayerActions::IsGuardActive() const
{
	return (State == EPlayerState::Guard && StateTime >= Tuning.GuardRaiseTime - TimeSlack) || State == EPlayerState::BlockStun;
}

void FPlayerActions::DropGuard(FPlayerCommands& Out)
{
	if (State == EPlayerState::Guard || State == EPlayerState::BlockStun)
	{
		Out.Add(EPlayerCommand::StopGuard);
	}
	Stamina.SetDrain(0.f);
	if (bPerfectWindow)
	{
		// Dropped before its window ended (released, or an action): a whiff, locked out from where the window would have ended.
		bPerfectWindow = false;
		PerfectLockoutLeft = Tuning.PerfectGuardLockout + FMath::Max(0.f, Tuning.PerfectGuardUntil - PerfectWindowAge);
	}
}

void FPlayerActions::ClearPerfectWindow()
{
	// Any of his hits resolving on you closes the window and clears the lockout, so one early press never costs the next hit.
	bPerfectWindow = false;
	PerfectLockoutLeft = 0.f;
}

FPlayerCommands FPlayerActions::OnBlock(float RawDamage, bool bHeavyBlock)
{
	FPlayerCommands Out;
	// The resolver has decided (it can see the raise finish before this frame's tick does), so any raised guard takes it.
	if (State != EPlayerState::Guard && State != EPlayerState::BlockStun)
	{
		return Out;
	}
	ClearPerfectWindow();
	// Every block costs stamina; a block that overdraws to 0 is still blocked, then the guard breaks.
	Stamina.Spend(RawDamage * Tuning.BlockCostPerDamage);
	if (Stamina.bExhausted)
	{
		// Stamina regenerates through the break stun: the break costs you the turn, but the dodge is back when the stun
		// ends, so his next attack stays dodgeable.
		Stamina.SetDrain(0.f);
		Stamina.RestartRegenDelay(0.f);
		bDodgeHeld = false;
		StunHeld = EPlayerInput::None;
		Out.Add(EPlayerCommand::PlayGuardBreak);
		Enter(EPlayerState::GuardBroken);
		return Out;
	}
	Out.Add(bHeavyBlock ? EPlayerCommand::PlayHeavyBlock : EPlayerCommand::PlayBlock);
	const float NewStun = bHeavyBlock ? Tuning.HeavyBlockStun : Tuning.BlockStun;
	if (State == EPlayerState::BlockStun && BlockStunTime - StateTime >= NewStun)
	{
		return Out; // a lighter block mustn't cut short the stun that's still running
	}
	BlockStunTime = NewStun;
	Enter(EPlayerState::BlockStun); // the guard stays up through it
	return Out;
}

FPlayerCommands FPlayerActions::OnDeath()
{
	FPlayerCommands Out;
	if (State == EPlayerState::Dead)
	{
		return Out;
	}
	switch (State)
	{
	case EPlayerState::Attacking:
		Out.Add(EPlayerCommand::StopAttack);
		break;
	case EPlayerState::Dodging:
		Out.Add(EPlayerCommand::EndDodge);
		break;
	case EPlayerState::Healing:
		Out.Add(EPlayerCommand::CancelHeal);
		break;
	default:
		break;
	}
	StopSprint(Out);
	DropGuard(Out);
	Out.Add(EPlayerCommand::PlayDeath);
	SinceDodge = 100.f;
	bChainQueued = false;
	Buffer.Clear();
	bDodgeHeld = false;
	StunHeld = EPlayerInput::None;
	Held = EPlayerInput::None;
	Enter(EPlayerState::Dead);
	return Out;
}

FPlayerCommands FPlayerActions::OnPerfectGuard(float RawDamage, bool bKnockdownHit)
{
	FPlayerCommands Out;
	if (State != EPlayerState::Guard && State != EPlayerState::BlockStun)
	{
		return Out;
	}
	ClearPerfectWindow();
	const float Stun = bKnockdownHit ? Tuning.HeavyDeflectStun : Tuning.DeflectStun;
	// Cheap, and it never breaks the guard: an overdraw only exhausts, and regeneration starts the normal delay
	// after the deflect-stun, so his next opener stays dodgeable.
	Stamina.Spend(RawDamage * Tuning.PerfectGuardCostPerDamage);
	if (Stamina.bExhausted)
	{
		Stamina.SetDrain(0.f);
		Stamina.RestartRegenDelay(Stun + Tuning.StaminaRegenDelay);
	}
	Out.Add(bKnockdownHit ? EPlayerCommand::PlayHeavyDeflect : EPlayerCommand::PlayDeflect);
	if (State == EPlayerState::BlockStun && BlockStunTime - StateTime >= Stun)
	{
		return Out; // a shorter stun mustn't cut short the one still running
	}
	BlockStunTime = Stun;
	Enter(EPlayerState::BlockStun); // the guard stays up through it
	return Out;
}

bool FPlayerActions::HasPerfectWindow() const
{
	return bPerfectWindow;
}

bool FPlayerActions::TryStartChained(EPlayerInput Input, const FPlayerFrame& Frame, FPlayerCommands& Out)
{
	if ((Input == EPlayerInput::Light || Input == EPlayerInput::Heavy) && TryStartRiposte(Frame, Out))
	{
		return true;
	}
	if (Input == EPlayerInput::Heavy)
	{
		// Out of heavy 1, the charged heavy or the slam it's heavy 2 (the rising uppercut), out of anything else heavy 1,
		// so a heavy never follows itself. Never the slam, even inside the dodge-attack window. Only heavy 1 charges.
		const bool bSecond = Line == EAttackLine::Heavy || Line == EAttackLine::Slam;
		if (!TryStartAttack(bSecond ? Costs.Heavy2 : Costs.Heavy, Out))
		{
			return false;
		}
		Out.Add(bSecond ? EPlayerCommand::ChainHeavyTwo : EPlayerCommand::ChainHeavy);
		Line = bSecond ? EAttackLine::Heavy2 : EAttackLine::Heavy;
		bChainQueued = false;
		bChargeable = !bSecond && ChordPress == AttackPresses; // heavy 1 from a chord charges
		ChordPress = -1;
		Enter(EPlayerState::Attacking);
		return true;
	}

	// The next light in this attack's line.
	int32 Next = 0;
	EPlayerCommand Command = EPlayerCommand::StartLight;
	EAttackLine NextLine = EAttackLine::Light;
	switch (Line)
	{
	case EAttackLine::Light:
		Next = Costs.Lights.Num() > 0 ? (LightIndex + 1) % Costs.Lights.Num() : 0;
		break;
	case EAttackLine::Sprint:
		Next = 1; // the sprint attack carries on into Light 2
		break;
	case EAttackLine::DodgeLight:
		if (LightIndex == 0 && Costs.DodgeLights.IsValidIndex(1))
		{
			Next = 1; // the finisher
			Command = EPlayerCommand::StartDodgeLight;
			NextLine = EAttackLine::DodgeLight;
		}
		else
		{
			Next = 1; // after the finisher, Light 2: its blade comes back the other way
		}
		break;
	case EAttackLine::Slam:
		Next = 0;
		Command = EPlayerCommand::StartLightRise; // he stands up out of the landing crouch first
		break;
	default:
		Next = 0; // after a heavy, Light 1 rises out of the thrust
		break;
	}
	const TArray<float>& Table = Command == EPlayerCommand::StartDodgeLight ? Costs.DodgeLights : Costs.Lights;
	if (!Table.IsValidIndex(Next) || !TryStartAttack(Table[Next], Out))
	{
		return false;
	}
	LightIndex = Next;
	Out.Add(Command);
	Line = NextLine;
	bChargeable = false;
	Enter(EPlayerState::Attacking);
	return true;
}
