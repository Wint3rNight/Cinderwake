// Smoke tests for the QA checklist lines (spec section 18) that no other test covered, played live: the camera's
// profiles in a real fight, crossing the phase threshold while he's staggered, back-dodging Delayed Execution with
// no timing, his pathing with you against the wall, and guard camping. Each runs on the fixed step with his rolls
// seeded, so it plays the same way every run.

#include "Tests/SmokeHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

using namespace BossTestSmoke;

namespace
{
	int32 ActionIndex(const ABossCharacter* Boss, const TCHAR* Name)
	{
		const FName Wanted(Name);
		return Boss->Actions.IndexOfByPredicate([Wanted](const FBossAction& A) { return A.Name == Wanted; });
	}

	// Turns the player (and the camera) to face him, so "back" on the stick means away from him.
	void FacePlayerAtBoss(APlayerController* PC, APlayerCharacter* Player, const ABossCharacter* Boss)
	{
		const float Yaw = (Boss->GetActorLocation() - Player->GetActorLocation()).Rotation().Yaw;
		PC->SetControlRotation(FRotator(0.f, Yaw, 0.f));
		Player->SetActorRotation(FRotator(0.f, Yaw, 0.f));
	}

	void TapKey(APlayerController* PC, const FKey& Key)
	{
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Pressed, 1.f));
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Released, 0.f));
	}
}

// ---- The camera's profiles in a real fight ----

struct FCameraWatch
{
	double Start = 0.0;
	double PhaseStart = 0.0;
	int32 Phase = 0;
	bool bSawAttack = false;
	bool bSawRise = false;
	float WidestInSlam = 0.f;
	float WidestInAir = 0.f;
	float HighestLookUpInAir = -90.f;
};

