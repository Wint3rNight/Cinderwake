// Sevarog, the boss. Every change of his state goes through FBossStateMachine: this class decides what to ask for,
// and OnStateChanged carries out each change in one place (clips, attacks, armour, staggers, death).
// His attacks use the same UAttackComponent as the player's.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Boss/BossDirector.h"
#include "Boss/BossStateMachine.h"
#include "Boss/SoulStep.h"
#include "Boss/Transformation.h"
#include "Combat/Afterimages.h"
#include "Combat/WeaponSounds.h"
#include "BossCharacter.generated.h"

class UAnimMontage;
class UAnimSequenceBase;
class UAttackComponent;
class UAttackDefinition;
class UCombatantComponent;
class UDeliveryComponent;
class UMaterialInterface;
struct FHitOutcome;

// Where the player has to be for an action to be allowed (the editor version of EBossAngleRule).
UENUM()
enum class EBossActionAngle : uint8
{
	FrontAndSides,
	FrontOnly,
	FrontSidesAndRear,
	Any
};

// Which of the player's habits something answers. The stronger that habit, the more likely he picks it.
USTRUCT()
struct FBossHabitCounters
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Habits", meta = (ToolTip = "Dodging a lot"))
	bool bDodging = false;

	UPROPERTY(EditAnywhere, Category = "Habits", meta = (ToolTip = "Attacking while he's idle"))
	bool bAttacking = false;

	UPROPERTY(EditAnywhere, Category = "Habits", meta = (ToolTip = "Keeping away: staying far and running"))
	bool bKeepingAway = false;

	UPROPERTY(EditAnywhere, Category = "Habits", meta = (ToolTip = "Circling him"))
	bool bCircling = false;

	UPROPERTY(EditAnywhere, Category = "Habits", meta = (ToolTip = "Healing from far away"))
	bool bHealingAtRange = false;

	UPROPERTY(EditAnywhere, Category = "Habits", meta = (ToolTip = "Hitting, then running away"))
	bool bHitAndRun = false;

	uint8 Mask() const
	{
		return (bDodging ? HabitBit(EBossHabit::Dodging) : 0) | (bAttacking ? HabitBit(EBossHabit::Attacking) : 0)
			| (bKeepingAway ? HabitBit(EBossHabit::Disengaged) : 0) | (bCircling ? HabitBit(EBossHabit::Circling) : 0)
			| (bHealingAtRange ? HabitBit(EBossHabit::HealingAtRange) : 0) | (bHitAndRun ? HabitBit(EBossHabit::HitAndRun) : 0);
	}
};

// One way an action can play: a single attack or a short sequence of them.
USTRUCT()
struct FBossActionVariant
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Action", meta = (ToolTip = "How likely this version is, compared to the others"))
	float Chance = 1.f;

	UPROPERTY(EditAnywhere, Category = "Action")
	TArray<TObjectPtr<UAttackDefinition>> Steps;

	UPROPERTY(EditAnywhere, Category = "Action", meta = (ToolTip = "Played instead of the first step when he opens with this, rather than going on into it from another move (a slower start you can read). Empty: the first step"))
	TObjectPtr<UAttackDefinition> Opener;

	UPROPERTY(EditAnywhere, Category = "Action", meta = (ToolTip = "The last step's hold gets a random extra between min and max seconds"))
	float HoldExtraMin = 0.f;

	UPROPERTY(EditAnywhere, Category = "Action")
	float HoldExtraMax = 0.f;

	UPROPERTY(EditAnywhere, Category = "Action", meta = (ToolTip = "This version ends the action: no string goes on after it"))
	bool bEndsAlone = false;

	UPROPERTY(EditAnywhere, Category = "Action", meta = (ToolTip = "Habits this version answers: they make it more likely"))
	FBossHabitCounters Counters;
};

// How much he wants an action at each distance.
USTRUCT()
struct FBossActionWeights
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Action")
	float Close = 0.f;

	UPROPERTY(EditAnywhere, Category = "Action")
	float Medium = 0.f;

	UPROPERTY(EditAnywhere, Category = "Action")
	float Far = 0.f;

	UPROPERTY(EditAnywhere, Category = "Action")
	float Extreme = 0.f;
};

// A move a string can go on into, decided at the chain point.
USTRUCT()
struct FBossChainLink
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Chain")
	FName Action;

	UPROPERTY(EditAnywhere, Category = "Chain", meta = (ToolTip = "How much he wants it here, compared to the other links (his distance weights count too)"))
	float Weight = 1.f;

	UPROPERTY(EditAnywhere, Category = "Chain", meta = (ToolTip = "Seconds into the move's recovery this one starts, if later than the move's Chain At. Below 0: at Chain At"))
	float At = -1.f;

	UPROPERTY(EditAnywhere, Category = "Chain", meta = (ToolTip = "This link's own version of the action's first attack, used instead of its usual versions (a sweep that starts at the exact pose the move ends in). Empty: the usual pick"))
	TObjectPtr<UAttackDefinition> Attack;
};

