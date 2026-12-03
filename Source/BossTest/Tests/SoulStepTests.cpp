// Soul Step: where his burst to the side takes him.
#include "Misc/AutomationTest.h"
#include "Boss/SoulStep.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr EAutomationTestFlags SoulStepTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	// He stands at the origin; you stand Ahead cm in front of him along +X (his right is +Y).
	FSoulStepInputs Facing(float Ahead)
	{
		FSoulStepInputs In;
		In.Boss = FVector(0.f, 0.f, 100.f);
		In.Player = FVector(Ahead, 0.f, 90.f);
		return In;
	}

	float EdgeGap(const FSoulStepInputs& In, const FVector& At)
	{
		return static_cast<float>(FVector::Dist2D(At, In.Player)) - In.BossRadius - In.PlayerRadius;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoulStepPlan, "BossTest.Boss.SoulStep.Plan", SoulStepTestFlags)
bool FSoulStepPlan::RunTest(const FString& Parameters)
{
	// A sideways step goes round you: toward the way you're circling, otherwise toward more room, 2.5 m long, ending at
	// least 1.5 m from you; straight back when you're hugging him; never past the arena, and then the other side.
	{
		FSoulStepInputs In = Facing(300.f);
		In.PlayerVelocity = FVector(0.f, 300.f, 0.f); // you circle to his right
		const auto Plan = PlanSoulStep(In);
		if (TestEqual(TEXT("no arena: both sides"), Plan.Num(), 2))
		{
			TestTrue(TEXT("circling to his right: he steps right first"), Plan[0].Side == ESoulStepSide::Right && Plan[0].End.Y > 100.f);
			TestTrue(TEXT("then left"), Plan[1].Side == ESoulStepSide::Left && Plan[1].End.Y < -100.f);
			TestEqual(TEXT("the step is 2.5 m long"), static_cast<float>(FVector::Dist2D(Plan[0].End, In.Boss)), 250.f, 1.f);
			TestEqual(TEXT("it goes round you: still 3 m from you"), static_cast<float>(FVector::Dist2D(Plan[0].End, In.Player)), 300.f, 1.f);
			TestEqual(TEXT("at his own height"), static_cast<float>(Plan[0].End.Z), static_cast<float>(In.Boss.Z), 0.01f);
			// After the step he faces you again; you stay inside his front 45 deg if you kept circling for the 0.35 s.
			const FVector YouAfter = In.Player + In.PlayerVelocity * 0.35f;
			const FVector Ahead = (In.Player - In.Boss).GetSafeNormal2D();
			const FVector Look = (YouAfter - Plan[0].End).GetSafeNormal2D();
			TestTrue(TEXT("you're still in front of him"), FVector::DotProduct(Look, Ahead) > 0.f);
		}
	}
	{
		FSoulStepInputs In = Facing(300.f);
		In.PlayerVelocity = FVector(0.f, -300.f, 0.f);
		const auto Plan = PlanSoulStep(In);
		TestTrue(TEXT("circling to his left: left first"), Plan.Num() == 2 && Plan[0].Side == ESoulStepSide::Left);
	}
	{
		FSoulStepInputs In = Facing(300.f);
		In.ArenaCentre = FVector(0.f, -900.f, 0.f);
		In.ArenaRadius = 1300.f;
		const auto Plan = PlanSoulStep(In);
		TestTrue(TEXT("not circling: toward more room (the arena's middle is to his left)"), Plan.Num() == 2 && Plan[0].Side == ESoulStepSide::Left);
		In.PlayerVelocity = FVector(0.f, 100.f, 0.f);
		TestTrue(TEXT("drifting at 1 m/s isn't circling"), PlanSoulStep(In)[0].Side == ESoulStepSide::Left);
	}
	{
		FSoulStepInputs In = Facing(300.f);
		In.bPreferRight = true;
		TestTrue(TEXT("nothing to choose by: the coin toss"), PlanSoulStep(In)[0].Side == ESoulStepSide::Right);
		In.bPreferRight = false;
		TestTrue(TEXT("and the other way"), PlanSoulStep(In)[0].Side == ESoulStepSide::Left);
	}
	{
		FSoulStepInputs In = Facing(170.f); // 49 cm edge to edge: past the hug line
		const auto Plan = PlanSoulStep(In);
		if (TestTrue(TEXT("hugging him: back first, then the sides"), Plan.Num() == 3 && Plan[0].Side == ESoulStepSide::Back))
		{
			TestEqual(TEXT("straight back, 2.5 m"), static_cast<float>(Plan[0].End.X), -250.f, 0.5f);
			TestEqual(TEXT("straight back: no sideways"), static_cast<float>(Plan[0].End.Y), 0.f, 0.5f);
			TestTrue(TEXT("a sideways step from that close still ends 1.5 m from you"), EdgeGap(In, Plan[1].End) >= 150.f - 1.f);
		}
	}
	{
		FSoulStepInputs In = Facing(230.f); // 109 cm edge to edge: close, not hugging
		const auto Plan = PlanSoulStep(In);
		if (TestTrue(TEXT("close but not hugging: the sides only"), Plan.Num() == 2 && Plan[0].Side != ESoulStepSide::Back))
		{
			TestTrue(FString::Printf(TEXT("it ends %.0f cm from you (at least 1.5 m)"), EdgeGap(In, Plan[0].End)), EdgeGap(In, Plan[0].End) >= 150.f - 1.f);
			TestEqual(TEXT("still a 2.5 m step"), static_cast<float>(FVector::Dist2D(Plan[0].End, In.Boss)), 250.f, 1.f);
		}
	}
	{
		// Near the wall on his right: you circle that way, but that side is outside the arena, so he steps left.
		FSoulStepInputs In = Facing(300.f);
		In.ArenaCentre = FVector(0.f, -1200.f, 0.f);
		In.ArenaRadius = 1300.f;
		In.PlayerVelocity = FVector(0.f, 300.f, 0.f);
		const auto Plan = PlanSoulStep(In);
		TestTrue(TEXT("the wall's side is left out: only left"), Plan.Num() == 1 && Plan[0].Side == ESoulStepSide::Left);
		for (const FSoulStepChoice& C : Plan)
		{
			TestTrue(TEXT("every choice is inside the arena"), FVector::Dist2D(C.End, In.ArenaCentre) <= In.ArenaRadius);
		}
	}
	{
		FSoulStepInputs In = Facing(300.f);
		In.ArenaRadius = 100.f; // hemmed in: nowhere fits
		TestEqual(TEXT("nowhere to go: no step"), PlanSoulStep(In).Num(), 0);
		In = Facing(0.f);
		TestEqual(TEXT("standing on the same spot as you: no step"), PlanSoulStep(In).Num(), 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSoulStepReactsRarely, "BossTest.Boss.SoulStep.ReactsRarely", SoulStepTestFlags)
bool FSoulStepReactsRarely::RunTest(const FString& Parameters)
{
	// The sidestep (after Isshin): only against a slow attack he's just seen start, while he's free, with you close or at
	// mid range in front or to his side, room to go, his last one long enough ago, and the roll under the chance.
	FSidestepInputs In;
	In.bSlowAttackSeen = true;
	In.bFree = true;
	In.EdgeCm = 200.f;
	In.AngleDeg = 20.f;
	In.bRoom = true;
	In.SinceLast = 30.f;
	In.Roll = 0.1f;
	TestTrue(TEXT("everything right and a roll of 0.1 under 0.3: he sidesteps"), ShouldSidestep(In));
	auto Without = [&In](TFunctionRef<void(FSidestepInputs&)> Change) { FSidestepInputs X = In; Change(X); return ShouldSidestep(X); };
	TestFalse(TEXT("a light (not a slow attack): no"), Without([](FSidestepInputs& X) { X.bSlowAttackSeen = false; }));
	TestFalse(TEXT("while he's attacking or busy: no"), Without([](FSidestepInputs& X) { X.bFree = false; }));
	TestFalse(TEXT("you're past where his string can follow: no"), Without([](FSidestepInputs& X) { X.EdgeCm = 500.f; }));
	TestFalse(TEXT("you're behind him: no"), Without([](FSidestepInputs& X) { X.AngleDeg = 120.f; }));
	TestFalse(TEXT("nowhere to go: no"), Without([](FSidestepInputs& X) { X.bRoom = false; }));
	TestFalse(TEXT("10 s after the last one (15 s cooldown): no"), Without([](FSidestepInputs& X) { X.SinceLast = 10.f; }));
	TestFalse(TEXT("a roll of 0.5, over the 0.3 chance: no"), Without([](FSidestepInputs& X) { X.Roll = 0.5f; }));
	return true;
}

#endif
