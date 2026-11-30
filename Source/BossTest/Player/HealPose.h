// Which moment of the heal clip to show at each moment of the heal. Plain C++ so it's unit tested.
#pragma once

#include "CoreMinimal.h"

struct FHealPose
{
	float RiseTime = 0.25f;   // heal seconds to reach the held pose
	float LandAt = 1.30f;     // heal second the health lands
	float Cast = 1.70f;       // heal second it ends
	float ClipHoldFrom = 0.20f;
	float ClipHoldTo = 0.40f;
	float ClipEnd = 0.97f;

	// He raises his hand (clip 0 to ClipHoldFrom), holds it while the heal channels (a slow creep to ClipHoldTo, so the
	// pose stays alive), and lowers it in the tail after the health lands (ClipHoldTo to ClipEnd).
	float ClipTime(float HealTime) const
	{
		const float T = FMath::Max(0.f, HealTime);
		if (T < RiseTime)
		{
			return FMath::Lerp(0.f, ClipHoldFrom, T / FMath::Max(RiseTime, KINDA_SMALL_NUMBER));
		}
		if (T < LandAt)
		{
			return FMath::Lerp(ClipHoldFrom, ClipHoldTo, (T - RiseTime) / FMath::Max(LandAt - RiseTime, KINDA_SMALL_NUMBER));
		}
		const float Tail = FMath::Clamp((T - LandAt) / FMath::Max(Cast - LandAt, KINDA_SMALL_NUMBER), 0.f, 1.f);
		return FMath::Lerp(ClipHoldTo, ClipEnd, Tail);
	}
};
