// The small flinch Sevarog makes when your hit lands. His armour means he doesn't stop swinging, so instead his
// upper body tilts away from the hit and springs back, on top of whatever animation is playing.
#pragma once

#include "CoreMinimal.h"

namespace HitFlinch
{
	// How far he's tilted T seconds after a hit: up quickly over Rise, back down over Fall, then nothing.
	BOSSTEST_API float Envelope(float T, float Amplitude, float Rise, float Fall);

	// Lets a new hit carry on from the current tilt instead of snapping back to zero.
	BOSSTEST_API float RiseTimeFor(float Current, float Amplitude, float Rise);

	// The axis to tilt around so the chest leans the way the hit was going. Zero for a hit straight up or down.
	BOSSTEST_API FVector AxisFor(const FVector& HitDirComponent);

	// Tilts the upper spine by AngleDeg around Axis. Chain is root, pelvis, spine_01, spine_02, spine_03.
	// LowerShare of the tilt goes to spine_02 and the rest to spine_03, so the bend spreads over the chest.
	BOSSTEST_API void Apply(FTransform (&Chain)[5], const FVector& AxisComponent, float AngleDeg, float LowerShare = 0.4f);

	// The strain while he holds a swing up: he leans back a little over LeanTime and trembles slightly.
	// T is seconds into the hold. It's only visual; the swing's timing doesn't change.
	BOSSTEST_API float HoldStrain(float T, float LeanMax, float LeanTime, float Tremble);

	// The shake while he works a stuck weapon free: it builds up through the struggle and is hardest just before the
	// weapon comes free, then stops. T is seconds into the struggle, Length its whole length. Only visual.
	BOSSTEST_API float StruggleShake(float T, float Length, float Shake);
}
