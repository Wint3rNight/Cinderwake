// Smoke tests of Feng Mao's kit, played live in the arena (headless): the kit wired up, guard, perfect guard,
// death, the attack chain, the evade, strafing and the arena wall.

#include "Tests/SmokeHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

using namespace BossTestSmoke;

// The player kit is wired up: the right pawn, controller and HUD, the starting resources. Checked as soon as you stand
// on the floor (up to 6 s in), before the boss has had time to reach you.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FCheckPlayerKitInArena, FAutomationTestBase*, Test, double, StartTime);
bool FCheckPlayerKitInArena::Update()
{
	if (StartTime <= 0.0)
	{
		StartTime = FPlatformTime::Seconds();
	}
	const bool bWaited = FPlatformTime::Seconds() - StartTime >= 6.0;
	UWorld* World = PlayWorld();
	if (!World)
	{
		if (bWaited)
		{
			Test->AddError(TEXT("no play world"));
		}
		return bWaited; // play hasn't started yet: wait
	}
	APlayerController* PC = World->GetFirstPlayerController();
	const APlayerCharacter* Player = PC ? Cast<APlayerCharacter>(PC->GetPawn()) : nullptr;
	const bool bStanding = Player && Player->GetActions().GetState() == EPlayerState::Free && Player->GetCharacterMovement()->IsMovingOnGround();
	if (!bStanding && !bWaited)
	{
		return false; // not landed yet: wait
	}
	Test->TestNotNull(TEXT("the possessed pawn is an APlayerCharacter"), Player);
	Test->TestTrue(TEXT("the debug player controller"), PC && PC->IsA<ABossTestPlayerController>());
	Test->TestTrue(TEXT("the canvas HUD"), PC && PC->GetHUD() && PC->GetHUD()->IsA<ABossTestHUD>());
	if (Player)
	{
		const FPlayerActions& Actions = Player->GetActions();
		Test->TestEqual(TEXT("full stamina, from the rules on the Blueprint"), Actions.Stamina.Current, Actions.Tuning.StaminaMax);
		Test->TestEqual(TEXT("three heal charges"), Actions.GetHealCharges(), 3);
		Test->TestEqual(TEXT("full health"), Player->GetCombatant()->State.Health.Current, 300.f);
		Test->TestEqual(TEXT("four lights, so the costs match the combo"), Actions.Costs.Lights.Num(), 4);
		const UCharacterMovementComponent* Move = Player->GetCharacterMovement();
		const FVector At = Player->GetActorLocation();
		Test->TestTrue(FString::Printf(TEXT("free, standing on the floor (state %d, movement mode %d, at %.0f %.0f %.0f, velocity z %.0f)"),
			static_cast<int32>(Actions.GetState()), static_cast<int32>(Move->MovementMode.GetValue()), At.X, At.Y, At.Z, Move->Velocity.Z),
			Actions.GetState() == EPlayerState::Free && Move->IsMovingOnGround());
	}
	TActorIterator<ABossCharacter> Boss(World);
	Test->TestTrue(TEXT("the boss is an ABossCharacter in the arena"), static_cast<bool>(Boss));
	if (Boss)
	{
		Test->TestTrue(TEXT("with his moves set"), Boss->Actions.Num() > 0);
		Test->TestEqual(TEXT("and his stagger at 2.4 s (no Blueprint or level override left behind)"), Boss->GetCombatant()->StaggerDuration, 2.4f);
	}
	return true;
}

// Waits for the boss to land a hit on the standing player, which proves his attacks reach the player through the
// resolver and the hit reaction plays without trouble.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FWaitForBossHitOnPlayer, FAutomationTestBase*, Test, double, StartTime);
bool FWaitForBossHitOnPlayer::Update()
{
	if (StartTime <= 0.0)
	{
		StartTime = FPlatformTime::Seconds(); // timed from when this command starts, not when it was queued
	}
	UWorld* World = PlayWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	const APlayerCharacter* Player = PC ? Cast<APlayerCharacter>(PC->GetPawn()) : nullptr;
	if (!Player)
	{
		Test->AddError(TEXT("no player to watch"));
		return true;
	}
	if (Player->GetCombatant()->State.Health.Current < 300.f)
	{
		const EPlayerState State = Player->GetActions().GetState();
		Test->TestTrue(TEXT("the hit put him in a reaction, a knockdown, or killed him"),
			State == EPlayerState::HitReact || State == EPlayerState::Knockdown || State == EPlayerState::Dead);
		Test->TestTrue(TEXT("and the character reported it"), Player->LastEventText().StartsWith(TEXT("HIT")) || State == EPlayerState::Dead);
		return true;
	}
	if (FPlatformTime::Seconds() - StartTime > 40.0)
	{
		FString BossInfo = TEXT("no boss");
		if (TActorIterator<ABossCharacter> It(World); It)
		{
			const UCharacterMovementComponent* Move = It->GetCharacterMovement();
			BossInfo = FString::Printf(TEXT("boss at %s, mode %d, velocity %s, state %s, controller %s, AI system %s"), *It->GetActorLocation().ToString(),
				static_cast<int32>(Move->MovementMode.GetValue()), *Move->Velocity.ToString(), FBossStateMachine::StateName(It->GetStates().GetState()),
				It->GetController() ? *It->GetController()->GetName() : TEXT("none"), World->GetWorldSettings()->IsAISystemEnabled() ? TEXT("on") : TEXT("off"));
		}
		Test->AddError(FString::Printf(TEXT("the boss never hit the player in 40 s (player at %s; %s)"), *Player->GetActorLocation().ToString(), *BossInfo));
		return true;
	}
	return false;
}

// Forces a stagger on the boss, then checks it holds for its length and ends on its own.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FCheckForcedStagger, FAutomationTestBase*, Test, int32, Phase);
bool FCheckForcedStagger::Update()
{
	UWorld* World = PlayWorld();
	ABossCharacter* Boss = nullptr;
	if (World)
	{
		if (TActorIterator<ABossCharacter> It(World); It)
		{
			Boss = *It;
		}
	}
	if (!Boss)
	{
		Test->AddError(TEXT("no boss to stagger"));
		return true;
	}
	if (Phase == 0)
	{
		Boss->ForceStagger();
		Test->TestTrue(TEXT("a forced stagger is accepted"), Boss->GetStates().GetState() == EBossState::Stagger);
	}
	else if (Phase == 1)
	{
		Test->TestTrue(TEXT("still staggered 0.6 s in"), Boss->GetStates().GetState() == EBossState::Stagger);
	}
	else
	{
		Test->TestTrue(TEXT("over by 2.8 s (a 2.4 s stagger)"), Boss->GetStates().GetState() != EBossState::Stagger);
	}
	return true;
}

