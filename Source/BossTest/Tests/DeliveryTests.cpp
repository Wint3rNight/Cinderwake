// The shockwave ring and the projectile.
#include "Misc/AutomationTest.h"
#include "Combat/Delivery.h"
#include "Combat/Lunge.h"
#include "Player/DodgeProfile.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr EAutomationTestFlags DeliveryTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	// Someone a homing soul flies at: where they are at time T, the velocity it may lead them by, and whether they're
	// invulnerable. A dodge (your dodge's distances, its 0.30 s of invulnerability) is never led, and they stand still
	// after it.
	struct FSoulTarget
	{
		FVector Start = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		float DodgeAt = -1.f;   // seconds after the soul flies; below 0: no dodge
		FVector DodgeDir = FVector::ZeroVector;
		FDodgeProfile Dodge = FDodgeProfile::Make(460.f, 0.72f, 270.f, 0.25f);

		bool Dodged(float T) const { return DodgeAt >= 0.f && T >= DodgeAt; }
		FVector At(float T) const
		{
			return Dodged(T) ? Start + Velocity * DodgeAt + DodgeDir * Dodge.DistanceAt(T - DodgeAt) : Start + Velocity * T;
		}
		FVector Lead(float T) const { return Dodged(T) ? FVector::ZeroVector : Velocity; }
		bool Invulnerable(float T) const { return Dodged(T) && T < DodgeAt + 0.30f; }
	};

	// Flies a soul from his head at the target, homing the way the delivery component does. Returns when it hit, or -1
	// if its range ran out first.
	float FlySoulAt(const FSoulTarget& Target, float ArcDegrees = 0.f, float HomingDegrees = 300.f, float Commit = 250.f)
	{
		FSoulFlight F = FSoulFlight::Aimed(FVector(0.f, 0.f, 400.f), Target.At(0.f), 1400.f, 2800.f, ArcDegrees);
		F.HomingRate = FMath::DegreesToRadians(HomingDegrees);
		F.CommitDistance = Commit;
		const float Dt = 1.f / 120.f;
		for (float T = 0.f; !F.IsSpent(); T += Dt)
		{
			const FVector At = Target.At(T);
			F.Home(At, InterceptPoint(At, Target.Lead(T), FVector::Dist2D(F.Position, At) / F.Speed, 300.f), Dt);
			const FVector From = F.Position;
			const FVector To = F.Advance(Dt);
			if (!Target.Invulnerable(T + Dt) && SegmentHitsCapsule(From, To, 30.f, Target.At(T + Dt), 38.f, 100.f))
			{
				return T + Dt;
			}
		}
		return -1.f;
	}

	// Flies a hanging soul the way Harvested Souls fly: 10 m/s homing until 4.5 m from the target, a Hang-second hang,
	// then a 17 m/s strike turning up to 120 deg/s until 2.5 m away. Returns when it hit, -2 if it touched the target while
	// it was invulnerable (dodged), or -1 if it missed. StrikeAt gets the moment it struck.
	float FlyHangingSoulAt(const FSoulTarget& Target, float Hang, float* StrikeAt = nullptr)
	{
		FSoulFlight F = FSoulFlight::Aimed(FVector(0.f, 0.f, 400.f), Target.At(0.f), 1000.f, 2800.f, 0.f);
		F.HomingRate = FMath::DegreesToRadians(300.f);
		F.CommitDistance = 250.f;
		F.HangDistance = 450.f;
		F.HangTime = Hang;
		F.StrikeSpeed = 1700.f;
		F.StrikeTurnRate = FMath::DegreesToRadians(120.f);
		const float Dt = 1.f / 120.f;
		for (float T = 0.f; !F.IsSpent(); T += Dt)
		{
			const FVector At = Target.At(T);
			if (!F.bCommitted)
			{
				F.Home(At, InterceptPoint(At, Target.Lead(T), FVector::Dist2D(F.Position, At) / F.Speed, 300.f), Dt);
			}
			if (StrikeAt && *StrikeAt < 0.f && F.Stage == FSoulFlight::EStage::Strike)
			{
				*StrikeAt = T;
			}
			const FVector From = F.Position;
			const FVector To = F.Advance(Dt);
			if (SegmentHitsCapsule(From, To, 30.f, Target.At(T + Dt), 38.f, 100.f))
			{
				return Target.Invulnerable(T + Dt) ? -2.f : T + Dt;
			}
		}
		return -1.f;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeliveryRingPasses, "BossTest.Combat.Delivery.RingPassesOnce", DeliveryTestFlags)
