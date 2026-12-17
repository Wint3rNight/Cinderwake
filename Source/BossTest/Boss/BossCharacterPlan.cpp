// How the boss decides and runs his actions: the director's picks, strings of attacks, Soul Step, his souls,
// and reading what you do.

#include "Boss/BossCharacter.h"

#include "AIController.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "BossTestLog.h"
#include "Combat/AttackComponent.h"
#include "Combat/AttackDefinition.h"
#include "Combat/CombatantComponent.h"
#include "Combat/DeliveryComponent.h"
#include "Combat/Lunge.h"
#include "Boss/BossMovement.h"
#include "Boss/BossAnimInstance.h"
#include "Boss/HitFlinch.h"
#include "Arena/ArenaBounds.h"
#include "Combat/Tracking.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/PostProcessComponent.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Player/PlayerCharacter.h"
#include "UObject/ConstructorHelpers.h"

void ABossCharacter::Evaluate()
{
	// Decides once, then the chosen state runs until it ends.
	if (!bAIEnabled)
	{
		States.Request(EBossState::Paused, EBossPriority::Decision, TEXT("AI off"));
		return;
	}
	if (!Player() || PlayerIsDead())
	{
		// Nobody left to fight: he waits, facing where you fell.
		PauseLength = NeutralBeat;
		States.Request(EBossState::Neutral, EBossPriority::Decision, Player() ? TEXT("player dead") : TEXT("no player"), NeutralBeat + 1.f);
		return;
	}
	if (Actions.Num() > 0)
	{
		// His souls go only when he sends them: the orb shot, a short move of its own between his others.
		if (TryOrbShot())
		{
			return;
		}
		const FBossDecision D = Director.Decide(Perception(true), Rng);
		LastWhy = D.Why;
		// A circle picked again after a band change keeps its direction and remaining time, so standing on an edge can't
		// reroll it. Any other pick starts fresh.
		if (bKeepCircle && D.Move == EBossMove::Circle && CircleLeft > 0.1f)
		{
			MoveLength = CircleLeft;
		}
		else
		{
			CircleSign = D.CircleSign;
			MoveLength = D.Duration;
			bCircleFlipped = false;
		}
		bKeepCircle = false;
		CurrentMove = D.Move;
		ProgressFrom = GetActorLocation();
		ProgressTime = 0.f;
		switch (D.Move)
		{
		case EBossMove::Attack:
			if (D.bReadingBeat && ReadingClip && Phase == 1) // phase two doesn't pause to show he noticed
			{
				// A habit drove this pick: he shows he noticed, then plays it (TickReading).
				ReadAction = D.Action;
				ReadWhy = D.Why;
				ReadLength = ReadingLength;
				States.Request(EBossState::Reading, EBossPriority::Decision, FString::Printf(TEXT("reading you (%s): %s"), HabitName(D.Habit), *D.Why),
					ReadingLength + 1.f);
				break;
			}
			StartAction(D.Action, D.Why, EBossPriority::CommittedAttack);
			break;
		case EBossMove::Turn:
			States.Request(EBossState::Turn, EBossPriority::Decision, D.Why);
			break;
		case EBossMove::Approach:
			States.Request(EBossState::Approach, EBossPriority::Decision, D.Why, MoveLength + 1.f);
			break;
		case EBossMove::Circle:
			States.Request(EBossState::Circle, EBossPriority::Decision, D.Why, MoveLength + 1.f);
			break;
		case EBossMove::Reposition:
			States.Request(EBossState::Reposition, EBossPriority::Decision, D.Why, MoveLength + 1.f);
			break;
		default:
			PauseLength = FMath::Max(D.Duration, 0.25f);
			States.Request(EBossState::Neutral, EBossPriority::Decision, D.Why, PauseLength + 1.f);
			break;
		}
		return;
	}
	// No actions on the Blueprint (BeginPlay said so): there's nothing to decide with, so he stays put.
	States.Request(EBossState::Paused, EBossPriority::Decision, TEXT("no actions set"));
}

