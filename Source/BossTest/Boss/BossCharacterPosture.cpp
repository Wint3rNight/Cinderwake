// The boss's stagger, his posture break and the finishing blow you can land on him while he's slumped.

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
		PauseLength = CommitPause;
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
	In.bBeatBroken = Director.WasBeatBroken();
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
	else if (LastPlayerAttackStart > PostureStartTime && bNearEnough && NowS - LastPlayerAttackStart >= Analyzer.GetPerceptionDelay())
	{
		End = TEXT("you attacked"); // seen a moment late, so attacking him mid-circle can't land for free
	}
	else if (LastPlayerHealStart > PostureStartTime && NowS - LastPlayerHealStart >= Analyzer.GetPerceptionDelay())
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
	// He stands up at the same moment wherever in the window the finisher started, never sooner than the stagger would
	// have ended anyway. Only a late one holds him down longer, just until it has landed: by then you're still busy with
	// the blow itself, so waiting buys no extra time.
	const FPoiseModel& Poise = Combatant->State.Poise;
	const float StandUp = HasStunClips() ? StunEndClip->GetPlayLength() / FMath::Max(StunEndRate, 0.01f) : 0.f;
	const float Length = FMath::Max3(FinisherStaggerLength, Poise.StaggerElapsed() + Poise.StaggerRemaining(), Poise.StaggerElapsed() + FinisherHoldsHim + StandUp);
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