// One of his actions: what it plays, where it's allowed, and how much he wants it.
USTRUCT()
struct FBossAction
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Action")
	FName Name;

	UPROPERTY(EditAnywhere, Category = "Action")
	TArray<FBossActionVariant> Variants;

	UPROPERTY(EditAnywhere, Category = "Action", meta = (ToolTip = "cm, edge to edge"))
	float MinRange = 0.f;

	UPROPERTY(EditAnywhere, Category = "Action", meta = (ToolTip = "cm, edge to edge"))
	float MaxRange = 430.f;

	UPROPERTY(EditAnywhere, Category = "Action")
	EBossActionAngle Angle = EBossActionAngle::FrontAndSides;

	UPROPERTY(EditAnywhere, Category = "Action", meta = (ToolTip = "FrontSidesAndRear: weight multiplier when you're behind him"))
	float RearWeight = 1.f;

	UPROPERTY(EditAnywhere, Category = "Action", meta = (ToolTip = "How much he wants it at each distance"))
	FBossActionWeights Weights;

	UPROPERTY(EditAnywhere, Category = "Action", meta = (ToolTip = "Seconds before it can be picked again"))
	float Cooldown = 0.f;

	UPROPERTY(EditAnywhere, Category = "Action", meta = (ToolTip = "Only when he wants to punish you: you keep landing hits, or keep attacking while he's idle"))
	bool bNeedsPunishTrigger = false;

	UPROPERTY(EditAnywhere, Category = "Action", meta = (ToolTip = "Habits it answers: they make it more likely"))
	FBossHabitCounters Counters;

	UPROPERTY(EditAnywhere, Category = "Action", meta = (ToolTip = "A cast: this much poise damage during the windup breaks it. 0 = not a cast"))
	float CastBreakThreshold = 0.f;

	UPROPERTY(EditAnywhere, Category = "Action", meta = (ToolTip = "A cast can only be broken this many seconds into its windup. 0 = the whole windup"))
	float CastBreakUntil = 0.f;

	UPROPERTY(EditAnywhere, Category = "Action", meta = (ToolTip = "Seconds he stays exposed after a broken cast's recoil (his poise takes extra damage)"))
	float BrokenExposure = 0.f;

	UPROPERTY(EditAnywhere, Category = "Action", meta = (ToolTip = "If your guard breaks on the first hit, he switches to this and stops, so the second hit can't land while you're stunned"))
	TObjectPtr<UAttackDefinition> GuardBreakRecovery;

	UPROPERTY(EditAnywhere, Category = "Action", meta = (ToolTip = "A quick step (Soul Step): it only ever opens a string, never while you're attacking, and only with somewhere clear to go. Its versions are left, right and back, in that order"))
	bool bIsStep = false;

	UPROPERTY(EditAnywhere, Category = "Action", meta = (ToolTip = "How many big attacks it counts as, toward his next breather. A long string counts as two", ClampMin = "1"))
	int32 Majors = 1;

	UPROPERTY(EditAnywhere, Category = "Action", meta = (ToolTip = "The orb shot: he points at you and the souls circling him fly. He never picks it like his other moves: his Soul Volley roll starts it, at a decision"))
	bool bOrbShot = false;

	UPROPERTY(EditAnywhere, Category = "Action", meta = (ToolTip = "On him from the action's first step until its last one ends (the Harvest's lit hammer)"))
	TObjectPtr<class UParticleSystem> LastingEffect;

	UPROPERTY(EditAnywhere, Category = "Action", meta = (ToolTip = "Where the lasting effect sits (a socket or bone on his mesh)"))
	FName LastingEffectSocket;

	UPROPERTY(EditAnywhere, Category = "Action|Strings", meta = (ToolTip = "What a string can go on into after this move; at the chain point he picks what fits right then, or stops. Empty: it ends the string"))
	TArray<FBossChainLink> Chains;

	UPROPERTY(EditAnywhere, Category = "Action|Strings", meta = (ToolTip = "Seconds into this move's recovery where he decides whether the string goes on"))
	float ChainAt = 0.2f;
};

// The aura circle's rules, editable in the editor.
USTRUCT()
struct FPostureRulesData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Aura", meta = (ToolTip = "His hits on you within the window that earn it (knocking you down counts too)"))
	int32 HitsNeeded = 2;

	UPROPERTY(EditAnywhere, Category = "Aura", meta = (ToolTip = "Seconds before he can do it again"))
	float Cooldown = 60.f;

	UPROPERTY(EditAnywhere, Category = "Aura", meta = (ToolTip = "Seconds you must have gone without attacking"))
	float QuietFor = 2.f;

	UPROPERTY(EditAnywhere, Category = "Aura", meta = (ToolTip = "Chance he does it once everything else is true"))
	float Chance = 0.5f;
};

// Sevarog. His code is split by theme: BossCharacter.cpp (setup, the frame, hits), BossCharacterPlan.cpp (choosing
// and running actions), BossCharacterMotion.cpp (moving and turning), BossCharacterPosture.cpp (stagger and the
// finisher), BossCharacterLifecycle.cpp (dormant, reset, the transformation) and BossCharacterDebug.cpp.
UCLASS()
class BOSSTEST_API ABossCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	explicit ABossCharacter(const FObjectInitializer& ObjectInitializer);
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
#if WITH_EDITOR
	// A number changed in the Details panel while playing takes effect at once.
	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
