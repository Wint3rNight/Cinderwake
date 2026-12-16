// Runs one attack at a time from a UAttackDefinition: moves its timeline forward on the owner's clock, poses the
// animation to match, lunges, sweeps the weapon during the hit window, sends hits to the target and applies hit-stop.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Combat/AttackTimeline.h"
#include "Combat/HitResolver.h"
#include "Combat/WeaponSounds.h"
#include "AttackComponent.generated.h"

DECLARE_MULTICAST_DELEGATE_TwoParams(FOnAttackHitLanded, const FHitOutcome& /*Outcome*/, AActor* /*Victim*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnAttackStepStarted, const class UAttackDefinition* /*Step*/, uint32 /*InstanceId*/);

class UAnimMontage;
class UAnimSequenceBase;
class UCurveFloat;
class UParticleSystemComponent;
class UAttackDefinition;
class USkeletalMeshComponent;

UCLASS(ClassGroup = (Combat), meta = (BlueprintSpawnableComponent))
class BOSSTEST_API UAttackComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UAttackComponent();
	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(EditAnywhere, Category = "Attack", meta = (ToolTip = "Montage slot in the owner's animation blueprint"))
	FName MontageSlot = TEXT("FullBody");

	// Hitboxes and lunge targets are drawn while BossTest.DrawHitboxes is on.
	static bool ShouldDrawDebug();
	static void SetDrawDebug(bool bOn);

	// BlendIn: seconds the attack's clip blends in over what played before; bEasedBlend uses a smooth curve.
	// ExtraHold: makes this play's hold longer (or shorter) by this much.
	bool StartAttack(UAttackDefinition* Definition, AActor* InTarget, float BlendIn = 0.08f, bool bEasedBlend = false, float ExtraHold = 0.f);

	// Queues the next step of a sequence: when the running attack ends, this one starts in the same frame, so there's
	// no moment without armour. CanContinue can refuse it (a stagger is waiting). Cleared whenever an attack ends.
	void QueueNext(UAttackDefinition* Next, float ExtraHold = 0.f);
	// Queues a combo's follow-up to start this far into the running attack's recovery. CanContinue is asked once, then;
	// if it refuses, the queue clears and the running attack plays its full recovery.
	void QueueNextAt(UAttackDefinition* Next, float ExtraHold, float ChainIntoRecovery);
	// Queues a decision instead of a set follow-up (a string): this far into the running attack's recovery, ChooseNext is
	// asked what comes next, in the same tick, so there's no frame without armour. It can answer nothing: then the attack
	// plays its full recovery. It can also answer a later start (OutChainAt, seconds into the recovery): then it's queued
	// for then, like QueueNextAt.
	void QueueDecisionAt(float ChainIntoRecovery);
	TFunction<UAttackDefinition*(float& OutExtraHold, float& OutChainAt)> ChooseNext;
	void ClearQueue();
	// Swaps the running attack for one on the same clip with the same windup and hit window but a different recovery
	// (when your guard breaks on his first hit, he stops). Only before the hit window ends; clears the queue.
	// The hits already landed are kept.
	bool SwapRecovery(UAttackDefinition* SameClip);
	bool HasQueued() const { return QueuedNext != nullptr || bQueuedDecision; }
	TFunction<bool()> CanContinue;
	FOnAttackStepStarted OnStepStarted;

	// Stops every effect the attack owns (looping cues, the trail). Called when an attack ends, and by the owner on
	// death and reset.
	void ClearEffects();

	uint32 GetInstanceId() const { return CurrentDefinition ? InstanceId : 0; }
	static uint32 AllocateInstanceId(); // ids for anything that hits (attacks, rings, projectiles): never 0, never reused
	void StopAttack(float BlendOut = 0.2f, bool bEased = false);

	// Once an attack frees its owner, its clip can keep playing its follow-through for SettleTime (no hits, no armour,
	// just the look), then blend out. Any new attack or clip replaces it; the owner ends it early by moving.
	bool IsSettling() const { return SettleMontage != nullptr; }
	void StopSettle(float BlendOut = 0.25f);
	// Swaps the running attack for its held version (the charged heavy), keeping the same instance so nothing gets hit
	// twice. Same clip: carries on with no pop. Another clip: crossfades to it and the new timeline starts at 0.
	bool SwitchTo(UAttackDefinition* Definition);

	UPROPERTY(EditAnywhere, Category = "Attack", meta = (ToolTip = "Seconds a branch variant on another clip crossfades in"))
	float SwitchBlend = 0.20f;

	// An attack with a branch waits at BranchAt until its owner chooses, later in the same frame: true takes the held
	// version (SwitchTo), false carries on. If nobody chooses within a moment, it carries on by itself.
	bool IsAtBranch() const;
	bool ResolveBranch(bool bTakeVariant);

	bool IsAttacking() const { return CurrentDefinition != nullptr; }
	const UAttackDefinition* GetCurrent() const { return CurrentDefinition; }
	FAttackSample GetSample() const;
	float GetElapsed() const { return Elapsed; }
	// True during the running attack's Soul Exposure (part of its recovery where his poise takes extra damage).
	bool IsExposed() const;
	// How high the running attack lifts its owner right now (cm), for tests and the debug overlay.
	float GetRiseOffset() const { return RiseOffset; }
	// Seconds until this attack's hit window opens (its hold included); below 0 once it has opened or with no attack.
	float GetTimeToActive() const { return IsAttacking() && Elapsed < Timing.Windup ? Timing.Windup - Elapsed : -1.f; }
	// Seconds until this attack is over, recovery included; below 0 with no attack.
	float GetTimeLeft() const { return IsAttacking() ? Timing.Windup + Timing.Active + Timing.Recovery - Elapsed : -1.f; }
	float GetTimeToFree() const;      // attack-clock seconds until the attack frees its owner; 0 when none runs

	// Fires for every hit this component lands (Result == Hit).
	FOnAttackHitLanded OnHitLanded;

	// Fires for every result of a sweep (hit, blocked, perfect guard, dodged, immune), with the instance.
	DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnSweepResolved, const FHitOutcome& /*Outcome*/, AActor* /*Victim*/, uint32 /*InstanceId*/);
	FOnSweepResolved OnSweepResolved;

	// True while the running attack's lunge hasn't started yet (the windup and most of the hold).
	bool IsBeforeLunge() const { return CurrentDefinition != nullptr && !bLungeDone; }
	// The lunge's destination while one runs (for the debug overlay).
	bool IsLunging() const;
	FVector GetLungeTarget() const { return LungeTarget; }

	// Where a Point-aimed lunge goes (Soul Step's sidestep). Set it right after StartAttack; the attack's end clears it.
	void SetLungePoint(const FVector& Point) { LungePoint = Point; bHasLungePoint = true; }

	// Keeps an intercepting dash inside the arena: it aims no further than Radius from Centre.
	void SetArena(const FVector& Centre, float Radius) { ArenaCentre = Centre; ArenaRadius = Radius; }

	// The weapon's sounds: a hit, a block or a deflect plays where the blade met the body.
	void SetWeaponSounds(const FWeaponSounds& InSounds) { Sounds = InSounds; }
	int32 GetSoundsPlayed() const { return SoundsPlayed; } // tests: counted even with no audio device
	int32 GetSwingsPlayed() const { return SwingsPlayed; }

