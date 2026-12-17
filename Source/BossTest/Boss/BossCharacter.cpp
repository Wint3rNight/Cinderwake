#include "Boss/BossCharacter.h"

#include "AIController.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "BossTestLog.h"
#include "Combat/AttackComponent.h"
#include "Combat/AttackDefinition.h"
#include "Combat/CombatantComponent.h"
#include "Combat/DeliveryComponent.h"
#include "Combat/Lunge.h"
#include "Boss/BossMovement.h"
#include "Boss/BossAnimInstance.h"
#include "Boss/HitFlinch.h"
#include "Arena/ArenaBounds.h"
#include "Combat/Tracking.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/PostProcessComponent.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Player/PlayerCharacter.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	constexpr float BossCapsuleRadius = 75.f;
	constexpr float BossCapsuleHalfHeight = 150.f;
}

ABossCharacter::ABossCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = true;
	bUseControllerRotationYaw = false;
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;

	static ConstructorHelpers::FObjectFinder<USkeletalMesh> MeshAsset(TEXT("/Game/ParagonSevarog/Characters/Heroes/Sevarog/Meshes/Sevarog.Sevarog"));
	static ConstructorHelpers::FClassFinder<UAnimInstance> AnimClass(TEXT("/Game/ParagonSevarog/Characters/Heroes/Sevarog/Sevarog_AnimBlueprint"));

	GetCapsuleComponent()->InitCapsuleSize(BossCapsuleRadius, BossCapsuleHalfHeight);
	if (MeshAsset.Succeeded())
	{
		GetMesh()->SetSkeletalMeshAsset(MeshAsset.Object);
	}
	if (AnimClass.Succeeded())
	{
		GetMesh()->SetAnimInstanceClass(AnimClass.Class);
	}
	GetMesh()->SetRelativeLocation(FVector(0.f, 0.f, -BossCapsuleHalfHeight));
	GetMesh()->SetRelativeRotation(FRotator(0.f, -90.f, 0.f)); // Paragon meshes face +Y
	// Keep updating the pose even off screen, or the hammer's position goes stale and his attacks miss.
	GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;

	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->bOrientRotationToMovement = false; // he faces where his state wants
	Move->bUseControllerDesiredRotation = false;
	Move->GroundFriction = 3.f;
	Move->bTickBeforeOwner = false;          // ordered after the character in BeginPlay

	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
	AIControllerClass = AAIController::StaticClass();

	Combatant = CreateDefaultSubobject<UCombatantComponent>(TEXT("Combatant")); // saved levels look this up by name, so don't rename it
	Combatant->MaxHealth = 4500.f;
	Combatant->StaggerDuration = 2.4f; // long enough to land a charged heavy and a little more
	SoulVolleyChances.Close = 0.1f;
	SoulVolleyChances.Medium = 0.4f;
	SoulVolleyChances.Far = 0.75f;
	SoulVolleyChances.Extreme = 0.75f;
	PhaseTwoApproachWeights.Medium = 0.6f;
	PhaseTwoApproachWeights.Far = 0.8f;
	PhaseTwoApproachWeights.Extreme = 1.f;
	PhaseTwoCircleWeights.Close = 0.2f;
	PhaseTwoCircleWeights.Medium = 0.3f;
	PhaseTwoCircleWeights.Far = 0.2f;
	// His stagger bar (section 9): set from a playtest's hits replayed through the rules (Docs/tools/poise_replay.py).
	Combatant->PoiseThreshold = 750.f;
	Combatant->PoiseDecayRate = 5.f;
	Combatant->PoiseDecayDelay = 5.f;
	Attacks = CreateDefaultSubobject<UAttackComponent>(TEXT("Attacks"));
	Attacks->MontageSlot = MontageSlot;
	Delivery = CreateDefaultSubobject<UDeliveryComponent>(TEXT("Delivery"));
	// A soft light just in front of his chest while you can finish him. It sits in front because a light inside
	// his body wouldn't light anything you can see.
	FinisherGlow = CreateDefaultSubobject<UPointLightComponent>(TEXT("FinisherGlow"));
	FinisherGlow->SetupAttachment(GetRootComponent());
	FinisherGlow->SetUsingAbsoluteLocation(true);
	FinisherGlow->SetIntensityUnits(ELightUnits::Candelas);
	FinisherGlow->SetIntensity(0.f);
	FinisherGlow->SetAttenuationRadius(260.f);
	FinisherGlow->SetSourceRadius(25.f);
	FinisherGlow->SetCastShadows(false);
	FinisherGlow->SetVisibility(false);
	// Darkens the whole arena during the transformation and phase two; off until then.
	Darkening = CreateDefaultSubobject<UPostProcessComponent>(TEXT("Darkening"));
	Darkening->SetupAttachment(GetRootComponent());
	Darkening->bUnbound = true;
	Darkening->BlendWeight = 0.f;
	Darkening->Priority = 10.f;
	IgnoreCamera();
}

