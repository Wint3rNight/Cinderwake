// Attacks besides the weapon swing: the shockwave ring (Judgment Slam) and the projectile (Soul Mark).
// Plain C++ so they're unit tested; the delivery component runs them.
#pragma once

#include "CoreMinimal.h"

// The stretch of radius a ring's edge swept in one step.
struct FRingBand
{
	float From = 0.f;
	float To = 0.f;
	// True if the band overlaps a target's capsule (its centre Distance cm from the ring's centre, horizontally).
	bool Touches(float Distance, float TargetRadius) const
	{
		return To >= Distance - TargetRadius && From <= Distance + TargetRadius;
	}
};

struct FShockwaveRing
{
	float Radius = 0.f;
	float Speed = 1000.f;      // cm/s
	float MaxRadius = 500.f;   // cm from the impact
	TSet<int32> Skip;          // target keys the direct strike already hit or that dodged it: one slam, one dodge

	FRingBand Advance(float Dt)
	{
		FRingBand Band;
		Band.From = Radius;
		Radius = FMath::Min(MaxRadius, Radius + Speed * FMath::Max(0.f, Dt));
		Band.To = Radius;
		return Band;
	}
	bool IsDone() const { return Radius >= MaxRadius; }
	bool CanHit(int32 TargetKey) const { return !Skip.Contains(TargetKey); }
};

struct FProjectileFlight
{
	FVector Position = FVector::ZeroVector;
	FVector Velocity = FVector::ZeroVector;  // fixed at release: never steered
	float Travelled = 0.f;
	float MaxRange = 1500.f;

	// Moves along its line, never past its range. Returns the new position (the step ran from the old one).
	FVector Advance(float Dt)
	{
		const float Speed = Velocity.Size();
		if (Speed <= 0.f)
		{
			return Position;
		}
		const float Step = FMath::Min(Speed * FMath::Max(0.f, Dt), MaxRange - Travelled);
		Position += Velocity / Speed * Step;
		Travelled += Step;
		return Position;
	}
	bool IsSpent() const { return Travelled >= MaxRange - KINDA_SMALL_NUMBER; }
};

// Soul Siphon's link: it snaps for good once the target has been further than BreakDistance, and the drain only catches
// a target within Reach of him and HalfAngle degrees of his facing.
struct FTether
{
	float BreakDistance = 1000.f;
	bool bBroken = false;

	void Track(float Distance) { bBroken |= Distance > BreakDistance; }
	static bool Catches(const FVector& From, const FVector& Facing, const FVector& Target, float Reach, float HalfAngleDeg)
	{
		const FVector To = (Target - From) * FVector(1.f, 1.f, 0.f);
		if (To.Size() > Reach)
		{
			return false;
		}
		const FVector Ahead = Facing.GetSafeNormal2D();
		return To.IsNearlyZero() || FVector::DotProduct(Ahead, To.GetSafeNormal()) >= FMath::Cos(FMath::DegreesToRadians(HalfAngleDeg)) - KINDA_SMALL_NUMBER;
	}
};

// A Harvested Soul once it flies: aimed at one point when it's released. With an arc it leaves at an angle to one side
// and curves along a circle that ends exactly at that point (the third soul's wide arc). On the way it rises or drops to
// the point's height, then flies on level and straight until its range runs out. A homing soul is also steered every
// frame (Home) until it gets close, then flies straight: running can't shake it, a dodge at the last moment can.
struct FSoulFlight
{
	FVector Position = FVector::ZeroVector;
	FVector2D Heading = FVector2D(1.f, 0.f); // the direction it flies in, seen from above (unit length)
	float Speed = 1400.f;                    // cm/s
	float TurnRate = 0.f;                    // radians per second it turns while curving; the sign says which way
	float ClimbRate = 0.f;                   // cm/s up (negative: down) until it reaches the aim point
	float ArriveAfter = 0.f;                 // seconds from release to the aim point
	float Age = 0.f;
	float Travelled = 0.f;
	float MaxRange = 1600.f;
	float HomingRate = 0.f;                  // radians per second Home may turn it (0: it never homes)
	float CommitDistance = 0.f;              // once this close to its target (cm, seen from above) it stops homing for good
	bool bCommitted = false;
	// Hang and strike: with HangDistance set it homes until it's that close to its target, hangs HangTime seconds aimed at
	// it (keeping that distance if the target moves away), then strikes at StrikeSpeed, still turning at up to StrikeTurnRate (radians per second) until it's
	// within CommitDistance, then straight.
	enum class EStage : uint8 { Cruise, Hang, Strike };
	EStage Stage = EStage::Cruise;
	float HangDistance = 0.f;
	float HangTime = 0.f;
	float HangLeft = 0.f;
	float StrikeSpeed = 1700.f;
	float StrikeTurnRate = 0.f;

	// ArcDegrees 0 flies straight at Aim. Otherwise it leaves that many degrees off the straight line (positive turns
	// its start direction counter-clockwise seen from above) and curves back onto Aim. Capped at 80 degrees.
	static FSoulFlight Aimed(const FVector& Start, const FVector& Aim, float Speed, float MaxRange, float ArcDegrees);

	// Homing, called each frame before Advance: turns it toward Aim (where the target will be when it gets there), at most
	// HomingRate * Dt, and sets its drop so it reaches Aim's height on the way. Its arc's own curve stops, since the
	// homing does the turning now. Once Target (where the target is now) is within CommitDistance it stops for good.
	void Home(const FVector& Target, const FVector& Aim, float Dt);
	// Turns its heading toward Aim by at most MaxTurn radians and sets its drop so it reaches Aim's height on arrival.
	void TurnToward(const FVector& Aim, float MaxTurn);

	// Moves it Dt seconds along its path, never past its range. Returns the new position (the step ran from the old one).
	FVector Advance(float Dt);
	bool IsSpent() const { return Travelled >= MaxRange - KINDA_SMALL_NUMBER; }
};

// True if a sphere of Radius moving from A to B touches an upright capsule (centre, radius, half height).
bool SegmentHitsCapsule(const FVector& A, const FVector& B, float Radius, const FVector& CapsuleCentre, float CapsuleRadius, float CapsuleHalfHeight);
