// Small maths helpers for the boss's movement: staying inside the arena, circling, and sliding along the edge instead
// of backing into it. Height is ignored.
#pragma once

#include "CoreMinimal.h"
#include "Combat/Lunge.h" // for ClampToArena

// The direction that circles the target: across the line to it, Sign picking the side.
inline FVector CircleDirection(const FVector& Self, const FVector& Target, int32 Sign)
{
	const FVector To = FVector(Target.X - Self.X, Target.Y - Self.Y, 0.f).GetSafeNormal();
	return FVector(-To.Y, To.X, 0.f) * (Sign >= 0 ? 1.f : -1.f);
}

// True if moving along Dir at Speed for Lookahead seconds would leave the disc.
inline bool LeavesArena(const FVector& Pos, const FVector& Dir, float Speed, float Lookahead, const FVector& Centre, float Radius)
{
	const FVector Ahead = Pos + Dir.GetSafeNormal2D() * Speed * Lookahead;
	return FVector::DistSquared2D(Ahead, Centre) > FMath::Square(Radius);
}

// At the edge, removes the part of Dir that would leave the arena, so he slides along the wall instead.
inline FVector SlideAlongWall(const FVector& Pos, const FVector& Dir, const FVector& Centre, float Radius)
{
	const FVector Out = FVector(Pos.X - Centre.X, Pos.Y - Centre.Y, 0.f).GetSafeNormal();
	const FVector D = Dir.GetSafeNormal2D();
	if (FVector::DistSquared2D(Pos, Centre) < FMath::Square(Radius * 0.97f) || FVector::DotProduct(D, Out) <= 0.f)
	{
		return D;
	}
	const FVector Along = D - Out * FVector::DotProduct(D, Out);
	return Along.SizeSquared() > 1e-4f ? Along.GetSafeNormal() : FVector(-Out.Y, Out.X, 0.f);
}