void ABossCharacter::SampleSwing()
{
	const UAttackDefinition* Def = Attacks->GetCurrent();
	const ACharacter* P = Player();
	const bool bWeapon = Def && !Def->SocketStart.IsNone();
	if (!Def || !P || (!bWeapon && Def->Delivery != EAttackDelivery::Ring))
	{
		return; // only steps with a weapon sweep or a burst around him
	}
	if (Attacks->GetInstanceId() != Swing.Instance)
	{
		FlushSwing();
		Swing = FSwingRecord();
		Swing.Instance = Attacks->GetInstanceId();
		Swing.Step = Def->GetName();
		Swing.Action = Actions.IsValidIndex(CurrentAction) ? Actions[CurrentAction].Name.ToString() : FString(TEXT("?"));
		Swing.EdgeAtWindup = EdgeDistanceToPlayer();
		const FVector Away = (P->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
		Swing.RadialSpeed = FVector::DotProduct(P->GetVelocity(), Away);
	}
	const FAttackSample Sample = Attacks->GetSample();
	if (Sample.Phase == EAttackPhase::Active)
	{
		if (Swing.EdgeAtActive < 0.f)
		{
			Swing.EdgeAtActive = EdgeDistanceToPlayer();
		}
	}
	if (Sample.Phase == EAttackPhase::Active && bWeapon)
	{
		const UCapsuleComponent* Cap = P->GetCapsuleComponent();
		const FVector Up(0.f, 0.f, FMath::Max(0.f, Cap->GetScaledCapsuleHalfHeight() - Cap->GetScaledCapsuleRadius()));
		FVector OnHammer, OnYou;
		FMath::SegmentDistToSegmentSafe(GetMesh()->GetSocketLocation(Def->SocketStart), GetMesh()->GetSocketLocation(Def->SocketEnd),
			P->GetActorLocation() - Up, P->GetActorLocation() + Up, OnHammer, OnYou);
		Swing.ClosestGap = FMath::Min(Swing.ClosestGap, FMath::Max(0.f, FVector::Dist(OnHammer, OnYou) - Cap->GetScaledCapsuleRadius() - Def->Radius));
	}
	if (const APlayerCharacter* PC = Cast<APlayerCharacter>(P))
	{
		Swing.bDodged |= PC->GetActions().GetState() == EPlayerState::Dodging;
		Swing.bGuarded |= PC->GetActions().IsGuardActive();
	}
}

void ABossCharacter::FlushSwing()
{
	if (Swing.Instance == 0)
	{
		return;
	}
	// A whiff where you didn't dodge or guard and the hammer fell short is his miss; a gap that grew because you walked
	// away is your spacing.
	UE_LOG(LogBossTest, Log, TEXT("Sevarog SWING %s / %s: %.0f cm at windup (you %+.0f cm/s), %.0f at active, %s, %s%s%s"),
		*Swing.Action, *Swing.Step, Swing.EdgeAtWindup, Swing.RadialSpeed, Swing.EdgeAtActive,
		Swing.ClosestGap < 1e8f ? *FString::Printf(TEXT("hammer closest %.0f cm"), Swing.ClosestGap) : TEXT("no hammer"),
		Swing.Outcome.IsEmpty() ? TEXT("WHIFF") : *Swing.Outcome, Swing.bDodged ? TEXT(", you dodged") : TEXT(""), Swing.bGuarded ? TEXT(", you guarded") : TEXT(""));
	Swing = FSwingRecord();
}

void ABossCharacter::TickAttack()
{
	SampleSwing();
	if (!Attacks->IsAttacking())
	{
		// The short pause, or the longer breather after every second action.
		PauseLength = Director.PauseAfterAttack();
		CurrentMove = EBossMove::Wait;
		if (Actions.Num() > 0 && PauseLength >= 0.5f && TryPosture())
		{
			return; // the breather became the aura circle
		}
		States.Complete(EBossState::Neutral, PauseLength < 0.5f ? TEXT("pause") : TEXT("breather"), PauseLength + 1.f);
		return;
	}
	// A swing that presses in: until its lunge starts, he glides toward you at his glide speed whenever you're beyond its
	// lunge's stop distance plus a little (counting the slide it takes him to stop), so walking away from the windup
	// doesn't take you out of reach. Up close he stays put and the lunge does the rest. Planted swings never move here:
	// those you can outrun. The slide counts how fast he's closing on you, not his own speed, or a runner would make him
	// stop early.
	const float Closing = Player() ? FVector::DotProduct(GetVelocity(), (Player()->GetActorLocation() - GetActorLocation()).GetSafeNormal2D()) - PlayerAwaySpeed() : 0.f;
	const float Slide = FMath::Square(FMath::Max(0.f, Closing)) / (2.f * FMath::Max(LiveGlideAcceleration, 1.f));
	if (const UAttackDefinition* Pressing = Attacks->GetCurrent(); Pressing && Pressing->bPressesIn && Attacks->IsBeforeLunge() && Player() && !PlayerDown()
		&& EdgeDistanceToPlayer() - Slide > Pressing->LungeStopDistance + PressSlack)
	{
		GetCharacterMovement()->MaxWalkSpeed = Pressing->PressSpeed > 0.f ? Pressing->PressSpeed : LiveGlideSpeed;
		AddMovementInput((Player()->GetActorLocation() - GetActorLocation()).GetSafeNormal2D(), 1.f); // no glide clip: the swing owns the slot
	}
	if (Attacks->GetSample().Phase == EAttackPhase::Active)
	{
		LastOwnHitTime = GetWorld()->GetTimeSeconds(); // a soul never lands right after this
	}
	// A cast can only be broken during its windup, or the first part of it.
	const float CastUntil = Actions.IsValidIndex(CurrentAction) ? Actions[CurrentAction].CastBreakUntil : 0.f;
	if (bCastOpen && (Attacks->GetSample().Phase >= EAttackPhase::Active || (CastUntil > 0.f && Attacks->GetElapsed() >= CastUntil)))
	{
		Combatant->State.Cast.Close();
		bCastOpen = false;
	}
	// Recovery is the safe point: a stagger deferred by his armour starts here.
	if (!bRecoveringSent && Attacks->GetSample().Phase >= EAttackPhase::Recovery)
	{
		bRecoveringSent = true;
		States.SetAttackRecovering(true);
	}
}

void ABossCharacter::InitDirector()
{
	// The director sees each action by its index in Actions (names resolved).
	auto IndexOf = [this](FName Name) { return Actions.IndexOfByPredicate([Name](const FBossAction& A) { return A.Name == Name; }); };
	TArray<FBossOption> Options;
	OrbShotAction = INDEX_NONE;
	for (int32 i = 0; i < Actions.Num(); ++i)
	{
		const FBossAction& A = Actions[i];
		FBossOption& O = Options.AddDefaulted_GetRef();
		O.Id = i;
		O.bCommandedOnly = A.bOrbShot;
		if (A.bOrbShot)
		{
			OrbShotAction = i;
		}
		O.MinRange = A.MinRange;
		O.MaxRange = A.MaxRange;
		O.Angle = static_cast<EBossAngleRule>(A.Angle);
		O.RearWeight = A.RearWeight;
		O.Weights = { A.Weights.Close, A.Weights.Medium, A.Weights.Far, A.Weights.Extreme };
		O.Cooldown = A.Cooldown;
		O.bNeedsPunishTrigger = A.bNeedsPunishTrigger;
		O.Habits = A.Counters.Mask();
		O.bIsStep = A.bIsStep;
		O.Majors = FMath::Max(1, A.Majors);
		// The soonest any version's first step goes active, and whether it's the souls' cast.
		O.FirstHit = -1.f;
		for (const FBossActionVariant& V : A.Variants)
		{
			if (V.Steps.Num() > 0 && V.Steps[0])
			{
				const float W = V.Steps[0]->GetTiming().Windup;
				O.FirstHit = O.FirstHit < 0.f ? W : FMath::Min(O.FirstHit, W);
			}
			for (const UAttackDefinition* Step : V.Steps)
			{
				O.bSummonsSouls |= Step && Step->Delivery == EAttackDelivery::Souls;
			}
		}
		O.FirstHit = FMath::Max(0.f, O.FirstHit);
		for (int32 l = 0; l < A.Chains.Num(); ++l)
		{
			const FBossChainLink& L = A.Chains[l];
			const int32 To = IndexOf(L.Action);
			if (To == INDEX_NONE)
			{
				UE_LOG(LogBossTest, Error, TEXT("%s: %s's string names an action he doesn't have: %s"), *GetName(), *A.Name.ToString(), *L.Action.ToString());
				continue;
			}
			O.Chains.Add({ To, L.Weight, l });
		}
	}
	FBossDirectorTuning Tuning;
	Tuning.CommitPause = CommitPause;
	Tuning.Breather = Breather;
	Tuning.MajorsBeforeBreather = FMath::Max(1, MovesBeforeRest);
	// Phase one's strings are short and only use moves you've already seen.
	Tuning.ChainChances = PhaseOneChainChances;
	Tuning.bChainOnlySeen = true;
	Tuning.SummonAfterLow = SoulRecastDelay;
	if (Phase == 2)
	{
		// Phase two is ruthless: strings that go on, a short rest only after a few moves, little circling, no backing off.
		auto ByBand = [](const FBossActionWeights& W) { return FBossBandWeights{ W.Close, W.Medium, W.Far, W.Extreme }; };
		Tuning.ApproachWeights = ByBand(PhaseTwoApproachWeights);
		Tuning.CircleWeights = ByBand(PhaseTwoCircleWeights);
		Tuning.RepositionWeights = ByBand(PhaseTwoRepositionWeights);
		Tuning.MustAttackAfter = PhaseTwoMustAttackAfter;
		Tuning.Breather = PhaseTwoBreather;
		Tuning.MajorsBeforeBreather = FMath::Max(1, PhaseTwoMovesBeforeRest);
		Tuning.ChainChances = PhaseTwoChainChances;
		Tuning.bChainOnlySeen = false;
	}
	Director.Init(MoveTemp(Options), Tuning);
	for (int32 i = 0; i < Actions.Num(); ++i)
	{
		if (MetMoves.Contains(Actions[i].Name))
		{
			Director.NoteSeen(i); // dying doesn't make you forget a move, so a retry's strings start at once
		}
	}
}

FBossPerception ABossCharacter::Perception(bool bForDecision) const
{
	FBossPerception P;
	P.EdgeCm = EdgeDistanceToPlayer();
	P.AngleDeg = AngleToPlayer();
	P.bPlayerDown = PlayerDown();
	P.bPunishTrigger = PunishReady();
	P.bAnswerHeal = Analyzer.IsHealingSeen();
	P.AwaySpeed = PlayerAwaySpeed();
	// Attacking now, or a quarter second ago: what he could have seen, so a step never answers your button.
	P.bPlayerAttacking = GetWorld()->GetTimeSeconds() - LastPlayerAttackTime <= Analyzer.GetPerceptionDelay();
	P.bStepRoom = !bForDecision || !HasStepAction() || StepChoices().Num() > 0;
	P.Habits = CurrentHabits();
	P.SoulsReady = Delivery->GetReadySouls();
	P.SoulsBusyFor = Delivery->GetSoulsBusyFor();
	P.SoulsLowFor = GetSoulsLowFor();
	return P;
}

void ABossCharacter::TrySidestep()
{
	// Isshin's sidestep: he sees one of your slow attacks start (a quarter second late, like a person would) and, rarely,
	// bursts aside; his string follows. Never in answer to a light, never while he's busy. Each attack is considered once.
	const APlayerCharacter* P = Cast<APlayerCharacter>(Player());
	const UAttackComponent* Theirs = P ? P->GetAttacks() : nullptr;
	if (Phase != 2 || !bAIEnabled || !Theirs || !Theirs->IsAttacking() || Theirs->GetElapsed() < Analyzer.GetPerceptionDelay() || Theirs->GetInstanceId() == SidestepSeenAttack)
	{
		return;
	}
	SidestepSeenAttack = Theirs->GetInstanceId();
	const int32 Step = Actions.IndexOfByPredicate([](const FBossAction& A) { return A.bIsStep; });
	const EBossState S = States.GetState();
	FSidestepInputs In;
	In.bSlowAttackSeen = Theirs->GetCurrent() && Theirs->GetCurrent()->GetTiming().Windup >= SidestepMinWindup;
	In.bFree = Step != INDEX_NONE && Director.GetCooldownLeft(Step) <= 0.f && (S == EBossState::Neutral || S == EBossState::Circle
		|| S == EBossState::Approach || S == EBossState::Reposition || S == EBossState::Evaluate);
	if (!In.bSlowAttackSeen || !In.bFree)
	{
		return; // nothing to roll, so your lights never shift his rolls
	}
	In.EdgeCm = EdgeDistanceToPlayer();
	In.AngleDeg = AngleToPlayer();
	In.bRoom = StepChoices().Num() > 0;
	In.SinceLast = static_cast<float>(GetWorld()->GetTimeSeconds() - LastSidestepTime);
	In.Cooldown = SidestepCooldown;
	In.Chance = SidestepChance;
	In.Roll = Rng.FRand();
	In.MaxEdge = Actions[Step].MaxRange;
	if (ShouldSidestep(In) && StartAction(Step, TEXT("sidestepped your attack"), EBossPriority::CommittedAttack))
	{
		LastSidestepTime = GetWorld()->GetTimeSeconds();
	}
}

bool ABossCharacter::HasStepAction() const
{
	return Actions.ContainsByPredicate([](const FBossAction& A) { return A.bIsStep; });
}

TArray<FSoulStepChoice, TInlineAllocator<3>> ABossCharacter::StepChoices() const
{
	TArray<FSoulStepChoice, TInlineAllocator<3>> Clear;
	const ACharacter* P = Player();
	if (!P)
	{
		return Clear;
	}
	FSoulStepInputs In;
	In.Boss = GetActorLocation();
	In.Player = P->GetActorLocation();
	In.PlayerVelocity = P->GetVelocity();
	In.BossRadius = GetCapsuleComponent()->GetScaledCapsuleRadius();
	In.PlayerRadius = P->GetCapsuleComponent()->GetScaledCapsuleRadius();
	In.ArenaCentre = ArenaCentre;
	In.ArenaRadius = ArenaRadius;
	In.Distance = StepDistance;
	In.MinGap = StepMinGap;
	In.HugGap = StepHugGap;
	In.CirclingSpeed = StepCirclingSpeed;
	In.bPreferRight = bStepPreferRight;
	// Only paths his capsule can travel: nothing in the way (you, the wall, anything placed in the arena). The sweep is
	// lifted off the floor so the floor itself never counts.
	const float Half = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(In.BossRadius, FMath::Max(In.BossRadius, Half - 10.f));
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(SoulStep), false, this);
	const FVector Lift(0.f, 0.f, 10.f);
	for (const FSoulStepChoice& C : PlanSoulStep(In))
	{
		FHitResult Hit;
		if (!GetWorld()->SweepSingleByChannel(Hit, In.Boss + Lift, C.End + Lift, FQuat::Identity, ECC_Pawn, Shape, Params))
		{
			Clear.Add(C);
		}
	}
	return Clear;
}

