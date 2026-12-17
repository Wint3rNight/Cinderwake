// Smoke tests of Sevarog's phase one, played live: every action, his deliveries, the director, strings, the
// camera passing through him, the finisher, the aura circle, reading your habits and how hits land.

#include "Tests/SmokeHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

using namespace BossTestSmoke;

// ---- Played live: his phase-one actions ----

struct FActionsWatch
{
	double Start = 0.0;
	double ActionStart = 0.0;
	int32 Index = 0;
	bool bForced = false;
	bool bSawActive = false;
	bool bSawDelivery = false;
	int32 Timeouts = 0;
};

// Forces each action in turn with the player (immune, so nothing ends early) placed inside its range, and checks it
// reaches its hit window and ends by itself, without a timeout.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FForceEachAction, FAutomationTestBase*, Test, TSharedRef<FActionsWatch>, Watch);
bool FForceEachAction::Update()
{
	FActionsWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	if (!Player || !Boss)
	{
		Test->AddError(TEXT("no player or boss"));
		return true;
	}
	if (W.Start <= 0.0)
	{
		W.Start = FPlatformTime::Seconds();
		W.Timeouts = Boss->GetStates().GetTimeoutCount();
	}
	if (FPlatformTime::Seconds() - W.Start > 90.0)
	{
		Test->AddError(FString::Printf(TEXT("ran out of time at action %d"), W.Index));
		return true;
	}
	if (W.Index >= Boss->GetActionCount())
	{
		Test->TestEqual(TEXT("nine actions"), Boss->GetActionCount(), 9);
		Test->TestEqual(TEXT("no timeouts"), Boss->GetStates().GetTimeoutCount(), W.Timeouts);
		return true;
	}
	if (!W.bForced)
	{
		if (!SmokeBossReady(Boss))
		{
			return false;
		}
		Player->FindComponentByClass<UCombatantComponent>()->State.bImmune = true;
		CentreSmokeBoss(Boss); // the last move may have carried him to the wall
		const float Edges[] = { 250.f, 250.f, 200.f, 250.f, 250.f, 200.f, 450.f, 500.f, 700.f };
		PlaceSmokePlayer(Player, Boss, Edges[FMath::Min(W.Index, 8)], 0.f);
		W.bForced = Boss->ForceAction(W.Index);
		W.bSawActive = W.bSawDelivery = false;
		W.ActionStart = FPlatformTime::Seconds();
		return false;
	}
	const EBossState S = Boss->GetStates().GetState();
	if (S == EBossState::Attack)
	{
		W.bSawActive |= Boss->GetAttacks()->GetSample().Phase == EAttackPhase::Active;
		W.bSawDelivery |= Boss->GetDelivery()->GetLiveCount() > 0;
		if (FPlatformTime::Seconds() - W.ActionStart > 8.0)
		{
			Test->AddError(FString::Printf(TEXT("action %d never ended"), W.Index));
			return true;
		}
		return false;
	}
	const FString Name = Boss->GetActionCount() > W.Index ? FString::FromInt(W.Index) : TEXT("?");
	Test->TestTrue(FString::Printf(TEXT("action %s reached its hit window"), *Name), W.bSawActive);
	if (W.Index == 6 || W.Index == 7)
	{
		Test->TestTrue(FString::Printf(TEXT("action %s launched its delivery"), *Name), W.bSawDelivery);
	}
	++W.Index;
	W.bForced = false;
	return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeBossActions, "BossTest.Smoke.BossActions", SmokeTestFlags)