void ABossCharacter::IgnoreCamera()
{
	// The camera passes through him instead of bumping into him, so a dodge that puts him between you and the camera
	// doesn't shove the camera into his body.
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	GetMesh()->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
}

void ABossCharacter::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyScale(); // so his size shows in the editor viewport too
}

void ABossCharacter::ApplyScale()
{
	SetActorScale3D(FVector(BossScale));
	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->MaxWalkSpeed = GlideSpeed;
	Move->MaxAcceleration = GlideAcceleration;
	Move->BrakingDecelerationWalking = GlideAcceleration;
}

void ABossCharacter::BeginPlay()
{
	Super::BeginPlay();
	HomeTransform = GetActorTransform();
	Attacks->SetWeaponSounds(WeaponSounds);
	// The arena's centre and size come from the level's ArenaBounds; without one, his spawn point and the default radius.
	ArenaCentre = HomeTransform.GetLocation();
	float WallRadius = ArenaRadius + 100.f;
	if (const AArenaBounds* Arena = AArenaBounds::Find(GetWorld()))
	{
		ArenaCentre = Arena->GetCentre();
		ArenaRadius = Arena->AIRadius;
		WallRadius = Arena->WallRadius;
	}
	IgnoreCamera(); // again at play, in case the Blueprint carries an older collision setting
	ApplyScale();
	Attacks->MontageSlot = MontageSlot;
	Attacks->SetArena(ArenaCentre, WallRadius - GetCapsuleComponent()->GetScaledCapsuleRadius()); // so his dash stops short of the wall
	StepAfterimages.Make(this, GetMesh(), AfterimageMaterial, AfterimageCount, AfterimageColor);

	// Tick order, same as the player: combatant (ends hit-stop, runs the stagger clock), then attacks (swing, turning,
	// lunge), then this character (state and requests), then movement, then the mesh.
	Attacks->AddTickPrerequisiteComponent(Combatant);
	AddTickPrerequisiteComponent(Attacks);
	GetCharacterMovement()->PrimaryComponentTick.AddPrerequisite(this, PrimaryActorTick);

	if (!IntroClip || !StaggerClip || !DeathClip || !GlideForward)
	{
		UE_LOG(LogBossTest, Error, TEXT("%s is missing its clips; set them on BP_Sevarog (Docs/tools/setup_boss.py)"), *GetName());
	}

	Combatant->OnHitResolved.AddUObject(this, &ABossCharacter::OnHitResolved);

	// His actions. A sequence chains its steps inside the attack component; a waiting stagger stops the chain.
	SeedRolls();
	Delivery->AddTickPrerequisiteComponent(Attacks); // a ring sees this frame's sweep results before it checks
	PhaseOneActions = Actions;
	InitDirector();
	Analyzer.Init(FAnalyzerTuning());
	Attacks->CanContinue = [this]() { return CanContinuePlan(); };
	Attacks->ChooseNext = [this](float& OutExtraHold, float& OutChainAt) { return ChooseChain(OutExtraHold, OutChainAt); };
	Attacks->OnStepStarted.AddUObject(this, &ABossCharacter::OnStepStarted);
	Attacks->OnSweepResolved.AddUObject(this, &ABossCharacter::OnOwnSweep);
	Delivery->OnRingResolved.AddUObject(this, &ABossCharacter::OnOwnDelivery);
	if (Actions.Num() == 0)
	{
		UE_LOG(LogBossTest, Error, TEXT("%s has no actions, so he can't fight; Docs/tools/setup_boss.py fills them"), *GetName());
	}
	for (const FBossAction& A : Actions)
	{
		for (const FBossActionVariant& V : A.Variants)
		{
			for (const TObjectPtr<UAttackDefinition>& Step : V.Steps)
			{
				if (!Step || !Step->Clip)
				{
					UE_LOG(LogBossTest, Error, TEXT("%s: action %s has a step with no attack or no clip"), *GetName(), *A.Name.ToString());
				}
			}
		}
	}
	States.OnTransition = [this](EBossState From, EBossState To) { OnStateChanged(From, To); };
	// Every request, its result and every timeout go to the log; timeouts as warnings.
	States.OnRecord = [](const FBossRequestRecord& R, bool bTimeout)
	{
		const FString Line = FString::Printf(TEXT("Sevarog: %s %s -> %s (%s): %s"), R.bAccepted ? TEXT("[+]") : TEXT("[x]"),
			FBossStateMachine::StateName(R.From), FBossStateMachine::StateName(R.To), FBossStateMachine::PriorityName(R.Priority), *R.Reason);
		if (bTimeout)
		{
			UE_LOG(LogBossTest, Warning, TEXT("%s"), *Line);
		}
		else
		{
			UE_LOG(LogBossTest, Log, TEXT("%s"), *Line);
		}
	};
	// The intro: rising from his kneel (the wake clip from its kneel to its end), or the intro clip when there's none.
	IntroLength = WakeClip ? FMath::Max(0.1f, (WakeUntil - DormantPoseAt) / FMath::Max(WakeRate, 0.1f)) : (IntroClip ? IntroClip->GetPlayLength() : 0.5f);

	ApplyPhaseValues(1);
	Combatant->State.Health.Floor = PhaseTransitionHealth();
	ApplyDarkeningLook();

	// He waits, dormant, until the encounter wakes him.
	States.ResetDormant();
	EnterDormant();
}

