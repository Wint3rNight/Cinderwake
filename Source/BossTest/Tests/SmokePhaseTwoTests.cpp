// Smoke tests of phase two, played live: his phase-two and soul moves, a runner caught, the Harvest, Soul Step,
// the pressure, the sidestep and the leap.

#include "Tests/SmokeHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

using namespace BossTestSmoke;

// ---- Played live: phase two's moves ----

struct FPhaseTwoWatch
{
	double Start = 0.0;
	double PhaseStart = 0.0;
	int32 Phase = 0;
	int32 Index = 0;
	bool bForced = false;
	bool bSawActive = false;
	float HighestRise = 0.f;
	bool bSawExposed = false;
	int32 DrainsBefore = 0;
	bool bMovedAway = false;
	int32 Timeouts = 0;
	float LongestLine = 0.f;     // cm: the Siphon's tether line at its longest
	bool bSawShotBall = false;   // Soul Mark's shot had its ball
	bool bLineAfterSnap = false; // the line still showed after the tether snapped
};

// After a forced transformation he has phase two's twelve moves (the orb shot included): each, forced with you placed in its range, reaches its
// hit window and ends by itself. The Finale leaves the floor and leaves him exposed; Soul Mark's shot shows as a ball;
// Soul Siphon's tether shows as a line from his hand to you and drains you up close, and a second one finds its tether
// (and its line) gone when you run past 10 m. A reset brings phase one's moves back.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FWatchPhaseTwo, FAutomationTestBase*, Test, TSharedRef<FPhaseTwoWatch>, Watch);
bool FWatchPhaseTwo::Update()
{
	FPhaseTwoWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	ABossTestGameMode* Mode = World ? World->GetAuthGameMode<ABossTestGameMode>() : nullptr;
	if (!Player || !Boss || !Mode)
	{
		Test->AddError(TEXT("no player, boss or game mode"));
		return true;
	}
	const double Now = FPlatformTime::Seconds();
	if (W.Start <= 0.0)
	{
		W.Start = W.PhaseStart = Now;
	}
	if (Now - W.Start > 120.0)
	{
		Test->AddError(FString::Printf(TEXT("ran out of time in phase %d, move %d"), W.Phase, W.Index));
		return true;
	}
	UCombatantComponent* PlayerCombat = Player->FindComponentByClass<UCombatantComponent>();
	const EBossState S = Boss->GetStates().GetState();
	auto Next = [&](int32 Phase) { W.Phase = Phase; W.PhaseStart = Now; };
	switch (W.Phase)
	{
	case 0: // into phase two
		if (!SmokeBossReady(Boss))
		{
			return false;
		}
		Boss->ForceTransformation();
		Next(1);
		return false;
	case 1:
		if (Boss->GetPhase() != 2 || Boss->IsTransforming() || !SmokeBossReady(Boss))
		{
			return false;
		}
		Test->TestEqual(TEXT("phase two's twelve moves"), Boss->GetActionCount(), 12);
		Test->TestEqual(TEXT("its first is Soul Cleave"), Boss->Actions.Num() > 0 ? Boss->Actions[0].Name : NAME_None, FName(TEXT("SoulCleave")));
		Test->TestEqual(TEXT("phase two's poise"), Boss->GetCombatant()->State.Poise.Threshold, Boss->PhaseTwoPoiseThreshold);
		W.Timeouts = Boss->GetStates().GetTimeoutCount();
		Next(2);
		return false;
	case 2: // each move in turn
	{
		if (W.Index >= Boss->GetActionCount())
		{
			Test->TestEqual(TEXT("no timeouts"), Boss->GetStates().GetTimeoutCount(), W.Timeouts);
			Next(3);
			return false;
		}
		const FName Name = Boss->Actions[W.Index].Name;
		const bool bSiphon = Name == FName(TEXT("SoulSiphon"));
		if (!W.bForced)
		{
			if (!SmokeBossReady(Boss))
			{
				return false;
			}
			const float Edge = Name == FName(TEXT("HarvestersPursuit")) ? 700.f : Name == FName(TEXT("SoulMark")) ? 600.f : bSiphon ? 400.f
				: Name == FName(TEXT("AerialExecution")) ? 500.f : Name == FName(TEXT("HarvestedSouls")) ? 800.f : 150.f;
			CentreSmokeBoss(Boss); // the moves before may have carried him to the wall, with you placed beyond it
			PlaceSmokePlayer(Player, Boss, Edge, 0.f);
			PlayerCombat->State.bImmune = !bSiphon; // the drain must be able to land
			W.DrainsBefore = Boss->GetDelivery()->GetDrainsLanded();
			W.bForced = Boss->ForceAction(W.Index);
			W.bSawActive = false;
			W.LongestLine = 0.f;
			W.bSawShotBall = false;
			W.PhaseStart = Now;
			return false;
		}
		if (S == EBossState::Attack)
		{
			if (const UStaticMeshComponent* Line = Boss->GetDelivery()->GetTetherLine())
			{
				const UStaticMesh* Mesh = Line->GetStaticMesh();
				W.LongestLine = FMath::Max(W.LongestLine, Mesh ? Line->GetComponentScale().Z * 2.f * Mesh->GetBounds().BoxExtent.Z : 0.f);
			}
			W.bSawShotBall |= Boss->GetDelivery()->GetProjectileBalls() > 0;
			W.bSawActive |= Boss->GetAttacks()->GetSample().Phase == EAttackPhase::Active;
			W.HighestRise = FMath::Max(W.HighestRise, Boss->GetAttacks()->GetRiseOffset());
			W.bSawExposed |= Boss->IsExposed();
			if (Now - W.PhaseStart > 9.0)
			{
				Test->AddError(FString::Printf(TEXT("%s never ended"), *Name.ToString()));
				return true;
			}
			return false;
		}
		Test->TestTrue(FString::Printf(TEXT("%s reached its hit window"), *Name.ToString()), W.bSawActive);
		if (Name == FName(TEXT("ExecutionersFinale")))
		{
			Test->TestTrue(FString::Printf(TEXT("the Finale left the floor (%.0f cm)"), W.HighestRise), W.HighestRise >= 250.f);
			Test->TestTrue(TEXT("and left him exposed"), W.bSawExposed);
		}
		if (bSiphon)
		{
			Test->TestEqual(TEXT("Soul Siphon drained you up close"), Boss->GetDelivery()->GetDrainsLanded(), W.DrainsBefore + 1);
			Test->TestTrue(TEXT("and took a soul fragment"), PlayerCombat->State.Health.Fragments >= 1);
			Test->TestTrue(FString::Printf(TEXT("its tether showed as a line from his hand to you (%.0f cm at its longest, you 4 m from his edge)"), W.LongestLine),
				W.LongestLine >= 350.f && W.LongestLine <= 900.f);
			Test->TestNull(TEXT("and the line let go at the drain"), Boss->GetDelivery()->GetTetherLine());
		}
		if (Name == FName(TEXT("SoulMark")))
		{
			Test->TestTrue(TEXT("Soul Mark's shot showed as a ball"), W.bSawShotBall);
		}
		PlayerCombat->State.bImmune = true;
		++W.Index;
		W.bForced = false;
		return false;
	}
	case 3: // a second Siphon, and you run past 10 m during its cast
	{
		const int32 SiphonIndex = Boss->Actions.IndexOfByPredicate([](const FBossAction& A) { return A.Name == FName(TEXT("SoulSiphon")); });
		if (!W.bForced)
		{
			if (!SmokeBossReady(Boss) || SiphonIndex == INDEX_NONE)
			{
				return SiphonIndex == INDEX_NONE ? (Test->AddError(TEXT("no Soul Siphon")), true) : false;
			}
			PlaceSmokePlayer(Player, Boss, 400.f, 0.f);
			PlayerCombat->State.bImmune = false;
			W.DrainsBefore = Boss->GetDelivery()->GetDrainsLanded();
			W.bForced = Boss->ForceAction(SiphonIndex);
			W.bMovedAway = false;
			W.bLineAfterSnap = false;
			W.PhaseStart = Now;
			return false;
		}
		if (!W.bMovedAway && Now - W.PhaseStart > 0.3)
		{
			PlaceSmokePlayer(Player, Boss, 1150.f, 0.f);
			W.bMovedAway = true;
			return false;
		}
		if (S == EBossState::Attack)
		{
			W.bLineAfterSnap |= Boss->GetDelivery()->HasTether() && !Boss->GetDelivery()->IsTethered() && Boss->GetDelivery()->GetTetherLine() != nullptr;
			if (W.bMovedAway && Now - W.PhaseStart > 0.7 && Boss->GetDelivery()->HasTether())
			{
				PlaceSmokePlayer(Player, Boss, 450.f, 0.f); // back in range: the snapped tether must still miss
			}
			return Now - W.PhaseStart > 9.0 ? (Test->AddError(TEXT("the second Siphon never ended")), true) : false;
		}
		Test->TestEqual(TEXT("the snapped tether drained nothing"), Boss->GetDelivery()->GetDrainsLanded(), W.DrainsBefore);
		Test->TestFalse(TEXT("and its line let go the moment it snapped"), W.bLineAfterSnap);
		PlayerCombat->State.bImmune = true;
		Mode->ResetEncounter();
		Next(4);
		return false;
	}
	default: // a reset: phase one's moves are back
		if (Boss->IsDormant() || Boss->GetStates().GetState() == EBossState::Intro)
		{
			return Now - W.PhaseStart > 10.0 ? (Test->AddError(TEXT("he never woke after the reset")), true) : false;
		}
		Test->TestEqual(TEXT("phase one's nine moves are back"), Boss->GetActionCount(), 9);
		Test->TestEqual(TEXT("phase one"), Boss->GetPhase(), 1);
		Test->TestEqual(TEXT("phase one's poise"), Boss->GetCombatant()->State.Poise.Threshold, Boss->GetCombatant()->PoiseThreshold);
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokePhaseTwoMoves, "BossTest.Smoke.PhaseTwoMoves", SmokeTestFlags)
bool FSmokePhaseTwoMoves::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.f));
	ADD_LATENT_AUTOMATION_COMMAND(FWatchPhaseTwo(this, MakeShared<FPhaseTwoWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

struct FPhaseTwoFightWatch
{
	bool bSameFight = false;
	double Start = 0.0;
	double FightStart = 0.0;
	double NextMove = 0.0;
	int32 Spot = 0;
	int32 Phase = 0;
	int32 Timeouts = 0;
	bool bCombo = false;
	const UAttackDefinition* Last = nullptr;
	TMap<FString, int32> Uses;
};

// Phase two on his own: after the transformation he fights an immune player moved between the bands every few seconds,
// and every one of phase two's twelve moves comes up, at least one combo plays, and nothing times out. Logs how often he
// picked each move.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FPhaseTwoFights, FAutomationTestBase*, Test, TSharedRef<FPhaseTwoFightWatch>, Watch);
bool FPhaseTwoFights::Update()
{
	FPhaseTwoFightWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	if (!Player || !Boss)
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
		W.Start = Now;
	}
	if (Now - W.Start > 240.0)
	{
		Test->AddError(FString::Printf(TEXT("ran out of time in phase %d"), W.Phase));
		return true;
	}
	Player->FindComponentByClass<UCombatantComponent>()->State.bImmune = true;
	const EBossState S = Boss->GetStates().GetState();
	if (W.Phase == 0)
	{
		if (S == EBossState::Dormant || S == EBossState::Intro)
		{
			return false;
		}
		Boss->ForceTransformation();
		W.Phase = 1;
		return false;
	}
	if (W.Phase == 1)
	{
		if (Boss->GetPhase() != 2 || Boss->IsTransforming())
		{
			return false;
		}
		W.Phase = 2;
		W.FightStart = W.NextMove = Now;
		W.Timeouts = Boss->GetStates().GetTimeoutCount();
	}
	// Which move each attack belongs to, counted once per start.
	const UAttackDefinition* Current = Boss->GetAttacks()->IsAttacking() ? Boss->GetAttacks()->GetCurrent() : nullptr;
	if (Current && Current != W.Last)
	{
		const FString Name = Current->GetName();
		const FString Move = Name.StartsWith(TEXT("DA_SoulCleave")) ? TEXT("SoulCleave") : Name.StartsWith(TEXT("DA_ReapingCross1")) ? TEXT("ReapingCross")
			: Name == TEXT("DA_SoulSiphon") ? TEXT("SoulSiphon") : Name == TEXT("DA_PursuitDash") ? TEXT("HarvestersPursuit")
			: Name == TEXT("DA_ExecutionersFinale") ? TEXT("ExecutionersFinale") : Name == TEXT("DA_SoulMarkPhaseTwo") ? TEXT("SoulMark")
			: Name == TEXT("DA_AerialExecution") ? TEXT("AerialExecution") : Name == TEXT("DA_SoulEruption") ? TEXT("SoulEruption")
			: Name == TEXT("DA_HarvestedSouls") ? TEXT("HarvestedSouls") : Name == TEXT("DA_Harvest1") ? TEXT("TheHarvest")
			: Name.StartsWith(TEXT("DA_SoulStep")) ? TEXT("SoulStep") : Name == TEXT("DA_OrbShot") ? TEXT("OrbShot") : FString();
		if (!Move.IsEmpty())
		{
			++W.Uses.FindOrAdd(Move);
		}
		else if (!Name.StartsWith(TEXT("DA_ReapingCross2")) && Name != TEXT("DA_PursuitSwing") && !Name.StartsWith(TEXT("DA_Harvest")))
		{
			Test->AddError(FString::Printf(TEXT("a phase-one attack in phase two: %s"), *Name));
		}
	}
	W.Last = Current;
	W.bCombo |= Boss->GetStringLength() >= 2 && Current != nullptr;
	if (Now >= W.NextMove)
	{
		// Close, medium, far, close at his side, extreme, medium again: in front of him, so every band comes up.
		const float Edges[] = { 150.f, 450.f, 800.f, 200.f, 1100.f, 350.f };
		const float Angles[] = { 0.f, 15.f, 0.f, 70.f, 0.f, 0.f };
		PlaceSmokePlayer(Player, Boss, Edges[W.Spot % 6], Angles[W.Spot % 6]);
		const FVector Centre = Boss->GetArenaCentre();
		FVector At = Player->GetActorLocation();
		const FVector Flat(At.X - Centre.X, At.Y - Centre.Y, 0.f);
		if (Flat.Size() > 1200.f)
		{
			At = FVector(Centre.X, Centre.Y, At.Z) + Flat.GetSafeNormal() * 1200.f;
			Player->SetActorLocation(At, false, nullptr, ETeleportType::TeleportPhysics);
		}
		++W.Spot;
		W.NextMove = Now + 4.0;
	}
	const bool bAll = W.Uses.Num() == 12;
	if (!bAll && Now - W.FightStart < 180.0)
	{
		return false;
	}
	FString Counts;
	for (const TPair<FString, int32>& U : W.Uses)
	{
		Counts += FString::Printf(TEXT("%s %d, "), *U.Key, U.Value);
	}
	Test->AddInfo(FString::Printf(TEXT("phase two in %.0f s: %s"), Now - W.FightStart, *Counts));
	UE_LOG(LogBossTest, Display, TEXT("BossTest: phase two moves in %.0f s: %s"), Now - W.FightStart, *Counts);
	for (const TCHAR* Move : { TEXT("SoulCleave"), TEXT("ReapingCross"), TEXT("SoulSiphon"), TEXT("HarvestersPursuit"), TEXT("ExecutionersFinale"), TEXT("SoulMark"),
		TEXT("AerialExecution"), TEXT("SoulEruption"), TEXT("HarvestedSouls"), TEXT("TheHarvest"), TEXT("SoulStep"), TEXT("OrbShot") })
	{
		Test->TestTrue(FString::Printf(TEXT("he used %s on his own"), Move), W.Uses.Contains(Move));
	}
	Test->TestTrue(TEXT("at least one string of two moves or more"), W.bCombo);
	Test->TestEqual(TEXT("no state timed out"), Boss->GetStates().GetTimeoutCount(), W.Timeouts);
	return true;
}

struct FSoulMovesWatch
{
	double Start = 0.0;
	double StepStart = 0.0;
	int32 Step = 0;
	bool bForced = false;
	bool bSawExposed = false;
	bool bStaggered = false;
	float HighestRise = 0.f;
	float HealthBefore = 0.f;
	float EdgeBefore = 0.f;
	int32 ReleasedBefore = 0;
	bool bReleased = false;
	float LastHealth = 0.f;
	TArray<double> HitTimes;   // when your health dropped, while souls were on their way
	double CastWorld = 0.0;    // world seconds the souls' cast was forced
	float ShotWindup = 0.f;    // the orb shot's windup: its soul should fly as it ends
};

// His soul moves against a player who can be hit: Soul Eruption's burst catches you behind him and leaves him exposed;
// Aerial Execution rises, dives across the gap and lands its burst. Phase two starts him low on souls, so his first
// summon waits. Harvested Souls summons six souls, each a ball, that stay with him: none fly during the cast, he holds
// them a few seconds before any can go, they're still circling after another move and a stagger, and he lets them go
// one or two at a time (one hits you standing still, two hit you 0.70 s or more apart). A cast cut short before its hit
// window summons nothing.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FWatchSoulMoves, FAutomationTestBase*, Test, TSharedRef<FSoulMovesWatch>, Watch);
bool FWatchSoulMoves::Update()
{
	FSoulMovesWatch& W = Watch.Get();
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
		W.Start = W.StepStart = Now;
	}
	if (Now - W.Start > 90.0)
	{
		Test->AddError(FString::Printf(TEXT("ran out of time at step %d"), W.Step));
		return true;
	}
	UCombatantComponent* PlayerCombat = Player->FindComponentByClass<UCombatantComponent>();
	const UDeliveryComponent* Delivery = Boss->GetDelivery();
	const EBossState S = Boss->GetStates().GetState();
	auto IndexOf = [Boss](const TCHAR* Name) { return Boss->Actions.IndexOfByPredicate([Name](const FBossAction& A) { return A.Name == FName(Name); }); };
	auto Next = [&]() { ++W.Step; W.StepStart = Now; W.bForced = false; PlayerCombat->State.bImmune = true; };
	// Forces Move with you placed Edge cm away at Angle degrees, at full health and open to hits.
	auto Force = [&](const TCHAR* Move, float Edge, float Angle)
	{
		if (!SmokeBossReady(Boss) || IndexOf(Move) == INDEX_NONE)
		{
			return false;
		}
		// From the arena's centre, so the spot in front of him is inside the wall (the leap moves him several metres).
		const FVector Centre = Boss->GetArenaCentre();
		Boss->SetActorLocation(FVector(Centre.X, Centre.Y, Boss->GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
		PlaceSmokePlayer(Player, Boss, Edge, Angle);
		PlayerCombat->State.bImmune = false;
		PlayerCombat->State.Health.Current = PlayerCombat->State.Health.Max();
		W.HealthBefore = PlayerCombat->State.Health.Current;
		W.EdgeBefore = SmokeEdge(Player, Boss);
		W.ReleasedBefore = Delivery->GetSoulsReleased();
		W.HighestRise = 0.f;
		W.bSawExposed = false;
		W.bForced = Boss->ForceAction(IndexOf(Move));
		W.StepStart = Now;
		return W.bForced;
	};
	const float Lost = W.HealthBefore - PlayerCombat->State.Health.Current;
	switch (W.Step)
	{
	case 0: // into phase two
		if (!SmokeBossReady(Boss))
		{
			return false;
		}
		PlayerCombat->State.bImmune = true;
		Boss->ForceTransformation();
		Next();
		return false;
	case 1:
		if (Boss->GetPhase() != 2 || Boss->IsTransforming() || !SmokeBossReady(Boss))
		{
			return Now - W.StepStart > 15.0 ? (Test->AddError(TEXT("never reached phase two")), true) : false;
		}
		Test->TestTrue(FString::Printf(TEXT("phase two starts him low on souls (low for %.1f s), so his first summon waits %.0f s like a refill"),
			Boss->GetSoulsLowFor(), Boss->SoulRecastDelay), Boss->GetSoulsLowFor() < 5.f
			&& Boss->GetDirector().GetTuning().SummonAfterLow == Boss->SoulRecastDelay && Boss->SoulRecastDelay >= 10.f);
		Next();
		return false;
	case 2: // Soul Eruption, you 1.5 m behind him
		if (!W.bForced)
		{
			Force(TEXT("SoulEruption"), 150.f, 180.f);
			return false;
		}
		if (S == EBossState::Attack)
		{
			W.bSawExposed |= Boss->IsExposed();
			return Now - W.StepStart > 8.0 ? (Test->AddError(TEXT("Soul Eruption never ended")), true) : false;
		}
		Test->TestEqual(TEXT("Soul Eruption's burst caught you behind him for 50"), Lost, 50.f, 0.5f);
		Test->TestTrue(TEXT("and left him exposed"), W.bSawExposed);
		Next();
		return false;
	case 3: // Aerial Execution from 6 m
		if (!W.bForced)
		{
			Force(TEXT("AerialExecution"), 600.f, 0.f);
			return false;
		}
		if (S == EBossState::Attack)
		{
			W.HighestRise = FMath::Max(W.HighestRise, Boss->GetAttacks()->GetRiseOffset());
			return Now - W.StepStart > 8.0 ? (Test->AddError(TEXT("Aerial Execution never ended")), true) : false;
		}
		Test->TestTrue(FString::Printf(TEXT("the leap rose (%.0f cm)"), W.HighestRise), W.HighestRise >= 200.f);
		Test->TestTrue(FString::Printf(TEXT("and crossed the gap (%.0f cm, now %.0f)"), W.EdgeBefore, SmokeEdge(Player, Boss)), SmokeEdge(Player, Boss) < 200.f);
		Test->TestEqual(TEXT("its landing burst hit you for 55"), Lost, 55.f, 0.5f);
		Next();
		return false;
	case 4: // Harvested Souls from 9 m, with his AI off so only the test lets souls go
		if (!W.bForced)
		{
			if (Boss->bAIEnabled)
			{
				Boss->ToggleAI();
			}
			Force(TEXT("HarvestedSouls"), 900.f, 0.f);
			W.CastWorld = World->GetTimeSeconds();
			return false;
		}
		if (S == EBossState::Attack)
		{
			return Now - W.StepStart > 8.0 ? (Test->AddError(TEXT("Harvested Souls never ended")), true) : false;
		}
		Test->TestEqual(TEXT("six souls circle him after the cast"), Delivery->GetCirclingSouls(), 6);
		Test->TestEqual(TEXT("and all six are ready to go"), Delivery->GetReadySouls(), 6);
		Test->TestEqual(TEXT("none flew during the cast"), Delivery->GetSoulsReleased() - W.ReleasedBefore, 0);
		Test->TestEqual(TEXT("each one shows as a ball"), Delivery->GetSoulBalls(), 6);
		Test->TestTrue(FString::Printf(TEXT("he holds them %.1f s from the cast before any can go (%.0f-%.0f s once they're his)"),
			Boss->GetNextVolleyTime() - W.CastWorld, Boss->SoulHoldMin, Boss->SoulHoldMax),
			Boss->GetNextVolleyTime() >= W.CastWorld + Boss->SoulHoldMin && Boss->GetNextVolleyTime() <= World->GetTimeSeconds() + Boss->SoulHoldMax);
		Next();
		return false;
	case 5: // they stay through another move and a stagger
		if (!W.bForced)
		{
			Force(TEXT("SoulCleave"), 150.f, 0.f);
			return false;
		}
		if (!W.bStaggered)
		{
			if (S == EBossState::Attack)
			{
				return Now - W.StepStart > 8.0 ? (Test->AddError(TEXT("Soul Cleave never ended")), true) : false;
			}
			Test->TestEqual(TEXT("still six after Soul Cleave"), Delivery->GetCirclingSouls(), 6);
			Boss->ForceStagger();
			W.bStaggered = true;
			W.StepStart = Now;
			return false;
		}
		if (Now - W.StepStart < 1.0)
		{
			return false;
		}
		Test->TestEqual(TEXT("still six through his stagger"), Delivery->GetCirclingSouls(), 6);
		W.bStaggered = false;
		Next();
		return false;
	case 6: // one soul at you standing 9 m away
		if (!W.bReleased)
		{
			if (!SmokeBossReady(Boss))
			{
				return Now - W.StepStart > 8.0 ? (Test->AddError(TEXT("he never got up from the stagger")), true) : false;
			}
			PlaceSmokePlayer(Player, Boss, 900.f, 0.f);
			PlayerCombat->State.bImmune = false;
			W.HealthBefore = W.LastHealth = PlayerCombat->State.Health.Current;
			W.HitTimes.Reset();
			W.ReleasedBefore = Delivery->GetSoulsReleased();
			W.bReleased = Boss->ReleaseSoulsNow(1) == 1;
			W.StepStart = Now;
			return false;
		}
		if (PlayerCombat->State.Health.Current < W.LastHealth - 0.5f)
		{
			W.HitTimes.Add(Now);
		}
		W.LastHealth = PlayerCombat->State.Health.Current;
		if (Delivery->GetSoulsBusyFor() > 0.f || Delivery->GetSoulsReleased() == W.ReleasedBefore)
		{
			return Now - W.StepStart > 5.0 ? (Test->AddError(TEXT("the soul never arrived")), true) : false;
		}
		Test->TestEqual(TEXT("the soul let go hit you standing still, once"), W.HitTimes.Num(), 1);
		Test->TestTrue(FString::Printf(TEXT("for at least 25 (%.0f lost)"), Lost), Lost >= 25.f - 0.5f);
		Test->TestEqual(TEXT("five left circling him"), Delivery->GetCirclingSouls(), 5);
		W.bReleased = false;
		PlayerCombat->State.bImmune = true;
		Next();
		return false;
	case 7: // two at once: both hit, the second a rolled gap after the first
		if (!W.bReleased)
		{
			PlaceSmokePlayer(Player, Boss, 900.f, 0.f);
			PlayerCombat->State.bImmune = false;
			PlayerCombat->State.Health.Current = PlayerCombat->State.Health.Max();
			W.HealthBefore = W.LastHealth = PlayerCombat->State.Health.Current;
			W.HitTimes.Reset();
			W.ReleasedBefore = Delivery->GetSoulsReleased();
			W.bReleased = Boss->ReleaseSoulsNow(2) == 2;
			W.StepStart = Now;
			return !W.bReleased ? (Test->AddError(TEXT("he couldn't let two go")), true) : false;
		}
		if (PlayerCombat->State.Health.Current < W.LastHealth - 0.5f)
		{
			W.HitTimes.Add(Now);
		}
		W.LastHealth = PlayerCombat->State.Health.Current;
		if (Delivery->GetSoulsBusyFor() > 0.f || Delivery->GetSoulsReleased() - W.ReleasedBefore < 2)
		{
			return Now - W.StepStart > 6.0 ? (Test->AddError(TEXT("the two souls never arrived")), true) : false;
		}
		if (Test->TestEqual(TEXT("both hit you standing still"), W.HitTimes.Num(), 2))
		{
			const double Gap = W.HitTimes[1] - W.HitTimes[0];
			Test->TestTrue(FString::Printf(TEXT("%.2f s apart (at least 0.65: a second dodge fits)"), Gap), Gap >= 0.65);
		}
		Test->TestEqual(TEXT("three left circling him"), Delivery->GetCirclingSouls(), 3);
		W.bReleased = false;
		PlayerCombat->State.bImmune = true;
		Next();
		return false;
	case 8: // the orb shot: he points, and the soul flies as the point lands, not before
		if (!W.bReleased)
		{
			if (!SmokeBossReady(Boss))
			{
				return Now - W.StepStart > 8.0 ? (Test->AddError(TEXT("he was never ready for the orb shot")), true) : false;
			}
			PlaceSmokePlayer(Player, Boss, 900.f, 0.f);
			W.ReleasedBefore = Delivery->GetSoulsReleased();
			W.bReleased = Boss->SendSoulsNow(1) == 1;
			W.ShotWindup = Boss->GetAttacks()->GetCurrent() ? Boss->GetAttacks()->GetCurrent()->GetTiming().Windup : 0.f;
			W.StepStart = Now;
			return !W.bReleased ? (Test->AddError(TEXT("no orb shot")), true) : false;
		}
		if (Delivery->GetSoulsReleased() == W.ReleasedBefore)
		{
			return Now - W.StepStart > 3.0 ? (Test->AddError(TEXT("the orb shot's soul never flew")), true) : false;
		}
		{
			const UAttackDefinition* Now_ = Boss->GetAttacks()->GetCurrent();
			const float At = Boss->GetAttacks()->GetElapsed();
			Test->TestTrue(FString::Printf(TEXT("it flew %.2f s into the orb shot, as the point landed (%.2f s), not before"), At, W.ShotWindup),
				Now_ && Now_->GetName() == TEXT("DA_OrbShot") && At >= W.ShotWindup - 0.05f && At <= W.ShotWindup + 0.10f);
		}
		Test->TestEqual(TEXT("two left circling him"), Delivery->GetCirclingSouls(), 2);
		W.bReleased = false;
		Next();
		return false;
	case 9: // staggered while pointing: the soul he chose stays with him
		if (!W.bReleased)
		{
			// (past the short pause after his last move: a pause can't go straight into an attack)
			if (!SmokeBossReady(Boss) || Boss->GetStates().GetState() == EBossState::Neutral)
			{
				return Now - W.StepStart > 8.0 ? (Test->AddError(TEXT("he never finished the orb shot")), true) : false;
			}
			W.ReleasedBefore = Delivery->GetSoulsReleased();
			W.bReleased = Boss->SendSoulsNow(1) == 1;
			W.StepStart = Now;
			return !W.bReleased ? (Test->AddError(TEXT("no second orb shot")), true) : false;
		}
		if (!W.bStaggered)
		{
			if (Boss->GetAttacks()->GetElapsed() >= 0.3f)
			{
				Test->TestEqual(TEXT("mid-point: one about to fly"), Delivery->GetReadySouls(), 1);
				Boss->ForceStagger();
				W.bStaggered = true;
				W.StepStart = Now;
			}
			return Now - W.StepStart > 3.0 ? (Test->AddError(TEXT("the orb shot never got going")), true) : false;
		}
		if (Now - W.StepStart < 1.0)
		{
			return false;
		}
		Test->TestEqual(TEXT("staggered before he sent it: no soul flew"), Delivery->GetSoulsReleased(), W.ReleasedBefore);
		Test->TestEqual(TEXT("both back, ready to go"), Delivery->GetReadySouls(), 2);
		W.bReleased = false;
		W.bStaggered = false;
		Next();
		return false;
	case 10: // a cast stopped before its hit window: the new souls fade, his two stay
		if (!W.bForced)
		{
			Force(TEXT("HarvestedSouls"), 900.f, 0.f);
			return false;
		}
		if (!W.bStaggered)
		{
			if (Boss->GetAttacks()->GetElapsed() >= 0.4f)
			{
				Test->TestEqual(TEXT("mid-cast: topped up to six"), Delivery->GetCirclingSouls(), 6);
				Boss->ForceStagger();
				W.bStaggered = true;
				W.StepStart = Now;
			}
			return Now - W.StepStart > 5.0 ? (Test->AddError(TEXT("the cast never got going")), true) : false;
		}
		if (Now - W.StepStart < 0.5)
		{
			return false;
		}
		Test->TestEqual(TEXT("the cast cut short: back to his two"), Delivery->GetCirclingSouls(), 2);
		Test->TestEqual(TEXT("and the faded ones' balls are gone"), Delivery->GetSoulBalls(), 2);
		PlayerCombat->State.bImmune = true;
		Boss->ToggleAI();
		return true;
	default:
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeSoulMoves, "BossTest.Smoke.SoulMoves", SmokeTestFlags)
bool FSmokeSoulMoves::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.f));
	ADD_LATENT_AUTOMATION_COMMAND(FWatchSoulMoves(this, MakeShared<FSoulMovesWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokePhaseTwoFights, "BossTest.Smoke.PhaseTwoFights", SmokeTestFlags)
bool FSmokePhaseTwoFights::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.f));
	ADD_LATENT_AUTOMATION_COMMAND(FPhaseTwoFights(this, MakeShared<FPhaseTwoFightWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndFixedStep());
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

// ---- Played live: a player who runs instead of dodging ----

struct FRunnerWatch
{
	bool bSameFight = false;
	double Start = 0.0;
	double LegStart = 0.0;
	double LastNow = 0.0;
	int32 Leg = 0;              // 0 waiting for him, then the legs below, then done
	bool bSprinting = false;
	bool bMoving = false;
	float LastHealth = -1.f;
	int32 Hits = 0;
	float FirstHitAt = -1.f;
	float ChaseTime = 0.f;
	float GapSum = 0.f;
	int32 GapSamples = 0;
	int32 SoulsAtStart = 0;
	const UAttackDefinition* Last = nullptr;
	TMap<FString, int32> Started;
	TMap<FString, int32> Landed;
	TMap<FString, float> StateTime;
	TArray<int32> HitsPerLeg;
	// Evading: attacks the player could run from (free to move when its tell showed), and which of those still hit.
	bool bTellSeen = false;
	bool bFairChance = false;
	bool bLandedThis = false;
	TMap<FString, int32> FairStarts;
	TMap<FString, int32> FairLanded;
	int32 PressFair = 0, PressLanded = 0, PlantedFair = 0, PlantedLanded = 0;
	float TellGap = 0.f;           // edge gap when this attack's tell showed, cm
	FString FairLog;               // each fair chance: the swing, the gap at its tell, caught or not
};

namespace
{
	// The runner's legs: in each phase, running away, running and sprinting when he's close, then staying near him and
	// running away only once he starts an attack. Leg 4 is his transformation.
	enum class ERunnerLeg : uint8 { Run, Sprint, Evade };
	ERunnerLeg RunnerLegKind(int32 Leg) { return Leg == 1 || Leg == 5 ? ERunnerLeg::Run : Leg == 2 || Leg == 6 ? ERunnerLeg::Sprint : ERunnerLeg::Evade; }
	// The evade leg runs longer: its checks judge what share of his swings catch you, which needs more than a handful.
	float RunnerLegSeconds(int32 Leg) { return RunnerLegKind(Leg) == ERunnerLeg::Evade ? 60.f : 30.f; }

	// Which way a player who only wants to get away would run: straight away from him, and along the wall once it's
	// close, turning the way that's still away from him.
	FVector RunnerDirection(const FVector& Player, const FVector& Boss, const FVector& Centre, float Radius)
	{
		const FVector Away = (Player - Boss).GetSafeNormal2D();
		const FVector Out = ((Player - Centre) * FVector(1.f, 1.f, 0.f)).GetSafeNormal();
		if ((Player + Away * 300.f - Centre).Size2D() < Radius - 200.f || Out.IsNearlyZero())
		{
			return Away;
		}
		FVector Along(-Out.Y, Out.X, 0.f);
		if (FVector::DotProduct(Along, Away) < 0.f)
		{
			Along = -Along;
		}
		return (Along - Out * 0.3f).GetSafeNormal();
	}
}

// A player who never dodges, attacks or heals, in three styles per phase: running away for 30 s; running and sprinting
// whenever he's within 5 m; and waiting 2.5-3.5 m from him, running away only once an attack of his has been going for
// 0.25 s (a human's reaction to its tell). Their health is topped up so they never die. Logs how often and with what he
// hit them, and how he spent his time; checks he hits the runner in each phase, that the swings which press in catch
// the evader, and that it outruns at least some planted ones.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FRunnerIsCaught, FAutomationTestBase*, Test, TSharedRef<FRunnerWatch>, Watch);
bool FRunnerIsCaught::Update()
{
	FRunnerWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!Player || !Boss || !PC)
	{
		Test->AddError(TEXT("no player, boss or controller"));
		return true;
	}
	const double Now = World->GetTimeSeconds(); // game time: on the fixed step it's the same every run
	if (W.Start <= 0.0 && !StartSameFight(W.bSameFight, World, Boss))
	{
		return false;
	}
	if (W.Start <= 0.0)
	{
		W.Start = W.LastNow = Now;
	}
	const float Dt = static_cast<float>(Now - W.LastNow);
	W.LastNow = Now;
	if (Now - W.Start > 300.0)
	{
		Test->AddError(FString::Printf(TEXT("ran out of time in leg %d"), W.Leg));
		return true;
	}
	UCombatantComponent* Combat = Player->FindComponentByClass<UCombatantComponent>();
	auto Press = [PC](const FKey& Key, bool bDown) { PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f)); };
	auto SetMoving = [&](bool bOn)
	{
		if (bOn != W.bMoving)
		{
			Press(EKeys::W, bOn);
			W.bMoving = bOn;
		}
	};
	auto BeginLeg = [&](int32 Leg)
	{
		W.Leg = Leg;
		W.LegStart = Now;
		W.Hits = 0;
		W.FirstHitAt = -1.f;
		W.ChaseTime = 0.f;
		W.GapSum = 0.f;
		W.GapSamples = 0;
		W.Started.Reset();
		W.Landed.Reset();
		W.StateTime.Reset();
		W.FairStarts.Reset();
		W.FairLanded.Reset();
		W.bTellSeen = W.bFairChance = W.bLandedThis = false;
		W.PressFair = W.PressLanded = W.PlantedFair = W.PlantedLanded = 0;
		W.FairLog.Reset();
		W.Last = nullptr;
		W.SoulsAtStart = Boss->GetDelivery()->GetSoulsReleased();
		Combat->State.Health.Current = Combat->State.Health.Max();
		W.LastHealth = Combat->State.Health.Current;
		Player->SetStaminaForTesting(Player->GetActions().Stamina.Max);
		PlaceSmokePlayer(Player, Boss, RunnerLegKind(Leg) == ERunnerLeg::Evade ? 250.f : 400.f, 0.f);
	};
	auto EndLeg = [&]()
	{
		SetMoving(false);
		Press(EKeys::LeftShift, false);
		W.bSprinting = false;
		FString Started, Landed, Time;
		for (const TPair<FString, int32>& It : W.Started)
		{
			Started += FString::Printf(TEXT("%s x%d "), *It.Key, It.Value);
		}
		for (const TPair<FString, int32>& It : W.Landed)
		{
			Landed += FString::Printf(TEXT("%s x%d "), *It.Key, It.Value);
		}
		for (const TPair<FString, float>& It : W.StateTime)
		{
			Time += FString::Printf(TEXT("%s %.1f s, "), *It.Key, It.Value);
		}
		FString Fair;
		for (const TPair<FString, int32>& It : W.FairStarts)
		{
			Fair += FString::Printf(TEXT("%s %d/%d, "), *It.Key, W.FairLanded.FindRef(It.Key), It.Value);
		}
		const ERunnerLeg Kind = RunnerLegKind(W.Leg);
		const FString Name = FString::Printf(TEXT("phase %s, %s"), W.Leg < 4 ? TEXT("one") : TEXT("two"),
			Kind == ERunnerLeg::Run ? TEXT("running") : Kind == ERunnerLeg::Sprint ? TEXT("running and sprinting") : TEXT("staying near, running when he attacks"));
		UE_LOG(LogBossTest, Display, TEXT("BossTest runner: %s: %d hits in %.0f s (first at %.1f s), chasing %.1f s, mean gap %.1f m, %d souls released"),
			*Name, W.Hits, RunnerLegSeconds(W.Leg), W.FirstHitAt, W.ChaseTime, W.GapSamples > 0 ? W.GapSum / W.GapSamples / 100.f : 0.f,
			Boss->GetDelivery()->GetSoulsReleased() - W.SoulsAtStart);
		UE_LOG(LogBossTest, Display, TEXT("BossTest runner:   he started: %s"), *Started);
		UE_LOG(LogBossTest, Display, TEXT("BossTest runner:   landed: %s"), *Landed);
		UE_LOG(LogBossTest, Display, TEXT("BossTest runner:   his time: %s"), *Time);
		if (Kind == ERunnerLeg::Evade)
		{
			UE_LOG(LogBossTest, Display, TEXT("BossTest runner:   hit / ran from it with a fair chance: %s"), *Fair);
			UE_LOG(LogBossTest, Display, TEXT("BossTest runner:   each, with your gap at its tell: %s"), *W.FairLog);
			// Running from a swing that presses in doesn't work; running from a planted one does. Only judged on a few samples,
			// so "most" means at least 60%: one lucky escape in three isn't a failure, two in four is.
			if (W.PressFair >= 3)
			{
				Test->TestTrue(FString::Printf(TEXT("%s: pressing swings caught the runner %d of %d times"), *Name, W.PressLanded, W.PressFair),
					W.PressLanded * 10 >= W.PressFair * 6);
			}
			if (W.PlantedFair >= 3)
			{
				// With room behind you a planted swing can be outrun; against the wall it may still catch you.
				Test->TestTrue(FString::Printf(TEXT("%s: the runner outran %d of %d planted swings (at least one)"), *Name, W.PlantedFair - W.PlantedLanded, W.PlantedFair),
					W.PlantedLanded < W.PlantedFair);
			}
		}
		else
		{
			Test->TestTrue(FString::Printf(TEXT("%s: he hit the runner (%d times)"), *Name, W.Hits), W.Hits >= 1);
		}
		W.HitsPerLeg.Add(W.Hits);
	};

	const EBossState S = Boss->GetStates().GetState();
	if (W.Leg == 0)
	{
		if (S == EBossState::Dormant || S == EBossState::Intro)
		{
			return false;
		}
		if (!Boss->bAIEnabled)
		{
			Boss->ToggleAI();
		}
		if (Player->IsLockedOn())
		{
			Press(EKeys::Tab, true);
			Press(EKeys::Tab, false);
		}
		BeginLeg(1);
		return false;
	}
	if (W.Leg == 4)
	{
		// Into phase two, then on once he's ready.
		Combat->State.bImmune = true;
		if (Boss->GetPhase() != 2 || Boss->IsTransforming() || S == EBossState::Transformation)
		{
			return false;
		}
		Combat->State.bImmune = false;
		BeginLeg(5);
		return false;
	}

	// Count his hits by the health they take, then top it back up.
	const float Health = Combat->State.Health.Current;
	if (Health < W.LastHealth - 0.5f)
	{
		++W.Hits;
		if (W.FirstHitAt < 0.f)
		{
			W.FirstHitAt = static_cast<float>(Now - W.LegStart);
		}
		const UAttackDefinition* By = Boss->GetAttacks()->GetCurrent();
		++W.Landed.FindOrAdd(By ? By->GetName() : FString(TEXT("a shot after his attack")));
		W.bLandedThis = By != nullptr;
	}
	Combat->State.Health.Current = Combat->State.Health.Max();
	W.LastHealth = Combat->State.Health.Current;

	const UAttackComponent* Attacks = Boss->GetAttacks();
	const UAttackDefinition* Current = Attacks->IsAttacking() ? Attacks->GetCurrent() : nullptr;
	if (Current != W.Last)
	{
		if (W.Last && W.bFairChance)
		{
			++W.FairStarts.FindOrAdd(W.Last->GetName());
			W.FairLanded.FindOrAdd(W.Last->GetName()) += W.bLandedThis ? 1 : 0;
			W.FairLog += FString::Printf(TEXT("%s %.1f m %s, "), *W.Last->GetName(), W.TellGap / 100.f, W.bLandedThis ? TEXT("hit") : TEXT("ran"));
			// Swings that press in, against planted swings slow enough to run from (not the dash swings).
			if (W.Last->bPressesIn)
			{
				++W.PressFair;
				W.PressLanded += W.bLandedThis ? 1 : 0;
			}
			else if (!W.Last->SocketStart.IsNone() && W.Last->LungeCap > 0.f && W.Last->GetTiming().Windup >= 0.6f)
			{
				++W.PlantedFair;
				W.PlantedLanded += W.bLandedThis ? 1 : 0;
			}
		}
		W.bTellSeen = W.bFairChance = W.bLandedThis = false;
		if (Current)
		{
			++W.Started.FindOrAdd(Current->GetName());
		}
	}
	W.Last = Current;
	if (Current && !W.bTellSeen && Attacks->GetElapsed() >= 0.25f)
	{
		// A fair chance: free to move when the tell showed (not still reeling from his last hit), at least 1.5 m from
		// him, and not running into him.
		W.bTellSeen = true;
		W.TellGap = SmokeEdge(Player, Boss);
		const FVector Away = (Player->GetActorLocation() - Boss->GetActorLocation()).GetSafeNormal2D();
		W.bFairChance = Player->GetActions().GetState() == EPlayerState::Free && SmokeEdge(Player, Boss) >= 150.f
			&& FVector::DotProduct(Player->GetVelocity(), Away) >= -50.f;
	}
	// A swing that reaches you while you can't be hit (still down from his last knockdown) says nothing about running.
	if (Current && W.bFairChance && Attacks->GetSample().Phase == EAttackPhase::Active
		&& (Combat->State.bImmune || Player->GetActions().IsInvulnerable()))
	{
		W.bFairChance = false;
	}

	const float Gap = SmokeEdge(Player, Boss);
	W.GapSum += Gap;
	++W.GapSamples;
	W.StateTime.FindOrAdd(FBossStateMachine::StateName(S)) += Dt;
	if (S == EBossState::Approach && Boss->GetDirector().PursuitActive())
	{
		W.ChaseTime += Dt;
	}

	// Running: face the way out and hold W; the sprinting legs hold Shift while he's within 5 m, until the bar runs low.
	// Evading: walk up to him between his attacks, and run once one has been going for 0.25 s.
	const ERunnerLeg Kind = RunnerLegKind(W.Leg);
	const FVector Out = RunnerDirection(Player->GetActorLocation(), Boss->GetActorLocation(), Boss->GetArenaCentre(), Boss->ArenaRadius);
	if (Kind == ERunnerLeg::Evade && !(Current && Attacks->GetElapsed() >= 0.25f))
	{
		const FVector In = (Boss->GetActorLocation() - Player->GetActorLocation()).GetSafeNormal2D();
		PC->SetControlRotation(FRotator(0.f, In.Rotation().Yaw, 0.f));
		SetMoving(Gap > 350.f || (W.bMoving && Gap > 250.f));
	}
	else
	{
		PC->SetControlRotation(FRotator(0.f, Out.Rotation().Yaw, 0.f));
		SetMoving(true);
	}
	const float Stamina = Player->GetActions().Stamina.Current;
	const bool bWantSprint = Kind == ERunnerLeg::Sprint && (W.bSprinting ? Stamina > 5.f : Gap < 500.f && Stamina > 30.f);
	if (bWantSprint != W.bSprinting)
	{
		Press(EKeys::LeftShift, bWantSprint);
		W.bSprinting = bWantSprint;
	}

	if (Now - W.LegStart < RunnerLegSeconds(W.Leg))
	{
		return false;
	}
	EndLeg();
	if (W.Leg == 3)
	{
		W.Leg = 4;
		Boss->ForceTransformation();
		return false;
	}
	if (W.Leg < 7)
	{
		BeginLeg(W.Leg + 1);
		return false;
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeRunnerIsCaught, "BossTest.Smoke.RunnerIsCaught", SmokeTestFlags)
bool FSmokeRunnerIsCaught::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.f));
	ADD_LATENT_AUTOMATION_COMMAND(FRunnerIsCaught(this, MakeShared<FRunnerWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndFixedStep());
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

// ---- Step 9c: the Harvest and Soul Step ----

namespace
{
	// Into phase two, with his AI off. True once he's ready for forced moves.
	bool SmokePhaseTwoReady(ABossCharacter* Boss, int32& Step)
	{
		if (Step == 0)
		{
			if (SmokeBossReady(Boss))
			{
				Boss->ForceTransformation();
				Step = 1;
			}
			return false;
		}
		return Boss->GetPhase() == 2 && !Boss->IsTransforming() && SmokeBossReady(Boss);
	}
}

struct FHarvestWatch
{
	double Start = 0.0;
	double Forced = 0.0;
	int32 Setup = 0;
	int32 Version = 0;
	bool bForced = false;
	bool bGuardRun = false;
	TArray<FString> Played;        // each step's attack, in order
	TArray<bool> SawActive;        // per step: reached its hit window
	bool bGlowDuring = false;
	bool bBroken = false;
};

// The Harvest, forced in each of its five versions with you in front of him: every planned hit plays in order and reaches
// its hit window, the string ends by itself, and his hammer's glow is lit during it and gone after. Then your guard,
// with too little stamina for a second block, breaks on hit 2: he swaps to its stop version and hit 3 never comes.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FHarvestRun, FAutomationTestBase*, Test, TSharedRef<FHarvestWatch>, Watch);
bool FHarvestRun::Update()
{
	FHarvestWatch& W = Watch.Get();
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
	if (Now - W.Start > 120.0)
	{
		Test->AddError(FString::Printf(TEXT("ran out of time at version %d"), W.Version));
		return true;
	}
	if (!SmokePhaseTwoReady(Boss, W.Setup) && !W.bForced)
	{
		return false;
	}
	const int32 Harvest = Boss->Actions.IndexOfByPredicate([](const FBossAction& A) { return A.Name == FName(TEXT("TheHarvest")); });
	if (Harvest == INDEX_NONE)
	{
		Test->AddError(TEXT("no Harvest in phase two"));
		return true;
	}
	UCombatantComponent* PlayerCombat = Player->FindComponentByClass<UCombatantComponent>();
	if (!W.bForced)
	{
		CentreSmokeBoss(Boss);
		PlaceSmokePlayer(Player, Boss, 150.f, 0.f);
		// Face him: the guard only stops what comes from in front, and he turns with the camera.
		const FRotator ToHim = (Boss->GetActorLocation() - Player->GetActorLocation()).GetSafeNormal2D().Rotation();
		Player->SetActorRotation(ToHim);
		PC->SetControlRotation(ToHim);
		W.Played.Reset();
		W.SawActive.Reset();
		W.bGlowDuring = false;
		W.bBroken = false;
		if (W.bGuardRun)
		{
			PlayerCombat->State.bImmune = false;
			if (Now - W.Forced < 0.5)
			{
				return false; // the guard goes up first
			}
			// Enough for hit 1's block (45) and the guard's drain, too little for hit 2's: it overdraws and breaks.
			Player->SetStaminaForTesting(70.f);
		}
		else
		{
			PlayerCombat->State.bImmune = true;
		}
		W.bForced = Boss->ForceAction(Harvest, W.bGuardRun ? 2 : W.Version);
		W.Forced = Now;
		return false;
	}
	const UAttackDefinition* Current = Boss->GetStates().GetState() == EBossState::Attack ? Boss->GetAttacks()->GetCurrent() : nullptr;
	W.bBroken |= Player->GetActions().GetState() == EPlayerState::GuardBroken;
	if (Current)
	{
		if (W.Played.Num() == 0 || W.Played.Last() != Current->GetName())
		{
			W.Played.Add(Current->GetName());
			W.SawActive.Add(false);
		}
		W.SawActive.Last() |= Boss->GetAttacks()->GetSample().Phase == EAttackPhase::Active;
		W.bGlowDuring |= Boss->IsLastingEffectOn();
		if (Now - W.Forced > 8.0)
		{
			Test->AddError(FString::Printf(TEXT("version %d never ended"), W.Version));
			return true;
		}
		return false;
	}
	if (Now - W.Forced < 0.2)
	{
		return false;
	}
	const FString Got = FString::Join(W.Played, TEXT(", "));
	if (W.bGuardRun)
	{
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Q, IE_Released, 0.f));
		Test->TestTrue(TEXT("your guard broke"), W.bBroken);
		// Hit 2 starts as itself, then swaps when the guard breaks.
		Test->TestTrue(FString::Printf(TEXT("hit 2 swapped to its stop version (%s)"), *Got),
			W.Played.Num() == 3 && W.Played[1] == TEXT("DA_Harvest2") && W.Played[2] == TEXT("DA_Harvest2Stop"));
		Test->TestFalse(TEXT("hit 3 never came"), W.Played.Contains(TEXT("DA_Harvest3")));
		PlayerCombat->State.bImmune = true;
		return true;
	}
	const TArray<TObjectPtr<UAttackDefinition>>& Steps = Boss->Actions[Harvest].Variants[W.Version].Steps;
	TArray<FString> Want;
	for (const UAttackDefinition* A : Steps)
	{
		Want.Add(A ? A->GetName() : FString());
	}
	Test->TestEqual(FString::Printf(TEXT("version %d played its hits in order"), W.Version), Got, FString::Join(Want, TEXT(", ")));
	for (int32 i = 0; i < W.SawActive.Num(); ++i)
	{
		Test->TestTrue(FString::Printf(TEXT("version %d, %s reached its hit window"), W.Version, *W.Played[i]), W.SawActive[i]);
	}
	Test->TestTrue(FString::Printf(TEXT("version %d: his hammer was lit"), W.Version), W.bGlowDuring);
	Test->TestFalse(FString::Printf(TEXT("version %d: and isn't after"), W.Version), Boss->IsLastingEffectOn());
	W.bForced = false;
	W.Forced = Now;
	if (++W.Version >= Boss->Actions[Harvest].Variants.Num())
	{
		W.bGuardRun = true;
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Q, IE_Pressed, 1.f));
	}
	return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeHarvest, "BossTest.Smoke.Harvest", SmokeTestFlags)