bool FSmokeBossActions::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FForceEachAction(this, MakeShared<FActionsWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

struct FDeliveryWatch
{
	double Start = 0.0;
	double PhaseStart = 0.0;
	int32 Phase = 0;
	float Health = 0.f;
};

// Judgment Slam comes to a player standing 7.5 m away and the hammer hits (its ring alone is in SlamFollows); Soul
// Mark's grasp takes damage and a fragment; a reset with a ring in flight leaves nothing behind and no hit afterwards.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FDeliveriesLive, FAutomationTestBase*, Test, TSharedRef<FDeliveryWatch>, Watch);
bool FDeliveriesLive::Update()
{
	FDeliveryWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	if (!Player || !Boss)
	{
		Test->AddError(TEXT("no player or boss"));
		return true;
	}
	const double Now = FPlatformTime::Seconds();
	if (W.Start <= 0.0)
	{
		W.Start = Now;
	}
	if (Now - W.Start > 60.0)
	{
		Test->AddError(FString::Printf(TEXT("ran out of time in phase %d"), W.Phase));
		return true;
	}
	const FCombatantState& P = Player->GetCombatant()->State;
	const UDeliveryComponent* Delivery = Boss->GetDelivery();
	auto Force = [&](int32 Action, float Edge)
	{
		PlaceSmokePlayer(Player, Boss, Edge, 0.f);
		W.Health = P.Health.Current;
		W.PhaseStart = Now;
		return Boss->ForceAction(Action);
	};
	switch (W.Phase)
	{
	case 0: // Judgment Slam from 7.5 m: standing still, he reaches you
		if (SmokeBossReady(Boss) && Force(6, 750.f))
		{
			W.Phase = 1;
		}
		return false;
	case 1:
		if (Boss->GetStates().GetState() == EBossState::Attack || Delivery->GetLiveCount() > 0)
		{
			return false;
		}
		Test->TestEqual(TEXT("the hammer hit for 60"), W.Health - P.Health.Current, 60.f, 0.5f);
		W.Phase = 2;
		return false;
	case 2: // Soul Mark from 6 m
		if (SmokeBossReady(Boss) && Now - W.PhaseStart > 2.0 && Force(7, 600.f))
		{
			W.Phase = 3;
		}
		return false;
	case 3:
		if (Boss->GetStates().GetState() == EBossState::Attack || Delivery->GetLiveCount() > 0)
		{
			return false;
		}
		Test->TestEqual(TEXT("the soul grasp hit for 30"), W.Health - P.Health.Current, 30.f, 0.5f);
		Test->TestEqual(TEXT("and took a fragment"), P.Health.Fragments, 1);
		W.Phase = 4;
		return false;
	case 4: // Judgment Slam again; reset the boss while the ring is out
		if (SmokeBossReady(Boss) && Now - W.PhaseStart > 2.0 && Force(6, 750.f))
		{
			W.Phase = 5;
		}
		return false;
	case 5:
		if (Delivery->GetLiveCount() == 0)
		{
			if (Now - W.PhaseStart > 6.0)
			{
				Test->AddError(TEXT("the second ring never launched"));
				return true;
			}
			return false;
		}
		W.Health = P.Health.Current;
		Boss->ResetBoss();
		Test->TestEqual(TEXT("a reset clears the ring"), Delivery->GetLiveCount(), 0);
		Test->TestEqual(TEXT("and every effect it spawned"), Delivery->GetEffectCount(), 0);
		W.PhaseStart = Now;
		W.Phase = 6;
		return false;
	default:
		if (Now - W.PhaseStart < 1.0)
		{
			return false;
		}
		Test->TestEqual(TEXT("no hit after the reset"), P.Health.Current, W.Health, 0.5f);
		return true;
	}
}

// ---- Played live: the warning rings before his bursts ----

struct FWarningWatch
{
	double Start = 0.0;
	int32 Step = 0;
	bool bForced = false;
	int32 RingsBefore = 0;
	float FirstGlowAt = -1.f;   // attack seconds the warning first showed
	float GlowAtHit = 0.f;      // how bright it was just before the burst went off
	FVector WarnedAt = FVector::ZeroVector;
	float WarnedRadius = 0.f;
	double HitAt = 0.0;
};

// Judgment Slam (a shockwave from where the hammer lands) and, in phase two, Soul Eruption (a burst from him): the
// warning ring shows from early in the windup, is at full brightness by the hit, has the burst's full reach, sits
// where the burst really starts, and is gone half a second after.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FWatchWarningRings, FAutomationTestBase*, Test, TSharedRef<FWarningWatch>, Watch);
bool FWatchWarningRings::Update()
{
	FWarningWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	if (!Player || !Boss)
	{
		Test->AddError(TEXT("no player or boss"));
		return true;
	}
	const double Now = FPlatformTime::Seconds();
	if (W.Start <= 0.0)
	{
		W.Start = Now;
	}
	if (Now - W.Start > 60.0)
	{
		Test->AddError(FString::Printf(TEXT("ran out of time at step %d"), W.Step));
		return true;
	}
	const UDeliveryComponent* Delivery = Boss->GetDelivery();
	UCombatantComponent* You = Player->FindComponentByClass<UCombatantComponent>();
	const bool bPhaseTwo = W.Step >= 2;
	const TCHAR* Move = bPhaseTwo ? TEXT("SoulEruption") : TEXT("JudgmentSlam");
	if (W.Step == 1)
	{
		// Into phase two for the burst from his body.
		if (!SmokeBossReady(Boss))
		{
			return false;
		}
		Boss->ForceTransformation();
		W.Step = 2;
		W.bForced = false;
		return false;
	}
	if (W.Step >= 3)
	{
		return true;
	}
	if (!W.bForced)
	{
		if (!SmokeBossReady(Boss) || Boss->GetStates().GetState() == EBossState::Neutral || (bPhaseTwo && Boss->GetPhase() != 2))
		{
			return false;
		}
		You->State.bImmune = true;
		PlaceSmokePlayer(Player, Boss, bPhaseTwo ? 250.f : 400.f, 0.f);
		W.RingsBefore = Delivery->GetRingsLaunched();
		W.FirstGlowAt = -1.f;
		W.GlowAtHit = 0.f;
		W.HitAt = 0.0;
		W.bForced = Boss->ForceAction(Boss->Actions.IndexOfByPredicate([Move](const FBossAction& A) { return A.Name == FName(Move); }));
		return false;
	}
	const UAttackDefinition* Def = Boss->GetAttacks()->GetCurrent();
	if (W.HitAt <= 0.0)
	{
		if (Delivery->GetRingsLaunched() == W.RingsBefore)
		{
			// Before the burst: watch the warning.
			if (Delivery->GetWarningRingGlow() > 0.f)
			{
				if (W.FirstGlowAt < 0.f)
				{
					W.FirstGlowAt = Boss->GetAttacks()->GetElapsed();
				}
				W.GlowAtHit = Delivery->GetWarningRingGlow();
				W.WarnedAt = Delivery->GetWarningRingCentre();
				W.WarnedRadius = Delivery->GetWarningRingRadius();
			}
			return false;
		}
		// The burst went off.
		W.HitAt = Now;
		const float Windup = Def ? Def->GetTiming().Windup : 1.f;
		Test->TestTrue(FString::Printf(TEXT("%s: the warning showed %.2f s into its %.2f s windup (early)"), Move, W.FirstGlowAt, Windup),
			W.FirstGlowAt >= 0.f && W.FirstGlowAt <= 0.25f * Windup);
		Test->TestTrue(FString::Printf(TEXT("%s: nearly full brightness by the hit (%.2f)"), Move, W.GlowAtHit), W.GlowAtHit >= 0.85f);
		const float Reach = Def ? Def->DeliveryReach + (bPhaseTwo ? Boss->GetCapsuleComponent()->GetScaledCapsuleRadius() : 0.f) : 0.f;
		Test->TestTrue(FString::Printf(TEXT("%s: the warning has the burst's full reach (%.0f cm, the burst %.0f)"), Move, W.WarnedRadius, Reach),
			FMath::Abs(W.WarnedRadius - Reach) <= 1.f);
		const float Off = FVector::Dist2D(W.WarnedAt, Delivery->GetLastRingCentre());
		Test->TestTrue(FString::Printf(TEXT("%s: it sat %.0f cm from where the burst started (60 or less)"), Move, Off), Off <= 60.f);
		return false;
	}
	if (Now - W.HitAt < 0.5)
	{
		return false;
	}
	Test->TestEqual(FString::Printf(TEXT("%s: the warning is gone half a second after"), Move), Delivery->GetWarningRingGlow(), 0.f);
	W.Step += 1;
	W.bForced = false;
	return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeWarningRings, "BossTest.Smoke.WarningRings", SmokeTestFlags)
bool FSmokeWarningRings::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FWatchWarningRings(this, MakeShared<FWarningWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

// ---- Judgment Slam against someone backing away ----

struct FSlamWatch
{
	double Start = 0.0;
	int32 Leg = 0; // 0 running, 1 running with a dodge as it arrives, 2 sprinting
	int32 Step = 0;
	int32 RingsBefore = 0;
	bool bSameFight = false;
	bool bDodged = false;
	float Health = 0.f;
	float StartGap = 0.f;
	double RingAt = 0.0;
	FVector Warned = FVector::ZeroVector;
};

// You run straight back from 3.3 m, already moving when he winds up. Running alone gets you hit, a dodge as the hit
// arrives doesn't, and neither does a sprint. While he chases you, the warning ring sits where the burst really starts.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FSlamFollows, FAutomationTestBase*, Test, TSharedRef<FSlamWatch>, Watch);
bool FSlamFollows::Update()
{
	static const TCHAR* Names[] = { TEXT("running"), TEXT("running, then a dodge"), TEXT("sprinting") };
	FSlamWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!Player || !Boss || !PC)
	{
		Test->AddError(TEXT("no player, boss or controller"));
		return true;
	}
	const double Now = World->GetTimeSeconds();
	if (W.Start <= 0.0)
	{
		if (!StartSameFight(W.bSameFight, World, Boss))
		{
			return false;
		}
		W.Start = Now;
	}
	if (Now - W.Start > 60.0)
	{
		Test->AddError(FString::Printf(TEXT("ran out of time %s, step %d"), Names[FMath::Min(W.Leg, 2)], W.Step));
		return true;
	}
	auto Press = [PC](const FKey& Key, bool bDown) { PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f)); };
	UCombatantComponent* You = Player->FindComponentByClass<UCombatantComponent>();
	const UDeliveryComponent* Delivery = Boss->GetDelivery();
	const UAttackComponent* Attacks = Boss->GetAttacks();
	switch (W.Step)
	{
	case 0: // he stands near one edge facing across, so you have the whole arena to run into
		if (!SmokeBossReady(Boss) || Boss->GetStates().GetState() == EBossState::Neutral || Player->GetActions().GetState() != EPlayerState::Free)
		{
			return false;
		}
		CentreSmokeBoss(Boss, FVector(-1000.f, 0.f, 0.f));
		PlaceSmokePlayer(Player, Boss, 200.f, 0.f);
		You->State.Health.Current = You->State.Health.Max();
		Player->SetStaminaForTesting(Player->GetActions().Stamina.Max);
		W.Health = You->State.Health.Current;
		W.RingsBefore = Delivery->GetRingsLaunched();
		W.bDodged = false;
		W.RingAt = 0.0;
		Press(EKeys::W, true);
		W.Step = 1;
		return false;
	case 1:
		PC->SetControlRotation(FRotator::ZeroRotator); // away from him
		if (SmokeEdge(Player, Boss) < 330.f)
		{
			return false;
		}
		W.StartGap = SmokeEdge(Player, Boss);
		if (Boss->ForceAction(Boss->Actions.IndexOfByPredicate([](const FBossAction& A) { return A.Name == FName(TEXT("JudgmentSlam")); })))
		{
			if (W.Leg == 2)
			{
				Press(EKeys::LeftShift, true);
			}
			W.Step = 2;
		}
		return false;
	default:
		break;
	}
	PC->SetControlRotation(FRotator::ZeroRotator);
	if (W.Leg == 1 && !W.bDodged && Attacks->IsAttacking() && Attacks->GetElapsed() >= 1.95f)
	{
		Press(EKeys::SpaceBar, true);
		Press(EKeys::SpaceBar, false);
		W.bDodged = true;
	}
	if (W.RingAt <= 0.0)
	{
		if (Delivery->GetRingsLaunched() > W.RingsBefore)
		{
			W.RingAt = Now;
			const float Off = FVector::Dist2D(W.Warned, Delivery->GetLastRingCentre());
			Test->TestTrue(FString::Printf(TEXT("%s: the warning sat %.0f cm from where the ring started (60 or less)"), Names[W.Leg], Off), Off <= 60.f);
		}
		else if (Delivery->GetWarningRingGlow() > 0.f)
		{
			W.Warned = Delivery->GetWarningRingCentre();
		}
		return false;
	}
	if (Now - W.RingAt < 0.8)
	{
		return false; // the ring is still out
	}
	const float Lost = W.Health - You->State.Health.Current;
	UE_LOG(LogBossTest, Display, TEXT("BossTest slam: %s from %.1f m: %.0f damage, %.1f m off at the end"), Names[W.Leg], W.StartGap / 100.f, Lost, SmokeEdge(Player, Boss) / 100.f);
	// Running, the ring catches you: its 35 damage, and no knockdown.
	Test->TestEqual(FString::Printf(TEXT("%s from %.1f m: the damage you took"), Names[W.Leg], W.StartGap / 100.f), Lost, W.Leg == 0 ? 35.f : 0.f, 0.5f);
	Test->TestTrue(FString::Printf(TEXT("%s: still on your feet"), Names[W.Leg]), Player->GetActions().GetState() != EPlayerState::Knockdown);
	Press(EKeys::W, false);
	Press(EKeys::LeftShift, false);
	W.Step = 0;
	return ++W.Leg > 2;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeSlamFollows, "BossTest.Smoke.SlamFollows", SmokeTestFlags)
