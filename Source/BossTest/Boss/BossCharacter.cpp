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
#include "Boss/BossBrain.h"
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
	constexpr float FacingTolerance = 20.f; // degrees: close enough to stop turning in place

	const TCHAR* DistanceBand(float EdgeCm)
	{
		return EdgeCm <= 250.f ? TEXT("close") : EdgeCm <= 600.f ? TEXT("medium") : EdgeCm <= 1000.f ? TEXT("far") : TEXT("extreme");
	}

	const TCHAR* AngleBand(float Degrees)
	{
		return Degrees <= 45.f ? TEXT("front") : Degrees <= 90.f ? TEXT("side") : Degrees <= 135.f ? TEXT("rear quarter") : TEXT("behind");
	}

	const TCHAR* ArmorName(EArmor Armor)
	{
		return Armor == EArmor::Full ? TEXT("full") : Armor == EArmor::Windup ? TEXT("windup") : TEXT("none");
	}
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
	Combatant->PoiseThreshold = 1100.f;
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
	FinisherGlow->SetAttenuationRadius(140.f);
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

float ABossCharacter::SwingRange() const
{
	// Uses the attack's own range.
	return ExecutionersSwing && ExecutionersSwing->Range > 0.f ? ExecutionersSwing->Range : 430.f;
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

	if (!ExecutionersSwing || !IntroClip || !StaggerClip || !DeathClip || !GlideForward)
	{
		UE_LOG(LogBossTest, Error, TEXT("%s is missing its attack or clips; set them on BP_Sevarog (Docs/tools/setup_boss.py)"), *GetName());
	}

	Combatant->OnHitResolved.AddUObject(this, &ABossCharacter::OnHitResolved);

	// His actions. A sequence chains its steps inside the attack component; a waiting stagger stops the chain.
	Rng.Initialize(Seed != 0 ? Seed : FMath::Rand());
	VolleyRng.Initialize(Rng.GetInitialSeed() * 31 + 7);
	UE_LOG(LogBossTest, Log, TEXT("Sevarog: seed %d"), Rng.GetInitialSeed());
	Delivery->AddTickPrerequisiteComponent(Attacks); // a ring sees this frame's sweep results before it checks
	PhaseOneActions = Actions;
	PhaseOneCombos = Combos;
	InitDirector();
	Analyzer.Init(FAnalyzerTuning());
	Attacks->CanContinue = [this]() { return CanContinuePlan(); };
	Attacks->ChooseNext = [this](float& OutExtraHold, float& OutChainAt) { return ChooseChain(OutExtraHold, OutChainAt); };
	Attacks->OnStepStarted.AddUObject(this, &ABossCharacter::OnStepStarted);
	Attacks->OnSweepResolved.AddUObject(this, &ABossCharacter::OnOwnSweep);
	if (Actions.Num() == 0)
	{
		UE_LOG(LogBossTest, Warning, TEXT("%s has no actions: Executioner's Swing only (Docs/tools/setup_boss.py fills them)"), *GetName());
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
	IntroLength = IntroClip ? IntroClip->GetPlayLength() : 0.5f;

	ApplyPhaseValues(1);
	Combatant->State.Health.Floor = PhaseTransitionHealth;
	ApplyDarkeningLook();

	// He waits, dormant, until the encounter wakes him.
	States.ResetDormant();
	EnterDormant();
}

void ABossCharacter::StartIntro()
{
	// Nobody can be hurt during the intro.
	Combatant->State.bImmune = true;
	PlayClip(IntroClip, IntroRate, 0.2f, 0.4f);
	UE_LOG(LogBossTest, Log, TEXT("Sevarog: intro (%.2f s)"), IntroLength / IntroRate);
}

void ABossCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// The state clock steps the same way as the attack clock, so on a slow frame rate both stretch together and an
	// attack never outlives its own timeout.
	States.Tick(ClampAttackStep(DeltaSeconds));

	// His attack component ticks after the player's, so hits landing on the same frame always resolve the same way.
	// The player can spawn after him, so this is set up once the player exists.
	if (!bTickOrdered)
	{
		if (const ACharacter* P = Player())
		{
			if (UAttackComponent* PlayerAttacks = P->FindComponentByClass<UAttackComponent>())
			{
				Attacks->AddTickPrerequisiteComponent(PlayerAttacks);
				bTickOrdered = true;
			}
		}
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
		if (States.GetStateTime() >= (Actions.Num() > 0 ? PauseLength : NeutralBeat))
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
		FinisherGlow->SetIntensity(FinisherGlowIntensity * GlowAlpha);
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
	StrainAngleNow = bHolding ? HitFlinch::HoldStrain(static_cast<float>(WorldNow - HoldStart), HoldLean, HoldLeanTime, HoldTremble)
		: FMath::FInterpTo(StrainAngleNow, 0.f, GetWorld()->GetDeltaSeconds(), 20.f);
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

void ABossCharacter::TickStagger(float DeltaSeconds)
{
	// The poise model owns how long the stagger lasts; the state's timeout is only a backup.
	const FPoiseModel& Poise = Combatant->State.Poise;
	if (!Poise.IsStaggered())
	{
		if (bTransformPending)
		{
			States.Complete(EBossState::Transformation, TEXT("stagger over: transforming"), TransformationScript.Length + 1.f);
			return;
		}
		// Then the usual short pause, as after an attack: he never acts on the frame he stands up.
		PauseLength = Actions.Num() > 0 ? CommitPause : NeutralBeat;
		States.Complete(EBossState::Neutral, TEXT("stagger over"), PauseLength + 1.f);
		return;
	}
	const float T = Poise.StaggerElapsed();
	// While he slumps he turns toward the player, up to a limit, so a sideways dodge doesn't put the finisher out of reach.
	const ACharacter* P = Player();
	if (P && !bFinisherTaken && T < StaggerTurnTime)
	{
		const float Want = (P->GetActorLocation() - GetActorLocation()).GetSafeNormal2D().Rotation().Yaw;
		const float Goal = StaggerYaw + FMath::Clamp(FMath::FindDeltaAngleDegrees(StaggerYaw, Want), -StaggerTurnLimit, StaggerTurnLimit);
		const float Max = StaggerTurnLimit / FMath::Max(StaggerTurnTime, 0.01f) * DeltaSeconds;
		const float Yaw = GetActorRotation().Yaw;
		SetActorRotation(FRotator(0.f, Yaw + FMath::Clamp(FMath::FindDeltaAngleDegrees(Yaw, Goal), -Max, Max), 0.f));
	}
	if (!HasStunClips())
	{
		return;
	}
	// The slump, the loop, then the stand-up timed to end with the stagger.
	if (StunPhase == 0 && T >= StunStartTo / FMath::Max(StunStartRate, 0.01f))
	{
		PlayClip(StunLoopClip, 1.f, 0.15f, 0.2f, 1000);
		StunPhase = 1;
	}
	if (StunPhase < 2 && Poise.StaggerRemaining() <= StunEndClip->GetPlayLength() / FMath::Max(StunEndRate, 0.01f))
	{
		PlayClipEased(StunEndClip, StunEndRate, 0.2f, 0.25f);
		StunPhase = 2;
	}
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

bool ABossCharacter::TryPosture()
{
	if (!PostureClip || !Player() || Phase == 2) // phase two never stops to show off
	{
		return false;
	}
	const double NowS = GetWorld()->GetTimeSeconds();
	HitsOnPlayerTimes.RemoveAll([this, NowS](double T) { return NowS - T > PostureHitWindow; });
	FPostureInputs In;
	In.RecentHitsOnPlayer = HitsOnPlayerTimes.Num();
	In.bRecentKnockdown = NowS - LastKnockdownOnPlayer <= PostureHitWindow;
	In.SinceLastPosture = static_cast<float>(NowS - LastPostureTime);
	In.Band = Director.GetBand();
	In.Angle = Director.GetAngleBand();
	In.bPursuit = Director.PursuitActive();
	In.SincePlayerAttack = static_cast<float>(NowS - LastPlayerAttackTime);
	In.Roll = Rng.FRand();
	FPostureRules Rules;
	Rules.HitsNeeded = PostureRules.HitsNeeded;
	Rules.Cooldown = PostureRules.Cooldown;
	Rules.QuietFor = PostureRules.QuietFor;
	Rules.Chance = PostureRules.Chance;
	if (!ShouldPosture(In, Rules))
	{
		return false;
	}
	PostureLength = Rng.FRandRange(PostureMin, PostureMax);
	PostureSign = Rng.FRand() < 0.5f ? -1 : 1;
	return States.Complete(EBossState::Posture, FString::Printf(TEXT("aura: %d hits in %.0f s%s"), In.RecentHitsOnPlayer, PostureHitWindow,
		In.bRecentKnockdown ? TEXT(", a knockdown") : TEXT("")), PostureLength + 1.3f);
}

void ABossCharacter::ForcePosture()
{
	PostureLength = Rng.FRandRange(PostureMin, PostureMax);
	PostureSign = Rng.FRand() < 0.5f ? -1 : 1;
	States.Request(EBossState::Posture, EBossPriority::Scripted, TEXT("forced aura"), PostureLength + 1.3f);
}

void ABossCharacter::TickPosture(float DeltaSeconds)
{
	const ACharacter* P = Player();
	const double NowS = GetWorld()->GetTimeSeconds();
	const EBossAngleBand Angle = Director.GetAngleBand();
	const bool bNearEnough = Director.GetBand() == EBossBand::Close || Director.GetBand() == EBossBand::Medium;
	const TCHAR* End = nullptr;
	if (!P || PlayerDown())
	{
		End = TEXT("no player");
	}
	else if (Director.GetBand() == EBossBand::Close)
	{
		End = TEXT("you came close");
	}
	else if (LastPlayerAttackStart > PostureStartTime && bNearEnough && NowS - LastPlayerAttackStart >= 0.25)
	{
		End = TEXT("you attacked"); // seen a moment late, so attacking him mid-circle can't land for free
	}
	else if (LastPlayerHealStart > PostureStartTime && NowS - LastPlayerHealStart >= 0.25)
	{
		End = TEXT("you healed");
	}
	else if (Angle == EBossAngleBand::RearQuarter || Angle == EBossAngleBand::Behind)
	{
		End = TEXT("you got round him");
	}
	else if (Director.PursuitActive())
	{
		End = TEXT("you ran");
	}
	else if (States.GetStateTime() >= PostureLength)
	{
		End = TEXT("done");
	}
	if (!End)
	{
		// A slow circle around you, watching rather than tracking. At the arena's edge he turns back once; a second time ends it.
		const FVector Centre = GetArenaCentre();
		FVector Dir = CircleDirection(GetActorLocation(), P->GetActorLocation(), PostureSign);
		if (LeavesArena(GetActorLocation(), Dir, PostureSpeed, 0.5f, Centre, ArenaRadius))
		{
			if (bPostureFlipped)
			{
				End = TEXT("the edge");
			}
			else
			{
				bPostureFlipped = true;
				PostureSign = -PostureSign;
				Dir = -Dir;
			}
		}
		if (!End)
		{
			GetCharacterMovement()->MaxWalkSpeed = PostureSpeed;
			AddMovementInput(Dir, 1.f); // no glide clip: the aura clip stays on the slot
			const FVector To = (P->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
			if (!To.IsNearlyZero())
			{
				SetActorRotation(FRotator(0.f, TrackingYawStep(GetActorRotation().Yaw, To.Rotation().Yaw, PostureTurnRate, DeltaSeconds), 0.f));
			}
			return;
		}
	}
	// Snapping out of it uses his normal pause (he turns at full speed during it), then he decides.
	PauseLength = PostureRouse;
	States.Complete(EBossState::Neutral, FString::Printf(TEXT("aura ended: %s"), End), PauseLength + 1.f);
}

void ABossCharacter::EndPostureEffects()
{
	for (UParticleSystemComponent* FX : PostureFX)
	{
		if (FX)
		{
			FX->Deactivate();
		}
	}
	PostureFX.Reset();
	UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	if (Anim && ClipMontage && Anim->Montage_IsActive(ClipMontage))
	{
		FMontageBlendSettings Out(PostureRouse);
		Out.Blend.BlendOption = EAlphaBlendOption::HermiteCubic;
		Anim->Montage_StopWithBlendSettings(Out, ClipMontage); // back to his combat idle
	}
	ClipMontage = nullptr;
}

float ABossCharacter::FinisherWindowEnd() const
{
	if (!HasStunClips())
	{
		return FinisherUntil;
	}
	// The stand-up is timed to end with the stagger (TickStagger), so it starts this long before the end.
	const FPoiseModel& Poise = Combatant->State.Poise;
	const float Length = Poise.IsStaggered() ? Poise.StaggerElapsed() + Poise.StaggerRemaining() : Poise.StaggerDuration;
	const float StandUp = StunEndClip->GetPlayLength() / FMath::Max(StunEndRate, 0.01f);
	return FMath::Min(FinisherUntil, Length - StandUp);
}

bool ABossCharacter::CanBeFinishedBy(const AActor* Who) const
{
	const ACharacter* C = Cast<ACharacter>(Who);
	if (!C || bFinisherTaken || States.GetState() != EBossState::Stagger || Combatant->IsDead())
	{
		return false; // one per stagger; a cast-broken flinch is not a stagger
	}
	const float T = Combatant->State.Poise.StaggerElapsed();
	if (T < FinisherFrom || T > FinisherWindowEnd())
	{
		return false;
	}
	const FVector To = C->GetActorLocation() - GetActorLocation();
	const float Dot = FVector::DotProduct(GetActorForwardVector().GetSafeNormal2D(), To.GetSafeNormal2D());
	const float Angle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Dot, -1.f, 1.f)));
	const float Edge = To.Size2D() - GetCapsuleComponent()->GetScaledCapsuleRadius() - C->GetCapsuleComponent()->GetScaledCapsuleRadius();
	return Angle <= FinisherArc && Edge <= FinisherReach;
}

bool ABossCharacter::BeginFinisher(const AActor* Who)
{
	if (!CanBeFinishedBy(Who))
	{
		return false;
	}
	bFinisherTaken = true;
	// He stands up at the same moment wherever in the window the finisher started, so a late one can't buy extra time,
	// and never sooner than the stagger would have ended anyway.
	const FPoiseModel& Poise = Combatant->State.Poise;
	const float Length = FMath::Max(FinisherStaggerLength, Poise.StaggerElapsed() + Poise.StaggerRemaining());
	Combatant->State.Poise.SetStaggerLength(Length);
	States.SetTimeout(Length + 1.f);
	UE_LOG(LogBossTest, Log, TEXT("Sevarog: FINISHER at %.2f s into the stagger"), Combatant->State.Poise.StaggerElapsed());
	return true;
}

FTransform ABossCharacter::FinisherSpot(const AActor* Who) const
{
	const FVector Forward = GetActorForwardVector().GetSafeNormal2D();
	FVector Spot = GetActorLocation() + Forward * FinisherStandOff;
	Spot.Z = Who ? Who->GetActorLocation().Z : Spot.Z;
	return FTransform((-Forward).Rotation(), Spot);
}

float ABossCharacter::GetFinisherGlow() const
{
	return GlowAlpha;
}

void ABossCharacter::Evaluate()
{
	// Decides once, then the chosen state runs until it ends.
	if (!bAIEnabled)
	{
		States.Request(EBossState::Paused, EBossPriority::Decision, TEXT("AI off"));
		return;
	}
	if (!Player() || PlayerIsDead())
	{
		// Nobody left to fight: he waits, facing where you fell.
		PauseLength = NeutralBeat;
		States.Request(EBossState::Neutral, EBossPriority::Decision, Player() ? TEXT("player dead") : TEXT("no player"), NeutralBeat + 1.f);
		return;
	}
	if (Actions.Num() > 0)
	{
		TrySoulVolley(false); // his souls go on their own; his body still decides what to do
		const FBossDecision D = Director.Decide(Perception(true), Rng);
		LastWhy = D.Why;
		// A circle picked again after a band change keeps its direction and remaining time, so standing on an edge can't
		// reroll it. Any other pick starts fresh.
		if (bKeepCircle && D.Move == EBossMove::Circle && CircleLeft > 0.1f)
		{
			MoveLength = CircleLeft;
		}
		else
		{
			CircleSign = D.CircleSign;
			MoveLength = D.Duration;
			bCircleFlipped = false;
		}
		bKeepCircle = false;
		CurrentMove = D.Move;
		ProgressFrom = GetActorLocation();
		ProgressTime = 0.f;
		switch (D.Move)
		{
		case EBossMove::Attack:
			if (D.bReadingBeat && ReadingClip && Phase == 1) // phase two doesn't pause to show he noticed
			{
				// A habit drove this pick: he shows he noticed, then plays it (TickReading).
				ReadAction = D.Action;
				ReadWhy = D.Why;
				ReadLength = ReadingLength;
				States.Request(EBossState::Reading, EBossPriority::Decision, FString::Printf(TEXT("reading you (%s): %s"), HabitName(D.Habit), *D.Why),
					ReadingLength + 1.f);
				break;
			}
			StartAction(D.Action, D.Why, EBossPriority::CommittedAttack, -1, -1, true);
			break;
		case EBossMove::Turn:
			States.Request(EBossState::Turn, EBossPriority::Decision, D.Why);
			break;
		case EBossMove::Approach:
			States.Request(EBossState::Approach, EBossPriority::Decision, D.Why, MoveLength + 1.f);
			break;
		case EBossMove::Circle:
			States.Request(EBossState::Circle, EBossPriority::Decision, D.Why, MoveLength + 1.f);
			break;
		case EBossMove::Reposition:
			States.Request(EBossState::Reposition, EBossPriority::Decision, D.Why, MoveLength + 1.f);
			break;
		default:
			PauseLength = FMath::Max(D.Duration, 0.25f);
			States.Request(EBossState::Neutral, EBossPriority::Decision, D.Why, PauseLength + 1.f);
			break;
		}
		return;
	}
	FBossPlaceholderTuning Tuning;
	Tuning.SwingRange = SwingRange();
	switch (ChoosePlaceholderAction(EdgeDistanceToPlayer(), AngleToPlayer(), PlayerDown(), Tuning))
	{
	case EBossChoice::Wait:
		States.Request(EBossState::Neutral, EBossPriority::Decision, TEXT("player down: waiting"), NeutralBeat + 1.f);
		break;
	case EBossChoice::Turn:
		States.Request(EBossState::Turn, EBossPriority::Decision, TEXT("player outside his front and sides"));
		break;
	case EBossChoice::Swing:
		StartSwing(TEXT("in range"));
		break;
	case EBossChoice::Approach:
		States.Request(EBossState::Approach, EBossPriority::Decision, TEXT("closing in"), ApproachTime + 1.f);
		break;
	}
}

void ABossCharacter::StartSwing(const FString& Reason)
{
	if (!ExecutionersSwing)
	{
		States.Request(EBossState::Neutral, EBossPriority::Decision, TEXT("no attack asset"), NeutralBeat + 1.f);
		return;
	}
	// The attack starts in OnStateChanged, once the machine accepts it (a one-step plan).
	PendingAttack = ExecutionersSwing;
	Plan.Reset();
	FPlannedStep& Only = Plan.AddDefaulted_GetRef();
	Only.Attack = ExecutionersSwing;
	Only.bFirstOfAction = true;
	const float Timeout = ExecutionersSwing->GetTiming().Total() + 1.f;
	if (!States.Request(EBossState::Attack, EBossPriority::CommittedAttack, TEXT("Executioner's Swing: ") + Reason, Timeout))
	{
		PendingAttack = nullptr;
		Plan.Reset();
	}
}

void ABossCharacter::TickApproach(float DeltaSeconds)
{
	ACharacter* P = Player();
	if (!P || PlayerDown())
	{
		States.Complete(EBossState::Evaluate, TEXT("player gone or down"));
		return;
	}
	if (Actions.Num() == 0 && EdgeDistanceToPlayer() <= SwingRange() && AngleToPlayer() <= 90.f)
	{
		StartSwing(TEXT("reached range"));
		return;
	}
	const float Limit = Actions.Num() > 0 ? MoveLength : ApproachTime;
	if (States.GetStateTime() >= Limit)
	{
		States.Complete(EBossState::Evaluate, TEXT("approach ran out"));
		return;
	}
	// He heads to where you'll be a moment from now, never past the arena's edge. No leading while you dodge, so a dodge
	// can't drag him around.
	const FVector Centre = GetArenaCentre();
	FVector Aim = ClampToArena(InterceptPoint(P->GetActorLocation(), UCombatantComponent::LeadVelocityOf(P), 0.45f, 300.f), Centre, ArenaRadius);
	const FVector Dir = (Aim - GetActorLocation()).GetSafeNormal2D();
	FaceTarget(DeltaSeconds);
	// Chasing a runner fast; a slow stalk at mid range while you hold your ground; otherwise his normal glide, so backing
	// away from his stalk can't open the gap for free.
	const bool bStalk = Director.GetBand() == EBossBand::Medium && GetWorld()->GetTimeSeconds() - LastPlayerAttackTime > 2.0
		&& PlayerAwaySpeed() < StalkSpeed;
	SteerAndGlide(Dir, Director.PursuitActive() ? LivePursuitSpeed : bStalk ? StalkSpeed : LiveGlideSpeed, DeltaSeconds);
	CheckProgress(DeltaSeconds, EBossMove::Approach);
}

void ABossCharacter::TickMovement(float DeltaSeconds)
{
	ACharacter* P = Player();
	if (!P || PlayerDown())
	{
		States.Complete(EBossState::Evaluate, TEXT("player gone or down"));
		return;
	}
	if (States.GetStateTime() >= MoveLength)
	{
		States.Complete(EBossState::Evaluate, TEXT("movement over"));
		return;
	}
	const FVector Centre = GetArenaCentre();
	const FVector Self = GetActorLocation();
	FaceTarget(DeltaSeconds);
	if (States.GetState() == EBossState::Circle)
	{
		// Around you. At the edge he turns back once; a second time ends it.
		FVector Dir = CircleDirection(Self, P->GetActorLocation(), CircleSign);
		if (LeavesArena(Self, Dir, LiveCircleSpeed, 0.5f, Centre, ArenaRadius))
		{
			if (bCircleFlipped)
			{
				Director.NoteNoProgress(EBossMove::Circle);
				States.Complete(EBossState::Evaluate, TEXT("circled into the edge twice"));
				return;
			}
			bCircleFlipped = true;
			CircleSign = -CircleSign;
			Dir = -Dir;
		}
		SteerAndGlide(Dir, LiveCircleSpeed, DeltaSeconds);
		CheckProgress(DeltaSeconds, EBossMove::Circle);
	}
	else
	{
		// Backing off, sliding along the edge instead of into it.
		const FVector Away = (Self - P->GetActorLocation()).GetSafeNormal2D();
		SteerAndGlide(SlideAlongWall(Self, Away, Centre, ArenaRadius), RepositionSpeed, DeltaSeconds);
		CheckProgress(DeltaSeconds, EBossMove::Reposition);
	}
}

void ABossCharacter::SteerAndGlide(const FVector& Dir, float Speed, float DeltaSeconds)
{
	GetCharacterMovement()->MaxWalkSpeed = Speed;
	AddMovementInput(Dir, 1.f);
	PlayGlideClip(Dir);
}

bool ABossCharacter::CheckProgress(float DeltaSeconds, EBossMove Move)
{
	// A movement that barely gets anywhere (pinned at the wall, blocked by you) ends and sits out the next pick.
	ProgressTime += DeltaSeconds;
	if (ProgressTime < 0.4f)
	{
		return true;
	}
	const bool bMoved = FVector::Dist2D(GetActorLocation(), ProgressFrom) >= 30.f;
	ProgressFrom = GetActorLocation();
	ProgressTime = 0.f;
	if (!bMoved)
	{
		Director.NoteNoProgress(Move);
		States.Complete(EBossState::Evaluate, TEXT("no progress"));
	}
	return bMoved;
}

void ABossCharacter::TickTurn(float DeltaSeconds)
{
	FaceTarget(DeltaSeconds);
	if (!Player() || AngleToPlayer() <= FacingTolerance)
	{
		States.Complete(EBossState::Evaluate, TEXT("facing you"));
	}
}

void ABossCharacter::SampleSwing()
{
	const UAttackDefinition* Def = Attacks->GetCurrent();
	const ACharacter* P = Player();
	if (!Def || !P || Def->SocketStart.IsNone())
	{
		return; // only steps with a weapon sweep
	}
	if (Attacks->GetInstanceId() != Swing.Instance)
	{
		FlushSwing();
		Swing = FSwingRecord();
		Swing.Instance = Attacks->GetInstanceId();
		Swing.Step = Def->GetName();
		Swing.Action = Actions.IsValidIndex(CurrentAction) ? Actions[CurrentAction].Name.ToString() : FString(TEXT("?"));
		Swing.EdgeAtWindup = EdgeDistanceToPlayer();
		const FVector Away = (P->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
		Swing.RadialSpeed = FVector::DotProduct(P->GetVelocity(), Away);
	}
	const FAttackSample Sample = Attacks->GetSample();
	if (Sample.Phase == EAttackPhase::Active)
	{
		if (Swing.EdgeAtActive < 0.f)
		{
			Swing.EdgeAtActive = EdgeDistanceToPlayer();
		}
		const UCapsuleComponent* Cap = P->GetCapsuleComponent();
		const FVector Up(0.f, 0.f, FMath::Max(0.f, Cap->GetScaledCapsuleHalfHeight() - Cap->GetScaledCapsuleRadius()));
		FVector OnHammer, OnYou;
		FMath::SegmentDistToSegmentSafe(GetMesh()->GetSocketLocation(Def->SocketStart), GetMesh()->GetSocketLocation(Def->SocketEnd),
			P->GetActorLocation() - Up, P->GetActorLocation() + Up, OnHammer, OnYou);
		Swing.ClosestGap = FMath::Min(Swing.ClosestGap, FMath::Max(0.f, FVector::Dist(OnHammer, OnYou) - Cap->GetScaledCapsuleRadius() - Def->Radius));
	}
	if (const APlayerCharacter* PC = Cast<APlayerCharacter>(P))
	{
		Swing.bDodged |= PC->GetActions().GetState() == EPlayerState::Dodging;
		Swing.bGuarded |= PC->GetActions().IsGuardActive();
	}
}

void ABossCharacter::FlushSwing()
{
	if (Swing.Instance == 0)
	{
		return;
	}
	// A whiff where you didn't dodge or guard and the hammer fell short is his miss; a gap that grew because you walked
	// away is your spacing.
	UE_LOG(LogBossTest, Log, TEXT("Sevarog SWING %s / %s: %.0f cm at windup (you %+.0f cm/s), %.0f at active, hammer closest %.0f cm, %s%s%s"),
		*Swing.Action, *Swing.Step, Swing.EdgeAtWindup, Swing.RadialSpeed, Swing.EdgeAtActive, Swing.ClosestGap < 1e8f ? Swing.ClosestGap : -1.f,
		Swing.Outcome.IsEmpty() ? TEXT("WHIFF") : *Swing.Outcome, Swing.bDodged ? TEXT(", you dodged") : TEXT(""), Swing.bGuarded ? TEXT(", you guarded") : TEXT(""));
	Swing = FSwingRecord();
}

void ABossCharacter::TickAttack()
{
	SampleSwing();
	if (!Attacks->IsAttacking())
	{
		// The short pause, or the longer breather after every second action.
		PauseLength = Actions.Num() > 0 ? Director.PauseAfterAttack() : NeutralBeat;
		CurrentMove = EBossMove::Wait;
		if (Actions.Num() > 0 && PauseLength >= 0.5f && TryPosture())
		{
			return; // the breather became the aura circle
		}
		States.Complete(EBossState::Neutral, PauseLength < 0.5f ? TEXT("pause") : TEXT("breather"), PauseLength + 1.f);
		return;
	}
	// A swing that presses in: until its lunge starts, he glides toward you at his glide speed whenever you're beyond its
	// lunge's stop distance plus a little (counting the slide it takes him to stop), so walking away from the windup
	// doesn't take you out of reach. Up close he stays put and the lunge does the rest. Planted swings never move here:
	// those you can outrun. The slide counts how fast he's closing on you, not his own speed, or a runner would make him
	// stop early.
	const float Closing = Player() ? FVector::DotProduct(GetVelocity(), (Player()->GetActorLocation() - GetActorLocation()).GetSafeNormal2D()) - PlayerAwaySpeed() : 0.f;
	const float Slide = FMath::Square(FMath::Max(0.f, Closing)) / (2.f * FMath::Max(LiveGlideAcceleration, 1.f));
	if (const UAttackDefinition* Pressing = Attacks->GetCurrent(); Pressing && Pressing->bPressesIn && Attacks->IsBeforeLunge() && Player() && !PlayerDown()
		&& EdgeDistanceToPlayer() - Slide > Pressing->LungeStopDistance + PressSlack)
	{
		GetCharacterMovement()->MaxWalkSpeed = LiveGlideSpeed;
		AddMovementInput((Player()->GetActorLocation() - GetActorLocation()).GetSafeNormal2D(), 1.f); // no glide clip: the swing owns the slot
	}
	if (Attacks->GetSample().Phase == EAttackPhase::Active)
	{
		LastOwnHitTime = GetWorld()->GetTimeSeconds(); // a soul never lands right after this
	}
	// A cast can only be broken during its windup, or the first part of it.
	const float CastUntil = Actions.IsValidIndex(CurrentAction) ? Actions[CurrentAction].CastBreakUntil : 0.f;
	if (bCastOpen && (Attacks->GetSample().Phase >= EAttackPhase::Active || (CastUntil > 0.f && Attacks->GetElapsed() >= CastUntil)))
	{
		Combatant->State.Cast.Close();
		bCastOpen = false;
	}
	// Recovery is the safe point: a stagger deferred by his armour starts here.
	if (!bRecoveringSent && Attacks->GetSample().Phase >= EAttackPhase::Recovery)
	{
		bRecoveringSent = true;
		States.SetAttackRecovering(true);
	}
}

void ABossCharacter::FaceTarget(float DeltaSeconds)
{
	const ACharacter* P = Player();
	if (!P)
	{
		return;
	}
	const FVector To = (P->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
	if (!To.IsNearlyZero())
	{
		SetActorRotation(FRotator(0.f, TrackingYawStep(GetActorRotation().Yaw, To.Rotation().Yaw, LiveTurnRate, DeltaSeconds), 0.f));
	}
}

void ABossCharacter::PlayGlideClip(const FVector& Dir)
{
	// He hovers, so his jog clips are glide poses: pick the one matching his movement compared to his facing. The angle
	// has some slack at the diagonals so he doesn't pop between strafe and forward.
	const float Angle = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(Dir, GetActorRightVector()), FVector::DotProduct(Dir, GetActorForwardVector())));
	auto InBand = [Angle](float Centre, float Half) { return FMath::Abs(FMath::FindDeltaAngleDegrees(Centre, Angle)) <= Half; };
	const bool bKeep = (GlideClip == GlideForward && InBand(0.f, 55.f)) || (GlideClip == GlideRight && InBand(90.f, 55.f))
		|| (GlideClip == GlideBack && InBand(180.f, 55.f)) || (GlideClip == GlideLeft && InBand(-90.f, 55.f));
	UAnimSequenceBase* Wanted = bKeep ? GlideClip.Get() : InBand(0.f, 45.f) ? GlideForward.Get() : InBand(90.f, 45.f) ? GlideRight.Get()
		: InBand(-90.f, 45.f) ? GlideLeft.Get() : GlideBack.Get();
	const UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	const bool bPlaying = Anim && ClipMontage && Anim->Montage_IsActive(ClipMontage);
	if (Wanted && (GlideClip != Wanted || !bPlaying))
	{
		PlayClip(Wanted, 1.f, 0.3f, 0.3f, 1000);
		GlideClip = Wanted;
	}
}

void ABossCharacter::StopGlide()
{
	if (!GlideClip)
	{
		return;
	}
	UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	if (Anim && ClipMontage && Anim->Montage_IsActive(ClipMontage))
	{
		Anim->Montage_Stop(0.3f, ClipMontage);
	}
	GlideClip = nullptr;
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
		CurrentCombo = -1;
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
			Director.NoteCommitted(CurrentAction, CurrentCombo);
			Director.NoteStepStarted(CurrentAction);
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

void ABossCharacter::InitDirector()
{
	// The director sees each action by its index in Actions, and each combo by its index in Combos (names resolved).
	auto IndexOf = [this](FName Name) { return Actions.IndexOfByPredicate([Name](const FBossAction& A) { return A.Name == Name; }); };
	TArray<FBossOption> Options;
	for (int32 i = 0; i < Actions.Num(); ++i)
	{
		const FBossAction& A = Actions[i];
		FBossOption& O = Options.AddDefaulted_GetRef();
		O.Id = i;
		O.MinRange = A.MinRange;
		O.MaxRange = A.MaxRange;
		O.Angle = static_cast<EBossAngleRule>(A.Angle);
		O.RearWeight = A.RearWeight;
		O.Weights = { A.Weights.Close, A.Weights.Medium, A.Weights.Far, A.Weights.Extreme };
		O.Cooldown = A.Cooldown;
		O.bNeedsPunishTrigger = A.bNeedsPunishTrigger;
		O.Habits = A.Counters.Mask();
		O.bIsStep = A.bIsStep;
		O.Majors = FMath::Max(1, A.Majors);
		// The soonest any version's first step goes active, and whether it's the souls' cast.
		O.FirstHit = -1.f;
		for (const FBossActionVariant& V : A.Variants)
		{
			if (V.Steps.Num() > 0 && V.Steps[0])
			{
				const float W = V.Steps[0]->GetTiming().Windup;
				O.FirstHit = O.FirstHit < 0.f ? W : FMath::Min(O.FirstHit, W);
			}
			for (const UAttackDefinition* Step : V.Steps)
			{
				O.bSummonsSouls |= Step && Step->Delivery == EAttackDelivery::Souls;
			}
		}
		O.FirstHit = FMath::Max(0.f, O.FirstHit);
		for (int32 l = 0; l < A.Chains.Num(); ++l)
		{
			const FBossChainLink& L = A.Chains[l];
			const int32 To = IndexOf(L.Action);
			if (To == INDEX_NONE)
			{
				UE_LOG(LogBossTest, Error, TEXT("%s: %s's string names an action he doesn't have: %s"), *GetName(), *A.Name.ToString(), *L.Action.ToString());
				continue;
			}
			O.Chains.Add({ To, L.Weight, l });
		}
	}
	TArray<FBossComboOption> ComboOptions;
	ComboNames.Reset();
	for (int32 c = 0; c < Combos.Num(); ++c)
	{
		const FBossCombo& Combo = Combos[c];
		FBossComboOption C;
		C.Id = c;
		C.Opener = IndexOf(Combo.Opener);
		C.Weight = Combo.Weight;
		C.Cooldown = Combo.Cooldown;
		C.bNeedsFreshBeat = Combo.bNeedsFreshBeat;
		C.bNeedsSeen = Combo.bNeedsSeen;
		C.Majors = Combo.Majors;
		C.Habits = Combo.Counters.Mask();
		bool bResolved = C.Opener != INDEX_NONE;
		for (const FBossComboLink& Link : Combo.FollowUps)
		{
			const int32 F = IndexOf(Link.Action);
			bResolved &= F != INDEX_NONE;
			C.FollowUps.Add(F);
		}
		ComboNames.Add(Combo.Name);
		if (bResolved)
		{
			ComboOptions.Add(MoveTemp(C));
		}
		else
		{
			UE_LOG(LogBossTest, Error, TEXT("%s: combo %s names an action he doesn't have"), *GetName(), *Combo.Name.ToString());
		}
	}
	FBossDirectorTuning Tuning;
	Tuning.CommitPause = CommitPause;
	Tuning.Breather = Breather;
	Tuning.StopShare = ComboStopShare;
	// Phase one's strings are short and only use moves you've already seen.
	Tuning.ChainChances = PhaseOneChainChances;
	Tuning.bChainOnlySeen = true;
	Tuning.SummonAfterLow = SoulRecastDelay;
	if (Phase == 2)
	{
		Tuning.ApproachWeights = { 0.f, 0.6f, 0.8f, 1.0f }; // section 10's phase-two approach row
		// Ruthless (step 9d): strings that go on, a short rest only after a few moves, little circling, no backing off.
		Tuning.CircleWeights = { 0.2f, 0.3f, 0.2f, 0.f };
		Tuning.RepositionWeights = { 0.f, 0.f, 0.f, 0.f };
		Tuning.MustAttackAfter = PhaseTwoMustAttackAfter;
		Tuning.Breather = PhaseTwoBreather;
		Tuning.MajorsBeforeBreather = FMath::Max(1, PhaseTwoMovesBeforeRest);
		Tuning.ChainChances = PhaseTwoChainChances;
		Tuning.bChainOnlySeen = false;
	}
	Director.Init(MoveTemp(Options), MoveTemp(ComboOptions), Tuning);
}

FBossPerception ABossCharacter::Perception(bool bForDecision) const
{
	FBossPerception P;
	P.EdgeCm = EdgeDistanceToPlayer();
	P.AngleDeg = AngleToPlayer();
	P.bPlayerDown = PlayerDown();
	P.bPunishTrigger = PunishReady();
	P.bAnswerHeal = Analyzer.IsHealingSeen();
	P.AwaySpeed = PlayerAwaySpeed();
	// Attacking now, or a quarter second ago: what he could have seen, so a step never answers your button.
	P.bPlayerAttacking = GetWorld()->GetTimeSeconds() - LastPlayerAttackTime <= 0.25;
	P.bStepRoom = !bForDecision || !HasStepAction() || StepChoices().Num() > 0;
	P.Habits = bHabitOverride ? HabitOverride : Analyzer.GetSnapshot();
	P.SoulsReady = Delivery->GetReadySouls();
	P.SoulsBusyFor = Delivery->GetSoulsBusyFor();
	P.SoulsLowFor = GetSoulsLowFor();
	return P;
}

void ABossCharacter::TrySidestep()
{
	// Isshin's sidestep: he sees one of your slow attacks start (a quarter second late, like a person would) and, rarely,
	// bursts aside; his string follows. Never in answer to a light, never while he's busy. Each attack is considered once.
	const APlayerCharacter* P = Cast<APlayerCharacter>(Player());
	const UAttackComponent* Theirs = P ? P->GetAttacks() : nullptr;
	if (Phase != 2 || !bAIEnabled || !Theirs || !Theirs->IsAttacking() || Theirs->GetElapsed() < 0.25f || Theirs->GetInstanceId() == SidestepSeenAttack)
	{
		return;
	}
	SidestepSeenAttack = Theirs->GetInstanceId();
	const int32 Step = Actions.IndexOfByPredicate([](const FBossAction& A) { return A.bIsStep; });
	const EBossState S = States.GetState();
	FSidestepInputs In;
	In.bSlowAttackSeen = Theirs->GetCurrent() && Theirs->GetCurrent()->GetTiming().Windup >= SidestepMinWindup;
	In.bFree = Step != INDEX_NONE && Director.GetCooldownLeft(Step) <= 0.f && (S == EBossState::Neutral || S == EBossState::Circle
		|| S == EBossState::Approach || S == EBossState::Reposition || S == EBossState::Evaluate);
	if (!In.bSlowAttackSeen || !In.bFree)
	{
		return; // nothing to roll, so your lights never shift his rolls
	}
	In.EdgeCm = EdgeDistanceToPlayer();
	In.AngleDeg = AngleToPlayer();
	In.bRoom = StepChoices().Num() > 0;
	In.SinceLast = static_cast<float>(GetWorld()->GetTimeSeconds() - LastSidestepTime);
	In.Cooldown = SidestepCooldown;
	In.Chance = SidestepChance;
	In.Roll = Rng.FRand();
	In.MaxEdge = Actions[Step].MaxRange;
	if (ShouldSidestep(In) && StartAction(Step, TEXT("sidestepped your attack"), EBossPriority::CommittedAttack))
	{
		LastSidestepTime = GetWorld()->GetTimeSeconds();
	}
}

bool ABossCharacter::HasStepAction() const
{
	return Actions.ContainsByPredicate([](const FBossAction& A) { return A.bIsStep; });
}

TArray<FSoulStepChoice, TInlineAllocator<3>> ABossCharacter::StepChoices() const
{
	TArray<FSoulStepChoice, TInlineAllocator<3>> Clear;
	const ACharacter* P = Player();
	if (!P)
	{
		return Clear;
	}
	FSoulStepInputs In;
	In.Boss = GetActorLocation();
	In.Player = P->GetActorLocation();
	In.PlayerVelocity = P->GetVelocity();
	In.BossRadius = GetCapsuleComponent()->GetScaledCapsuleRadius();
	In.PlayerRadius = P->GetCapsuleComponent()->GetScaledCapsuleRadius();
	In.ArenaCentre = ArenaCentre;
	In.ArenaRadius = ArenaRadius;
	In.Distance = StepDistance;
	In.MinGap = StepMinGap;
	In.HugGap = StepHugGap;
	In.CirclingSpeed = StepCirclingSpeed;
	In.bPreferRight = bStepPreferRight;
	// Only paths his capsule can travel: nothing in the way (you, the wall, anything placed in the arena). The sweep is
	// lifted off the floor so the floor itself never counts.
	const float Half = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(In.BossRadius, FMath::Max(In.BossRadius, Half - 10.f));
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(SoulStep), false, this);
	const FVector Lift(0.f, 0.f, 10.f);
	for (const FSoulStepChoice& C : PlanSoulStep(In))
	{
		FHitResult Hit;
		if (!GetWorld()->SweepSingleByChannel(Hit, In.Boss + Lift, C.End + Lift, FQuat::Identity, ECC_Pawn, Shape, Params))
		{
			Clear.Add(C);
		}
	}
	return Clear;
}

void ABossCharacter::StartActionEffect(int32 Action)
{
	if (bActionEffectOn || !Actions.IsValidIndex(Action) || !Actions[Action].LastingEffect)
	{
		return;
	}
	bActionEffectOn = true;
	ActionFX = UGameplayStatics::SpawnEmitterAttached(Actions[Action].LastingEffect, GetMesh(), Actions[Action].LastingEffectSocket,
		FVector::ZeroVector, FRotator::ZeroRotator, EAttachLocation::SnapToTarget, false);
}

void ABossCharacter::EndActionEffect()
{
	if (ActionFX)
	{
		ActionFX->Deactivate(); // what's spawned fades on its own
		ActionFX = nullptr;
	}
	bActionEffectOn = false;
}

bool ABossCharacter::CanContinuePlan() const
{
	// The next planned step goes ahead unless a stagger is waiting for the safe point. A combo's follow-up must also fit
	// right now (in range, roughly in front, the player not down), checked once when it would start.
	if (States.GetState() != EBossState::Attack || States.HasPendingSafePoint())
	{
		return false;
	}
	if (Plan.IsValidIndex(StepIndex + 1) && Plan[StepIndex + 1].bFirstOfAction && Player())
	{
		const FPlannedStep& Next = Plan[StepIndex + 1];
		if (!Director.IsValidNow(Next.Action, Perception(), true))
		{
			UE_LOG(LogBossTest, Log, TEXT("Sevarog: %s ends: %s doesn't fit at the chain point (%.1f m, %.0f deg)"),
				ComboNames.IsValidIndex(CurrentCombo) ? *ComboNames[CurrentCombo].ToString() : TEXT("the string"),
				*Actions[Next.Action].Name.ToString(), EdgeDistanceToPlayer() / 100.f, AngleToPlayer());
			return false;
		}
	}
	return true;
}

bool ABossCharacter::PunishTriggered() const
{
	const double Now = GetWorld()->GetTimeSeconds();
	int32 Recent = 0;
	for (const double T : PlayerHitTimes)
	{
		Recent += Now - T <= PunishWindow ? 1 : 0;
	}
	return Recent >= PunishHits;
}

bool ABossCharacter::PunishReady() const
{
	return PunishTriggered() || Analyzer.GetSnapshot().Get(EBossHabit::Attacking) >= PunishHabit;
}

void ABossCharacter::ObservePlayer(float Dt)
{
	// What he can see of you, each frame. The analyzer uses it a moment late; it never sees a button press.
	const APlayerCharacter* P = Cast<APlayerCharacter>(Player());
	if (!P)
	{
		return;
	}
	const EPlayerState PS = P->GetActions().GetState();
	const float StateTime = P->GetActions().GetStateTime();
	const bool bRestarted = static_cast<uint8>(PS) != LastSeenState || StateTime < LastPlayerStateTime; // a chained dodge or hit
	const EBossState S = States.GetState();
	FPlayerObservation Obs;
	Obs.Dt = Dt;
	Obs.EdgeCm = EdgeDistanceToPlayer();
	const FVector To = P->GetActorLocation() - GetActorLocation();
	const FVector V = P->GetVelocity();
	Obs.ToPlayer = FVector2D(To.X, To.Y);
	Obs.PlayerVelocity = FVector2D(V.X, V.Y);
	Obs.bBossNeutral = S == EBossState::Evaluate || S == EBossState::Neutral || S == EBossState::Approach || S == EBossState::Circle
		|| S == EBossState::Reposition || S == EBossState::Turn || S == EBossState::Posture || S == EBossState::Reading;
	Obs.bDodgeStarted = PS == EPlayerState::Dodging && bRestarted;
	Obs.bAttackStarted = PS == EPlayerState::Attacking && bRestarted;
	Obs.bHealing = PS == EPlayerState::Healing;
	Obs.bLandedHit = bPlayerLandedHit;
	bPlayerLandedHit = false;
	LastSeenState = static_cast<uint8>(PS);
	LastPlayerStateTime = StateTime;
	Analyzer.Observe(Obs);

	// The heal answer: the moment he sees a heal, any movement ends and his next decision answers it.
	// His pause and his attacks carry on, so healing in a real opening stays safe.
	const bool bHealSeen = Analyzer.IsHealingSeen();
	if (bHealSeen && !bHealWasSeen && bAIEnabled && Actions.Num() > 0
		&& (S == EBossState::Approach || S == EBossState::Circle || S == EBossState::Reposition || S == EBossState::Turn))
	{
		States.Complete(EBossState::Evaluate, TEXT("a heal seen: he answers it"));
	}
	bHealWasSeen = bHealSeen;
}

void ABossCharacter::TickReading(float DeltaSeconds)
{
	FaceTarget(DeltaSeconds);
	if (States.GetStateTime() < ReadLength)
	{
		return;
	}
	// The counter, if it still fits; otherwise a fresh look (you moved while he was reading you).
	if (!PlayerDown() && Director.IsValidNow(ReadAction, Perception(true), false)
		&& StartAction(ReadAction, TEXT("after reading you: ") + ReadWhy, EBossPriority::CommittedAttack, -1, -1, true))
	{
		return;
	}
	States.Complete(EBossState::Evaluate, TEXT("the read no longer fits"));
}

void ABossCharacter::OnOwnSweep(const FHitOutcome& Outcome, AActor* Victim, uint32 InstanceId)
{
	if (InstanceId == Swing.Instance && Swing.Outcome.IsEmpty())
	{
		Swing.Outcome = Outcome.Result == EHitResult::Hit ? TEXT("hit") : Outcome.Result == EHitResult::Blocked ? TEXT("blocked")
			: Outcome.Result == EHitResult::PerfectGuard ? TEXT("perfect guard") : Outcome.Result == EHitResult::Dodged ? TEXT("through your i-frames") : TEXT("other");
	}
	// Your guard broke and another hit was coming: he stops there instead of going on, so it can't land while you're
	// stunned. An action's first hit uses the action's guard-break recovery; any hit can carry its own stop version.
	const APlayerCharacter* P = Cast<APlayerCharacter>(Victim);
	if (Outcome.Result != EHitResult::Blocked || !P || P->GetActions().GetState() != EPlayerState::GuardBroken || !Plan.IsValidIndex(StepIndex + 1))
	{
		return;
	}
	UAttackDefinition* Stop = StepIndex == 0 && Actions.IsValidIndex(CurrentAction) ? Actions[CurrentAction].GuardBreakRecovery.Get() : nullptr;
	if (!Stop && Attacks->GetCurrent())
	{
		Stop = Attacks->GetCurrent()->StopVersion.Get();
	}
	if (Stop && Attacks->SwapRecovery(Stop))
	{
		Plan.SetNum(StepIndex + 1); // nothing after this hit
		const float Left = Attacks->GetTimeToFree();
		States.NextStep(TEXT("guard broken: he stops"), Left + 1.f);
	}
}

int32 ABossCharacter::AppendAction(TArray<FPlannedStep>& Into, int32 ActionIndex, float ChainIntoRecovery, int32 Forced, UAttackDefinition* Own)
{
	const FBossAction& A = Actions[ActionIndex];
	if (A.Variants.Num() == 0)
	{
		return -1;
	}
	// A step picks where it goes now: the side is its version, and the spot goes to its lunge once the attack starts.
	if (A.bIsStep && !Own)
	{
		const TArray<FSoulStepChoice, TInlineAllocator<3>> Choices = StepChoices();
		if (Choices.Num() == 0)
		{
			UE_LOG(LogBossTest, Log, TEXT("Sevarog: %s has nowhere clear to go"), *A.Name.ToString());
			return -1; // before any roll, so a step that can't go never shifts his later rolls
		}
		const FSoulStepChoice* Choice = &Choices[0];
		for (const FSoulStepChoice& C : Choices)
		{
			if (static_cast<int32>(C.Side) == Forced)
			{
				Choice = &C; // tests and debugging can ask for a side, if it's clear
			}
		}
		Forced = static_cast<int32>(Choice->Side);
		PendingStepPoint = Choice->End;
	}
	// Its version is picked now, and its last step gets that version's random hold. A version that answers one of your
	// habits is more likely.
	auto Chance = [this](const FBossActionVariant& V) { return FMath::Max(0.f, V.Chance) * HabitScale(V.Counters.Mask(), Analyzer.GetSnapshot(), FHabitCaps()); };
	float Total = 0.f;
	for (const FBossActionVariant& V : A.Variants)
	{
		Total += Chance(V);
	}
	float Roll = Rng.FRand() * Total;
	int32 Pick = A.Variants.Num() - 1;
	for (int32 i = 0; i < A.Variants.Num(); ++i)
	{
		Roll -= Chance(A.Variants[i]);
		if (Roll <= 0.f)
		{
			Pick = i;
			break;
		}
	}
	if (A.Variants.IsValidIndex(Forced))
	{
		Pick = Forced; // tests and debugging (the roll still ran, so later rolls don't shift)
	}
	const FBossActionVariant& V = A.Variants[Pick];
	const float Hold = V.HoldExtraMax > V.HoldExtraMin ? Rng.FRandRange(V.HoldExtraMin, V.HoldExtraMax) : V.HoldExtraMin;
	if (Own)
	{
		// A combo's own version of the action replaces the usual pick (the rolls above still ran, so later rolls don't shift).
		FPlannedStep& Step = Into.AddDefaulted_GetRef();
		Step.Attack = Own;
		Step.Action = ActionIndex;
		Step.Variant = Pick;
		Step.bFirstOfAction = true;
		Step.ChainIntoRecovery = ChainIntoRecovery;
		return Pick;
	}
	for (int32 s = 0; s < V.Steps.Num(); ++s)
	{
		FPlannedStep& Step = Into.AddDefaulted_GetRef();
		Step.Attack = V.Steps[s];
		Step.Action = ActionIndex;
		Step.Variant = Pick;
		Step.bFirstOfAction = s == 0;
		Step.ChainIntoRecovery = s == 0 ? ChainIntoRecovery : -1.f;
		Step.ExtraHold = s == V.Steps.Num() - 1 ? Hold : 0.f;
	}
	return Pick;
}

bool ABossCharacter::StartAction(int32 Index, const FString& Reason, EBossPriority Priority, int32 Combo, int32 ForcedVariant, bool bRollCombo)
{
	if (!Actions.IsValidIndex(Index) || Actions[Index].Variants.Num() == 0 || !FBossStateMachine::IsLegal(States.GetState(), EBossState::Attack))
	{
		return false; // checked before any roll, so a rejected request can't disturb the running action
	}
	// Lay out the action and, for a combo, each follow-up. (A string's later moves are picked at its chain points.)
	TArray<FPlannedStep> NewPlan;
	const bool bStep = Actions[Index].bIsStep;
	const int32 Picked = AppendAction(NewPlan, Index, -1.f, ForcedVariant);
	if (Picked < 0)
	{
		return false;
	}
	if (bRollCombo)
	{
		// After picking the version: a version that ends the action alone gets no combo.
		Combo = Actions[Index].Variants[Picked].bEndsAlone ? -1 : Director.RollCombo(Index, Rng);
	}
	if (bStep && !Combos.IsValidIndex(Combo) && Actions[Index].Chains.Num() == 0)
	{
		// A step never plays alone. With no string to go on into, a forced one rolls its combo here, and if the roll
		// can't pick (a test pinned it), it takes the first of its combos.
		Combo = Director.RollCombo(Index, Rng);
		if (!Combos.IsValidIndex(Combo))
		{
			Combo = Combos.IndexOfByPredicate([this, Index](const FBossCombo& C) { return C.Opener == Actions[Index].Name; });
		}
		if (!Combos.IsValidIndex(Combo))
		{
			return false;
		}
	}
	if (Combos.IsValidIndex(Combo))
	{
		for (const FBossComboLink& Link : Combos[Combo].FollowUps)
		{
			const int32 F = Actions.IndexOfByPredicate([&Link](const FBossAction& A) { return A.Name == Link.Action; });
			if (F == INDEX_NONE || AppendAction(NewPlan, F, Link.ChainIntoRecovery, -1, Link.Attack) < 0)
			{
				break;
			}
		}
	}
	if (NewPlan.Num() == 0 || !NewPlan[0].Attack)
	{
		return false;
	}
	Plan = MoveTemp(NewPlan);
	PendingAttack = Plan[0].Attack;
	CurrentAction = Index;
	CurrentCombo = Combos.IsValidIndex(Combo) ? Combo : -1;
	StringLength = 1;
	const float Timeout = Plan[0].Attack->GetTiming().Total() + Plan[0].ExtraHold + 1.f;
	const FString Label = FString::Printf(TEXT("%s%s: %s"), *Actions[Index].Name.ToString(),
		CurrentCombo >= 0 ? *FString::Printf(TEXT(" (combo %s)"), *ComboNames[CurrentCombo].ToString()) : TEXT(""), *Reason);
	bPendingStepPoint = bStep;
	if (!States.Request(EBossState::Attack, Priority, Label, Timeout))
	{
		bPendingStepPoint = false;
		PendingAttack = nullptr;
		Plan.Reset();
		CurrentAction = -1;
		CurrentCombo = -1;
		return false;
	}
	LastAction = Index;
	if (bStep)
	{
		bStepPreferRight = !bStepPreferRight; // when neither side is better, he alternates
	}
	return true;
}

UAttackDefinition* ABossCharacter::ChooseChain(float& OutExtraHold, float& OutChainAt)
{
	// At the chain point of a string's latest move: go on with whatever fits right now, or stop. A waiting stagger stops
	// it, and so does a version that ends the move alone. With his AI off (a forced move) only a step goes on, since a
	// step alone means nothing, or a link a test asked for.
	OutChainAt = -1.f;
	if (States.GetState() != EBossState::Attack || States.HasPendingSafePoint() || !Actions.IsValidIndex(CurrentAction)
		|| (!bAIEnabled && !Actions[CurrentAction].bIsStep && ForcedLink.IsNone()))
	{
		return nullptr;
	}
	const FBossAction& From = Actions[CurrentAction];
	const int32 Variant = Plan.IsValidIndex(StepIndex) ? Plan[StepIndex].Variant : -1;
	int32 Link = -1;
	int32 Next = From.Variants.IsValidIndex(Variant) && From.Variants[Variant].bEndsAlone ? -1
		: Director.PickChain(CurrentAction, StringLength, Perception(true), Rng, &Link);
	if (!ForcedLink.IsNone())
	{
		// A test asked for this link: it goes on into it if it fits right now, whatever the roll.
		Link = From.Chains.IndexOfByPredicate([this](const FBossChainLink& L) { return L.Action == ForcedLink; });
		const int32 To = From.Chains.IsValidIndex(Link) ? Actions.IndexOfByPredicate([this](const FBossAction& A) { return A.Name == ForcedLink; }) : INDEX_NONE;
		Next = To != INDEX_NONE && Director.IsValidNow(To, Perception(true), true) ? To : -1;
		ForcedLink = NAME_None;
	}
	if (!Actions.IsValidIndex(Next))
	{
		UE_LOG(LogBossTest, Log, TEXT("Sevarog: the string ends after %d moves, on %s"), StringLength, *From.Name.ToString());
		TrySoulVolley(true); // backed off as it ends: a soul may follow you
		return nullptr;
	}
	const FBossChainLink* Chosen = From.Chains.IsValidIndex(Link) ? &From.Chains[Link] : nullptr;
	const int32 First = Plan.Num();
	if (AppendAction(Plan, Next, -1.f, -1, Chosen ? Chosen->Attack.Get() : nullptr) < 0 || !Plan.IsValidIndex(First) || !Plan[First].Attack)
	{
		Plan.SetNum(First);
		return nullptr;
	}
	Plan[First].bChained = true;
	if (Actions[Next].bIsStep)
	{
		bPendingStepPoint = true; // its spot goes to the lunge once it starts
		bStepPreferRight = !bStepPreferRight;
	}
	++StringLength;
	OutExtraHold = Plan[First].ExtraHold;
	if (Chosen && Chosen->At > ChainDecisionAt(CurrentAction))
	{
		OutChainAt = Chosen->At; // this link starts a little later in the recovery
	}
	UE_LOG(LogBossTest, Log, TEXT("Sevarog: the string goes on, %s into %s (move %d)"), *From.Name.ToString(), *Actions[Next].Name.ToString(), StringLength);
	return Plan[First].Attack;
}

float ABossCharacter::ChainDecisionAt(int32 Action) const
{
	// At the move's chain point, or sooner if one of its links starts sooner.
	if (!Actions.IsValidIndex(Action))
	{
		return 0.f;
	}
	float At = Actions[Action].ChainAt;
	for (const FBossChainLink& L : Actions[Action].Chains)
	{
		At = L.At >= 0.f ? FMath::Min(At, L.At) : At;
	}
	return FMath::Max(0.f, At);
}

void ABossCharacter::QueueAfterStep()
{
	if (Plan.IsValidIndex(StepIndex + 1))
	{
		const FPlannedStep& Next = Plan[StepIndex + 1];
		if (Next.ChainIntoRecovery >= 0.f)
		{
			Attacks->QueueNextAt(Next.Attack, Next.ExtraHold, Next.ChainIntoRecovery);
		}
		else
		{
			Attacks->QueueNext(Next.Attack, Next.ExtraHold);
		}
	}
	else if (Actions.IsValidIndex(CurrentAction) && Actions[CurrentAction].Chains.Num() > 0)
	{
		Attacks->QueueDecisionAt(ChainDecisionAt(CurrentAction)); // the action's last step: the string goes on, or not, there
	}
}

int32 ABossCharacter::ReleaseSoulsNow(int32 Count)
{
	return Player() ? Delivery->ReleaseSouls(Count, Player(), 0.5f) : 0;
}

void ABossCharacter::TrackSouls()
{
	// New souls he holds a while before letting any go, so you see him carry them. Once he's nearly out, a clock starts:
	// he can only summon more when it has run for SoulRecastDelay (the director's SummonAfterLow).
	const double Now = GetWorld()->GetTimeSeconds();
	const int32 Ready = Delivery->GetReadySouls();
	if (Ready > LastReadySouls)
	{
		const float Hold = VolleyRng.FRandRange(SoulHoldMin, FMath::Max(SoulHoldMin, SoulHoldMax));
		NextVolleyTime = FMath::Max(NextVolleyTime, Now + Hold);
		UE_LOG(LogBossTest, Log, TEXT("Sevarog: %d souls are his, held %.1f s before any go"), Ready, Hold);
	}
	LastReadySouls = Ready;
	if (Ready >= Director.GetTuning().SummonBelow)
	{
		SoulsLowSince = -1.0;
	}
	else if (SoulsLowSince < 0.0)
	{
		SoulsLowSince = Now;
	}
}

float ABossCharacter::GetSoulsLowFor() const
{
	return SoulsLowSince < 0.0 ? 0.f : static_cast<float>(GetWorld()->GetTimeSeconds() - SoulsLowSince);
}

bool ABossCharacter::TrySoulVolley(bool bStringEnd)
{
	ACharacter* You = Player();
	const double Now = GetWorld()->GetTimeSeconds();
	if (!bAIEnabled || !You || PlayerIsDead() || Now < NextVolleyTime || Delivery->GetReadySouls() <= 0)
	{
		return false; // nothing to roll
	}
	FSoulVolleyInputs In;
	In.Ready = Delivery->GetReadySouls();
	In.Band = Director.GetBand();
	In.bStringEnd = bStringEnd;
	In.bPlayerDown = PlayerDown();
	In.Arrival = FMath::Max(0.f, Delivery->GetSoulArrival(You));
	In.SinceOwnHit = static_cast<float>(Now - LastOwnHitTime);
	In.Chances = { SoulVolleyChances.Close, SoulVolleyChances.Medium, SoulVolleyChances.Far, SoulVolleyChances.Extreme };
	In.HabitScale = HabitScale(static_cast<uint8>(HabitBit(EBossHabit::Disengaged) | HabitBit(EBossHabit::HealingAtRange)),
		bHabitOverride ? HabitOverride : Analyzer.GetSnapshot(), FHabitCaps());
	In.PairChance = SoulPairChance;
	In.Roll = VolleyRng.FRand();
	In.PairRoll = VolleyRng.FRand();
	const float GapRoll = VolleyRng.FRand();
	const int32 Count = PlanSoulVolley(In);
	if (Count <= 0 || Delivery->ReleaseSouls(Count, You, GapRoll) <= 0)
	{
		return false;
	}
	NextVolleyTime = Now + VolleyRng.FRandRange(SoulVolleyCooldownMin, FMath::Max(SoulVolleyCooldownMin, SoulVolleyCooldownMax));
	UE_LOG(LogBossTest, Log, TEXT("Sevarog: SOULS %d let go (%s, %.1f m away%s)"), Count, bStringEnd ? TEXT("as a string ends") : TEXT("deciding"),
		EdgeDistanceToPlayer() / 100.f, In.HabitScale > 1.01f ? *FString::Printf(TEXT(", x%.2f for keeping away"), In.HabitScale) : TEXT(""));
	return true;
}

void ABossCharacter::OnStepStarted(const UAttackDefinition* Step, uint32 InstanceId)
{
	// The attack component already started the step; the machine treats it as a fresh commitment.
	++StepIndex;
	const FPlannedStep* Planned = Plan.IsValidIndex(StepIndex) ? &Plan[StepIndex] : nullptr;
	const float Timeout = Step ? Step->GetTiming().Total() + (Planned ? Planned->ExtraHold : 0.f) + 1.f : -1.f;
	if (!States.NextStep(FString::Printf(TEXT("next step: %s"), Step ? *Step->GetName() : TEXT("?")), Timeout))
	{
		return; // a pending request played instead; leaving the attack state stops the step
	}
	bRecoveringSent = false;
	if (Planned && Planned->bFirstOfAction)
	{
		Director.NoteStepStarted(Planned->Action); // its cooldown starts when it really plays
		if (Planned->bChained)
		{
			Director.NoteChained(Planned->Action);
		}
		CurrentAction = Planned->Action;
		EndActionEffect();
		StartActionEffect(CurrentAction);
	}
	if (bPendingStepPoint)
	{
		Attacks->SetLungePoint(PendingStepPoint); // a step a string went on into: its spot was picked with it
		bPendingStepPoint = false;
	}
	QueueAfterStep();
}

void ABossCharacter::ClearCombat()
{
	Delivery->ClearAll();
	Attacks->ClearEffects();
	EndActionEffect();
	StepAfterimages.HideAll();
	bPendingStepPoint = false;
	Combatant->State.Cast.Close();
	bCastOpen = false;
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

void ABossCharacter::DrawDebugShapes() const
{
	if (!UAttackComponent::ShouldDrawDebug() || !GetWorld())
	{
		return;
	}
	const FVector Chest = GetActorLocation() + FVector(0.f, 0.f, 60.f);
	if (States.GetState() == EBossState::Attack && Attacks->IsAttacking())
	{
		const UAttackDefinition* Def = Attacks->GetCurrent();
		const bool bTracking = Def && Def->TrackingRate > 0.f && IsTrackingAt(Def->GetTiming(), Def->TrackingStopsBeforeActive, Attacks->GetElapsed());
		// Where he faces: blue while tracking, grey once committed.
		DrawDebugLine(GetWorld(), Chest, Chest + GetActorForwardVector() * 400.f, bTracking ? FColor::Blue : FColor(128, 128, 128), false, -1.f, 0, 3.f);
		if (bTracking && Player())
		{
			DrawDebugLine(GetWorld(), Chest, Player()->GetActorLocation(), FColor::Cyan, false, -1.f, 0, 1.f);
		}
	}
	if (Attacks->IsLunging())
	{
		DrawDebugSphere(GetWorld(), Attacks->GetLungeTarget(), 30.f, 10, FColor::Orange, false, -1.f, 0, 2.f);
	}
}

TArray<FString> ABossCharacter::DebugLines() const
{
	TArray<FString> Lines;
	const FCombatantState& C = Combatant->State;
	const FPoiseModel& Poise = C.Poise;
	Lines.Add(FString::Printf(TEXT("SEVAROG (phase %d%s)  HP %.0f/%.0f  poise %.0f/%.0f%s%s  armour %s  state %s %.1f/%.1f s  AI %s"),
		Phase, bExposed ? TEXT(", EXPOSED") : TEXT(""), C.Health.Current, C.Health.Max(), Poise.Current(), Poise.Threshold,
		Poise.IsImmune() ? TEXT(" (immune)") : TEXT(""), Poise.HasDeferredStagger() ? TEXT(" (stagger deferred)") : TEXT(""),
		ArmorName(C.Armor), FBossStateMachine::StateName(States.GetState()), States.GetStateTime(), States.GetTimeout(),
		bAIEnabled ? TEXT("on") : TEXT("off")));
	if (Actions.Num() > 0)
	{
		static const TCHAR* Bands[] = { TEXT("close"), TEXT("medium"), TEXT("far"), TEXT("extreme") };
		static const TCHAR* Angles[] = { TEXT("front"), TEXT("side"), TEXT("rear quarter"), TEXT("behind") };
		Lines.Add(FString::Printf(TEXT("  action %s%s  |  band %s, %s%s  |  key 3 forces: %s (4 picks the next)%s"),
			Actions.IsValidIndex(CurrentAction) ? *Actions[CurrentAction].Name.ToString() : TEXT("-"),
			ComboNames.IsValidIndex(CurrentCombo) ? *FString::Printf(TEXT(" (combo %s)"), *ComboNames[CurrentCombo].ToString()) : TEXT(""),
			Bands[static_cast<int32>(Director.GetBand())], Angles[static_cast<int32>(Director.GetAngleBand())],
			Director.PursuitActive() ? TEXT(", PURSUING") : TEXT(""), *GetSelectedActionName().ToString(),
			PunishReady() ? TEXT("  [punish ready]") : TEXT("")));
		Lines.Add(FString::Printf(TEXT("  last decision: %s"), *LastWhy.Left(110)));
		if (Delivery->GetCirclingSouls() > 0 || Delivery->GetSoulsBusyFor() > 0.f)
		{
			Lines.Add(FString::Printf(TEXT("  souls: %d ready, %d circling, on the way for %.1f s, next release in %.1f s"), Delivery->GetReadySouls(),
				Delivery->GetCirclingSouls(), Delivery->GetSoulsBusyFor(), FMath::Max(0.0, NextVolleyTime - GetWorld()->GetTimeSeconds())));
		}
		if (Phase == 2 && SoulsLowSince >= 0.0)
		{
			Lines.Add(FString::Printf(TEXT("  souls low for %.0f s (he can summon after %.0f s)"), GetSoulsLowFor(), SoulRecastDelay));
		}
		const FHabitSnapshot& H = Analyzer.GetSnapshot();
		Lines.Add(FString::Printf(TEXT("  habits: dodging %.2f  attacking %.2f  keeping away %.2f  circling %.2f  healing far %.2f  hit and run %.2f%s"),
			H.Get(EBossHabit::Dodging), H.Get(EBossHabit::Attacking), H.Get(EBossHabit::Disengaged), H.Get(EBossHabit::Circling),
			H.Get(EBossHabit::HealingAtRange), H.Get(EBossHabit::HitAndRun), Analyzer.IsHealingSeen() ? TEXT("  [heal seen]") : TEXT("")));
	}

	if (const UAttackDefinition* Def = Attacks->GetCurrent())
	{
		static const TCHAR* Phases[] = { TEXT("windup"), TEXT("hold"), TEXT("ACTIVE"), TEXT("recovery"), TEXT("done") };
		const FAttackSample Sample = Attacks->GetSample();
		const bool bTracking = Def->TrackingRate > 0.f && IsTrackingAt(Def->GetTiming(), Def->TrackingStopsBeforeActive, Attacks->GetElapsed());
		Lines.Add(FString::Printf(TEXT("  attack %s %s t=%.2f%s%s"), *Def->GetName(), Phases[static_cast<int32>(Sample.Phase)], Attacks->GetElapsed(),
			bTracking ? TEXT("  [tracking]") : TEXT(""), Attacks->IsLunging() ? TEXT("  [lunging]") : TEXT("")));
	}
	if (Player())
	{
		const float Edge = EdgeDistanceToPlayer();
		const float Angle = AngleToPlayer();
		Lines.Add(FString::Printf(TEXT("  you: %.1f m (%s), %.0f deg (%s)%s"), Edge / 100.f, DistanceBand(Edge), Angle, AngleBand(Angle),
			PlayerDown() ? TEXT("  [down]") : TEXT("")));
	}
	const TArray<FBossRequestRecord>& History = States.GetHistory();
	for (int32 i = FMath::Max(0, History.Num() - 4); i < History.Num(); ++i)
	{
		const FBossRequestRecord& R = History[i];
		Lines.Add(FString::Printf(TEXT("  %s %s -> %s (%s): %s"), R.bAccepted ? TEXT("[+]") : TEXT("[x]"), FBossStateMachine::StateName(R.From),
			FBossStateMachine::StateName(R.To), FBossStateMachine::PriorityName(R.Priority), *R.Reason));
	}
	return Lines;
}

void ABossCharacter::ToggleAI()
{
	bAIEnabled = !bAIEnabled;
	const EBossState S = States.GetState();
	if (!bAIEnabled && (S == EBossState::Evaluate || S == EBossState::Approach || S == EBossState::Turn || S == EBossState::Neutral
		|| S == EBossState::Circle || S == EBossState::Reposition))
	{
		States.Request(EBossState::Paused, EBossPriority::Decision, TEXT("AI off"));
	}
	else if (bAIEnabled && S == EBossState::Paused)
	{
		States.Request(EBossState::Evaluate, EBossPriority::Decision, TEXT("AI on"));
	}
}

FName ABossCharacter::GetSelectedActionName() const
{
	return Actions.IsValidIndex(SelectedAction) ? Actions[SelectedAction].Name : FName(TEXT("ExecutionersSwing"));
}

void ABossCharacter::SelectNextAction()
{
	SelectedAction = Actions.Num() > 0 ? (SelectedAction + 1) % Actions.Num() : 0;
}

bool ABossCharacter::ForceAction(int32 Index, int32 Variant)
{
	if (States.GetState() == EBossState::Neutral)
	{
		States.Complete(EBossState::Evaluate, TEXT("forced action"));
	}
	return StartAction(Index, TEXT("forced"), EBossPriority::Scripted, -1, Variant);
}

bool ABossCharacter::ForceCombo(int32 ComboIndex)
{
	if (!Combos.IsValidIndex(ComboIndex))
	{
		return false;
	}
	const FName Opener = Combos[ComboIndex].Opener;
	const int32 Index = Actions.IndexOfByPredicate([Opener](const FBossAction& A) { return A.Name == Opener; });
	if (States.GetState() == EBossState::Neutral)
	{
		States.Complete(EBossState::Evaluate, TEXT("forced combo"));
	}
	return Index != INDEX_NONE && StartAction(Index, TEXT("forced"), EBossPriority::Scripted, ComboIndex);
}

void ABossCharacter::PinAction(int32 Index)
{
	Director.PinAction(Index);
}

void ABossCharacter::ForceSwing()
{
	if (Actions.Num() > 0)
	{
		ForceAction(SelectedAction);
		return;
	}
	if (States.GetState() == EBossState::Neutral)
	{
		States.Complete(EBossState::Evaluate, TEXT("forced swing"));
	}
	StartSwing(TEXT("forced"));
}

void ABossCharacter::ForceStagger()
{
	if (States.GetState() == EBossState::Dead || States.GetState() == EBossState::Stagger)
	{
		return;
	}
	// Entering the state starts the stagger clock (and the immunity after it); a rejected request
	// (during the intro, say) leaves his poise untouched.
	States.Request(EBossState::Stagger, EBossPriority::Stagger, TEXT("forced stagger"), Combatant->State.Poise.StaggerDuration + 1.f);
}

void ABossCharacter::ResetBoss(bool bDormant)
{
	Attacks->StopAttack(0.1f);
	if (UAnimInstance* Anim = GetMesh()->GetAnimInstance())
	{
		Anim->StopAllMontages(0.1f);
	}
	ClipMontage = nullptr;
	GlideClip = nullptr;
	PendingAttack = nullptr;
	Plan.Reset();
	CurrentAction = -1;
	CurrentCombo = -1;
	LastAction = -1;
	CurrentMove = EBossMove::Wait;
	Director.Reset(); // bands, cooldowns, history: a retry starts clean
	Analyzer.Reset(); // and he forgets your habits
	FlinchStart = -100.0;
	FlinchAmplitude = 0.f;
	bPlayerLandedHit = false;
	bHealWasSeen = false;
	LastSeenState = 0;
	LastPlayerStateTime = 0.f;
	ReadAction = -1;
	LastStaggerTime = -1.0;
	bKeepCircle = false;
	bFinisherTaken = false;
	StunPhase = 0;
	GlowAlpha = 0.f;
	FinisherGlow->SetVisibility(false);
	EndPostureEffects();
	HitsOnPlayerTimes.Reset();
	LastKnockdownOnPlayer = -100.0;
	LastPostureTime = -1000.0;
	PlayerHitTimes.Reset();
	ClearCombat();
	Rng.Initialize(Seed != 0 ? Seed : FMath::Rand()); // a retry starts its own rolls (the same ones with a fixed seed)
	VolleyRng.Initialize(Rng.GetInitialSeed() * 31 + 7);
	NextVolleyTime = 0.0;
	LastOwnHitTime = -100.0;
	LastReadySouls = 0;
	SoulsLowSince = -1.0;
	UE_LOG(LogBossTest, Log, TEXT("Sevarog: seed %d"), Rng.GetInitialSeed());
	bRecoveringSent = false;
	Combatant->ResetCombatant();
	// Phase one again: his own moves, the floor back at 60%, his own movement and poise, no darkening, no effects.
	ClearTransformationEffects(true);
	SetExposed(false);
	Phase = 1;
	Actions = PhaseOneActions;
	Combos = PhaseOneCombos;
	SelectedAction = 0;
	InitDirector();
	Combatant->ApplyTuning();
	bTransformPending = false;
	TransformTime = 0.f;
	LastBeatTime = -1.f;
	ApplyPhaseValues(1);
	Combatant->State.Health.Floor = PhaseTransitionHealth;
	DarkenTarget = 0.f;
	DarkenAlpha = 0.f;
	Darkening->BlendWeight = 0.f;
	TeleportTo(HomeTransform.GetLocation(), HomeTransform.Rotator());
	GetCharacterMovement()->StopMovementImmediately();
	if (bDormant)
	{
		States.ResetDormant();
		EnterDormant();
		return;
	}
	ShowForFight();
	IntroRate = 1.f;
	States.Reset(IntroLength + 1.f);
	StartIntro();
}

void ABossCharacter::EnterDormant()
{
	// Not here yet: hidden, nothing to bump into or hit, held in place, and his spot marked.
	StopGlide();
	SetActorHiddenInGame(true);
	SetActorEnableCollision(false);
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->DisableMovement();
	Combatant->State.bImmune = true;
	if (DormantMarkerEffect && !DormantFX)
	{
		DormantFX = UGameplayStatics::SpawnEmitterAtLocation(GetWorld(), DormantMarkerEffect, HomeTransform.GetLocation(), FRotator::ZeroRotator,
			FVector(1.f), true);
	}
	UE_LOG(LogBossTest, Log, TEXT("Sevarog: dormant"));
}

void ABossCharacter::ShowForFight()
{
	SetActorHiddenInGame(false);
	SetActorEnableCollision(true);
	GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	if (DormantFX)
	{
		DormantFX->Deactivate(); // the marker fades on its own
		DormantFX = nullptr;
	}
}

void ABossCharacter::Wake(bool bRetry)
{
	if (!IsDormant())
	{
		return;
	}
	ShowForFight();
	IntroRate = bRetry ? FMath::Max(RetryIntroRate, 0.1f) : 1.f;
	States.Complete(EBossState::Intro, bRetry ? TEXT("woken (a retry)") : TEXT("woken"), IntroLength / IntroRate + 1.f);
}

bool ABossCharacter::PlayerIsDead() const
{
	const UCombatantComponent* C = Player() ? Player()->FindComponentByClass<UCombatantComponent>() : nullptr;
	return C && C->IsDead();
}

void ABossCharacter::CheckTransformationTrigger()
{
	if (Phase != 1 || bTransformPending || !Combatant->State.Health.IsAtFloor())
	{
		return;
	}
	const EBossState S = States.GetState();
	if (S == EBossState::Dead || S == EBossState::Dormant || S == EBossState::Intro || S == EBossState::Transformation)
	{
		return;
	}
	bTransformPending = true;
	UE_LOG(LogBossTest, Log, TEXT("Sevarog: health at %.0f, the transformation waits for a safe moment"), Combatant->State.Health.Current);
	// A stagger or a broken cast plays out first; their ends start it. Otherwise now, or when an attack's hit window ends.
	if (S == EBossState::Stagger || S == EBossState::CastBroken)
	{
		return;
	}
	States.RequestAtSafePoint(EBossState::Transformation, EBossPriority::Transformation, TEXT("health at 60%"), TransformationScript.Length + 1.f);
}

void ABossCharacter::StartTransformation()
{
	StopGlide();
	GetCharacterMovement()->StopMovementImmediately();
	ClearCombat(); // his rings and projectiles in flight are gone
	Combatant->State.bImmune = true;
	Combatant->State.Poise.CancelDeferredStagger();
	bTransformPending = false;
	TransformTime = 0.f;
	LastBeatTime = -1.f;
	// The clip is only a pose source: paused, and set to the script's moment every frame.
	if (PlayClipEased(TransformationClip, 1.f, TransformationBlendIn, TransformationBlendOut))
	{
		UAnimInstance* Anim = GetMesh()->GetAnimInstance();
		Anim->Montage_Pause(ClipMontage);
		Anim->Montage_SetPosition(ClipMontage, TransformationScript.ClipTimeAt(0.f));
	}
	UE_LOG(LogBossTest, Log, TEXT("Sevarog: TRANSFORMATION %.1f s into the fight"), GetWorld()->GetTimeSeconds() - FightStartTime);
}

void ABossCharacter::TickTransformation(float DeltaSeconds)
{
	TransformTime += DeltaSeconds;
	if (UAnimInstance* Anim = GetMesh()->GetAnimInstance(); Anim && ClipMontage && Anim->Montage_IsActive(ClipMontage))
	{
		Anim->Montage_SetPosition(ClipMontage, FMath::Min(TransformationScript.ClipTimeAt(TransformTime), ClipMontage->GetPlayLength() - 0.01f));
	}
	const uint32 Beats = TransformationScript.BeatsBetween(LastBeatTime, TransformTime);
	LastBeatTime = TransformTime;
	for (int32 i = 0; i < static_cast<int32>(ETransformBeat::Count); ++i)
	{
		if (Beats & (1u << i))
		{
			FireTransformBeat(static_cast<ETransformBeat>(i));
		}
	}
}

UParticleSystemComponent* ABossCharacter::SpawnAttached(UParticleSystem* Effect, FName Socket)
{
	return Effect ? UGameplayStatics::SpawnEmitterAttached(Effect, GetMesh(), Socket, FVector::ZeroVector, FRotator::ZeroRotator,
		EAttachLocation::SnapToTarget, true) : nullptr;
}

void ABossCharacter::FireTransformBeat(ETransformBeat Beat)
{
	APlayerCharacter* P = Cast<APlayerCharacter>(Player());
	const FVector Feet = GetActorLocation() - FVector(0.f, 0.f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	switch (Beat)
	{
	case ETransformBeat::Kneel:
	{
		// The hammer hits the floor.
		FVector At = GetMesh()->GetSocketLocation(TEXT("Weapon_01"));
		At.Z = Feet.Z;
		if (KneelEffect)
		{
			UGameplayStatics::SpawnEmitterAtLocation(GetWorld(), KneelEffect, At, FRotator::ZeroRotator, FVector(1.f), true);
		}
		if (P)
		{
			P->KickCamera(8.f, 0.25f);
		}
		break;
	}
	case ETransformBeat::Consume:
		for (UParticleSystem* Effect : ConsumeEffects)
		{
			if (UParticleSystemComponent* FX = SpawnAttached(Effect, NAME_None))
			{
				TransformFX.Add(FX);
			}
		}
		break;
	case ETransformBeat::Darken:
		DarkenTarget = 1.f;
		break;
	case ETransformBeat::Roar:
		if (UParticleSystemComponent* FX = SpawnAttached(RoarFaceEffect, TEXT("head")))
		{
			TransformFX.Add(FX);
		}
		if (RoarFloorEffect)
		{
			UGameplayStatics::SpawnEmitterAtLocation(GetWorld(), RoarFloorEffect, Feet, GetActorRotation(), FVector(1.f), true);
		}
		if (P)
		{
			P->KickCamera(18.f, 0.6f);
		}
		break;
	case ETransformBeat::Burst:
		ClearTransformationEffects(false);
		if (BurstEffect)
		{
			UGameplayStatics::SpawnEmitterAtLocation(GetWorld(), BurstEffect, GetMesh()->GetBoneLocation(TEXT("spine_03")), FRotator::ZeroRotator,
				FVector(1.f), true);
		}
		break;
	case ETransformBeat::Lift:
		if (PhaseTwoFX.Num() == 0)
		{
			if (UParticleSystemComponent* Body = SpawnAttached(PhaseTwoBodyEffect, NAME_None))
			{
				PhaseTwoFX.Add(Body);
			}
			if (UParticleSystemComponent* Hammer = SpawnAttached(PhaseTwoHammerEffect, TEXT("Weapon_01")))
			{
				PhaseTwoFX.Add(Hammer);
			}
		}
		break;
	case ETransformBeat::End:
		PauseLength = Actions.Num() > 0 ? CommitPause : NeutralBeat;
		States.Complete(EBossState::Neutral, TEXT("transformed"), PauseLength + 1.f);
		break;
	default:
		break;
	}
}

void ABossCharacter::BeginPhaseTwo()
{
	if (Phase == 2)
	{
		return;
	}
	Phase = 2;
	bTransformPending = false;
	Combatant->State.Health.Floor = 0.f;
	ApplyPhaseValues(2);
	// Phase two's own moves and combos; his cooldowns and history start over, the analyzer keeps your habits.
	if (PhaseTwoActions.Num() > 0)
	{
		Actions = PhaseTwoActions;
		Combos = PhaseTwoCombos;
		SelectedAction = 0;
	}
	InitDirector();
	SoulsLowSince = GetWorld()->GetTimeSeconds(); // he starts phase two with no souls: his first summon waits like a refill
	Combatant->State.Poise.ResetRuntime();
	Combatant->State.bImmune = false;
	DarkenTarget = 1.f;
	FireTransformBeat(ETransformBeat::Lift); // the phase-two effects, in case the lift-off beat was skipped
	UE_LOG(LogBossTest, Log, TEXT("Sevarog: phase two"));
}

void ABossCharacter::ClearTransformationEffects(bool bAlsoPhaseTwo)
{
	auto Stop = [](TArray<TObjectPtr<UParticleSystemComponent>>& List)
	{
		for (UParticleSystemComponent* FX : List)
		{
			if (IsValid(FX))
			{
				FX->Deactivate(); // they fade and remove themselves
			}
		}
		List.Reset();
	};
	Stop(TransformFX);
	if (bAlsoPhaseTwo)
	{
		Stop(PhaseTwoFX);
	}
}

void ABossCharacter::ApplyPhaseValues(int32 InPhase)
{
	const bool bTwo = InPhase == 2;
	LiveGlideSpeed = bTwo ? PhaseTwoGlideSpeed : GlideSpeed;
	LiveGlideAcceleration = bTwo ? PhaseTwoGlideAcceleration : GlideAcceleration;
	LiveTurnRate = bTwo ? PhaseTwoTurnRate : TurnRate;
	LivePursuitSpeed = bTwo ? PhaseTwoPursuitSpeed : PursuitSpeed;
	LiveCircleSpeed = bTwo ? PhaseTwoCircleSpeed : CircleSpeed;
	// His poise: phase two needs more to stagger him and shakes a stagger off sooner.
	Combatant->State.Poise.Threshold = bTwo ? PhaseTwoPoiseThreshold : Combatant->PoiseThreshold;
	Combatant->State.Poise.StaggerDuration = bTwo ? PhaseTwoStaggerDuration : Combatant->StaggerDuration;
	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->MaxWalkSpeed = LiveGlideSpeed;
	Move->MaxAcceleration = LiveGlideAcceleration;
	Move->BrakingDecelerationWalking = LiveGlideAcceleration;
}

void ABossCharacter::SetHealthForTesting(float Value)
{
	Combatant->State.Health.Current = Value;
}

void ABossCharacter::RemoveHealthFloorForTesting()
{
	Combatant->State.Health.Floor = 0.f;
}

void ABossCharacter::ApplyDarkeningLook()
{
	Darkening->Settings.bOverride_ColorGain = true;
	Darkening->Settings.ColorGain = FVector4(DarkenGain.R, DarkenGain.G, DarkenGain.B, 1.f);
	Darkening->Settings.bOverride_ColorSaturation = true;
	Darkening->Settings.ColorSaturation = FVector4(DarkenSaturation, DarkenSaturation, DarkenSaturation, 1.f);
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
	Director.SetPauses(CommitPause, Phase == 2 ? PhaseTwoBreather : Breather, ComboStopShare);
	if (Phase == 1)
	{
		Combatant->State.Health.Floor = PhaseTransitionHealth;
	}
	ApplyDarkeningLook();
}
#endif

void ABossCharacter::ForceTransformation()
{
	const EBossState S = States.GetState();
	if (Phase != 1 || S == EBossState::Dormant || S == EBossState::Intro || S == EBossState::Dead || S == EBossState::Transformation)
	{
		return;
	}
	FHealthModel& Health = Combatant->State.Health;
	Health.Current = FMath::Min(Health.Current, Health.Floor);
	CheckTransformationTrigger();
}

void ABossCharacter::KillForDebug()
{
	if (IsDormant() || States.GetState() == EBossState::Dead)
	{
		return;
	}
	Combatant->State.Health.Floor = 0.f;
	Combatant->State.bImmune = false; // even mid-intro or mid-transformation
	FCombatHitContext Lethal;
	Lethal.Damage = Combatant->State.Health.Current + 1.f;
	Lethal.AttackInstanceId = UAttackComponent::AllocateInstanceId();
	FHitRegistry Registry;
	Combatant->ReceiveHit(Lethal, Registry, Player());
}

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