// Watches one of his swings live (up to 20 s): his combatant's armour in each phase, and that he closes in on you,
// by its lunge or by pressing in during the windup.
struct FSwingWatch
{
	double Start = 0.0;
	bool bSawWindup = false, bSawActive = false, bSawRecovery = false, bSawLunge = false;
	bool bWindupArmour = true, bActiveArmour = true, bRecoveryClear = true;
	FVector BossAtStart = FVector::ZeroVector;
	float Closed = 0.f;     // cm he moved during the swing's windup and active window
};

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FWatchBossSwing, FAutomationTestBase*, Test, TSharedRef<FSwingWatch>, Watch);
bool FWatchBossSwing::Update()
{
	FSwingWatch& W = Watch.Get();
	if (W.Start <= 0.0)
	{
		W.Start = FPlatformTime::Seconds();
	}
	UWorld* World = PlayWorld();
	ABossCharacter* Boss = nullptr;
	if (World)
	{
		if (TActorIterator<ABossCharacter> It(World); It)
		{
			Boss = *It;
		}
	}
	const UAttackComponent* Attacks = Boss ? Boss->FindComponentByClass<UAttackComponent>() : nullptr;
	if (!Attacks)
	{
		Test->AddError(TEXT("no boss attack component to watch"));
		return true;
	}
	const EArmor Armor = Boss->GetCombatant()->State.Armor;
	// Only a swing watched from its first moment counts, so the windup check can't pass by missing it.
	if (!W.bSawWindup && (!Attacks->IsAttacking() || Attacks->GetElapsed() > 0.1f))
	{
		if (FPlatformTime::Seconds() - W.Start > 20.0)
		{
			Test->AddError(TEXT("no swing seen from its start in 20 s"));
			return true;
		}
		// Until the watched swing starts, hold the player 3.5 m from him with room to spare, so he has ground to cover (a
		// lunge stops short of you, so from point blank there's nothing to close, by design). Toward the arena's middle, so
		// the player is never put beyond its wall.
		if (!Attacks->IsAttacking())
		{
			if (ACharacter* P = World->GetFirstPlayerController() ? Cast<ACharacter>(World->GetFirstPlayerController()->GetPawn()) : nullptr)
			{
				const float Radii = Boss->GetCapsuleComponent()->GetScaledCapsuleRadius() + P->GetCapsuleComponent()->GetScaledCapsuleRadius();
				const FVector ToMiddle = (Boss->GetArenaCentre() - Boss->GetActorLocation()).GetSafeNormal2D();
				const FVector Dir = FVector::Dist2D(Boss->GetArenaCentre(), Boss->GetActorLocation()) > 100.f ? ToMiddle : Boss->GetActorForwardVector().GetSafeNormal2D();
				FVector At = Boss->GetActorLocation() + Dir * (350.f + Radii);
				At.Z = P->GetActorLocation().Z;
				P->SetActorLocation(At, false, nullptr, ETeleportType::TeleportPhysics);
			}
		}
		return false;
	}
	if (Attacks->IsAttacking())
	{
		switch (Attacks->GetSample().Phase)
		{
		case EAttackPhase::Windup:
		case EAttackPhase::Hold:
			if (!W.bSawWindup)
			{
				W.BossAtStart = Boss->GetActorLocation();
			}
			W.bSawWindup = true;
			W.bWindupArmour &= Armor == EArmor::Windup;
			W.Closed = FVector::Dist2D(Boss->GetActorLocation(), W.BossAtStart);
			break;
		case EAttackPhase::Active:
			W.bSawActive = true;
			W.bActiveArmour &= Armor == EArmor::Full;
			W.Closed = FVector::Dist2D(Boss->GetActorLocation(), W.BossAtStart);
			break;
		default:
			W.bSawRecovery = true;
			W.bRecoveryClear &= Armor == EArmor::None;
			break;
		}
		W.bSawLunge |= Attacks->IsLunging();
	}
	else if (W.bSawRecovery)
	{
		Test->TestTrue(TEXT("windup armour throughout the windup, from its first frame"), W.bSawWindup && W.bWindupArmour);
		Test->TestTrue(TEXT("full armour throughout the active window"), W.bSawActive && W.bActiveArmour);
		Test->TestTrue(TEXT("no armour in recovery"), W.bRecoveryClear);
		Test->TestTrue(TEXT("and none once the swing is over"), Armor == EArmor::None);
		Test->TestTrue(FString::Printf(TEXT("he closed in from 3.5 m: %.1f m (the lunge ran: %s)"), W.Closed / 100.f, W.bSawLunge ? TEXT("yes") : TEXT("no, he pressed in")),
			W.Closed >= 150.f);
		return true;
	}
	if (FPlatformTime::Seconds() - W.Start > 20.0)
	{
		Test->AddError(TEXT("no complete swing to watch in 20 s"));
		return true;
	}
	return false;
}

// Through the boss himself: a light hit that breaks his poise during the windup defers the stagger
// (he keeps swinging), and the stagger starts when his recovery does.
struct FDeferredWatch
{
	double Start = 0.0;
	bool bHit = false;
	FHitRegistry Registry;
};

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FCheckDeferredStagger, FAutomationTestBase*, Test, TSharedRef<FDeferredWatch>, Watch);
bool FCheckDeferredStagger::Update()
{
	FDeferredWatch& W = Watch.Get();
	if (W.Start <= 0.0)
	{
		W.Start = FPlatformTime::Seconds();
	}
	if (FPlatformTime::Seconds() - W.Start > 25.0)
	{
		Test->AddError(W.bHit ? TEXT("the deferred stagger never started") : TEXT("no clean windup to hit in 25 s"));
		return true;
	}
	UWorld* World = PlayWorld();
	ABossCharacter* Boss = nullptr;
	if (World)
	{
		if (TActorIterator<ABossCharacter> It(World); It)
		{
			Boss = *It;
		}
	}
	UCombatantComponent* Combatant = Boss ? Boss->FindComponentByClass<UCombatantComponent>() : nullptr;
	const UAttackComponent* Attacks = Boss ? Boss->FindComponentByClass<UAttackComponent>() : nullptr;
	if (!Combatant || !Attacks)
	{
		Test->AddError(TEXT("no boss to hit"));
		return true;
	}
	if (!W.bHit)
	{
		const FPoiseModel& Poise = Combatant->State.Poise;
		// An armoured windup (Soul Mark's cast has none, so a light hit staggers it at once).
		const bool bCleanWindup = Attacks->IsAttacking() && Attacks->GetSample().Phase == EAttackPhase::Windup && !Poise.IsImmune() && !Poise.IsStaggered()
			&& Combatant->State.Armor == EArmor::Windup;
		if (!bCleanWindup)
		{
			return false;
		}
		FCombatHitContext Hit;
		Hit.AttackInstanceId = 999999;
		Hit.Damage = 1.f;
		Hit.PoiseDamage = Poise.Threshold; // a light hit that breaks the bar on its own
		Hit.Time = World->GetTimeSeconds();
		const FHitOutcome Outcome = Combatant->ReceiveHit(Hit, W.Registry, nullptr);
		Test->TestTrue(TEXT("a light hit under windup armour defers the stagger"), Outcome.Poise == EPoiseOutcome::DeferredStagger);
		Test->TestTrue(TEXT("he keeps swinging, with the stagger waiting for the safe point"),
			Boss->GetStates().GetState() == EBossState::Attack && Boss->GetStates().HasPendingSafePoint());
		W.bHit = true;
		return false;
	}
	if (Boss->GetStates().GetState() != EBossState::Stagger)
	{
		return false;
	}
	const TArray<FBossRequestRecord>& H = Boss->GetStates().GetHistory();
	// A safe point: his recovery, or the end of a sequence step with no recovery of its own (Double Execution's first
	// hit, the Advance's dash), so a stagger earned on hit one lands before hit two.
	const bool bSafePoint = H.Num() > 0 && H.Last().To == EBossState::Stagger
		&& (H.Last().Reason.Contains(TEXT("recovery")) || H.Last().Reason.Contains(TEXT("attack's end")) || H.Last().Reason.Contains(TEXT("between steps")));
	Test->TestTrue(FString::Printf(TEXT("the stagger started at a safe point (%s)"), H.Num() > 0 ? *H.Last().Reason : TEXT("-")), bSafePoint);
	return true;
}

// The guard tests time their press to Executioner's Swing, so they pin him to that one action and no combos from
// the moment play starts: his first pick comes as soon as his intro ends.
DEFINE_LATENT_AUTOMATION_COMMAND(FPinBossToSwing);
bool FPinBossToSwing::Update()
{
	UWorld* World = PlayWorld();
	if (World)
	{
		if (TActorIterator<ABossCharacter> It(World); It)
		{
			It->PinAction(0); // through the director: that action whenever it fits, never a combo
			return true;
		}
	}
	return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokePlayerKitInArena, "BossTest.Smoke.PlayerKitInArena", SmokeTestFlags)