bool FSmokeSlamFollows::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.f));
	ADD_LATENT_AUTOMATION_COMMAND(FSlamFollows(this, MakeShared<FSlamWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndFixedStep());
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeDeliveries, "BossTest.Smoke.Deliveries", SmokeTestFlags)
bool FSmokeDeliveries::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FSmokeBossStillFromStart(0.0));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FDeliveriesLive(this, MakeShared<FDeliveryWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

struct FAdvanceWatch
{
	double Start = 0.0;
	double Forced = 0.0;
	float StartEdge = 0.f;
};

// The Advance from 120 degrees off his facing (behind his side): the dash still closes the distance.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FAdvanceFromBehind, FAutomationTestBase*, Test, TSharedRef<FAdvanceWatch>, Watch);
bool FAdvanceFromBehind::Update()
{
	FAdvanceWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	if (!Player || !Boss)
	{
		Test->AddError(TEXT("no player or boss"));
		return true;
	}
	const double Now = FPlatformTime::Seconds();
	if (W.Start <= 0.0)
	{
		W.Start = Now;
	}
	if (Now - W.Start > 30.0)
	{
		Test->AddError(TEXT("the Advance never started"));
		return true;
	}
	if (W.Forced <= 0.0)
	{
		if (!SmokeBossReady(Boss))
		{
			return false;
		}
		Player->FindComponentByClass<UCombatantComponent>()->State.bImmune = true;
		PlaceSmokePlayer(Player, Boss, 700.f, 120.f);
		W.StartEdge = SmokeEdge(Boss, Player);
		if (Boss->ForceAction(8))
		{
			W.Forced = Now;
		}
		return false;
	}
	if (Now - W.Forced < 0.7)
	{
		return false; // the coil and the dash, with a little slack
	}
	const float Edge = SmokeEdge(Boss, Player);
	Test->TestTrue(FString::Printf(TEXT("the dash closed from %.0f to %.0f cm"), W.StartEdge, Edge), Edge < 350.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeAdvanceFromBehind, "BossTest.Smoke.AdvanceFromBehind", SmokeTestFlags)
bool FSmokeAdvanceFromBehind::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FAdvanceFromBehind(this, MakeShared<FAdvanceWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

// ---- Played live: his director ----

struct FDirectorWatch
{
	double Start = 0.0;
	double NextMove = 0.0;
	int32 Spot = 0;
	int32 Timeouts = 0;
	bool bCombo = false;
	bool bCircle = false;
	bool bBreather = false;
	float MaxFromCentre = 0.f;
};

// A minute of fighting with an immune player moved between the bands every few seconds: he strings moves together,
// circles, takes his breather, stays inside the arena, and nothing times out.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FDirectorFights, FAutomationTestBase*, Test, TSharedRef<FDirectorWatch>, Watch);
bool FDirectorFights::Update()
{
	FDirectorWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	if (!Player || !Boss)
	{
		Test->AddError(TEXT("no player or boss"));
		return true;
	}
	const double Now = FPlatformTime::Seconds();
	if (W.Start <= 0.0)
	{
		W.Start = Now;
		W.Timeouts = Boss->GetStates().GetTimeoutCount();
		Player->FindComponentByClass<UCombatantComponent>()->State.bImmune = true;
	}
	const EBossState S = Boss->GetStates().GetState();
	W.bCombo |= Boss->GetStringLength() >= 2 && Boss->GetAttacks()->IsAttacking();
	W.bCircle |= S == EBossState::Circle;
	W.bBreather |= S == EBossState::Neutral && Boss->GetPauseLength() >= Boss->Breather - 0.01f;
	W.MaxFromCentre = FMath::Max(W.MaxFromCentre, static_cast<float>(FVector::Dist2D(Boss->GetActorLocation(), Boss->GetArenaCentre())));
	if (Now >= W.NextMove)
	{
		// Close, medium, far, close at his side, extreme: in front of him, so every band and both angle rules come up.
		const float Edges[] = { 150.f, 450.f, 800.f, 200.f, 1100.f };
		const float Angles[] = { 0.f, 20.f, 0.f, 70.f, 0.f };
		PlaceSmokePlayer(Player, Boss, Edges[W.Spot % 5], Angles[W.Spot % 5]);
		// Never outside the arena: the wall keeps you in, so this checks his own movement (his dash and lunges follow you,
		// and only get the boundary clamp with that wall).
		const FVector Centre = Boss->GetArenaCentre();
		FVector At = Player->GetActorLocation();
		const FVector Flat(At.X - Centre.X, At.Y - Centre.Y, 0.f);
		if (Flat.Size() > 1200.f)
		{
			At = FVector(Centre.X, Centre.Y, At.Z) + Flat.GetSafeNormal() * 1200.f;
			Player->SetActorLocation(At, false, nullptr, ETeleportType::TeleportPhysics);
		}
		++W.Spot;
		W.NextMove = Now + 5.0;
	}
	if (Now - W.Start < 60.0)
	{
		return false;
	}
	Test->TestEqual(TEXT("no state timed out"), Boss->GetStates().GetTimeoutCount(), W.Timeouts);
	Test->TestTrue(TEXT("at least one string of two moves or more"), W.bCombo);
	Test->TestTrue(TEXT("he circled"), W.bCircle);
	Test->TestTrue(TEXT("he took a breather"), W.bBreather);
	Test->TestTrue(FString::Printf(TEXT("he stayed inside the disc (%.0f cm at most; 13 m plus a lunge's reach)"), W.MaxFromCentre), W.MaxFromCentre <= 1300.f + 250.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeDirectorFights, "BossTest.Smoke.DirectorFights", SmokeTestFlags)
bool FSmokeDirectorFights::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FDirectorFights(this, MakeShared<FDirectorWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

struct FComboWatch
{
	double Start = 0.0;
	int32 Phase = 0;
	bool bForced = false;
	float OpenerElapsed = 0.f;
	bool bFollowUp = false;
	bool bArmourFromStart = false;
	float LastOpenerElapsed = 0.f;
	float OpenerChainAt = 0.f;
	bool bOwnSweep = false;
};

// Phase one's strings. Reverse Sweep up close, asked to go on into Crushing Overhead: it starts at the chain point with
// windup armour from its first frame. Again with the player moved away once the sweep starts: no follow-up, and the
// sweep plays its whole recovery. Then Executioner's Swing asked to go on into Reverse Sweep: that link's own quicker
// sweep starts later in the swing's recovery, at the clip join.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FComboChain, FAutomationTestBase*, Test, TSharedRef<FComboWatch>, Watch);
bool FComboChain::Update()
{
	FComboWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	if (!Player || !Boss)
	{
		Test->AddError(TEXT("no player or boss"));
		return true;
	}
	const double Now = FPlatformTime::Seconds();
	if (W.Start <= 0.0)
	{
		W.Start = Now;
		Player->FindComponentByClass<UCombatantComponent>()->State.bImmune = true;
	}
	if (Now - W.Start > 60.0)
	{
		Test->AddError(FString::Printf(TEXT("ran out of time in phase %d"), W.Phase));
		return true;
	}
	const UAttackComponent* Attacks = Boss->GetAttacks();
	const FString Current = Attacks->GetCurrent() ? Attacks->GetCurrent()->GetName() : FString();
	if (!W.bForced)
	{
		if (!SmokeBossReady(Boss))
		{
			return false;
		}
		PlaceSmokePlayer(Player, Boss, 200.f, 0.f);
		const FName Opener = W.Phase < 2 ? FName(TEXT("ReverseSweep")) : FName(TEXT("ExecutionersSwing"));
		Boss->ForceNextLink(W.Phase < 2 ? FName(TEXT("CrushingOverhead")) : FName(TEXT("ReverseSweep")));
		W.bForced = Boss->ForceAction(Boss->Actions.IndexOfByPredicate([Opener](const FBossAction& A) { return A.Name == Opener; }));
		W.bFollowUp = false;
		W.LastOpenerElapsed = 0.f;
		return false;
	}
	if (W.Phase == 2)
	{
		if (Current == TEXT("DA_ExecutionersSwing"))
		{
			const FAttackTiming T = Attacks->GetCurrent()->GetTiming();
			W.LastOpenerElapsed = Attacks->GetElapsed();
			W.OpenerChainAt = T.Windup + T.Active + 0.81f;
			return false;
		}
		if (Current == TEXT("DA_ReverseSweepE") && !W.bOwnSweep)
		{
			W.bOwnSweep = true;
			W.OpenerElapsed = W.LastOpenerElapsed;
			return false;
		}
		if (Boss->GetStates().GetState() == EBossState::Attack)
		{
			return false;
		}
		Test->TestTrue(TEXT("Executioner's Swing into Reverse Sweep: the link's own sweep came"), W.bOwnSweep);
		Test->TestTrue(FString::Printf(TEXT("at the clip join (the swing at %.2f s, expected %.2f)"), W.OpenerElapsed, W.OpenerChainAt),
			FMath::Abs(W.OpenerElapsed - W.OpenerChainAt) <= 0.05f);
		return true;
	}
	if (Current == TEXT("DA_ReverseSweep"))
	{
		W.LastOpenerElapsed = Attacks->GetElapsed();
		if (W.Phase == 1 && Attacks->GetElapsed() < 0.3f)
		{
			PlaceSmokePlayer(Player, Boss, 600.f, 0.f); // out of Crushing Overhead's range before the chain point
		}
		return false;
	}
	if (Current == TEXT("DA_CrushingOverhead") && !W.bFollowUp)
	{
		W.bFollowUp = true;
		W.bArmourFromStart = Boss->GetCombatant()->State.Armor == EArmor::Windup && Attacks->GetElapsed() < 0.05f;
		W.OpenerElapsed = W.LastOpenerElapsed;
		return false;
	}
	if (Boss->GetStates().GetState() == EBossState::Attack)
	{
		return false;
	}
	if (W.Phase == 0)
	{
		Test->TestTrue(TEXT("at 2 m the follow-up came"), W.bFollowUp);
		Test->TestTrue(TEXT("with windup armour from its first frame"), W.bArmourFromStart);
		Test->TestTrue(FString::Printf(TEXT("at the chain point (the sweep at %.2f s; 0.16 + 0.72 + 0.20 = 1.08)"), W.OpenerElapsed),
			W.OpenerElapsed >= 1.05f && W.OpenerElapsed <= 1.13f);
		W.Phase = 1;
		W.bForced = false;
		return false;
	}
	Test->TestFalse(TEXT("at 6 m: no follow-up"), W.bFollowUp);
	Test->TestTrue(FString::Printf(TEXT("and the sweep played its whole recovery (%.2f s of 1.98)"), W.LastOpenerElapsed), W.LastOpenerElapsed >= 1.9f);
	W.Phase = 2;
	W.bForced = false;
	return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeComboChain, "BossTest.Smoke.ComboChain", SmokeTestFlags)
bool FSmokeComboChain::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FComboChain(this, MakeShared<FComboWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

struct FHugWatch
{
	double Start = 0.0;
	double LastTick = 0.0;
	bool bAttacked = false;
	float LongestIdle = 0.f;
};

// A runner trying to stay at his back at contact range: he moves the backstab spot, gets an attack in soon, and no
// state other than an attack runs too long.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FHugBack, FAutomationTestBase*, Test, TSharedRef<FHugWatch>, Watch);
bool FHugBack::Update()
{
	FHugWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	if (!Player || !Boss)
	{
		Test->AddError(TEXT("no player or boss"));
		return true;
	}
	const double Now = FPlatformTime::Seconds();
	if (W.Start <= 0.0)
	{
		if (Boss->GetStates().GetState() == EBossState::Intro || Boss->IsDormant())
		{
			return false;
		}
		W.Start = W.LastTick = Now;
		Player->FindComponentByClass<UCombatantComponent>()->State.bImmune = true;
		PlaceSmokePlayer(Player, Boss, 30.f, 170.f);
	}
	const float Dt = static_cast<float>(Now - W.LastTick);
	W.LastTick = Now;
	// Toward the spot right behind him, at a capped speed.
	const float Radii = Boss->GetCapsuleComponent()->GetScaledCapsuleRadius() + Player->GetCapsuleComponent()->GetScaledCapsuleRadius();
	FVector Spot = Boss->GetActorLocation() - Boss->GetActorForwardVector().GetSafeNormal2D() * (Radii + 30.f);
	Spot.Z = Player->GetActorLocation().Z;
	const FVector Step = (Spot - Player->GetActorLocation()).GetClampedToMaxSize(400.f * Dt);
	Player->SetActorLocation(Player->GetActorLocation() + Step, false, nullptr, ETeleportType::TeleportPhysics);
	const EBossState S = Boss->GetStates().GetState();
	W.bAttacked |= S == EBossState::Attack;
	if (S != EBossState::Attack && S != EBossState::Stagger && S != EBossState::Intro)
	{
		W.LongestIdle = FMath::Max(W.LongestIdle, Boss->GetStates().GetStateTime());
	}
	if (Now - W.Start < 10.0)
	{
		return false;
	}
	Test->TestTrue(TEXT("he got an attack in"), W.bAttacked);
	Test->TestTrue(FString::Printf(TEXT("no other state lasted past 3 s (%.2f)"), W.LongestIdle), W.LongestIdle <= 3.05f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeHugBack, "BossTest.Smoke.HugBack", SmokeTestFlags)
bool FSmokeHugBack::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FHugBack(this, MakeShared<FHugWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

// ---- The camera passes through him ----

// A camera-channel sweep straight through him hits nothing of his, so the camera arm never treats his body as a
// wall and shoves the camera into him.
DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FCheckCameraPassesBoss, FAutomationTestBase*, Test);
bool FCheckCameraPassesBoss::Update()
{
	UWorld* World = PlayWorld();
	ABossCharacter* Boss = SmokeBoss(World);
	if (!Boss)
	{
		Test->AddError(TEXT("no boss"));
		return true;
	}
	const FVector Mid = Boss->GetActorLocation();
	const FVector From = Mid - Boss->GetActorForwardVector() * 400.f;
	const FVector To = Mid + Boss->GetActorForwardVector() * 400.f;
	TArray<FHitResult> Hits;
	World->SweepMultiByChannel(Hits, From, To, FQuat::Identity, ECC_Camera, FCollisionShape::MakeSphere(12.f));
	bool bHitHim = false;
	for (const FHitResult& H : Hits)
	{
		bHitHim |= H.GetActor() == Boss;
	}
	Test->TestFalse(TEXT("a camera sweep through him hits nothing of his"), bHitHim);
	Test->TestEqual(TEXT("his capsule ignores the camera"), static_cast<int32>(Boss->GetCapsuleComponent()->GetCollisionResponseToChannel(ECC_Camera)), static_cast<int32>(ECR_Ignore));
	Test->TestEqual(TEXT("his mesh ignores the camera"), static_cast<int32>(Boss->GetMesh()->GetCollisionResponseToChannel(ECC_Camera)), static_cast<int32>(ECR_Ignore));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeCameraPassesBoss, "BossTest.Smoke.CameraPassesBoss", SmokeTestFlags)
bool FSmokeCameraPassesBoss::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.f));
	ADD_LATENT_AUTOMATION_COMMAND(FCheckCameraPassesBoss(this));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

// ---- Follow-through after attacks ----

struct FSettleWatch
{
	double Start = 0.0;
	double PhaseStart = 0.0;
	int32 Phase = 0;
};

// Most attacks end far from idle, so a quick blend snapped him back. Once free, a light keeps playing its own
// follow-through (the settle); a new attack replaces it at once, and moving ends it.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FAttackSettles, FAutomationTestBase*, Test, TSharedRef<FSettleWatch>, Watch);
bool FAttackSettles::Update()
{
	FSettleWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	APlayerCharacter* Player = SmokePlayer(World);
	if (!PC || !Player)
	{
		Test->AddError(TEXT("no player"));
		return true;
	}
	const double Now = FPlatformTime::Seconds();
	if (W.Start <= 0.0)
	{
		W.Start = W.PhaseStart = Now;
		Player->FindComponentByClass<UCombatantComponent>()->State.bImmune = true;
	}
	if (Now - W.Start > 15.0)
	{
		Test->AddError(FString::Printf(TEXT("ran out of time in phase %d"), W.Phase));
		return true;
	}
	const UAttackComponent* Attacks = Player->GetAttacks();
	auto Key = [PC](const FKey& K, bool bDown)
	{
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(K, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f));
	};
	auto Next = [&W, Now](int32 Phase) { W.Phase = Phase; W.PhaseStart = Now; };
	switch (W.Phase)
	{
	case 0: Key(EKeys::LeftMouseButton, true); Key(EKeys::LeftMouseButton, false); Next(1); return false;
	case 1: if (Attacks->IsAttacking()) { Next(2); } return false;
	case 2:
		if (!Attacks->IsAttacking())
		{
			Test->TestTrue(TEXT("free, and the attack settles into its follow-through"), Attacks->IsSettling());
			Next(3);
		}
		return false;
	case 3:
		if (Now - W.PhaseStart < 0.1)
		{
			return false;
		}
		Test->TestTrue(TEXT("still settling 0.1 s later"), Attacks->IsSettling());
		Key(EKeys::LeftMouseButton, true);
		Key(EKeys::LeftMouseButton, false);
		Next(4);
		return false;
	case 4:
		if (Attacks->IsAttacking())
		{
			Test->TestFalse(TEXT("a new attack replaces the settle at once"), Attacks->IsSettling());
			Next(5);
		}
		return false;
	case 5:
		if (!Attacks->IsAttacking() && Attacks->IsSettling())
		{
			Key(EKeys::W, true);
			Next(6);
		}
		return false;
	default:
		if (Now - W.PhaseStart < 0.1)
		{
			return false;
		}
		Test->TestFalse(TEXT("moving ends the settle"), Attacks->IsSettling());
		Key(EKeys::W, false);
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeAttackSettles, "BossTest.Smoke.AttackSettles", SmokeTestFlags)
bool FSmokeAttackSettles::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FAttackSettles(this, MakeShared<FSettleWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

// ---- A guard broken on Double Execution's first hit stops him ----

struct FBreakWatch
{
	double Start = 0.0;
	double Forced = 0.0;
	int32 Phase = 0;
	bool bBroken = false;
	bool bStopPlayed = false;
	bool bHitTwo = false;
};

// Guard held with almost no stamina against the fast Double Execution: hit 1 breaks the guard, no hit 2 follows (it
// would land inside the break), and he plays the stop recovery instead.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FGuardBreakStopsDouble, FAutomationTestBase*, Test, TSharedRef<FBreakWatch>, Watch);
bool FGuardBreakStopsDouble::Update()
{
	FBreakWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	if (!PC || !Player || !Boss)
	{
		Test->AddError(TEXT("no player or boss"));
		return true;
	}
	const double Now = FPlatformTime::Seconds();
	if (W.Start <= 0.0)
	{
		W.Start = Now;
	}
	if (Now - W.Start > 30.0)
	{
		Test->AddError(FString::Printf(TEXT("ran out of time in phase %d"), W.Phase));
		return true;
	}
	const FString Current = Boss->GetAttacks()->GetCurrent() ? Boss->GetAttacks()->GetCurrent()->GetName() : FString();
	W.bBroken |= Player->GetActions().GetState() == EPlayerState::GuardBroken;
	W.bStopPlayed |= Current == TEXT("DA_DoubleExecutionBreak");
	W.bHitTwo |= Current.StartsWith(TEXT("DA_DoubleExecution2"));
	switch (W.Phase)
	{
	case 0:
		if (!SmokeBossReady(Boss))
		{
			return false;
		}
		PlaceSmokePlayer(Player, Boss, 200.f, 0.f);
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Q, IE_Pressed, 1.f));
		W.Phase = 1;
		W.Forced = Now;
		return false;
	case 1:
		if (Now - W.Forced < 0.4)
		{
			return false; // the guard is up after its raise time
		}
		// Enough to keep the guard up through hit 1's windup (holding drains it; at 0 exhaustion drops it), too little for
		// the block itself: it overdraws and breaks.
		Player->SetStaminaForTesting(35.f);
		{
			const int32 Double = Boss->Actions.IndexOfByPredicate([](const FBossAction& A) { return A.Name == FName(TEXT("DoubleExecution")); });
			if (!Boss->ForceAction(Double, 0)) // the fast variant: hit 2 would land inside the break
			{
				return false;
			}
		}
		W.Phase = 2;
		W.Forced = Now;
		return false;
	default:
		if (Boss->GetStates().GetState() == EBossState::Attack || Now - W.Forced < 1.0)
		{
			return false;
		}
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Q, IE_Released, 0.f));
		Test->TestTrue(TEXT("hit 1 broke the guard"), W.bBroken);
		Test->TestFalse(TEXT("no hit 2"), W.bHitTwo);
		Test->TestTrue(TEXT("he played the stop recovery"), W.bStopPlayed);
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeGuardBreakStopsDouble, "BossTest.Smoke.GuardBreakStopsDouble", SmokeTestFlags)
bool FSmokeGuardBreakStopsDouble::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FGuardBreakStopsDouble(this, MakeShared<FBreakWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

struct FFinisherWatch
{
	double Start = 0.0;
	int32 Phase = 0;
	double StaggerAt = 0.0;
	float Health = 0.f;
	float PressFrom = 0.f;       // press no sooner than this far into the stagger
	float PressedAt = -1.f;      // stagger seconds at the press
	float StartYawOff = 0.f;     // degrees off his front when the stagger began
	bool bGlowSeen = false;
	bool bGlowBeforeWindow = false;
	bool bRiposteSeen = false;
	bool bInvulnerable = true;
	float Damage = 0.f;
	float BladeToChest = -1.f;
	bool bSecondOffered = false;
	double StoodAt = 0.0;
	int32 Timeouts = 0;
};

// The finishing blow: the player close and well off his front (a sideways dodge's leftover) when he staggers. He
// turns toward you as he slumps, the cue glows only inside the window, a light press snaps you in front of him and
// the crash lands as its blade crosses his slumped chest. You're invulnerable throughout, there's no second one, and
// he stands at the stretched stagger's end (plus the strike's hit-stop) into the pause.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FFinisherRun, FAutomationTestBase*, Test, TSharedRef<FFinisherWatch>, Watch);
bool FFinisherRun::Update()
{
	FFinisherWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!Player || !Boss || !PC)
	{
		Test->AddError(TEXT("no player, boss or controller"));
		return true;
	}
	const double Now = FPlatformTime::Seconds();
	if (W.Start <= 0.0)
	{
		W.Start = Now;
	}
	if (Now - W.Start > 30.0)
	{
		Test->AddError(FString::Printf(TEXT("ran out of time in phase %d"), W.Phase));
		return true;
	}
	const UCombatantComponent* Combatant = Boss->GetCombatant();
	const float StaggerT = Combatant->State.Poise.StaggerElapsed();
	switch (W.Phase)
	{
	case 0:
		if (!SmokeBossReady(Boss))
		{
			return false;
		}
		PlaceSmokePlayer(Player, Boss, 100.f, 55.f);
		W.StartYawOff = 55.f;
		W.Health = Combatant->State.Health.Current;
		W.Timeouts = Boss->GetStates().GetTimeoutCount();
		Boss->ForceStagger();
		W.StaggerAt = World->GetTimeSeconds();
		W.Phase = 1;
		return false;
	case 1:
		if (Boss->GetStates().GetState() != EBossState::Stagger)
		{
			return false;
		}
		if (Boss->GetFinisherGlow() > 0.f)
		{
			W.bGlowSeen = true;
			W.bGlowBeforeWindow |= StaggerT < Boss->FinisherFrom - 0.01f;
		}
		if (Boss->CanBeFinishedBy(Player) && Boss->GetFinisherGlow() > 0.9f && StaggerT >= W.PressFrom)
		{
			PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftMouseButton, IE_Pressed, 1.f));
			PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftMouseButton, IE_Released, 0.f));
			W.PressedAt = StaggerT;
			W.Phase = 2;
		}
		else if (StaggerT > Boss->FinisherWindowEnd())
		{
			Test->AddError(FString::Printf(TEXT("the window never opened for a player 55 deg off (he turned to %.0f deg off)"),
				FMath::RadiansToDegrees(FMath::Acos(FVector::DotProduct(Boss->GetActorForwardVector().GetSafeNormal2D(),
					(Player->GetActorLocation() - Boss->GetActorLocation()).GetSafeNormal2D())))));
			return true;
		}
		return false;
	case 2:
	{
		const UAttackDefinition* Current = Player->GetAttacks()->GetCurrent();
		if (Current && Current->GetName() == TEXT("DA_Riposte"))
		{
			W.bRiposteSeen = true;
			W.bInvulnerable &= Player->GetActions().IsInvulnerable();
			W.bSecondOffered |= Boss->CanBeFinishedBy(Player);
		}
		if (Combatant->State.Health.Current < W.Health && W.BladeToChest < 0.f)
		{
			// The strike's hit-stop holds both poses on this frame: measure where the blade is against his chest.
			W.Damage = W.Health - Combatant->State.Health.Current;
			const USkeletalMeshComponent* Mesh = Player->GetMesh();
			const FVector Chest = Boss->GetMesh()->GetBoneLocation(TEXT("spine_03"));
			const FVector A = Mesh->GetSocketLocation(TEXT("FX_Trail_L_03"));
			const FVector B = Mesh->GetSocketLocation(TEXT("FX_Trail_L_02"));
			W.BladeToChest = FMath::PointDistToSegment(Chest, A, B);
			// In his frame (x forward, y right, z up from his feet), for tuning the stand-off and the strike.
			const FTransform His(Boss->GetActorRotation(), Boss->GetActorLocation() - FVector(0.f, 0.f, Boss->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()));
			auto L = [&His](const FVector& P) { const FVector V = His.InverseTransformPosition(P); return FString::Printf(TEXT("(%.0f, %.0f, %.0f)"), V.X, V.Y, V.Z); };
			UE_LOG(LogBossTest, Display, TEXT("FINISHER GEOMETRY %s"), *FString::Printf(TEXT("strike at riposte %.3f s: chest %s, blade %s to %s, player at %s, closest %s"),
				Player->GetAttacks()->GetElapsed(), *L(Chest), *L(A), *L(B), *L(Player->GetActorLocation()),
				*L(FMath::ClosestPointOnSegment(Chest, A, B))));
		}
		if (Boss->GetStates().GetState() != EBossState::Stagger)
		{
			W.StoodAt = World->GetTimeSeconds() - W.StaggerAt;
			W.Phase = 3;
		}
		return false;
	}
	default:
		break;
	}
	Test->TestTrue(TEXT("the cue glowed in the window"), W.bGlowSeen);
	Test->TestFalse(TEXT("and never before it opened"), W.bGlowBeforeWindow);
	Test->TestTrue(FString::Printf(TEXT("pressed inside the window (%.2f s)"), W.PressedAt), W.PressedAt >= Boss->FinisherFrom - 0.01f && W.PressedAt <= Boss->FinisherWindowEnd());
	Test->TestTrue(TEXT("the press became the finishing blow"), W.bRiposteSeen);
	Test->TestTrue(TEXT("invulnerable while it ran"), W.bInvulnerable);
	Test->TestEqual(TEXT("250 damage"), W.Damage, 250.f, 0.5f);
	Test->TestTrue(FString::Printf(TEXT("the blade is through his chest at the strike (%.0f cm from it)"), W.BladeToChest), W.BladeToChest >= 0.f && W.BladeToChest <= 45.f);
	Test->TestFalse(TEXT("one per stagger"), W.bSecondOffered);
	// 2.40 s, or for a late press its own time down and the stand-up; plus the strike's 0.20 s hit-stop either way.
	const double Stands = FMath::Max(2.40, static_cast<double>(W.PressedAt + Boss->FinisherHoldsHim + Boss->StunEndClip->GetPlayLength() / Boss->StunEndRate)) + 0.20;
	Test->TestTrue(FString::Printf(TEXT("he stood %.2f s after the stagger began (about %.2f)"), W.StoodAt, Stands), W.StoodAt >= Stands - 0.15 && W.StoodAt <= Stands + 0.20);
	Test->TestTrue(TEXT("into the pause"), Boss->GetStates().GetState() == EBossState::Neutral);
	Test->TestEqual(TEXT("no timeouts"), Boss->GetStates().GetTimeoutCount(), W.Timeouts);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeFinisher, "BossTest.Smoke.Finisher", SmokeTestFlags)
