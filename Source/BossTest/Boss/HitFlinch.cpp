#include "Boss/HitFlinch.h"

float HitFlinch::Envelope(float T, float Amplitude, float Rise, float Fall)
{
	if (T < 0.f || Amplitude <= 0.f)
	{
		return 0.f;
	}
	if (T < Rise)
	{
		return Amplitude * FMath::Sin(HALF_PI * T / FMath::Max(Rise, 1e-4f)); // quick at first, slowing into the peak
	}
	const float Back = (T - Rise) / FMath::Max(Fall, 1e-4f);
	if (Back >= 1.f)
	{
		return 0.f;
	}
	const float Left = 1.f - Back;
	return Amplitude * Left * Left * (3.f - 2.f * Left); // ease back to rest
}

float HitFlinch::RiseTimeFor(float Current, float Amplitude, float Rise)
{
	if (Amplitude <= 0.f || Current <= 0.f)
	{
		return 0.f;
	}
	return Rise * FMath::Asin(FMath::Clamp(Current / Amplitude, 0.f, 1.f)) / HALF_PI;
}

float HitFlinch::HoldStrain(float T, float LeanMax, float LeanTime, float Tremble)
{
	if (T <= 0.f)
	{
		return 0.f;
	}
	const float L = FMath::Clamp(T / FMath::Max(LeanTime, 1e-3f), 0.f, 1.f);
	const float Lean = LeanMax * L * L * (3.f - 2.f * L);
	// Two sines at unrelated rates read as a strain, not a vibration.
	const float Shake = 0.6f * FMath::Sin(2.f * PI * 7.3f * T) + 0.4f * FMath::Sin(2.f * PI * 11.9f * T + 1.3f);
	const float FadeIn = FMath::Clamp(T / 0.15f, 0.f, 1.f);
	return Lean + Tremble * Shake * FadeIn;
}

float HitFlinch::StruggleShake(float T, float Length, float Shake)
{
	if (T <= 0.f || T >= Length || Length <= 0.f)
	{
		return 0.f;
	}
	// Effort grows toward the moment the weapon comes free, then a quick fade over the last tenth so the haul takes over.
	const float Build = FMath::Clamp(T / Length, 0.f, 1.f);
	const float Fade = FMath::Clamp((Length - T) / (Length * 0.1f), 0.f, 1.f);
	const float Wave = 0.55f * FMath::Sin(2.f * PI * 9.1f * T) + 0.45f * FMath::Sin(2.f * PI * 14.3f * T + 0.7f);
	return Shake * (0.35f + 0.65f * Build) * Fade * Wave;
}

FVector HitFlinch::AxisFor(const FVector& HitDirComponent)
{
	return FVector::CrossProduct(FVector::UpVector, FVector(HitDirComponent.X, HitDirComponent.Y, 0.f)).GetSafeNormal();
}

void HitFlinch::Apply(FTransform (&Chain)[5], const FVector& AxisComponent, float AngleDeg, float LowerShare)
{
	if (AxisComponent.IsNearlyZero() || FMath::IsNearlyZero(AngleDeg))
	{
		return;
	}
	// Each bone's rotation in component space (a child's is its own rotation times its parent's).
	FQuat Comp[5];
	Comp[0] = Chain[0].GetRotation();
	for (int32 i = 1; i < 5; ++i)
	{
		Comp[i] = Comp[i - 1] * Chain[i].GetRotation();
	}
	const float Radians = FMath::DegreesToRadians(AngleDeg);
	const FQuat Lower(AxisComponent, Radians * LowerShare);
	const FQuat Full(AxisComponent, Radians);
	// spine_02 turns by part of the angle and spine_03 by the full angle. Each local rotation is recomputed under its
	// turned parent, so the bones above follow along and nothing below spine_02 moves.
	const FQuat New2 = Lower * Comp[3];
	const FQuat New3 = Full * Comp[4];
	Chain[3].SetRotation((Comp[2].Inverse() * New2).GetNormalized());
	Chain[4].SetRotation((New2.Inverse() * New3).GetNormalized());
}