void ABossCharacter::StartActionEffect(int32 Action)
{
	if (bActionEffectOn || !Actions.IsValidIndex(Action) || !Actions[Action].LastingEffect)
	{
		return;
	}
	bActionEffectOn = true;
	ActionFX = UGameplayStatics::SpawnEmitterAttached(Actions[Action].LastingEffect, GetMesh(), Actions[Action].LastingEffectSocket,
		FVector::ZeroVector, FRotator::ZeroRotator, EAttachLocation::SnapToTarget, false);
}

void ABossCharacter::EndActionEffect()
{
	if (ActionFX)
	{
		ActionFX->Deactivate(); // what's spawned fades on its own
		ActionFX = nullptr;
	}
	bActionEffectOn = false;
}

bool ABossCharacter::CanContinuePlan() const
{
	// The next planned step goes ahead unless a stagger is waiting for the safe point. A string's next move must also fit
	// right now (in range, roughly in front, the player not down), checked once when it would start.
	if (States.GetState() != EBossState::Attack || States.HasPendingSafePoint())
	{
		return false;
	}
	if (Plan.IsValidIndex(StepIndex + 1) && Plan[StepIndex + 1].bFirstOfAction && Player())
	{
		const FPlannedStep& Next = Plan[StepIndex + 1];
		if (!Director.IsValidNow(Next.Action, Perception(), true))
		{
			UE_LOG(LogBossTest, Log, TEXT("Sevarog: %s ends: %s doesn't fit at the chain point (%.1f m, %.0f deg)"),
				TEXT("the string"),
				*Actions[Next.Action].Name.ToString(), EdgeDistanceToPlayer() / 100.f, AngleToPlayer());
			return false;
		}
	}
	return true;
}