bool FSmokeFinisher::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FFinisherRun(this, MakeShared<FFinisherWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

// The same at the window's end: a press 1.6 s into the stagger still lands on a boss who's down.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeFinisherLate, "BossTest.Smoke.FinisherLate", SmokeTestFlags)
bool FSmokeFinisherLate::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	TSharedRef<FFinisherWatch> Watch = MakeShared<FFinisherWatch>();
	Watch->PressFrom = 1.6f;
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FFinisherRun(this, Watch));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

struct FPostureWatch
{
	double Start = 0.0;
	int32 Phase = 0;
	double Pressed = 0.0;
	double EndedAt = 0.0;
	bool bCleanAfterClose = false;
	bool bCleanAfterAttack = false;
};

// The aura circle's exits: walking into Close ends it at once; an attack started at Medium ends it a moment later,
// so attacking mid-circle can't land for free. Every exit leaves no effect or clip behind.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FPostureRun, FAutomationTestBase*, Test, TSharedRef<FPostureWatch>, Watch);
bool FPostureRun::Update()
{
	FPostureWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!Player || !Boss || !PC)
	{
		Test->AddError(TEXT("no player, boss or controller"));
		return true;
	}
	const double Now = FPlatformTime::Seconds();
	if (W.Start <= 0.0)
	{
		W.Start = Now;
	}
	if (Now - W.Start > 30.0)
	{
		Test->AddError(FString::Printf(TEXT("ran out of time in phase %d"), W.Phase));
		return true;
	}
	const EBossState S = Boss->GetStates().GetState();
	switch (W.Phase)
	{
	case 0:
		if (!SmokeBossReady(Boss) || S != EBossState::Paused)
		{
			return false;
		}
		Player->FindComponentByClass<UCombatantComponent>()->State.bImmune = true;
		PlaceSmokePlayer(Player, Boss, 450.f, 0.f);
		Boss->ForcePosture();
		W.Phase = 1;
		return false;
	case 1:
		if (S != EBossState::Posture || Boss->GetStates().GetStateTime() < 0.3f)
		{
			return false;
		}
		Test->TestTrue(TEXT("the aura shows its effects"), Boss->IsPostureFXActive());
		PlaceSmokePlayer(Player, Boss, 150.f, 0.f); // into Close
		W.Phase = 2;
		return false;
	case 2:
		if (S == EBossState::Posture)
		{
			return false;
		}
		W.bCleanAfterClose = !Boss->IsPostureFXActive();
		W.Phase = 3;
		return false;
	case 3:
		if (S != EBossState::Paused)
		{
			return false;
		}
		PlaceSmokePlayer(Player, Boss, 400.f, 0.f);
		Boss->ForcePosture();
		W.Phase = 4;
		return false;
	case 4:
		if (S != EBossState::Posture || Boss->GetStates().GetStateTime() < 0.3f)
		{
			return false;
		}
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftMouseButton, IE_Pressed, 1.f));
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftMouseButton, IE_Released, 0.f));
		W.Pressed = Now;
		W.Phase = 5;
		return false;
	case 5:
		if (S == EBossState::Posture)
		{
			return false;
		}
		W.EndedAt = Now;
		W.bCleanAfterAttack = !Boss->IsPostureFXActive();
		break;
	default:
		break;
	}
	Test->TestTrue(TEXT("walking into Close ended it, clean"), W.bCleanAfterClose);
	Test->TestTrue(FString::Printf(TEXT("an attack at Medium ended it %.2f s after the press (0.25 s seen, plus frames)"), W.EndedAt - W.Pressed),
		W.EndedAt - W.Pressed >= 0.2 && W.EndedAt - W.Pressed <= 0.6);
	Test->TestTrue(TEXT("and left nothing behind"), W.bCleanAfterAttack);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokePosture, "BossTest.Smoke.PostureEnds", SmokeTestFlags)