bool FSmokePlayerKitInArena::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	// It watches his swing's armour and a deferred stagger, so it's pinned to Executioner's Swing (Soul Mark's windup
	// has no armour on purpose).
	ADD_LATENT_AUTOMATION_COMMAND(FPinBossToSwing());
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(4.f));
	ADD_LATENT_AUTOMATION_COMMAND(FCheckPlayerKitInArena(this, 0.0));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForBossHitOnPlayer(this, 0.0));
	ADD_LATENT_AUTOMATION_COMMAND(FWatchBossSwing(this, MakeShared<FSwingWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FCheckDeferredStagger(this, MakeShared<FDeferredWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(3.0f)); // the deferred stagger (2.4 s) is over
	ADD_LATENT_AUTOMATION_COMMAND(FCheckForcedStagger(this, 0));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.6f));
	ADD_LATENT_AUTOMATION_COMMAND(FCheckForcedStagger(this, 1));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.2f));
	ADD_LATENT_AUTOMATION_COMMAND(FCheckForcedStagger(this, 2));
	ADD_LATENT_AUTOMATION_COMMAND(FCheckNoTimeouts(this));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

// The same fight in the arena test level (Content/Developers/ArenaTest, made by Docs/tools/setup_arena_test.py,
// git-ignored): the characters, the ground and the boss must behave in real scenery too. Skipped with a warning
// where the level doesn't exist (a fresh clone).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeArenaTest, "BossTest.Smoke.ArenaTestLevel", SmokeTestFlags)
bool FSmokeArenaTest::RunTest(const FString& Parameters)
{
	const FString Arena = TEXT("/Game/Developers/ArenaTest/Arena_ParagonSample");
	if (!FPackageName::DoesPackageExist(Arena))
	{
		AddWarning(TEXT("no arena test level; run Docs/tools/setup_arena_test.py"));
		return true;
	}
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(Arena));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FCheckPlayerKitInArena(this, 0.0));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForBossHitOnPlayer(this, 0.0));
	ADD_LATENT_AUTOMATION_COMMAND(FCheckNoTimeouts(this));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

// ---- Played live: simulated key presses through the player controller ----

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FSimulateKey, FKey, Key, bool, bPress);
bool FSimulateKey::Update()
{
	UWorld* World = PlayWorld();
	if (APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr)
	{
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key, bPress ? IE_Pressed : IE_Released, bPress ? 1.f : 0.f));
	}
	return true;
}

// Raises the guard once his swing starts (so the hold's drain can't empty the bar first), then checks the swing is
// blocked: chip damage only, and the block itself costing stamina on that frame.
struct FBlockWatch
{
	double Start = 0.0;
	bool bRaised = false;
	float LastStamina = -1.f;
};

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FGuardNextSwing, FAutomationTestBase*, Test, TSharedRef<FBlockWatch>, Watch);
bool FGuardNextSwing::Update()
{
	FBlockWatch& W = Watch.Get();
	if (W.Start <= 0.0)
	{
		W.Start = FPlatformTime::Seconds();
	}
	UWorld* World = PlayWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	const APlayerCharacter* Player = PC ? Cast<APlayerCharacter>(PC->GetPawn()) : nullptr;
	ABossCharacter* Boss = nullptr;
	if (World)
	{
		if (TActorIterator<ABossCharacter> It(World); It)
		{
			Boss = *It;
		}
	}
	if (!Player || !Boss)
	{
		Test->AddError(TEXT("no player or boss"));
		return true;
	}
	// These guard tests time the press to Executioner's Swing: keep him to that one action.
	Boss->PinAction(0);
	if (FPlatformTime::Seconds() - W.Start > 40.0)
	{
		Test->AddError(FString::Printf(TEXT("no blocked swing in 40 s (raised %s, player state %d)"), W.bRaised ? TEXT("yes") : TEXT("no"), static_cast<int32>(Player->GetActions().GetState())));
		return true;
	}
	if (!W.bRaised)
	{
		if (Boss->GetStates().GetState() == EBossState::Attack)
		{
			PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Q, IE_Pressed, 1.f)); // the guard is up well before his swing lands
			W.bRaised = true;
		}
		return false;
	}
	const float Stamina = Player->GetActions().Stamina.Current;
	const float Health = Player->GetCombatant()->State.Health.Current;
	if (Health < 300.f)
	{
		Test->TestEqual(TEXT("the guard took his swing: only the 30% chip got through"), Health, 300.f - 35.f * 0.3f, 0.01f);
		Test->TestTrue(TEXT("and it was reported as a block"), Player->LastEventText().StartsWith(TEXT("BLOCKED")));
		Test->TestEqual(TEXT("and the block itself cost 1.5 x 35 stamina, on that frame"), W.LastStamina - Stamina, 52.5f, 3.f);
		return true;
	}
	W.LastStamina = Stamina;
	return false;
}

// Holding RMB through the heavy's windup turns it into the charged heavy at the branch point.
DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FCheckCharged, FAutomationTestBase*, Test);
bool FCheckCharged::Update()
{
	UWorld* World = PlayWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	const APlayerCharacter* Player = PC ? Cast<APlayerCharacter>(PC->GetPawn()) : nullptr;
	const UAttackDefinition* Current = Player && Player->GetAttacks() ? Player->GetAttacks()->GetCurrent() : nullptr;
	Test->TestTrue(FString::Printf(TEXT("holding RMB charged the heavy (current attack: %s)"), Current ? *Current->GetName() : TEXT("none")),
		Current && Current->GetName() == TEXT("DA_ChargedHeavy"));
	// The charge crossfades to its own clip and restarts its timeline at the branch.
	if (Current && Player->GetAttacks())
	{
		Test->TestTrue(FString::Printf(TEXT("its timeline restarted at the 0.15 s switch (%.2f s in, 0.7 s after the press)"), Player->GetAttacks()->GetElapsed()), Player->GetAttacks()->GetElapsed() < 0.65f);
		const UAnimInstance* Anim = Player->GetMesh()->GetAnimInstance();
		const UAnimMontage* Playing = Anim ? Anim->GetCurrentActiveMontage() : nullptr;
		const UAnimSequenceBase* Clip = Playing && Playing->SlotAnimTracks.Num() > 0 && Playing->SlotAnimTracks[0].AnimTrack.AnimSegments.Num() > 0
			? Playing->SlotAnimTracks[0].AnimTrack.AnimSegments[0].GetAnimReference() : nullptr;
		Test->TestTrue(FString::Printf(TEXT("and Aurora's slice is what's playing (%s)"), Clip ? *Clip->GetName() : TEXT("none")), Clip && Clip->GetName() == TEXT("Aurora_Emote_Slice_Mirrored"));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeGuardAndCharge, "BossTest.Smoke.GuardAndCharge", SmokeTestFlags)
bool FSmokeGuardAndCharge::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FPinBossToSwing());
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(6.f));
	ADD_LATENT_AUTOMATION_COMMAND(FGuardNextSwing(this, MakeShared<FBlockWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FSimulateKey(EKeys::Q, false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.1f));
	// The charged heavy: both buttons together, let go at once (holding no longer matters).
	ADD_LATENT_AUTOMATION_COMMAND(FSimulateKey(EKeys::RightMouseButton, true));
	ADD_LATENT_AUTOMATION_COMMAND(FSimulateKey(EKeys::LeftMouseButton, true));
	ADD_LATENT_AUTOMATION_COMMAND(FSimulateKey(EKeys::RightMouseButton, false));
	ADD_LATENT_AUTOMATION_COMMAND(FSimulateKey(EKeys::LeftMouseButton, false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.7f));
	ADD_LATENT_AUTOMATION_COMMAND(FCheckCharged(this));
	ADD_LATENT_AUTOMATION_COMMAND(FCheckNoTimeouts(this));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

// ---- Played live: a perfect guard ----

// Presses guard just before his swing's hit window opens (inside the perfect window even a frame or two late), then
// checks the result: a perfect guard, no health lost, and the swing's damage on his poise bar.
struct FPerfectWatch
{
	double Start = 0.0;
	bool bPressed = false;
};

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FPerfectGuardNextSwing, FAutomationTestBase*, Test, TSharedRef<FPerfectWatch>, Watch);
bool FPerfectGuardNextSwing::Update()
{
	FPerfectWatch& W = Watch.Get();
	if (W.Start <= 0.0)
	{
		W.Start = FPlatformTime::Seconds();
	}
	UWorld* World = PlayWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	const APlayerCharacter* Player = PC ? Cast<APlayerCharacter>(PC->GetPawn()) : nullptr;
	ABossCharacter* Boss = nullptr;
	if (World)
	{
		if (TActorIterator<ABossCharacter> It(World); It)
		{
			Boss = *It;
		}
	}
	if (!Player || !Boss)
	{
		Test->AddError(TEXT("no player or boss"));
		return true;
	}
	// These guard tests time the press to Executioner's Swing: keep him to that one action.
	Boss->PinAction(0);
	if (FPlatformTime::Seconds() - W.Start > 40.0)
	{
		Test->AddError(FString::Printf(TEXT("no guarded swing in 40 s (pressed %s, last event \"%s\")"), W.bPressed ? TEXT("yes") : TEXT("no"), *Player->LastEventText()));
		return true;
	}
	if (!W.bPressed)
	{
		const UAttackComponent* Attacks = Boss->GetAttacks();
		const UAttackDefinition* Swing = Attacks ? Attacks->GetCurrent() : nullptr;
		if (Swing && Attacks->GetElapsed() >= Swing->Windup - 0.10f)
		{
			PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Q, IE_Pressed, 1.f));
			W.bPressed = true;
		}
		return false;
	}
	const FString Event = Player->LastEventText();
	if (Event.StartsWith(TEXT("PERFECT")) || Event.StartsWith(TEXT("BLOCKED")) || Event.StartsWith(TEXT("HIT")))
	{
		Test->TestTrue(FString::Printf(TEXT("pressed 0.10 s before his swing landed: a perfect guard (event \"%s\")"), *Event), Event.StartsWith(TEXT("PERFECT")));
		Test->TestEqual(TEXT("no health lost"), Player->GetCombatant()->State.Health.Current, 300.f, 0.01f);
		Test->TestEqual(TEXT("his poise took the swing's 35"), Boss->GetCombatant()->State.Poise.Current(), 35.f, 0.5f);
		return true;
	}
	return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokePerfectGuard, "BossTest.Smoke.PerfectGuard", SmokeTestFlags)