bool ABossCharacter::PunishTriggered() const
{
	const double Now = GetWorld()->GetTimeSeconds();
	int32 Recent = 0;
	for (const double T : PlayerHitTimes)
	{
		Recent += Now - T <= PunishWindow ? 1 : 0;
	}
	return Recent >= PunishHits;
}

float ABossCharacter::PhaseTransitionHealth() const
{
	return Combatant->State.Health.BaseMax * PhaseTransitionShare;
}

FHabitSnapshot ABossCharacter::CurrentHabits() const
{
	// What he believes your habits are: the analyzer's, or a test's fixed set.
	return bHabitOverride ? HabitOverride : Analyzer.GetSnapshot();
}

bool ABossCharacter::PunishReady() const
{
	return PunishTriggered() || CurrentHabits().Get(EBossHabit::Attacking) >= PunishHabit;
}

void ABossCharacter::ObservePlayer(float Dt)
{
	// What he can see of you, each frame. The analyzer uses it a moment late; it never sees a button press.
	const APlayerCharacter* P = Cast<APlayerCharacter>(Player());
	if (!P)
	{
		return;
	}
	const EPlayerState PS = P->GetActions().GetState();
	const float StateTime = P->GetActions().GetStateTime();
	const bool bRestarted = static_cast<uint8>(PS) != LastSeenState || StateTime < LastPlayerStateTime; // a chained dodge or hit
	const EBossState S = States.GetState();
	FPlayerObservation Obs;
	Obs.Dt = Dt;
	Obs.EdgeCm = EdgeDistanceToPlayer();
	const FVector To = P->GetActorLocation() - GetActorLocation();
	const FVector V = P->GetVelocity();
	Obs.ToPlayer = FVector2D(To.X, To.Y);
	Obs.PlayerVelocity = FVector2D(V.X, V.Y);
	Obs.bBossNeutral = S == EBossState::Evaluate || S == EBossState::Neutral || S == EBossState::Approach || S == EBossState::Circle
		|| S == EBossState::Reposition || S == EBossState::Turn || S == EBossState::Posture || S == EBossState::Reading;
	Obs.bDodgeStarted = PS == EPlayerState::Dodging && bRestarted;
	Obs.bAttackStarted = PS == EPlayerState::Attacking && bRestarted;
	Obs.bHealing = PS == EPlayerState::Healing;
	Obs.bLandedHit = bPlayerLandedHit;
	bPlayerLandedHit = false;
	LastSeenState = static_cast<uint8>(PS);
	LastPlayerStateTime = StateTime;
	Analyzer.Observe(Obs);

	// The heal answer: the moment he sees a heal, any movement ends and his next decision answers it.
	// His pause and his attacks carry on, so healing in a real opening stays safe.
	const bool bHealSeen = Analyzer.IsHealingSeen();
	if (bHealSeen && !bHealWasSeen && bAIEnabled && Actions.Num() > 0
		&& (S == EBossState::Approach || S == EBossState::Circle || S == EBossState::Reposition || S == EBossState::Turn))
	{
		States.Complete(EBossState::Evaluate, TEXT("a heal seen: he answers it"));
	}
	bHealWasSeen = bHealSeen;
}

