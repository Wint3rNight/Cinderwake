// The player's action rules as a plain state machine with no engine code, so every timing rule is unit tested.
// Each frame it takes the input and the running attack's state and answers with commands; APlayerCharacter carries
// them out (clips, pushes, the attack component).
#pragma once

#include "CoreMinimal.h"
#include "Combat/StaminaModel.h"
#include "Player/InputBuffer.h"
#include "PlayerActions.generated.h"

// The player's tuning numbers. Shown on BP_FengMao so they can be tuned without a rebuild.
USTRUCT(BlueprintType)
struct FPlayerTuning
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Stamina")
	float StaminaMax = 150.f;

	UPROPERTY(EditAnywhere, Category = "Stamina", meta = (ToolTip = "Per second"))
	float StaminaRegenRate = 45.f;

	UPROPERTY(EditAnywhere, Category = "Stamina", meta = (ToolTip = "Seconds after an action ends before stamina comes back (0: at once, as in Dark Souls). A dodge counts as ended once you're free to act (Dodge Lock)"))
	float StaminaRegenDelay = 0.f;

	UPROPERTY(EditAnywhere, Category = "Stamina", meta = (ToolTip = "Seconds after the action that emptied the bar"))
	float ExhaustedRegenDelay = 1.2f;

	UPROPERTY(EditAnywhere, Category = "Stamina", meta = (ToolTip = "Exhausted until stamina is back to this"))
	float ExhaustedUntil = 25.f;

	UPROPERTY(EditAnywhere, Category = "Stamina", meta = (ToolTip = "Per second while sprinting"))
	float SprintDrain = 12.f;

	UPROPERTY(EditAnywhere, Category = "Input", meta = (ToolTip = "Seconds an early press is remembered; attack presses during an attack are held until its chain point"))
	float InputBuffer = 0.18f;

	UPROPERTY(EditAnywhere, Category = "Input", meta = (ToolTip = "A dodge pressed during an attack is held until free only if pressed after the attack's own hit window and within this many seconds of free; earlier it's dropped"))
	float DodgeHoldBeforeFree = 0.45f;

	UPROPERTY(EditAnywhere, Category = "Dodge")
	float DodgeCost = 22.f;

	UPROPERTY(EditAnywhere, Category = "Dodge")
	float BackstepCost = 18.f;

	UPROPERTY(EditAnywhere, Category = "Dodge")
	float DodgeDuration = 0.72f;

	UPROPERTY(EditAnywhere, Category = "Dodge", meta = (ToolTip = "Invulnerable for this long from the dodge's start. Keep it well under Re Dodge At, or mashing dodge stays invulnerable"))
	float DodgeIFrames = 0.30f;

	UPROPERTY(EditAnywhere, Category = "Dodge", meta = (ToolTip = "A dodge attack from here; a held guard, sprint or heal also ends the dodge from here"))
	float DodgeLock = 0.50f;

	UPROPERTY(EditAnywhere, Category = "Dodge", meta = (ToolTip = "Another dodge from here"))
	float ReDodgeAt = 0.50f;

	UPROPERTY(EditAnywhere, Category = "Dodge", meta = (ToolTip = "Steering from here: the push hands its speed over to running"))
	float DodgeSteerAt = 0.40f;

	UPROPERTY(EditAnywhere, Category = "Dodge", meta = (ToolTip = "A dodge pressed this long into a dodge is held for Re Dodge At; earlier presses are dropped"))
	float DodgeHoldFrom = 0.15f;

	UPROPERTY(EditAnywhere, Category = "Dodge", meta = (ToolTip = "A light or heavy coming out in this window after a dodge started is a dodge attack: the quick combo or the leaping slam"))
	float DodgeAttackFrom = 0.50f;

	UPROPERTY(EditAnywhere, Category = "Dodge")
	float DodgeAttackUntil = 0.90f;

	UPROPERTY(EditAnywhere, Category = "Reactions")
	float HitReaction = 0.35f;

	UPROPERTY(EditAnywhere, Category = "Reactions", meta = (ToolTip = "Invulnerable throughout"))
	float Knockdown = 1.4f;

	UPROPERTY(EditAnywhere, Category = "Reactions", meta = (ToolTip = "A dodge pressed this long into a knockdown is held and comes out as it ends; earlier ones are dropped"))
	float KnockdownDodgeHoldFrom = 0.80f;

	UPROPERTY(EditAnywhere, Category = "Heal", meta = (ToolTip = "The whole heal, which you can walk through slowly: the health lands at Heal Land At, then a tail that a dodge or the guard ends; attacks wait for its end"))
	float HealCast = 1.70f;

	UPROPERTY(EditAnywhere, Category = "Heal", meta = (ToolTip = "The health lands here; no dodging out before it"))
	float HealLandAt = 1.30f;

	UPROPERTY(EditAnywhere, Category = "Heal", meta = (ToolTip = "A dodge pressed from here is held until the health lands; earlier ones are refused"))
	float HealDodgeHoldFrom = 1.00f;

	UPROPERTY(EditAnywhere, Category = "Heal", meta = (ToolTip = "After an interrupted heal"))
	float HealRetryDelay = 1.0f;

	UPROPERTY(EditAnywhere, Category = "Heal")
	float HealAmount = 120.f;

	UPROPERTY(EditAnywhere, Category = "Heal")
	int32 HealCharges = 3;

	UPROPERTY(EditAnywhere, Category = "Charged heavy", meta = (ToolTip = "Stamina on top of the heavy's own cost"))
	float ChargeExtraCost = 12.f;

	UPROPERTY(EditAnywhere, Category = "Charged heavy", meta = (ToolTip = "Light and heavy pressed within this many seconds of each other, in either order, give the charged heavy. Keep it under the heavy's decision point and Light 1's hit (both 0.15 s in)"))
	float ChordWindow = 0.10f;

	UPROPERTY(EditAnywhere, Category = "Sprint attack", meta = (ToolTip = "Seconds of sprinting before a light becomes the sprint attack"))
	float SprintAttackAfter = 0.25f;

	UPROPERTY(EditAnywhere, Category = "Guard", meta = (ToolTip = "Seconds to raise the guard before it blocks"))
	float GuardRaiseTime = 0.18f;

	UPROPERTY(EditAnywhere, Category = "Guard", meta = (ToolTip = "Stamina per second while held; no regeneration"))
	float GuardDrain = 10.f;

	UPROPERTY(EditAnywhere, Category = "Guard", meta = (ToolTip = "Stamina per point of a blocked hit's raw damage"))
	float BlockCostPerDamage = 1.5f;

	UPROPERTY(EditAnywhere, Category = "Guard")
	float BlockStun = 0.32f;

	UPROPERTY(EditAnywhere, Category = "Guard", meta = (ToolTip = "Block-stun for a hit that would knock down"))
	float HeavyBlockStun = 0.70f;

	UPROPERTY(EditAnywhere, Category = "Guard", meta = (ToolTip = "The stagger after a block overdraws stamina; the exhaustion clock starts at the break"))
	float GuardBreakStun = 1.0f;

	UPROPERTY(EditAnywhere, Category = "Guard", meta = (ToolTip = "Share of a blocked hit's damage stopped; the rest is chip"))
	float GuardReduction = 0.7f;

	UPROPERTY(EditAnywhere, Category = "Guard", meta = (ToolTip = "Degrees from his front the guard covers"))
	float GuardArc = 60.f;

	UPROPERTY(EditAnywhere, Category = "Perfect guard", meta = (ToolTip = "A blockable hit this long after a fresh guard press, up to Perfect Guard Until, is a perfect guard; sooner is a hit"))
	float PerfectGuardFrom = 0.04f;

	UPROPERTY(EditAnywhere, Category = "Perfect guard", meta = (ToolTip = "Later than this after the press is a normal block"))
	float PerfectGuardUntil = 0.24f;

	UPROPERTY(EditAnywhere, Category = "Perfect guard", meta = (ToolTip = "After a whiffed window (no hit, or released early), presses open no window for this long from the window's end; any hit on you clears it"))
	float PerfectGuardLockout = 0.80f;

	UPROPERTY(EditAnywhere, Category = "Perfect guard", meta = (ToolTip = "Stamina per point of the deflected hit's raw damage"))
	float PerfectGuardCostPerDamage = 0.6f;

	UPROPERTY(EditAnywhere, Category = "Perfect guard")
	float DeflectStun = 0.15f;

	UPROPERTY(EditAnywhere, Category = "Perfect guard", meta = (ToolTip = "Deflect-stun for a hit that would knock down"))
	float HeavyDeflectStun = 0.30f;

	UPROPERTY(EditAnywhere, Category = "Perfect guard", meta = (ToolTip = "Seconds both fighters freeze"))
	float PerfectGuardHitStop = 0.10f;

	UPROPERTY(EditAnywhere, Category = "Perfect guard", meta = (ToolTip = "Seconds both fighters freeze on a hit that would knock down"))
	float HeavyPerfectGuardHitStop = 0.12f;

	UPROPERTY(EditAnywhere, Category = "Perfect guard", meta = (ToolTip = "cm"))
	float DeflectPush = 15.f;

	UPROPERTY(EditAnywhere, Category = "Perfect guard", meta = (ToolTip = "cm, on a hit that would knock down"))
	float HeavyDeflectPush = 35.f;
};