bool FSmokePerfectGuard::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FPinBossToSwing());
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(6.f));
	ADD_LATENT_AUTOMATION_COMMAND(FPerfectGuardNextSwing(this, MakeShared<FPerfectWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.3f));
	ADD_LATENT_AUTOMATION_COMMAND(FSimulateKey(EKeys::Q, false));
	ADD_LATENT_AUTOMATION_COMMAND(FCheckNoTimeouts(this));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

// ---- Death: the clips end mid-fall, so a ragdoll finishes it; R puts both fighters back ----

struct FDeathWatch
{
	double Start = 0.0;
	bool bPlayerDead = false;
	bool bBossDead = false;
	float FloorZ = 0.f;
	FVector PlayerMeshRelative = FVector::ZeroVector;
	FVector BossMeshRelative = FVector::ZeroVector;
	FName PlayerProfile;
	FName BossProfile;
	ECollisionResponse BossCamera = ECR_Block;
};

// Kills both fighters with one lethal hit each (retrying while the boss's intro keeps him immune).
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FKillBoth, FAutomationTestBase*, Test, TSharedRef<FDeathWatch>, Watch);
bool FKillBoth::Update()
{
	FDeathWatch& W = Watch.Get();
	if (W.Start <= 0.0)
	{
		W.Start = FPlatformTime::Seconds();
	}
	UWorld* World = PlayWorld();
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	if (!Player || !Boss)
	{
		Test->AddError(TEXT("no player or boss"));
		return true;
	}
	if (FPlatformTime::Seconds() - W.Start > 20.0)
	{
		Test->AddError(TEXT("couldn't kill both fighters in 20 s"));
		return true;
	}
	if (W.FloorZ == 0.f)
	{
		SmokeBossStandsStill(World); // both die where they stand, apart, so neither body lands on the other
		W.FloorZ = Player->GetActorLocation().Z - Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		W.PlayerMeshRelative = Player->GetMesh()->GetRelativeLocation();
		W.BossMeshRelative = Boss->GetMesh()->GetRelativeLocation();
		W.PlayerProfile = Player->GetMesh()->GetCollisionProfileName();
		W.BossProfile = Boss->GetMesh()->GetCollisionProfileName();
		W.BossCamera = Boss->GetMesh()->GetCollisionResponseToChannel(ECC_Camera);
	}
	// Him first (without his 60% floor, so one hit kills), then the player: the encounter calls that a victory, so it
	// doesn't reset on its own.
	FCombatHitContext Lethal;
	Lethal.Damage = 100000.f;
	FHitRegistry Registry;
	if (!W.bBossDead)
	{
		Boss->RemoveHealthFloorForTesting();
		Lethal.AttackInstanceId = 900002;
		W.bBossDead = Boss->FindComponentByClass<UCombatantComponent>()->ReceiveHit(Lethal, Registry, Player).bKilled;
	}
	if (W.bBossDead && !W.bPlayerDead)
	{
		Lethal.AttackInstanceId = 900001;
		W.bPlayerDead = Player->FindComponentByClass<UCombatantComponent>()->ReceiveHit(Lethal, Registry, Boss).bKilled;
	}
	return W.bPlayerDead && W.bBossDead;
}

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FCheckBodiesOnFloor, FAutomationTestBase*, Test, TSharedRef<FDeathWatch>, Watch);
bool FCheckBodiesOnFloor::Update()
{
	const FDeathWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	const APlayerCharacter* Player = SmokePlayer(World);
	const ABossCharacter* Boss = SmokeBoss(World);
	if (!Player || !Boss)
	{
		Test->AddError(TEXT("no player or boss"));
		return true;
	}
	Test->TestTrue(TEXT("Feng Mao's body is a ragdoll after his death clip"), Player->GetMesh()->IsSimulatingPhysics());
	Test->TestTrue(FString::Printf(TEXT("and his head lies near the floor (%.0f cm up)"), HeadAboveFloor(Player, W.FloorZ)), HeadAboveFloor(Player, W.FloorZ) < 45.f);
	Test->TestTrue(TEXT("Sevarog's body is a ragdoll after his"), Boss->GetMesh()->IsSimulatingPhysics());
	Test->TestTrue(FString::Printf(TEXT("and his head lies near the floor (%.0f cm up)"), HeadAboveFloor(Boss, W.FloorZ)), HeadAboveFloor(Boss, W.FloorZ) < 80.f);
	// In one piece: a ragdoll with missing joints scatters its limbs.
	for (const ACharacter* C : { static_cast<const ACharacter*>(Player), static_cast<const ACharacter*>(Boss) })
	{
		const USkeletalMeshComponent* Mesh = C->GetMesh();
		const float HeadToPelvis = FVector::Dist(Mesh->GetSocketLocation(TEXT("head")), Mesh->GetSocketLocation(TEXT("pelvis")));
		const float Limit = C == Player ? 120.f : 200.f;
		Test->TestTrue(FString::Printf(TEXT("%s: the body stays in one piece (head %.0f cm from the pelvis)"), *C->GetName(), HeadToPelvis), HeadToPelvis < Limit);
		const UPhysicsAsset* Asset = Mesh->GetPhysicsAsset();
		const FString Want = C == Player ? TEXT("PA_FengMaoRagdoll") : TEXT("PA_SevarogRagdoll");
		Test->TestTrue(FString::Printf(TEXT("%s: on the generated ragdoll asset (%s)"), *C->GetName(), Asset ? *Asset->GetName() : TEXT("none")), Asset && Asset->GetName() == Want);
	}
	return true;
}

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FCheckBodiesRestored, FAutomationTestBase*, Test, TSharedRef<FDeathWatch>, Watch);
bool FCheckBodiesRestored::Update()
{
	const FDeathWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	const APlayerCharacter* Player = SmokePlayer(World);
	const ABossCharacter* Boss = SmokeBoss(World);
	if (!Player || !Boss)
	{
		Test->AddError(TEXT("no player or boss"));
		return true;
	}
	for (const ACharacter* C : { static_cast<const ACharacter*>(Player), static_cast<const ACharacter*>(Boss) })
	{
		const USkeletalMeshComponent* Mesh = C->GetMesh();
		Test->TestFalse(FString::Printf(TEXT("%s: R ends the ragdoll"), *C->GetName()), Mesh->IsSimulatingPhysics());
		Test->TestTrue(FString::Printf(TEXT("%s: the mesh is back on the capsule"), *C->GetName()), Mesh->GetAttachParent() == C->GetCapsuleComponent());
		const FVector Want = C == Player ? W.PlayerMeshRelative : W.BossMeshRelative;
		Test->TestTrue(FString::Printf(TEXT("%s: in its old place"), *C->GetName()), Mesh->GetRelativeLocation().Equals(Want, 1.f));
		// Whatever it had before death (his is Custom: CharacterMesh with the camera ignored).
		Test->TestEqual(FString::Printf(TEXT("%s: its collision profile is back"), *C->GetName()), Mesh->GetCollisionProfileName(), C == Player ? W.PlayerProfile : W.BossProfile);
		if (C != Player)
		{
			Test->TestEqual(TEXT("his mesh still lets the camera through"), static_cast<int32>(Mesh->GetCollisionResponseToChannel(ECC_Camera)), static_cast<int32>(W.BossCamera));
		}
	}
	const UPhysicsAsset* BossPhysics = Boss->GetMesh()->GetPhysicsAsset();
	Test->TestTrue(FString::Printf(TEXT("Sevarog is back on the Paragon physics asset (%s)"), BossPhysics ? *BossPhysics->GetName() : TEXT("none")),
		BossPhysics && BossPhysics->GetName() == TEXT("Sevarog_Extents"));
	const UPhysicsAsset* PlayerPhysics = Player->GetMesh()->GetPhysicsAsset();
	Test->TestTrue(FString::Printf(TEXT("Feng Mao is back on his Paragon physics asset (%s)"), PlayerPhysics ? *PlayerPhysics->GetName() : TEXT("none")),
		PlayerPhysics && PlayerPhysics->GetName() == TEXT("FengMao_Extents"));
	Test->TestTrue(FString::Printf(TEXT("Feng Mao stands again (head %.0f cm up)"), HeadAboveFloor(Player, W.FloorZ)), HeadAboveFloor(Player, W.FloorZ) > 140.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeDeathRagdoll, "BossTest.Smoke.DeathRagdollAndReset", SmokeTestFlags)
bool FSmokeDeathRagdoll::RunTest(const FString& Parameters)
{
	const TSharedRef<FDeathWatch> Watch = MakeShared<FDeathWatch>();
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FSmokeBossStillFromStart(0.0)); // or he walks over and they die on top of each other
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(3.f));
	ADD_LATENT_AUTOMATION_COMMAND(FKillBoth(this, Watch));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(3.f));
	ADD_LATENT_AUTOMATION_COMMAND(FCheckBodiesOnFloor(this, Watch));
	ADD_LATENT_AUTOMATION_COMMAND(FSimulateKey(EKeys::R, true));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.5f));
	ADD_LATENT_AUTOMATION_COMMAND(FSimulateKey(EKeys::R, false));
	ADD_LATENT_AUTOMATION_COMMAND(FCheckBodiesRestored(this, Watch));
	// A second death after the reset ragdolls just the same.
	const TSharedRef<FDeathWatch> Again = MakeShared<FDeathWatch>();
	ADD_LATENT_AUTOMATION_COMMAND(FKillBoth(this, Again));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(3.f));
	ADD_LATENT_AUTOMATION_COMMAND(FCheckBodiesOnFloor(this, Again));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

