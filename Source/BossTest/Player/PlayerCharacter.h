// Feng Mao, the player. The rules live in FPlayerActions; this class reads input, feeds the rules, and carries out
// their commands: clips on the montage slot, pushes for the dodge and sprint, and attacks through UAttackComponent.
// Attack assets and clips are set on BP_FengMao.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Player/CameraProfiles.h"
#include "Player/DodgeProfile.h"
#include "Player/LegsRate.h"
#include "Player/PlayerActions.h"
#include "Settings/CinderBindings.h"
#include "Combat/Afterimages.h"
#include "Combat/WeaponSounds.h"
#include "Audio/Footsteps.h"
#include "Audio/MoveSounds.h"
#include "PlayerCharacter.generated.h"

class UAnimMontage;
class UParticleSystem;
class UParticleSystemComponent;
class UAnimSequenceBase;
class UAttackComponent;
class UAttackDefinition;
class UCameraComponent;
class UCombatantComponent;
class UCurveFloat;
class ULockOnComponent;
class USpringArmComponent;
struct FHitOutcome;

UCLASS()
class BOSSTEST_API APlayerCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	explicit APlayerCharacter(const FObjectInitializer& ObjectInitializer);
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
#if WITH_EDITOR
	// A number changed in the Details panel while playing takes effect at once.
	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
