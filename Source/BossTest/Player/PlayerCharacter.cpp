#include "Player/PlayerCharacter.h"
#include "BossTestLog.h"

#include "Audio/CinderAudio.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Boss/BossCharacter.h"
#include "Camera/CameraComponent.h"
#include "Combat/AttackComponent.h"
#include "Combat/AttackDefinition.h"
#include "Combat/CombatantComponent.h"
#include "Components/CapsuleComponent.h"
#include "Curves/CurveFloat.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "EnhancedPlayerInput.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/RootMotionSource.h"
#include "GameFramework/SpringArmComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"
#include "Misc/App.h"
#include "Player/CinderInputActions.h"
#include "Player/HealPose.h"
#include "Player/KnockdownPlan.h"
#include "Player/LockOnComponent.h"
#include "Player/OrientationWarp.h"
#include "Player/PlayerAnimInstance.h"
#include "Settings/CinderSettings.h"
#include "Player/PlayerMovementComponent.h"
#include "Settings/CinderSettings.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	constexpr float PlayerCapsuleRadius = 38.f;
	constexpr float PlayerCapsuleHalfHeight = 100.f;
	constexpr int32 DodgeCurveKeys = 24;
}

APlayerCharacter::APlayerCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UPlayerMovementComponent>(ACharacter::CharacterMovementComponentName))
{
	PrimaryActorTick.bCanEverTick = true;
	bUseControllerRotationYaw = false;
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;

	static ConstructorHelpers::FObjectFinder<USkeletalMesh> MeshAsset(TEXT("/Game/ParagonFengMao/Characters/Heroes/FengMao/Meshes/FengMao_GDC.FengMao_GDC"));
	static ConstructorHelpers::FClassFinder<UAnimInstance> AnimClass(TEXT("/Game/ParagonFengMao/Characters/Heroes/FengMao/FengMao_AnimBlueprint"));

	GetCapsuleComponent()->InitCapsuleSize(PlayerCapsuleRadius, PlayerCapsuleHalfHeight);
	if (MeshAsset.Succeeded())
	{
		GetMesh()->SetSkeletalMeshAsset(MeshAsset.Object);
	}
	if (AnimClass.Succeeded())
	{
		GetMesh()->SetAnimInstanceClass(AnimClass.Class);
	}
	GetMesh()->SetRelativeLocation(FVector(0.f, 0.f, -PlayerCapsuleHalfHeight));
	GetMesh()->SetRelativeRotation(FRotator(0.f, -90.f, 0.f)); // Paragon meshes face +Y
	GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;

	Arm = CreateDefaultSubobject<USpringArmComponent>(TEXT("Arm"));
	Arm->SetupAttachment(RootComponent);
	Arm->SetRelativeLocation(FVector(0.f, 0.f, 50.f));
	Arm->TargetArmLength = 520.f; // the normal combat distance
	Arm->SocketOffset = FVector(0.f, 55.f, 75.f);
	Arm->bUsePawnControlRotation = true;
	Arm->bEnableCameraLag = true;
	Arm->CameraLagSpeed = 12.f;

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(Arm, USpringArmComponent::SocketName);
	Camera->bUsePawnControlRotation = false;

	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	MoveComp->bOrientRotationToMovement = true;
	MoveComp->RotationRate = FRotator(0.f, 900.f, 0.f);
	MoveComp->MaxWalkSpeed = RunSpeed;
	MoveComp->BrakingDecelerationWalking = 2400.f;
	// The movement component ticks after the character (ordered in BeginPlay), so input, pushes and
	// speed changes made this tick move him this frame, and the animation reads this frame's state.
	MoveComp->bTickBeforeOwner = false;

	Attacks = CreateDefaultSubobject<UAttackComponent>(TEXT("Attacks"));
	Attacks->MontageSlot = MontageSlot;
	Combatant = CreateDefaultSubobject<UCombatantComponent>(TEXT("Combatant"));
	Combatant->MaxHealth = 300.f;
	LockOn = CreateDefaultSubobject<ULockOnComponent>(TEXT("LockOn"));
}

void APlayerCharacter::BeginPlay()
{
	Super::BeginPlay();

	StartLocation = GetActorLocation();
	StartRotation = GetActorRotation();
	BaseSocketOffset = Arm->SocketOffset;
	CameraNow = CameraProfiles.Normal;
	Arm->TargetArmLength = CameraNow.ArmLength;
	Attacks->SetWeaponSounds(WeaponSounds);
	Afterimages.Make(this, GetMesh(), AfterimageMaterial, AfterimageCount, AfterimageColor);
	GetCharacterMovement()->MaxWalkSpeed = RunSpeed;
	Attacks->MontageSlot = MontageSlot;

	// Tick order: combatant (ends hit-stop) -> attacks (advances the swing) -> this character (input,
	// rules) -> movement -> mesh. The mesh already waits for the movement component and the attacks.
	Attacks->AddTickPrerequisiteComponent(Combatant);
	AddTickPrerequisiteComponent(Attacks);
	GetCharacterMovement()->PrimaryComponentTick.AddPrerequisite(this, PrimaryActorTick);

	// Stamina costs come from the attack assets, so tuning an asset retunes the rules.
	Actions.Costs.Lights.Reset();
	for (const UAttackDefinition* Light : LightAttacks)
	{
		Actions.Costs.Lights.Add(Light ? Light->StaminaCost : 0.f);
	}
	Actions.Costs.Heavy = HeavyAttack ? HeavyAttack->StaminaCost : 0.f;
	Actions.Costs.Heavy2 = Heavy2Attack ? Heavy2Attack->StaminaCost : Actions.Costs.Heavy;
	Actions.Costs.DodgeLights.Reset();
	for (const UAttackDefinition* DodgeLight : DodgeLightAttacks)
	{
		Actions.Costs.DodgeLights.Add(DodgeLight ? DodgeLight->StaminaCost : 0.f);
	}
	Actions.Costs.DodgeHeavy = DodgeHeavyAttack ? DodgeHeavyAttack->StaminaCost : 0.f;
	Actions.Costs.SprintAttack = SprintAttack ? SprintAttack->StaminaCost : 0.f;
	Actions.Tuning = Rules;
	Actions.Reset();
	ApplyGuardTuning();
	if (HeavyAttack && HeavyAttack->BranchVariant != ChargedHeavyAttack)
	{
		UE_LOG(LogBossTest, Error, TEXT("BossTest: DA_Heavy's branch variant isn't the charged heavy set on %s; the charge won't match"), *GetName());
	}

	if (!LightRiseAttack)
	{
		UE_LOG(LogBossTest, Error, TEXT("BossTest: %s is missing the stand-up Light 1; run Docs/tools/setup_player.py"), *GetName());
	}
	if (!Heavy2Attack)
	{
		UE_LOG(LogBossTest, Error, TEXT("BossTest: %s is missing the second heavy; run Docs/tools/setup_player.py"), *GetName());
	}
	// The borrowed clips live in the git-ignored /Game/Retargeted: without them these attacks would swing nothing.
	if (!RiposteAttack)
	{
		UE_LOG(LogBossTest, Error, TEXT("BossTest: %s is missing its finishing blow; run Docs/tools/setup_player.py"), *GetName());
	}
	TArray<const UAttackDefinition*> All = { HeavyAttack, Heavy2Attack, ChargedHeavyAttack, DodgeHeavyAttack, SprintAttack, LightRiseAttack, RiposteAttack };
	for (const UAttackDefinition* Light : LightAttacks) { All.Add(Light); }
	for (const UAttackDefinition* Light : DodgeLightAttacks) { All.Add(Light); }
	for (const UAttackDefinition* Attack : All)
	{
		if (Attack && !Attack->Clip)
		{
			UE_LOG(LogBossTest, Error, TEXT("BossTest: %s has no clip; borrowed clips come from Scripts/build_borrowed_clips.py (needs Paragon Kwang and Aurora)"), *Attack->GetName());
		}
	}
	if (!ChargedHeavyAttack || !SprintAttack || !GuardRaiseClip || !GuardLoopClip || !BlockClip || !GuardBreakClip)
	{
		UE_LOG(LogBossTest, Error, TEXT("BossTest: %s is missing the charged heavy, the sprint attack or the guard clips; run Docs/tools/setup_player.py"), *GetName());
	}
	if (LightAttacks.IsEmpty() || !HeavyAttack || DodgeLightAttacks.IsEmpty() || !DodgeHeavyAttack || !DodgeClip || !BackstepClip || !HealClip || !SprintClip || !DeathClip)
	{
		UE_LOG(LogBossTest, Error, TEXT("BossTest: %s is missing attack assets or clips; set them on BP_FengMao (Docs/tools/setup_player.py)"), *GetName());
	}

	BuildDodgeProfile();

	Combatant->OnHitResolved.AddUObject(this, &APlayerCharacter::OnHitResolved);
	Attacks->OnHitLanded.AddUObject(this, &APlayerCharacter::OnHitLanded);
}

void APlayerCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	// Read input after the controller has gathered it this frame.
	AddTickPrerequisiteActor(NewController);
}

