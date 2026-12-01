// How fast to play Feng Mao's walk and jog so his feet keep pace with the ground. Each clip was animated for one speed
// (probe_move_speeds.py measures it from a planted foot). His animation blueprint's blend space holds the walk at
// 1.5 m/s and the jog at 3.6 m/s and blends between them, so the legs move at the blend's speed whatever he does;
// playing them at his real speed divided by that keeps the feet planted. Plain C++ so it's unit tested.
#pragma once

#include "CoreMinimal.h"

struct FLegClips
{
	float WalkAt = 150.f;         // cm/s where his blend space holds the walk
	float JogAt = 360.f;          // cm/s where it holds the jog
	float WalkClipSpeed = 218.f;  // cm/s the walk clip's feet move at
	float JogClipSpeed = 380.f;   // cm/s the jog clip's feet move at
	float MinRate = 0.6f;         // slower looks like slow motion
	float MaxRate = 1.35f;        // faster looks frantic
	float StandingBelow = 30.f;   // cm/s; slower than this he's standing and the legs play normally

	// The speed his legs move at in the blend space when he moves at Speed.
	float ClipSpeedAt(float Speed) const
	{
		const float Alpha = FMath::Clamp((Speed - WalkAt) / FMath::Max(JogAt - WalkAt, 1.f), 0.f, 1.f);
		return FMath::Lerp(WalkClipSpeed, JogClipSpeed, Alpha);
	}

	// How fast to play the legs when he moves at Speed (cm/s).
	float Rate(float Speed) const
	{
		if (Speed < StandingBelow)
		{
			return 1.f;
		}
		return FMath::Clamp(Speed / FMath::Max(ClipSpeedAt(Speed), 1.f), MinRate, MaxRate);
	}
};