#endif
	virtual void PossessedBy(AController* NewController) override;

	// ---- Attacks (data assets in Content/BossTest/Attacks/Player) ----
	UPROPERTY(EditDefaultsOnly, Category = "Player|Attacks", meta = (ToolTip = "Light attacks in combo order; loops back to the first"))
	TArray<TObjectPtr<UAttackDefinition>> LightAttacks;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Attacks")
	TObjectPtr<UAttackDefinition> HeavyAttack;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Attacks", meta = (ToolTip = "The quick combo: lights that come out shortly after a dodge started, in order"))
	TArray<TObjectPtr<UAttackDefinition>> DodgeLightAttacks;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Attacks", meta = (ToolTip = "The leaping slam: a heavy that comes out shortly after a dodge started"))
	TObjectPtr<UAttackDefinition> DodgeHeavyAttack;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Attacks", meta = (ToolTip = "The charged heavy: switched to when RMB is still held at the heavy's branch point"))
	TObjectPtr<UAttackDefinition> ChargedHeavyAttack;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Attacks", meta = (ToolTip = "A light after sprinting for a moment"))
	TObjectPtr<UAttackDefinition> SprintAttack;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Attacks", meta = (ToolTip = "The second heavy, a rising uppercut: the heavy that follows heavy 1, the charged heavy or the slam"))
	TObjectPtr<UAttackDefinition> Heavy2Attack;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Attacks", meta = (ToolTip = "Light 1 out of the slam's landing crouch: a longer windup so he stands up first"))
	TObjectPtr<UAttackDefinition> LightRiseAttack;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Attacks", meta = (ToolTip = "The finishing blow on his slumped stagger: a guaranteed hit"))
	TObjectPtr<UAttackDefinition> RiposteAttack;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Heal", meta = (ToolTip = "Heal clip second where his raised hand is held: the clip plays up to here as the heal starts"))
	float HealClipHoldFrom = 0.20f;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Heal", meta = (ToolTip = "Heal clip second the held pose creeps to by the time the health lands; the rest of the clip plays in the heal's tail"))
	float HealClipHoldTo = 0.40f;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Heal", meta = (ToolTip = "Seconds from the heal's start to the held pose"))
	float HealRiseTime = 0.25f;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Heal", meta = (ToolTip = "Glow on his raised hand while the heal channels; it fades when the health lands or the heal is interrupted"))
	TObjectPtr<UParticleSystem> HealEffect;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Heal", meta = (ToolTip = "Bone or socket the heal's glow follows"))
	FName HealEffectSocket = TEXT("hand_l");

	UPROPERTY(EditDefaultsOnly, Category = "Player|Attacks", meta = (ToolTip = "Seconds the finishing blow's snap to its spot in front of him takes"))
	float RiposteSnapTime = 0.15f;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Attacks", meta = (ToolTip = "Seconds a heavy started from another attack's chain point blends in (eased); a fresh attack blends faster"))
	float ChainedHeavyBlend = 0.15f;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Attacks", meta = (ToolTip = "Seconds the stand-up Light 1 blends in out of the slam's crouch (eased)"))
	float LightRiseBlend = 0.22f;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Attacks", meta = (ToolTip = "Glow on the blade while the heavy charges"))
	TObjectPtr<UParticleSystem> ChargeEffect;

	// ---- Guard (hold Q or the mouse's back button) ----
	UPROPERTY(EditDefaultsOnly, Category = "Player|Guard", meta = (ToolTip = "Its start plays while the guard is rising"))
	TObjectPtr<UAnimSequenceBase> GuardRaiseClip;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Guard")
	TObjectPtr<UAnimSequenceBase> GuardLoopClip;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Guard", meta = (ToolTip = "Played when the guard drops; any action cuts it"))
	TObjectPtr<UAnimSequenceBase> GuardLowerClip;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Guard")
	TObjectPtr<UAnimSequenceBase> GuardWalkForward;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Guard")
	TObjectPtr<UAnimSequenceBase> GuardWalkBack;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Guard")
	TObjectPtr<UAnimSequenceBase> GuardWalkLeft;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Guard")
	TObjectPtr<UAnimSequenceBase> GuardWalkRight;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Guard", meta = (ToolTip = "cm/s the guard-walk clips were made for"))
	float GuardWalkAuthoredSpeed = 350.f;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Guard", meta = (ToolTip = "A short twitch for a blocked hit"))
	TObjectPtr<UAnimSequenceBase> BlockClip;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Guard", meta = (ToolTip = "The guard break's stagger (its start, held)"))
	TObjectPtr<UAnimSequenceBase> GuardBreakClip;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Guard", meta = (ToolTip = "A small spark: a normal block"))
	TObjectPtr<UParticleSystem> BlockEffect;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Soul", meta = (ToolTip = "On you when a hit wins back a soul fragment"))
	TObjectPtr<UParticleSystem> FragmentReturnEffect;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Guard", meta = (ToolTip = "The big spark of a perfect guard"))
	TObjectPtr<UParticleSystem> PerfectGuardEffect;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Guard", meta = (ToolTip = "Scale of the perfect guard's spark"))
	float PerfectGuardEffectScale = 1.6f;

	UPROPERTY(EditAnywhere, Category = "Player|Guard", meta = (ToolTip = "cm/s walking with the guard up"))
	float GuardWalkSpeed = 270.f;

	UPROPERTY(EditAnywhere, Category = "Player|Heal", meta = (ToolTip = "cm/s walking while healing. 150 is where his locomotion blend space plays the pure walk; the walk plays slower to match (Walk Clip Speed)"))
	float HealWalkSpeed = 150.f;

	// ---- The evade (dodge and backstep) ----
	// Each plays part of its clip, posed from the dodge's own clock (so it pauses in hit-stop), and leaves fading
	// afterimages behind him. (The start burst and trails still work but are unset.)
	UPROPERTY(EditDefaultsOnly, Category = "Player|Evade")
	TObjectPtr<UAnimSequenceBase> DodgeClip;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Evade", meta = (ToolTip = "Clip seconds where the dodge's pose starts"))
	float DodgeClipStart = 0.f;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Evade", meta = (ToolTip = "Clip seconds reached when the dodge ends"))
	float DodgeClipEnd = 0.f;

	// The dodge's pose follows his speed, not the clock: the deepest lean creeps while he's faster than a run. At
	// Re Dodge At, with the stick held he plays on into the push-off; with none he plants into a stop.
	UPROPERTY(EditDefaultsOnly, Category = "Player|Evade", meta = (ToolTip = "Clip seconds: the lean the dodge snaps into..."))
	float DodgeLeanFrom = 0.33f;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Evade", meta = (ToolTip = "... crept to by Re Dodge At (the clip's deepest lean)"))
	float DodgeLeanTo = 0.43f;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Evade", meta = (ToolTip = "Seconds to blend into the dodge's lean. 0.02: he's leaning on the first frame, a snap that reads as a burst; 0.05-0.08 softens it into a few frames"))
	float DodgeBlendIn = 0.02f;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Evade", meta = (ToolTip = "Clip seconds: the push-off played on at normal speed when the stick takes over, then blended out"))
	float DodgePushOffTo = 0.63f;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Evade", meta = (ToolTip = "The plant when the dodge ends with no stick held"))
	TObjectPtr<UAnimSequenceBase> DodgeStopClip;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Evade", meta = (ToolTip = "Stop clip seconds where the plant starts. It plays at normal speed to Dodge Stop Slow Until, then faster to Dodge Stop To (his idle)"))
	float DodgeStopFrom = 1.35f;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Evade")
	float DodgeStopSlowUntil = 1.50f;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Evade")
	float DodgeStopTo = 2.05f;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Evade")
	TObjectPtr<UAnimSequenceBase> BackstepClip;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Evade")
	float BackstepClipStart = 0.f;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Evade")
	float BackstepClipEnd = 0.f;

	// Afterimages: fading copies of his pose left where he was. A fixed pool made once, so a dodge allocates nothing.
	UPROPERTY(EditDefaultsOnly, Category = "Player|Evade", meta = (ToolTip = "Translucent, works on skeletal meshes, with Opacity and Color parameters. None: no afterimages"))
	TObjectPtr<UMaterialInterface> AfterimageMaterial;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Evade", meta = (ToolTip = "Copies per evade; copy i appears when the dodge's clock passes i x the interval, so new copies mean you're invulnerable"))
	int32 AfterimageCount = 5;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Evade", meta = (ToolTip = "Seconds of dodge clock between copies"))
	float AfterimageInterval = 0.05f;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Evade", meta = (ToolTip = "Seconds each copy takes to fade out"))
	float AfterimageLife = 0.30f;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Evade", meta = (ToolTip = "A copy's opacity when it appears"))
	float AfterimageOpacity = 0.35f;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Evade")
	FLinearColor AfterimageColor = FLinearColor(0.45f, 0.7f, 1.f);

	// ---- Clips (played on MontageSlot) ----
	UPROPERTY(EditDefaultsOnly, Category = "Player|Clips")
	TObjectPtr<UAnimSequenceBase> HitReactFront;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Clips")
	TObjectPtr<UAnimSequenceBase> HitReactBack;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Clips")
	TObjectPtr<UAnimSequenceBase> HitReactLeft;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Clips")
	TObjectPtr<UAnimSequenceBase> HitReactRight;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Clips")
	TObjectPtr<UAnimSequenceBase> KnockdownFront;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Clips")
	TObjectPtr<UAnimSequenceBase> KnockdownBack;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Clips", meta = (ToolTip = "Played after the knockdown's fall, from where the fall lands; both fit the knockdown"))
	TObjectPtr<UAnimSequenceBase> KnockdownGetUp;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Clips", meta = (ToolTip = "Clip second the knockdown's fall starts from (skips a standing stagger: the hit is the impact)"))
	float KnockdownFallFrom = 0.35f;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Heal", meta = (ToolTip = "Posed from the heal's own clock: up to Heal Clip Hold From, a creep to Heal Clip Hold To while it channels, then the rest in the tail. Moving, it plays over the walk's upper body"))
	TObjectPtr<UAnimSequenceBase> HealClip;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Clips", meta = (ToolTip = "Looped while sprinting"))
	TObjectPtr<UAnimSequenceBase> SprintClip;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Clips")
	TObjectPtr<UAnimSequenceBase> DeathClip;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Clips", meta = (ToolTip = "Feng Mao's animation blueprint only has an UpperBody slot; it plays full body when he isn't steering"))
	FName MontageSlot = TEXT("UpperBody");

	// ---- Rules, copied into the action model when play starts ----
	UPROPERTY(EditDefaultsOnly, Category = "Player|Rules", meta = (ShowOnlyInnerProperties))
	FPlayerTuning Rules;

	// ---- Movement ----
	UPROPERTY(EditAnywhere, Category = "Player|Movement", meta = (ToolTip = "cm/s. His legs play faster or slower to match (Jog Clip Speed), up to 1.35x. Keep it above his glide and below his chase speed in both phases (BossTest.Data.MovementRelations checks)"))
	float RunSpeed = 480.f;

	// The speeds his locomotion clips were animated for, measured from a planted foot (probe_move_speeds.py). His legs
	// play at his real speed divided by these, so the feet don't slide.
	UPROPERTY(EditAnywhere, Category = "Player|Movement", meta = (ToolTip = "cm/s the walk clip's feet move at"))
	float WalkClipSpeed = 218.f;

	UPROPERTY(EditAnywhere, Category = "Player|Movement", meta = (ToolTip = "cm/s the jog clips' feet move at (the run and the strafe)"))
	float JogClipSpeed = 380.f;

	UPROPERTY(EditAnywhere, Category = "Player|Movement", meta = (ToolTip = "cm/s the sprint clip's feet move at"))
	float SprintClipSpeed = 710.f;

	// Strafing when locked on: he keeps facing the target and the jog clip follows the direction he moves in, played
	// full body like the guard walk. Sprinting breaks it, as in souls games.
	UPROPERTY(EditDefaultsOnly, Category = "Player|Strafe")
	TObjectPtr<UAnimSequenceBase> StrafeForward;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Strafe")
	TObjectPtr<UAnimSequenceBase> StrafeBack;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Strafe")
	TObjectPtr<UAnimSequenceBase> StrafeLeft;

	UPROPERTY(EditDefaultsOnly, Category = "Player|Strafe")
	TObjectPtr<UAnimSequenceBase> StrafeRight;

	UPROPERTY(EditAnywhere, Category = "Player|Strafe", meta = (ToolTip = "cm/s moving sideways or back while locked on (forward stays Run Speed)"))
	float StrafeSideSpeed = 400.f;

	// Orientation warping: on a diagonal the nearest of the four clips can point well off, so the skeleton turns by the
	// difference and the spine turns back part of it (OrientationWarp.h). Used by the strafe and the guard walk.
	UPROPERTY(EditAnywhere, Category = "Player|Strafe", meta = (ToolTip = "Share of the warp the spine turns back so the chest stays toward the target (0 none, 1 all)"))
	float WarpChestCounter = 0.5f;

	UPROPERTY(EditAnywhere, Category = "Player|Strafe", meta = (ToolTip = "How fast the warp follows its target, per second"))
	float WarpInterpSpeed = 15.f;

	UPROPERTY(EditAnywhere, Category = "Player|Movement", meta = (ToolTip = "cm/s. His sprint clip was made for about Sprint Clip Speed. Keep it above his chase speed in both phases"))
	float SprintSpeed = 720.f;

	UPROPERTY(EditAnywhere, Category = "Player|Sound", meta = (ToolTip = "His sword cutting the air, and hitting a body, a guard, or being deflected"))
	FWeaponSounds WeaponSounds;

	UPROPERTY(EditAnywhere, Category = "Player|Sound", meta = (ToolTip = "His dodges and his footsteps"))
	FMoveSounds MoveSounds;

	// The dodge's distance: 3.0 m while invulnerable (an Elden Ring medium roll covers 3.2 m in its 0.43 s), and at the
	// steering point it's moving at the run's speed, so steering out of it doesn't jerk. Docs/tools/movement_study.py
	// shows how these fit with the rest; BossTest.Data.MovementRelations checks them.
	UPROPERTY(EditAnywhere, Category = "Player|Movement", meta = (ToolTip = "cm over the whole dodge"))
	float DodgeDistance = 460.f;

	UPROPERTY(EditAnywhere, Category = "Player|Movement", meta = (ToolTip = "cm covered by DodgeEarlyTime, so most of the distance comes early"))
	float DodgeEarlyDistance = 270.f;

	UPROPERTY(EditAnywhere, Category = "Player|Movement")
	float DodgeEarlyTime = 0.25f;

	UPROPERTY(EditAnywhere, Category = "Player|Movement", meta = (ToolTip = "cm; same timing and shape as the dodge"))
	float BackstepDistance = 200.f;

	UPROPERTY(EditAnywhere, Category = "Player|Movement", meta = (ToolTip = "Without lock-on, an attack lunges at a target within this many degrees of where you face"))
	float LungeTargetAngle = 60.f;

	// The camera's speed at sensitivity 1 (the Settings screen scales both).
	UPROPERTY(EditAnywhere, Category = "Player|Camera", meta = (ToolTip = "Degrees the camera turns per mouse count"))
	float MouseDegreesPerCount = 0.175f;

	UPROPERTY(EditAnywhere, Category = "Player|Camera", meta = (ToolTip = "Degrees per second across with the right stick all the way over"))
	float StickYawRate = 180.f;

	UPROPERTY(EditAnywhere, Category = "Player|Camera", meta = (ToolTip = "Degrees per second up and down with the right stick all the way over"))
	float StickPitchRate = 110.f;

	UPROPERTY(EditAnywhere, Category = "Player|Camera", meta = (ToolTip = "How far back the camera sits and how far it tilts: normal, close to him, him in the air, his wide attacks"))
	FCameraProfiles CameraProfiles;

	// ---- Read by the HUD and the debug controller ----
	const FPlayerActions& GetActions() const { return Actions; }
	const FCameraProfile& GetCameraNow() const { return CameraNow; } // the camera profile it's easing through now
	const UCombatantComponent* GetCombatant() const { return Combatant; }
	bool IsStaminaFlashing() const;   // a press was just refused (the HUD flashes the stamina bar)
	UAttackComponent* GetAttacks() const { return Attacks; }
	int32 GetVisibleAfterimages() const;
	const UAnimSequenceBase* GetStrafeClip() const { return StrafeClipShown; }
	const UAnimSequenceBase* GetGuardClip() const { return GuardClipShown; }
	float GetWarpAngle() const { return WarpAngle; } // degrees the skeleton is turned now (+ right)
	bool IsLockedOn() const;
	FString DebugLine() const;
	FString LastEventText() const { return LastEventTime > 0.f ? LastEvent : FString(); }

	// Puts everything back for a retry: full health, every heal charge, full stamina, no fragments, back at the start.
	void ResetPlayer();

	// Shakes the camera, as on a heavy hit.
	void KickCamera(float Amplitude, float Duration) { CameraKick(Amplitude, Duration); }
	// Points the camera at Target with the arm at ArmLength (the boss's transformation); null goes back to normal.
	void SetFraming(const AActor* Target, float ArmLength);
	bool IsFraming() const { return FrameTarget.IsValid(); }
	void AddFragmentForTesting();
	// Debug: nothing can hurt you (stays on through resets until toggled off).
	void ToggleInvincible();
	bool IsInvincible() const { return bInvincible; }
	// The menus and the title block your input: you can't act until the fight is yours.
	void SetInputBlocked(bool bBlocked) { bInputBlocked = bBlocked; }
	bool IsInputBlocked() const { return bInputBlocked; }
	void SetStaminaForTesting(float Value) { Actions.Stamina.Current = Value; }
	// Tests: feet planted while moving (counted with or without footstep sounds), dodge sounds played, and the lowest
	// and highest a foot has been over the floor (to set the step heights from).
	int32 GetStepsTaken() const { return StepsTaken; }
	int32 GetDodgeSoundsPlayed() const { return DodgeSoundsPlayed; }
	FVector2D GetFootHeightRange() const { return FVector2D(LowestFoot, HighestFoot); }

protected:
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USpringArmComponent> Arm;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UCameraComponent> Camera;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UAttackComponent> Attacks;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UCombatantComponent> Combatant;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<ULockOnComponent> LockOn;

private:
	double StaminaFlashUntil = 0.0; // world time; a refused press flashes the stamina bar until then
	void ReadInput(FPlayerFrame& Frame);
	void Execute(const FPlayerCommands& Commands);
	// Blends in over the attack's own BlendIn, or MinBlendIn if that's longer (a chained heavy), eased if either asks.
	void StartAttack(UAttackDefinition* Definition, float MinBlendIn = 0.f, bool bForceEase = false);
	void StartDodge(bool bBackstep);
	void EndDodgePush();
	void TickEvadeVisuals(float DeltaSeconds);
	void TickDodgeStop();
	void TickStrafeVisuals();
	void StopStrafe();
	void TickWarp(float DeltaSeconds);
	// Which of four clips shows a movement at AngleDeg (0 ahead, +90 right), keeping Current within its hysteresis.
	UAnimSequenceBase* PickDirectionalClip(float AngleDeg, const UAnimSequenceBase* Current, UAnimSequenceBase* Forward, UAnimSequenceBase* Right,
		UAnimSequenceBase* Back, UAnimSequenceBase* Left);
	// The warp that makes Shown step along AngleDeg; 0 if Shown isn't one of the four.
	float WarpFor(float AngleDeg, const UAnimSequenceBase* Shown, const UAnimSequenceBase* Forward, const UAnimSequenceBase* Right,
		const UAnimSequenceBase* Back, const UAnimSequenceBase* Left) const;
	bool HasStrafeClips() const { return StrafeForward && StrafeBack && StrafeLeft && StrafeRight; }
	void ReleaseDodgePush();
	void EndEvadeVisuals(float BlendOut);
	void SetSprinting(bool bOn);
	void TickGuardVisuals();
	void PushBack(float Distance, float Duration);
	void TickChargeEffect();
	void TickHealVisuals();
	FLegClips LegClips() const;
	void SetLegsRate(float Rate); // how fast his whole animation plays; 1 except while his blend space plays the walk or jog
	void TickFootsteps(float DeltaSeconds);
	FFootstepDetector Footsteps;
	int32 LastStepSound = -1;
	int32 LastDodgeSound = -1;
	int32 StepsTaken = 0;
	int32 DodgeSoundsPlayed = 0;
	float LowestFoot = 1e6f;
	float HighestFoot = -1e6f;
	void StopHealEffect();
	void TickMovement();
	void SyncCombatant();
	void ApplyGuardTuning();
	void BuildDodgeProfile();
	void TickCamera();
	FCameraSituation CameraSituation() const; // what the camera's profile depends on this frame
	void PlayReaction(bool bKnockdown);
	float KnockdownGetUpIn = -1.f; // gameplay seconds until the knockdown's get-up clip starts; below 0 when none waits
	float KnockdownRate = 1.f;
	UAnimMontage* PlayClip(UAnimSequenceBase* Clip, float Rate, float BlendIn, float BlendOut, int32 Loops = 1, float StartAt = 0.f);
	void StopClip(float BlendOut);
	void FaceForAction();
	AActor* LungeTarget() const;
	class ABossCharacter* FindBoss() const;
	void StartRiposte();
	void TickRiposteSnap(float DeltaSeconds);
	FVector InputDirection() const;
	void CameraKick(float Amplitude, float Duration);
	void SetEvent(const FString& Text, float Seconds);
	void OnHitResolved(const FHitOutcome& Outcome, AActor* Attacker);
	void OnHitLanded(const FHitOutcome& Outcome, AActor* Victim);

	FPlayerActions Actions;
	FDodgeProfile DodgeProfile;
	FDodgeProfile BackstepProfile;

	UPROPERTY()
	TObjectPtr<UCurveFloat> DodgeDistanceCurve; // the profile's distance over normalized time, 0 to 1; dodge and backstep share it

	UPROPERTY()
	TObjectPtr<UAnimMontage> ClipMontage;

	UPROPERTY()
	TObjectPtr<UAnimMontage> EvadeMontage;

	UPROPERTY()
	TObjectPtr<UAnimSequenceBase> GuardClipShown; // which guard clip is on the slot (raise, loop or a walk)

	float GuardClipAge = 0.f; // since the guard clip last changed (a minimum dwell stops flicker)

	UPROPERTY()
	TObjectPtr<UParticleSystemComponent> ChargeFX;

	UPROPERTY()
	TObjectPtr<UParticleSystemComponent> HealFX;

	UPROPERTY()
	TObjectPtr<UAnimMontage> HealMontage; // the heal clip on the slot, posed every tick while healing

	UPROPERTY()
	FAfterimagePool Afterimages;    // copies follow the dodge's clock
	int32 EvadePhase = 0;           // 0 the creeping lean, 1 the push-off, 2 the plant
	bool bEvadeBackstep = false;

	UPROPERTY()
	TObjectPtr<UAnimMontage> DodgeStopMontage; // the plant, played as an ordinary clip so moving ends it

	UPROPERTY()
	TObjectPtr<UAnimSequenceBase> StrafeClipShown; // which jog clip the strafe has on the slot
	float StrafeClipAge = 0.f;

	float WarpAngle = 0.f;   // degrees the skeleton is turned (smoothed toward WarpTarget)
	float WarpTarget = 0.f;  // set each tick by the strafe or the guard walk; 0 otherwise
	bool bWarpWarned = false;

	float EvadeClipStart = 0.f;
	float EvadeClipEnd = 0.f;

	uint16 DodgeMoveId = 0;
	uint16 PushId = 0; // the block or guard-break push
	FVector2D Move = FVector2D::ZeroVector;
	bool bInputBlocked = false;
	TWeakObjectPtr<AActor> LastAttacker;

	FVector StartLocation = FVector::ZeroVector;
	FRotator StartRotation = FRotator::ZeroRotator;
	FVector BaseSocketOffset = FVector::ZeroVector;
	FCameraProfile CameraNow;          // the profile the camera is easing through right now
	FVector4f KickPhase = FVector4f::Zero(); // the shake's wave offsets, picked once per kick
	bool bInvincible = false;
	float FrameArmLength = 0.f;
	TWeakObjectPtr<const AActor> FrameTarget;
	float KickAmplitude = 0.f;
	float KickTime = 0.f;
	float KickDuration = 0.f;
	FString LastEvent;
	float LastEventTime = 0.f;

	mutable TWeakObjectPtr<class ABossCharacter> CachedBoss;
	mutable double NextBossSearch = 0.0;
	FVector SnapFrom = FVector::ZeroVector;
	FVector SnapTo = FVector::ZeroVector;
	float SnapFromYaw = 0.f;
	float SnapToYaw = 0.f;
	float SnapLeft = 0.f;           // the finishing blow's snap, gameplay seconds left
};