void APlayerCharacter::Tick(float DeltaSeconds)
{
	// DeltaSeconds is already scaled by this actor's time dilation, so hit-stop slows every
	// gameplay clock below (i-frames, the dodge lock, the heal, regeneration, the buffer).
	Super::Tick(DeltaSeconds);
	LastEventTime -= DeltaSeconds;

	// The knockdown's get-up follows its fall, on this actor's clock (hit-stop pauses it too). Only while still
	// knocked down: death, a reset or anything else that ended it cancels it.
	if (KnockdownGetUpIn >= 0.f)
	{
		KnockdownGetUpIn -= DeltaSeconds;
		if (Actions.GetState() != EPlayerState::Knockdown)
		{
			KnockdownGetUpIn = -1.f;
		}
		else if (KnockdownGetUpIn < 0.f && KnockdownGetUp)
		{
			PlayClip(KnockdownGetUp, KnockdownRate, 0.05f, 0.2f);
		}
	}

	FPlayerFrame Frame;
	Frame.Dt = DeltaSeconds;
	Frame.bAttackRunning = Attacks->IsAttacking();
	Frame.bChainOpen = Frame.bAttackRunning && Attacks->GetSample().bChainOpen;
	Frame.bAtChargeBranch = Attacks->IsAtBranch();
	// Uses the attack's own capped clock, so a slow frame rate can't drop a dodge pressed in time.
	// Given to the rules before this frame's presses (the attack has already ticked this frame).
	Frame.bPastActive = Frame.bAttackRunning && Attacks->GetSample().Phase >= EAttackPhase::Recovery;
	Frame.TimeToFree = Frame.bAttackRunning ? Attacks->GetTimeToFree() : 0.f;
	const ABossCharacter* Boss = FindBoss();
	Frame.bRiposteReady = RiposteAttack && Boss && Boss->CanBeFinishedBy(this);
	Actions.NoteAttack(Frame.bPastActive, Frame.TimeToFree);
	ReadInput(Frame);
	// Moving ends an attack's follow-through: the legs take over.
	if (Frame.bMoveHeld && Attacks->IsSettling())
	{
		Attacks->StopSettle(0.25f);
	}
	const bool bHadWindow = Actions.HasPerfectWindow();
	Execute(Actions.Tick(Frame));
	if (!bHadWindow && Actions.HasPerfectWindow())
	{
		// A fresh press raised the guard: the resolver measures the perfect window from this frame's world time,
		// so it doesn't matter whether his sweep runs before or after this character in a frame.
		Combatant->State.GuardPressTime = GetWorld()->GetTimeSeconds();
	}
	if (Attacks->IsAtBranch())
	{
		Attacks->ResolveBranch(false); // the rules didn't charge it: the normal heavy goes on, same frame
	}
	SyncCombatant();

	TickRiposteSnap(DeltaSeconds);
	TickMovement();
	TickFootsteps(DeltaSeconds);
	TickEvadeVisuals(DeltaSeconds);
	TickGuardVisuals();
	TickWarp(DeltaSeconds);
	TickChargeEffect();
	TickHealVisuals();
	TickCamera();

}

void APlayerCharacter::ReadInput(FPlayerFrame& Frame)
{
	const APlayerController* PC = Cast<APlayerController>(GetController());
	const UEnhancedPlayerInput* Input = PC ? Cast<UEnhancedPlayerInput>(PC->PlayerInput) : nullptr;
	if (!Input || bInputBlocked)
	{
		Move = FVector2D::ZeroVector;
		return;
	}

	// All input is read here into plain values. What's held and the sticks come from the Enhanced Input actions' values.
	// Presses come from the keys bound to each action, each key's own "just pressed": an action has one state a frame,
	// so a button tapped in two frames running would read as one long hold and lose its second press.
	const UCinderSettings* Settings = UCinderSettings::Get();
	static const FCinderBindings DefaultBindings = FCinderBindings::Defaults();
	const FCinderBindings& Bindings = Settings ? Settings->GetBindings() : DefaultBindings;
	const UCinderInputActions& IA = UCinderInputActions::Get();
	auto Held = [Input](const UInputAction* Action) { return Input->GetActionValue(Action).Get<bool>(); };
	auto Pressed = [PC, &Bindings](ECinderAction Action)
	{
		for (int32 S = 0; S < FCinderBindings::NumSlots; ++S)
		{
			const FKey& Key = Bindings.Get(Action, static_cast<EBindSlot>(S));
			if (Key.IsValid() && PC->WasInputKeyJustPressed(Key))
			{
				return true;
			}
		}
		return false;
	};
	Move = Input->GetActionValue(IA.Move).Get<FVector2D>();
	Frame.bMoveHeld = !Move.IsNearlyZero();
	Frame.bSprintHeld = Held(IA.Sprint);
	Frame.bGuardHeld = Held(IA.Guard);
	Frame.bGuardPressed = Pressed(ECinderAction::Guard);

	if (!LockOn->IsLocked())
	{
		const float MouseScale = MouseDegreesPerCount * (Settings ? Settings->GetMouseSensitivity() : 1.f);
		const float StickScale = Settings ? Settings->GetStickSensitivity() : 1.f;
		const float Invert = Settings && Settings->IsInvertY() ? -1.f : 1.f;
		const FVector2D Mouse = Input->GetActionValue(IA.Look).Get<FVector2D>();
		const FVector2D Stick = Input->GetActionValue(IA.LookStick).Get<FVector2D>();
		// The mouse moves the camera by how far it moved; the stick turns it at a rate, on real time like the rest of
		// the camera, so hit-stop doesn't slow it.
		const float RealDt = FApp::GetDeltaTime();
		AddControllerYawInput(Mouse.X * MouseScale + Stick.X * StickYawRate * StickScale * RealDt);
		AddControllerPitchInput((Mouse.Y * MouseScale + Stick.Y * StickPitchRate * StickScale * RealDt) * Invert);
	}

	if (Pressed(ECinderAction::Light)) Actions.Press(EPlayerInput::Light);
	if (Pressed(ECinderAction::Heavy)) Actions.Press(EPlayerInput::Heavy);
	if (Pressed(ECinderAction::Dodge)) Actions.Press(EPlayerInput::Dodge);
	if (Pressed(ECinderAction::Heal)) Actions.Press(EPlayerInput::Heal);

	if (Pressed(ECinderAction::LockOn))
	{
		if (LockOn->IsLocked())
		{
			LockOn->Unlock();
		}
		else if (PC->PlayerCameraManager && !LockOn->TryLock(PC->PlayerCameraManager->GetCameraLocation(), PC->PlayerCameraManager->GetCameraRotation().Vector()))
		{
			SetEvent(TEXT("nothing to lock on to"), 1.f);
		}
	}
}

