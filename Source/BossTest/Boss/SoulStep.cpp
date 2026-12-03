#include "Boss/SoulStep.h"

namespace
{
	FVector Flat(const FVector& V) { return FVector(V.X, V.Y, 0.f); }

	bool InsideArena(const FSoulStepInputs& In, const FVector& P)
	{
		return In.ArenaRadius <= 0.f || FVector::Dist2D(P, In.ArenaCentre) <= In.ArenaRadius;
	}

	// How far a spot is from the arena's edge (bigger is more room). No arena: the same for every spot.
	float Room(const FSoulStepInputs& In, const FVector& P)
	{
		return In.ArenaRadius > 0.f ? In.ArenaRadius - FVector::Dist2D(P, In.ArenaCentre) : 0.f;
	}

	// A sideways step: round you, ending at least MinGap from your edge, Distance from where he stands. Sign +1 is his
	// right as he looks at you, -1 his left.
	FVector SideEnd(const FSoulStepInputs& In, float Sign)
	{
		const FVector Off = Flat(In.Boss - In.Player);
		const float D = FMath::Max(Off.Size(), 1.f);
		const float R = FMath::Max(D, In.BossRadius + In.PlayerRadius + In.MinGap); // his new distance from you, centre to centre
		// The angle round you that makes the step Distance long (law of cosines).
		const float CosA = FMath::Clamp((D * D + R * R - In.Distance * In.Distance) / (2.f * D * R), -1.f, 1.f);
		const float Angle = FMath::RadiansToDegrees(FMath::Acos(CosA));
		const FVector Right = FVector::CrossProduct(FVector::UpVector, -Off / D);
		// Turn his place round you both ways and keep the one that moves him to the wanted side.
		const FVector A = Off.RotateAngleAxis(Angle, FVector::UpVector).GetSafeNormal() * R;
		const FVector B = Off.RotateAngleAxis(-Angle, FVector::UpVector).GetSafeNormal() * R;
		const FVector Pick = FVector::DotProduct(A - Off, Right) * Sign >= FVector::DotProduct(B - Off, Right) * Sign ? A : B;
		return FVector(In.Player.X + Pick.X, In.Player.Y + Pick.Y, In.Boss.Z);
	}
}

bool ShouldSidestep(const FSidestepInputs& In)
{
	return In.bSlowAttackSeen && In.bFree && In.EdgeCm <= In.MaxEdge && In.AngleDeg <= 90.f && In.bRoom
		&& In.SinceLast >= In.Cooldown && In.Roll < In.Chance;
}

TArray<FSoulStepChoice, TInlineAllocator<3>> PlanSoulStep(const FSoulStepInputs& In)
{
	TArray<FSoulStepChoice, TInlineAllocator<3>> Out;
	const FVector Off = Flat(In.Boss - In.Player);
	const float D = Off.Size();
	if (D < 1.f)
	{
		return Out;
	}
	const FVector ToPlayer = -Off / D;
	const FVector Right = FVector::CrossProduct(FVector::UpVector, ToPlayer);
	auto Add = [&In, &Out](ESoulStepSide Side, const FVector& End)
	{
		if (InsideArena(In, End))
		{
			Out.Add({ Side, End });
		}
	};

	const FVector BackEnd = FVector(In.Boss.X, In.Boss.Y, In.Boss.Z) - ToPlayer * In.Distance;
	const bool bHugging = D - In.BossRadius - In.PlayerRadius < In.HugGap;
	if (bHugging)
	{
		Add(ESoulStepSide::Back, BackEnd);
	}
	// Toward the way you're circling, so you stay in front of him; otherwise toward more room (a coin toss if equal).
	const FVector RightEnd = SideEnd(In, 1.f);
	const FVector LeftEnd = SideEnd(In, -1.f);
	const float Across = FVector::DotProduct(Flat(In.PlayerVelocity), Right);
	bool bRightFirst = In.bPreferRight;
	if (FMath::Abs(Across) >= In.CirclingSpeed)
	{
		bRightFirst = Across > 0.f;
	}
	else if (!FMath::IsNearlyEqual(Room(In, RightEnd), Room(In, LeftEnd), 1.f))
	{
		bRightFirst = Room(In, RightEnd) > Room(In, LeftEnd);
	}
	Add(bRightFirst ? ESoulStepSide::Right : ESoulStepSide::Left, bRightFirst ? RightEnd : LeftEnd);
	Add(bRightFirst ? ESoulStepSide::Left : ESoulStepSide::Right, bRightFirst ? LeftEnd : RightEnd);
	return Out;
}
