// How the boss moves between attacks: walking or gliding toward you, turning in place, and facing his target.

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
	constexpr float FacingTolerance = 20.f; // degrees: close enough to stop turning in place
}

void ABossCharacter::TickApproach(float DeltaSeconds)
{
	ACharacter* P = Player();
	if (!P || PlayerDown())
	{
		States.Complete(EBossState::Evaluate, TEXT("player gone or down"));
		return;
	}
	if (States.GetStateTime() >= MoveLength)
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
