// Makes the boss's decisions in phase one: what to do next, which combo to play, and every timer behind that.
// The character tells it what it sees (distance, angle, the player's habits), does what it's told and reports back.
#pragma once

#include "CoreMinimal.h"
#include "Math/RandomStream.h"
#include "Boss/BehaviourAnalyzer.h"

enum class EBossBand : uint8 { Close, Medium, Far, Extreme };
enum class EBossAngleBand : uint8 { Front, Side, RearQuarter, Behind };
enum class EBossMove : uint8 { Wait, Attack, Approach, Circle, Reposition, Turn };

// Where the player has to be for an action to be allowed.
enum class EBossAngleRule : uint8
{
	FrontAndSides,      // melee: in front or to his side
	FrontOnly,          // Soul Mark, Judgment Slam
	FrontSidesAndRear,  // Reverse Sweep: also behind him, with its own weight there
	Any,                // Executioner's Advance
};

// How much he wants an action at each distance.
struct FBossBandWeights
{
	float Close = 0.f;
	float Medium = 0.f;
	float Far = 0.f;
	float Extreme = 0.f;
	float Get(EBossBand Band) const
	{
		return Band == EBossBand::Close ? Close : Band == EBossBand::Medium ? Medium : Band == EBossBand::Far ? Far : Extreme;
	}
};

// A move a string can go on into after another, and how much he wants it there.
struct FBossChainOption
{
	int32 Action = 0;
	float Weight = 1.f;
	int32 Link = -1;                    // the link's own index in the character's data (-1: the same as here)
};

// One action as the director sees it. Id is its index in the character's action list.
struct FBossOption
{
	int32 Id = 0;
	float MinRange = 0.f;               // cm, edge to edge
	float MaxRange = 0.f;
	EBossAngleRule Angle = EBossAngleRule::FrontAndSides;
	float RearWeight = 1.f;             // FrontSidesAndRear: weight multiplier when you're behind him
	FBossBandWeights Weights;
	float Cooldown = 0.f;
	bool bNeedsPunishTrigger = false;   // only when he wants to punish you, and only to start a combo
	uint8 Habits = 0;                   // the habits it answers (HabitBit)
	bool bIsStep = false;               // a quick step (Soul Step): only ever opens one of its combos, needs room, never while you attack
	int32 Majors = 1;                   // how many big attacks it counts as, toward his next breather
	TArray<FBossChainOption> Chains;    // what a string can go on into after it (none: it ends the string)
	float FirstHit = 0.f;               // seconds from its start to the soonest its first step goes active
	bool bSummonsSouls = false;         // Harvested Souls: only when he's nearly out of souls
};

// A combo: the first attack and its follow-ups, by action id.
struct FBossComboOption
{
	int32 Id = 0;
	int32 Opener = 0;
	TArray<int32> FollowUps;
	float Weight = 1.f;
	float Cooldown = 0.f;               // seconds before it can be picked again
	bool bNeedsFreshBeat = false;       // only right after a breather, so he never strings too many swings without a break
	bool bNeedsSeen = false;            // only once its opener and every follow-up have played this attempt
	int32 Majors = 1;                   // how many big attacks it counts as, toward his next breather
	uint8 Habits = 0;                   // the habits it answers
};

struct FBossPerception
{
	float EdgeCm = 0.f;                 // edge to edge
	float AngleDeg = 0.f;               // 0 = straight ahead of him, 180 = behind
	bool bPlayerDown = false;
	bool bPunishTrigger = false;        // you keep landing hits, or keep attacking while he's idle
	bool bAnswerHeal = false;           // he can see you healing: he attacks, or chases if you're far
	float AwaySpeed = 0.f;              // cm/s you're moving away from him (negative: toward him)
	bool bPlayerAttacking = false;      // you're attacking, or were a quarter second ago (what he has seen)
	bool bStepRoom = true;              // a step has somewhere clear to go
	FHabitSnapshot Habits;              // the player's habit scores
	int32 SoulsReady = 0;               // his souls circling him, ready to go
	float SoulsBusyFor = 0.f;           // seconds until the souls he's let go have all reached you (0: none on the way)
	float SoulsLowFor = 0.f;            // seconds he's had fewer souls ready than SummonBelow (phase two's start counts as running low)
};

struct FBossDecision
{
	EBossMove Move = EBossMove::Wait;
	int32 Action = -1;                  // when Move == Attack
	float Duration = 0.f;               // movements: how long at most
	int32 CircleSign = 1;               // Circle: which way round
	bool bReadingBeat = false;          // a habit drove this pick: he shows he noticed before attacking
	int32 Habit = -1;                   // the habit behind the pick's modifier (-1: none)
	float HabitModifier = 1.f;
	FString Why;                        // the scored options, for the log
};

struct FBossDirectorTuning
{
	float CloseMax = 250.f;             // cm; where Close ends. Medium, Far and Extreme follow
	float MediumMax = 600.f;
	float FarMax = 1000.f;
	float BandHysteresis = 20.f;
	float FrontAngle = 45.f;
	float SideAngle = 90.f;
	float RearAngle = 135.f;
	float AngleHysteresis = 5.f;
	FBossBandWeights ApproachWeights = { 0.f, 0.8f, 1.0f, 1.0f };
	FBossBandWeights CircleWeights = { 0.8f, 1.0f, 0.5f, 0.f };
	FBossBandWeights RepositionWeights = { 0.25f, 0.f, 0.f, 0.f }; // backing off on purpose, so his mid-range moves get used
	float MustAttackAfter = 2.5f;       // seconds without attacking after which a movement never beats an attack that fits
	float StopShare = 0.5f;             // when picking a combo: how much stopping after the first attack weighs against its combos
	float CommitPause = 0.25f;          // the commitment cooldown after any action
	float Breather = 1.0f;              // a pause after every second big attack: your window to hit back
	int32 MajorsBeforeBreather = 2;
	float NeutralClearsMajors = 1.0f;   // this long without attacking also counts as a breather
	float CircleMin = 1.2f;
	float CircleMax = 2.6f;
	float RepositionMin = 0.7f;
	float RepositionMax = 1.3f;
	float ApproachMax = 3.0f;
	float PursuitAfter = 4.0f;          // seconds of you staying far away before he chases you (half that while you run away)
	float FleeingSpeed = 150.f;         // cm/s away from him that counts as running away: it fills the chase timer twice as
	                                    // fast, and a chase that has caught up to medium range carries on while you keep running
	float RedecideAfter = 0.4f;         // a movement re-decides on a band change only after this long in it
	int32 RepetitionWindow = 5;         // how many of his recent attacks count when avoiding repeats
	FHabitCaps HabitCaps;               // how much each habit can boost its answers
	float ReadingScore = 0.6f;          // how strong a habit must be before he shows he's noticed it
	float ReadingCooldown = 20.f;       // seconds before he shows he's noticed the same habit again
	float PursuitHabit = 0.6f;          // if keeping away is this strong a habit, he chases as soon as you're far
	float HealChaseFrom = 800.f;        // if you heal further away than this (cm), he may chase instead of attacking
	TArray<float> ChainChances;         // strings: the chance he goes on after move 1, 2, 3... (past the end: he stops)
	bool bChainOnlySeen = false;        // a string only goes on into moves you've already seen this attempt
	float SoulHitGap = 0.7f;            // no hit of his lands within this many seconds after a soul reaches you
	int32 SummonBelow = 2;              // Harvested Souls only while he has fewer souls than this ready
	float SummonAfterLow = 0.f;         // ...and only once he's had that few for this many seconds
	float StepAwaySpeed = 200.f;        // cm/s: moving away from him faster than this, he never steps (what follows couldn't reach you)
};

// Letting souls go (phase two): at one of his decisions, or when a string ends with you backed off, he may send one
// or two of the souls circling him. Rarely up close, mostly at range; never while you're down, never so soon after his
// own hit that the two land closer than the hit gap.
struct FSoulVolleyInputs
{
	int32 Ready = 0;                    // souls circling him, ready to go
	EBossBand Band = EBossBand::Close;
	bool bStringEnd = false;            // a string just ended: only if you've backed off to mid range or further
	bool bPlayerDown = false;
	float CooldownLeft = 0.f;           // seconds until he may let souls go again
	float Arrival = 0.f;                // seconds a soul let go now takes to reach you
	float SinceOwnHit = 1000.f;         // seconds since his last hit window ended
	float HitGap = 0.7f;
	FBossBandWeights Chances = { 0.1f, 0.4f, 0.75f, 0.75f }; // the chance at each distance
	float HabitScale = 1.f;             // keeping away and healing far off make it likelier
	float PairChance = 0.35f;           // two instead of one
	float Roll = 0.f;                   // 0 to 1, random
	float PairRoll = 0.f;               // 0 to 1, random
};

// The aura circle: a rare moment where he circles you instead of taking a breather. He only does it when he's been winning.
struct FPostureInputs
{
	int32 RecentHitsOnPlayer = 0;       // his hits that landed in the last window
	bool bRecentKnockdown = false;      // he knocked you down in the last window
	float SinceLastPosture = 1000.f;    // seconds
	EBossBand Band = EBossBand::Close;
	EBossAngleBand Angle = EBossAngleBand::Front;
	bool bPursuit = false;
	float SincePlayerAttack = 1000.f;   // seconds since you were last attacking
	bool bBeatBroken = false;           // a hit just broke his beat
	float Roll = 0.f;                   // 0 to 1, random
};

struct FPostureRules
{
	int32 HitsNeeded = 2;
	float Cooldown = 60.f;
	float QuietFor = 2.f;
	float Chance = 0.5f;
};

BOSSTEST_API bool ShouldPosture(const FPostureInputs& In, const FPostureRules& Rules);
BOSSTEST_API int32 PlanSoulVolley(const FSoulVolleyInputs& In); // how many souls he lets go: 0, 1 or 2

class BOSSTEST_API FBossDirector
{
public:
	void Init(TArray<FBossOption> InOptions, TArray<FBossComboOption> InCombos, const FBossDirectorTuning& InTuning);
	// New pause, breather and stop weight, keeping everything he remembers.
	void SetPauses(float InCommitPause, float InBreather, float InStopShare)
	{
		Tuning.CommitPause = InCommitPause;
		Tuning.Breather = InBreather;
		Tuning.StopShare = InStopShare;
	}
	void Reset();   // forget everything for a new attempt, but keep the moves

	// Called every frame to update distances, cooldowns and timers. Returns true when the distance band changed.
	bool Observe(const FBossPerception& P, bool bNeutral, float Dt);
	FBossDecision Decide(const FBossPerception& P, FRandomStream& Rng);
	// When an attack starts: pick one of its combos, or -1 to stop after it.
	int32 RollCombo(int32 Opener, FRandomStream& Rng) const;
	// At a string's chain point, after From, the Length-th move of the string: what he goes on into, or -1 to stop.
	// Only moves that fit right now (in reach, roughly in front, off cooldown, not From again), by link weight and
	// his distance weights. The less likely the longer the string; a step always goes on if anything fits.
	// OutLink gets the picked link's index in the character's data.
	int32 PickChain(int32 From, int32 Length, const FBossPerception& P, FRandomStream& Rng, int32* OutLink = nullptr) const;
	void NoteChained(int32 Action);                  // a move a string went on into: it counts toward repeats and his breather
	// Whether the action fits right now: range, angle, and for a first attack its cooldown.
	bool IsValidNow(int32 Action, const FBossPerception& P, bool bAsFollowUp) const;

	void NoteCommitted(int32 Opener, int32 Combo);  // remembers what he just committed to, so he doesn't repeat it too much
	void NoteStepStarted(int32 Action);              // an action starts playing: its cooldown begins
	float PauseAfterAttack();                        // the pause before he decides again (and the count it resets)
	void NoteBeatBroken();                           // a hit ended his pause or movement: the next decision won't circle
	float PauseEndAfterHit(float PauseStart, float PauseLength, float Now) const; // a hit shortens his pause, but not below a minimum
	bool ShouldRedecide(EBossMove Move, float TimeInMove) const; // whether to rethink a movement after the distance band changed
	void NoteNoProgress(EBossMove Move) { ExcludeOnce = Move; }  // that movement sits out the next roll
	bool PursuitActive() const;   // whether he should chase you down right now
	void PinAction(int32 Action) { Pinned = Action; } // tests: that action whenever it fits, no combos or beats (-1 = none)
	float GetReadingCooldownLeft(int32 Habit) const { return Habit >= 0 && Habit < BossHabitCount ? ReadingLeft[Habit] : 0.f; }

	EBossBand GetBand() const { return Band; }
	const FBossDirectorTuning& GetTuning() const { return Tuning; }
	EBossAngleBand GetAngleBand() const { return AngleBand; }
	float GetCooldownLeft(int32 Action) const;
	static int32 ActionKey(int32 Action) { return Action; }
	static int32 ComboKey(int32 Combo) { return 1000 + Combo; }
	float RepetitionScale(int32 Key) const;           // lowers the weight of moves he used recently
	float ComboWeight(int32 Combo) const;             // its weight, lowered if it or its first attack was used recently

private:
	static FBossPerception Touching(FBossPerception P);
	const FBossOption* Find(int32 Action) const;
	bool AngleFits(const FBossOption& O) const;
	float AngleScale(const FBossOption& O) const;
	bool ComboValid(const FBossComboOption& C) const;
	bool StepFits(const FBossOption& O, const FBossPerception& P) const; // a step's own rules (always true for other actions)
	bool SoulsFit(const FBossOption& O, const FBossPerception& P) const; // his souls' rules: the summon, and no hit right on a soul
	EBossBand RawBand(float Edge) const;
	EBossAngleBand RawAngleBand(float Angle) const;

	TArray<FBossOption> Options;
	TArray<FBossComboOption> Combos;
	FBossDirectorTuning Tuning;
	TMap<int32, float> Cooldowns;
	TSet<int32> Seen;                 // actions that have played this attempt
	TArray<int32> History;            // offensive entries, newest last
	int32 LastCombo = -1;
	int32 Majors = 0;
	float NeutralTime = 0.f;
	float FarTime = 0.f;
	bool bFleeing = false;            // from the last Observe: at medium range and still running away
	EBossBand Band = EBossBand::Close;
	EBossAngleBand AngleBand = EBossAngleBand::Front;
	bool bBandKnown = false;
	bool bLastChangeCloser = false;
	bool bJustHit = false;
	EBossMove ExcludeOnce = EBossMove::Wait; // Wait = nothing excluded
	int32 Pinned = -1;
	FHabitSnapshot Habits;            // from the last Observe: combos and pursuit read it
	float ReadingLeft[BossHabitCount] = {};
};