// ---- Played live: light, light, heavy from early presses ----

// Presses LMB, LMB again once Light 1 is running, then RMB once Light 2 is (released at once, so no charge),
// and checks the heavy comes out of Light 2's chain point.
struct FChainWatch
{
	double Start = 0.0;
	int32 Step = 0;
	FString Seen;
};

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FPlayLightLightHeavy, FAutomationTestBase*, Test, TSharedRef<FChainWatch>, Watch);
bool FPlayLightLightHeavy::Update()
{
	FChainWatch& W = Watch.Get();
	if (W.Start <= 0.0)
	{
		W.Start = FPlatformTime::Seconds();
	}
	UWorld* World = PlayWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	const APlayerCharacter* Player = SmokePlayer(World);
	if (!PC || !Player)
	{
		Test->AddError(TEXT("no player"));
		return true;
	}
	if (FPlatformTime::Seconds() - W.Start > 6.0)
	{
		Test->AddError(FString::Printf(TEXT("light, light, heavy never got to the heavy (attacks seen: %s)"), *W.Seen));
		return true;
	}
	const UAttackDefinition* Current = Player->GetAttacks() ? Player->GetAttacks()->GetCurrent() : nullptr;
	const FString Name = Current ? Current->GetName() : FString();
	if (!Name.IsEmpty() && !W.Seen.EndsWith(Name))
	{
		W.Seen += W.Seen.IsEmpty() ? Name : TEXT(" > ") + Name;
	}
	auto Tap = [PC](const FKey& Key)
	{
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Pressed, 1.f));
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Released, 0.f));
	};
	switch (W.Step)
	{
	case 0:
		SmokeBossStandsStill(World);
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftMouseButton, IE_Pressed, 1.f));
		W.Step = 1;
		return false;
	case 1:
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftMouseButton, IE_Released, 0.f));
		if (Name == TEXT("DA_Light1"))
		{
			Tap(EKeys::LeftMouseButton); // early: held until Light 1's chain point
			W.Step = 2;
		}
		return false;
	case 2:
		if (Name == TEXT("DA_Light2"))
		{
			Tap(EKeys::RightMouseButton); // early: held until Light 2's chain point
			W.Step = 3;
		}
		return false;
	default:
		if (Name == TEXT("DA_Heavy"))
		{
			Test->TestTrue(FString::Printf(TEXT("light, light, heavy came out in order (%s)"), *W.Seen), W.Seen == TEXT("DA_Light1 > DA_Light2 > DA_Heavy"));
			return true;
		}
		return false;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeLightLightHeavy, "BossTest.Smoke.LightLightHeavy", SmokeTestFlags)
bool FSmokeLightLightHeavy::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FPlayLightLightHeavy(this, MakeShared<FChainWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

// ---- Played live: the borrowed moves play their borrowed clips ----

// Light, light, light gives Light 3 on Aurora's clip; once free, heavy, heavy gives heavy 2 on Kwang's.
struct FBorrowWatch
{
	double Start = 0.0;
	int32 Step = 0;
	bool bLight3 = false;
};

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FPlayBorrowedMoves, FAutomationTestBase*, Test, TSharedRef<FBorrowWatch>, Watch);
bool FPlayBorrowedMoves::Update()
{
	FBorrowWatch& W = Watch.Get();
	if (W.Start <= 0.0)
	{
		W.Start = FPlatformTime::Seconds();
	}
	UWorld* World = PlayWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	const APlayerCharacter* Player = SmokePlayer(World);
	if (!PC || !Player)
	{
		Test->AddError(TEXT("no player"));
		return true;
	}
	if (FPlatformTime::Seconds() - W.Start > 10.0)
	{
		Test->AddError(FString::Printf(TEXT("the borrowed moves didn't all come out (step %d)"), W.Step));
		return true;
	}
	const UAttackDefinition* Current = Player->GetAttacks() ? Player->GetAttacks()->GetCurrent() : nullptr;
	const FString Name = Current ? Current->GetName() : FString();
	const FString Clip = Current && Current->Clip ? Current->Clip->GetName() : FString();
	auto Tap = [PC](const FKey& Key)
	{
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Pressed, 1.f));
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Released, 0.f));
	};
	switch (W.Step)
	{
	case 0:
		// Off, and done with anything he'd already started: a lunge from before would interrupt yours.
		SmokeBossStandsStill(World);
		if (const ABossCharacter* Boss = SmokeBoss(World); Boss && Boss->GetAttacks()->IsAttacking())
		{
			W.Start = FPlatformTime::Seconds();
			return false;
		}
		Tap(EKeys::LeftMouseButton);
		W.Step = 1;
		return false;
	case 1: if (Name == TEXT("DA_Light1")) { Tap(EKeys::LeftMouseButton); W.Step = 2; } return false;
	case 2: if (Name == TEXT("DA_Light2")) { Tap(EKeys::LeftMouseButton); W.Step = 3; } return false;
	case 3:
		if (Name == TEXT("DA_Light3"))
		{
			Test->TestEqual(TEXT("Light 3 plays Aurora's rising backhand"), Clip, FString(TEXT("Aurora_Primary_Attack_Slow_C_Mirrored")));
			W.Step = 4;
		}
		return false;
	case 4: if (Name.IsEmpty()) { Tap(EKeys::RightMouseButton); W.Step = 5; } return false; // free again
	case 5: if (Name == TEXT("DA_Heavy")) { Tap(EKeys::RightMouseButton); W.Step = 6; } return false;
	default:
		if (Name == TEXT("DA_Heavy2"))
		{
			Test->TestEqual(TEXT("heavy 2 plays Kwang's uppercut"), Clip, FString(TEXT("Kwang_PrimaryAttack_A_Slow_Mirrored")));
			return true;
		}
		return false;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeBorrowedMoves, "BossTest.Smoke.BorrowedMovesPlay", SmokeTestFlags)