void ABossCharacter::StartIntro()
{
	// Nobody can be hurt during the intro.
	Combatant->State.bImmune = true;
	if (WakeClip)
	{
		// He rises from his kneel: the clip plays on from the pose he waited in, his head thrown back as it ends.
		if (UAnimMontage* Rise = PlayClipEased(WakeClip, WakeRate * IntroRate, 0.15f, 0.4f))
		{
			GetMesh()->GetAnimInstance()->Montage_SetPosition(Rise, DormantPoseAt);
		}
	}
	else
	{
		PlayClip(IntroClip, IntroRate, 0.2f, 0.4f);
	}
	UE_LOG(LogBossTest, Log, TEXT("Sevarog: intro (%.2f s)"), IntroLength / IntroRate);
}

void ABossCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// The state clock steps the same way as the attack clock, so on a slow frame rate both stretch together and an
	// attack never outlives its own timeout.
	States.Tick(ClampAttackStep(DeltaSeconds));

	// His swings, rings and souls tick after the whole player: the player's attack component, then the player's own
	// tick, which writes this frame's dodge i-frames and guard. So a hit and a dodge on the same frame always resolve
	// the same way. The player can spawn after him (or be replaced), so this follows whoever the player is now.
	if (ACharacter* P = Player(); P && P != TickOrderedAfter.Get())
	{
		if (UAttackComponent* PlayerAttacks = P->FindComponentByClass<UAttackComponent>())
		{
			Attacks->AddTickPrerequisiteComponent(PlayerAttacks);
		}
		Attacks->AddTickPrerequisiteActor(P);
		Delivery->AddTickPrerequisiteActor(P);
		TickOrderedAfter = P;
	}

	// The director watches every frame; a distance band change makes him rethink a movement (not an attack or a pause).
	const EBossState Now = States.GetState();
	const bool bMoving = Now == EBossState::Approach || Now == EBossState::Circle || Now == EBossState::Reposition || Now == EBossState::Turn;
	if (const APlayerCharacter* Seen = Cast<APlayerCharacter>(Player()))
	{
		const double NowS = GetWorld()->GetTimeSeconds();
		const EPlayerState PS = Seen->GetActions().GetState();
		const bool bAttacking = PS == EPlayerState::Attacking;
		const bool bHealing = PS == EPlayerState::Healing;
		if (bAttacking)
		{
			LastPlayerAttackTime = NowS; // for the stalk
		}
		if (bAttacking && !bPlayerWasAttacking)
		{
			LastPlayerAttackStart = NowS; // ends the aura circle
		}
		if (bHealing && !bPlayerWasHealing)
		{
			LastPlayerHealStart = NowS;
		}
		bPlayerWasAttacking = bAttacking;
		bPlayerWasHealing = bHealing;
		if (!bPlayerHitBound)
		{
			if (UCombatantComponent* PC = Seen->FindComponentByClass<UCombatantComponent>())
			{
				PC->OnHitResolved.AddUObject(this, &ABossCharacter::OnPlayerHit); // his hits on you earn the aura
				bPlayerHitBound = true;
			}
		}
	}
	TrackSouls();
	if (Now != EBossState::Dormant)
	{
		ObservePlayer(ClampAttackStep(DeltaSeconds));
		TrySidestep();
	}
	const bool bInFight = Now != EBossState::Intro && Now != EBossState::Paused && Now != EBossState::Dead && Now != EBossState::Dormant
		&& Now != EBossState::Transformation;
	if (Player() && Actions.Num() > 0 && bInFight)
	{
		const bool bBandChanged = Director.Observe(Perception(), bMoving || Now == EBossState::Neutral || Now == EBossState::Posture, ClampAttackStep(DeltaSeconds));
		if (bBandChanged && bMoving && Director.ShouldRedecide(CurrentMove, States.GetStateTime()))
		{
			// A circle re-picked after a band change keeps its way round and only its remaining time.
			bKeepCircle = Now == EBossState::Circle;
			CircleLeft = MoveLength - States.GetStateTime();
			States.Complete(EBossState::Evaluate, TEXT("band changed"));
		}
	}

	switch (States.GetState())
	{
	case EBossState::Intro:
		if (States.GetStateTime() >= IntroLength / IntroRate)
		{
			// The rise ends at Wake Until; the clip goes on lifting him off the floor, so it blends out here.
			if (UAnimInstance* Anim = GetMesh()->GetAnimInstance(); WakeClip && Anim && ClipMontage && Anim->Montage_IsActive(ClipMontage))
			{
				Anim->Montage_Stop(0.4f, ClipMontage);
			}
			States.Complete(bAIEnabled ? EBossState::Evaluate : EBossState::Paused, TEXT("intro over"));
		}
		break;
	case EBossState::Evaluate:
		Evaluate();
		break;
	case EBossState::Approach:
		TickApproach(DeltaSeconds);
		break;
	case EBossState::Turn:
		TickTurn(DeltaSeconds);
		break;
	case EBossState::Neutral:
		FaceTarget(DeltaSeconds);
		if (States.GetStateTime() >= PauseLength)
		{
			States.Complete(EBossState::Evaluate, TEXT("beat over"));
		}
		break;
	case EBossState::Circle:
	case EBossState::Reposition:
		TickMovement(DeltaSeconds);
		break;
	case EBossState::Attack:
		TickAttack();
		break;
	case EBossState::CastBroken:
		if (States.GetStateTime() >= CastBrokenTime + BrokenExposureNow)
		{
			if (bTransformPending)
			{
				States.Complete(EBossState::Transformation, TEXT("recoil over: transforming"), TransformationScript.Length + 1.f);
			}
			else
			{
				States.Complete(EBossState::Evaluate, TEXT("recoil over"));
			}
		}
		break;
	case EBossState::Stagger:
		TickStagger(DeltaSeconds);
		break;
	case EBossState::Posture:
		TickPosture(DeltaSeconds);
		break;
	case EBossState::Reading:
		TickReading(DeltaSeconds);
		break;
	case EBossState::Transformation:
		TickTransformation(DeltaSeconds);
		break;
	default:
		break;
	}

	// Soul Exposure: part of some attacks' recovery, and the time after a broken cast's recoil.
	{
		const EBossState S = States.GetState();
		SetExposed((S == EBossState::Attack && Attacks->IsExposed())
			|| (S == EBossState::CastBroken && BrokenExposureNow > 0.f && States.GetStateTime() >= CastBrokenTime));
	}

	// Afterimages while a step bursts, on the step's own clock (it pauses in hit-stop like the step), from the moment it
	// starts moving.
	{
		const UAttackDefinition* Running = States.GetState() == EBossState::Attack ? Attacks->GetCurrent() : nullptr;
		const bool bStepping = Running && Running->bAfterimages;
		if (bStepping && Attacks->GetInstanceId() != AfterimageInstance)
		{
			AfterimageInstance = Attacks->GetInstanceId();
			StepAfterimages.Restart();
		}
		const float Burst = bStepping ? Attacks->GetElapsed()
			- LungeWindow(Running->GetTiming(), Running->LungeStartsBeforeActive, Running->LungeEndsIntoActive).Start : 0.f;
		StepAfterimages.Tick(DeltaSeconds, Burst, bStepping, AfterimageInterval, AfterimageLife, AfterimageOpacity);
	}

	// The arena darkens toward its target over DarkenTime.
	DarkenAlpha = FMath::FInterpConstantTo(DarkenAlpha, DarkenTarget, DeltaSeconds, 1.f / FMath::Max(DarkenTime, 0.05f));
	Darkening->BlendWeight = DarkenAlpha;

	// Your stolen soul swirls around him while you're missing soul fragments.
	const UCombatantComponent* PlayerCombat = Player() ? Player()->FindComponentByClass<UCombatantComponent>() : nullptr;
	const bool bHoldsSoul = PlayerCombat && PlayerCombat->State.Health.Fragments > 0 && !Combatant->IsDead();
	if (bHoldsSoul && StolenSoulEffect && !StolenSoulFX)
	{
		StolenSoulFX = UGameplayStatics::SpawnEmitterAttached(StolenSoulEffect, GetMesh(), NAME_None, FVector::ZeroVector, FRotator::ZeroRotator,
			EAttachLocation::KeepRelativeOffset, false);
	}
	else if (!bHoldsSoul && StolenSoulFX)
	{
		StolenSoulFX->Deactivate(); // what's spawned fades on its own
		StolenSoulFX = nullptr;
	}

	// The finisher light: on while a light or heavy attack now would finish him, faded in and out so it never pops.
	const APlayerCharacter* P = Cast<APlayerCharacter>(Player());
	const bool bCue = P && CanBeFinishedBy(P) && P->GetActions().CouldRiposte();
	GlowAlpha = FMath::FInterpConstantTo(GlowAlpha, bCue ? 1.f : 0.f, DeltaSeconds, 8.f);
	FinisherGlow->SetVisibility(GlowAlpha > 0.f);
	if (GlowAlpha > 0.f)
	{
		FinisherGlow->SetLightColor(FinisherGlowColor);
		// A slow pulse, so the light catches the eye while the window is open.
		const float Pulse = 0.8f + 0.2f * FMath::Sin(static_cast<float>(GetWorld()->GetTimeSeconds()) * UE_TWO_PI * FinisherGlowPulse);
		FinisherGlow->SetIntensity(FinisherGlowIntensity * GlowAlpha * Pulse);
		FinisherGlow->SetWorldLocation(GetMesh()->GetBoneLocation(TEXT("spine_03")) + GetActorForwardVector() * 45.f);
	}

	// The flinch runs on world time: his own clock nearly stops during hit-stop, and the frozen frame should already show it.
	FlinchAngleNow = HitFlinch::Envelope(static_cast<float>(GetWorld()->GetTimeSeconds() - FlinchStart), FlinchAmplitude, FlinchRise, FlinchFall);
	// The strain while he holds a swing up: a lean back and a small tremble, so a long hold looks like loading the blow.
	// It fades out fast at the release; the downswing covers it.
	const bool bHolding = Attacks->IsAttacking() && Attacks->GetSample().Phase == EAttackPhase::Hold;
	const double WorldNow = GetWorld()->GetTimeSeconds();
	if (bHolding && HoldStart < 0.0)
	{
		HoldStart = WorldNow;
	}
	else if (!bHolding)
	{
		HoldStart = -1.0;
	}
	// The struggle: while a swing's weapon is stuck (Crushing Overhead's hammer in the floor), he shakes with the effort.
	const UAttackDefinition* Current = Attacks->IsAttacking() ? Attacks->GetCurrent() : nullptr;
	const FAttackSample Sample = Attacks->GetSample();
	const bool bStruggling = Current && Current->StruggleFrom >= 0.f && Sample.Span == EAttackSpan::Main
		&& Sample.ClipTime >= Current->StruggleFrom && Sample.ClipTime < Current->StruggleTo;
	if (bHolding)
	{
		StrainAngleNow = HitFlinch::HoldStrain(static_cast<float>(WorldNow - HoldStart), HoldLean, HoldLeanTime, HoldTremble);
	}
	else if (bStruggling)
	{
		StrainAngleNow = HitFlinch::StruggleShake(Sample.ClipTime - Current->StruggleFrom, Current->StruggleTo - Current->StruggleFrom, Current->StruggleShake);
	}
	else
	{
		StrainAngleNow = FMath::FInterpTo(StrainAngleNow, 0.f, GetWorld()->GetDeltaSeconds(), 20.f);
	}
	FVector StrainAxis = FVector::ZeroVector;
	if (const ACharacter* Target = Player(); Target && FMath::Abs(StrainAngleNow) > 0.01f)
	{
		const FVector Away = (GetActorLocation() - Target->GetActorLocation()).GetSafeNormal2D();
		StrainAxis = HitFlinch::AxisFor(GetMesh()->GetComponentTransform().InverseTransformVectorNoScale(Away));
	}
	if (UBossAnimInstance* Anim = Cast<UBossAnimInstance>(GetMesh()->GetAnimInstance()))
	{
		Anim->FlinchAxis = FlinchAxis;
		Anim->FlinchAngle = FlinchAngleNow;
		Anim->StrainAxis = StrainAxis;
		Anim->StrainAngle = StrainAngleNow;
	}

	DrawDebugShapes();
}