// Judgment Slam's ring pulls the camera out to the wide profile, and it eases back in once the slam is over. In phase
// two, Aerial Execution lifts him and the camera heads for the air profile: further out and allowed to look up at him.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FCameraFollowsHim, FAutomationTestBase*, Test, TSharedRef<FCameraWatch>, Watch);
bool FCameraFollowsHim::Update()
{
	FCameraWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	if (!Player || !Boss)
	{
		Test->AddError(TEXT("no player or boss"));
		return true;
	}
	const double Now = World->GetTimeSeconds();
	if (W.Start <= 0.0)
	{
		Boss->UseSeed(SmokeSeed);
		StartFixedStep();
		W.Start = W.PhaseStart = Now;
	}
	if (Now - W.Start > 90.0)
	{
		Test->AddError(FString::Printf(TEXT("ran out of time in phase %d"), W.Phase));
		return true;
	}
	Player->FindComponentByClass<UCombatantComponent>()->State.bImmune = true;
	const FCameraProfile& Cam = Player->GetCameraNow();
	const FCameraProfiles& Profiles = Player->CameraProfiles;
	const bool bAttacking = Boss->GetStates().GetState() == EBossState::Attack;
	switch (W.Phase)
	{
	case 0:
	{
		if (!SmokeBossReady(Boss))
		{
			return false;
		}
		CentreSmokeBoss(Boss);
		PlaceSmokePlayer(Player, Boss, 500.f, 0.f);
		const int32 Slam = ActionIndex(Boss, TEXT("JudgmentSlam"));
		if (Slam == INDEX_NONE)
		{
			Test->AddError(TEXT("no Judgment Slam"));
			return true;
		}
		if (Boss->ForceAction(Slam))
		{
			W.Phase = 1;
		}
		return false;
	}
	case 1:
		W.WidestInSlam = FMath::Max(W.WidestInSlam, Cam.ArmLength);
		W.bSawAttack |= bAttacking;
		if (!W.bSawAttack || bAttacking)
		{
			return false;
		}
		W.Phase = 2;
		W.PhaseStart = Now;
		return false;
	case 2:
		if (Now - W.PhaseStart < 3.0)
		{
			return false;
		}
		Test->TestTrue(FString::Printf(TEXT("the slam's ring pulled the camera out to the wide profile (%.0f of %.0f cm)"), W.WidestInSlam, Profiles.Wide.ArmLength),
			W.WidestInSlam >= Profiles.Wide.ArmLength - 30.f);
		Test->TestTrue(FString::Printf(TEXT("and it eased back in after (%.0f cm)"), Cam.ArmLength), Cam.ArmLength <= Profiles.Normal.ArmLength + 15.f);
		Boss->ForceTransformation();
		W.Phase = 3;
		return false;
	case 3:
	{
		if (Boss->GetPhase() != 2 || Boss->IsTransforming() || !SmokeBossReady(Boss))
		{
			return false;
		}
		CentreSmokeBoss(Boss);
		PlaceSmokePlayer(Player, Boss, 300.f, 0.f);
		const int32 Aerial = ActionIndex(Boss, TEXT("AerialExecution"));
		if (Aerial == INDEX_NONE)
		{
			Test->AddError(TEXT("no Aerial Execution in phase two"));
			return true;
		}
		if (Boss->ForceAction(Aerial))
		{
			W.Phase = 4;
			W.bSawAttack = false;
		}
		return false;
	}
	default:
		W.bSawAttack |= bAttacking;
		if (Boss->GetAttacks()->GetRiseOffset() > Profiles.AirAbove)
		{
			W.bSawRise = true;
			W.WidestInAir = FMath::Max(W.WidestInAir, Cam.ArmLength);
			W.HighestLookUpInAir = FMath::Max(W.HighestLookUpInAir, Cam.PitchMax);
		}
		if (!W.bSawAttack || bAttacking)
		{
			return false;
		}
		Test->TestTrue(TEXT("Aerial Execution lifted him"), W.bSawRise);
		Test->TestTrue(FString::Printf(TEXT("the camera headed out for the air profile while he was up (%.0f cm)"), W.WidestInAir),
			W.WidestInAir >= Profiles.Normal.ArmLength + 40.f);
		Test->TestTrue(FString::Printf(TEXT("and was allowed to look up at him (%.0f deg)"), W.HighestLookUpInAir),
			W.HighestLookUpInAir >= Profiles.Normal.PitchMax + 5.f);
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeCameraProfiles, "BossTest.Smoke.CameraProfiles", SmokeTestFlags)
bool FSmokeCameraProfiles::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FCameraFollowsHim(this, MakeShared<FCameraWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndFixedStep());
	ADD_LATENT_AUTOMATION_COMMAND(FCheckNoTimeouts(this));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

// ---- Crossing the phase threshold while he's staggered ----

struct FThresholdWatch
{
	double Start = 0.0;
	double PhaseStart = 0.0;
	double StaggerStart = 0.0;
	int32 Phase = 0;
	bool bAtFloor = false;
};

// He's staggered just above the threshold and your light takes him past it. The stagger plays out in full (the
// transformation doesn't cut it short), then the transformation starts as it ends.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FThresholdInStagger, FAutomationTestBase*, Test, TSharedRef<FThresholdWatch>, Watch);
bool FThresholdInStagger::Update()
{
	FThresholdWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	if (!PC || !Player || !Boss)
	{
		Test->AddError(TEXT("no player or boss"));
		return true;
	}
	const double Now = World->GetTimeSeconds();
	if (W.Start <= 0.0)
	{
		Boss->UseSeed(SmokeSeed);
		StartFixedStep();
		W.Start = W.PhaseStart = Now;
	}
	if (Now - W.Start > 30.0)
	{
		Test->AddError(FString::Printf(TEXT("ran out of time in phase %d"), W.Phase));
		return true;
	}
	Player->FindComponentByClass<UCombatantComponent>()->State.bImmune = true;
	const EBossState S = Boss->GetStates().GetState();
	switch (W.Phase)
	{
	case 0:
		if (!SmokeBossReady(Boss))
		{
			return false;
		}
		CentreSmokeBoss(Boss);
		PlaceSmokePlayer(Player, Boss, 100.f, 0.f);
		FacePlayerAtBoss(PC, Player, Boss);
		Boss->SetHealthForTesting(Boss->PhaseTransitionHealth() + 20.f);
		Boss->ForceStagger();
		W.Phase = 1;
		W.PhaseStart = Now;
		return false;
	case 1:
		if (S != EBossState::Stagger)
		{
			if (Now - W.PhaseStart > 1.0)
			{
				Test->AddError(TEXT("he never staggered"));
				return true;
			}
			return false;
		}
		W.StaggerStart = Now;
		TapKey(PC, EKeys::LeftMouseButton);
		W.Phase = 2;
		return false;
	case 2:
		W.bAtFloor |= Boss->GetCombatant()->State.Health.IsAtFloor();
		if (S == EBossState::Stagger)
		{
			return false;
		}
		Test->TestTrue(TEXT("your hit took him to the threshold while he was staggered"), W.bAtFloor);
		Test->TestTrue(FString::Printf(TEXT("the stagger played out in full (%.2f s of %.2f)"), Now - W.StaggerStart, Boss->GetCombatant()->StaggerDuration),
			Now - W.StaggerStart >= Boss->GetCombatant()->StaggerDuration - 0.1);
		W.Phase = 3;
		W.PhaseStart = Now;
		return false;
	default:
		if (S != EBossState::Transformation && Now - W.PhaseStart < 1.0)
		{
			return false;
		}
		Test->TestEqual(TEXT("the transformation started as the stagger ended"), S, EBossState::Transformation);
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeThresholdInStagger, "BossTest.Smoke.ThresholdInStagger", SmokeTestFlags)
bool FSmokeThresholdInStagger::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FThresholdInStagger(this, MakeShared<FThresholdWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndFixedStep());
	ADD_LATENT_AUTOMATION_COMMAND(FCheckNoTimeouts(this));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

// ---- Back-dodging Delayed Execution with no timing ----

struct FBackDodgeWatch
{
	double Start = 0.0;
	double PhaseStart = 0.0;
	int32 Phase = 0;
	int32 Try = 0;
	float HealthBefore = 0.f;
	float EdgeAtActive = -1.f;
	bool bSawActive = false;
	TArray<FString> Results;
	int32 Caught = 0;
	int32 EscapedClose = 0;
};

// The panic answer to Delayed Execution: from 1.5, 2 and 2.5 m, dodge straight back the moment his windup starts. Phase
// one keeps its attacks outrunnable, so a back-dodge may escape, but then it must leave you too far away to punish him
// (more than 2.5 m when the hammer comes down). Being caught is fine too. Escaping and staying close is not.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FBackDodgeDelayed, FAutomationTestBase*, Test, TSharedRef<FBackDodgeWatch>, Watch);
bool FBackDodgeDelayed::Update()
{
	static const float Distances[] = { 150.f, 200.f, 250.f };
	FBackDodgeWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	if (!PC || !Player || !Boss)
	{
		Test->AddError(TEXT("no player or boss"));
		return true;
	}
	const double Now = World->GetTimeSeconds();
	if (W.Start <= 0.0)
	{
		Boss->UseSeed(SmokeSeed);
		StartFixedStep();
		W.Start = W.PhaseStart = Now;
	}
	if (Now - W.Start > 60.0)
	{
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::S, IE_Released, 0.f));
		Test->AddError(FString::Printf(TEXT("ran out of time on try %d, phase %d"), W.Try, W.Phase));
		return true;
	}
	UCombatantComponent* Mine = Player->FindComponentByClass<UCombatantComponent>();
	const UAttackComponent* Attacks = Boss->GetAttacks();
	const UAttackDefinition* Current = Attacks->IsAttacking() ? Attacks->GetCurrent() : nullptr;
	const bool bDelayed = Current && Current->GetName() == TEXT("DA_DelayedExecution");
	switch (W.Phase)
	{
	case 0:
	{
		if (W.Try >= UE_ARRAY_COUNT(Distances))
		{
			for (const FString& R : W.Results)
			{
				Test->AddInfo(R);
			}
			UE_LOG(LogBossTest, Display, TEXT("BossTest: back-dodging Delayed Execution: %s"), *FString::Join(W.Results, TEXT("; ")));
			Test->TestEqual(TEXT("no back-dodge escaped him and stayed close enough to punish"), W.EscapedClose, 0);
			return true;
		}
		if (!SmokeBossReady(Boss) || Now - W.PhaseStart < 1.5)
		{
			return false; // a moment between tries, so the last one's recovery is over
		}
		CentreSmokeBoss(Boss);
		PlaceSmokePlayer(Player, Boss, Distances[W.Try], 0.f);
		FacePlayerAtBoss(PC, Player, Boss);
		Mine->State.Health.Current = Mine->State.Health.Max();
		Player->SetStaminaForTesting(100.f);
		W.HealthBefore = Mine->State.Health.Current;
		W.EdgeAtActive = -1.f;
		W.bSawActive = false;
		const int32 Delayed = ActionIndex(Boss, TEXT("DelayedExecution"));
		if (Delayed == INDEX_NONE)
		{
			Test->AddError(TEXT("no Delayed Execution"));
			return true;
		}
		if (Boss->ForceAction(Delayed))
		{
			W.Phase = 1;
		}
		return false;
	}
	case 1:
		if (!bDelayed)
		{
			return false;
		}
		// His windup has started: back on the stick, and the dodge on the next frame.
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::S, IE_Pressed, 1.f));
		W.Phase = 2;
		return false;
	case 2:
		TapKey(PC, EKeys::SpaceBar);
		W.Phase = 3;
		W.PhaseStart = Now;
		return false;
	case 3:
		if (Now - W.PhaseStart > 0.6)
		{
			PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::S, IE_Released, 0.f));
			W.Phase = 4;
		}
		return false;
	default:
		if (bDelayed && Attacks->GetSample().Phase == EAttackPhase::Active && !W.bSawActive)
		{
			W.bSawActive = true;
			W.EdgeAtActive = SmokeEdge(Player, Boss);
		}
		if (bDelayed || Boss->GetStates().GetState() == EBossState::Attack)
		{
			return false;
		}
		{
			const bool bCaught = Mine->State.Health.Current < W.HealthBefore;
			W.Caught += bCaught ? 1 : 0;
			const bool bEscapedClose = !bCaught && W.EdgeAtActive >= 0.f && W.EdgeAtActive <= 250.f;
			W.EscapedClose += bEscapedClose ? 1 : 0;
			W.Results.Add(FString::Printf(TEXT("from %.1f m: %s, %.1f m away as the hammer came down"), Distances[W.Try] / 100.f,
				bCaught ? TEXT("caught") : TEXT("escaped"), W.EdgeAtActive / 100.f));
		}
		++W.Try;
		W.Phase = 0;
		W.PhaseStart = Now;
		return false;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeBackDodgeDelayed, "BossTest.Smoke.BackDodgeDelayed", SmokeTestFlags)