bool FSmokePosture::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FPostureRun(this, MakeShared<FPostureWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

// ---- Played live: he reads your habits ----

struct FHabitWatch
{
	bool bSameFight = false;
	double Start = 0.0;
	double PhaseStart = 0.0;
	double NextPress = 0.0;
	int32 Phase = 0;            // 0 real dodges, 1 a heal while he moves, 2 his answer, 3 a forced habit and the beat
	int32 Timeouts = 0;
	int32 ReadingsAtStart = 0;
	float MaxDodging = 0.f;
	bool bKeyDown = false;
	bool bAnswered = false;
	bool bSawReading = false;
	bool bCountered = false;
	EBossState Last = EBossState::Intro;
};

// Real dodges build the dodging habit (chained re-dodges included); a heal he sees while he's moving ends the movement and
// gets an answer; with a keeping-away habit and you far in front of him, he plays the reading beat, then his gap closer.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FHabitsAreRead, FAutomationTestBase*, Test, TSharedRef<FHabitWatch>, Watch);
bool FHabitsAreRead::Update()
{
	FHabitWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!Player || !Boss || !PC)
	{
		Test->AddError(TEXT("no player or boss"));
		return true;
	}
	const double Now = World->GetTimeSeconds(); // game time: on the fixed step it's the same every run
	if (W.Start <= 0.0 && !StartSameFight(W.bSameFight, World, Boss))
	{
		return false;
	}
	if (W.Start <= 0.0)
	{
		W.Start = W.PhaseStart = Now;
		W.Timeouts = Boss->GetStates().GetTimeoutCount();
		Player->FindComponentByClass<UCombatantComponent>()->State.bImmune = true;
	}
	Player->SetStaminaForTesting(150.f);
	auto Key = [PC](const FKey& K, bool bDown) { PC->InputKey(FInputKeyEventArgs::CreateSimulated(K, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f)); };
	const EBossState S = Boss->GetStates().GetState();
	auto Next = [&W, Now](int32 Phase) { W.Phase = Phase; W.PhaseStart = Now; W.NextPress = 0.0; };
	switch (W.Phase)
	{
	case 0: // a dodge every half second, 2.5 m in front of him
		if (W.bKeyDown)
		{
			Key(EKeys::SpaceBar, false);
			W.bKeyDown = false;
		}
		else if (Now >= W.NextPress)
		{
			PlaceSmokePlayer(Player, Boss, 250.f, 0.f);
			Key(EKeys::SpaceBar, true);
			W.bKeyDown = true;
			W.NextPress = Now + 0.5;
		}
		W.MaxDodging = FMath::Max(W.MaxDodging, Boss->GetAnalyzer().GetSnapshot().Get(EBossHabit::Dodging));
		if (Now - W.PhaseStart > 6.0)
		{
			Next(1);
		}
		break;
	case 1: // at Medium, in the arena's middle, wait for a movement to start, then heal
		if (Now >= W.NextPress && S != EBossState::Attack && S != EBossState::Approach && S != EBossState::Circle && S != EBossState::Reposition)
		{
			CentreSmokeBoss(Boss); // so his movement doesn't end against the wall before he's seen the heal
			PlaceSmokePlayer(Player, Boss, 450.f, 0.f);
			W.NextPress = Now + 3.0;
		}
		// Early in the movement, so it's still going when he sees the heal a quarter second later.
		if (Player->GetActions().GetState() == EPlayerState::Free && Player->GetActions().GetHealCharges() > 0
			&& (S == EBossState::Approach || S == EBossState::Circle || S == EBossState::Reposition) && Boss->GetStates().GetStateTime() < 0.4f)
		{
			Key(EKeys::E, true);
			W.bKeyDown = true;
			Next(2);
		}
		else if (Now - W.PhaseStart > 30.0)
		{
			Test->AddError(TEXT("he never moved while a heal was possible"));
			return true;
		}
		break;
	case 2: // the answer: the movement cut short, or his next decision answering the heal
		if (W.bKeyDown)
		{
			Key(EKeys::E, false);
			W.bKeyDown = false;
		}
		for (const FBossRequestRecord& R : Boss->GetStates().GetHistory())
		{
			W.bAnswered |= R.Reason.Contains(TEXT("a heal seen")) || R.Reason.Contains(TEXT("answering a heal"));
		}
		if (W.bAnswered || Now - W.PhaseStart > 1.5)
		{
			FHabitSnapshot Away;
			Away.Set(EBossHabit::Disengaged, 1.f);
			Boss->OverrideHabitsForTesting(Away);
			W.ReadingsAtStart = Boss->GetReadingsPlayed();
			Next(3);
		}
		break;
	default: // you far in front, keeping away as a habit
		if (!W.bSawReading && Now >= W.NextPress && S != EBossState::Attack)
		{
			PlaceSmokePlayer(Player, Boss, 800.f, 0.f);
			W.NextPress = Now + 3.0;
		}
		W.bSawReading |= S == EBossState::Reading;
		if (W.Last == EBossState::Reading && S != EBossState::Reading)
		{
			W.bCountered |= S == EBossState::Attack;
		}
		W.Last = S;
		if (!W.bCountered && Now - W.PhaseStart < 20.0)
		{
			return false;
		}
		Test->TestTrue(FString::Printf(TEXT("real dodges built the habit (%.2f)"), W.MaxDodging), W.MaxDodging >= 0.6f);
		Test->TestTrue(TEXT("a heal he saw while moving got an answer"), W.bAnswered);
		Test->TestTrue(TEXT("keeping away: a reading beat"), W.bSawReading && Boss->GetReadingsPlayed() > W.ReadingsAtStart);
		Test->TestTrue(TEXT("then the counter"), W.bCountered);
		Test->TestEqual(TEXT("no state timed out"), Boss->GetStates().GetTimeoutCount(), W.Timeouts);
		return true;
	}
	return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeHabitsAreRead, "BossTest.Smoke.HabitsAreRead", SmokeTestFlags)