void ABossCharacter::OnPlayerHit(const FHitOutcome& Outcome, AActor* Attacker)
{
	if (Attacker != this || Outcome.Result != EHitResult::Hit)
	{
		return;
	}
	const double NowS = GetWorld()->GetTimeSeconds();
	HitsOnPlayerTimes.RemoveAll([this, NowS](double T) { return NowS - T > PostureHitWindow; });
	HitsOnPlayerTimes.Add(NowS);
	if (Outcome.bKnockdown)
	{
		LastKnockdownOnPlayer = NowS;
	}
}

void ABossCharacter::OnStateChanged(EBossState From, EBossState To)
{
	FPoiseModel& Poise = Combatant->State.Poise;

	// Leaving a state.
	switch (From)
	{
	case EBossState::Posture:
		EndPostureEffects(); // every exit (an ending, a stagger, death, a reset, a timeout) cleans up
		break;
	case EBossState::Reading:
		if (UAnimInstance* Anim = GetMesh()->GetAnimInstance(); Anim && ClipMontage && Anim->Montage_IsActive(ClipMontage))
		{
			Anim->Montage_Stop(0.15f, ClipMontage); // the counter's own blend takes over from the pose
		}
		ClipMontage = nullptr;
		break;
	case EBossState::Intro:
		Combatant->State.bImmune = false;
		FightStartTime = GetWorld()->GetTimeSeconds();
		break;
	case EBossState::Transformation:
		if (UAnimInstance* Anim = GetMesh()->GetAnimInstance(); Anim && ClipMontage && Anim->Montage_IsActive(ClipMontage))
		{
			Anim->Montage_Stop(TransformationBlendOut, ClipMontage);
		}
		ClipMontage = nullptr;
		ClearTransformationEffects(false);
		if (To != EBossState::Dead)
		{
			BeginPhaseTwo(); // also when it ended early (a timeout), so he never fights on in phase one at the floor
		}
		break;
	case EBossState::Approach:
		break; // the glide carries on into another movement; Neutral, Turn and attacks stop it
	case EBossState::Attack:
		FlushSwing();
		EndActionEffect();
		if (Attacks->IsAttacking())
		{
			Attacks->StopAttack(0.15f); // interrupted: a stagger, death or a timeout (clears his armour and the queue)
		}
		Combatant->State.Cast.Close(); // a cast never stays open into the next attack
		bCastOpen = false;
		Plan.Reset();
		CurrentAction = -1;
		bRecoveringSent = false;
		if (To == EBossState::Dead)
		{
			Poise.CancelDeferredStagger();
		}
		else if (To != EBossState::Stagger && Poise.HasDeferredStagger())
		{
			// The transformation replaces a waiting stagger. Anything else shouldn't happen (the machine plays a deferred
			// stagger at the attack's end), but if it does, don't leave poise blocked.
			if (To != EBossState::Transformation)
			{
				UE_LOG(LogBossTest, Warning, TEXT("Sevarog: a deferred stagger outlived its attack; cancelled"));
			}
			Poise.CancelDeferredStagger();
		}
		break;
	default:
		break;
	}

	// Interrupted before he sent them: the souls the orb shot was about to send stay with him.
	if (To == EBossState::Stagger || To == EBossState::CastBroken || To == EBossState::Transformation || To == EBossState::Dead
		|| To == EBossState::Dormant)
	{
		Delivery->CancelScheduledSouls();
	}

	// Entering a state.
	switch (To)
	{
	case EBossState::Intro:
		StartIntro(); // woken from dormant (a plain reset starts the intro itself)
		break;
	case EBossState::Transformation:
		StartTransformation();
		break;
	case EBossState::Attack:
		StopGlide();
		GetCharacterMovement()->StopMovementImmediately(); // no glide momentum carried into the windup
		if (PendingAttack && Plan.Num() > 0)
		{
			Attacks->StartAttack(PendingAttack, Player(), PendingAttack->BlendIn, PendingAttack->bEaseBlendIn, Plan[0].ExtraHold);
			if (bPendingStepPoint)
			{
				Attacks->SetLungePoint(PendingStepPoint); // a step: where it goes was picked with it
				bPendingStepPoint = false;
			}
			StartActionEffect(CurrentAction);
			StepIndex = 0;
			Director.NoteCommitted(CurrentAction);
			Director.NoteStepStarted(CurrentAction);
			MetMoves.Add(Actions[CurrentAction].Name);
			QueueAfterStep();
			if (Actions.IsValidIndex(CurrentAction) && Actions[CurrentAction].CastBreakThreshold > 0.f)
			{
				Combatant->State.Cast.Open(Actions[CurrentAction].CastBreakThreshold);
				bCastOpen = true;
			}
		}
		PendingAttack = nullptr;
		bRecoveringSent = false;
		break;
	case EBossState::CastBroken:
	{
		StopGlide();
		UAnimSequenceBase* Clip = CastBrokenClip ? CastBrokenClip.Get() : StaggerClip.Get();
		PlayClip(Clip, Clip ? Clip->GetPlayLength() / FMath::Max(CastBrokenTime, 0.1f) : 1.f, 0.1f, 0.2f);
		break;
	}
	case EBossState::Stagger:
	{
		StopGlide();
		if (!Poise.IsStaggered())
		{
			Poise.BeginStagger(); // a deferred or forced stagger; a direct one began in the poise model already
		}
		bFinisherTaken = false;
		StunPhase = 0;
		StaggerYaw = GetActorRotation().Yaw;
		const float Length = FMath::Max(Poise.StaggerDuration, 0.1f);
		// Logs how long since his last stagger.
		const double NowS = GetWorld()->GetTimeSeconds();
		UE_LOG(LogBossTest, Log, TEXT("Sevarog: STAGGER %.1f s into the fight (%s)"), NowS - FightStartTime,
			LastStaggerTime >= 0.0 ? *FString::Printf(TEXT("%.1f s since the last"), NowS - LastStaggerTime) : TEXT("the first"));
		LastStaggerTime = NowS;
		if (HasStunClips())
		{
			PlayClip(StunStartClip, StunStartRate, 0.1f, 0.2f); // the slump; the loop and the stand-up follow (TickStagger)
		}
		else
		{
			PlayClip(StaggerClip, StaggerClip ? StaggerClip->GetPlayLength() / Length : 1.f, 0.1f, 0.25f);
		}
		break;
	}
	case EBossState::Dead:
		Attacks->StopAttack(0.1f);
		ClearCombat(); // rings and projectiles in flight die with him
		StopGlide();
		if (PlayClip(DeathClip, 1.f, 0.1f, 0.f))
		{
			// Hold the last pose instead of blending back to idle.
			if (FAnimMontageInstance* Instance = GetMesh()->GetAnimInstance()->GetActiveInstanceForMontage(ClipMontage))
			{
				Instance->bEnableAutoBlendOut = false;
			}
			// The clip ends mid-collapse: a ragdoll puts him on the floor.
			Combatant->RagdollAfter(ClipMontage ? ClipMontage->GetPlayLength() : DeathClip->GetPlayLength());
		}
		break;
	case EBossState::Posture:
	{
		StopGlide();
		PostureStartTime = GetWorld()->GetTimeSeconds();
		LastPostureTime = PostureStartTime;
		bPostureFlipped = false;
		PlayClipEased(PostureClip, 1.f, 0.5f, 0.3f, 1000);
		if (PostureSmoke)
		{
			PostureFX.Add(UGameplayStatics::SpawnEmitterAttached(PostureSmoke, GetMesh(), NAME_None, FVector::ZeroVector, FRotator::ZeroRotator,
				EAttachLocation::KeepRelativeOffset, false));
		}
		if (PostureHammerEffect)
		{
			PostureFX.Add(UGameplayStatics::SpawnEmitterAttached(PostureHammerEffect, GetMesh(), TEXT("Weapon_01"), FVector::ZeroVector,
				FRotator::ZeroRotator, EAttachLocation::SnapToTarget, false));
		}
		break;
	}
	case EBossState::Reading:
		StopGlide();
		PlayClipEased(ReadingClip, ReadingRate, 0.15f, 0.2f);
		++ReadingsPlayed;
		break;
	case EBossState::Paused:
	case EBossState::Neutral:
	case EBossState::Turn:
		StopGlide();
		break;
	default:
		break;
	}
}