#endif

	// ---- Attacks ----
	// Everything he can pick.
	UPROPERTY(EditDefaultsOnly, Category = "Boss|Attacks")
	TArray<FBossAction> Actions;

	UPROPERTY(EditAnywhere, Category = "Boss|Director", meta = (ToolTip = "How far from the arena's centre he's allowed to move (cm). An ArenaBounds in the level replaces it"))
	float ArenaRadius = 1300.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Director", meta = (ToolTip = "cm/s"))
	float CircleSpeed = 200.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Director", meta = (ToolTip = "cm/s"))
	float RepositionSpeed = 250.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Director", meta = (ToolTip = "cm/s, when chasing you down: faster than your run, slower than your sprint"))
	float PursuitSpeed = 580.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Director", meta = (ToolTip = "cm/s, when he slowly stalks toward you at mid range. Only while you hold your ground: back away faster than this and he glides after you"))
	float StalkSpeed = 200.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Attacks", meta = (ToolTip = "cm. A swing that presses in stops gliding toward you once you're this much closer than its lunge's stop distance would leave you"))
	float PressSlack = 50.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Director", meta = (ToolTip = "Seconds he pauses after each action. Your hits can't make it shorter"))
	float CommitPause = 0.25f;

	UPROPERTY(EditAnywhere, Category = "Boss|Director", meta = (ToolTip = "Phase one: seconds of breather once he's done Moves Before Rest moves. A hit cuts it down to the normal pause"))
	float Breather = 0.75f;

	UPROPERTY(EditAnywhere, Category = "Boss|Director", meta = (ToolTip = "Phase one: moves before his breather"))
	int32 MovesBeforeRest = 3;

	UPROPERTY(EditAnywhere, Category = "Boss|Attacks", meta = (ToolTip = "The random seed for his rolls. 0 = a new one every play"))
	int32 Seed = 0;

	UPROPERTY(EditAnywhere, Category = "Boss|Attacks", meta = (ToolTip = "Punishment Sweep is ready once this many of your hits land on him..."))
	int32 PunishHits = 2;

	UPROPERTY(EditAnywhere, Category = "Boss|Attacks", meta = (ToolTip = "... within this many seconds"))
	float PunishWindow = 4.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Attacks", meta = (ToolTip = "...or once your habit of attacking while he's idle is this strong"))
	float PunishHabit = 0.5f;

	UPROPERTY(EditAnywhere, Category = "Boss|Attacks", meta = (ToolTip = "Seconds he recoils when a cast is broken"))
	float CastBrokenTime = 0.8f;

	// ---- Soul Step: a burst to his side that opens a string (phase two) ----
	UPROPERTY(EditAnywhere, Category = "Boss|Soul Step", meta = (ToolTip = "cm he steps"))
	float StepDistance = 250.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Soul Step", meta = (ToolTip = "cm, edge to edge: a sideways step ends at least this far from you"))
	float StepMinGap = 150.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Soul Step", meta = (ToolTip = "cm, edge to edge: closer than this and he steps straight back"))
	float StepHugGap = 60.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Soul Step", meta = (ToolTip = "cm/s across his view that counts as you circling: he steps the way you're going, so you stay in front of him"))
	float StepCirclingSpeed = 150.f;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Soul Step", meta = (ToolTip = "Translucent, works on skeletal meshes, with Opacity and Color parameters (the evade's material). None: no afterimages"))
	TObjectPtr<UMaterialInterface> AfterimageMaterial;

	UPROPERTY(EditAnywhere, Category = "Boss|Soul Step", meta = (ToolTip = "How many afterimages a step leaves"))
	int32 AfterimageCount = 5;

	UPROPERTY(EditAnywhere, Category = "Boss|Soul Step", meta = (ToolTip = "Seconds between them, counted from the start of the burst"))
	float AfterimageInterval = 0.07f;

	UPROPERTY(EditAnywhere, Category = "Boss|Soul Step", meta = (ToolTip = "Seconds each one takes to fade"))
	float AfterimageLife = 0.30f;

	UPROPERTY(EditAnywhere, Category = "Boss|Soul Step")
	float AfterimageOpacity = 0.35f;

	UPROPERTY(EditAnywhere, Category = "Boss|Soul Step")
	FLinearColor AfterimageColor = FLinearColor(0.4f, 1.f, 0.55f);

	// ---- The finishing blow ----
	UPROPERTY(EditAnywhere, Category = "Boss|Finisher", meta = (ToolTip = "Seconds into his stagger the finisher window opens"))
	float FinisherFrom = 0.35f;

	UPROPERTY(EditAnywhere, Category = "Boss|Finisher", meta = (ToolTip = "...and closes, or sooner: it always closes when he starts to stand up"))
	float FinisherUntil = 1.85f;

	UPROPERTY(EditAnywhere, Category = "Boss|Finisher", meta = (ToolTip = "A finishing blow keeps him slumped at least this many seconds from your press, so a late one still lands before he stands up"))
	float FinisherHoldsHim = 0.60f;

	UPROPERTY(EditAnywhere, Category = "Boss|Finisher", meta = (ToolTip = "How many degrees from his front you can be"))
	float FinisherArc = 45.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Finisher", meta = (ToolTip = "How close you must be, cm, your capsule to his"))
	float FinisherReach = 150.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Finisher", meta = (ToolTip = "With a finisher the stagger lasts this long in total"))
	float FinisherStaggerLength = 2.40f;

	UPROPERTY(EditAnywhere, Category = "Boss|Finisher", meta = (ToolTip = "cm from his centre to yours during the finisher, so the blade crosses his chest"))
	float FinisherStandOff = 164.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Finisher", meta = (ToolTip = "He turns toward the player by up to this many degrees..."))
	float StaggerTurnLimit = 60.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Finisher", meta = (ToolTip = "... during this many seconds from the stagger's start"))
	float StaggerTurnTime = 0.35f;

	UPROPERTY(EditAnywhere, Category = "Boss|Finisher", meta = (ToolTip = "A soft light on his chest while you're close enough to finish him"))
	FLinearColor FinisherGlowColor = FLinearColor(1.f, 0.72f, 0.38f);

	UPROPERTY(EditAnywhere, Category = "Boss|Finisher", meta = (ToolTip = "Brightness of that light, in candelas"))
	float FinisherGlowIntensity = 160.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Finisher", meta = (ToolTip = "How many times a second that light pulses"))
	float FinisherGlowPulse = 1.5f;

	UPROPERTY(EditAnywhere, Category = "Boss|Encounter", meta = (ToolTip = "Swirls around him while he holds part of your soul (hit him to take it back)"))
	TObjectPtr<class UParticleSystem> StolenSoulEffect;

	UPROPERTY(EditAnywhere, Category = "Boss|Hits", meta = (ToolTip = "Where your hits land on him in phase one: he isn't flesh, so ash and a few soul embers, not blood"))
	TArray<TObjectPtr<class UParticleSystem>> PhaseOneHitEffects;

	UPROPERTY(EditAnywhere, Category = "Boss|Hits", meta = (ToolTip = "In phase two, losing his form: soul torn off him"))
	TArray<TObjectPtr<class UParticleSystem>> PhaseTwoHitEffects;

	// ---- The aura circle: a rare moment after he's been winning, instead of a breather ----
	UPROPERTY(EditDefaultsOnly, Category = "Boss|Aura", meta = (ToolTip = "The pose he circles in: hammer held out at his side, unlike any windup"))
	TObjectPtr<UAnimSequenceBase> PostureClip;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Aura", meta = (ToolTip = "Smoke drifting off him while he circles"))
	TObjectPtr<class UParticleSystem> PostureSmoke;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Aura", meta = (ToolTip = "On the hammer head while he circles"))
	TObjectPtr<class UParticleSystem> PostureHammerEffect;

	UPROPERTY(EditAnywhere, Category = "Boss|Aura", meta = (ToolTip = "When he does it: hits needed, cooldown, your quiet time and the chance"))
	FPostureRulesData PostureRules;

	UPROPERTY(EditAnywhere, Category = "Boss|Aura", meta = (ToolTip = "Seconds his hits count toward earning it"))
	float PostureHitWindow = 15.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Aura")
	float PostureMin = 2.0f;

	UPROPERTY(EditAnywhere, Category = "Boss|Aura")
	float PostureMax = 2.5f;

	UPROPERTY(EditAnywhere, Category = "Boss|Aura", meta = (ToolTip = "cm/s, a slow circle around you"))
	float PostureSpeed = 110.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Aura", meta = (ToolTip = "Degrees per second he turns: he watches you rather than tracks you"))
	float PostureTurnRate = 60.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Aura", meta = (ToolTip = "Seconds he takes to snap out of it. This is his usual pause, not extra time"))
	float PostureRouse = 0.30f;

	// ---- The reading beat: a habit drove his pick, so he shows he noticed, then answers it ----
	UPROPERTY(EditDefaultsOnly, Category = "Boss|Reading", meta = (ToolTip = "He sizes you up, in a pose none of his attacks starts from"))
	TObjectPtr<UAnimSequenceBase> ReadingClip;

	UPROPERTY(EditAnywhere, Category = "Boss|Reading", meta = (ToolTip = "Seconds the beat lasts. A hit cuts it short and he answers at once"))
	float ReadingLength = 0.7f;

	UPROPERTY(EditAnywhere, Category = "Boss|Reading", meta = (ToolTip = "The clip's play speed, so it ends with the beat"))
	float ReadingRate = 1.25f;

	// ---- Feel ----
	UPROPERTY(EditAnywhere, Category = "Boss|Feel", meta = (ToolTip = "Degrees his chest tilts away from your hit: Flinch Base + damage x Flinch Per Damage, clamped"))
	float FlinchBase = 3.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Feel")
	float FlinchPerDamage = 0.07f;

	UPROPERTY(EditAnywhere, Category = "Boss|Feel")
	float FlinchMin = 5.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Feel")
	float FlinchMax = 14.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Feel", meta = (ToolTip = "Seconds to the full tilt. It keeps running during hit-stop, so the frozen frame already shows it"))
	float FlinchRise = 0.05f;

	UPROPERTY(EditAnywhere, Category = "Boss|Feel", meta = (ToolTip = "Seconds back to rest"))
	float FlinchFall = 0.3f;

	UPROPERTY(EditAnywhere, Category = "Boss|Feel", meta = (ToolTip = "Degrees he leans back while holding a swing up, so a long hold looks like loading the blow, not a freeze"))
	float HoldLean = 3.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Feel", meta = (ToolTip = "Seconds the lean takes to build"))
	float HoldLeanTime = 0.6f;

	UPROPERTY(EditAnywhere, Category = "Boss|Feel", meta = (ToolTip = "Degrees of strain tremble on top of the lean"))
	float HoldTremble = 0.8f;

	UPROPERTY(EditAnywhere, Category = "Boss|Sound", meta = (ToolTip = "His hammer hitting a body, a guard, or being deflected"))
	FWeaponSounds WeaponSounds;

	// ---- Clips (played on MontageSlot) ----
	UPROPERTY(EditDefaultsOnly, Category = "Boss|Clips")
	TObjectPtr<UAnimSequenceBase> IntroClip;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Clips", meta = (ToolTip = "Stretched to the stagger's length; only used when the stun clips are missing"))
	TObjectPtr<UAnimSequenceBase> StaggerClip;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Clips", meta = (ToolTip = "The stagger's slump: played up to Stun Start To at Stun Start Rate"))
	TObjectPtr<UAnimSequenceBase> StunStartClip;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Clips", meta = (ToolTip = "Looped while slumped"))
	TObjectPtr<UAnimSequenceBase> StunLoopClip;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Clips", meta = (ToolTip = "The stand-up, timed to end with the stagger"))
	TObjectPtr<UAnimSequenceBase> StunEndClip;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Clips", meta = (ToolTip = "Where in the clip (seconds) the slump ends"))
	float StunStartTo = 1.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Clips")
	float StunStartRate = 1.67f;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Clips")
	float StunEndRate = 1.33f;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Clips")
	TObjectPtr<UAnimSequenceBase> DeathClip;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Clips", meta = (ToolTip = "Stretched to fit the broken-cast recoil"))
	TObjectPtr<UAnimSequenceBase> CastBrokenClip;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Clips", meta = (ToolTip = "He hovers, so his moving clips are glide poses"))
	TObjectPtr<UAnimSequenceBase> GlideForward;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Clips")
	TObjectPtr<UAnimSequenceBase> GlideBack;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Clips")
	TObjectPtr<UAnimSequenceBase> GlideLeft;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Clips")
	TObjectPtr<UAnimSequenceBase> GlideRight;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Clips")
	FName MontageSlot = TEXT("FullBody");

	// ---- Movement ----
	UPROPERTY(EditAnywhere, Category = "Boss|Movement", meta = (ToolTip = "How much bigger than the original model he is"))
	float BossScale = 1.15f;

	// His speeds follow Feng Mao's (Docs/tools/movement_study.py; BossTest.Data.MovementRelations checks them): in phase
	// one you can outrun his glide and outsprint his chase; in phase two only a sprint gets away.
	UPROPERTY(EditAnywhere, Category = "Boss|Movement", meta = (ToolTip = "cm/s; slower than your run"))
	float GlideSpeed = 400.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Movement", meta = (ToolTip = "cm/s^2"))
	float GlideAcceleration = 1060.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Movement", meta = (ToolTip = "Degrees per second he turns outside attacks; attacks have their own turn rate"))
	float TurnRate = 150.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Movement", meta = (ToolTip = "Seconds he holds still, facing you, after each swing"))
	float NeutralBeat = 1.f;

	// ---- Encounter ----
	UPROPERTY(EditAnywhere, Category = "Boss|Encounter")
	FText DisplayName = FText::FromString(TEXT("The Soul Harvester")); // his public name, on his health bar

	UPROPERTY(EditAnywhere, Category = "Boss|Encounter", meta = (ToolTip = "Share of his full health where the transformation starts (0.6 = at 60%); marked on his health bar", ClampMin = "0.05", ClampMax = "0.95"))
	float PhaseTransitionShare = 0.6f;

	// Health where the transformation starts: his full health times the share above, so changing his health keeps it at 60%.
	float PhaseTransitionHealth() const;

	UPROPERTY(EditAnywhere, Category = "Boss|Encounter")
	bool bAIEnabled = true;

	UPROPERTY(EditAnywhere, Category = "Boss|Encounter", meta = (ToolTip = "He wakes when the player comes this close to his spot (cm, centre to centre)"))
	float WakeDistance = 950.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Encounter", meta = (ToolTip = "How much faster the intro plays on a retry"))
	float RetryIntroRate = 1.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Encounter", meta = (ToolTip = "Marks his spot while he's dormant"))
	TObjectPtr<class UParticleSystem> DormantMarkerEffect;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Encounter", meta = (ToolTip = "Before the fight he kneels in this clip's pose (held at Dormant Pose At); waking, it plays on to Wake Until as he rises. Empty: he's hidden until woken and the Intro Clip plays"))
	TObjectPtr<UAnimSequenceBase> WakeClip;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Encounter", meta = (ToolTip = "Clip seconds of his kneeling pose"))
	float DormantPoseAt = 3.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Encounter", meta = (ToolTip = "Clip seconds where his rise ends (head thrown back) and the fight starts"))
	float WakeUntil = 5.8f;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Encounter", meta = (ToolTip = "How fast the rise plays (a retry plays it faster still, Retry Intro Rate)"))
	float WakeRate = 1.25f;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Encounter", meta = (ToolTip = "Drifts off him while he kneels (looping, attached)"))
	TObjectPtr<class UParticleSystem> DormantEmbersEffect;

	// Fires as he wakes (bRetry: on a retry). Empty in C++: a Blueprint can add what it likes here (an effect, a sound,
	// a camera shake). It can't change the fight: the rules carry on whatever it does.
	UFUNCTION(BlueprintImplementableEvent, Category = "Boss|Encounter", meta = (DisplayName = "On Wake"))
	void OnWake(bool bRetry);

	// ---- The transformation ----
	UPROPERTY(EditDefaultsOnly, Category = "Boss|Transformation", meta = (ToolTip = "He plants the hammer, kneels, rises with his head thrown back and leaves the floor"))
	TObjectPtr<UAnimSequenceBase> TransformationClip;

	UPROPERTY(EditAnywhere, Category = "Boss|Transformation", meta = (ShowOnlyInnerProperties))
	FTransformationScript TransformationScript;

	UPROPERTY(EditAnywhere, Category = "Boss|Transformation", meta = (ToolTip = "Seconds the clip blends in over whatever he was doing"))
	float TransformationBlendIn = 0.4f;

	UPROPERTY(EditAnywhere, Category = "Boss|Transformation", meta = (ToolTip = "Seconds back to his idle when it ends"))
	float TransformationBlendOut = 0.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Transformation", meta = (ToolTip = "Where the hammer hits the floor as he kneels"))
	TObjectPtr<class UParticleSystem> KneelEffect;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Transformation", meta = (ToolTip = "On his body while the souls flow in, until the burst"))
	TArray<TObjectPtr<class UParticleSystem>> ConsumeEffects;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Transformation", meta = (ToolTip = "On his face at the roar"))
	TObjectPtr<class UParticleSystem> RoarFaceEffect;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Transformation", meta = (ToolTip = "At his feet at the roar"))
	TObjectPtr<class UParticleSystem> RoarFloorEffect;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Transformation", meta = (ToolTip = "The soul burst from his chest (looks only)"))
	TObjectPtr<class UParticleSystem> BurstEffect;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Transformation", meta = (ToolTip = "On his body from the lift-off to the end of the fight"))
	TObjectPtr<class UParticleSystem> PhaseTwoBodyEffect;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Transformation", meta = (ToolTip = "On the hammer from the lift-off to the end of the fight"))
	TObjectPtr<class UParticleSystem> PhaseTwoHammerEffect;

	UPROPERTY(EditAnywhere, Category = "Boss|Transformation", meta = (ToolTip = "The darkened arena's colour: each channel multiplies the picture"))
	FLinearColor DarkenGain = FLinearColor(0.55f, 0.62f, 0.6f);

	UPROPERTY(EditAnywhere, Category = "Boss|Transformation", meta = (ToolTip = "The darkened arena's saturation (1 = unchanged)"))
	float DarkenSaturation = 0.7f;

	UPROPERTY(EditAnywhere, Category = "Boss|Transformation", meta = (ToolTip = "Seconds the arena takes to darken"))
	float DarkenTime = 1.5f;

	// ---- Phase two: his movement after the transformation ----
	UPROPERTY(EditAnywhere, Category = "Boss|Phase two", meta = (ToolTip = "cm/s; faster than your run, slower than your sprint"))
	float PhaseTwoGlideSpeed = 540.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Phase two", meta = (ToolTip = "cm/s^2"))
	float PhaseTwoGlideAcceleration = 1440.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Phase two", meta = (ToolTip = "Degrees per second he turns outside attacks"))
	float PhaseTwoTurnRate = 180.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Phase two", meta = (ToolTip = "cm/s, when chasing you down: slower than your sprint"))
	float PhaseTwoPursuitSpeed = 670.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Phase two", meta = (ToolTip = "cm/s while circling you"))
	float PhaseTwoCircleSpeed = 260.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Phase two", meta = (ToolTip = "Poise damage that staggers him in phase two"))
	float PhaseTwoPoiseThreshold = 550.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Phase two", meta = (ToolTip = "Seconds a phase-two stagger lasts (phase one's is the Combatant's Stagger Duration). Keep it long enough for the finishing blow's window"))
	float PhaseTwoStaggerDuration = 2.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Phase two", meta = (ToolTip = "Everything he can pick in phase two (replaces Actions at the transformation)"))
	TArray<FBossAction> PhaseTwoActions;


	UPROPERTY(EditAnywhere, Category = "Boss|Phase two", meta = (ToolTip = "While exposed, his poise takes this many times the usual damage"))
	float ExposurePoiseScale = 1.5f;

	UPROPERTY(EditAnywhere, Category = "Boss|Phase two", meta = (ToolTip = "Strings: the chance he goes on after the string's first move, second, third... Past the last: he stops"))
	TArray<float> PhaseTwoChainChances = { 0.95f, 0.8f, 0.6f, 0.4f };

	UPROPERTY(EditAnywhere, Category = "Boss|Director", meta = (ToolTip = "Phase one's strings: the chance he goes on after the first move, the second... Past the last: he stops. A string only goes on into moves you've already seen, in this attempt or an earlier one"))
	TArray<float> PhaseOneChainChances = { 0.7f, 0.45f };

	UPROPERTY(EditAnywhere, Category = "Boss|Phase two|Souls", meta = (ToolTip = "The chance he lets souls go at one of his decisions, by how far you are. At a string's end only from mid range on"))
	FBossActionWeights SoulVolleyChances; // set in the constructor: 0.1 close, 0.4 mid, 0.75 far and beyond

	UPROPERTY(EditAnywhere, Category = "Boss|Phase two|Souls", meta = (ToolTip = "The chance he lets two go instead of one"))
	float SoulPairChance = 0.35f;

	UPROPERTY(EditAnywhere, Category = "Boss|Phase two|Souls", meta = (ToolTip = "Seconds after letting souls go before he can again, rolled between min and max"))
	float SoulVolleyCooldownMin = 3.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Phase two|Souls")
	float SoulVolleyCooldownMax = 6.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Phase two|Souls", meta = (ToolTip = "Seconds he carries new souls before he can let any go, rolled between min and max, so you see him holding them"))
	float SoulHoldMin = 5.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Phase two|Souls")
	float SoulHoldMax = 8.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Phase two|Souls", meta = (ToolTip = "Seconds he must have had fewer than two souls ready before he can summon more. Phase two's start counts as running low, so his first summon waits too"))
	float SoulRecastDelay = 15.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Phase two", meta = (ToolTip = "Seconds of breather once he's done this many moves (a hit cuts it short)"))
	float PhaseTwoBreather = 0.6f;

	UPROPERTY(EditAnywhere, Category = "Boss|Phase two", meta = (ToolTip = "Moves before his breather"))
	int32 PhaseTwoMovesBeforeRest = 4;

	UPROPERTY(EditAnywhere, Category = "Boss|Phase two", meta = (ToolTip = "Seconds without attacking after which an attack that fits always beats moving"))
	float PhaseTwoMustAttackAfter = 1.2f;

	UPROPERTY(EditAnywhere, Category = "Boss|Phase two", meta = (ToolTip = "How much he wants to close in on you, by how far you are"))
	FBossActionWeights PhaseTwoApproachWeights; // set in the constructor: 0 close, 0.6 mid, 0.8 far, 1.0 extreme

	UPROPERTY(EditAnywhere, Category = "Boss|Phase two", meta = (ToolTip = "How much he wants to circle you, by how far you are. Little: phase two keeps attacking"))
	FBossActionWeights PhaseTwoCircleWeights; // set in the constructor: 0.2 close, 0.3 mid, 0.2 far, 0 extreme

	UPROPERTY(EditAnywhere, Category = "Boss|Phase two", meta = (ToolTip = "How much he wants to back off on purpose, by how far you are. All zero: phase two never backs off"))
	FBossActionWeights PhaseTwoRepositionWeights;

	UPROPERTY(EditAnywhere, Category = "Boss|Phase two", meta = (ToolTip = "The chance he sidesteps one of your slow attacks he sees starting (Soul Step), then his string follows. Phase two only"))
	float SidestepChance = 0.3f;

	UPROPERTY(EditAnywhere, Category = "Boss|Phase two", meta = (ToolTip = "Seconds before he can sidestep your attack again"))
	float SidestepCooldown = 15.f;

	UPROPERTY(EditAnywhere, Category = "Boss|Phase two", meta = (ToolTip = "Your attacks this slow to land (seconds from the press) are ones he may sidestep: heavies, not lights"))
	float SidestepMinWindup = 0.4f;

	UPROPERTY(EditDefaultsOnly, Category = "Boss|Phase two", meta = (ToolTip = "On his chest while he's exposed"))
	TObjectPtr<class UParticleSystem> ExposureEffect;

	// ---- Read by the HUD and the debug controller ----
	const UCombatantComponent* GetCombatant() const { return Combatant; }
	const UAttackComponent* GetAttacks() const { return Attacks; }
	const FBossStateMachine& GetStates() const { return States; }
	TArray<FString> DebugLines() const;

	// ---- Debug commands ----
	void ToggleAI();
	void ForceSwing();          // plays the selected action
	void SelectNextAction();    // cycles which action ForceSwing forces
	bool ForceAction(int32 Index, int32 Variant = -1);
	int32 ReleaseSoulsNow(int32 Count); // lets that many of his souls go at you right away, whatever the rules (tests)
	int32 SendSoulsNow(int32 Count);    // the orb shot with that many souls, whatever the rolls (tests); how many it sends
	void ForceNextLink(FName Action) { ForcedLink = Action; } // the next chain point goes on into this move if it fits (tests)
	void PinAction(int32 Index);  // tests: that action whenever it fits, no strings (-1 = none)
	void UseSeed(int32 NewSeed); // tests: his rolls from this seed from now on, so a run plays the same fight every time
	const FBossDirector& GetDirector() const { return Director; }
	const FBehaviourAnalyzer& GetAnalyzer() const { return Analyzer; }
	float GetFlinchAngle() const { return FlinchAngleNow; }
	float GetStrainAngle() const { return StrainAngleNow; }
	int32 GetReadingsPlayed() const { return ReadingsPlayed; }
	// Tests: his decisions use these habits instead of the real ones (the analyzer keeps watching).
	void OverrideHabitsForTesting(const FHabitSnapshot& Habits) { HabitOverride = Habits; bHabitOverride = true; }
	int32 GetStringLength() const { return StringLength; }   // moves in the string he's in (phase two)
	float GetPauseLength() const { return PauseLength; }
	FVector GetArenaCentre() const { return ArenaCentre; } // the ArenaBounds' centre, or his spawn point without one
	int32 GetActionCount() const { return Actions.Num(); }
	FName GetSelectedActionName() const;
	const UDeliveryComponent* GetDelivery() const { return Delivery; }
	double GetNextVolleyTime() const { return NextVolleyTime; }
	float GetSoulsLowFor() const;  // seconds he's had fewer souls ready than he summons below (0: he has enough)
	void ForceStagger();
	void ForcePosture();        // tests and debugging: the aura circle now (AI off)
	void ForceTransformation(); // debugging: drops him to 60% so the transformation starts at its next safe moment
	void KillForDebug();        // debugging: a lethal hit now, skipping the 60% floor
	float GetLiveGlideSpeed() const { return LiveGlideSpeed; }  // this phase's glide (phase two swaps in its own)
	bool IsExposed() const { return bExposed; }
	bool IsPostureFXActive() const { return PostureFX.Num() > 0; }
	bool IsLastingEffectOn() const { return bActionEffectOn; }      // an action's lasting effect (the Harvest's lit hammer)
	int32 GetVisibleAfterimages() const { return StepAfterimages.NumVisible(); }
	void SetHealthForTesting(float Value);
	void RemoveHealthFloorForTesting();
	// Back to the start: dormant (hidden, waiting to be woken) or, with bDormant false, straight into the intro.
	void ResetBoss(bool bDormant = true);

	// ---- The encounter ----
	// Wakes him from dormant into the intro; a retry plays the intro faster. Does nothing unless he's dormant.
	void Wake(bool bRetry);
	bool IsDormant() const { return States.GetState() == EBossState::Dormant; }
	bool IsKneeling() const; // dormant and held in his kneel, in plain sight
	bool IsTransforming() const { return States.GetState() == EBossState::Transformation; }
	int32 GetPhase() const { return Phase; }
	FVector GetHomeLocation() const { return HomeTransform.GetLocation(); }
	float GetTransformationTime() const { return TransformTime; }
	float GetDarkenAlpha() const { return DarkenAlpha; }
	int32 GetTransformationEffectCount() const { return TransformFX.Num() + PhaseTwoFX.Num(); }

	// ---- The finishing blow ----
	// True if his stagger's finisher window is open and Who is in front of him and close enough.
	bool CanBeFinishedBy(const AActor* Who) const;
	// Seconds into his stagger the finisher window closes: as he starts to stand up, and never after Finisher Until.
	float FinisherWindowEnd() const;
	// The player started the finisher: the window closes and the stagger is stretched to fit it. False if it can't start.
	bool BeginFinisher(const AActor* Who);
	// Where the player stands for the finisher: in front of him, facing him.
	FTransform FinisherSpot(const AActor* Who) const;
	float GetFinisherGlow() const;

protected:
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UCombatantComponent> Combatant;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UAttackComponent> Attacks;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UDeliveryComponent> Delivery;

private:
	void ApplyScale();
	void IgnoreCamera();
	void StartIntro();
	void EnterDormant();
	void ShowForFight();
	void CheckTransformationTrigger();
	void StartTransformation();
	void TickTransformation(float DeltaSeconds);
	void FireTransformBeat(ETransformBeat Beat);
	void BeginPhaseTwo();
	void ClearTransformationEffects(bool bAlsoPhaseTwo);
	void ApplyPhaseValues(int32 InPhase);
	void ApplyDarkeningLook();
	class UParticleSystemComponent* SpawnAttached(class UParticleSystem* Effect, FName Socket);
	bool PlayerIsDead() const;
	void Evaluate();
	bool StartAction(int32 Index, const FString& Reason, EBossPriority Priority = EBossPriority::CommittedAttack, int32 ForcedVariant = -1);
	void OnOwnSweep(const FHitOutcome& Outcome, AActor* Victim, uint32 InstanceId);
	void OnOwnDelivery(const FHitOutcome& Outcome, AActor* Victim, uint32 InstanceId); // a ring's, for the swing log
	void TickStagger(float DeltaSeconds);
	void TickPosture(float DeltaSeconds);
	bool TryPosture();
	void OnPlayerHit(const FHitOutcome& Outcome, AActor* Attacker);
	void EndPostureEffects();
	void SampleSwing();
	void FlushSwing();
	bool HasStunClips() const { return StunStartClip && StunLoopClip && StunEndClip; }
	UAnimMontage* PlayClipEased(UAnimSequenceBase* Clip, float Rate, float BlendIn, float BlendOut, int32 Loops = 1);
	void InitDirector();
	// What he sees for the director. bForDecision adds what only a decision needs and costs a little more (whether a
	// step has somewhere clear to go).
	FBossPerception Perception(bool bForDecision = false) const;
	// Where a step could go now, best first, each path clear of anything in the way.
	TArray<FSoulStepChoice, TInlineAllocator<3>> StepChoices() const;
	bool HasStepAction() const;
	// At a string's chain point: the next move's first attack, added to the plan, or null to stop. OutChainAt: when in
	// the recovery it starts, if later than now (below 0: now).
	UAttackDefinition* ChooseChain(float& OutExtraHold, float& OutChainAt);
	// After a step starts: queue the plan's next step, or the string's chain decision after the action's last step.
	void QueueAfterStep();
	float ChainDecisionAt(int32 Action) const; // seconds into the action's recovery where its string decides
	void TrySidestep();
	// How many of his souls he'd let go now (his Soul Volley rules): 0, 1 or 2, with the roll for the gap between two.
	int32 PlanVolley(bool bStringEnd, float& OutGapRoll);
	// At a decision: if his souls should go, he sends them with the orb shot (he points, they fly). True if it started.
	bool TryOrbShot();
	// Starts the orb shot and schedules Count souls to fly as he points. How many it sends (0 if it couldn't start).
	int32 SendSouls(int32 Count, float GapRoll, const FString& Why);
	// Every frame: starts the hold when new souls become his, and the low clock when he's nearly out.
	void TrackSouls();
	void StartActionEffect(int32 Action);
	void EndActionEffect();
	bool PunishTriggered() const;
	bool PunishReady() const;     // whether Punishment Sweep is allowed right now
	void ObservePlayer(float Dt); // tells the analyzer what he can see, and answers a heal he just saw
	void TickReading(float DeltaSeconds);
	bool CanContinuePlan() const;
	void TickMovement(float DeltaSeconds);
	void SteerAndGlide(const FVector& Dir, float Speed, float DeltaSeconds);
	bool CheckProgress(float DeltaSeconds, EBossMove Move);
	void OnStepStarted(const UAttackDefinition* Step, uint32 InstanceId);
	void ClearCombat();
	void TickApproach(float DeltaSeconds);
	void TickTurn(float DeltaSeconds);
	void TickAttack();
	void FaceTarget(float DeltaSeconds);
	void PlayGlideClip(const FVector& Dir);
	void StopGlide();
	void DrawDebugShapes() const;
	void OnStateChanged(EBossState From, EBossState To);
	void OnHitResolved(const FHitOutcome& Outcome, AActor* Attacker);
	UAnimMontage* PlayClip(UAnimSequenceBase* Clip, float Rate, float BlendIn, float BlendOut, int32 Loops = 1);
	ACharacter* Player() const;
	bool PlayerDown() const;
	float EdgeDistanceToPlayer() const;
	float AngleToPlayer() const;
	float PlayerAwaySpeed() const;   // cm/s the player is moving away from him (negative: toward him)

	FBossStateMachine States;

	UPROPERTY()
	TObjectPtr<UAttackDefinition> PendingAttack;

	// The committed action laid out flat: its steps, then each follow-up's.
	struct FPlannedStep
	{
		UAttackDefinition* Attack = nullptr;
		float ExtraHold = 0.f;
		float ChainIntoRecovery = -1.f; // below 0: starts right when the previous step ends
		int32 Action = -1;
		int32 Variant = -1;              // the action's version it belongs to
		bool bFirstOfAction = false;
		bool bChained = false;           // a string went on into it at a chain point
	};
	TArray<FPlannedStep> Plan;
	// Adds an action's steps to Into (its version rolled now, or Forced; a step's side from where it can go, its spot kept
	// for the lunge). The index of the version, or -1 if it can't play.
	int32 AppendAction(TArray<FPlannedStep>& Into, int32 ActionIndex, float ChainIntoRecovery, int32 Forced, UAttackDefinition* Own = nullptr, bool bOpens = false);
	int32 StepIndex = 0;
	int32 StringLength = 0;            // moves in the string he's in (phase two)
	double LastSidestepTime = -1000.0;
	uint32 SidestepSeenAttack = 0;     // your attack he last considered sidestepping
	FBossDirector Director;
	FBehaviourAnalyzer Analyzer;
	float PauseLength = 0.25f;
	EBossMove CurrentMove = EBossMove::Wait;
	float MoveLength = 0.f;
	int32 CircleSign = 1;
	bool bCircleFlipped = false;
	FVector ProgressFrom = FVector::ZeroVector;
	float ProgressTime = 0.f;
	double LastStaggerTime = -1.0;
	FString LastWhy;
	TWeakObjectPtr<ACharacter> TickOrderedAfter; // the player his attacks and deliveries tick after
	bool bKeepCircle = false;
	float CircleLeft = 0.f;
	double FightStartTime = 0.0;
	int32 CurrentAction = -1;
	int32 SelectedAction = 0;
	bool bCastOpen = false;
	TArray<double> PlayerHitTimes;
	double LastPlayerAttackTime = -100.0; // world seconds the player was last seen attacking
	FRandomStream Rng;
	void SeedRolls();                    // starts both streams from Seed, or a fresh seed when it's 0
	FRandomStream VolleyRng;             // his souls' rolls, kept apart so they never shift his move picks
	double NextVolleyTime = 0.0;         // world seconds he may let souls go again
	int32 OrbShotAction = INDEX_NONE;    // the action that sends his souls (bOrbShot)
	bool bVolleyAtStringEnd = false;     // a string just ended: his next decision may send souls after you
	double LastOwnHitTime = -100.0;      // world seconds his last hit window was open
	int32 LastReadySouls = 0;            // his ready souls last frame, to see new ones become his
	double SoulsLowSince = -1.0;         // world seconds he went below the summon threshold (-1: he has enough)
	TSet<FName> MetMoves;                // moves you've met since the level loaded, kept through retries: phase one's strings only use these
	FName ForcedLink;                    // tests: the next chain point's pick

	UPROPERTY()
	TObjectPtr<UAnimMontage> ClipMontage;

	UPROPERTY()
	TObjectPtr<UAnimSequenceBase> GlideClip; // the glide clip on the slot, if one is playing

	FTransform HomeTransform;
	FVector ArenaCentre = FVector::ZeroVector;
	float IntroLength = 0.f;
	float IntroRate = 1.f;

	// The transformation and the phases.
	int32 Phase = 1;
	bool bTransformPending = false;     // his health reached the floor; the transformation waits for a safe moment
	float TransformTime = 0.f;
	float LastBeatTime = -1.f;
	float DarkenAlpha = 0.f;
	float DarkenTarget = 0.f;
	float LiveGlideSpeed = 0.f;         // the movement he uses now: phase one's settings, or phase two's
	float LiveGlideAcceleration = 0.f;
	float LiveTurnRate = 0.f;
	float LivePursuitSpeed = 0.f;
	float LiveCircleSpeed = 0.f;
	float BrokenExposureNow = 0.f;      // the exposure that follows the cast broken right now
	bool bExposed = false;
	void SetExposed(bool bOn);

	UPROPERTY()
	TArray<FBossAction> PhaseOneActions;  // Actions as set on him, kept for a reset after phase two swapped its own in


	UPROPERTY()
	TObjectPtr<class UParticleSystemComponent> ExposureFX;

	UPROPERTY()
	TObjectPtr<class UPostProcessComponent> Darkening;

	UPROPERTY()
	TArray<TObjectPtr<class UParticleSystemComponent>> TransformFX;   // the consumption swirls, gone at the burst

	UPROPERTY()
	TArray<TObjectPtr<class UParticleSystemComponent>> PhaseTwoFX;    // the flames and the hammer's energy, for all of phase two

	UPROPERTY()
	TObjectPtr<class UParticleSystemComponent> DormantFX;
	UPROPERTY(Transient)
	TObjectPtr<class UParticleSystemComponent> DormantEmbersFX;
	bool bRecoveringSent = false;

	UPROPERTY()
	TObjectPtr<class UPointLightComponent> FinisherGlow;

	UPROPERTY()
	TObjectPtr<class UParticleSystemComponent> StolenSoulFX;

	UPROPERTY()
	TArray<TObjectPtr<class UParticleSystemComponent>> PostureFX;

	UPROPERTY()
	TObjectPtr<class UParticleSystemComponent> ActionFX;  // the running action's lasting effect
	bool bActionEffectOn = false;      // it should be showing (headless runs spawn no effects, so ActionFX can be empty)

	UPROPERTY()
	FAfterimagePool StepAfterimages;
	uint32 AfterimageInstance = 0;     // the step whose afterimages are showing
	FVector PendingStepPoint = FVector::ZeroVector;
	bool bPendingStepPoint = false;    // a step was picked: its spot goes to the lunge as the attack starts
	bool bStepPreferRight = false;     // alternates, for steps where neither side is better
	TArray<double> HitsOnPlayerTimes;      // world seconds his hits landed on you
	double LastKnockdownOnPlayer = -100.0;
	double LastPostureTime = -1000.0;
	double PostureStartTime = 0.0;
	double LastPlayerAttackStart = -100.0; // world seconds you started an attack (ends the aura circle)
	double LastPlayerHealStart = -100.0;
	bool bPlayerWasAttacking = false;
	bool bPlayerWasHealing = false;
	bool bPlayerHitBound = false;
	float PostureLength = 2.f;
	// What the analyzer sees, and the reading beat.
	uint8 LastSeenState = 0;         // the player's state last frame (EPlayerState)
	float LastPlayerStateTime = 0.f; // a chained dodge or attack restarts the player's state clock
	bool bPlayerLandedHit = false;   // set by a hit of yours, read by the next observation
	bool bHealWasSeen = false;
	int32 ReadAction = -1;
	FString ReadWhy;
	float ReadLength = 0.f;
	int32 ReadingsPlayed = 0;
	FHabitSnapshot HabitOverride;
	bool bHabitOverride = false;
	FHabitSnapshot CurrentHabits() const; // the analyzer's read of you, or the test's override; every rule reads this
	// The flinch: starts on your hit and runs on world time, so it keeps moving during his hit-stop.
	double FlinchStart = -100.0;
	float FlinchAmplitude = 0.f;
	FVector FlinchAxis = FVector::ZeroVector;
	float FlinchAngleNow = 0.f;
	double HoldStart = -1.0;         // world seconds his current swing's hold began (-1: not holding)
	float StrainAngleNow = 0.f;

	// One log line per swing, and per burst that's only a ring, to tell his misses apart from your spacing.
	struct FSwingRecord
	{
		uint32 Instance = 0;
		FString Step;
		FString Action;
		float EdgeAtWindup = -1.f;
		float RadialSpeed = 0.f;       // you moving away (+) or in (-) at windup start, cm/s
		float EdgeAtActive = -1.f;
		float ClosestGap = 1e9f;       // hammer to your capsule during the active window, cm (0 = touching)
		FString Outcome;               // what the sweep resolved, empty if it never touched you
		bool bDodged = false;
		bool bGuarded = false;
	};
	FSwingRecord Swing;
	int32 PostureSign = 1;
	bool bPostureFlipped = false;
	bool bFinisherTaken = false;  // this stagger's one finishing blow has started
	int32 StunPhase = 0;          // 0 slumping, 1 slumped (the loop), 2 standing
	float StaggerYaw = 0.f;       // his facing when the stagger began (the turn's limit is measured from it)
	float GlowAlpha = 0.f;
};