bool FSmokeBorrowedMoves::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FPlayBorrowedMoves(this, MakeShared<FBorrowWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

struct FAfterimageWatch
{
	double Start = 0.0;
	double Pressed = 0.0;
	int32 Most = 0;
	bool bDodged = false;
};

// The evade's afterimages: a dodge leaves its fading copies of his pose, all of them at once at their peak, and none
// are left by the time the evade has ended.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FAfterimageRun, FAutomationTestBase*, Test, TSharedRef<FAfterimageWatch>, Watch);
bool FAfterimageRun::Update()
{
	FAfterimageWatch& W = Watch.Get();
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
	if (Now - W.Start > 20.0)
	{
		Test->AddError(TEXT("ran out of time"));
		return true;
	}
	if (W.Pressed <= 0.0)
	{
		if (!SmokeBossReady(Boss))
		{
			return false;
		}
		PlaceSmokePlayer(Player, Boss, 800.f, 0.f);
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::SpaceBar, IE_Pressed, 1.f));
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::SpaceBar, IE_Released, 0.f));
		W.Pressed = Now;
		return false;
	}
	W.bDodged |= Player->GetActions().GetState() == EPlayerState::Dodging;
	W.Most = FMath::Max(W.Most, Player->GetVisibleAfterimages());
	if (Now - W.Pressed < 1.2)
	{
		return false;
	}
	Test->TestTrue(TEXT("the press was an evade"), W.bDodged);
	Test->TestEqual(TEXT("all five copies showed together at the peak"), W.Most, 5);
	Test->TestEqual(TEXT("and none are left after it"), Player->GetVisibleAfterimages(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeAfterimages, "BossTest.Smoke.Afterimages", SmokeTestFlags)
bool FSmokeAfterimages::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FAfterimageRun(this, MakeShared<FAfterimageWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

struct FEvadeWatch
{
	float Dt = 1.f / 60.f;
	double Start = 0.0;
	int32 Phase = 0;
	float DodgeClock = 0.f;      // seconds since the first press, on the fixed step
	float LastStateTime = -1.f;
	float SecondAt = -1.f;       // the first dodge's clock when the second began
	int32 CopiesBy022 = -1;
	float MinSpeed = 1e9f;
	bool bLeadWhileDodging = false;
	bool bSecondPressed = false;
};

// The evade at a fixed frame rate: hold W, dodge, press dodge again early. The second burst starts at the re-dodge
// point, every afterimage appears inside the invulnerable window, his speed never drops to a dead stop, and nothing
// leads him while he dodges.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FEvadeChain, FAutomationTestBase*, Test, TSharedRef<FEvadeWatch>, Watch);
bool FEvadeChain::Update()
{
	FEvadeWatch& W = Watch.Get();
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
	auto Finish = [&W, PC]()
	{
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::W, IE_Released, 0.f));
		FApp::SetUseFixedTimeStep(false);
	};
	if (Now - W.Start > 30.0)
	{
		Finish();
		Test->AddError(FString::Printf(TEXT("ran out of time in phase %d"), W.Phase));
		return true;
	}
	const FPlayerActions& A = Player->GetActions();
	if (W.Phase == 0)
	{
		if (!SmokeBossReady(Boss))
		{
			return false;
		}
		PlaceSmokePlayer(Player, Boss, 900.f, 90.f); // well away from him, side on
		FApp::SetUseFixedTimeStep(true);
		FApp::SetFixedDeltaTime(W.Dt);
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::W, IE_Pressed, 1.f));
		W.Phase = 1;
		return false;
	}
	if (W.Phase == 1)
	{
		if (Player->GetVelocity().Size2D() < 300.f)
		{
			return false; // running first
		}
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::SpaceBar, IE_Pressed, 1.f));
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::SpaceBar, IE_Released, 0.f));
		W.Phase = 2;
		return false;
	}
	if (A.GetState() == EPlayerState::Dodging || W.DodgeClock > 0.f)
	{
		W.DodgeClock += W.Dt;
	}
	if (W.DodgeClock <= 0.f)
	{
		return false;
	}
	const float T = A.GetStateTime();
	if (A.GetState() == EPlayerState::Dodging)
	{
		if (W.SecondAt < 0.f && W.LastStateTime >= 0.f && T + 0.001f < W.LastStateTime)
		{
			W.SecondAt = W.LastStateTime + W.Dt; // the state restarted: the second dodge began this frame
		}
		W.LastStateTime = T;
		W.bLeadWhileDodging |= !Player->GetCombatant()->LeadVelocity.IsNearlyZero();
	}
	if (!W.bSecondPressed && W.DodgeClock >= 0.25f)
	{
		W.bSecondPressed = true;
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::SpaceBar, IE_Pressed, 1.f));
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::SpaceBar, IE_Released, 0.f));
	}
	if (W.CopiesBy022 < 0 && W.DodgeClock >= 0.22f)
	{
		W.CopiesBy022 = Player->GetVisibleAfterimages();
	}
	if (W.DodgeClock > 0.05f)
	{
		W.MinSpeed = FMath::Min(W.MinSpeed, static_cast<float>(Player->GetVelocity().Size2D()));
	}
	if (W.DodgeClock < 1.2f)
	{
		return false;
	}
	Finish();
	const FString Rate = FString::Printf(TEXT("%.0f fps"), 1.f / W.Dt);
	Test->TestTrue(FString::Printf(TEXT("%s: the second dodge began at %.3f s (0.50 plus or minus a frame)"), *Rate, W.SecondAt), FMath::Abs(W.SecondAt - 0.50f) <= W.Dt + 0.002f);
	Test->TestTrue(FString::Printf(TEXT("%s: all five copies by 0.22 s (%d)"), *Rate, W.CopiesBy022), W.CopiesBy022 >= 5);
	Test->TestTrue(FString::Printf(TEXT("%s: never under 2 m/s (%.0f cm/s)"), *Rate, W.MinSpeed), W.MinSpeed >= 200.f);
	Test->TestFalse(FString::Printf(TEXT("%s: never led while dodging"), *Rate), W.bLeadWhileDodging);
	return true;
}

static void AddEvadeChain(FAutomationTestBase* Test, float Dt)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	TSharedRef<FEvadeWatch> Watch = MakeShared<FEvadeWatch>();
	Watch->Dt = Dt;
	ADD_LATENT_AUTOMATION_COMMAND(FEvadeChain(Test, Watch));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeEvadeChain30, "BossTest.Smoke.EvadeChain30", SmokeTestFlags)
