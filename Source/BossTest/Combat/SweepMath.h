// How finely a weapon sweep samples space, so fast swings can't pass through a target between frames.
#pragma once

#include "CoreMinimal.h"

// How many steps between last frame's blade and this frame's, so a fast swing can't skip past a target.
int32 SweepSubsteps(float MaxEndpointTravel, float Radius);

// How many spheres to place along the blade.
int32 BladeSampleCount(float BladeLength, float Radius);