void ABossCharacter::OnHitResolved(const FHitOutcome& Outcome, AActor* Attacker)
{
	if (Outcome.Result != EHitResult::Hit)
	{
		return;
	}
	if (Outcome.DamageDealt > 0.f && Attacker && Attacker == Player())
	{
		const double Now = GetWorld()->GetTimeSeconds();
		PlayerHitTimes.RemoveAll([this, Now](double T) { return Now - T > PunishWindow; });
		PlayerHitTimes.Add(Now); // counts toward Punishment Sweep's trigger
		bPlayerLandedHit = true; // for the analyzer's hit-and-run check
		const EBossState Was = States.GetState();
		if (Was != EBossState::Stagger && Was != EBossState::Dead && !Outcome.bKilled)
		{
			// The flinch: his chest tilts away from you, more for a bigger hit, carrying on from any flinch still running.
			const FVector Away = (GetActorLocation() - Attacker->GetActorLocation()).GetSafeNormal2D();
			const float Amplitude = FMath::Clamp(FlinchBase + Outcome.DamageDealt * FlinchPerDamage, FlinchMin, FlinchMax);
			const float Current = HitFlinch::Envelope(static_cast<float>(Now - FlinchStart), FlinchAmplitude, FlinchRise, FlinchFall);
			FlinchAmplitude = FMath::Max(Amplitude, Current);
			FlinchStart = Now - HitFlinch::RiseTimeFor(Current, FlinchAmplitude, FlinchRise);
			FlinchAxis = HitFlinch::AxisFor(GetMesh()->GetComponentTransform().InverseTransformVectorNoScale(Away));
		}
		// A hit ends his pause (never below its minimum) or any movement.
		const EBossState S = States.GetState();
		if (Actions.Num() > 0 && !Outcome.bKilled && Outcome.Poise == EPoiseOutcome::None)
		{
			if (S == EBossState::Neutral)
			{
				PauseLength = Director.PauseEndAfterHit(0.f, PauseLength, States.GetStateTime());
				Director.NoteBeatBroken();
			}
			else if (S == EBossState::Posture)
			{
				Director.NoteBeatBroken();
				PauseLength = PostureRouse;
				States.Complete(EBossState::Neutral, TEXT("aura broken: hit"), PauseLength + 1.f);
			}
			else if (S == EBossState::Approach || S == EBossState::Circle || S == EBossState::Reposition || S == EBossState::Turn)
			{
				Director.NoteBeatBroken();
				States.Complete(EBossState::Evaluate, TEXT("hit ends the movement"));
			}
			else if (S == EBossState::Reading)
			{
				ReadLength = FMath::Min(ReadLength, States.GetStateTime()); // hit while reading you: he answers at once
			}
		}
	}
	if (Outcome.bKilled)
	{
		Attacks->StopAttack(0.05f); // his weapon stops this frame, before anything else ticks
		States.Request(EBossState::Dead, EBossPriority::Death, TEXT("killed"));
		return;
	}
	// The stagger's timeout is its own length plus a second.
	const float StaggerTimeout = Combatant->State.Poise.StaggerDuration + 1.f;
	if (Outcome.Poise == EPoiseOutcome::Stagger)
	{
		States.Request(EBossState::Stagger, EBossPriority::Stagger, TEXT("poise broken"), StaggerTimeout);
	}
	else if (Outcome.Poise == EPoiseOutcome::DeferredStagger)
	{
		States.RequestAtSafePoint(EBossState::Stagger, EBossPriority::Stagger, TEXT("poise broken under armour"), StaggerTimeout);
	}
	else if (Outcome.bCastBroken && Attacks->GetSample().Phase < EAttackPhase::Active)
	{
		// Only before the release: the attack ticks first, so a hit landing on the frame he lets go can't break it.
		bCastOpen = false;
		BrokenExposureNow = Actions.IsValidIndex(CurrentAction) ? Actions[CurrentAction].BrokenExposure : 0.f;
		States.Request(EBossState::CastBroken, EBossPriority::Stagger, TEXT("cast broken"), CastBrokenTime + BrokenExposureNow + 1.f);
	}
	CheckTransformationTrigger();
}

UAnimMontage* ABossCharacter::PlayClipEased(UAnimSequenceBase* Clip, float Rate, float BlendIn, float BlendOut, int32 Loops)
{
	UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	if (!Anim || !Clip)
	{
		return nullptr;
	}
	GlideClip = nullptr;
	FMontageBlendSettings In(BlendIn);
	In.Blend.BlendOption = EAlphaBlendOption::HermiteCubic;
	FMontageBlendSettings Out(BlendOut);
	Out.Blend.BlendOption = EAlphaBlendOption::HermiteCubic;
	ClipMontage = Anim->PlaySlotAnimationAsDynamicMontage_WithBlendSettings(Clip, MontageSlot, In, Out, Rate, Loops);
	return ClipMontage;
}

UAnimMontage* ABossCharacter::PlayClip(UAnimSequenceBase* Clip, float Rate, float BlendIn, float BlendOut, int32 Loops)
{
	UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	if (!Anim || !Clip)
	{
		return nullptr;
	}
	GlideClip = nullptr;
	ClipMontage = Anim->PlaySlotAnimationAsDynamicMontage(Clip, MontageSlot, BlendIn, BlendOut, Rate, Loops);
	return ClipMontage;
}

ACharacter* ABossCharacter::Player() const
{
	return UGameplayStatics::GetPlayerCharacter(this, 0);
}

