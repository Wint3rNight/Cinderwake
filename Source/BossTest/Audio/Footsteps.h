// Footsteps read from the animation: a foot plants when its bone comes down near the floor after it was lifted. The
// clips have no notifies, and reading the pose keeps the steps in time at any speed. Two heights (rise past the upper
// one, then come down past the lower one) keep a foot resting near the edge from ticking every frame.
#pragma once

#include "CoreMinimal.h"

struct BOSSTEST_API FFootstepDetector
{
	// Centimetres of the foot bone above the floor.
	float UpHeight = 22.f;   // a planted foot has to rise past this before it can plant again
	float DownHeight = 14.f; // a lifted foot that comes down past this has planted
	float MinSpeed = 60.f;   // cm/s over the ground; slower, a plant makes no sound (standing, turning on the spot)
	float MinInterval = 0.18f; // seconds between two steps of the same foot

	// One frame: each foot's height over the floor, the speed over the ground, and whether he's on the ground.
	// Returns which feet planted: bit 0 the left, bit 1 the right.
	int32 Update(float LeftHeight, float RightHeight, float Speed, bool bGrounded, float Dt);

	void Reset();

private:
	bool bLifted[2] = { false, false };
	float SinceStep[2] = { 1000.f, 1000.f };
};