void APlayerCharacter::Execute(const FPlayerCommands& Commands)
{
	for (const EPlayerCommand Command : Commands)
	{
		switch (Command)
		{
		case EPlayerCommand::StartLight:
			StartAttack(LightAttacks.IsValidIndex(Actions.GetLightIndex()) ? LightAttacks[Actions.GetLightIndex()].Get() : nullptr);
			break;
		case EPlayerCommand::StartHeavy:
			StartAttack(HeavyAttack);
			break;
		case EPlayerCommand::ChainHeavy:
			// Out of another attack's follow-through: a longer, eased blend turns it into the heavy's windup.
			StartAttack(HeavyAttack, ChainedHeavyBlend, true);
			break;
		case EPlayerCommand::ChainHeavyTwo:
			// Its own blend (in its data): out of the slam's crouch the pose travels far.
			StartAttack(Heavy2Attack ? Heavy2Attack.Get() : HeavyAttack.Get(), ChainedHeavyBlend, true);
			break;
		case EPlayerCommand::StartRiposte:
			StartRiposte();
			break;
		case EPlayerCommand::StartLightRise:
			StartAttack(LightRiseAttack ? LightRiseAttack.Get() : (LightAttacks.IsValidIndex(0) ? LightAttacks[0].Get() : nullptr), LightRiseBlend, true);
			break;
		case EPlayerCommand::RefuseInput:
			StaminaFlashUntil = GetWorld()->GetTimeSeconds() + 0.25;
			break;
		case EPlayerCommand::StartDodgeLight:
			StartAttack(DodgeLightAttacks.IsValidIndex(Actions.GetLightIndex()) ? DodgeLightAttacks[Actions.GetLightIndex()].Get() : nullptr);
			break;
		case EPlayerCommand::StartDodgeHeavy:
			StartAttack(DodgeHeavyAttack);
			break;
		case EPlayerCommand::StartDodge:
			StartDodge(false);
			break;
		case EPlayerCommand::StartBackstep:
			StartDodge(true);
			break;
		case EPlayerCommand::EndDodge:
			EndDodgePush();
			break;
		case EPlayerCommand::ReleaseDodge:
			ReleaseDodgePush();
			break;
		case EPlayerCommand::StopAttack:
			Attacks->StopAttack(0.05f);
			break;
		case EPlayerCommand::StartHeal:
			FaceForAction();
			// The heal clip follows the heal's own clock (TickHealVisuals), like the evade: paused, and posed every tick.
			HealMontage = PlayClip(HealClip, 1.f, 0.15f, 0.25f);
			if (HealMontage)
			{
				GetMesh()->GetAnimInstance()->Montage_Pause(HealMontage);
				GetMesh()->GetAnimInstance()->Montage_SetPosition(HealMontage, 0.f);
			}
			StopHealEffect();
			if (HealEffect)
			{
				HealFX = UGameplayStatics::SpawnEmitterAttached(HealEffect, GetMesh(), HealEffectSocket, FVector::ZeroVector, FRotator::ZeroRotator, EAttachLocation::SnapToTarget, true);
			}
			break;
		case EPlayerCommand::CancelHeal:
			StopClip(0.15f);
			HealMontage = nullptr;
			StopHealEffect();
			SetEvent(TEXT("heal interrupted"), 1.f);
			break;
		case EPlayerCommand::FinishHeal:
			Combatant->State.Health.Heal(Actions.Tuning.HealAmount); // the clip plays on through the tail
			StopHealEffect();
			SetEvent(FString::Printf(TEXT("healed +%.0f"), Actions.Tuning.HealAmount), 1.2f);
			break;
		case EPlayerCommand::EndHeal:
			StopClip(0.25f);
			HealMontage = nullptr;
			break;
		case EPlayerCommand::StartSprint:
			SetSprinting(true);
			break;
		case EPlayerCommand::StopSprint:
			SetSprinting(false);
			break;
		case EPlayerCommand::PlayHitReact:
			PlayReaction(false);
			break;
		case EPlayerCommand::PlayKnockdown:
			PlayReaction(true);
			break;
		case EPlayerCommand::BeginCharge:
			// The heavy turns into the charged heavy: a crossfade to its own clip, whose timeline starts here.
			if (Attacks->ResolveBranch(true))
			{
				if (ChargeEffect)
				{
					ChargeFX = UGameplayStatics::SpawnEmitterAttached(ChargeEffect, GetMesh(), TEXT("FX_Trail_L_02"), FVector::ZeroVector, FRotator::ZeroRotator, EAttachLocation::SnapToTarget, true);
				}
				SetEvent(TEXT("charging"), 0.8f);
			}
			break;
		case EPlayerCommand::StartSprintAttack:
			StartAttack(SprintAttack);
			break;
		case EPlayerCommand::StartGuard:
			GuardClipShown = nullptr; // TickGuardVisuals raises it
			break;
		case EPlayerCommand::StopGuard:
			GuardClipShown = nullptr;
			if (Actions.GetState() == EPlayerState::Free)
			{
				PlayClip(GuardLowerClip, 1.f, 0.1f, 0.2f, 1, 0.15f); // any action that follows cuts it
			}
			break;
		case EPlayerCommand::PlayBlock:
		case EPlayerCommand::PlayHeavyBlock:
		{
			const bool bHeavy = Command == EPlayerCommand::PlayHeavyBlock;
			PlayClip(BlockClip, 1.f, 0.03f, 0.1f, 1, bHeavy ? 0.02f : 0.06f);
			PushBack(bHeavy ? 80.f : 35.f, bHeavy ? 0.25f : 0.15f);
			if (BlockEffect)
			{
				UGameplayStatics::SpawnEmitterAtLocation(GetWorld(), BlockEffect, GetMesh()->GetSocketLocation(TEXT("FX_Trail_L_02")), GetActorRotation());
			}
			CameraKick(bHeavy ? 10.f : 6.f, 0.15f);
			break;
		}
		case EPlayerCommand::EndGuardBreak:
			StopClip(0.25f); // its pose was held; let him stand back up
			break;
		case EPlayerCommand::PlayDeflect:
		case EPlayerCommand::PlayHeavyDeflect:
		{
			// The block's impact, a bit slower, over the short deflect-stun; a small push, a big spark, and no camera kick:
			// a steady camera says you won the exchange.
			const bool bHeavy = Command == EPlayerCommand::PlayHeavyDeflect;
			PlayClip(BlockClip, 0.8f, 0.03f, 0.1f, 1, 0.06f);
			PushBack(bHeavy ? Actions.Tuning.HeavyDeflectPush : Actions.Tuning.DeflectPush, 0.1f);
			if (PerfectGuardEffect)
			{
				// Spawned in the world, not attached: an attached effect ticks on his dilated clock and would sit
				// on its first frame through the whole freeze.
				UGameplayStatics::SpawnEmitterAtLocation(GetWorld(), PerfectGuardEffect, GetMesh()->GetSocketLocation(TEXT("FX_Trail_L_02")),
					GetActorRotation(), FVector(PerfectGuardEffectScale));
			}
			break;
		}
		case EPlayerCommand::PlayGuardBreak:
			PlayClip(GuardBreakClip, 1.f, 0.05f, 0.25f); // TickGuardVisuals holds its pose
			PushBack(50.f, 0.25f);
			CameraKick(16.f, 0.3f);
			SetEvent(TEXT("GUARD BROKEN"), 1.5f);
			break;
		case EPlayerCommand::PlayDeath:
			LockOn->Unlock();
			if (PlayClip(DeathClip, 1.f, 0.1f, 0.f))
			{
				// Hold the last pose instead of blending back to idle when the clip ends.
				if (FAnimMontageInstance* Instance = GetMesh()->GetAnimInstance()->GetActiveInstanceForMontage(ClipMontage))
				{
					Instance->bEnableAutoBlendOut = false;
				}
				// The clip ends mid-fall: a ragdoll finishes it.
				Combatant->RagdollAfter(ClipMontage ? ClipMontage->GetPlayLength() : DeathClip->GetPlayLength());
			}
			SetEvent(TEXT("YOU DIED"), 1000.f);
			break;
		}
	}
}

void APlayerCharacter::FaceForAction()
{
	const FVector Dir = InputDirection();
	if (const AActor* Target = LockOn->GetTarget())
	{
		const FVector To = (Target->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
		if (!To.IsNearlyZero())
		{
			SetActorRotation(FRotator(0.f, To.Rotation().Yaw, 0.f));
		}
	}
	else if (!Dir.IsNearlyZero())
	{
		SetActorRotation(FRotator(0.f, Dir.Rotation().Yaw, 0.f));
	}
}

bool APlayerCharacter::IsStaminaFlashing() const
{
	return GetWorld() && GetWorld()->GetTimeSeconds() < StaminaFlashUntil;
}

void APlayerCharacter::StartAttack(UAttackDefinition* Definition, float MinBlendIn, bool bForceEase)
{
	const float BlendIn = Definition ? FMath::Max(Definition->BlendIn, MinBlendIn) : MinBlendIn;
	const bool bEasedBlend = bForceEase || (Definition && Definition->bEaseBlendIn);
	// Snap to the target or the stick at the start; no steering during the attack.
	// Without lock-on, a target roughly in front still pulls the swing toward him (a soft lock), so the lunge goes at
	// him rather than past his side.
	FaceForAction();
	AActor* Target = LungeTarget();
	if (Target)
	{
		const FVector To = (Target->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
		if (!To.IsNearlyZero())
		{
			SetActorRotation(FRotator(0.f, To.Rotation().Yaw, 0.f));
		}
	}
	if (Definition && Definition->LungeCap <= 0.f)
	{
		GetCharacterMovement()->StopMovementImmediately(); // no carried speed (a run, a dodge's tail) into a planted attack
	}
	Attacks->StartAttack(Definition, Target, BlendIn, bEasedBlend);
}

ABossCharacter* APlayerCharacter::FindBoss() const
{
	// Searched once, then again at most once a second while there's none (a level without him).
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	if (!CachedBoss.IsValid() && Now >= NextBossSearch)
	{
		CachedBoss = Cast<ABossCharacter>(UGameplayStatics::GetActorOfClass(this, ABossCharacter::StaticClass()));
		NextBossSearch = Now + 1.0;
	}
	return CachedBoss.Get();
}

void APlayerCharacter::StartRiposte()
{
	ABossCharacter* Boss = FindBoss();
	if (!RiposteAttack || !Boss || !Boss->BeginFinisher(this))
	{
		// Checked this same tick, so this shouldn't happen; with no attack running the rules free him next tick.
		UE_LOG(LogBossTest, Warning, TEXT("BossTest: the finishing blow had no window to start in"));
		return;
	}
	// The first finishing blow teaches it: its on-screen prompt stops showing from now on.
	if (UCinderSettings* Settings = UCinderSettings::Get(); Settings && !Settings->HasLandedFinisher())
	{
		Settings->SetLandedFinisher(true);
		Settings->SaveSettings();
	}
	// The snap: over RiposteSnapTime to his fixed spot in front of the boss. The spot is swept from the boss's side
	// outward, so a wall or pillar in the way stops it short, toward him, never inside anything.
	const FTransform Spot = Boss->FinisherSpot(this);
	const UCapsuleComponent* Capsule = GetCapsuleComponent();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const FVector Out = Boss->GetActorForwardVector().GetSafeNormal2D();
	FVector Near = Boss->GetActorLocation() + Out * (Boss->GetCapsuleComponent()->GetScaledCapsuleRadius() + Radius + 2.f);
	Near.Z = Spot.GetLocation().Z;
	FVector To = Spot.GetLocation();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(RiposteSpot), false, this);
	Params.AddIgnoredActor(Boss);
	FHitResult Hit;
	if (GetWorld()->SweepSingleByChannel(Hit, Near, To, FQuat::Identity, Capsule->GetCollisionObjectType(),
		FCollisionShape::MakeCapsule(Radius, Capsule->GetScaledCapsuleHalfHeight()), Params))
	{
		To = Hit.bStartPenetrating ? GetActorLocation() : Hit.Location;
	}
	SnapFrom = GetActorLocation();
	SnapTo = To;
	SnapFromYaw = GetActorRotation().Yaw;
	SnapToYaw = Spot.Rotator().Yaw;
	SnapLeft = RiposteSnapTime;
	GetCharacterMovement()->StopMovementImmediately();
	Attacks->StartAttack(RiposteAttack, Boss, RiposteAttack->BlendIn, RiposteAttack->bEaseBlendIn);
	SetEvent(TEXT("FINISHER"), 1.5f);
}

void APlayerCharacter::TickRiposteSnap(float DeltaSeconds)
{
	if (SnapLeft <= 0.f)
	{
		return;
	}
	SnapLeft = FMath::Max(0.f, SnapLeft - DeltaSeconds);
	const float A = FMath::SmoothStep(0.f, 1.f, 1.f - SnapLeft / FMath::Max(RiposteSnapTime, 0.01f));
	SetActorLocation(FMath::Lerp(SnapFrom, SnapTo, A), true);
	SetActorRotation(FRotator(0.f, SnapFromYaw + FMath::FindDeltaAngleDegrees(SnapFromYaw, SnapToYaw) * A, 0.f));
}

AActor* APlayerCharacter::LungeTarget() const
{
	if (AActor* Locked = LockOn->GetTarget())
	{
		return Locked;
	}
	// Without lock-on, only lunge at someone roughly in front.
	const float MinDot = FMath::Cos(FMath::DegreesToRadians(LungeTargetAngle));
	AActor* Best = nullptr;
	float BestDistance = TNumericLimits<float>::Max();
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		AActor* Candidate = *It;
		const UCombatantComponent* Other = Candidate != this ? Candidate->FindComponentByClass<UCombatantComponent>() : nullptr;
		if (!Other || Other->IsDead())
		{
			continue;
		}
		const FVector To = Candidate->GetActorLocation() - GetActorLocation();
		const float Distance = To.Size2D();
		if (FVector::DotProduct(GetActorForwardVector(), To.GetSafeNormal2D()) >= MinDot && Distance < BestDistance)
		{
			Best = Candidate;
			BestDistance = Distance;
		}
	}
	return Best;
}

