// One attack as editable data. Timings are in real seconds; markers are times inside the animation clip.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Combat/AttackTimeline.h"
#include "Combat/CombatTypes.h"
#include "AttackDefinition.generated.h"

class UAnimSequenceBase;
class UParticleSystem;
class USoundBase;
class UMaterialInterface;
class UStaticMesh;

UENUM(BlueprintType)
enum class EAttackHitPolicy : uint8
{
	SingleHitPerTarget,
	MultiHit,
	PersistentContact,
	Projectile
};

// How much armour the attacker has in a phase. With windup armour, light hits can't stagger.
UENUM(BlueprintType)
enum class EAttackArmor : uint8
{
	None,
	Windup,
	Full
};

// Where a lunge aims: straight ahead, at where a moving target will be, or at a spot its owner picks.
UENUM(BlueprintType)
enum class ELungeAim : uint8
{
	Facing,
	Intercept,
	Point       // the owner sets the spot just before the attack (Soul Step's sidestep); no spot, no lunge
};

// Something the attack launches besides the weapon swing, like a shockwave or a projectile.
UENUM(BlueprintType)
enum class EAttackDelivery : uint8
{
	None,
	Ring,        // a shockwave from the floor under the socket (Judgment Slam)
	Projectile,  // a straight shot from the socket at the target (Soul Mark)
	Drain,       // a tether from the socket to the target through the windup, then one drain (Soul Siphon)
	Souls        // souls appear circling the socket during the windup, then fly at the target one at a time (Harvested Souls)
};

// An effect tied to a moment in the attack's clip, like the hammer's glow during a hold or dust on impact.
USTRUCT(BlueprintType)
struct FAttackCue
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Cue")
	TObjectPtr<UParticleSystem> Effect;

	UPROPERTY(EditAnywhere, Category = "Cue", meta = (ToolTip = "Socket on the attacker's mesh; None = at his feet"))
	FName Socket;

	UPROPERTY(EditAnywhere, Category = "Cue", meta = (ToolTip = "Clip second it starts at (a lead-in comes before Clip Start At, a tail after Clip End)"))
	float ClipFrom = 0.f;

	UPROPERTY(EditAnywhere, Category = "Cue", meta = (ToolTip = "Clip second it stops at; at or before Clip From = when the attack ends. One-shots ignore it"))
	float ClipTo = -1.f;

	UPROPERTY(EditAnywhere, Category = "Cue")
	float Scale = 1.f;

	UPROPERTY(EditAnywhere, Category = "Cue", meta = (ToolTip = "Follows the socket; otherwise spawned where the socket is"))
	bool bAttached = true;

	UPROPERTY(EditAnywhere, Category = "Cue", meta = (ToolTip = "Plays out by itself (a burst); otherwise it's stopped at Clip To or the attack's end"))
	bool bOneShot = false;
};

UCLASS(BlueprintType)
class BOSSTEST_API UAttackDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	// ---- Animation: the clip and its measured markers (clip seconds) ----
	UPROPERTY(EditAnywhere, Category = "Animation")
	TObjectPtr<UAnimSequenceBase> Clip;

	UPROPERTY(EditAnywhere, Category = "Animation", meta = (ToolTip = "Seconds the clip blends in over whatever played before (a pose far from the last one wants longer)"))
	float BlendIn = 0.08f;

	UPROPERTY(EditAnywhere, Category = "Animation", meta = (ToolTip = "Blend in on a smooth curve instead of a straight crossfade"))
	bool bEaseBlendIn = false;

	UPROPERTY(EditAnywhere, Category = "Animation", meta = (ToolTip = "Once you can act again, seconds the clip keeps playing its follow-through before blending out. Any action cuts it. 0 = none"))
	float SettleTime = 0.f;

	UPROPERTY(EditAnywhere, Category = "Animation", meta = (ToolTip = "Seconds it blends back to the owner's own animation when it ends (longer when the clip ends far from idle)"))
	float BlendOut = 0.2f;

	UPROPERTY(EditAnywhere, Category = "Animation")
	bool bEaseBlendOut = false;

	UPROPERTY(EditAnywhere, Category = "Animation", meta = (ToolTip = "Clip second the attack starts from, to skip the start of a borrowed clip. 0 = the clip's start"))
	float ClipStartAt = 0.f;

	UPROPERTY(EditAnywhere, Category = "Animation", meta = (ToolTip = "Clip second of the pose held during the hold (at most Clip Active Start)"))
	float ClipHoldAt = 0.f;

	UPROPERTY(EditAnywhere, Category = "Animation", meta = (ToolTip = "If set past Clip Hold At, the hold slowly keeps moving to this clip second instead of freezing. Not with Ease Into Hold"))
	float ClipHoldTo = 0.f;

	UPROPERTY(EditAnywhere, Category = "Animation", meta = (ToolTip = "Clip second where the hit window opens"))
	float ClipActiveStart = 0.f;

	UPROPERTY(EditAnywhere, Category = "Animation", meta = (ToolTip = "Clip second where the hit window closes"))
	float ClipActiveEnd = 0.f;

	UPROPERTY(EditAnywhere, Category = "Animation", meta = (ToolTip = "Clip second where the attack ends and blends out"))
	float ClipEnd = 0.f;

	// ---- Timing: real seconds ----
	UPROPERTY(EditAnywhere, Category = "Timing", meta = (ToolTip = "Real seconds from the start to the hit window, including the hold"))
	float Windup = 0.f;

	UPROPERTY(EditAnywhere, Category = "Timing", meta = (ToolTip = "Real seconds at the loaded pose, inside the windup"))
	float Hold = 0.f;

	UPROPERTY(EditAnywhere, Category = "Timing", meta = (ToolTip = "Slow smoothly into the held pose instead of freezing on it"))
	bool bEaseIntoHold = false;

	UPROPERTY(EditAnywhere, Category = "Timing", meta = (ToolTip = "An eased hold reaches its stop after this many seconds, then holds still. 0 = it eases over the whole hold"))
	float HoldEase = 0.f;

	UPROPERTY(EditAnywhere, Category = "Timing", meta = (ToolTip = "Real seconds held inside the recovery (the hammer left in the floor)"))
	float RecoveryHold = 0.f;

	UPROPERTY(EditAnywhere, Category = "Animation", meta = (ToolTip = "Clip second where the recovery hold starts (past Clip End means in the tail clip)"))
	float ClipRecoveryHoldAt = 0.f;

	UPROPERTY(EditAnywhere, Category = "Animation", meta = (ToolTip = "If set past Clip Recovery Hold At, the recovery hold slowly moves on to here instead of holding still"))
	float ClipRecoveryHoldTo = 0.f;

	// ---- Other clips around the main one ----
	UPROPERTY(EditAnywhere, Category = "Animation|Spans", meta = (ToolTip = "Played before the main clip, as part of the windup"))
	TObjectPtr<UAnimSequenceBase> LeadInClip;

	UPROPERTY(EditAnywhere, Category = "Animation|Spans")
	float LeadInFrom = 0.f;

	UPROPERTY(EditAnywhere, Category = "Animation|Spans")
	float LeadInTo = 0.f;

	UPROPERTY(EditAnywhere, Category = "Animation|Spans", meta = (ToolTip = "Played after the main clip's Clip End, as part of the recovery (a return to idle)"))
	TObjectPtr<UAnimSequenceBase> TailClip;

	UPROPERTY(EditAnywhere, Category = "Animation|Spans")
	float TailFrom = 0.f;

	UPROPERTY(EditAnywhere, Category = "Animation|Spans")
	float TailTo = 0.f;

	UPROPERTY(EditAnywhere, Category = "Animation|Spans", meta = (ToolTip = "Seconds to blend from the main clip into the tail. 0: an instant switch, for a tail that starts exactly where the main clip ends (feet included)"))
	float TailBlend = 0.f;


	UPROPERTY(EditAnywhere, Category = "Timing")
	float Active = 0.f;

	UPROPERTY(EditAnywhere, Category = "Timing", meta = (ToolTip = "Real seconds after the hit window before you can move or dodge"))
	float Recovery = 0.f;

	UPROPERTY(EditAnywhere, Category = "Timing", meta = (ToolTip = "The next attack may start from this real second. -1 = never"))
	float ChainFrom = -1.f;

	// ---- Damage ----
	UPROPERTY(EditAnywhere, Category = "Damage")
	float Damage = 0.f;

	UPROPERTY(EditAnywhere, Category = "Damage")
	float PoiseDamage = 0.f;

	UPROPERTY(EditAnywhere, Category = "Damage", meta = (ToolTip = "Heavy, dash and charged attacks: these can stagger through windup armour"))
	bool bHeavy = false;

	UPROPERTY(EditAnywhere, Category = "Damage")
	bool bKnockdown = false;

	UPROPERTY(EditAnywhere, Category = "Damage", meta = (ToolTip = "Stamina it costs"))
	float StaminaCost = 0.f;

	UPROPERTY(EditAnywhere, Category = "Damage", meta = (ToolTip = "Real seconds both fighters freeze when this lands"))
	float HitStop = 0.055f;

	UPROPERTY(EditAnywhere, Category = "Damage")
	EAttackHitPolicy HitPolicy = EAttackHitPolicy::SingleHitPerTarget;

	UPROPERTY(EditAnywhere, Category = "Damage")
	float MultiHitInterval = 0.f;

	UPROPERTY(EditAnywhere, Category = "Damage")
	int32 MultiHitMax = 1;

	// ---- Weapon sweep ----
	UPROPERTY(EditAnywhere, Category = "Weapon", meta = (ToolTip = "Socket at one end of the swept blade or hammer"))
	FName SocketStart;

	UPROPERTY(EditAnywhere, Category = "Weapon", meta = (ToolTip = "Socket at the other end"))
	FName SocketEnd;

	UPROPERTY(EditAnywhere, Category = "Weapon", meta = (ToolTip = "Sweep radius in cm"))
	float Radius = 22.f;

	// ---- Movement ----
	UPROPERTY(EditAnywhere, Category = "Movement", meta = (ToolTip = "The AI's range for this attack: how close (cm, edge to edge) it's worth starting from. The hitbox is always the swung weapon"))
	float Range = 0.f;

	UPROPERTY(EditAnywhere, Category = "Movement", meta = (ToolTip = "Most cm the attacker slides toward the target when the hit window opens"))
	float LungeCap = 0.f;

	UPROPERTY(EditAnywhere, Category = "Movement", meta = (ToolTip = "The lunge stops this far from the target, edge to edge (cm)"))
	float LungeStopDistance = 40.f;

	UPROPERTY(EditAnywhere, Category = "Movement", meta = (ToolTip = "Real seconds before the hit window that the lunge starts (and its distance is measured). 0 = at the window"))
	float LungeStartsBeforeActive = 0.f;

	UPROPERTY(EditAnywhere, Category = "Movement", meta = (ToolTip = "How far into the hit window the lunge ends, 0-1. 1 = the window's end", ClampMin = "0", ClampMax = "1"))
	float LungeEndsIntoActive = 1.f;

	UPROPERTY(EditAnywhere, Category = "Movement", meta = (ToolTip = "Ease the lunge in and out instead of a constant speed"))
	bool bEaseLunge = false;

	UPROPERTY(EditAnywhere, Category = "Movement", meta = (ToolTip = "Facing: straight ahead. Intercept: at where a moving target will be when the lunge ends. Point: a spot its owner picks (a sidestep)"))
	ELungeAim LungeAim = ELungeAim::Facing;

	UPROPERTY(EditAnywhere, Category = "Movement", meta = (ToolTip = "Boss swings: until the lunge starts, he glides toward you at his glide speed whenever you're further than the lunge's stop distance, so walking away from the windup doesn't get you out of reach. Off: he stays planted and you can outrun it"))
	bool bPressesIn = false;

	UPROPERTY(EditAnywhere, Category = "Movement", meta = (ToolTip = "Presses In: how fast he glides toward you during this windup (cm/s). 0 = his normal glide speed", ClampMin = "0"))
	float PressSpeed = 0.f;

	UPROPERTY(EditAnywhere, Category = "Movement", meta = (ToolTip = "Intercept: how far ahead of the target it may aim, at most (cm), so a dodge can't fling him past you"))
	float InterceptLeadMax = 200.f;

	UPROPERTY(EditAnywhere, Category = "Movement", meta = (ToolTip = "An eased lunge whose end follows you (cm/s): while the attacker still turns toward you, it moves toward where you are at most this fast, so walking away doesn't escape it but a dodge does. 0 = it goes where it aimed when it started"))
	float LungeFollowSpeed = 0.f;

	UPROPERTY(EditAnywhere, Category = "Delivery", meta = (ToolTip = "How far ahead of a moving target a projectile may aim (cm), never ahead of a dodge. 0 = where it stands"))
	float DeliveryLeadMax = 0.f;

	// ---- Tracking: turning toward the target during the windup ----
	UPROPERTY(EditAnywhere, Category = "Tracking", meta = (ToolTip = "Degrees per second the attacker turns toward the target. 0 = none"))
	float TrackingRate = 0.f;

	UPROPERTY(EditAnywhere, Category = "Tracking", meta = (ToolTip = "Real seconds before the hit window that tracking stops, so a late sidestep works"))
	float TrackingStopsBeforeActive = 0.f;

	UPROPERTY(EditAnywhere, Category = "Movement", meta = (ToolTip = "While this runs, fading copies of its owner are left behind (Soul Step), like the player's evade"))
	bool bAfterimages = false;

	UPROPERTY(EditAnywhere, Category = "Movement", meta = (ToolTip = "The same swing ending in a recovery (same clip, windup and hit window). If its owner has to stop here, for example because your guard broke, he switches to it so the next hit can't land while you're stunned"))
	TObjectPtr<UAttackDefinition> StopVersion;

	// ---- Branch: a held version of the attack (the charged heavy) ----
	UPROPERTY(EditAnywhere, Category = "Branch", meta = (ToolTip = "Real second where the attack waits for its owner to pick this or Branch Variant (the charge). -1 = no branch"))
	float BranchAt = -1.f;

	UPROPERTY(EditAnywhere, Category = "Branch", meta = (ToolTip = "Same clip: its pose at Branch At must match this one's. Another clip: it crossfades in and starts its own timing at the branch"))
	TObjectPtr<UAttackDefinition> BranchVariant;

	// ---- Delivery ----
	UPROPERTY(EditAnywhere, Category = "Damage", meta = (ToolTip = "A guard can't stop it"))
	bool bUnblockable = false;

	UPROPERTY(EditAnywhere, Category = "Damage", meta = (ToolTip = "No sweep: one guaranteed hit on the target as the hit window opens (the finishing blow). The sockets still carry the trail and hit effect"))
	bool bStrikesTarget = false;

	UPROPERTY(EditAnywhere, Category = "Delivery")
	EAttackDelivery Delivery = EAttackDelivery::None;

	UPROPERTY(EditAnywhere, Category = "Delivery", meta = (ToolTip = "Clip second it launches at, like the moment the hammer hits the floor. Souls: when they appear (it can be in the windup)"))
	float DeliveryClipAt = 0.f;

	UPROPERTY(EditAnywhere, Category = "Delivery", meta = (ToolTip = "Where it starts: the ring under this socket, the projectile at it. Empty: a ring centred on him, starting at his body's edge"))
	FName DeliverySocket;

	UPROPERTY(EditAnywhere, Category = "Delivery", meta = (ToolTip = "cm/s: the ring's growth or the projectile's speed"))
	float DeliverySpeed = 1000.f;

	UPROPERTY(EditAnywhere, Category = "Delivery", meta = (ToolTip = "cm: how far the ring spreads (from the impact, or from his body's edge when it's centred on him), or the projectile's range"))
	float DeliveryReach = 500.f;

	UPROPERTY(EditAnywhere, Category = "Delivery", meta = (ToolTip = "A ring from a socket: where the socket is as it launches, in his own frame (cm forward, cm right), so the warning ring can sit there through the windup. Measured from the clip (probe_ring_centres.py)"))
	FVector2D RingCentreOffset = FVector2D::ZeroVector;

	UPROPERTY(EditAnywhere, Category = "Delivery", meta = (ToolTip = "cm: the projectile's radius"))
	float DeliveryRadius = 20.f;

	UPROPERTY(EditAnywhere, Category = "Delivery")
	float DeliveryDamage = 0.f;

	UPROPERTY(EditAnywhere, Category = "Delivery", meta = (ToolTip = "A soul hit: if it lands, it takes away a piece of your max health"))
	bool bDeliverySoulFragment = false;

	UPROPERTY(EditAnywhere, Category = "Delivery", meta = (ToolTip = "Real seconds the victim freezes when it lands"))
	float DeliveryHitStop = 0.07f;

	UPROPERTY(EditAnywhere, Category = "Delivery", meta = (ToolTip = "An effect at the ring's centre (the impact), or the projectile's look"))
	TObjectPtr<UParticleSystem> DeliveryEffect;

	UPROPERTY(EditAnywhere, Category = "Delivery", meta = (ToolTip = "The ring's edge: a flat mesh on the floor resized to the ring every frame, so the look always matches the hitbox"))
	TObjectPtr<UStaticMesh> DeliveryRingMesh;

	UPROPERTY(EditAnywhere, Category = "Delivery")
	TObjectPtr<UMaterialInterface> DeliveryRingMaterial;

	UPROPERTY(EditAnywhere, Category = "Delivery", meta = (ToolTip = "The ring mesh's scale per cm of radius"))
	float DeliveryRingMeshScale = 0.02f;

	UPROPERTY(EditAnywhere, Category = "Delivery")
	float DeliveryEffectScale = 1.f;

	UPROPERTY(EditAnywhere, Category = "Delivery", meta = (ToolTip = "Where the projectile ends: on a hit or a wall"))
	TObjectPtr<UParticleSystem> DeliveryImpactEffect;

	UPROPERTY(EditAnywhere, Category = "Delivery|Sound", meta = (ToolTip = "Played with the delivery's launch: the ring going off, the bolt leaving, souls appearing (one take each time, never the same twice running)"))
	TArray<TObjectPtr<USoundBase>> DeliverySound;

	UPROPERTY(EditAnywhere, Category = "Delivery|Sound", meta = (ToolTip = "Played with the impact effect: a bolt or a soul landing, the tether draining"))
	TArray<TObjectPtr<USoundBase>> DeliveryImpactSound;

	UPROPERTY(EditAnywhere, Category = "Delivery", meta = (ToolTip = "Drain: the tether snaps for good once the target is further than this (cm)"))
	float TetherBreakDistance = 1000.f;

	UPROPERTY(EditAnywhere, Category = "Delivery", meta = (ToolTip = "Drain: it only catches a target within this many degrees of his facing (Delivery Reach is how far)"))
	float DrainHalfAngle = 60.f;

	UPROPERTY(EditAnywhere, Category = "Delivery", meta = (ToolTip = "Drain: the tether's look, from the delivery socket to the target"))
	TObjectPtr<UParticleSystem> TetherEffect;

	UPROPERTY(EditAnywhere, Category = "Delivery", meta = (ToolTip = "Drain: a mesh stretched from the delivery socket to the target's chest as the tether's line (a cylinder along its Z axis). None: only the effect"))
	TObjectPtr<UStaticMesh> TetherMesh;

	UPROPERTY(EditAnywhere, Category = "Delivery", meta = (ToolTip = "Drain: the line's material"))
	TObjectPtr<UMaterialInterface> TetherMaterial;

	UPROPERTY(EditAnywhere, Category = "Delivery", meta = (ToolTip = "Drain: how thick the line is (cm). It flares to three times this as the drain fires, then fades"))
	float TetherWidth = 8.f;

	UPROPERTY(EditAnywhere, Category = "Delivery", meta = (ToolTip = "Souls and projectiles: the ball each one is, from the moment it appears until it ends (the delivery effect stays on it). None: only the effect"))
	TObjectPtr<UStaticMesh> DeliveryBodyMesh;

	UPROPERTY(EditAnywhere, Category = "Delivery", meta = (ToolTip = "Souls and projectiles: the ball's material"))
	TObjectPtr<UMaterialInterface> DeliveryBodyMaterial;

	UPROPERTY(EditAnywhere, Category = "Delivery", meta = (ToolTip = "Souls and projectiles: how wide the ball is (cm); keep it close to the hit size, Delivery Radius x 2"))
	float DeliveryBodySize = 50.f;

	// ---- Souls: Harvested Souls. They appear at Delivery Clip At, circling the delivery socket, and are his from the hit
	// window on: they stay with him through everything else he does until he lets them go, one or two at a time.
	// Delivery Speed, Reach, Radius, Damage, Lead Max and the effects apply to each.
	UPROPERTY(EditAnywhere, Category = "Delivery|Souls", meta = (ToolTip = "How many souls he keeps circling him: the cast tops them up to this"))
	int32 SoulCount = 3;

	UPROPERTY(EditAnywhere, Category = "Delivery|Souls", meta = (ToolTip = "Real seconds between two souls he lets go together (the shortest gap when Soul Interval Max is set)"))
	float SoulInterval = 0.75f;

	UPROPERTY(EditAnywhere, Category = "Delivery|Souls", meta = (ToolTip = "Above Soul Interval: the gap is rolled between the two each time, so the rhythm can't be learned. 0 = always Soul Interval"))
	float SoulIntervalMax = 0.f;

	UPROPERTY(EditAnywhere, Category = "Delivery|Souls", meta = (ToolTip = "Real seconds a soul brightens before it flies: its tell"))
	float SoulTell = 0.25f;

	UPROPERTY(EditAnywhere, Category = "Delivery|Souls", meta = (ToolTip = "How far from the socket they circle (cm)"))
	float SoulOrbitRadius = 90.f;

	UPROPERTY(EditAnywhere, Category = "Delivery|Souls", meta = (ToolTip = "How far above the socket they circle (cm)"))
	float SoulOrbitHeight = 60.f;

	UPROPERTY(EditAnywhere, Category = "Delivery|Souls", meta = (ToolTip = "Degrees per second they go round"))
	float SoulOrbitSpeed = 200.f;

	UPROPERTY(EditAnywhere, Category = "Delivery|Souls", meta = (ToolTip = "The second of two souls let go together curves in from its side: how many degrees off the straight line it leaves"))
	float SoulArcDegrees = 50.f;

	UPROPERTY(EditAnywhere, Category = "Delivery|Souls", meta = (ToolTip = "Degrees per second a flying soul turns toward where you'll be. 0: aimed once at release. Keep it fast enough to catch you after an early dodge (BossTest.Delivery.SoulDodgeTiming)"))
	float SoulHomingRate = 0.f;

	UPROPERTY(EditAnywhere, Category = "Delivery|Souls", meta = (ToolTip = "cm. Once a soul is this close to you it stops turning and flies straight, so a dodge from here on beats it and an earlier one doesn't"))
	float SoulCommitDistance = 250.f;

	UPROPERTY(EditAnywhere, Category = "Delivery|Souls", meta = (ToolTip = "Played on a soul as it starts to brighten"))
	TObjectPtr<UParticleSystem> SoulTellEffect;

	UPROPERTY(EditAnywhere, Category = "Delivery|Souls", meta = (ToolTip = "How much bigger a soul grows while it brightens"))
	float SoulTellScale = 1.6f;

	// ---- Rise: lifting the attacker during the windup (the Finale) ----
	UPROPERTY(EditAnywhere, Category = "Rise", meta = (ToolTip = "How high he lifts during the windup (cm); only his mesh moves, his capsule stays on the floor. 0 = none"))
	float RiseHeight = 0.f;

	UPROPERTY(EditAnywhere, Category = "Rise", meta = (ToolTip = "Real second he reaches the top"))
	float RiseUntil = 0.6f;

	UPROPERTY(EditAnywhere, Category = "Rise", meta = (ToolTip = "Real seconds he takes to drop back down, ending as the hit window opens"))
	float DropTime = 0.2f;

	// ---- Struggle: he shakes while he works a stuck weapon free (Crushing Overhead's hammer in the floor) ----
	UPROPERTY(EditAnywhere, Category = "Struggle", meta = (ToolTip = "Clip second the weapon gets stuck (the main clip's own time). Below 0: no struggle"))
	float StruggleFrom = -1.f;

	UPROPERTY(EditAnywhere, Category = "Struggle", meta = (ToolTip = "Clip second it comes free"))
	float StruggleTo = -1.f;

	UPROPERTY(EditAnywhere, Category = "Struggle", meta = (ToolTip = "Degrees his upper body shakes at the hardest moment, just before it comes free"))
	float StruggleShake = 1.2f;

	// ---- Soul Exposure: part of the recovery where his poise takes extra damage ----
	UPROPERTY(EditAnywhere, Category = "Exposure", meta = (ToolTip = "Real seconds into the recovery the exposure starts"))
	float ExposedFrom = 0.f;

	UPROPERTY(EditAnywhere, Category = "Exposure", meta = (ToolTip = "Real seconds he stays exposed. 0 = never"))
	float ExposedFor = 0.f;

	// ---- Effects ----
	UPROPERTY(EditAnywhere, Category = "Effects")
	TArray<FAttackCue> Cues;

	UPROPERTY(EditAnywhere, Category = "Effects", meta = (ToolTip = "A trail between the two weapon sockets while the hit window is open"))
	TObjectPtr<UParticleSystem> TrailEffect;

	UPROPERTY(EditAnywhere, Category = "Effects", meta = (ToolTip = "Played where the weapon meets the body"))
	TObjectPtr<UParticleSystem> HitEffect;

	UPROPERTY(EditAnywhere, Category = "Effects")
	float HitEffectScale = 1.f;

	// ---- Armour: whether hits can stagger the attacker in each phase (recovery never has any) ----
	UPROPERTY(EditAnywhere, Category = "Armour")
	EAttackArmor WindupArmor = EAttackArmor::None;

	UPROPERTY(EditAnywhere, Category = "Armour")
	EAttackArmor ActiveArmor = EAttackArmor::None;

	FAttackTiming GetTiming() const;
	EHitPolicy GetHitPolicy() const;
	EArmor GetWindupArmor() const { return ToArmor(WindupArmor); }
	EArmor GetActiveArmor() const { return ToArmor(ActiveArmor); }
	static EArmor ToArmor(EAttackArmor Armor) { return Armor == EAttackArmor::Full ? EArmor::Full : Armor == EAttackArmor::Windup ? EArmor::Windup : EArmor::None; }

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