bool FDeliveryRingPasses::RunTest(const FString& Parameters)
{
	// Judgment Slam's ring grows out from the floor contact. A target partway out is touched only while the edge crosses
	// its capsule, so a dodge timed to the ring beats it.
	FShockwaveRing Ring;
	Ring.Speed = 1000.f;
	Ring.MaxRadius = 500.f;
	TArray<int32> Touched;
	for (int32 i = 0; i < 60 && !Ring.IsDone(); ++i)
	{
		const FRingBand Band = Ring.Advance(1.f / 60.f);
		if (Band.Touches(300.f, 40.f))
		{
			Touched.Add(i);
		}
	}
	TestTrue(TEXT("it reaches the target"), Touched.Num() > 0);
	TestTrue(FString::Printf(TEXT("only while its edge crosses the capsule (%d steps of 1/60 s, expect 5 or 6)"), Touched.Num()), Touched.Num() >= 5 && Touched.Num() <= 6);
	TestTrue(TEXT("the first touch is about 0.26 s in"), Touched.Num() > 0 && FMath::Abs((Touched[0] + 1) / 60.f - 0.26f) < 0.02f);
	TestTrue(TEXT("done at 5 m"), Ring.IsDone() && FMath::IsNearlyEqual(Ring.Radius, 500.f));
	FShockwaveRing Far;
	Far.Speed = 1000.f;
	Far.MaxRadius = 500.f;
	bool bFarTouched = false;
	while (!Far.IsDone())
	{
		bFarTouched |= Far.Advance(1.f / 60.f).Touches(600.f, 40.f);
	}
	TestFalse(TEXT("a target 6 m out is never reached"), bFarTouched);
	FShockwaveRing Big;
	Big.Speed = 1000.f;
	Big.MaxRadius = 500.f;
	TestTrue(TEXT("a long frame still covers the whole band it swept"), Big.Advance(0.5f).Touches(300.f, 40.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeliveryRingSkips, "BossTest.Combat.Delivery.RingSkipsDirectHitAndDodge", DeliveryTestFlags)
bool FDeliveryRingSkips::RunTest(const FString& Parameters)
{
	// One slam, one dodge: the ring skips anyone the direct strike already hit or who dodged it.
	FShockwaveRing Ring;
	Ring.Skip.Add(7);
	TestFalse(TEXT("the direct strike's target is skipped"), Ring.CanHit(7));
	TestTrue(TEXT("anyone else can be hit"), Ring.CanHit(8));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeliveryProjectile, "BossTest.Combat.Delivery.ProjectileTravelsAndHits", DeliveryTestFlags)
bool FDeliveryProjectile::RunTest(const FString& Parameters)
{
	// Soul Mark: aimed when it's released, never steered after.
	FProjectileFlight P;
	P.Position = FVector(0.f, 0.f, 150.f);
	P.Velocity = FVector(1400.f, 0.f, 0.f);
	P.MaxRange = 1500.f;
	const FVector From = P.Position;
	const FVector To = P.Advance(0.5f);
	TestEqual(TEXT("0.5 s: 7 m along"), To.X, 700.0, 0.1);
	TestEqual(TEXT("it remembers how far it's gone"), P.Travelled, 700.f, 0.1f);
	// A capsule standing in its path: one step passes right through it.
	const FVector Capsule(900.f, 0.f, 90.f);
	TestFalse(TEXT("the first step stops short of it"), SegmentHitsCapsule(From, To, 20.f, Capsule, 40.f, 90.f));
	const FVector Before = P.Position;
	const FVector After = P.Advance(0.5f);
	TestTrue(TEXT("the next step passes through it"), SegmentHitsCapsule(Before, After, 20.f, Capsule, 40.f, 90.f));
	TestFalse(TEXT("70 cm to the side: a miss"), SegmentHitsCapsule(Before, After, 20.f, Capsule + FVector(0.f, 70.f, 0.f), 40.f, 90.f));
	TestTrue(TEXT("59 cm to the side: a graze still hits"), SegmentHitsCapsule(Before, After, 20.f, Capsule + FVector(0.f, 59.f, 0.f), 40.f, 90.f));
	TestFalse(TEXT("over his head: a miss"), SegmentHitsCapsule(Before + FVector(0, 0, 150), After + FVector(0, 0, 150), 20.f, Capsule, 40.f, 90.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeliveryProjectileRange, "BossTest.Combat.Delivery.ProjectileStopsAtRange", DeliveryTestFlags)
bool FDeliveryProjectileRange::RunTest(const FString& Parameters)
{
	FProjectileFlight P;
	P.Velocity = FVector(1400.f, 0.f, 0.f);
	P.MaxRange = 1500.f;
	int32 Steps = 0;
	while (!P.IsSpent() && Steps < 1000)
	{
		P.Advance(1.f / 60.f);
		++Steps;
	}
	TestTrue(TEXT("spent at its range"), P.IsSpent());
	TestEqual(TEXT("never past it"), P.Travelled, 1500.f, 0.1f);
	TestEqual(TEXT("about 1.07 s of flight"), Steps / 60.f, 1500.f / 1400.f, 0.02f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeliveryTetherDrain, "BossTest.Combat.Delivery.TetherDrain", DeliveryTestFlags)
bool FDeliveryTetherDrain::RunTest(const FString& Parameters)
{
	// Soul Siphon: the tether snaps once you've been past its break distance, even if you come back; the drain catches
	// you only within its reach and in front of him.
	FTether T;
	T.BreakDistance = 1000.f;
	T.Track(900.f);
	TestFalse(TEXT("inside 10 m it holds"), T.bBroken);
	T.Track(1010.f);
	T.Track(300.f);
	TestTrue(TEXT("past 10 m it snaps, for good"), T.bBroken);
	const FVector Him = FVector::ZeroVector;
	const FVector Facing(1.f, 0.f, 0.f);
	TestTrue(TEXT("5 m straight ahead: caught"), FTether::Catches(Him, Facing, FVector(500.f, 0.f, 0.f), 800.f, 60.f));
	TestTrue(TEXT("55 deg off his front: caught"), FTether::Catches(Him, Facing, FVector(500.f, 0.f, 0.f).RotateAngleAxis(55.f, FVector::UpVector), 800.f, 60.f));
	TestFalse(TEXT("65 deg off: missed"), FTether::Catches(Him, Facing, FVector(500.f, 0.f, 0.f).RotateAngleAxis(65.f, FVector::UpVector), 800.f, 60.f));
	TestFalse(TEXT("9 m away: out of reach"), FTether::Catches(Him, Facing, FVector(900.f, 0.f, 0.f), 800.f, 60.f));
	TestFalse(TEXT("behind him: missed"), FTether::Catches(Him, Facing, FVector(-300.f, 0.f, 0.f), 800.f, 60.f));
	TestTrue(TEXT("height doesn't count"), FTether::Catches(Him, Facing, FVector(500.f, 0.f, 300.f), 800.f, 60.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeliverySoulFlight, "BossTest.Combat.Delivery.SoulFlight", DeliveryTestFlags)
bool FDeliverySoulFlight::RunTest(const FString& Parameters)
{
	// A soul that doesn't home: aimed once at release and never steered. A straight soul flies at its point; the arcing one
	// leaves to one side and curves onto the same point, a little later; both drop from his head to your chest on the way,
	// then fly on level.
	const FVector Head(0.f, 0.f, 400.f);
	const FVector Chest(1000.f, 0.f, 100.f);
	FSoulFlight Straight = FSoulFlight::Aimed(Head, Chest, 1400.f, 1800.f, 0.f);
	TestEqual(TEXT("straight: there after 10 m / 14 m/s"), Straight.ArriveAfter, 1000.f / 1400.f, 0.001f);
	for (int32 i = 0; i < 60 && Straight.Age < Straight.ArriveAfter - 1e-4f; ++i)
	{
		Straight.Advance(FMath::Min(1.f / 60.f, Straight.ArriveAfter - Straight.Age));
	}
	TestTrue(FString::Printf(TEXT("straight: reaches the point (%.1f cm off)"), FVector::Dist(Straight.Position, Chest)), FVector::Dist(Straight.Position, Chest) < 2.f);

	FSoulFlight Arc = FSoulFlight::Aimed(Head, Chest, 1400.f, 1800.f, 50.f);
	const float Off = FMath::RadiansToDegrees(FMath::Atan2(Arc.Heading.Y, Arc.Heading.X));
	TestEqual(TEXT("arc: leaves 50 deg off the line"), Off, 50.f, 0.1f);
	TestTrue(FString::Printf(TEXT("arc: takes longer (%.2f s against %.2f)"), Arc.ArriveAfter, Straight.ArriveAfter), Arc.ArriveAfter > Straight.ArriveAfter + 0.05f);
	float Widest = 0.f;
	while (Arc.Age < Arc.ArriveAfter - 1e-4f)
	{
		Arc.Advance(FMath::Min(1.f / 60.f, Arc.ArriveAfter - Arc.Age));
		Widest = FMath::Max(Widest, Arc.Position.Y);
	}
	TestTrue(FString::Printf(TEXT("arc: lands on the same point (%.1f cm off)"), FVector::Dist(Arc.Position, Chest)), FVector::Dist(Arc.Position, Chest) < 5.f);
	TestTrue(FString::Printf(TEXT("arc: swings wide on the way (%.0f cm to the side)"), Widest), Widest > 200.f);
	const double HeightThere = Arc.Position.Z;
	Arc.Advance(0.2f);
	TestEqual(TEXT("after the point it flies level"), Arc.Position.Z, HeightThere, 0.5);

	FSoulFlight Ranged = FSoulFlight::Aimed(Head, Chest, 1400.f, 1800.f, -50.f);
	int32 Steps = 0;
	while (!Ranged.IsSpent() && Steps < 1000)
	{
		Ranged.Advance(1.f / 60.f);
		++Steps;
	}
	TestTrue(TEXT("the other side's arc curves the other way"), FSoulFlight::Aimed(Head, Chest, 1400.f, 1800.f, -50.f).Heading.Y < 0.f);
	TestEqual(TEXT("never past its range"), Ranged.Travelled, 1800.f, 0.1f);
	FSoulFlight Here = FSoulFlight::Aimed(Head, Head, 1400.f, 1800.f, 50.f);
	Here.Advance(0.1f);
	TestTrue(TEXT("aimed at its own spot: still flies, no NaN"), !Here.Position.ContainsNaN() && Here.Travelled > 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeliverySoulHoming, "BossTest.Combat.Delivery.SoulHoming", DeliveryTestFlags)
bool FDeliverySoulHoming::RunTest(const FString& Parameters)
{
	// Harvested Souls turn toward where you'll be (300 deg/s) until they're 2.5 m from you, then fly straight. Running or
	// sprinting any way can't shake one; a dodge in its last moments beats it; a dodge too early doesn't, because it turns
	// back onto you once you stop.
	struct FCase { const TCHAR* Name; FVector Velocity; };
	const FCase Cases[] = {
		{ TEXT("standing"), FVector::ZeroVector }, { TEXT("running sideways"), FVector(0.f, 480.f, 0.f) },
		{ TEXT("sprinting sideways"), FVector(0.f, 720.f, 0.f) }, { TEXT("running away"), FVector(480.f, 0.f, 0.f) },
		{ TEXT("sprinting away at an angle"), FVector(509.f, 509.f, 0.f) }, { TEXT("running at him at an angle"), FVector(-339.f, 339.f, 0.f) },
	};
	for (const float Distance : { 600.f, 1000.f, 1400.f })
	{
		for (const FCase& C : Cases)
		{
			FSoulTarget Target;
			Target.Start = FVector(Distance, 0.f, 100.f);
			Target.Velocity = C.Velocity;
			TestTrue(FString::Printf(TEXT("%s from %.0f m: hit"), C.Name, Distance / 100.f), FlySoulAt(Target) > 0.f);
		}
	}

	FSoulTarget Still;
	Still.Start = FVector(1000.f, 0.f, 100.f);
	const float Arrives = FlySoulAt(Still);
	FSoulTarget Late = Still;
	Late.DodgeDir = FVector(0.f, 1.f, 0.f);
	Late.DodgeAt = Arrives - 0.25f;
	TestTrue(FString::Printf(TEXT("from 10 m it arrives at %.2f s; a sideways dodge 0.25 s before: missed"), Arrives), FlySoulAt(Late) < 0.f);
	FSoulTarget Through = Still;
	Through.DodgeDir = FVector(-1.f, 0.f, 0.f);
	Through.DodgeAt = Arrives - 0.15f;
	TestTrue(TEXT("a dodge through it 0.15 s before: missed"), FlySoulAt(Through) < 0.f);
	FSoulTarget Early = Late;
	Early.DodgeAt = Arrives - 0.60f;
	TestTrue(TEXT("the same dodge 0.60 s before: it turns back and hits"), FlySoulAt(Early) > 0.f);

	// The third soul, launched 50 deg off: homing brings it in no later than its arc would have.
	const float ArcArrives = FSoulFlight::Aimed(FVector(0.f, 0.f, 400.f), Still.Start, 1400.f, 2800.f, 50.f).ArriveAfter;
	const float Homed = FlySoulAt(Still, 50.f);
	TestTrue(FString::Printf(TEXT("launched 50 deg off: hits by %.2f s (the arc: %.2f s)"), Homed, ArcArrives), Homed > 0.f && Homed <= ArcArrives + 0.01f);

	// Inside the commit distance it never turns again; with no homing rate it never turns at all.
	FSoulFlight Close = FSoulFlight::Aimed(FVector::ZeroVector, FVector(200.f, 0.f, 0.f), 1400.f, 2800.f, 0.f);
	Close.HomingRate = FMath::DegreesToRadians(300.f);
	Close.CommitDistance = 250.f;
	Close.Home(FVector(200.f, 0.f, 0.f), FVector(0.f, 200.f, 0.f), 0.1f);
	TestTrue(TEXT("within 2.5 m: committed, heading kept"), Close.bCommitted && Close.Heading.Equals(FVector2D(1.f, 0.f), 1e-4f));
	FSoulFlight Unhomed = FSoulFlight::Aimed(FVector::ZeroVector, FVector(1000.f, 0.f, 0.f), 1400.f, 2800.f, 0.f);
	Unhomed.Home(FVector(1000.f, 0.f, 0.f), FVector(0.f, 1000.f, 0.f), 0.1f);
	TestTrue(TEXT("no homing rate: Home changes nothing"), Unhomed.Heading.Equals(FVector2D(1.f, 0.f), 1e-4f) && !Unhomed.bCommitted);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeliverySoulHangAndStrike, "BossTest.Combat.Delivery.SoulHangAndStrike", DeliveryTestFlags)
bool FDeliverySoulHangAndStrike::RunTest(const FString& Parameters)
{
	// A hanging soul closes in, hangs 4.5 m from you (following if you run), then strikes. Standing, running away or
	// sprinting sideways, it hits, 0.12-0.30 s after it strikes (its flash) standing and no more than 0.35 s moving. A
	// dodge started as it strikes beats it; one started as it begins to hang is over before it arrives.
	struct FCase { const TCHAR* Name; FVector Start; FVector Velocity; };
	const FCase Cases[] = {
		{ TEXT("standing at 10 m"), FVector(1000.f, 0.f, 90.f), FVector::ZeroVector },
		{ TEXT("running away from 8 m"), FVector(800.f, 0.f, 90.f), FVector(480.f, 0.f, 0.f) },
		{ TEXT("sprinting sideways at 8 m"), FVector(800.f, 0.f, 90.f), FVector(0.f, 720.f, 0.f) },
	};
	for (const FCase& C : Cases)
	{
		FSoulTarget Target;
		Target.Start = C.Start;
		Target.Velocity = C.Velocity;
		float StrikeAt = -1.f;
		const float Hit = FlyHangingSoulAt(Target, 0.3f, &StrikeAt);
		if (TestTrue(FString::Printf(TEXT("%s: it strikes, then hits"), C.Name), StrikeAt > 0.f && Hit > 0.f))
		{
			const float Most = C.Velocity.IsNearlyZero() ? 0.30f : 0.35f;
			TestTrue(FString::Printf(TEXT("%s: %.2f s from its flash to you"), C.Name, Hit - StrikeAt), Hit - StrikeAt >= 0.12f && Hit - StrikeAt <= Most);
		}
	}
	FSoulTarget Still;
	Still.Start = FVector(1000.f, 0.f, 90.f);
	float StrikeAt = -1.f;
	FlyHangingSoulAt(Still, 0.3f, &StrikeAt);
	FSoulTarget OnFlash = Still;
	OnFlash.DodgeAt = StrikeAt;
	OnFlash.DodgeDir = FVector(0.f, 1.f, 0.f);
	TestTrue(TEXT("a sideways dodge as it strikes: it doesn't hit"), FlyHangingSoulAt(OnFlash, 0.3f) < 0.f);
	FSoulTarget Back = OnFlash;
	Back.DodgeDir = FVector(-1.f, 0.f, 0.f);
	TestTrue(TEXT("a dodge toward it as it strikes: it doesn't hit"), FlyHangingSoulAt(Back, 0.3f) < 0.f);
	FSoulTarget Early = Still;
	Early.DodgeAt = StrikeAt - 0.3f; // as it starts to hang
	Early.DodgeDir = FVector(0.f, 1.f, 0.f);
	TestTrue(TEXT("a dodge as it starts to hang: over before it strikes, so it hits"), FlyHangingSoulAt(Early, 0.3f) > 0.f);
	return true;
}

#endif