void APlayerCharacter::StartDodge(bool bBackstep)
{
	EndDodgePush();
	if (PushId != 0)
	{
		GetCharacterMovement()->RemoveRootMotionSourceByID(PushId); // a block's push never steers a dodge
		PushId = 0;
	}
	EndEvadeVisuals(0.f);
	FVector Dir;
	const FDodgeProfile& Profile = bBackstep ? BackstepProfile : DodgeProfile;
	UAnimSequenceBase* Clip = nullptr;
	if (bBackstep)
	{
		// Step back from where you face (from the target when locked on).
		FaceForAction();
		Dir = -GetActorForwardVector();
		Clip = BackstepClip;
		EvadeClipStart = BackstepClipStart;
		EvadeClipEnd = BackstepClipEnd;
		bEvadeBackstep = true;
	}
	else
	{
		// The pose only goes forward, so turn to face the dodge.
		Dir = InputDirection();
		SetActorRotation(FRotator(0.f, Dir.Rotation().Yaw, 0.f));
		Clip = DodgeClip;
		EvadeClipStart = DodgeLeanFrom;
		EvadeClipEnd = DodgeLeanTo;
		bEvadeBackstep = false;
	}
	EvadePhase = 0;

	// The pose follows the dodge's clock, like attacks do: paused, and set every tick.
	UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	if (Anim && Clip)
	{
		EvadeMontage = Anim->PlaySlotAnimationAsDynamicMontage(Clip, MontageSlot, DodgeBlendIn, 0.15f, 1.f);
		if (EvadeMontage)
		{
			Anim->Montage_Pause(EvadeMontage);
			Anim->Montage_SetPosition(EvadeMontage, EvadeClipStart);
		}
	}
	ClipMontage = nullptr; // the evade replaced whatever clip was on the slot

	Afterimages.Restart(); // copies follow the dodge's clock, from its next tick (this tick's pose is still the old one)
	const FVector Feet = GetActorLocation() - FVector(0.f, 0.f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	if (CinderAudio::PlayVariant(this, MoveSounds.Dodge, LastDodgeSound, &Feet, MoveSounds.DodgeVolume, 1.f, MoveSounds.PitchJitter))
	{
		++DodgeSoundsPlayed;
	}

	TSharedPtr<FRootMotionSource_MoveToDynamicForce> Push = MakeShared<FRootMotionSource_MoveToDynamicForce>();
	Push->InstanceName = TEXT("Dodge");
	Push->AccumulateMode = ERootMotionAccumulateMode::Override;
	Push->Priority = 5;
	Push->StartLocation = GetActorLocation();
	Push->InitialTargetLocation = GetActorLocation() + Dir.GetSafeNormal2D() * Profile.GetDistance();
	Push->TargetLocation = Push->InitialTargetLocation;
	Push->Duration = Profile.GetDuration();
	Push->TimeMappingCurve = DodgeDistanceCurve;
	Push->bRestrictSpeedToExpected = true; // blocked by his body, it doesn't rush to catch up afterwards
	Push->Settings.SetFlag(ERootMotionSourceSettingsFlags::IgnoreZAccumulate); // gravity still applies
	Push->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::SetVelocity;
	Push->FinishVelocityParams.SetVelocity = FVector::ZeroVector;
	DodgeMoveId = GetCharacterMovement()->ApplyRootMotionSource(Push);
}

void APlayerCharacter::TickEvadeVisuals(float DeltaSeconds)
{
	UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	Afterimages.Tick(DeltaSeconds, Actions.GetStateTime(), Actions.GetState() == EPlayerState::Dodging, AfterimageInterval, AfterimageLife, AfterimageOpacity);
	TickDodgeStop();
	if (Actions.GetState() == EPlayerState::Dodging)
	{
		if (!Anim || !EvadeMontage || !Anim->Montage_IsActive(EvadeMontage))
		{
			return;
		}
		const float T = Actions.GetStateTime();
		if (bEvadeBackstep)
		{
			const float Alpha = FMath::Clamp(T / FMath::Max(Actions.Tuning.DodgeDuration, KINDA_SMALL_NUMBER), 0.f, 1.f);
			Anim->Montage_SetPosition(EvadeMontage, FMath::Lerp(EvadeClipStart, EvadeClipEnd, Alpha));
			return;
		}
		const float SteerAt = FMath::Max(Actions.Tuning.DodgeSteerAt, KINDA_SMALL_NUMBER);
		if (EvadePhase == 0 && T < SteerAt)
		{
			// Faster than a run: the deepest lean, creeping, so the pose never shows strides at walking speed.
			Anim->Montage_SetPosition(EvadeMontage, FMath::Lerp(DodgeLeanFrom, DodgeLeanTo, T / SteerAt));
		}
		else if (EvadePhase == 0 && Actions.CanSteer())
		{
			EvadePhase = 1; // the stick took over: the push-off at normal speed, then a blend into the run
			Anim->Montage_SetPosition(EvadeMontage, DodgeLeanTo);
			Anim->Montage_SetPlayRate(EvadeMontage, 1.f);
			Anim->Montage_Resume(EvadeMontage);
		}
		else if (EvadePhase == 0 && DodgeStopClip)
		{
			EvadePhase = 2; // no stick: plant, absorb and settle into his idle (it may run a little past free)
			DodgeStopMontage = PlayClip(DodgeStopClip, 1.f, 0.10f, 0.15f, 1, DodgeStopFrom);
			EvadeMontage = nullptr;
			return;
		}
		if (EvadePhase == 1 && Anim->Montage_GetPosition(EvadeMontage) >= DodgePushOffTo)
		{
			EndEvadeVisuals(0.20f);
		}
		return;
	}
	// The evade ended (finished, or an attack, reaction or death took over). The plant, if playing, settles on its own.
	EndEvadeVisuals(0.15f);
}

bool APlayerCharacter::IsLockedOn() const
{
	return LockOn && LockOn->IsLocked();
}

int32 APlayerCharacter::GetVisibleAfterimages() const
{
	return Afterimages.NumVisible();
}

void APlayerCharacter::EndEvadeVisuals(float BlendOut)
{
	UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	if (Anim && EvadeMontage && Anim->Montage_IsActive(EvadeMontage))
	{
		Anim->Montage_Stop(BlendOut, EvadeMontage);
	}
	EvadeMontage = nullptr;
}

void APlayerCharacter::ReleaseDodgePush()
{
	// The stick took over at the re-dodge point: the push goes, but its speed carries into the run (switch its finish
	// velocity to keep the last speed first, since by default it ends at zero).
	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	const FVector Keep = MoveComp->Velocity;
	if (DodgeMoveId != 0)
	{
		if (TSharedPtr<FRootMotionSource> Source = MoveComp->GetRootMotionSourceByID(DodgeMoveId))
		{
			Source->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::MaintainLastRootMotionVelocity;
		}
	}
	EndDodgePush();
	MoveComp->Velocity = FVector(Keep.X, Keep.Y, MoveComp->Velocity.Z);
}

void APlayerCharacter::TickDodgeStop()
{
	UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	if (!DodgeStopMontage || !Anim || !Anim->Montage_IsActive(DodgeStopMontage) || DodgeStopMontage != ClipMontage)
	{
		DodgeStopMontage = nullptr; // replaced (an action, moving off) or finished
		return;
	}
	const float Pos = Anim->Montage_GetPosition(DodgeStopMontage);
	if (Pos >= DodgeStopTo)
	{
		StopClip(0.15f);
		DodgeStopMontage = nullptr;
	}
	else if (Pos >= DodgeStopSlowUntil)
	{
		Anim->Montage_SetPlayRate(DodgeStopMontage, 1.5f); // the rise back to idle, quicker than the absorb
	}
}

void APlayerCharacter::EndDodgePush()
{
	if (DodgeMoveId != 0)
	{
		GetCharacterMovement()->RemoveRootMotionSourceByID(DodgeMoveId);
		DodgeMoveId = 0;
	}
}

void APlayerCharacter::SetSprinting(bool bOn)
{
	// Sprint is ordinary input movement at a higher top speed. While it runs, the animation blueprint
	// doesn't see his acceleration, so it plays the slot (the sprint loop) over his whole body.
	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	MoveComp->MaxWalkSpeed = bOn ? SprintSpeed : RunSpeed;
	if (UPlayerMovementComponent* PlayerMove = Cast<UPlayerMovementComponent>(MoveComp))
	{
		PlayerMove->bHideAccelerationFromAnimation = bOn;
	}
	if (bOn)
	{
		PlayClip(SprintClip, FMath::Clamp(SprintSpeed / FMath::Max(SprintClipSpeed, 1.f), 0.8f, 1.25f), 0.2f, 0.2f, 1000); // feet at his pace
	}
	else
	{
		StopClip(0.2f);
	}
}

void APlayerCharacter::TickMovement()
{
	WarpTarget = 0.f; // the strafe or the guard walk sets it again below, if he's doing one
	SetLegsRate(1.f); // the run and the heal walk set it again below
	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	const bool bSteer = Actions.CanSteer();
	const FVector Dir = InputDirection();
	const bool bMoving = bSteer && !Dir.IsNearlyZero();
	const bool bGuarding = Actions.GetState() == EPlayerState::Guard;

	// Sprint and guard walking both play their own clips on the slot, so the animation blueprint mustn't
	// see his acceleration (it would play the slot on the upper body only, over a forward jog).
	// Locked on and moving freely (not sprinting): a strafe.
	const bool bStrafe = bMoving && LockOn->IsLocked() && !Actions.IsSprinting() && Actions.GetState() == EPlayerState::Free && HasStrafeClips();
	if (UPlayerMovementComponent* PlayerMove = Cast<UPlayerMovementComponent>(MoveComp))
	{
		PlayerMove->bHideAccelerationFromAnimation = Actions.IsSprinting() || bGuarding || bStrafe;
	}
	MoveComp->MaxWalkSpeed = Actions.IsSprinting() ? SprintSpeed : bGuarding ? GuardWalkSpeed : RunSpeed;
	if (bGuarding)
	{
		// Walking with the guard up: he keeps facing where the camera looks (the target, when locked on).
		MoveComp->bOrientRotationToMovement = false;
		MoveComp->bUseControllerDesiredRotation = true;
		if (!Dir.IsNearlyZero())
		{
			AddMovementInput(Dir, 1.f);
		}
		return;
	}

	if (bStrafe)
	{
		// He keeps facing the target (the camera looks at it) and steps the way you steer; sideways and back are slower.
		MoveComp->bOrientRotationToMovement = false;
		MoveComp->bUseControllerDesiredRotation = true;
		const FVector Local = GetActorRotation().UnrotateVector(Dir);
		MoveComp->MaxWalkSpeed = FMath::Lerp(StrafeSideSpeed, RunSpeed, FMath::Clamp(Local.X, 0.f, 1.f));
		AddMovementInput(Dir, 1.f);
		TickStrafeVisuals();
		return;
	}
	if (StrafeClipShown)
	{
		StopStrafe(); // let go of the stick, unlocked, sprinting or an action: the strafe clip blends out
	}

	if (Actions.GetState() == EPlayerState::Healing)
	{
		// Walking while healing: slow, facing where he walks (his animation blueprint plays the walk, and the heal clip
		// over its upper body because it sees him accelerate). Standing still, he faces the target when locked on.
		MoveComp->MaxWalkSpeed = HealWalkSpeed;
		MoveComp->bOrientRotationToMovement = bMoving;
		MoveComp->bUseControllerDesiredRotation = !bMoving && LockOn->IsLocked();
		if (bMoving)
		{
			AddMovementInput(Dir, 1.f);
			SetLegsRate(LegClips().Rate(GetVelocity().Size2D())); // the walk slowed to his pace
		}
		return;
	}

	if (Actions.GetState() == EPlayerState::Dodging)
	{
		// Steering in the dodge's tail: he keeps facing the dodge's way until it ends, so he doesn't whip round mid-clip.
		MoveComp->bOrientRotationToMovement = false;
		MoveComp->bUseControllerDesiredRotation = false;
		if (bMoving)
		{
			AddMovementInput(Dir, 1.f);
		}
		return;
	}

	// Running, he faces where he runs, locked on or not (his animation blueprint only has a forward
	// jog). Standing still while locked on, he turns to face the target (the camera looks at it).
	MoveComp->bOrientRotationToMovement = bSteer && bMoving;
	MoveComp->bUseControllerDesiredRotation = bSteer && !bMoving && LockOn->IsLocked();
	if (!bMoving)
	{
		return;
	}
	// Moving off blends out what's left of a reaction or dodge clip, which would otherwise play
	// over the jog's upper body.
	if (!Actions.IsSprinting() && ClipMontage)
	{
		StopClip(0.15f);
	}
	if (!Actions.IsSprinting())
	{
		SetLegsRate(LegClips().Rate(GetVelocity().Size2D())); // the jog sped up or slowed to his speed
	}
	AddMovementInput(Dir, 1.f);
}

void APlayerCharacter::TickFootsteps(float DeltaSeconds)
{
	// A foot plants when its bone comes back down near the floor after it was lifted (Audio/Footsteps.h).
	const float Floor = GetActorLocation().Z - GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector Left = GetMesh()->GetSocketLocation(MoveSounds.LeftFoot);
	const FVector Right = GetMesh()->GetSocketLocation(MoveSounds.RightFoot);
	const float LeftHeight = Left.Z - Floor;
	const float RightHeight = Right.Z - Floor;
	const bool bGrounded = GetCharacterMovement()->IsMovingOnGround();
	if (bGrounded)
	{
		LowestFoot = FMath::Min3(LowestFoot, LeftHeight, RightHeight);
		HighestFoot = FMath::Max3(HighestFoot, LeftHeight, RightHeight);
	}
	Footsteps.UpHeight = MoveSounds.StepUpHeight;
	Footsteps.DownHeight = MoveSounds.StepDownHeight;
	const int32 Planted = Footsteps.Update(LeftHeight, RightHeight, GetVelocity().Size2D(), bGrounded, DeltaSeconds);
	for (int32 Foot = 0; Foot < 2; ++Foot)
	{
		if (Planted & (1 << Foot))
		{
			++StepsTaken;
			const FVector At = Foot == 0 ? Left : Right;
			CinderAudio::PlayVariant(this, MoveSounds.Footstep, LastStepSound, &At, MoveSounds.FootstepVolume, 1.f, MoveSounds.PitchJitter);
		}
	}
}

FLegClips APlayerCharacter::LegClips() const
{
	FLegClips Legs;
	Legs.WalkClipSpeed = WalkClipSpeed;
	Legs.JogClipSpeed = JogClipSpeed;
	return Legs;
}

void APlayerCharacter::SetLegsRate(float Rate)
{
	// Scales his whole animation update, so it's only ever away from 1 while his animation blueprint is playing the
	// walk or the jog by itself. Posed clips (attacks, the dodge, the heal's upper body) set their position directly
	// and aren't affected.
	GetMesh()->GlobalAnimRateScale = Rate;
}

void APlayerCharacter::TickStrafeVisuals()
{
	UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	const FVector Local = GetActorRotation().UnrotateVector(GetVelocity().GetSafeNormal2D() * GetVelocity().Size2D());
	const float Speed = Local.Size2D();
	const float Angle = FMath::RadiansToDegrees(FMath::Atan2(Local.Y, Local.X)); // 0 ahead, +90 right
	UAnimSequenceBase* Wanted = StrafeClipShown ? StrafeClipShown.Get() : StrafeForward.Get();
	if (Speed > 40.f)
	{
		// The jog clip by direction compared to his facing, with some slack at the diagonals (like the guard walk).
		Wanted = PickDirectionalClip(Angle, StrafeClipShown, StrafeForward, StrafeRight, StrafeBack, StrafeLeft);
	}
	const float Rate = FMath::Max(0.75f, Speed / FMath::Max(JogClipSpeed, 1.f));
	StrafeClipAge += FApp::GetDeltaTime();
	const bool bPlaying = Anim && ClipMontage && Anim->Montage_IsActive(ClipMontage) && StrafeClipShown;
	if (!bPlaying || (Wanted != StrafeClipShown && StrafeClipAge >= 0.2f))
	{
		// A new direction starts at the old clip's phase, so the feet stay in step.
		float StartAt = 0.f;
		if (bPlaying && StrafeClipShown->GetPlayLength() > 0.f)
		{
			const float Phase = FMath::Fmod(Anim->Montage_GetPosition(ClipMontage), StrafeClipShown->GetPlayLength()) / StrafeClipShown->GetPlayLength();
			StartAt = Phase * Wanted->GetPlayLength();
		}
		PlayClip(Wanted, Rate, 0.15f, 0.2f, 1000, StartAt);
		StrafeClipShown = Wanted;
		StrafeClipAge = 0.f;
	}
	else if (bPlaying)
	{
		Anim->Montage_SetPlayRate(ClipMontage, Rate);
	}
	if (Speed > 40.f)
	{
		WarpTarget = WarpFor(Angle, StrafeClipShown, StrafeForward, StrafeRight, StrafeBack, StrafeLeft);
	}
}

namespace
{
	TOptional<OrientationWarp::EDir> DirOfClip(const UAnimSequenceBase* Clip, const UAnimSequenceBase* Forward, const UAnimSequenceBase* Right,
		const UAnimSequenceBase* Back, const UAnimSequenceBase* Left)
	{
		using OrientationWarp::EDir;
		if (!Clip)
		{
			return {};
		}
		return Clip == Forward ? EDir::Forward : Clip == Right ? EDir::Right : Clip == Back ? EDir::Back : Clip == Left ? EDir::Left : TOptional<EDir>();
	}
}

UAnimSequenceBase* APlayerCharacter::PickDirectionalClip(float AngleDeg, const UAnimSequenceBase* Current, UAnimSequenceBase* Forward,
	UAnimSequenceBase* Right, UAnimSequenceBase* Back, UAnimSequenceBase* Left)
{
	switch (OrientationWarp::Pick(AngleDeg, DirOfClip(Current, Forward, Right, Back, Left)).Dir)
	{
	case OrientationWarp::EDir::Right: return Right;
	case OrientationWarp::EDir::Back: return Back;
	case OrientationWarp::EDir::Left: return Left;
	default: return Forward;
	}
}

float APlayerCharacter::WarpFor(float AngleDeg, const UAnimSequenceBase* Shown, const UAnimSequenceBase* Forward, const UAnimSequenceBase* Right,
	const UAnimSequenceBase* Back, const UAnimSequenceBase* Left) const
{
	// From the clip actually on the slot (a switch waits out a short dwell), capped at the hysteresis band's edge.
	const TOptional<OrientationWarp::EDir> Dir = DirOfClip(Shown, Forward, Right, Back, Left);
	return Dir ? FMath::Clamp(FMath::FindDeltaAngleDegrees(OrientationWarp::Centre(*Dir), AngleDeg), -60.f, 60.f) : 0.f;
}

void APlayerCharacter::TickWarp(float DeltaSeconds)
{
	WarpAngle = FMath::FInterpTo(WarpAngle, WarpTarget, DeltaSeconds, WarpInterpSpeed);
	if (WarpTarget == 0.f && FMath::Abs(WarpAngle) < 0.05f)
	{
		WarpAngle = 0.f;
	}
	if (UPlayerAnimInstance* Anim = Cast<UPlayerAnimInstance>(GetMesh()->GetAnimInstance()))
	{
		Anim->WarpAngle = WarpAngle;
		Anim->ChestCounter = WarpChestCounter;
	}
	else if (!bWarpWarned && WarpAngle != 0.f)
	{
		bWarpWarned = true;
		UE_LOG(LogBossTest, Warning, TEXT("Feng Mao's animation blueprint isn't a UPlayerAnimInstance: run Docs/tools/setup_player.py, or the diagonals won't warp"));
	}
}

void APlayerCharacter::StopStrafe()
{
	UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	if (Anim && ClipMontage && Anim->Montage_IsActive(ClipMontage) && StrafeClipShown)
	{
		StopClip(0.2f); // any other clip would have cleared StrafeClipShown, so this one is the strafe's
	}
	StrafeClipShown = nullptr;
}

void APlayerCharacter::TickGuardVisuals()
{
	const EPlayerState State = Actions.GetState();
	UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	if (State == EPlayerState::GuardBroken)
	{
		// Hold the stagger's leaning-back pose: the clip goes on to put him on the floor, which would read as a knockdown.
		if (Anim && ClipMontage && Anim->Montage_IsPlaying(ClipMontage) && Anim->Montage_GetPosition(ClipMontage) >= 0.30f)
		{
			Anim->Montage_Pause(ClipMontage);
		}
		return;
	}
	if (State != EPlayerState::Guard)
	{
		return; // block-stun plays its own twitch; free and the rest play theirs
	}

	UAnimSequenceBase* Wanted = GuardLoopClip;
	float Rate = 1.f;
	TOptional<float> WalkAngle; // set while walking with the guard up
	if (Actions.GetStateTime() < Actions.Tuning.GuardRaiseTime)
	{
		Wanted = GuardRaiseClip; // lifting the sword: only its start plays before the loop takes over
	}
	else
	{
		const FVector Local = GetActorRotation().UnrotateVector(GetVelocity().GetSafeNormal2D() * GetVelocity().Size2D());
		const float Speed = Local.Size2D();
		if (Speed > 40.f)
		{
			// The walk clip by direction compared to his facing, with some slack at the diagonals.
			WalkAngle = FMath::RadiansToDegrees(FMath::Atan2(Local.Y, Local.X)); // 0 ahead, +90 right
			Wanted = PickDirectionalClip(WalkAngle.GetValue(), GuardClipShown, GuardWalkForward, GuardWalkRight, GuardWalkBack, GuardWalkLeft);
			Rate = FMath::Max(0.75f, Speed / FMath::Max(GuardWalkAuthoredSpeed, 1.f)); // slower plays the legs too slowly
		}
	}
	GuardClipAge += FApp::GetDeltaTime();
	const bool bWalkToWalk = GuardClipShown && GuardClipShown != GuardRaiseClip && GuardClipShown != GuardLoopClip
		&& Wanted != GuardRaiseClip && Wanted != GuardLoopClip;
	if (Wanted && Wanted != GuardClipShown && (!bWalkToWalk || GuardClipAge >= 0.2f))
	{
		// Walk to walk: start the new clip at the old one's phase, so the feet stay in step.
		float StartAt = 0.f;
		if (bWalkToWalk && Anim && ClipMontage && GuardClipShown->GetPlayLength() > 0.f)
		{
			const float Phase = FMath::Fmod(Anim->Montage_GetPosition(ClipMontage), GuardClipShown->GetPlayLength()) / GuardClipShown->GetPlayLength();
			StartAt = Phase * Wanted->GetPlayLength();
		}
		const bool bRaise = Wanted == GuardRaiseClip;
		PlayClip(Wanted, Rate, bRaise ? 0.08f : 0.15f, 0.15f, bRaise ? 1 : 1000, StartAt);
		GuardClipShown = Wanted;
		GuardClipAge = 0.f;
	}
	else if (Anim && ClipMontage && Wanted != GuardRaiseClip && Wanted != GuardLoopClip)
	{
		Anim->Montage_SetPlayRate(ClipMontage, Rate);
	}
	if (WalkAngle)
	{
		WarpTarget = WarpFor(WalkAngle.GetValue(), GuardClipShown, GuardWalkForward, GuardWalkRight, GuardWalkBack, GuardWalkLeft);
	}
}

void APlayerCharacter::PushBack(float Distance, float Duration)
{
	// Away from whoever hit him (or straight back), on the ground.
	const AActor* Attacker = LastAttacker.Get();
	const FVector Away = Attacker ? (GetActorLocation() - Attacker->GetActorLocation()).GetSafeNormal2D() : -GetActorForwardVector();
	TSharedPtr<FRootMotionSource_MoveToForce> Push = MakeShared<FRootMotionSource_MoveToForce>();
	Push->InstanceName = TEXT("GuardPush");
	Push->AccumulateMode = ERootMotionAccumulateMode::Override;
	Push->Priority = 4;
	Push->StartLocation = GetActorLocation();
	Push->TargetLocation = GetActorLocation() + Away * Distance;
	Push->Duration = Duration;
	Push->bRestrictSpeedToExpected = true;
	Push->Settings.SetFlag(ERootMotionSourceSettingsFlags::IgnoreZAccumulate);
	Push->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::SetVelocity;
	Push->FinishVelocityParams.SetVelocity = FVector::ZeroVector;
	if (PushId != 0)
	{
		GetCharacterMovement()->RemoveRootMotionSourceByID(PushId);
	}
	PushId = GetCharacterMovement()->ApplyRootMotionSource(Push);
}

void APlayerCharacter::TickHealVisuals()
{
	if (Actions.GetState() != EPlayerState::Healing)
	{
		StopHealEffect(); // death, or anything else that ends a heal without its own command
		HealMontage = nullptr;
		return;
	}
	UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	if (!Anim || !HealMontage || HealMontage != ClipMontage || !Anim->Montage_IsActive(HealMontage))
	{
		return;
	}
	FHealPose Pose;
	Pose.RiseTime = HealRiseTime;
	Pose.LandAt = Actions.Tuning.HealLandAt;
	Pose.Cast = Actions.Tuning.HealCast;
	Pose.ClipHoldFrom = HealClipHoldFrom;
	Pose.ClipHoldTo = HealClipHoldTo;
	Pose.ClipEnd = HealClip ? HealClip->GetPlayLength() : HealClipHoldTo;
	Anim->Montage_SetPosition(HealMontage, Pose.ClipTime(Actions.GetStateTime()));
}

void APlayerCharacter::StopHealEffect()
{
	if (HealFX)
	{
		HealFX->Deactivate(); // it fades and removes itself
		HealFX = nullptr;
	}
}

void APlayerCharacter::TickChargeEffect()
{
	// The glow lasts while the charged heavy is still winding up or holding; the strike ends it.
	if (!ChargeFX)
	{
		return;
	}
	const EAttackPhase Phase = Attacks->GetSample().Phase;
	if (!Attacks->IsAttacking() || (Phase != EAttackPhase::Windup && Phase != EAttackPhase::Hold))
	{
		ChargeFX->Deactivate();
		ChargeFX = nullptr;
	}
}

void APlayerCharacter::BuildDodgeProfile()
{
	// The dodge's progress over time, sampled from the tested profile. The push works from position,
	// so it lands on the full distance at any frame rate.
	DodgeProfile = FDodgeProfile::Make(DodgeDistance, Actions.Tuning.DodgeDuration, DodgeEarlyDistance, DodgeEarlyTime);
	BackstepProfile = DodgeProfile.Scaled(BackstepDistance);
	if (!DodgeDistanceCurve)
	{
		DodgeDistanceCurve = NewObject<UCurveFloat>(this);
	}
	DodgeDistanceCurve->FloatCurve.Reset();
	for (int32 i = 0; i <= DodgeCurveKeys; ++i)
	{
		const float Alpha = static_cast<float>(i) / DodgeCurveKeys;
		DodgeDistanceCurve->FloatCurve.AddKey(Alpha, DodgeProfile.DistanceAt(Alpha * DodgeProfile.GetDuration()) / FMath::Max(DodgeDistance, 1.f));
	}
}

#if WITH_EDITOR
void APlayerCharacter::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
	Super::PostEditChangeProperty(Event);
	if (!HasActorBegunPlay())
	{
		return;
	}
	// The rules, the guard and the dodge's shape are copied when play starts; copy them again.
	Actions.Tuning = Rules;
	Actions.ApplyTuning();
	ApplyGuardTuning();
	BuildDodgeProfile();
}
#endif