bool FSmokeHarvest::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.f));
	ADD_LATENT_AUTOMATION_COMMAND(FHarvestRun(this, MakeShared<FHarvestWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

struct FSoulStepWatch
{
	double Start = 0.0;
	double Forced = 0.0;
	double StepEnd = 0.0;
	int32 Setup = 0;
	int32 Round = 0;               // 0 in the middle, 1 beside the wall
	bool bForced = false;
	bool bStepped = false;
	FVector From = FVector::ZeroVector;
	FVector RightAtStart = FVector::ZeroVector;
	FVector To = FVector::ZeroVector;
	int32 MostAfterimages = 0;
	FString FollowUp;
};

// Soul Step forced with you in front of him: he bursts about 2.5 m to the side in about 0.4 s, leaving afterimages, ends
// at least 1.5 m from you still facing you, and a combo's swing follows. Then beside the arena's wall, asked to step
// toward it, he steps the other way.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FSoulStepRun, FAutomationTestBase*, Test, TSharedRef<FSoulStepWatch>, Watch);
bool FSoulStepRun::Update()
{
	FSoulStepWatch& W = Watch.Get();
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
	if (Now - W.Start > 90.0)
	{
		Test->AddError(FString::Printf(TEXT("ran out of time in round %d"), W.Round));
		return true;
	}
	if (!W.bForced && !SmokePhaseTwoReady(Boss, W.Setup))
	{
		return false;
	}
	const int32 Step = Boss->Actions.IndexOfByPredicate([](const FBossAction& A) { return A.bIsStep; });
	if (Step == INDEX_NONE)
	{
		Test->AddError(TEXT("no Soul Step in phase two"));
		return true;
	}
	Player->FindComponentByClass<UCombatantComponent>()->State.bImmune = true;
	if (!W.bForced)
	{
		// Round 1: 11.5 m out along +Y, facing +X, so his right is toward the wall (the arena's AI edge is 13 m).
		CentreSmokeBoss(Boss, W.Round == 0 ? FVector::ZeroVector : FVector(0.f, Boss->ArenaRadius - 150.f, 0.f));
		PlaceSmokePlayer(Player, Boss, 200.f, 0.f);
		W.From = Boss->GetActorLocation();
		W.RightAtStart = Boss->GetActorRightVector();
		W.bStepped = false;
		W.MostAfterimages = 0;
		W.FollowUp.Reset();
		W.bForced = Boss->ForceAction(Step, W.Round == 0 ? -1 : static_cast<int32>(ESoulStepSide::Right));
		W.Forced = Now;
		if (!W.bForced)
		{
			Test->AddError(FString::Printf(TEXT("round %d: Soul Step didn't start"), W.Round));
			return true;
		}
		return false;
	}
	const UAttackDefinition* Current = Boss->GetStates().GetState() == EBossState::Attack ? Boss->GetAttacks()->GetCurrent() : nullptr;
	if (Current && Current->bAfterimages)
	{
		W.MostAfterimages = FMath::Max(W.MostAfterimages, Boss->GetVisibleAfterimages());
		return Now - W.Forced > 3.0 ? (Test->AddError(TEXT("the step never ended")), true) : false;
	}
	if (!W.bStepped)
	{
		W.bStepped = true;
		W.StepEnd = Now;
		W.To = Boss->GetActorLocation();
		W.FollowUp = Current ? Current->GetName() : FString(TEXT("nothing"));
		const float Moved = FVector::Dist2D(W.From, W.To);
		if (W.Round == 0)
		{
			Test->TestTrue(FString::Printf(TEXT("he stepped %.0f cm (about 250)"), Moved), Moved >= 200.f && Moved <= 300.f);
			Test->TestTrue(FString::Printf(TEXT("in %.2f s (0.48 planned, a little slack for frame times)"), W.StepEnd - W.Forced), W.StepEnd - W.Forced <= 0.75);
			Test->TestTrue(FString::Printf(TEXT("%d afterimages showed (at least 3)"), W.MostAfterimages), W.MostAfterimages >= 3);
			Test->TestTrue(FString::Printf(TEXT("he ends %.0f cm from you (at least about 1.5 m)"), SmokeEdge(Boss, Player)), SmokeEdge(Boss, Player) >= 130.f);
			const FVector Facing = Boss->GetActorForwardVector().GetSafeNormal2D();
			const FVector ToYou = (Player->GetActorLocation() - Boss->GetActorLocation()).GetSafeNormal2D();
			const float Off = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Facing, ToYou), -1.f, 1.f)));
			Test->TestTrue(FString::Printf(TEXT("still facing you (%.0f deg off, under 45)"), Off), Off < 45.f);
			Test->TestTrue(FString::Printf(TEXT("his string goes on into a swing or the Harvest (%s)"), *W.FollowUp), W.FollowUp.StartsWith(TEXT("DA_SoulCleave"))
				|| W.FollowUp.StartsWith(TEXT("DA_ReapingCross1")) || W.FollowUp == TEXT("DA_Harvest1"));
		}
		else
		{
			const float Sideways = FVector::DotProduct(W.To - W.From, W.RightAtStart);
			Test->TestTrue(FString::Printf(TEXT("beside the wall, asked to go right, he went left (%.0f cm to his right)"), Sideways), Sideways < -100.f);
			Test->TestTrue(TEXT("and stayed inside the arena"), FVector::Dist2D(W.To, Boss->GetArenaCentre()) <= Boss->ArenaRadius + 1.f);
		}
	}
	if (Boss->GetStates().GetState() == EBossState::Attack)
	{
		// The string after a step can be the whole Harvest, about 6 s.
		return Now - W.Forced > 10.0 ? (Test->AddError(TEXT("the string never ended")), true) : false;
	}
	W.bForced = false;
	return ++W.Round >= 2;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeSoulStep, "BossTest.Smoke.SoulStep", SmokeTestFlags)