void ABossCharacter::TickReading(float DeltaSeconds)
{
	FaceTarget(DeltaSeconds);
	if (States.GetStateTime() < ReadLength)
	{
		return;
	}
	// The counter, if it still fits; otherwise a fresh look (you moved while he was reading you).
	if (!PlayerDown() && Director.IsValidNow(ReadAction, Perception(true), false)
		&& StartAction(ReadAction, TEXT("after reading you: ") + ReadWhy, EBossPriority::CommittedAttack))
	{
		return;
	}
	States.Complete(EBossState::Evaluate, TEXT("the read no longer fits"));
}

void ABossCharacter::OnOwnDelivery(const FHitOutcome& Outcome, AActor* Victim, uint32 InstanceId)
{
	if (InstanceId == Swing.Instance && Swing.Outcome.IsEmpty())
	{
		Swing.Outcome = Outcome.Result == EHitResult::Hit ? TEXT("hit by the ring") : Outcome.Result == EHitResult::Dodged ? TEXT("the ring went through your i-frames") : TEXT("other");
	}
}

void ABossCharacter::OnOwnSweep(const FHitOutcome& Outcome, AActor* Victim, uint32 InstanceId)
{
	if (InstanceId == Swing.Instance && Swing.Outcome.IsEmpty())
	{
		Swing.Outcome = Outcome.Result == EHitResult::Hit ? TEXT("hit") : Outcome.Result == EHitResult::Blocked ? TEXT("blocked")
			: Outcome.Result == EHitResult::PerfectGuard ? TEXT("perfect guard") : Outcome.Result == EHitResult::Dodged ? TEXT("through your i-frames") : TEXT("other");
	}
	// Your guard broke and another hit was coming: he stops there instead of going on, so it can't land while you're
	// stunned. An action's first hit uses the action's guard-break recovery; any hit can carry its own stop version.
	const APlayerCharacter* P = Cast<APlayerCharacter>(Victim);
	if (Outcome.Result != EHitResult::Blocked || !P || P->GetActions().GetState() != EPlayerState::GuardBroken || !Plan.IsValidIndex(StepIndex + 1))
	{
		return;
	}
	UAttackDefinition* Stop = StepIndex == 0 && Actions.IsValidIndex(CurrentAction) ? Actions[CurrentAction].GuardBreakRecovery.Get() : nullptr;
	if (!Stop && Attacks->GetCurrent())
	{
		Stop = Attacks->GetCurrent()->StopVersion.Get();
	}
	if (Stop && Attacks->SwapRecovery(Stop))
	{
		Plan.SetNum(StepIndex + 1); // nothing after this hit
		const float Left = Attacks->GetTimeToFree();
		States.NextStep(TEXT("guard broken: he stops"), Left + 1.f);
	}
}