bool FSmokeEvadeChain30::RunTest(const FString& Parameters)
{
	AddEvadeChain(this, 1.f / 30.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeEvadeChain60, "BossTest.Smoke.EvadeChain60", SmokeTestFlags)
bool FSmokeEvadeChain60::RunTest(const FString& Parameters)
{
	AddEvadeChain(this, 1.f / 60.f);
	return true;
}

struct FStrafeWatch
{
	double Start = 0.0;
	double Held = 0.0;
	int32 Phase = 0;
	float WorstFacing = 0.f;
	float WorstSideways = 1.f;
	bool bRightClip = false;
};

// Strafing: locked on and holding D, Feng Mao keeps facing Sevarog, moves sideways at the strafe speed and shows the
// right-hand jog clip.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FStrafeRun, FAutomationTestBase*, Test, TSharedRef<FStrafeWatch>, Watch);
bool FStrafeRun::Update()
{
	FStrafeWatch& W = Watch.Get();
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
	if (Now - W.Start > 20.0)
	{
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::D, IE_Released, 0.f));
		Test->AddError(FString::Printf(TEXT("ran out of time in phase %d"), W.Phase));
		return true;
	}
	if (W.Phase == 0)
	{
		if (!SmokeBossReady(Boss))
		{
			return false;
		}
		CentreSmokeBoss(Boss);
		PlaceSmokePlayer(Player, Boss, 500.f, 0.f);
		Player->SetActorRotation((Boss->GetActorLocation() - Player->GetActorLocation()).GetSafeNormal2D().Rotation());
		PC->SetControlRotation(Player->GetActorRotation());
		W.Held = Now;
		W.Phase = 1;
		return false;
	}
	if (W.Phase == 1)
	{
		if (Now - W.Held < 0.5)
		{
			return false; // the camera follows with lag: lock on once it has arrived, or he's outside its view
		}
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Tab, IE_Pressed, 1.f));
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Tab, IE_Released, 0.f));
		W.Phase = 2;
		return false;
	}
	if (W.Phase == 2)
	{
		if (!Player->IsLockedOn())
		{
			return false;
		}
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::D, IE_Pressed, 1.f));
		W.Held = Now;
		W.Phase = 3;
		return false;
	}
	if (Now - W.Held > 0.6)
	{
		const FVector Forward = Player->GetActorForwardVector().GetSafeNormal2D();
		const FVector ToBoss = (Boss->GetActorLocation() - Player->GetActorLocation()).GetSafeNormal2D();
		W.WorstFacing = FMath::Max(W.WorstFacing, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Forward, ToBoss), -1.f, 1.f))));
		const FVector V = Player->GetVelocity().GetSafeNormal2D();
		W.WorstSideways = FMath::Min(W.WorstSideways, 1.f - FMath::Abs(FVector::DotProduct(V, Forward)));
		W.bRightClip |= Player->GetStrafeClip() && Player->GetStrafeClip()->GetName() == TEXT("Jog_Right");
	}
	if (Now - W.Held < 1.6)
	{
		return false;
	}
	PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::D, IE_Released, 0.f));
	Test->TestTrue(FString::Printf(TEXT("he kept facing Sevarog (worst %.0f deg off)"), W.WorstFacing), W.WorstFacing <= 25.f);
	Test->TestTrue(FString::Printf(TEXT("and moved sideways (worst %.2f)"), W.WorstSideways), W.WorstSideways >= 0.8f);
	Test->TestTrue(TEXT("on the right-hand jog clip"), W.bRightClip);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeStrafe, "BossTest.Smoke.Strafe", SmokeTestFlags)
bool FSmokeStrafe::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FSmokeBossStillFromStart(0.0)); // or where he wandered decides where you strafe
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FStrafeRun(this, MakeShared<FStrafeWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

struct FWarpWatch
{
	double Start = 0.0;
	double Mark = 0.0;
	int32 Phase = 0;
	int32 JogSamples = 0;
	int32 GuardSamples = 0;
	float JogWorstStep = 0.f;   // degrees between the way the shown clip steps (after the warp) and the way he moves
	float GuardWorstStep = 0.f;
	float WorstRoot = 0.f;      // degrees between the warp asked for and the root bone's turn in the evaluated pose
	float JogMaxWarp = 0.f;
	float GuardMaxWarp = 0.f;
	float WarpAfterRelease = 999.f;
	float RootAfterRelease = 999.f;
	float RootRest = 0.f;       // the root bone's yaw in the pose with no warp (the blueprint keeps it turned 90)
};

namespace
{
	// The direction a locked-on clip steps in, relative to his facing (0 ahead, +90 right): the jog's and the guard walk's
	// (Shield_Jog_...); unset for any other clip.
	TOptional<float> StepCentre(const UAnimSequenceBase* Clip)
	{
		if (!Clip)
		{
			return {};
		}
		const FString Name = Clip->GetName();
		if (Name.EndsWith(TEXT("Jog_Fwd"))) return 0.f;
		if (Name.EndsWith(TEXT("Jog_Right"))) return 90.f;
		if (Name.EndsWith(TEXT("Jog_Bwd"))) return 180.f;
		if (Name.EndsWith(TEXT("Jog_Left"))) return -90.f;
		return {};
	}

	// How far the warped clip's steps are from his real movement, and how far the pose's root is from the warp asked for.
	float RootYaw(const APlayerCharacter* Player)
	{
		return Player->GetMesh()->GetSocketTransform(TEXT("root"), RTS_Component).Rotator().Yaw;
	}

	void SampleWarp(APlayerCharacter* Player, const UAnimSequenceBase* Clip, float MinSpeed, float RootRest, int32& Samples, float& WorstStep,
		float& MaxWarp, float& WorstRoot)
	{
		const TOptional<float> Centre = StepCentre(Clip);
		const FVector Local = Player->GetActorRotation().UnrotateVector(Player->GetVelocity());
		if (!Centre || Local.Size2D() < MinSpeed)
		{
			return;
		}
		const float Moving = FMath::RadiansToDegrees(FMath::Atan2(Local.Y, Local.X));
		WorstStep = FMath::Max(WorstStep, FMath::Abs(FMath::FindDeltaAngleDegrees(*Centre + Player->GetWarpAngle(), Moving)));
		MaxWarp = FMath::Max(MaxWarp, FMath::Abs(Player->GetWarpAngle()));
		WorstRoot = FMath::Max(WorstRoot, FMath::Abs(FMath::FindDeltaAngleDegrees(RootYaw(Player) - RootRest, Player->GetWarpAngle())));
		++Samples;
	}

	void PressKeys(APlayerController* PC, std::initializer_list<FKey> Keys, bool bDown)
	{
		for (const FKey& Key : Keys)
		{
			PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f));
		}
	}
}

