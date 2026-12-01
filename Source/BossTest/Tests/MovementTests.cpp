// How Feng Mao's and Sevarog's movement numbers fit together (Docs/tools/movement_study.py works through them with the
// real-game references): the dodge's rhythm and distance, the run against his glide and chase, the legs keeping pace,
// his tracking against you running round him, and the leads on his dashes and Soul Mark. Change one number and these
// say what it broke.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Boss/BehaviourAnalyzer.h"
#include "Boss/BossCharacter.h"
#include "Boss/BossDirector.h"
#include "Combat/AttackDefinition.h"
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

	// Every attack he can use, phase one and two, including the versions combos carry.
	TArray<const UAttackDefinition*> AllHisAttacks(const ABossCharacter* Him)
	{
		TArray<const UAttackDefinition*> Out;
		for (const TArray<FBossAction>* List : { &Him->Actions, &Him->PhaseTwoActions })
		{
			for (const FBossAction& Action : *List)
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
			}
		}
		for (const TArray<FBossCombo>* List : { &Him->Combos, &Him->PhaseTwoCombos })
		{
			for (const FBossCombo& Combo : *List)
			{
				for (const FBossComboLink& Link : Combo.FollowUps)
				{
					if (Link.Attack)
					{
						Out.AddUnique(Link.Attack);
					}
				}
			}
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
		if (!A->SocketStart.IsNone() && A->TrackingRate > 0.f && A->LungeAim == ELungeAim::Facing)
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

	// Soul Mark aims far enough ahead to meet a sideways sprinter at its full range.
	const UAttackDefinition* Mark = LoadObject<UAttackDefinition>(nullptr, TEXT("/Game/BossTest/Attacks/Boss/DA_SoulMark.DA_SoulMark"));
	if (TestNotNull(TEXT("DA_SoulMark"), Mark))
	{
		const float Sprinted = You->SprintSpeed * Mark->Range / Mark->DeliverySpeed;
		TestTrue(FString::Printf(TEXT("Soul Mark leads up to %.2f m; a sprinter covers %.2f m while it flies %.0f m"), Mark->DeliveryLeadMax / 100.f, Sprinted / 100.f, Mark->Range / 100.f),
			Mark->DeliveryLeadMax >= Sprinted);
	}

	// One dodge back after a hit isn't hit-and-run; it takes backing off further than that.
	TestTrue(FString::Printf(TEXT("hit-and-run needs %.1f m; a dodge is %.1f m"), FAnalyzerTuning().HitRunDistance / 100.f, You->DodgeDistance / 100.f),
		FAnalyzerTuning().HitRunDistance > You->DodgeDistance);
	return true;
}

#endif