int32 ABossCharacter::AppendAction(TArray<FPlannedStep>& Into, int32 ActionIndex, float ChainIntoRecovery, int32 Forced, UAttackDefinition* Own, bool bOpens)
{
	const FBossAction& A = Actions[ActionIndex];
	if (A.Variants.Num() == 0)
	{
		return -1;
	}
	// A step picks where it goes now: the side is its version, and the spot goes to its lunge once the attack starts.
	if (A.bIsStep && !Own)
	{
		const TArray<FSoulStepChoice, TInlineAllocator<3>> Choices = StepChoices();
		if (Choices.Num() == 0)
		{
			UE_LOG(LogBossTest, Log, TEXT("Sevarog: %s has nowhere clear to go"), *A.Name.ToString());
			return -1; // before any roll, so a step that can't go never shifts his later rolls
		}
		const FSoulStepChoice* Choice = &Choices[0];
		for (const FSoulStepChoice& C : Choices)
		{
			if (static_cast<int32>(C.Side) == Forced)
			{
				Choice = &C; // tests and debugging can ask for a side, if it's clear
			}
		}
		Forced = static_cast<int32>(Choice->Side);
		PendingStepPoint = Choice->End;
	}
	// Its version is picked now, and its last step gets that version's random hold. A version that answers one of your
	// habits is more likely.
	auto Chance = [this](const FBossActionVariant& V) { return FMath::Max(0.f, V.Chance) * HabitScale(V.Counters.Mask(), CurrentHabits(), Director.GetTuning().HabitCaps); };
	float Total = 0.f;
	for (const FBossActionVariant& V : A.Variants)
	{
		Total += Chance(V);
	}
	float Roll = Rng.FRand() * Total;
	int32 Pick = A.Variants.Num() - 1;
	for (int32 i = 0; i < A.Variants.Num(); ++i)
	{
		Roll -= Chance(A.Variants[i]);
		if (Roll <= 0.f)
		{
			Pick = i;
			break;
		}
	}
	if (A.Variants.IsValidIndex(Forced))
	{
		Pick = Forced; // tests and debugging (the roll still ran, so later rolls don't shift)
	}
	const FBossActionVariant& V = A.Variants[Pick];
	const float Hold = V.HoldExtraMax > V.HoldExtraMin ? Rng.FRandRange(V.HoldExtraMin, V.HoldExtraMax) : V.HoldExtraMin;
	if (Own)
	{
		// A string link's own version of the action replaces the usual pick (the rolls above still ran, so later rolls don't shift).
		FPlannedStep& Step = Into.AddDefaulted_GetRef();
		Step.Attack = Own;
		Step.Action = ActionIndex;
		Step.Variant = Pick;
		Step.bFirstOfAction = true;
		Step.ChainIntoRecovery = ChainIntoRecovery;
		return Pick;
	}
	for (int32 s = 0; s < V.Steps.Num(); ++s)
	{
		FPlannedStep& Step = Into.AddDefaulted_GetRef();
		Step.Attack = s == 0 && bOpens && V.Opener ? V.Opener : V.Steps[s];
		Step.Action = ActionIndex;
		Step.Variant = Pick;
		Step.bFirstOfAction = s == 0;
		Step.ChainIntoRecovery = s == 0 ? ChainIntoRecovery : -1.f;
		Step.ExtraHold = s == V.Steps.Num() - 1 ? Hold : 0.f;
	}
	return Pick;
}

bool ABossCharacter::StartAction(int32 Index, const FString& Reason, EBossPriority Priority, int32 ForcedVariant)
{
	if (!Actions.IsValidIndex(Index) || Actions[Index].Variants.Num() == 0 || !FBossStateMachine::IsLegal(States.GetState(), EBossState::Attack))
	{
		return false; // checked before any roll, so a rejected request can't disturb the running action
	}
	// Lay out the action's steps. A string's later moves are picked at its chain points.
	TArray<FPlannedStep> NewPlan;
	const bool bStep = Actions[Index].bIsStep;
	const int32 Picked = AppendAction(NewPlan, Index, -1.f, ForcedVariant, nullptr, true);
	if (Picked < 0)
	{
		return false;
	}
	if (bStep && Actions[Index].Chains.Num() == 0)
	{
		return false; // a step never plays alone: with no string to go on into, it doesn't start
	}
	if (NewPlan.Num() == 0 || !NewPlan[0].Attack)
	{
		return false;
	}
	Plan = MoveTemp(NewPlan);
	PendingAttack = Plan[0].Attack;
	CurrentAction = Index;
	StringLength = 1;
	const float Timeout = Plan[0].Attack->GetTiming().Total() + Plan[0].ExtraHold + 1.f;
	const FString Label = FString::Printf(TEXT("%s: %s"), *Actions[Index].Name.ToString(), *Reason);
	bPendingStepPoint = bStep;
	if (!States.Request(EBossState::Attack, Priority, Label, Timeout))
	{
		bPendingStepPoint = false;
		PendingAttack = nullptr;
		Plan.Reset();
		CurrentAction = -1;
		return false;
	}
	if (bStep)
	{
		bStepPreferRight = !bStepPreferRight; // when neither side is better, he alternates
	}
	return true;
}