bool ABossCharacter::PlayerDown() const
{
	// He doesn't commit to an attack while you're knocked down or dead.
	if (const APlayerCharacter* P = Cast<APlayerCharacter>(Player()))
	{
		const EPlayerState S = P->GetActions().GetState();
		return S == EPlayerState::Knockdown || S == EPlayerState::Dead;
	}
	const UCombatantComponent* Other = Player() ? Player()->FindComponentByClass<UCombatantComponent>() : nullptr;
	return Other && Other->IsDead();
}

float ABossCharacter::EdgeDistanceToPlayer() const
{
	const ACharacter* P = Player();
	if (!P)
	{
		return TNumericLimits<float>::Max();
	}
	return FVector::Dist2D(GetActorLocation(), P->GetActorLocation())
		- GetCapsuleComponent()->GetScaledCapsuleRadius() - P->GetCapsuleComponent()->GetScaledCapsuleRadius();
}

float ABossCharacter::AngleToPlayer() const
{
	const ACharacter* P = Player();
	if (!P)
	{
		return 0.f;
	}
	const FVector To = (P->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
	return FMath::Abs(FMath::FindDeltaAngleDegrees(GetActorRotation().Yaw, To.Rotation().Yaw));
}

float ABossCharacter::PlayerAwaySpeed() const
{
	const ACharacter* P = Player();
	if (!P)
	{
		return 0.f;
	}
	const FVector Away = (P->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
	return FVector::DotProduct(P->GetVelocity() * FVector(1.f, 1.f, 0.f), Away);
}

void ABossCharacter::SeedRolls()
{
	// His move rolls, and his souls' rolls on their own stream so a volley never shifts his move picks.
	Rng.Initialize(Seed != 0 ? Seed : FMath::Rand());
	VolleyRng.Initialize(Rng.GetInitialSeed() * 31 + 7);
	UE_LOG(LogBossTest, Log, TEXT("Sevarog: seed %d"), Rng.GetInitialSeed());
}

#if WITH_EDITOR
void ABossCharacter::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
	Super::PostEditChangeProperty(Event);
	if (!HasActorBegunPlay())
	{
		return;
	}
	// His movement, pauses, 60% line and the darkening's look are copied when play starts; copy them again.
	ApplyScale();
	ApplyPhaseValues(Phase);
	Director.SetPauses(CommitPause, Phase == 2 ? PhaseTwoBreather : Breather);
	if (Phase == 1)
	{
		Combatant->State.Health.Floor = PhaseTransitionHealth();
	}
	ApplyDarkeningLook();
}
#endif

void ABossCharacter::SetExposed(bool bOn)
{
	if (bOn == bExposed)
	{
		return;
	}
	bExposed = bOn;
	Combatant->State.PoiseDamageScale = bOn ? ExposurePoiseScale : 1.f;
	if (bOn && ExposureEffect)
	{
		ExposureFX = SpawnAttached(ExposureEffect, TEXT("spine_03"));
	}
	else if (!bOn && IsValid(ExposureFX))
	{
		ExposureFX->Deactivate(); // it fades and removes itself
		ExposureFX = nullptr;
	}
	UE_LOG(LogBossTest, Log, TEXT("Sevarog: %s"), bOn ? TEXT("exposed") : TEXT("no longer exposed"));
}
