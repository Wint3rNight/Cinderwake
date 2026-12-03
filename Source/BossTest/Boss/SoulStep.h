// Soul Step: where Sevarog's burst to the side takes him. Plain C++ with no engine state, so it's tested on its own.
#pragma once

#include "CoreMinimal.h"

// Which way he steps. The step action's versions come in this order.
enum class ESoulStepSide : uint8 { Left, Right, Back };

struct FSoulStepInputs
{
	FVector Boss = FVector::ZeroVector;
	FVector Player = FVector::ZeroVector;
	FVector PlayerVelocity = FVector::ZeroVector;
	float BossRadius = 86.f;
	float PlayerRadius = 35.f;
	FVector ArenaCentre = FVector::ZeroVector;
	float ArenaRadius = 0.f;      // how far from the centre he may stand (cm); 0 = no arena
	float Distance = 250.f;       // how far he steps (cm)
	float MinGap = 150.f;         // a sideways step ends at least this far from you, edge to edge (cm)
	float HugGap = 60.f;          // closer than this, edge to edge, and he steps straight back instead (cm)
	float CirclingSpeed = 150.f;  // your speed across his view (cm/s) that counts as circling: he steps the way you're going
	bool bPreferRight = false;    // the coin toss when neither side is better
};

struct FSoulStepChoice
{
	ESoulStepSide Side = ESoulStepSide::Left;
	FVector End = FVector::ZeroVector;
};

// Whether he sidesteps one of your attacks (phase two, rare, after Isshin): only a slow one he's just seen start, while
// he's free, with you close or at mid range in front or to his side, room to go, his last sidestep long enough ago,
// and the roll under the chance.
struct FSidestepInputs
{
	bool bSlowAttackSeen = false;  // one of your slow attacks started a quarter second ago (he's just seen it)
	bool bFree = false;            // he isn't attacking, staggered or busy, and his step is off cooldown
	float EdgeCm = 0.f;
	float AngleDeg = 0.f;          // 0 = straight ahead of him
	bool bRoom = false;
	float SinceLast = 1000.f;      // seconds since his last sidestep
	float Cooldown = 15.f;
	float Chance = 0.3f;
	float Roll = 1.f;              // 0 to 1, random
	float MaxEdge = 380.f;         // as far as his step's string can follow
};
BOSSTEST_API bool ShouldSidestep(const FSidestepInputs& In);

// Every place he could step, best first, all inside the arena. A sideways step goes round you, so you stay in front of
// him: toward the way you're circling, otherwise toward the side with more room. If you're hugging him he steps straight
// back first. Empty when nowhere fits. The caller checks each path is clear and takes the first that is.
BOSSTEST_API TArray<FSoulStepChoice, TInlineAllocator<3>> PlanSoulStep(const FSoulStepInputs& In);