UAttackDefinition* ABossCharacter::ChooseChain(float& OutExtraHold, float& OutChainAt)
{
	// At the chain point of a string's latest move: go on with whatever fits right now, or stop. A waiting stagger stops
	// it, and so does a version that ends the move alone. With his AI off (a forced move) only a step goes on, since a
	// step alone means nothing, or a link a test asked for.
	OutChainAt = -1.f;
	if (States.GetState() != EBossState::Attack || States.HasPendingSafePoint() || !Actions.IsValidIndex(CurrentAction)
		|| (!bAIEnabled && !Actions[CurrentAction].bIsStep && ForcedLink.IsNone()))
	{
		return nullptr;
	}
	const FBossAction& From = Actions[CurrentAction];
	const int32 Variant = Plan.IsValidIndex(StepIndex) ? Plan[StepIndex].Variant : -1;
	int32 Link = -1;
	EBossChainStop Stop = EBossChainStop::NothingFits;
	const FBossPerception Sees = Perception(true);
	int32 Next = From.Variants.IsValidIndex(Variant) && From.Variants[Variant].bEndsAlone ? -1
		: Director.PickChain(CurrentAction, StringLength, Sees, Rng, &Link, &Stop);
	if (!ForcedLink.IsNone())
	{
		// A test asked for this link: it goes on into it if it fits right now, whatever the roll.
		Link = From.Chains.IndexOfByPredicate([this](const FBossChainLink& L) { return L.Action == ForcedLink; });
		const int32 To = From.Chains.IsValidIndex(Link) ? Actions.IndexOfByPredicate([this](const FBossAction& A) { return A.Name == ForcedLink; }) : INDEX_NONE;
		Next = To != INDEX_NONE && Director.IsValidNow(To, Perception(true), true) ? To : -1;
		ForcedLink = NAME_None;
	}
	if (!Actions.IsValidIndex(Next))
	{
		UE_LOG(LogBossTest, Log, TEXT("Sevarog: the string ends after %d moves, on %s (you %.0f cm, %.0f deg): %s"), StringLength, *From.Name.ToString(),
			Sees.EdgeCm, Sees.AngleDeg, Stop == EBossChainStop::Roll ? TEXT("his roll") : Stop == EBossChainStop::NotSeenYet ? TEXT("not seen yet") : TEXT("nothing fits"));
		bVolleyAtStringEnd = true; // backed off as it ends: at his next decision a soul may follow you
		return nullptr;
	}
	const FBossChainLink* Chosen = From.Chains.IsValidIndex(Link) ? &From.Chains[Link] : nullptr;
	const int32 First = Plan.Num();
	if (AppendAction(Plan, Next, -1.f, -1, Chosen ? Chosen->Attack.Get() : nullptr) < 0 || !Plan.IsValidIndex(First) || !Plan[First].Attack)
	{
		Plan.SetNum(First);
		return nullptr;
	}
	Plan[First].bChained = true;
	if (Actions[Next].bIsStep)
	{
		bPendingStepPoint = true; // its spot goes to the lunge once it starts
		bStepPreferRight = !bStepPreferRight;
	}
	++StringLength;
	OutExtraHold = Plan[First].ExtraHold;
	if (Chosen && Chosen->At > ChainDecisionAt(CurrentAction))
	{
		OutChainAt = Chosen->At; // this link starts a little later in the recovery
	}
	UE_LOG(LogBossTest, Log, TEXT("Sevarog: the string goes on, %s into %s (move %d)"), *From.Name.ToString(), *Actions[Next].Name.ToString(), StringLength);
	return Plan[First].Attack;
}

float ABossCharacter::ChainDecisionAt(int32 Action) const
{
	// At the move's chain point, or sooner if one of its links starts sooner.
	if (!Actions.IsValidIndex(Action))
	{
		return 0.f;
	}
	float At = Actions[Action].ChainAt;
	for (const FBossChainLink& L : Actions[Action].Chains)
	{
		At = L.At >= 0.f ? FMath::Min(At, L.At) : At;
	}
	return FMath::Max(0.f, At);
}

void ABossCharacter::QueueAfterStep()
{
	if (Plan.IsValidIndex(StepIndex + 1))
	{
		const FPlannedStep& Next = Plan[StepIndex + 1];
		if (Next.ChainIntoRecovery >= 0.f)
		{
			Attacks->QueueNextAt(Next.Attack, Next.ExtraHold, Next.ChainIntoRecovery);
		}
		else
		{
			Attacks->QueueNext(Next.Attack, Next.ExtraHold);
		}
	}
	else if (Actions.IsValidIndex(CurrentAction) && Actions[CurrentAction].Chains.Num() > 0)
	{
		Attacks->QueueDecisionAt(ChainDecisionAt(CurrentAction)); // the action's last step: the string goes on, or not, there
	}
}

int32 ABossCharacter::ReleaseSoulsNow(int32 Count)
{
	return Player() ? Delivery->ReleaseSouls(Count, Player(), 0.5f) : 0;
}

void ABossCharacter::TrackSouls()
{
	// New souls he holds a while before letting any go, so you see him carry them. Once he's nearly out, a clock starts:
	// he can only summon more when it has run for SoulRecastDelay (the director's SummonAfterLow).
	const double Now = GetWorld()->GetTimeSeconds();
	const int32 Ready = Delivery->GetReadySouls();
	if (Ready > LastReadySouls)
	{
		const float Hold = VolleyRng.FRandRange(SoulHoldMin, FMath::Max(SoulHoldMin, SoulHoldMax));
		NextVolleyTime = FMath::Max(NextVolleyTime, Now + Hold);
		UE_LOG(LogBossTest, Log, TEXT("Sevarog: %d souls are his, held %.1f s before any go"), Ready, Hold);
	}
	LastReadySouls = Ready;
	if (Ready >= Director.GetTuning().SummonBelow)
	{
		SoulsLowSince = -1.0;
	}
	else if (SoulsLowSince < 0.0)
	{
		SoulsLowSince = Now;
	}
}

