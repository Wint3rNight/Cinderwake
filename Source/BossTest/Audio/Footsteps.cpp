#include "Audio/Footsteps.h"

int32 FFootstepDetector::Update(float LeftHeight, float RightHeight, float Speed, bool bGrounded, float Dt)
{
	int32 Planted = 0;
	const float Heights[2] = { LeftHeight, RightHeight };
	for (int32 Foot = 0; Foot < 2; ++Foot)
	{
		SinceStep[Foot] += Dt;
		if (!bGrounded)
		{
			// In the air (thrown by a knockdown) nothing plants, and landing doesn't count as a step.
			bLifted[Foot] = false;
			continue;
		}
		if (Heights[Foot] > UpHeight)
		{
			bLifted[Foot] = true;
		}
		else if (bLifted[Foot] && Heights[Foot] < DownHeight)
		{
			bLifted[Foot] = false;
			if (Speed >= MinSpeed && SinceStep[Foot] >= MinInterval)
			{
				Planted |= 1 << Foot;
				SinceStep[Foot] = 0.f;
			}
		}
	}
	return Planted;
}

void FFootstepDetector::Reset()
{
	bLifted[0] = bLifted[1] = false;
	SinceStep[0] = SinceStep[1] = 1000.f;
}