struct FAttackCosts
{
	TArray<float> Lights;           // in combo order
	float Heavy = 0.f;
	float Heavy2 = 0.f;             // the rising uppercut
	TArray<float> DodgeLights;      // the quick combo out of a dodge, in order
	float DodgeHeavy = 0.f;         // the leaping slam out of a dodge
	float SprintAttack = 0.f;
};

enum class EPlayerState : uint8 { Free, Attacking, Dodging, Healing, HitReact, Knockdown, Guard, BlockStun, GuardBroken, Dead };

enum class EPlayerCommand : uint8
{
	StartLight,         // GetLightIndex() says which
	StartHeavy,
	StartDodgeLight,    // the quick combo out of a dodge; GetLightIndex() says which hit
	StartDodgeHeavy,    // the leaping slam out of a dodge
	StartDodge,         // toward the held direction
	StartBackstep,      // no direction held
	EndDodge,           // remove the rest of the dodge's push (an action took over)
	ReleaseDodge,       // the stick took over at Re Dodge At: drop the push, keeping his speed, and let him steer
	StopAttack,
	StartHeal,
	CancelHeal,         // interrupted: the charge is kept
	FinishHeal,         // the heal lands: add Tuning.HealAmount (its clip plays on through the tail)
	EndHeal,            // the heal's tail is over: blend its clip out
	StartSprint,
	StopSprint,
	PlayHitReact,
	PlayKnockdown,
	PlayDeath,
	BeginCharge,        // the chord's heavy at its decision point: switch to the charged heavy
	StartSprintAttack,
	StartGuard,
	StopGuard,
	PlayBlock,
	PlayHeavyBlock,     // a blocked hit that would have knocked down
	PlayGuardBreak,
	EndGuardBreak,      // the break's stagger is over: release its held pose
	PlayDeflect,        // a perfect guard
	PlayHeavyDeflect,   // a perfect guard on a hit that would have knocked down
	ChainHeavy,         // the normal heavy, started from another attack's chain point (it blends in longer)
	ChainHeavyTwo,      // the second heavy (the rising uppercut): the heavy that follows a heavy, the charged heavy or the slam
	StartLightRise,     // Light 1 out of the slam's landing crouch: it stands up first
	StartRiposte,       // a light or heavy while his stagger's finishing window is open: the finishing blow (no stamina,
	                    // invulnerable until free)
	RefuseInput         // a press was refused (a dodge mid-swing, a held attack meeting exhaustion): flash the stamina bar
};

