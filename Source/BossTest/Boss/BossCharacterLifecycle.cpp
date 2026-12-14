// The boss's life in the fight: dormant until you come close, waking, the reset after a death, and the
// transformation into phase two.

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
	CurrentMove = EBossMove::Wait;
	Director.Reset(); // bands, cooldowns, history: a retry starts clean
	Analyzer.Reset(); // and he forgets your habits
	FlinchStart = -100.0;
	FlinchAmplitude = 0.f;
	bPlayerLandedHit = false;
	bHealWasSeen = false;
	LastSeenState = 0;
	LastPlayerStateTime = 0.f;
	// A swing cut off by the reset isn't a whiff, so its record goes without a log line; the string and the clocks on
	// what he saw you do start fresh too.
	Swing = FSwingRecord();
	StringLength = 0;
	LastSidestepTime = -1000.0;
	LastPlayerAttackTime = -100.0;
	LastPlayerAttackStart = -100.0;
	LastPlayerHealStart = -100.0;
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
	SeedRolls(); // a retry starts its own rolls (the same ones with a fixed seed)
	NextVolleyTime = 0.0;
	bVolleyAtStringEnd = false;
	LastOwnHitTime = -100.0;
	LastReadySouls = 0;
	SoulsLowSince = -1.0;
	bRecoveringSent = false;
	Combatant->ResetCombatant();
	// Phase one again: his own moves, the floor back at 60%, his own movement and poise, no darkening, no effects.
	ClearTransformationEffects(true);
	SetExposed(false);
	Phase = 1;
	Actions = PhaseOneActions;
	SelectedAction = 0;
	InitDirector();
	Combatant->ApplyTuning();
	bTransformPending = false;
	TransformTime = 0.f;
	LastBeatTime = -1.f;
	ApplyPhaseValues(1);
	Combatant->State.Health.Floor = PhaseTransitionHealth();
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
	StopGlide();
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->DisableMovement();
	Combatant->State.bImmune = true;
	if (WakeClip)
	{
		// There from the start, kneeling with the hammer planted (the wake clip held at its kneel), embers rising off
		// him: solid, but nothing hurts him until he wakes.
		SetActorHiddenInGame(false);
		SetActorEnableCollision(true);
		if (UAnimMontage* Kneel = PlayClipEased(WakeClip, 1.f, 0.f, 0.3f))
		{
			UAnimInstance* Anim = GetMesh()->GetAnimInstance();
			Anim->Montage_SetPosition(Kneel, DormantPoseAt);
			Anim->Montage_Pause(Kneel);
		}
		if (DormantEmbersEffect && !DormantEmbersFX)
		{
			DormantEmbersFX = UGameplayStatics::SpawnEmitterAttached(DormantEmbersEffect, GetMesh(), NAME_None, FVector::ZeroVector, FRotator::ZeroRotator,
				EAttachLocation::KeepRelativeOffset, false);
		}
	}
	else
	{
		// Not here yet: hidden, nothing to bump into or hit.
		SetActorHiddenInGame(true);
		SetActorEnableCollision(false);
	}
	if (DormantMarkerEffect && !DormantFX)
	{
		DormantFX = UGameplayStatics::SpawnEmitterAtLocation(GetWorld(), DormantMarkerEffect, HomeTransform.GetLocation(), FRotator::ZeroRotator,
			FVector(1.f), true);
	}
	UE_LOG(LogBossTest, Log, TEXT("Sevarog: dormant"));
}

bool ABossCharacter::IsKneeling() const
{
	const UAnimInstance* Anim = GetMesh()->GetAnimInstance();
	return IsDormant() && WakeClip && !IsHidden() && Anim && ClipMontage && Anim->Montage_IsActive(ClipMontage) && !Anim->Montage_IsPlaying(ClipMontage)
		&& FMath::IsNearlyEqual(Anim->Montage_GetPosition(ClipMontage), DormantPoseAt, 0.05f);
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
	if (DormantEmbersFX)
	{
		DormantEmbersFX->Deactivate();
		DormantEmbersFX = nullptr;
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
	OnWake(bRetry);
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
		PauseLength = CommitPause;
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
	// Phase two's own moves and strings; his cooldowns and history start over, the analyzer keeps your habits.
	if (PhaseTwoActions.Num() > 0)
	{
		Actions = PhaseTwoActions;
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
	// How your hits look on him: ash and embers, then soul torn off him.
	Combatant->OwnHitEffects = bTwo ? PhaseTwoHitEffects : PhaseOneHitEffects;
	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->MaxWalkSpeed = LiveGlideSpeed;
	Move->MaxAcceleration = LiveGlideAcceleration;
	Move->BrakingDecelerationWalking = LiveGlideAcceleration;
}

void ABossCharacter::ApplyDarkeningLook()
{
	Darkening->Settings.bOverride_ColorGain = true;
	Darkening->Settings.ColorGain = FVector4(DarkenGain.R, DarkenGain.G, DarkenGain.B, 1.f);
	Darkening->Settings.bOverride_ColorSaturation = true;
	Darkening->Settings.ColorSaturation = FVector4(DarkenSaturation, DarkenSaturation, DarkenSaturation, 1.f);
}