private:
	void Pose(const FAttackSample& Sample);
	UAnimSequenceBase* SpanClip(EAttackSpan Span) const;
	void UpdateCues(float ClipTime);
	void UpdateTrails(bool bActive);
	void EndTrails();
	void Deliver();
	void ShowRingWarning(); // the ring attack's warning on the floor, where its burst will start
	bool StartQueued(); // true if the queued step started (the running attack is replaced)
	UAnimMontage* PlayPaused(UAnimSequenceBase* Clip, float BlendIn, bool bEased);
	void SweepWeapon();
	// Sends every victim of this frame's strike through the resolver, with its hit-stop, effect and events.
	// Contacts: where the sweep first touched each victim (same order); empty for a scripted strike, which uses the blade's tip.
	void ResolveVictims(TConstArrayView<class UCombatantComponent*> Victims, TConstArrayView<FVector> Contacts = {});
	void PlayWeaponSound(const TArray<TObjectPtr<USoundBase>>& Set, int32& Last, const FVector& At, float Volume);
	void PlaySwing();
	// Where the lunge would go if it started now: which way, and how far. False when it wouldn't move him.
	bool PlanLunge(float Duration, FVector& Forward, float& Distance) const;
	void ApplyLunge(float Duration);
	void TrackTarget(float Step);
	void SetOwnerArmor(EArmor Armor);
	void EndAttack();
	USkeletalMeshComponent* GetOwnerMesh() const;

	UPROPERTY()
	TObjectPtr<UAttackDefinition> CurrentDefinition;

	UPROPERTY()
	TObjectPtr<UAnimMontage> Montage;

	FAttackTiming Timing;
	float Elapsed = 0.f;
	FVector RiseBase = FVector::ZeroVector;  // the mesh's place on the capsule before a rise
	bool bRising = false;
	float RiseOffset = 0.f;
	void ApplyRise();
	void EndRise();
	uint32 InstanceId = 0;
	TWeakObjectPtr<AActor> Target;
	FHitRegistry Registry;
	TArray<FVector> PrevPoints;
	// Scratch space for the sweep, kept between frames so a swing allocates nothing once it has run once.
	TArray<FVector> SweepPoints;
	TArray<FHitResult> SweepHits;
	bool bLungeDone = false;
	bool bAtBranch = false;
	bool bBranchResolved = false;
	float BranchWait = 0.f;
	uint16 LungeId = 0; // root motion source id, 0 when none is running
	TSharedPtr<struct FRootMotionSource_MoveToDynamicForce> FollowingLunge; // an eased lunge whose end can still move
	void FollowTarget(float Step);
	EAttackSpan CurrentSpan = EAttackSpan::Main;
	bool bDeliveryDone = false;
	bool bStruckTarget = false;     // bStrikesTarget: its one hit has resolved
	bool bTrailsOn = false;
	TArray<bool> CueFired;

	UPROPERTY()
	TObjectPtr<UAnimMontage> SettleMontage;
	float SettleLeft = 0.f;
	float SettleBlendOut = 0.2f;
	bool bSettleEased = false;
	void TickSettle(float DeltaTime);

	UPROPERTY()
	TObjectPtr<UAttackDefinition> QueuedNext;
	bool bQueuedDecision = false; // ChooseNext picks the follow-up at the chain point
	float QueuedHold = 0.f;
	float QueuedChainAt = -1.f; // when in the running attack's recovery it starts; below 0: when the attack ends

	UPROPERTY()
	TArray<TObjectPtr<UParticleSystemComponent>> CueComponents; // looping cues, by cue index (null when none)

	UPROPERTY()
	TArray<TObjectPtr<UParticleSystemComponent>> OneShotCues; // attached one-shots: stopped (not cut) when the attack ends

	UPROPERTY()
	TObjectPtr<UParticleSystemComponent> TrailComponent; // one, reused: the trail effect needs to be attached to the mesh
	FVector LungeTarget = FVector::ZeroVector;
	FVector LungePoint = FVector::ZeroVector;
	bool bHasLungePoint = false;
	FVector ArenaCentre = FVector::ZeroVector;
	float ArenaRadius = 0.f; // 0: no arena

	UPROPERTY()
	TObjectPtr<UCurveFloat> EaseCurve; // smoothstep progress for eased lunges

	static uint32 NextInstanceId;
	FWeaponSounds Sounds;
	int32 LastHitSound = -1;
	int32 LastLayerSound = -1;
	int32 LastBlockSound = -1;
	int32 LastDeflectSound = -1;
	int32 LastSwingSound = -1;
	int32 SoundsPlayed = 0;
	int32 SwingsPlayed = 0;
	bool bSwingPlayed = false;
};