using FPlayerCommands = TArray<EPlayerCommand, TInlineAllocator<4>>;

struct FPlayerFrame
{
	float Dt = 0.f;                 // the actor's own (dilated) time, so hit-stop pauses every clock here
	bool bMoveHeld = false;
	bool bSprintHeld = false;
	bool bAttackRunning = false;    // UAttackComponent::IsAttacking()
	bool bChainOpen = false;        // the running attack's sample
	bool bGuardHeld = false;        // the guard key is down
	bool bGuardPressed = false;     // ...and went down this frame (only a fresh press opens a perfect window)
	bool bAtChargeBranch = false;   // the heavy is held at its cocked pose, waiting for the charge decision (UAttackComponent::IsAtBranch)
	bool bPastActive = false;       // the running attack's own hit window is over (its sample, on the attack's capped clock)
	float TimeToFree = 100.f;       // attack-clock seconds until the running attack frees him
	bool bRiposteReady = false;     // his stagger's finishing window is open and you stand where a press finishes him
};

class BOSSTEST_API FPlayerActions
{
public:
	FPlayerTuning Tuning;     // applied to the stamina model and the buffer by Reset()
	FAttackCosts Costs;
	FStaminaModel Stamina;
	FInputBuffer Buffer;

	// Sorts a press the moment it's made. During an attack, a light or heavy is held until the chain point and a late
	// dodge until free (an early dodge is dropped and cancels a held attack); during a dodge, a light or heavy is held
	// until the lock. One slot: the latest press wins. Otherwise it goes to the buffer.
	void Press(EPlayerInput Input);
	// The running attack's sample for this frame, given before the frame's presses so they're classified against it
	// (Tick also records it, for presses that arrive without a call to this).
	void NoteAttack(bool bPastActive, float TimeToFree);
	FPlayerCommands Tick(const FPlayerFrame& Frame);
	FPlayerCommands OnHit(bool bKnockdown);   // a hit that landed (dodged hits never get here)
	FPlayerCommands OnDeath();
	// A hit the guard stopped (the resolver said Blocked): costs stamina, block-stun, or a guard break.
	FPlayerCommands OnBlock(float RawDamage, bool bHeavyBlock);
	// A hit the resolver called a perfect guard: cheap in stamina, a short deflect-stun, never a guard break.
	FPlayerCommands OnPerfectGuard(float RawDamage, bool bKnockdownHit);
	void Reset();                             // full stamina and charges, free, empty buffer
	void ApplyTuning();                       // copies Tuning into the stamina model and the buffer, keeping the current run