// Orientation warping: locked on and holding W+D, the forward jog's steps are turned to follow his diagonal (the
// pose's root really turns, so the animation blueprint runs the warp), it lets go when he stops, and the guard walk
// does the same.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FWarpRun, FAutomationTestBase*, Test, TSharedRef<FWarpWatch>, Watch);
bool FWarpRun::Update()
{
	FWarpWatch& W = Watch.Get();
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
	if (Now - W.Start > 25.0)
	{
		PressKeys(PC, { EKeys::W, EKeys::D, EKeys::Q }, false);
		Test->AddError(FString::Printf(TEXT("ran out of time in phase %d"), W.Phase));
		return true;
	}
	const EPlayerState State = Player->GetActions().GetState();
	switch (W.Phase)
	{
	case 0:
		if (!SmokeBossReady(Boss))
		{
			return false;
		}
		CentreSmokeBoss(Boss);
		PlaceSmokePlayer(Player, Boss, 500.f, 0.f);
		Player->SetActorRotation((Boss->GetActorLocation() - Player->GetActorLocation()).GetSafeNormal2D().Rotation());
		PC->SetControlRotation(Player->GetActorRotation());
		W.Mark = Now;
		W.Phase = 1;
		return false;
	case 1:
		if (!Player->IsLockedOn())
		{
			if (Now - W.Mark >= 0.5) // the camera follows with lag: lock on once it has arrived
			{
				PressKeys(PC, { EKeys::Tab }, true);
				PressKeys(PC, { EKeys::Tab }, false);
				W.Mark = Now;
			}
			return false;
		}
		W.RootRest = RootYaw(Player);
		PressKeys(PC, { EKeys::W, EKeys::D }, true);
		W.Mark = Now;
		W.Phase = 2;
		return false;
	case 2:
		if (Now - W.Mark > 0.8 && State == EPlayerState::Free)
		{
			SampleWarp(Player, Player->GetStrafeClip(), 150.f, W.RootRest, W.JogSamples, W.JogWorstStep, W.JogMaxWarp, W.WorstRoot);
		}
		if (Now - W.Mark < 1.6)
		{
			return false;
		}
		PressKeys(PC, { EKeys::W, EKeys::D }, false);
		W.Mark = Now;
		W.Phase = 3;
		return false;
	case 3:
		if (Now - W.Mark < 0.6)
		{
			return false;
		}
		W.WarpAfterRelease = FMath::Abs(Player->GetWarpAngle());
		W.RootAfterRelease = FMath::Abs(FMath::FindDeltaAngleDegrees(RootYaw(Player), W.RootRest));
		PressKeys(PC, { EKeys::Q, EKeys::W, EKeys::D }, true);
		W.Mark = Now;
		W.Phase = 4;
		return false;
	default:
		if (Now - W.Mark > 1.0 && State == EPlayerState::Guard)
		{
			SampleWarp(Player, Player->GetGuardClip(), 100.f, W.RootRest, W.GuardSamples, W.GuardWorstStep, W.GuardMaxWarp, W.WorstRoot);
		}
		if (Now - W.Mark < 1.8)
		{
			return false;
		}
		PressKeys(PC, { EKeys::Q, EKeys::W, EKeys::D }, false);
		break;
	}

	Test->TestTrue(FString::Printf(TEXT("sampled the jog (%d samples)"), W.JogSamples), W.JogSamples >= 10);
	Test->TestTrue(FString::Printf(TEXT("the diagonal warped the jog (up to %.0f deg)"), W.JogMaxWarp), W.JogMaxWarp >= 30.f);
	Test->TestTrue(FString::Printf(TEXT("its steps followed his movement (worst %.1f deg off)"), W.JogWorstStep), W.JogWorstStep <= 8.f);
	Test->TestTrue(FString::Printf(TEXT("the pose's root turned with it (worst %.1f deg off)"), W.WorstRoot), W.WorstRoot <= 3.f);
	Test->TestTrue(FString::Printf(TEXT("stopping let the warp go (%.1f deg, root %.1f)"), W.WarpAfterRelease, W.RootAfterRelease),
		W.WarpAfterRelease <= 1.f && W.RootAfterRelease <= 1.f);
	Test->TestTrue(FString::Printf(TEXT("sampled the guard walk (%d samples)"), W.GuardSamples), W.GuardSamples >= 10);
	// The guard walk's angle depends on where Sevarog goes (circling him close, the velocity trails the stick), so this
	// checks the warp is on and follows the real movement, with a little more room for its start.
	Test->TestTrue(FString::Printf(TEXT("the guard walk warped (up to %.0f deg)"), W.GuardMaxWarp), W.GuardMaxWarp >= 10.f);
	Test->TestTrue(FString::Printf(TEXT("and its steps followed him (worst %.1f deg off)"), W.GuardWorstStep), W.GuardWorstStep <= 12.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeStrafeWarp, "BossTest.Smoke.StrafeWarp", SmokeTestFlags)
bool FSmokeStrafeWarp::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FSmokeBossStillFromStart(0.0)); // or where he wandered decides where you strafe
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FWarpRun(this, MakeShared<FWarpWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

struct FArenaWatch
{
	double Start = 0.0;
	double Mark = 0.0;
	int32 Phase = 0;
	int32 Dodges = 0;
	float MaxOut = 0.f;      // the player's furthest distance from the centre, cm
	int32 Blocked = 0;       // spots inside the circle where a standing capsule hits something
	int32 Spots = 0;
};

// The arena: his centre comes from the level's ArenaBounds, a sprint and dodges straight at the wall stop at it, and
// no decoration blocks a standing fighter anywhere inside it (only the floor and the wall have collision).
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FArenaRun, FAutomationTestBase*, Test, TSharedRef<FArenaWatch>, Watch);
bool FArenaRun::Update()
{
	FArenaWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	const AArenaBounds* Arena = AArenaBounds::Find(World);
	if (!Player || !Boss || !PC || !Arena)
	{
		Test->AddError(TEXT("no player, boss, controller or ArenaBounds in BossArena (run Docs/tools/build_arena.py)"));
		return true;
	}
	const double Now = FPlatformTime::Seconds();
	if (W.Start <= 0.0)
	{
		W.Start = Now;
	}
	if (Now - W.Start > 25.0)
	{
		PressKeys(PC, { EKeys::W, EKeys::LeftShift }, false);
		Test->AddError(FString::Printf(TEXT("ran out of time in phase %d"), W.Phase));
		return true;
	}
	const FVector Centre = Arena->GetCentre();
	if (W.Phase >= 2)
	{
		W.MaxOut = FMath::Max(W.MaxOut, static_cast<float>(FVector::Dist2D(Player->GetActorLocation(), Centre)));
	}
	switch (W.Phase)
	{
	case 0:
	{
		if (!SmokeBossReady(Boss))
		{
			return false;
		}
		Test->TestTrue(TEXT("his arena centre is the ArenaBounds'"), FVector::Dist2D(Boss->GetArenaCentre(), Centre) < 1.f);
		// No decoration in the way: a standing capsule on a grid across the arena touches nothing that blocks
	// (the fighters aside).
		FCollisionQueryParams Params(SCENE_QUERY_STAT(ArenaClear), false);
		Params.AddIgnoredActor(Player);
		Params.AddIgnoredActor(Boss);
		for (float X = -1350.f; X <= 1350.f; X += 150.f)
		{
			for (float Y = -1350.f; Y <= 1350.f; Y += 150.f)
			{
				if (X * X + Y * Y > 1350.f * 1350.f)
				{
					continue;
				}
				++W.Spots;
				W.Blocked += World->OverlapBlockingTestByChannel(Centre + FVector(X, Y, 100.f), FQuat::Identity, ECC_Pawn,
					FCollisionShape::MakeCapsule(40.f, 85.f), Params) ? 1 : 0;
			}
		}
		Boss->ToggleAI(); // he stands still while Feng Mao runs at the wall
		Player->TeleportTo(Centre + FVector(0.f, -700.f, 100.f), FRotator(0.f, -90.f, 0.f));
		PC->SetControlRotation(FRotator(0.f, -90.f, 0.f)); // facing out, toward the wall at -Y
		W.Mark = Now;
		W.Phase = 1;
		return false;
	}
	case 1:
		if (Now - W.Mark < 0.3)
		{
			return false;
		}
		PressKeys(PC, { EKeys::W, EKeys::LeftShift }, true);
		W.Mark = Now;
		W.Phase = 2;
		return false;
	case 2:
		// Sprint into the wall, then dodge into it three times, still holding forward.
		if (Now - W.Mark > 2.5 && W.Dodges < 3 && Now - W.Mark > 2.5 + W.Dodges * 0.9)
		{
			PressKeys(PC, { EKeys::SpaceBar }, true);
			PressKeys(PC, { EKeys::SpaceBar }, false);
			++W.Dodges;
		}
		if (Now - W.Mark < 5.5)
		{
			return false;
		}
		PressKeys(PC, { EKeys::W, EKeys::LeftShift }, false);
		break;
	}
	const float Limit = Arena->WallRadius - Player->GetCapsuleComponent()->GetScaledCapsuleRadius() + 4.f; // + the polygon's 3 cm at a join
	Test->TestTrue(FString::Printf(TEXT("checked %d spots inside the circle: %d blocked"), W.Spots, W.Blocked), W.Spots > 200 && W.Blocked == 0);
	Test->TestTrue(FString::Printf(TEXT("the wall stopped him (furthest %.0f cm from the centre, limit %.0f)"), W.MaxOut, Limit), W.MaxOut <= Limit);
	Test->TestTrue(FString::Printf(TEXT("and he reached it (%.0f cm)"), W.MaxOut), W.MaxOut >= Limit - 30.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeArenaWall, "BossTest.Smoke.ArenaWall", SmokeTestFlags)
bool FSmokeArenaWall::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FArenaRun(this, MakeShared<FArenaWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif
