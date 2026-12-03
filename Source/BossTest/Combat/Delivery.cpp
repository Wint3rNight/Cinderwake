#include "Combat/Delivery.h"

namespace
{
	FVector2D Rotated(const FVector2D& V, float Radians)
	{
		const float C = FMath::Cos(Radians);
		const float S = FMath::Sin(Radians);
		return FVector2D(V.X * C - V.Y * S, V.X * S + V.Y * C);
	}
}

FSoulFlight FSoulFlight::Aimed(const FVector& Start, const FVector& Aim, float Speed, float MaxRange, float ArcDegrees)
{
	FSoulFlight F;
	F.Position = Start;
	F.Speed = FMath::Max(1.f, Speed);
	F.MaxRange = MaxRange;
	const FVector2D Chord(Aim.X - Start.X, Aim.Y - Start.Y);
	const float Distance = Chord.Size();
	if (Distance < 1.f)
	{
		return F; // already there: flies straight along X, level
	}
	const float Theta = FMath::DegreesToRadians(FMath::Clamp(ArcDegrees, -80.f, 80.f));
	F.Heading = Rotated(Chord / Distance, Theta);
	// A circular arc that leaves Theta off its chord meets the chord's end after turning 2 * Theta, and is longer than the
	// chord by Theta / sin(Theta).
	const float Length = FMath::Abs(Theta) < 1e-3f ? Distance : Distance * FMath::Abs(Theta) / FMath::Sin(FMath::Abs(Theta));
	F.ArriveAfter = Length / F.Speed;
	F.TurnRate = FMath::Abs(Theta) < 1e-3f ? 0.f : -2.f * Theta / F.ArriveAfter;
	F.ClimbRate = (Aim.Z - Start.Z) / F.ArriveAfter;
	return F;
}

void FSoulFlight::Home(const FVector& Target, const FVector& Aim, float Dt)
{
	if (HangDistance > 0.f)
	{
		// Hang and strike: it closes in, stops near you aimed at you, then strikes, still turning a little.
		if (Stage == EStage::Cruise && FVector::Dist2D(Position, Target) <= HangDistance)
		{
			Stage = EStage::Hang;
			HangLeft = HangTime;
		}
		if (Stage == EStage::Hang)
		{
			// It keeps its distance while it hangs (following at its cruising speed if you run), so every strike starts
			// from the same distance and its flash always means the same thing: dodge now.
			const FVector2D Away(Position.X - Target.X, Position.Y - Target.Y);
			const float Gap = Away.Size();
			if (Gap > HangDistance && Gap > 1.f)
			{
				const float Close = FMath::Min(Gap - HangDistance, Speed * FMath::Max(0.f, Dt));
				Position.X -= Away.X / Gap * Close;
				Position.Y -= Away.Y / Gap * Close;
				Travelled += Close;
			}
			TurnToward(Aim, UE_PI);
			HangLeft -= FMath::Max(0.f, Dt);
			if (HangLeft <= 0.f)
			{
				Stage = EStage::Strike;
				Speed = FMath::Max(1.f, StrikeSpeed);
				HomingRate = StrikeTurnRate;
			}
			return;
		}
		if (Stage == EStage::Strike && FVector::Dist2D(Position, Target) <= CommitDistance)
		{
			bCommitted = true; // the last stretch is straight: a dodge now takes you out of its line, and a miss never loops back
			return;
		}
		if (HomingRate > 0.f)
		{
			TurnToward(Aim, HomingRate * FMath::Max(0.f, Dt));
		}
		return;
	}
	if (bCommitted || HomingRate <= 0.f)
	{
		return;
	}
	if (FVector::Dist2D(Position, Target) <= CommitDistance)
	{
		bCommitted = true; // close enough: from here it flies straight, so a dodge now takes you out of its line
		return;
	}
	TurnToward(Aim, HomingRate * FMath::Max(0.f, Dt));
}

void FSoulFlight::TurnToward(const FVector& Aim, float MaxTurnIn)
{
	const FVector2D To(Aim.X - Position.X, Aim.Y - Position.Y);
	const float Distance = To.Size();
	if (Distance < 1.f)
	{
		return;
	}
	// The signed angle from its heading to the aim, turned by at most the rate allows this frame.
	const FVector2D Want = To / Distance;
	const float Angle = FMath::Atan2(Heading.X * Want.Y - Heading.Y * Want.X, FVector2D::DotProduct(Heading, Want));
	const float MaxTurn = FMath::Max(0.f, MaxTurnIn);
	Heading = Rotated(Heading, FMath::Clamp(Angle, -MaxTurn, MaxTurn)).GetSafeNormal();
	TurnRate = 0.f;
	// Drop toward the aim's height so it gets there as it arrives.
	ArriveAfter = Age + Distance / Speed;
	ClimbRate = (Aim.Z - Position.Z) * Speed / Distance;
}

FVector FSoulFlight::Advance(float Dt)
{
	if (Stage == EStage::Hang)
	{
		Age += FMath::Max(0.f, Dt); // hanging: it waits where it is
		return Position;
	}
	float Left = FMath::Max(0.f, Dt);
	// Small steps along the curve, each moving along the direction halfway through its turn, so it stays on the circle.
	while (Left > 0.f && !IsSpent())
	{
		const float Step = FMath::Min(Left, 1.f / 240.f);
		Left -= Step;
		const float Turning = FMath::Clamp(ArriveAfter - Age, 0.f, Step); // seconds of this step still on the arc
		const float Move = FMath::Min(Speed * Step, MaxRange - Travelled);
		const float Used = Speed > 0.f ? Move / Speed : 0.f;           // less than Step only on the last step before its range
		const float Turn = TurnRate * FMath::Min(Turning, Used);
		const FVector2D Along = Rotated(Heading, Turn * 0.5f);
		Position.X += Along.X * Move;
		Position.Y += Along.Y * Move;
		Position.Z += ClimbRate * FMath::Clamp(ArriveAfter - Age, 0.f, Used);
		Heading = Rotated(Heading, Turn);
		Travelled += Move;
		Age += Used;
	}
	return Position;
}

bool SegmentHitsCapsule(const FVector& A, const FVector& B, float Radius, const FVector& CapsuleCentre, float CapsuleRadius, float CapsuleHalfHeight)
{
	// The capsule is a segment (its axis, shortened by the radius at each end) grown by its radius.
	const float AxisHalf = FMath::Max(0.f, CapsuleHalfHeight - CapsuleRadius);
	const FVector Bottom = CapsuleCentre - FVector(0.f, 0.f, AxisHalf);
	const FVector Top = CapsuleCentre + FVector(0.f, 0.f, AxisHalf);
	FVector OnPath, OnAxis;
	FMath::SegmentDistToSegmentSafe(A, B, Bottom, Top, OnPath, OnAxis);
	return FVector::DistSquared(OnPath, OnAxis) <= FMath::Square(Radius + CapsuleRadius);
}