void APlayerCharacter::ToggleInvincible()
{
	bInvincible = !bInvincible;
	Combatant->State.bImmune = bInvincible;
}

void APlayerCharacter::ApplyGuardTuning()
{
	// The guard's numbers live in the rules; the resolver reads them from the combatant.
	FCombatantState& S = Combatant->State;
	S.GuardReduction = Rules.GuardReduction;
	S.GuardArc = Rules.GuardArc;
	S.GuardRaiseTime = Rules.GuardRaiseTime;
	S.PerfectGuardFrom = Rules.PerfectGuardFrom;
	S.PerfectGuardUntil = Rules.PerfectGuardUntil;
	S.PerfectGuardHitStop = Rules.PerfectGuardHitStop;
	S.HeavyPerfectGuardHitStop = Rules.HeavyPerfectGuardHitStop;
}

void APlayerCharacter::SyncCombatant()
{
	// Written after every model call, so a hit landing later this frame sees the current i-frames.
	Combatant->State.bInvulnerable = Actions.IsInvulnerable();
	Combatant->State.bGuarding = Actions.IsGuardActive();
	// How far his aims may lead you: your velocity only while you move freely, so a dodge never drags the Advance's
	// dash or Soul Mark's aim.
	const EPlayerState S = Actions.GetState();
	Combatant->bReportsLeadVelocity = true;
	Combatant->LeadVelocity = (S == EPlayerState::Free || S == EPlayerState::Guard) ? GetVelocity() * FVector(1.f, 1.f, 0.f) : FVector::ZeroVector;
	if (Actions.GetState() != EPlayerState::Guard && Actions.GetState() != EPlayerState::BlockStun)
	{
		Combatant->State.GuardPressTime = -1.0; // the guard is down: no press to measure from
	}
}

void APlayerCharacter::PlayReaction(bool bKnockdown)
{
	const AActor* Attacker = LastAttacker.Get();
	const FVector ToAttacker = Attacker ? (Attacker->GetActorLocation() - GetActorLocation()).GetSafeNormal2D() : GetActorForwardVector();
	const float Front = FVector::DotProduct(GetActorForwardVector(), ToAttacker);
	const float Side = FVector::DotProduct(GetActorRightVector(), ToAttacker);

	KnockdownGetUpIn = -1.f;
	if (bKnockdown)
	{
		UAnimSequenceBase* Clip = Front >= 0.f ? KnockdownFront : KnockdownBack;
		if (Clip && KnockdownGetUp)
		{
			// The fall onto the floor, then the get-up from that pose, at one rate: he's standing when it ends.
			const FKnockdownPlan Plan = PlanKnockdown(KnockdownFallFrom, Clip->GetPlayLength(), KnockdownGetUp->GetPlayLength(), Actions.Tuning.Knockdown);
			KnockdownRate = Plan.Rate;
			KnockdownGetUpIn = Plan.GetUpAt;
			PlayClip(Clip, Plan.Rate, 0.05f, 0.05f, 1, KnockdownFallFrom);
			return;
		}
		// Played to fit the knockdown, so he's up when it ends.
		PlayClip(Clip, Clip ? Clip->GetPlayLength() / Actions.Tuning.Knockdown : 1.f, 0.05f, 0.2f);
		return;
	}
	UAnimSequenceBase* Clip = FMath::Abs(Front) >= FMath::Abs(Side) ? (Front >= 0.f ? HitReactFront : HitReactBack) : (Side >= 0.f ? HitReactRight : HitReactLeft);
	PlayClip(Clip, 1.f, 0.05f, 0.2f);
}