bool FSmokeHabitsAreRead::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FHabitsAreRead(this, MakeShared<FHabitWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndFixedStep());
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

// ---- Played live: your hits land with weight ----

struct FWeightWatch
{
	double Start = 0.0;
	double HitAt = 0.0;
	int32 Phase = 0;
	float HealthBefore = 0.f;
	float MaxFlinch = 0.f;
};

// Feng Mao lands a real heavy: Sevarog's chest flinches away from it and then settles.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FHitsLandWithWeight, FAutomationTestBase*, Test, TSharedRef<FWeightWatch>, Watch);
bool FHitsLandWithWeight::Update()
{
	FWeightWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!Player || !Boss || !PC)
	{
		Test->AddError(TEXT("no player or boss"));
		return true;
	}
	const double Now = FPlatformTime::Seconds();
	if (W.Start <= 0.0)
	{
		W.Start = Now;
	}
	if (Now - W.Start > 20.0)
	{
		Test->AddError(FString::Printf(TEXT("ran out of time in phase %d"), W.Phase));
		return true;
	}
	const float Health = Boss->FindComponentByClass<UCombatantComponent>()->State.Health.Current;
	switch (W.Phase)
	{
	case 0:
		if (!SmokeBossReady(Boss))
		{
			return false;
		}
		PlaceSmokePlayer(Player, Boss, 120.f, 0.f);
		Player->SetActorRotation((Boss->GetActorLocation() - Player->GetActorLocation()).GetSafeNormal2D().Rotation());
		PC->SetControlRotation(Player->GetActorRotation());
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Tab, IE_Pressed, 1.f));
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Tab, IE_Released, 0.f));
		W.Phase = 1;
		return false;
	case 1: // a tap of heavy: released before the charge is decided
		if (!Player->IsLockedOn())
		{
			return false;
		}
		W.HealthBefore = Health;
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::RightMouseButton, IE_Pressed, 1.f));
		W.Phase = 2;
		return false;
	case 2:
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::RightMouseButton, IE_Released, 0.f));
		W.Phase = 3;
		return false;
	case 3:
		if (Health < W.HealthBefore)
		{
			W.HitAt = Now;
			W.Phase = 4;
		}
		return false;
	default:
		W.MaxFlinch = FMath::Max(W.MaxFlinch, Boss->GetFlinchAngle());
		if (Now - W.HitAt < 0.4)
		{
			return false;
		}
		Test->TestTrue(FString::Printf(TEXT("the heavy landed (%.0f damage)"), W.HealthBefore - Health), W.HealthBefore - Health >= 100.f);
		Test->TestTrue(FString::Printf(TEXT("his chest flinched away (%.1f deg at most)"), W.MaxFlinch), W.MaxFlinch >= Boss->FlinchMin - 0.01f);
		Test->TestTrue(TEXT("and settled back"), Boss->GetFlinchAngle() < 0.01f);
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeHitsLandWithWeight, "BossTest.Smoke.HitsLandWithWeight", SmokeTestFlags)
bool FSmokeHitsLandWithWeight::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FHitsLandWithWeight(this, MakeShared<FWeightWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

struct FStrainWatch
{
	double Start = 0.0;
	int32 Phase = 0;
	bool bHeld = false;
	float MostStrain = 0.f;
	float StrainInHold = 0.f;
};

// Delayed Execution's long hold: he leans back and trembles while the hammer is up (no frozen pose), and it all settles
// once the swing is over.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FHeldSwingStrains, FAutomationTestBase*, Test, TSharedRef<FStrainWatch>, Watch);
bool FHeldSwingStrains::Update()
{
	FStrainWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	if (!Player || !Boss)
	{
		Test->AddError(TEXT("no player or boss"));
		return true;
	}
	const double Now = FPlatformTime::Seconds();
	if (W.Start <= 0.0)
	{
		W.Start = Now;
	}
	if (Now - W.Start > 20.0)
	{
		Test->AddError(FString::Printf(TEXT("ran out of time in phase %d"), W.Phase));
		return true;
	}
	if (W.Phase == 0)
	{
		if (!SmokeBossReady(Boss))
		{
			return false;
		}
		Player->FindComponentByClass<UCombatantComponent>()->State.bImmune = true;
		PlaceSmokePlayer(Player, Boss, 250.f, 0.f);
		W.Phase = Boss->ForceAction(1) ? 1 : 0; // Delayed Execution
		return false;
	}
	const UAttackComponent* Attacks = Boss->GetAttacks();
	const bool bHolding = Attacks->IsAttacking() && Attacks->GetSample().Phase == EAttackPhase::Hold;
	W.bHeld |= bHolding;
	W.MostStrain = FMath::Max(W.MostStrain, FMath::Abs(Boss->GetStrainAngle()));
	if (bHolding)
	{
		W.StrainInHold = FMath::Max(W.StrainInHold, FMath::Abs(Boss->GetStrainAngle()));
	}
	if (W.Phase == 1)
	{
		if (W.bHeld && !Attacks->IsAttacking())
		{
			W.Phase = 2;
			W.Start = Now - 19.0; // a second to settle
		}
		return false;
	}
	if (Now - W.Start < 19.5)
	{
		return false;
	}
	Test->TestTrue(TEXT("he held the swing"), W.bHeld);
	Test->TestTrue(FString::Printf(TEXT("he strained while holding it (%.1f deg)"), W.StrainInHold), W.StrainInHold >= 2.f);
	Test->TestTrue(FString::Printf(TEXT("never more than the lean plus the tremble (%.1f)"), W.MostStrain), W.MostStrain <= Boss->HoldLean + Boss->HoldTremble + 0.01f);
	Test->TestTrue(TEXT("and settled once the swing was over"), FMath::Abs(Boss->GetStrainAngle()) < 0.05f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeHeldSwingStrains, "BossTest.Smoke.HeldSwingStrains", SmokeTestFlags)
bool FSmokeHeldSwingStrains::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FHeldSwingStrains(this, MakeShared<FStrainWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif
