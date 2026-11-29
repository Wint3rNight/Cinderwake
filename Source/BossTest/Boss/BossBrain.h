// A very simple fallback brain, only used when the boss has no moves set up. His real decisions come from FBossDirector.
#pragma once

#include "CoreMinimal.h"

enum class EBossChoice : uint8 { Wait, Turn, Swing, Approach };

struct FBossPlaceholderTuning
{
	float SwingRange = 430.f;     // cm, edge to edge
	float MeleeAngle = 90.f;      // in front or to his side
};

EBossChoice ChoosePlaceholderAction(float EdgeDistance, float AngleDeg, bool bPlayerDown, const FBossPlaceholderTuning& Tuning = FBossPlaceholderTuning());