UAnimMontage* APlayerCharacter::PlayClip(UAnimSequenceBase* Clip, float Rate, float BlendIn, float BlendOut, int32 Loops, float StartAt)
{
	UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	if (!Anim || !Clip)
	{
		return nullptr;
	}
	GuardClipShown = nullptr;
	StrafeClipShown = nullptr; // whoever plays a clip owns the slot now (the strafe sets it again after its own)
	ClipMontage = Anim->PlaySlotAnimationAsDynamicMontage(Clip, MontageSlot, BlendIn, BlendOut, Rate, Loops, -1.f, StartAt);
	return ClipMontage;
}

void APlayerCharacter::StopClip(float BlendOut)
{
	UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	if (Anim && ClipMontage && Anim->Montage_IsActive(ClipMontage))
	{
		Anim->Montage_Stop(BlendOut, ClipMontage);
	}
	ClipMontage = nullptr;
}

FVector APlayerCharacter::InputDirection() const
{
	if (Move.IsNearlyZero())
	{
		return FVector::ZeroVector;
	}
	const FRotator Yaw(0.f, GetControlRotation().Yaw, 0.f);
	return (FRotationMatrix(Yaw).GetUnitAxis(EAxis::X) * Move.Y + FRotationMatrix(Yaw).GetUnitAxis(EAxis::Y) * Move.X).GetSafeNormal();
}

void APlayerCharacter::TickCamera()
{
	// Camera work runs on real time, so hit-stop doesn't freeze the camera.
	const float RealDt = FApp::GetDeltaTime();
	CameraNow = EaseProfile(CameraNow, CameraProfiles.Pick(CameraSituation()), RealDt, CameraProfiles.BlendSpeed);

	AController* C = GetController();
	// Framing (the transformation) looks at its target whether or not you're locked on, from further back.
	if (const AActor* Framed = FrameTarget.Get(); C && Framed)
	{
		const FVector Eye = GetActorLocation() + FVector(0.f, 0.f, 80.f);
		FRotator Want = (Framed->GetActorLocation() + FVector(0.f, 0.f, 120.f) - Eye).Rotation();
		Want.Pitch = FMath::Clamp(Want.Pitch - 4.f, -40.f, 25.f);
		C->SetControlRotation(FMath::RInterpTo(C->GetControlRotation(), Want, RealDt, 4.f));
	}
	else if (C && LockOn->IsLocked())
	{
		// Aims a little below his lock-on point when he's high up, so the camera frames his chest, not his head.
		const FVector Eye = GetActorLocation() + FVector(0.f, 0.f, 80.f);
		FRotator Want = (LockOn->GetAimPoint() - FVector(0.f, 0.f, CameraNow.AimDrop) - Eye).Rotation();
		Want.Pitch = FMath::Clamp(Want.Pitch - 8.f, CameraNow.PitchMin, CameraNow.PitchMax);
		C->SetControlRotation(FMath::RInterpTo(C->GetControlRotation(), Want, RealDt, 8.f));
	}

	// The shake: smooth waves that fade out over the kick, not a fresh random offset every frame.
	if (KickTime > 0.f)
	{
		KickTime = FMath::Max(0.f, KickTime - RealDt);
		const float Left = KickTime / FMath::Max(KickDuration, 0.01f);
		const FVector2D Shake = ShakeOffset(KickDuration - KickTime, KickAmplitude * Left * Left, KickPhase);
		Arm->SocketOffset = BaseSocketOffset + FVector(0.f, Shake.X, Shake.Y);
	}
	else
	{
		Arm->SocketOffset = BaseSocketOffset;
	}
	Arm->TargetArmLength = FrameTarget.IsValid() ? FMath::FInterpTo(Arm->TargetArmLength, FrameArmLength, RealDt, 2.5f) : CameraNow.ArmLength;
}