bool FSmokeSoulStep::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.f));
	ADD_LATENT_AUTOMATION_COMMAND(FSoulStepRun(this, MakeShared<FSoulStepWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

// ---- Step 9d: a ruthless phase two ----

struct FPressureWatch
{
	bool bSameFight = false;
	double Start = 0.0;
	double FightStart = 0.0;
	double NextPlace = 0.0;
	int32 Setup = 0;
	bool bFighting = false;
	TArray<double> Starts;          // when each of his moves started
	int32 LongestString = 0;
	const UAttackDefinition* Last = nullptr;
	TSet<const UAttackDefinition*> Firsts;
	int32 Timeouts = 0;
};

// Phase two against you standing close in front of him (immune, re-placed every 3 s) for 40 s: he starts a move every
// 2.5 s or less (the median), strings three moves or more, and nothing times out.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FPressureRun, FAutomationTestBase*, Test, TSharedRef<FPressureWatch>, Watch);
bool FPressureRun::Update()
{
	FPressureWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	if (!PC || !Player || !Boss)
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
		W.Start = Now;
	}
	if (Now - W.Start > 120.0)
	{
		Test->AddError(TEXT("ran out of time"));
		return true;
	}
	Player->FindComponentByClass<UCombatantComponent>()->State.bImmune = true;
	if (!W.bFighting)
	{
		if (!SmokePhaseTwoReady(Boss, W.Setup))
		{
			return false;
		}
		Boss->ToggleAI(); // ready leaves his AI off; this fight is his own
		for (const FBossAction& A : Boss->Actions)
		{
			for (const FBossActionVariant& V : A.Variants)
			{
				if (V.Steps.Num() > 0)
				{
					W.Firsts.Add(V.Steps[0]);
				}
			}
		}
		W.bFighting = true;
		W.FightStart = W.NextPlace = Now;
		W.Timeouts = Boss->GetStates().GetTimeoutCount();
		return false;
	}
	if (Now >= W.NextPlace)
	{
		CentreSmokeBoss(Boss);
		PlaceSmokePlayer(Player, Boss, 200.f, 0.f);
		const FRotator ToHim = (Boss->GetActorLocation() - Player->GetActorLocation()).GetSafeNormal2D().Rotation();
		Player->SetActorRotation(ToHim);
		PC->SetControlRotation(ToHim);
		W.NextPlace = Now + 3.0;
	}
	const UAttackDefinition* Current = Boss->GetStates().GetState() == EBossState::Attack ? Boss->GetAttacks()->GetCurrent() : nullptr;
	if (Current && Current != W.Last && W.Firsts.Contains(Current))
	{
		W.Starts.Add(Now);
	}
	W.Last = Current;
	W.LongestString = FMath::Max(W.LongestString, Boss->GetStringLength());
	if (Now - W.FightStart < 40.0)
	{
		return false;
	}
	TArray<double> Gaps;
	for (int32 i = 1; i < W.Starts.Num(); ++i)
	{
		Gaps.Add(W.Starts[i] - W.Starts[i - 1]);
	}
	Gaps.Sort();
	const double Median = Gaps.Num() > 0 ? Gaps[Gaps.Num() / 2] : 100.0;
	UE_LOG(LogBossTest, Display, TEXT("BossTest pressure: %d moves in 40 s, median %.2f s between starts, longest string %d"), W.Starts.Num(), Median, W.LongestString);
	Test->TestTrue(FString::Printf(TEXT("he started %d moves in 40 s (10 or more)"), W.Starts.Num()), W.Starts.Num() >= 10);
	Test->TestTrue(FString::Printf(TEXT("a move every %.2f s, the median (2.5 or less)"), Median), Median <= 2.5);
	Test->TestTrue(FString::Printf(TEXT("his longest string: %d moves (3 or more)"), W.LongestString), W.LongestString >= 3);
	Test->TestEqual(TEXT("no state timed out"), Boss->GetStates().GetTimeoutCount(), W.Timeouts);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokePhaseTwoPressure, "BossTest.Smoke.PhaseTwoPressure", SmokeTestFlags)
bool FSmokePhaseTwoPressure::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.f));
	ADD_LATENT_AUTOMATION_COMMAND(FPressureRun(this, MakeShared<FPressureWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndFixedStep());
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

struct FSidestepWatch
{
	double Start = 0.0;
	double Pressed = -1.0;
	int32 Setup = 0;
	bool bFighting = false;
	int32 Presses = 0;
};

// The sidestep, made certain for the test (chance 1, no cooldown): you heavy-attack in front of him while he's between
// moves, and he Soul Steps aside within a moment of seeing it.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FSidestepRun, FAutomationTestBase*, Test, TSharedRef<FSidestepWatch>, Watch);
bool FSidestepRun::Update()
{
	FSidestepWatch& W = Watch.Get();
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
	if (Now - W.Start > 90.0)
	{
		Test->AddError(FString::Printf(TEXT("he never sidestepped (%d heavies)"), W.Presses));
		return true;
	}
	Player->FindComponentByClass<UCombatantComponent>()->State.bImmune = true;
	if (!W.bFighting)
	{
		if (!SmokePhaseTwoReady(Boss, W.Setup))
		{
			return false;
		}
		Boss->SidestepChance = 1.f;
		Boss->SidestepCooldown = 0.f;
		Boss->ToggleAI();
		W.bFighting = true;
		return false;
	}
	const UAttackDefinition* Current = Boss->GetStates().GetState() == EBossState::Attack ? Boss->GetAttacks()->GetCurrent() : nullptr;
	if (W.Pressed > 0.0)
	{
		if (Current && Current->bAfterimages)
		{
			Test->TestTrue(FString::Printf(TEXT("he sidestepped %.2f s after your heavy started (seen 0.25 s late)"), Now - W.Pressed), Now - W.Pressed <= 0.8);
			return true;
		}
		if (Now - W.Pressed > 1.5)
		{
			W.Pressed = -1.0; // he was busy when he saw it; try again
		}
		return false;
	}
	const EBossState S = Boss->GetStates().GetState();
	const bool bFree = S == EBossState::Neutral || S == EBossState::Circle || S == EBossState::Approach || S == EBossState::Evaluate;
	if (bFree && Player->GetActions().GetState() == EPlayerState::Free)
	{
		CentreSmokeBoss(Boss);
		PlaceSmokePlayer(Player, Boss, 180.f, 0.f);
		const FRotator ToHim = (Boss->GetActorLocation() - Player->GetActorLocation()).GetSafeNormal2D().Rotation();
		Player->SetActorRotation(ToHim);
		PC->SetControlRotation(ToHim);
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::F, IE_Pressed, 1.f));
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::F, IE_Released, 0.f));
		W.Pressed = Now;
		++W.Presses;
	}
	return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeSidestep, "BossTest.Smoke.Sidestep", SmokeTestFlags)
