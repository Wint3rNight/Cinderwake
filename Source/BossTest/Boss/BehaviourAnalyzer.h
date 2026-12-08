// Watches what the player does and keeps a score for each habit, like dodging a lot or keeping away. It sees
// everything a moment late, like a real opponent. It decides nothing: the boss's director uses the scores to make
// the answer to a habit a bit more likely.
#pragma once

#include "CoreMinimal.h"

enum class EBossHabit : uint8 { Dodging, Attacking, Disengaged, Circling, HealingAtRange, HitAndRun };
constexpr int32 BossHabitCount = 6;

constexpr uint8 HabitBit(EBossHabit H) { return static_cast<uint8>(1u << static_cast<uint8>(H)); }
BOSSTEST_API const TCHAR* HabitName(int32 Habit);

struct FHabitSnapshot
{
	float Scores[BossHabitCount] = {};
	float Get(EBossHabit H) const { return Scores[static_cast<int32>(H)]; }
	void Set(EBossHabit H, float Value) { Scores[static_cast<int32>(H)] = Value; }
};

// How much each habit can boost the moves that answer it, at most.
struct FHabitCaps
{
	float Values[BossHabitCount] = { 1.6f, 1.5f, 1.5f, 1.4f, 1.3f, 1.3f };
};

// How much to boost a move that answers the habits in Mask. Only the strongest habit counts; boosts don't stack.
// OutDriver gets which habit it was, or -1 if none.
BOSSTEST_API float HabitScale(uint8 Mask, const FHabitSnapshot& Habits, const FHabitCaps& Caps, int32* OutDriver = nullptr);

// One frame of what he can see of the player.
struct FPlayerObservation
{
	float Dt = 0.f;
	float EdgeCm = 0.f;                 // capsule edge to capsule edge
	FVector2D ToPlayer = FVector2D::ZeroVector;      // from his centre to the player's, cm
	FVector2D PlayerVelocity = FVector2D::ZeroVector; // the player's own velocity, cm/s
	bool bBossNeutral = false;          // he isn't attacking, staggered or recoiling
	bool bDodgeStarted = false;         // a dodge began this frame (a chained re-dodge counts)
	bool bAttackStarted = false;        // an attack began this frame (a chained hit counts)
	bool bHealing = false;              // the player is in the heal
	bool bLandedHit = false;            // the player's hit landed on him this frame
};

// Settings for how each habit is measured.
struct FAnalyzerTuning
{
	float TimeConstant = 6.f;           // each score is an average over roughly this many seconds, so a couple of dodges aren't a habit
	float PerceptionDelay = 0.25f;      // how late he sees you, in seconds, so he can't react to button presses
	float DodgeWindow = 4.f;            // dodges are counted over this many seconds; DodgeFull of them is a full score
	float DodgeFull = 3.f;
	float AttackWindow = 5.f;           // attacks started while he's idle, counted over this many seconds
	float AttackFull = 4.f;
	float FarFrom = 600.f;              // keeping away: at least this far from him (cm)...
	float RunSpeed = 300.f;             // ...and moving faster than this (cm/s)
	float CircleRate = 60.f;            // circling: moving around him faster than this (degrees per second)...
	float CircleWithin = 600.f;         // ...while closer than this (cm); further out it counts as keeping away
	float HealRangeFrom = 600.f;        // a heal started further away than this (cm) counts as healing at range
	float HealFull = 1.f;
	float HitRunDistance = 500.f;       // hit and run: backing off more than this (cm), more than one dodge...
	float HitRunWindow = 1.5f;          // ...within this many seconds of landing a hit
	float HitRunFull = 3.f;
};

class BOSSTEST_API FBehaviourAnalyzer
{
public:
	void Init(const FAnalyzerTuning& InTuning) { Tuning = InTuning; Reset(); }
	float GetPerceptionDelay() const { return Tuning.PerceptionDelay; } // how late he sees anything you do
	void Reset();   // forget everything, for a new attempt

	// Takes one frame of what he sees. It only counts once it's PerceptionDelay old.
	void Observe(const FPlayerObservation& Obs);
	const FHabitSnapshot& GetSnapshot() const { return Snapshot; }
	bool IsHealingSeen() const { return bHealSeen; }   // the player is healing, as far as he can tell yet
	int32 GetHealsSeen() const { return HealsSeen; }

private:
	void Apply(const FPlayerObservation& Obs);

	struct FQueued
	{
		double Time = 0.0;
		FPlayerObservation Obs;
	};
	FAnalyzerTuning Tuning;
	TArray<FQueued> Pending;
	double Clock = 0.0;
	// How often things happened lately (per second) and how much of the time they're happening (0 to 1).
	float DodgeRate = 0.f;
	float AttackRate = 0.f;
	float HealRate = 0.f;
	float HitRunRate = 0.f;
	float Disengaged = 0.f;
	float Circling = 0.f;
	bool bHealSeen = false;
	int32 HealsSeen = 0;
	bool bHitRunArmed = false;
	float SinceHit = 0.f;
	float HitFromEdge = 0.f;
	FHabitSnapshot Snapshot;
};