FCameraSituation APlayerCharacter::CameraSituation() const
{
	FCameraSituation S;
	const ABossCharacter* Boss = FindBoss();
	if (!Boss)
	{
		return S;
	}
	const float Gap = FVector::Dist2D(GetActorLocation(), Boss->GetActorLocation());
	S.EdgeDistance = Gap - GetCapsuleComponent()->GetScaledCapsuleRadius() - Boss->GetCapsuleComponent()->GetScaledCapsuleRadius();
	if (const UAttackComponent* BossAttacks = Boss->GetAttacks())
	{
		S.BossRise = BossAttacks->GetRiseOffset();
		// His wide attacks: a ring or a soul volley. While he's up in the air the air profile wins (it can tilt up to him).
		if (const UAttackDefinition* Current = BossAttacks->IsAttacking() ? BossAttacks->GetCurrent() : nullptr)
		{
			S.bWideAttack = Current->Delivery == EAttackDelivery::Ring || Current->Delivery == EAttackDelivery::Souls;
		}
	}
	return S;
}

void APlayerCharacter::SetFraming(const AActor* Target, float ArmLength)
{
	FrameTarget = Target;
	FrameArmLength = ArmLength;
}

void APlayerCharacter::CameraKick(float Amplitude, float Duration)
{
	// Screen shake can be turned off in the settings.
	if (const UCinderSettings* Settings = UCinderSettings::Get(); Settings && !Settings->IsScreenShakeOn())
	{
		return;
	}
	KickAmplitude = Amplitude;
	KickDuration = Duration;
	KickTime = Duration;
	KickPhase = FVector4f(FMath::FRandRange(0.f, 2.f * PI), FMath::FRandRange(0.f, 2.f * PI), FMath::FRandRange(0.f, 2.f * PI), FMath::FRandRange(0.f, 2.f * PI));
}

void APlayerCharacter::SetEvent(const FString& Text, float Seconds)
{
	LastEvent = Text;
	LastEventTime = Seconds;
}

void APlayerCharacter::OnHitResolved(const FHitOutcome& Outcome, AActor* Attacker)
{
	if (Outcome.Result == EHitResult::Dodged)
	{
		SetEvent(TEXT("DODGED (i-frames)"), 1.2f);
		return;
	}
	// How long before the hit the guard was pressed, for the event log.
	const double PressTime = Combatant->State.GuardPressTime;
	const double SincePress = PressTime >= 0.0 ? GetWorld()->GetTimeSeconds() - PressTime : -1.0;
	if (Outcome.Result == EHitResult::Hit || Outcome.Result == EHitResult::Blocked || Outcome.Result == EHitResult::PerfectGuard)
	{
		Combatant->State.GuardPressTime = -1.0; // one press answers one hit
	}
	if (Outcome.Result == EHitResult::PerfectGuard)
	{
		LastAttacker = Attacker;
		Execute(Actions.OnPerfectGuard(Outcome.BlockedDamage, Outcome.bKnockdown));
		SyncCombatant();
		SetEvent(FString::Printf(TEXT("PERFECT GUARD  pressed %.2f s before"), SincePress), 1.2f);
		return;
	}
	if (Outcome.Result == EHitResult::Blocked)
	{
		LastAttacker = Attacker;
		// Chip damage can kill; otherwise the block costs stamina, then block-stun or a guard break.
		Execute(Outcome.bKilled ? Actions.OnDeath() : Actions.OnBlock(Outcome.BlockedDamage, Outcome.bKnockdown));
		SyncCombatant();
		if (!Outcome.bKilled && Actions.GetState() != EPlayerState::GuardBroken)
		{
			SetEvent(SincePress >= 0.0
				? FString::Printf(TEXT("BLOCKED  -%.0f chip  (pressed %.2f s before: early)"), Outcome.DamageDealt, SincePress)
				: FString::Printf(TEXT("BLOCKED  -%.0f chip"), Outcome.DamageDealt), 1.2f);
		}
		return;
	}
	if (Outcome.Result != EHitResult::Hit)
	{
		return;
	}
	LastAttacker = Attacker;
	CameraKick(14.f, 0.25f);
	Execute(Outcome.bKilled ? Actions.OnDeath() : Actions.OnHit(Outcome.bKnockdown));
	SyncCombatant();
	if (!Outcome.bKilled)
	{
		SetEvent(FString::Printf(TEXT("HIT  -%.0f%s"), Outcome.DamageDealt, Outcome.bKnockdown ? TEXT("  knocked down") : TEXT("")), 1.5f);
	}
}

void APlayerCharacter::OnHitLanded(const FHitOutcome& Outcome, AActor* Victim)
{
	// Damage you deal wins back soul fragments, with a burst on you when one comes back.
	const int32 FragmentsBefore = Combatant->State.Health.Fragments;
	Combatant->State.Health.OnDamageDealtToBoss(Outcome.DamageDealt);
	if (Combatant->State.Health.Fragments < FragmentsBefore)
	{
		if (FragmentReturnEffect)
		{
			UGameplayStatics::SpawnEmitterAttached(FragmentReturnEffect, GetMesh(), NAME_None, FVector(0.f, 0.f, 100.f), FRotator::ZeroRotator,
				EAttachLocation::KeepRelativeOffset, true);
		}
		SetEvent(TEXT("soul reclaimed"), 1.5f);
		return;
	}
	// Lights don't kick the camera; the heavy does, and the charged heavy and the slam harder.
	if (const UAttackDefinition* Landed = Attacks->GetCurrent(); Landed && Landed->bHeavy)
	{
		const bool bBig = Landed == ChargedHeavyAttack || Landed == DodgeHeavyAttack;
		CameraKick(bBig ? 9.f : 6.f, bBig ? 0.15f : 0.12f);
	}
	SetEvent(FString::Printf(TEXT("you hit  %.0f%s"), Outcome.DamageDealt, Outcome.Poise == EPoiseOutcome::Stagger ? TEXT("  STAGGER") : TEXT("")), 1.2f);
}

void APlayerCharacter::ResetPlayer()
{
	Attacks->StopAttack(0.1f);
	SetLegsRate(1.f);
	Footsteps.Reset(); // the teleport back to the start isn't a step
	SnapLeft = 0.f;
	Afterimages.HideAll();
	EndDodgePush();
	EndEvadeVisuals(0.1f);
	SetSprinting(false);
	if (PushId != 0)
	{
		GetCharacterMovement()->RemoveRootMotionSourceByID(PushId); // it steers toward a spot from before the teleport
		PushId = 0;
	}
	if (ChargeFX)
	{
		ChargeFX->Deactivate();
		ChargeFX = nullptr;
	}
	StopHealEffect();
	HealMontage = nullptr;
	GuardClipShown = nullptr;
	if (UAnimInstance* Anim = GetMesh()->GetAnimInstance())
	{
		Anim->StopAllMontages(0.1f);
	}
	ClipMontage = nullptr;
	Combatant->ResetCombatant();
	Actions.Reset();
	ApplyGuardTuning();
	SyncCombatant();
	LockOn->Unlock();
	Combatant->State.bImmune = bInvincible;
	FrameTarget = nullptr;
	CameraNow = CameraProfiles.Normal;
	Arm->TargetArmLength = CameraNow.ArmLength;
	TeleportTo(StartLocation, StartRotation);
	GetCharacterMovement()->StopMovementImmediately();
	if (AController* C = GetController())
	{
		C->SetControlRotation(StartRotation);
	}
	SetEvent(TEXT("reset"), 1.f);
}

void APlayerCharacter::AddFragmentForTesting()
{
	Combatant->State.Health.AddFragment();
	SetEvent(FString::Printf(TEXT("soul fragment taken (%d)"), Combatant->State.Health.Fragments), 1.5f);
}

FString APlayerCharacter::DebugLine() const
{
	static const TCHAR* States[] = { TEXT("free"), TEXT("attacking"), TEXT("dodging"), TEXT("healing"), TEXT("hit"), TEXT("knocked down"),
		TEXT("guarding"), TEXT("block-stun"), TEXT("guard broken"), TEXT("dead") };
	const FCombatantState& S = Combatant->State;
	FString Line = FString::Printf(TEXT("YOU%s  HP %.0f/%.0f  stamina %.0f%s  state %s  heals %d  fragments %d%s%s%s"),
		bInvincible ? TEXT(" (INVINCIBLE)") : TEXT(""), S.Health.Current, S.Health.Max(), Actions.Stamina.Current, Actions.Stamina.bExhausted ? TEXT(" EXHAUSTED") : TEXT(""),
		States[static_cast<int32>(Actions.GetState())], Actions.GetHealCharges(), S.Health.Fragments,
		Actions.IsInvulnerable() ? TEXT("  [I-FRAMES]") : Actions.IsGuardActive() ? TEXT("  [GUARD]") : TEXT(""), LockOn->IsLocked() ? TEXT("  [LOCKED]") : TEXT(""),
		Actions.IsSprinting() ? TEXT("  [SPRINT]") : TEXT(""));
	if (const UAttackDefinition* Current = Attacks->GetCurrent())
	{
		static const TCHAR* Phases[] = { TEXT("windup"), TEXT("hold"), TEXT("ACTIVE"), TEXT("recovery"), TEXT("done") };
		const FAttackSample Sample = Attacks->GetSample();
		Line += FString::Printf(TEXT("  %s %s t=%.2f%s"), *Current->GetName(), Phases[static_cast<int32>(Sample.Phase)], Attacks->GetElapsed(),
			Sample.bChainOpen ? TEXT(" [chain open]") : TEXT(""));
	}
	return Line;
}