bool FSmokeSidestep::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.f));
	ADD_LATENT_AUTOMATION_COMMAND(FSidestepRun(this, MakeShared<FSidestepWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

struct FLeapWatch
{
	double Start = 0.0;
	int32 Setup = 0;
	bool bForced = false;
	double LastTick = 0.0;
	FVector Side = FVector::ZeroVector;
	float LandGap = -1.f;
};

// The leap follows you: forced with you 3 m in front, then you run sideways at 4.8 m/s from the moment he reaches the top
// of his rise. Where he lands, his burst (1.65 m from his body) still reaches you.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FLeapRun, FAutomationTestBase*, Test, TSharedRef<FLeapWatch>, Watch);
bool FLeapRun::Update()
{
	FLeapWatch& W = Watch.Get();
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
		Test->AddError(TEXT("ran out of time"));
		return true;
	}
	Player->FindComponentByClass<UCombatantComponent>()->State.bImmune = true;
	if (!W.bForced)
	{
		if (!SmokePhaseTwoReady(Boss, W.Setup))
		{
			return false;
		}
		const int32 Leap = Boss->Actions.IndexOfByPredicate([](const FBossAction& A) { return A.Name == FName(TEXT("AerialExecution")); });
		CentreSmokeBoss(Boss);
		PlaceSmokePlayer(Player, Boss, 300.f, 0.f);
		W.Side = Boss->GetActorRightVector().GetSafeNormal2D();
		W.bForced = Leap != INDEX_NONE && Boss->ForceAction(Leap);
		W.LastTick = Now;
		if (!W.bForced)
		{
			Test->AddError(TEXT("the leap didn't start"));
			return true;
		}
		return false;
	}
	const UAttackComponent* Attacks = Boss->GetAttacks();
	const UAttackDefinition* Current = Attacks->IsAttacking() ? Attacks->GetCurrent() : nullptr;
	const float Dt = static_cast<float>(Now - W.LastTick);
	W.LastTick = Now;
	if (Current && Current->GetName() == TEXT("DA_AerialExecution"))
	{
		if (Attacks->GetElapsed() >= Current->RiseUntil && Attacks->GetSample().Phase < EAttackPhase::Active)
		{
			Player->SetActorLocation(Player->GetActorLocation() + W.Side * 480.f * Dt, false, nullptr, ETeleportType::TeleportPhysics);
		}
		if (W.LandGap < 0.f && Attacks->GetSample().Phase == EAttackPhase::Active)
		{
			W.LandGap = SmokeEdge(Boss, Player);
		}
		return false;
	}
	Test->TestTrue(FString::Printf(TEXT("he landed %.0f cm from you, edge to edge (his burst reaches 165)"), W.LandGap), W.LandGap >= 0.f && W.LandGap <= 165.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeLeapFollows, "BossTest.Smoke.LeapFollows", SmokeTestFlags)
bool FSmokeLeapFollows::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.f));
	ADD_LATENT_AUTOMATION_COMMAND(FLeapRun(this, MakeShared<FLeapWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif
