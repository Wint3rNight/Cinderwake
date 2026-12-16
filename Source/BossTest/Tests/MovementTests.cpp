// How Feng Mao's and Sevarog's movement numbers fit together (Docs/tools/movement_study.py works through them with the
// real-game references): the dodge's rhythm and distance, the run against his glide and chase, the legs keeping pace,
// his tracking against you running round him, the leads on his dashes and Soul Mark, which swings press in on a runner,
// and how his souls home. Change one number and these say what it broke.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Boss/BehaviourAnalyzer.h"
#include "Boss/BossCharacter.h"
#include "Boss/BossDirector.h"
#include "Combat/AttackDefinition.h"
#include "Combat/AttackTimeline.h"
#include "Components/CapsuleComponent.h"
#include "Player/DodgeProfile.h"
#include "Player/LegsRate.h"
#include "Player/PlayerCharacter.h"

namespace
{
	constexpr EAutomationTestFlags MovementTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	// How far your blade surely reaches past your body in a dodge attack. probe_blade_reach.py measured 2.5-4.3 m
	// forward of your centre; 1 m keeps the check on the safe side.
	constexpr float BladeReach = 100.f;

	// How far his hammer reaches past his body when a swing lands, about: each swing's AI range less its lunge.
	constexpr float HammerReach = 250.f;

	// A player 1.5 m from him starts running straight away 0.25 s into a swing's windup (a human's reaction to its tell).
	// He glides after them until the lunge if the swing presses in (accelerating up to Glide), then lunges toward where
	// they'll be. Returns the edge gap when the hit lands (Docs/tools/press_sim.py does the same).
	// StartGap and React can be changed: someone already running when the swing starts has no reaction time.
	float RunnerGapAtHit(const UAttackDefinition& A, float Run, float Glide, float Accel, float PressSlack, float StartGap = 150.f, float React = 0.25f)
	{
		if (A.PressSpeed > 0.f)
		{
			Glide = A.PressSpeed; // this swing chases at its own speed
		}
		const FAttackTiming T = A.GetTiming();
		const FLungeWindow Lunge = LungeWindow(T, A.LungeStartsBeforeActive, A.LungeEndsIntoActive);
		const float Dt = 1.f / 240.f;
		float Gap = StartGap, Speed = 0.f;
		for (float Time = 0.f; Time < Lunge.Start; Time += Dt)
		{
			const float Away = Time >= React ? Run : 0.f;
			const float Closing = FMath::Max(0.f, Speed - Away); // his braking slide, counted against you running
			const bool bPress = A.bPressesIn && Gap - Closing * Closing / (2.f * Accel) > A.LungeStopDistance + PressSlack;
			Speed = bPress ? FMath::Min(Glide, Speed + Accel * Dt) : FMath::Max(0.f, Speed - Accel * Dt);
			Gap += (Away - Speed) * Dt;
		}
		const float Lead = A.LungeAim == ELungeAim::Intercept ? FMath::Min(Run * Lunge.Duration, A.InterceptLeadMax) : 0.f;
		const float Lunged = FMath::Clamp(Gap + Lead - A.LungeStopDistance, 0.f, A.LungeCap);
		return Gap + Run * Lunge.Duration - Lunged;
	}

	// The same runner against a slam's shockwave: it starts where the hammer lands and grows out to its reach while they
	// keep running. True if its edge catches them before it's spent.
	bool RingCatchesRunner(const UAttackDefinition& A, float Run, float GapAtHit, float Radii, float YourRadius)
	{
		const FAttackTiming T = A.GetTiming();
		const FLungeWindow Lunge = LungeWindow(T, A.LungeStartsBeforeActive, A.LungeEndsIntoActive);
		const float LaunchAt = T.Windup + T.Active * (A.DeliveryClipAt - T.ClipActiveStart) / FMath::Max(T.ClipActiveEnd - T.ClipActiveStart, 0.001f);
		const float Ahead = GapAtHit + Run * FMath::Max(0.f, LaunchAt - Lunge.Start - Lunge.Duration) + Radii - A.RingCentreOffset.X;
		for (float Since = 0.f; Since * A.DeliverySpeed <= A.DeliveryReach; Since += 1.f / 240.f)
		{
			if (Since * A.DeliverySpeed >= FVector2D(Ahead + Run * Since, A.RingCentreOffset.Y).Size() - YourRadius)
			{
				return true;
			}
		}
		return false;
	}

	// One phase's attacks: every version of every action, and the versions its strings' links carry.
	TArray<const UAttackDefinition*> PhaseAttacks(const TArray<FBossAction>& Actions)
	{
		TArray<const UAttackDefinition*> Out;
		for (const FBossAction& Action : Actions)
		{
			for (const FBossActionVariant& Variant : Action.Variants)
			{
				for (const UAttackDefinition* Step : Variant.Steps)
				{
					if (Step)
					{
						Out.AddUnique(Step);
					}
				}
			}
			for (const FBossChainLink& Link : Action.Chains)
			{
				if (Link.Attack)
				{
					Out.AddUnique(Link.Attack);
				}
			}
		}
		return Out;
	}

	template <typename T>
	const T* Defaults(const TCHAR* Path)
	{
		const UClass* Class = LoadClass<T>(nullptr, Path);
		return Class ? Class->GetDefaultObject<T>() : nullptr;
	}

	// Your edge-to-edge distance to him after dodging Travelled cm at Degrees off the line straight at him.
	float EdgeAfterDodge(float StartEdge, float Travelled, float Degrees, float Radii)
	{
		const float Centre = StartEdge + Radii;
		const float A = FMath::DegreesToRadians(Degrees);
		return FMath::Sqrt(FMath::Square(Centre - Travelled * FMath::Cos(A)) + FMath::Square(Travelled * FMath::Sin(A))) - Radii;
	}

	// Every attack he can use, phase one and two, including the versions his strings' links carry.
	TArray<const UAttackDefinition*> AllHisAttacks(const ABossCharacter* Him)
	{
		TArray<const UAttackDefinition*> Out = PhaseAttacks(Him->Actions);
		for (const UAttackDefinition* A : PhaseAttacks(Him->PhaseTwoActions))
		{
			Out.AddUnique(A);
		}
		return Out;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLegsRateMatchesSpeed, "BossTest.Player.LegsRate", MovementTestFlags)
bool FLegsRateMatchesSpeed::RunTest(const FString& Parameters)
{
	// The walk and jog play at his real speed divided by the speed the blend space's legs move at.
	const FLegClips Legs;
	TestEqual(TEXT("standing: normal speed"), Legs.Rate(0.f), 1.f);
	TestEqual(TEXT("the pure walk at 1.5 m/s plays slower (its feet move at 2.18 m/s)"), Legs.Rate(150.f), 150.f / 218.f, 0.001f);
	TestEqual(TEXT("the pure jog at 3.6 m/s"), Legs.Rate(360.f), 360.f / 380.f, 0.001f);
	TestEqual(TEXT("a 4.8 m/s run plays the jog 1.26x"), Legs.Rate(480.f), 480.f / 380.f, 0.001f);
	TestEqual(TEXT("halfway between the walk and the jog, the legs move at the blend's speed"), Legs.ClipSpeedAt(255.f), 299.f, 0.5f);
	TestEqual(TEXT("never faster than 1.35x"), Legs.Rate(1000.f), 1.35f);
	TestEqual(TEXT("never slower than 0.6x"), Legs.Rate(40.f), 0.6f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovementRelations, "BossTest.Data.MovementRelations", MovementTestFlags)
bool FMovementRelations::RunTest(const FString& Parameters)
{
	const APlayerCharacter* You = Defaults<APlayerCharacter>(TEXT("/Game/BossTest/BP_FengMao.BP_FengMao_C"));
	const ABossCharacter* Him = Defaults<ABossCharacter>(TEXT("/Game/BossTest/BP_Sevarog.BP_Sevarog_C"));
	if (!TestNotNull(TEXT("BP_FengMao"), You) || !TestNotNull(TEXT("BP_Sevarog"), Him))
	{
		return false;
	}
	const FPlayerTuning& R = You->Rules;

	// The dodge's rhythm: mashing it leaves you invulnerable most of the time but not all of it (Dark Souls 3: 0.43 s of
	// every 0.70 s, 62%). His hits are spaced from the second dodge (BossTest.Data.BossCombos and friends).
	const float Share = R.DodgeIFrames / R.ReDodgeAt;
	TestTrue(FString::Printf(TEXT("mashing dodge: invulnerable %.0f%% of the time (50 to 65)"), Share * 100.f), Share >= 0.5f && Share <= 0.65f);

	// Its distance: about an Elden Ring medium roll's while invulnerable (3.2 m in its 0.43 s), and at the steering point
	// it moves at the run's speed, so the stick takes over without a jerk.
	const FDodgeProfile Dodge = FDodgeProfile::Make(You->DodgeDistance, R.DodgeDuration, You->DodgeEarlyDistance, You->DodgeEarlyTime);
	TestTrue(FString::Printf(TEXT("the dodge covers %.2f m while invulnerable (at least 2.9)"), Dodge.DistanceAt(R.DodgeIFrames) / 100.f),
		Dodge.DistanceAt(R.DodgeIFrames) >= 290.f);
	const float Handover = Dodge.SpeedAt(R.DodgeSteerAt);
	TestTrue(FString::Printf(TEXT("steering takes over at %.1f m/s; the run is %.1f m/s (within 10%%)"), Handover / 100.f, You->RunSpeed / 100.f),
		FMath::Abs(Handover - You->RunSpeed) <= 0.1f * You->RunSpeed);

	// A dodge attack still reaches him after a dodge past his side (60 deg off straight at him) from anywhere in his
	// Close band: the lunge closes the gap and the blade covers the rest.
	const float Radii = You->GetCapsuleComponent()->GetUnscaledCapsuleRadius() + Him->GetCapsuleComponent()->GetUnscaledCapsuleRadius() * Him->BossScale;
	const FBossDirectorTuning Bands;
	const float Travelled = Dodge.DistanceAt(R.DodgeAttackFrom);
	float Worst = 0.f;
	for (const float Start : { 50.f, Bands.CloseMax * 0.5f, Bands.CloseMax })
	{
		Worst = FMath::Max(Worst, EdgeAfterDodge(Start, Travelled, 60.f, Radii));
	}
	const UAttackDefinition* DodgeAttacks[] = { You->DodgeLightAttacks.Num() > 0 ? You->DodgeLightAttacks[0].Get() : nullptr, You->DodgeHeavyAttack.Get() };
	for (const UAttackDefinition* A : DodgeAttacks)
	{
		if (TestNotNull(TEXT("a dodge attack"), A))
		{
			TestTrue(FString::Printf(TEXT("%s reaches %.2f m; after the dodge you're at most %.2f m from him"), *A->GetName(), (A->LungeCap + BladeReach) / 100.f, Worst / 100.f),
				Worst <= A->LungeCap + BladeReach);
		}
	}

	// His legs keep pace at every speed he moves at.
	FLegClips Legs;
	Legs.WalkClipSpeed = You->WalkClipSpeed;
	Legs.JogClipSpeed = You->JogClipSpeed;
	TestTrue(FString::Printf(TEXT("the run plays the jog at %.2fx (at most %.2f)"), You->RunSpeed / Legs.ClipSpeedAt(You->RunSpeed), Legs.MaxRate),
		You->RunSpeed / Legs.ClipSpeedAt(You->RunSpeed) <= Legs.MaxRate);
	TestTrue(FString::Printf(TEXT("the heal walk plays the walk at %.2fx (at least %.2f)"), You->HealWalkSpeed / Legs.ClipSpeedAt(You->HealWalkSpeed), Legs.MinRate),
		You->HealWalkSpeed / Legs.ClipSpeedAt(You->HealWalkSpeed) >= Legs.MinRate);
	TestTrue(FString::Printf(TEXT("strafing sideways plays the jog at %.2fx"), You->StrafeSideSpeed / You->JogClipSpeed),
		You->StrafeSideSpeed / You->JogClipSpeed >= 0.75f && You->StrafeSideSpeed / You->JogClipSpeed <= Legs.MaxRate);
	TestTrue(FString::Printf(TEXT("the sprint plays its clip at %.2fx (0.9 to 1.15)"), You->SprintSpeed / You->SprintClipSpeed),
		You->SprintSpeed / You->SprintClipSpeed >= 0.9f && You->SprintSpeed / You->SprintClipSpeed <= 1.15f);

	// His speeds against yours: in phase one you outrun his glide and outsprint his chase; in phase two only a sprint
	// gets away.
	TestTrue(FString::Printf(TEXT("phase one: his glide %.1f < your run %.1f m/s"), Him->GlideSpeed / 100.f, You->RunSpeed / 100.f), Him->GlideSpeed < You->RunSpeed);
	TestTrue(FString::Printf(TEXT("phase one: your run %.1f < his chase %.1f < your sprint %.1f m/s"), You->RunSpeed / 100.f, Him->PursuitSpeed / 100.f, You->SprintSpeed / 100.f),
		You->RunSpeed < Him->PursuitSpeed && Him->PursuitSpeed < You->SprintSpeed);
	TestTrue(FString::Printf(TEXT("phase two: your run %.1f < his glide %.1f < his chase %.1f < your sprint %.1f m/s"), You->RunSpeed / 100.f,
		Him->PhaseTwoGlideSpeed / 100.f, Him->PhaseTwoPursuitSpeed / 100.f, You->SprintSpeed / 100.f),
		You->RunSpeed < Him->PhaseTwoGlideSpeed && Him->PhaseTwoGlideSpeed < Him->PhaseTwoPursuitSpeed && Him->PhaseTwoPursuitSpeed < You->SprintSpeed);

	// Running round him up close doesn't beat his turning or any swing's tracking.
	const float Circling = FMath::RadiansToDegrees(You->RunSpeed / (Bands.CloseMax * 0.5f + Radii));
	TestTrue(FString::Printf(TEXT("he turns %.0f / %.0f deg/s; you run round him at %.0f"), Him->TurnRate, Him->PhaseTwoTurnRate, Circling),
		Him->TurnRate > Circling && Him->PhaseTwoTurnRate > Circling);
	for (const UAttackDefinition* A : AllHisAttacks(Him))
	{
		if (!A->SocketStart.IsNone() && A->TrackingRate > 0.f)
		{
			TestTrue(FString::Printf(TEXT("%s turns %.0f deg/s; you run round him at %.0f"), *A->GetName(), A->TrackingRate, Circling), A->TrackingRate >= Circling - 1.f);
		}
		if (A->LungeAim == ELungeAim::Intercept)
		{
			// His dashes aim where a runner will be when they end.
			const float Covered = You->RunSpeed * A->GetTiming().Active;
			TestTrue(FString::Printf(TEXT("%s leads up to %.2f m; a runner covers %.2f m during it"), *A->GetName(), A->InterceptLeadMax / 100.f, Covered / 100.f),
				A->InterceptLeadMax >= Covered - 0.5f);
		}
	}

	// Swings that press in catch someone who just runs away from the windup; the planted ones can be outrun, and each
	// phase keeps some of those (Iudex Gundyr's split: phase one mostly planted, phase two pressing). A sprint still
	// gets away from either.
	struct FPhase { const TCHAR* Name; TArray<const UAttackDefinition*> Attacks; float Glide; float Accel; int32 MinPlanted; int32 MinPressing; };
	const FPhase Phases[] = {
		{ TEXT("phase one"), PhaseAttacks(Him->Actions), Him->GlideSpeed, Him->GlideAcceleration, 3, 3 },
		// Phase two is ruthless: every swing presses in. Its one move you beat by getting out is Soul Eruption, a burst.
		{ TEXT("phase two"), PhaseAttacks(Him->PhaseTwoActions), Him->PhaseTwoGlideSpeed, Him->PhaseTwoGlideAcceleration, 0, 3 },
	};
	for (const FPhase& Ph : Phases)
	{
		int32 Planted = 0, Pressing = 0;
		for (const UAttackDefinition* A : Ph.Attacks)
		{
			if (A->SocketStart.IsNone() || A->LungeCap <= 0.f)
			{
				continue; // not a swing
			}
			const float Gap = RunnerGapAtHit(*A, You->RunSpeed, Ph.Glide, Ph.Accel, Him->PressSlack);
			if (A->bPressesIn)
			{
				++Pressing;
				TestTrue(FString::Printf(TEXT("%s: %s presses in; a runner is %.1f m off when it lands (it reaches %.1f)"), Ph.Name, *A->GetName(), Gap / 100.f, HammerReach / 100.f),
					Gap <= HammerReach);
				const float Sprinter = RunnerGapAtHit(*A, You->SprintSpeed, Ph.Glide, Ph.Accel, Him->PressSlack);
				TestTrue(FString::Printf(TEXT("%s: %s: a sprinter is %.1f m off, out of reach"), Ph.Name, *A->GetName(), Sprinter / 100.f),
					Sprinter > HammerReach || A->GetTiming().Windup < 0.6f);
			}
			else if (A->GetTiming().Windup >= 0.6f) // quicker ones (the dash swings, Combo E's sweep) are a different question
			{
				++Planted;
				TestTrue(FString::Printf(TEXT("%s: %s is planted; a runner is %.1f m off when it lands, out of reach"), Ph.Name, *A->GetName(), Gap / 100.f),
					Gap > HammerReach);
			}
		}
		TestTrue(FString::Printf(TEXT("%s keeps %d swings you can outrun (at least %d)"), Ph.Name, Planted, Ph.MinPlanted), Planted >= Ph.MinPlanted);
		TestTrue(FString::Printf(TEXT("%s has %d swings that press in (at least %d)"), Ph.Name, Pressing, Ph.MinPressing), Pressing >= Ph.MinPressing);
	}

	// Judgment Slam's ring is there to be dodged: walking back out of it doesn't work from anywhere near him, even for
	// someone already running when he starts. A sprint still gets away.
	const UAttackDefinition* Slam = LoadObject<UAttackDefinition>(nullptr, TEXT("/Game/BossTest/Attacks/Boss/DA_JudgmentSlam.DA_JudgmentSlam"));
	if (TestNotNull(TEXT("DA_JudgmentSlam"), Slam))
	{
		const float YourRadius = You->GetCapsuleComponent()->GetUnscaledCapsuleRadius();
		for (const float From : { 50.f, 150.f, 250.f, 330.f, 400.f, 450.f })
		{
			const float Running = RunnerGapAtHit(*Slam, You->RunSpeed, Him->GlideSpeed, Him->GlideAcceleration, Him->PressSlack, From, 0.f);
			TestTrue(FString::Printf(TEXT("Judgment Slam: already running from %.1f m, you're %.1f m off when it lands, and the hammer or the ring catches you"), From / 100.f, Running / 100.f),
				Running <= HammerReach || RingCatchesRunner(*Slam, You->RunSpeed, Running, Radii, YourRadius));
			const float Sprinting = RunnerGapAtHit(*Slam, You->SprintSpeed, Him->GlideSpeed, Him->GlideAcceleration, Him->PressSlack, From);
			TestTrue(FString::Printf(TEXT("Judgment Slam: sprinting at its tell from %.1f m, you're %.1f m off and out of both"), From / 100.f, Sprinting / 100.f),
				Sprinting > HammerReach && !RingCatchesRunner(*Slam, You->SprintSpeed, Sprinting, Radii, YourRadius));
		}
	}

	// Soul Mark aims far enough ahead to meet a sideways sprinter at its full range.
	const UAttackDefinition* Mark = LoadObject<UAttackDefinition>(nullptr, TEXT("/Game/BossTest/Attacks/Boss/DA_SoulMark.DA_SoulMark"));
	if (TestNotNull(TEXT("DA_SoulMark"), Mark))
	{
		const float Sprinted = You->SprintSpeed * Mark->Range / Mark->DeliverySpeed;
		TestTrue(FString::Printf(TEXT("Soul Mark leads up to %.2f m; a sprinter covers %.2f m while it flies %.0f m"), Mark->DeliveryLeadMax / 100.f, Sprinted / 100.f, Mark->Range / 100.f),
			Mark->DeliveryLeadMax >= Sprinted);
	}

	// Harvested Souls fly faster than you sprint, turn fast enough to follow a sideways sprinter right up to where they
	// commit, then fly straight for less than a dodge's invulnerability (so a dodge there beats them) yet not quicker than
	// you can react, and they fly further than the arena is wide, so running can't outlast them.
	const UAttackDefinition* Souls = LoadObject<UAttackDefinition>(nullptr, TEXT("/Game/BossTest/Attacks/Boss/DA_HarvestedSouls.DA_HarvestedSouls"));
	if (TestNotNull(TEXT("DA_HarvestedSouls"), Souls))
	{
		TestTrue(FString::Printf(TEXT("souls fly at %.1f m/s, faster than your %.1f m/s sprint"), Souls->DeliverySpeed / 100.f, You->SprintSpeed / 100.f),
			Souls->DeliverySpeed > You->SprintSpeed);
		const float Straight = (Souls->SoulCommitDistance - Souls->DeliveryRadius - You->GetCapsuleComponent()->GetScaledCapsuleRadius()) / Souls->DeliverySpeed;
		TestTrue(FString::Printf(TEXT("its straight last stretch takes %.2f s: inside a dodge's %.2f s, and 0.10 s or more"), Straight, R.DodgeIFrames),
			Straight <= R.DodgeIFrames && Straight >= 0.10f);
		const float Crossing = FMath::RadiansToDegrees(You->SprintSpeed / Souls->SoulCommitDistance);
		TestTrue(FString::Printf(TEXT("a soul turns %.0f deg/s; a sideways sprinter %.1f m away crosses its view at %.0f deg/s"), Souls->SoulHomingRate,
			Souls->SoulCommitDistance / 100.f, Crossing), Souls->SoulHomingRate >= Crossing);
		TestTrue(FString::Printf(TEXT("souls fly %.0f m; the arena is %.0f m across"), Souls->DeliveryReach / 100.f, 2.f * Him->ArenaRadius / 100.f),
			Souls->DeliveryReach >= 2.f * Him->ArenaRadius);
	}

	// One dodge back after a hit isn't hit-and-run; it takes backing off further than that.
	TestTrue(FString::Printf(TEXT("hit-and-run needs %.1f m; a dodge is %.1f m"), FAnalyzerTuning().HitRunDistance / 100.f, You->DodgeDistance / 100.f),
		FAnalyzerTuning().HitRunDistance > You->DodgeDistance);
	return true;
}

#endif