bool FSmokeBackDodgeDelayed::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FBackDodgeDelayed(this, MakeShared<FBackDodgeWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndFixedStep());
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

// ---- His pathing near the wall ----

struct FWallWatch
{
	bool bSameFight = false;
	double Start = 0.0;
	double SpotStart = 0.0;
	double NextSample = 0.0;
	int32 Spot = -1;
	bool bPlaced = false;
	int32 Timeouts = 0;
	double FirstAttack = -1.0;
	int32 Attacks = 0;
	bool bWasAttacking = false;
	int32 Stalls = 0;
	FVector SampledAt = FVector::ZeroVector;
	FVector LastAt = FVector::ZeroVector;
	float PathLength = 0.f;  // how far he travelled since the last sample (there and back counts)
	bool bMovingAllWindow = true; // he meant to move on every frame since the last sample
	float LastYaw = 0.f;
	float LastTurn = 0.f;
	int32 Flips = 0;
	float MovingTime = 0.f;
	TArray<FString> Results;
	TArray<FString> StallNotes;
};

// You stand with your back to the arena's wall at four places round it, then strafe along it at two more, for 12 s
// each, with his AI on. At every place he starts an attack within 6 s and attacks at least twice, never stands stuck
// while he means to move (travelling under 10 cm in a half second he spent moving), and his heading doesn't shake
// back and forth.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FWallFight, FAutomationTestBase*, Test, TSharedRef<FWallWatch>, Watch);
bool FWallFight::Update()
{
	struct FSpot { float Angle; const TCHAR* Strafe; };
	static const FSpot Spots[] = { { 0.f, nullptr }, { 90.f, nullptr }, { 180.f, nullptr }, { 270.f, nullptr }, { 45.f, TEXT("D") }, { 225.f, TEXT("A") } };
	FWallWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	if (!PC || !Player || !Boss)
	{
		Test->AddError(TEXT("no player or boss"));
		return true;
	}
	const double Now = World->GetTimeSeconds();
	if (W.Start <= 0.0 && !StartSameFight(W.bSameFight, World, Boss))
	{
		return false;
	}
	auto StrafeKey = [](int32 Spot) { return Spots[Spot].Strafe == nullptr ? FKey() : FString(Spots[Spot].Strafe) == TEXT("D") ? EKeys::D : EKeys::A; };
	if (W.Start <= 0.0)
	{
		W.Start = Now;
		W.Timeouts = Boss->GetStates().GetTimeoutCount();
		if (!Boss->bAIEnabled)
		{
			Boss->ToggleAI();
		}
	}
	if (Now - W.Start > 200.0)
	{
		Test->AddError(FString::Printf(TEXT("ran out of time at place %d"), W.Spot));
		return true;
	}
	UCombatantComponent* Mine = Player->FindComponentByClass<UCombatantComponent>();
	Mine->State.bImmune = true;
	const EBossState S = Boss->GetStates().GetState();
	const FVector Centre = Boss->GetArenaCentre();

	// This place is done: write down how he did.
	if (W.bPlaced && Now - W.SpotStart >= 12.0)
	{
		if (StrafeKey(W.Spot).IsValid())
		{
			PC->InputKey(FInputKeyEventArgs::CreateSimulated(StrafeKey(W.Spot), IE_Released, 0.f));
		}
		const float FlipsPerSecond = W.MovingTime > 0.5f ? W.Flips / W.MovingTime : 0.f;
		const FString Where = FString::Printf(TEXT("%s at %.0f deg"), Spots[W.Spot].Strafe ? TEXT("strafing along the wall") : TEXT("backed against the wall"), Spots[W.Spot].Angle);
		W.Results.Add(FString::Printf(TEXT("%s: first attack after %.1f s, %d attacks, %d stalls, heading flips %.1f/s while moving"), *Where,
			W.FirstAttack, W.Attacks, W.Stalls, FlipsPerSecond));
		Test->TestTrue(FString::Printf(TEXT("%s: he attacked within 6 s (%.1f)"), *Where, W.FirstAttack), W.FirstAttack >= 0.0 && W.FirstAttack <= 6.0);
		Test->TestTrue(FString::Printf(TEXT("%s: at least twice in 12 s (%d)"), *Where, W.Attacks), W.Attacks >= 2);
		Test->TestTrue(FString::Printf(TEXT("%s: never stuck while moving (%d stalls)"), *Where, W.Stalls), W.Stalls == 0);
		Test->TestTrue(FString::Printf(TEXT("%s: his heading doesn't shake (%.1f flips a second)"), *Where, FlipsPerSecond), FlipsPerSecond <= 2.f);
		W.bPlaced = false;
		if (W.Spot + 1 >= UE_ARRAY_COUNT(Spots))
		{
			for (const FString& R : W.Results)
			{
				Test->AddInfo(R);
			}
			UE_LOG(LogBossTest, Display, TEXT("BossTest wall: %s"), *FString::Join(W.Results, TEXT("; ")));
			for (const FString& N : W.StallNotes)
			{
				UE_LOG(LogBossTest, Display, TEXT("BossTest wall stall: %s"), *N);
			}
			Test->TestEqual(TEXT("no state of his timed out"), Boss->GetStates().GetTimeoutCount(), W.Timeouts);
			return true;
		}
	}
	// The next place: wait for him to finish what he's doing, then put both of you there.
	if (!W.bPlaced)
	{
		if (S == EBossState::Attack || S == EBossState::Stagger || S == EBossState::Reading)
		{
			return false;
		}
		++W.Spot;
		const FVector Out = FVector::ForwardVector.RotateAngleAxis(Spots[W.Spot].Angle, FVector::UpVector);
		const FVector PlayerAt(Centre.X + Out.X * 1330.f, Centre.Y + Out.Y * 1330.f, Player->GetActorLocation().Z);
		const FVector BossAt(Centre.X + Out.X * 650.f, Centre.Y + Out.Y * 650.f, Boss->GetActorLocation().Z);
		Player->SetActorLocation(PlayerAt, false, nullptr, ETeleportType::TeleportPhysics);
		Player->GetCharacterMovement()->StopMovementImmediately();
		Boss->SetActorLocation(BossAt, false, nullptr, ETeleportType::TeleportPhysics);
		Boss->SetActorRotation(FRotator(0.f, Out.Rotation().Yaw, 0.f));
		Boss->GetCharacterMovement()->StopMovementImmediately();
		const float Inward = (-Out).Rotation().Yaw;
		PC->SetControlRotation(FRotator(0.f, Inward, 0.f));
		Player->SetActorRotation(FRotator(0.f, Inward, 0.f));
		if (StrafeKey(W.Spot).IsValid())
		{
			PC->InputKey(FInputKeyEventArgs::CreateSimulated(StrafeKey(W.Spot), IE_Pressed, 1.f));
		}
		W.bPlaced = true;
		W.SpotStart = W.NextSample = Now;
		W.FirstAttack = -1.0;
		W.Attacks = W.Stalls = W.Flips = 0;
		W.MovingTime = 0.f;
		W.bWasAttacking = false;
		W.SampledAt = W.LastAt = Boss->GetActorLocation();
		W.PathLength = 0.f;
		W.bMovingAllWindow = false;
		W.LastYaw = Boss->GetActorRotation().Yaw;
		W.LastTurn = 0.f;
		return false;
	}

	// While strafing, keep facing the middle so the key runs along the wall.
	if (Spots[W.Spot].Strafe)
	{
		const float Inward = (Centre - Player->GetActorLocation()).Rotation().Yaw;
		PC->SetControlRotation(FRotator(0.f, Inward, 0.f));
	}
	const bool bAttacking = S == EBossState::Attack;
	if (bAttacking && !W.bWasAttacking)
	{
		++W.Attacks;
		if (W.FirstAttack < 0.0)
		{
			W.FirstAttack = Now - W.SpotStart;
		}
	}
	W.bWasAttacking = bAttacking;
	const bool bMoving = S == EBossState::Approach || S == EBossState::Circle || S == EBossState::Reposition;
	const float Dt = 1.f / 60.f;
	const float Yaw = Boss->GetActorRotation().Yaw;
	const float Turn = FMath::FindDeltaAngleDegrees(W.LastYaw, Yaw) / Dt;
	if (bMoving)
	{
		W.MovingTime += Dt;
		// A flip: turning one way faster than 30 deg/s, then the other way.
		if (FMath::Abs(Turn) > 30.f && FMath::Abs(W.LastTurn) > 30.f && FMath::Sign(Turn) != FMath::Sign(W.LastTurn))
		{
			++W.Flips;
		}
	}
	W.LastYaw = Yaw;
	W.LastTurn = FMath::Abs(Turn) > 30.f ? Turn : W.LastTurn;
	W.PathLength += FVector::Dist2D(Boss->GetActorLocation(), W.LastAt);
	W.LastAt = Boss->GetActorLocation();
	W.bMovingAllWindow &= bMoving;
	if (Now >= W.NextSample + 0.5)
	{
		const float Gap = SmokeEdge(Player, Boss);
		// Stuck: meant to move but travelled almost nothing, and wasn't simply already on top of you. Turning back at
		// the wall still counts as travelling.
		if (W.bMovingAllWindow && W.PathLength < 10.f && Gap > 150.f)
		{
			++W.Stalls;
			W.StallNotes.Add(FString::Printf(TEXT("place %d at %.1f s: %s, %.0f cm travelled, %.1f m from you, %.1f m from the middle"), W.Spot,
				Now - W.SpotStart, FBossStateMachine::StateName(S), W.PathLength, Gap / 100.f, FVector::Dist2D(Boss->GetActorLocation(), Centre) / 100.f));
		}
		W.SampledAt = Boss->GetActorLocation();
		W.PathLength = 0.f;
		W.bMovingAllWindow = true;
		W.NextSample = Now;
	}
	return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeWallFight, "BossTest.Smoke.WallFight", SmokeTestFlags)
bool FSmokeWallFight::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FWallFight(this, MakeShared<FWallWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndFixedStep());
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

// ---- Guard camping ----

struct FGuardCampWatch
{
	bool bSameFight = false;
	double Start = 0.0;
	int32 Timeouts = 0;
	int32 Attacks = 0;
	bool bWasAttacking = false;
	int32 Breaks = 0;
	int32 Blocks = 0;
	EPlayerState Last = EPlayerState::Free;
	double FirstBreak = -1.0;
	bool bGuardHeld = false;
};

// You stand 2 m in front of him, locked on, holding guard for 30 s and raising it again whenever it drops, with his AI
// on. Blocks cost stamina and a held guard stops it coming back, so the guard has to break at least once, and he has to
// keep attacking instead of waiting you out.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FGuardCamp, FAutomationTestBase*, Test, TSharedRef<FGuardCampWatch>, Watch);
bool FGuardCamp::Update()
{
	FGuardCampWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	if (!PC || !Player || !Boss)
	{
		Test->AddError(TEXT("no player or boss"));
		return true;
	}
	const double Now = World->GetTimeSeconds();
	if (W.Start <= 0.0 && !StartSameFight(W.bSameFight, World, Boss))
	{
		return false;
	}
	if (W.Start <= 0.0)
	{
		W.Start = Now;
		W.Timeouts = Boss->GetStates().GetTimeoutCount();
		if (!Boss->bAIEnabled)
		{
			Boss->ToggleAI();
		}
		PlaceSmokePlayer(Player, Boss, 200.f, 0.f);
		FacePlayerAtBoss(PC, Player, Boss);
		if (!Player->IsLockedOn())
		{
			TapKey(PC, EKeys::Tab);
		}
	}
	UCombatantComponent* Mine = Player->FindComponentByClass<UCombatantComponent>();
	Mine->State.Health.Current = Mine->State.Health.Max(); // the guard is what's tested, not your health
	const EPlayerState PS = Player->GetActions().GetState();
	if (PS == EPlayerState::GuardBroken && W.Last != EPlayerState::GuardBroken)
	{
		++W.Breaks;
		if (W.FirstBreak < 0.0)
		{
			W.FirstBreak = Now - W.Start;
		}
	}
	W.Blocks += PS == EPlayerState::BlockStun && W.Last != EPlayerState::BlockStun ? 1 : 0;
	W.Last = PS;
	const bool bAttacking = Boss->GetStates().GetState() == EBossState::Attack;
	W.Attacks += bAttacking && !W.bWasAttacking ? 1 : 0;
	W.bWasAttacking = bAttacking;
	// Raise the guard again whenever you're free: let go and press, since a held key doesn't count as a new press.
	if (PS == EPlayerState::Free)
	{
		if (W.bGuardHeld)
		{
			PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Q, IE_Released, 0.f));
		}
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Q, IE_Pressed, 1.f));
		W.bGuardHeld = true;
	}
	if (Now - W.Start < 30.0)
	{
		return false;
	}
	if (W.bGuardHeld)
	{
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Q, IE_Released, 0.f));
	}
	const FString Summary = FString::Printf(TEXT("30 s of guard: %d of his attacks, %d blocks, %d guard breaks (first after %.1f s)"), W.Attacks, W.Blocks, W.Breaks, W.FirstBreak);
	Test->AddInfo(Summary);
	UE_LOG(LogBossTest, Display, TEXT("BossTest guard camping: %s"), *Summary);
	Test->TestTrue(TEXT("the guard broke at least once"), W.Breaks >= 1);
	Test->TestTrue(FString::Printf(TEXT("he kept attacking (%d)"), W.Attacks), W.Attacks >= 6);
	Test->TestEqual(TEXT("no state of his timed out"), Boss->GetStates().GetTimeoutCount(), W.Timeouts);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeGuardCamp, "BossTest.Smoke.GuardCamping", SmokeTestFlags)
bool FSmokeGuardCamp::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FGuardCamp(this, MakeShared<FGuardCampWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndFixedStep());
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif
