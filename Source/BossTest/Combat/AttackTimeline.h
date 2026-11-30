// Turns an attack's timing in real seconds into a time in its animation clip.
// The game clock is in charge: the animation is posed to whatever clip time this works out.
#pragma once

#include "CoreMinimal.h"
#include "Combat/CombatTypes.h"

enum class EAttackPhase : uint8 { Windup, Hold, Active, Recovery, Done };
enum class EAttackSpan : uint8 { LeadIn, Main, Tail }; // which clip an attack is on: up to three per attack

struct FAttackTiming
{
	// Real seconds
	float Windup = 0.f;      // from the start to the active window, including the hold
	float Hold = 0.f;        // frozen time inside the windup
	float HoldEase = 0.f;    // an eased hold reaches its stop after this long, then holds still; 0 = it eases over the whole hold
	float Active = 0.f;
	float Recovery = 0.f;
	float ChainFrom = -1.f;  // the next attack may start from here (-1 = never)

	// Clip seconds (times inside the animation)
	float ClipStartAt = 0.f; // the windup starts here, to skip the start of a borrowed clip; 0 = the clip's start
	float ClipHoldAt = 0.f;  // the pose held during the hold (<= ClipActiveStart)
	float ClipHoldTo = 0.f;  // set past ClipHoldAt, the hold slowly moves on to this pose instead of freezing (<= ClipActiveStart)
	float ClipActiveStart = 0.f;
	float ClipActiveEnd = 0.f;
	float ClipEnd = 0.f;

	// A hold inside the recovery (real seconds), still or creeping from ClipRecoveryHoldAt to ClipRecoveryHoldTo
	float RecoveryHold = 0.f;
	float ClipRecoveryHoldAt = 0.f;
	float ClipRecoveryHoldTo = 0.f;

	// Other clips around the main one, in their own clip seconds. The timeline treats them as one long clip: the
	// lead-in just before ClipStartAt, the tail just after ClipEnd. Hold markers use that long clip's time.
	float LeadInFrom = 0.f;  // a lead-in when LeadInTo > LeadInFrom
	float LeadInTo = 0.f;
	float TailFrom = 0.f;    // a tail when TailTo > TailFrom
	float TailTo = 0.f;

	bool bEaseIntoHold = false; // the raise slows smoothly into the held pose instead of stopping dead
	float Total() const { return Windup + Active + Recovery; } // free to move or dodge from here
};

struct FAttackSample
{
	EAttackPhase Phase = EAttackPhase::Windup;
	float ClipTime = 0.f;    // the extended clip coordinate (the main clip's own time while on it)
	EAttackSpan Span = EAttackSpan::Main;
	float SpanTime = 0.f;    // the time inside that span's clip
	bool bChainOpen = false;
	bool bFree = false;
};

FAttackSample EvaluateAttack(const FAttackTiming& T, float Time);

// The windup hold in real seconds from the start (Start == End when there's none).
struct FHoldWindow
{
	float Start = 0.f;
	float End = 0.f;
};
FHoldWindow GetHoldWindow(const FAttackTiming& T);

// Makes one play of an attack a bit longer or shorter: a longer hold moves the strike and everything after it.
// With no hold, the windup itself stretches instead.
void AddHoldTime(FAttackTiming& T, float Extra);

// True if any part of [From, To] falls inside the active window, so a long frame never skips it.
bool ActiveOverlap(const FAttackTiming& T, float From, float To);

// The attacker's armour in each phase: windup and hold get the windup armour, the hit window gets the active
// armour, recovery has none.
EArmor ArmorAt(EAttackPhase Phase, EArmor WindupArmor, EArmor ActiveArmor);

// When an attack's lunge runs, in real seconds from the start: from StartsBeforeActive before the
// active window to EndsIntoActive (a fraction) of the way through it.
struct FLungeWindow
{
	float Start = 0.f;
	float Duration = 0.f;
};
FLungeWindow LungeWindow(const FAttackTiming& T, float StartsBeforeActive, float EndsIntoActive);

// The branch point (the charged heavy): until the owner decides, the attack stops exactly at BranchAt and waits there.
struct FBranchStep
{
	float Step = 0.f;
	bool bReachedBranch = false;
};
FBranchStep StepToBranch(float Elapsed, float Step, float BranchAt, bool bResolved);

// A branch must come before anything happens, a little before the windup ends. On the same clip both timings must
// be at the same pose at BranchAt; a version on another clip crossfades in, so its pose is free. Messages start
// with "Error:".
TArray<FString> ValidateBranch(const FAttackTiming& Mine, const FAttackTiming& Variant, bool bSameClip, float BranchAt);

// How high an attack lifts its owner T seconds in: up to Height by RiseUntil (fast at first), held, then down over the
// last DropTime of the windup (gathering speed), and 0 from the hit window on. 0 everywhere when Height is 0.
float RiseOffsetAt(float T, float Windup, float Height, float RiseUntil, float DropTime);

// Largest step an attack moves forward in one frame, so a hitch can never skip over a hit window.
float ClampAttackStep(float DeltaSeconds);

// Messages starting "Error:" (unusable data) or "Warning:" (a part stretched so much it looks like slow motion).
TArray<FString> ValidateTiming(const FAttackTiming& T);
