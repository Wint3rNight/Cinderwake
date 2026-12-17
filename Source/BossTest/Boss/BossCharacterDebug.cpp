// The boss's debug overlay, debug keys and test hooks.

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
		Lines.Add(FString::Printf(TEXT("  action %s  |  band %s, %s%s  |  key 3 forces: %s (4 picks the next)%s"),
			Actions.IsValidIndex(CurrentAction) ? *Actions[CurrentAction].Name.ToString() : TEXT("-"),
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
	return Actions.IsValidIndex(SelectedAction) ? Actions[SelectedAction].Name : FName(TEXT("-"));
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
	return StartAction(Index, TEXT("forced"), EBossPriority::Scripted, Variant);
}

void ABossCharacter::UseSeed(int32 NewSeed)
{
	Seed = NewSeed;
	SeedRolls();
	MetMoves.Reset(); // the same fight starts with nothing met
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
	}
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

void ABossCharacter::SetHealthForTesting(float Value)
{
	Combatant->State.Health.Current = Value;
}

void ABossCharacter::RemoveHealthFloorForTesting()
{
	Combatant->State.Health.Floor = 0.f;
}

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