	EPlayerState GetState() const { return State; }
	float GetStateTime() const { return StateTime; }
	int32 GetLightIndex() const { return LightIndex; }
	int32 GetHealCharges() const { return HealCharges; }
	float GetHealProgress() const;            // 0-1 while healing
	bool IsInvulnerable() const;
	bool IsGuardActive() const;               // raised (Guard from GuardRaiseTime) or in block-stun
	bool HasPerfectWindow() const;            // a fresh press raised the guard and its window hasn't passed
	bool IsSprinting() const { return bSprinting; }
	// Free, a dodge handed over to the stick, or healing (at a walk).
	bool CanSteer() const { return State == EPlayerState::Free || State == EPlayerState::Healing || (State == EPlayerState::Dodging && bDodgeReleased); }
	bool IsHealLanded() const { return State == EPlayerState::Healing && bHealLanded; }
	bool IsRiposting() const { return State == EPlayerState::Attacking && bRiposte; }
	// True if a light or heavy pressed now would become the finishing blow (this lights the in-range cue).
	bool CouldRiposte() const;

private:
	bool TryStartBuffered(const FPlayerFrame& Frame, FPlayerCommands& Out);
	// From the running attack's chain point: the held light continues its line, the held heavy is the normal heavy.
	bool TryStartChained(EPlayerInput Input, const FPlayerFrame& Frame, FPlayerCommands& Out);
	bool TryChord(EPlayerInput Input);
	bool TryStartAttack(float Cost, FPlayerCommands& Out);
	// A light or heavy becomes the finishing blow while Frame.bRiposteReady: no stamina spent, but not while exhausted.
	bool TryStartRiposte(const FPlayerFrame& Frame, FPlayerCommands& Out);
	void Enter(EPlayerState NewState);
	void StopSprint(FPlayerCommands& Out);
	void UpdateSprint(const FPlayerFrame& Frame, FPlayerCommands& Out);
	void DropGuard(FPlayerCommands& Out);
	void ClearPerfectWindow();

	EPlayerState State = EPlayerState::Free;
	float StateTime = 0.f;
	float SinceDodge = 100.f;     // since the last dodge or backstep started
	int32 LightIndex = 0;
	// What's running decides which light follows it at the chain point.
	enum class EAttackLine : uint8 { None, Light, DodgeLight, Sprint, Heavy, Heavy2, Slam, Riposte };
	EAttackLine Line = EAttackLine::None;
	EPlayerInput Held = EPlayerInput::None; // the one held press; the latest wins
	float HeldAge = 0.f;
	bool bChainQueued = false;    // a second light during a dodge: the finisher, after the dodge light the first one starts
	bool bRefused = false;        // a press was dropped; shown on the next tick
	bool bLastPastActive = false; // the running attack's last sample, for classifying presses between ticks
	float LastTimeToFree = 100.f;
	int32 HealCharges = 3;
	float HealRetryLeft = 0.f;
	bool bDodgeHeld = false;      // a dodge pressed during a hit reaction, released when it ends
	bool bSprinting = false;
	float SprintTime = 0.f;       // since the sprint started
	bool bChargeable = false;     // the running attack is a normal heavy that can still become a charge
	float SinceLightPress = 100.f; // since light was last pressed, for the chord
	float SinceHeavyPress = 100.f;
	int32 AttackPresses = 0;      // light and heavy presses so far, numbering them
	int32 ChordPress = -1;        // the press that made a chord: the heavy started from it charges
	bool bChordUpgrade = false;   // the chord came while its Light 1 was starting: the heavy takes its place next tick
	float BlockStunTime = 0.f;    // this block-stun's length
	bool bPerfectWindow = false;  // a fresh press raised the guard and its window is still open
	float PerfectWindowAge = 0.f; // since that press
	float PerfectLockoutLeft = 0.f; // after a whiffed window, no new one until this runs out
	EPlayerInput StunHeld = EPlayerInput::None; // a dodge or attack pressed during block- or deflect-stun, for its end
	bool bBusy = false;           // an attack or dodge chain is running: no regeneration
	bool bRiposte = false;        // the running attack is the finishing blow (invulnerable until free)
	bool bDodgeReleased = false;  // this dodge handed over to the stick
	bool bHealLanded = false;     // this heal's health is in: its tail is running
	bool bHealDodgeHeld = false;  // a dodge pressed late in the heal, for when the health lands
};