float ABossCharacter::GetSoulsLowFor() const
{
	return SoulsLowSince < 0.0 ? 0.f : static_cast<float>(GetWorld()->GetTimeSeconds() - SoulsLowSince);
}

int32 ABossCharacter::PlanVolley(bool bStringEnd, float& OutGapRoll)
{
	ACharacter* You = Player();
	const double Now = GetWorld()->GetTimeSeconds();
	if (!bAIEnabled || !You || PlayerIsDead() || Now < NextVolleyTime || Delivery->GetReadySouls() <= 0)
	{
		return 0; // nothing to roll
	}
	FSoulVolleyInputs In;
	In.Ready = Delivery->GetReadySouls();
	In.Band = Director.GetBand();
	In.bStringEnd = bStringEnd;
	In.bPlayerDown = PlayerDown();
	In.Arrival = FMath::Max(0.f, Delivery->GetSoulArrival(You));
	In.SinceOwnHit = static_cast<float>(Now - LastOwnHitTime);
	In.HitGap = Director.GetTuning().SoulHitGap;
	In.Chances = { SoulVolleyChances.Close, SoulVolleyChances.Medium, SoulVolleyChances.Far, SoulVolleyChances.Extreme };
	In.HabitScale = HabitScale(static_cast<uint8>(HabitBit(EBossHabit::Disengaged) | HabitBit(EBossHabit::HealingAtRange)),
		CurrentHabits(), Director.GetTuning().HabitCaps);
	In.PairChance = SoulPairChance;
	In.Roll = VolleyRng.FRand();
	In.PairRoll = VolleyRng.FRand();
	OutGapRoll = VolleyRng.FRand();
	return PlanSoulVolley(In);
}

bool ABossCharacter::TryOrbShot()
{
	const bool bStringEnd = bVolleyAtStringEnd;
	bVolleyAtStringEnd = false;
	if (!Actions.IsValidIndex(OrbShotAction))
	{
		return false; // no orb shot in his data: his souls stay with him
	}
	float GapRoll = 0.f;
	const int32 Count = PlanVolley(bStringEnd, GapRoll);
	if (Count <= 0)
	{
		return false;
	}
	const TCHAR* When = bStringEnd ? TEXT("as a string ends") : TEXT("deciding");
	const int32 Sent = SendSouls(Count, GapRoll, FString::Printf(TEXT("sending %d soul%s (%s)"), Count, Count == 1 ? TEXT("") : TEXT("s"), When));
	if (Sent <= 0)
	{
		return false;
	}
	NextVolleyTime = GetWorld()->GetTimeSeconds() + VolleyRng.FRandRange(SoulVolleyCooldownMin, FMath::Max(SoulVolleyCooldownMin, SoulVolleyCooldownMax));
	UE_LOG(LogBossTest, Log, TEXT("Sevarog: SOULS %d let go (%s, %.1f m away, by the orb shot)"), Sent, When, EdgeDistanceToPlayer() / 100.f);
	return true;
}

int32 ABossCharacter::SendSouls(int32 Count, float GapRoll, const FString& Why)
{
	ACharacter* You = Player();
	if (!You || !Actions.IsValidIndex(OrbShotAction) || Actions[OrbShotAction].Variants.Num() == 0 || Actions[OrbShotAction].Variants[0].Steps.Num() == 0)
	{
		return 0;
	}
	const UAttackDefinition* Point = Actions[OrbShotAction].Variants[0].Steps[0];
	if (!Point || !StartAction(OrbShotAction, Why))
	{
		return 0;
	}
	// The souls fly as he points: the first leaves as the windup ends, brightening all through it.
	return Delivery->ReleaseSouls(Count, You, GapRoll, Point->GetTiming().Windup);
}

int32 ABossCharacter::SendSoulsNow(int32 Count)
{
	return SendSouls(Count, 0.5f, TEXT("sending souls (a test)"));
}

void ABossCharacter::OnStepStarted(const UAttackDefinition* Step, uint32 InstanceId)
{
	// The attack component already started the step; the machine treats it as a fresh commitment.
	++StepIndex;
	const FPlannedStep* Planned = Plan.IsValidIndex(StepIndex) ? &Plan[StepIndex] : nullptr;
	const float Timeout = Step ? Step->GetTiming().Total() + (Planned ? Planned->ExtraHold : 0.f) + 1.f : -1.f;
	if (!States.NextStep(FString::Printf(TEXT("next step: %s"), Step ? *Step->GetName() : TEXT("?")), Timeout))
	{
		return; // a pending request played instead; leaving the attack state stops the step
	}
	bRecoveringSent = false;
	if (Planned && Planned->bFirstOfAction)
	{
		Director.NoteStepStarted(Planned->Action); // its cooldown starts when it really plays
		MetMoves.Add(Actions[Planned->Action].Name);
		if (Planned->bChained)
		{
			Director.NoteChained(Planned->Action);
		}
		CurrentAction = Planned->Action;
		EndActionEffect();
		StartActionEffect(CurrentAction);
	}
	if (bPendingStepPoint)
	{
		Attacks->SetLungePoint(PendingStepPoint); // a step a string went on into: its spot was picked with it
		bPendingStepPoint = false;
	}
	QueueAfterStep();
}

void ABossCharacter::ClearCombat()
{
	Delivery->ClearAll();
	Attacks->ClearEffects();
	EndActionEffect();
	StepAfterimages.HideAll();
	bPendingStepPoint = false;
	Combatant->State.Cast.Close();
	bCastOpen = false;
}
