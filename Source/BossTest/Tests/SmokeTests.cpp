// Plays the arena in the editor (headless) and checks the player kit is wired up: the right pawn, controller and HUD,
// the starting resources, and a few seconds of play with no errors logged (an error-level log fails the test, so a
// missing asset or a broken tick order shows up here).
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Boss/BossCharacter.h"
#include "Arena/ArenaBounds.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/BodySetup.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimInstance.h"
#include "Combat/AttackComponent.h"
#include "Sound/SoundWave.h"
#include "Combat/CombatantComponent.h"
#include "Combat/DeliveryComponent.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/HUD.h"
#include "GameFramework/WorldSettings.h"
#include "Misc/PackageName.h"
#include "InputKeyEventArgs.h"
#include "Misc/App.h"
#include "Combat/AttackDefinition.h"
#include "GameFramework/PlayerController.h"
#include "BossTestGameMode.h"
#include "HAL/IConsoleManager.h"
#include "Player/BossTestPlayerController.h"
#include "Player/PlayerCharacter.h"
#include "Particles/ParticleSystemComponent.h"
#include "UObject/UObjectIterator.h"
#include "Tests/AutomationCommon.h"
#include "Tests/AutomationEditorCommon.h"
#include "UI/BossTestHUD.h"
#include "Input/CommonUIActionRouterBase.h"
#include "Kismet/GameplayStatics.h"
#include "Camera/CameraActor.h"
#include "CommonInputSubsystem.h"
#include "CommonInputTypeEnum.h"
#include "EnhancedActionKeyMapping.h"
#include "InputMappingContext.h"
#include "Player/CinderInputActions.h"
#include "Settings/CinderSettings.h"
#include "UI/CinderOptionRow.h"
#include "Shell/CinderwakeSave.h"
#include "UI/CinderButton.h"
#include "UI/CinderControlsCard.h"
#include "UI/CinderScreens.h"
#include "UI/CinderSettingsScreen.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Console.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"
#include "Framework/Application/SlateApplication.h"

namespace
{
	constexpr EAutomationTestFlags SmokeTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	// The smoke tests start with him awake; the lifecycle tests start him dormant, waiting for the player.
	void SetSmokeCVar(const TCHAR* Name, const TCHAR* Value)
	{
		if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			Var->Set(Value, ECVF_SetByConsole);
		}
	}

	// Every smoke test starts in the fight (no title), with its own empty records in a test save slot, never yours, on
	// the default bindings and camera, and past the controls card (Play goes straight in), with the settings kept in
	// memory so your settings file is never written.
	void SetSmokeStartAwake(bool bAwake)
	{
		SetSmokeCVar(TEXT("BossTest.StartAwake"), bAwake ? TEXT("1") : TEXT("0"));
		SetSmokeCVar(TEXT("BossTest.SkipTitle"), TEXT("1"));
		SetSmokeCVar(TEXT("BossTest.SaveSlot"), TEXT("CinderwakeTest"));
		SetSmokeCVar(TEXT("BossTest.SettingsInMemory"), TEXT("1"));
		UGameplayStatics::DeleteGameInSlot(TEXT("CinderwakeTest"), 0);
		if (UCinderSettings* Settings = UCinderSettings::Get())
		{
			Settings->ResetControls();
			Settings->SetSeenControls(true);
		}
	}

	UWorld* PlayWorld()
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.WorldType == EWorldType::PIE && Context.World())
			{
				return Context.World();
			}
		}
		return nullptr;
	}
}

DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FCheckPlayerKitInArena, FAutomationTestBase*, Test);
bool FCheckPlayerKitInArena::Update()
{
	UWorld* World = PlayWorld();
	if (!World)
	{
		Test->AddError(TEXT("no play world"));
		return true;
	}
	APlayerController* PC = World->GetFirstPlayerController();
	const APlayerCharacter* Player = PC ? Cast<APlayerCharacter>(PC->GetPawn()) : nullptr;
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
		Test->TestTrue(TEXT("with his swing set"), Boss->ExecutionersSwing != nullptr);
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

DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FCheckNoTimeouts, FAutomationTestBase*, Test);
bool FCheckNoTimeouts::Update()
{
	UWorld* World = PlayWorld();
	if (World)
	{
		if (TActorIterator<ABossCharacter> It(World); It)
		{
			Test->TestEqual(TEXT("no boss state timed out during the whole run"), It->GetStates().GetTimeoutCount(), 0);
		}
	}
	return true;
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
	ADD_LATENT_AUTOMATION_COMMAND(FCheckPlayerKitInArena(this));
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
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(6.f));
	ADD_LATENT_AUTOMATION_COMMAND(FCheckPlayerKitInArena(this));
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
	ADD_LATENT_AUTOMATION_COMMAND(FSimulateKey(EKeys::RightMouseButton, true));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(0.7f));
	ADD_LATENT_AUTOMATION_COMMAND(FCheckCharged(this));
	ADD_LATENT_AUTOMATION_COMMAND(FSimulateKey(EKeys::RightMouseButton, false));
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

namespace
{
	APlayerCharacter* SmokePlayer(UWorld* World)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		return PC ? Cast<APlayerCharacter>(PC->GetPawn()) : nullptr;
	}

	ABossCharacter* SmokeBoss(UWorld* World)
	{
		if (World)
		{
			if (TActorIterator<ABossCharacter> It(World); It)
			{
				return *It;
			}
		}
		return nullptr;
	}

	float HeadAboveFloor(const ACharacter* Character, float FloorZ)
	{
		return Character->GetMesh()->GetSocketLocation(TEXT("head")).Z - FloorZ;
	}
}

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
	case 0: Tap(EKeys::LeftMouseButton); W.Step = 1; return false;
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

// ---- Played live: his phase-one actions ----

namespace
{
	// Puts the player Edge cm (edge to edge) from the boss, AngleDeg off his facing.
	void PlaceSmokePlayer(APlayerCharacter* Player, const ABossCharacter* Boss, float Edge, float AngleDeg)
	{
		const float Radii = Boss->GetCapsuleComponent()->GetScaledCapsuleRadius() + Player->GetCapsuleComponent()->GetScaledCapsuleRadius();
		const FVector Dir = Boss->GetActorForwardVector().GetSafeNormal2D().RotateAngleAxis(AngleDeg, FVector::UpVector);
		FVector At = Boss->GetActorLocation() + Dir * (Edge + Radii);
		At.Z = Player->GetActorLocation().Z;
		Player->SetActorLocation(At, false, nullptr, ETeleportType::TeleportPhysics);
		Player->GetCharacterMovement()->StopMovementImmediately();
	}

	float SmokeEdge(const ACharacter* A, const ACharacter* B)
	{
		return FVector::Dist2D(A->GetActorLocation(), B->GetActorLocation()) - A->GetCapsuleComponent()->GetScaledCapsuleRadius() - B->GetCapsuleComponent()->GetScaledCapsuleRadius();
	}

	// Puts him back in the arena's middle facing +X, so a forced move never starts against the wall.
	void CentreSmokeBoss(ABossCharacter* Boss, const FVector& Offset = FVector::ZeroVector)
	{
		const FVector Centre = Boss->GetArenaCentre();
		Boss->SetActorLocation(FVector(Centre.X + Offset.X, Centre.Y + Offset.Y, Boss->GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
		Boss->SetActorRotation(FRotator::ZeroRotator);
		Boss->GetCharacterMovement()->StopMovementImmediately();
	}

	// Past the intro with his AI off, so only forced actions run.
	bool SmokeBossReady(ABossCharacter* Boss)
	{
		const EBossState S = Boss->GetStates().GetState();
		if (S == EBossState::Intro || S == EBossState::Dormant)
		{
			return false;
		}
		if (Boss->bAIEnabled)
		{
			Boss->ToggleAI();
		}
		return S == EBossState::Paused || S == EBossState::Evaluate || S == EBossState::Neutral;
	}
}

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

// The ring hits a player standing beyond the hammer's reach, without a knockdown; Soul Mark's grasp takes damage and
// a fragment; a reset with a ring in flight leaves nothing behind and no hit afterwards.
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
	case 0: // Judgment Slam from 7.5 m: the hammer can't reach, the ring can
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
		Test->TestEqual(TEXT("the ring hit for 35"), W.Health - P.Health.Current, 35.f, 0.5f);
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeDeliveries, "BossTest.Smoke.Deliveries", SmokeTestFlags)
bool FSmokeDeliveries::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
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
	W.bBreather |= S == EBossState::Neutral && Boss->GetPauseLength() >= 0.99f;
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
		if (Boss->CanBeFinishedBy(Player) && Boss->GetFinisherGlow() > 0.9f)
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
			UE_LOG(LogTemp, Display, TEXT("FINISHER GEOMETRY %s"), *FString::Printf(TEXT("strike at riposte %.3f s: chest %s, blade %s to %s, player at %s, closest %s"),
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
	Test->TestTrue(FString::Printf(TEXT("he stood %.2f s after the stagger began (2.40 + the 0.20 s hit-stop)"), W.StoodAt), W.StoodAt >= 2.45 && W.StoodAt <= 2.80);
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
		PlaceSmokePlayer(Player, Boss, 500.f, 0.f);
		Player->SetActorRotation((Boss->GetActorLocation() - Player->GetActorLocation()).GetSafeNormal2D().Rotation());
		PC->SetControlRotation(Player->GetActorRotation());
		W.Phase = 1;
		return false;
	}
	if (W.Phase == 1)
	{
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
		PlaceSmokePlayer(Player, Boss, 500.f, 0.f);
		Player->SetActorRotation((Boss->GetActorLocation() - Player->GetActorLocation()).GetSafeNormal2D().Rotation());
		PC->SetControlRotation(Player->GetActorRotation());
		PressKeys(PC, { EKeys::Tab }, true);
		PressKeys(PC, { EKeys::Tab }, false);
		W.Phase = 1;
		return false;
	case 1:
		if (!Player->IsLockedOn())
		{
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
	const double Now = FPlatformTime::Seconds();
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


// ---- Played live: the encounter from start to finish ----

namespace
{
	ABossTestGameMode* SmokeMode(UWorld* World)
	{
		return World ? World->GetAuthGameMode<ABossTestGameMode>() : nullptr;
	}

	// Taps the heavy attack at him from close in front, locked on.
	struct FHeavyTap
	{
		int32 Step = 0;

		// Returns true once the tap has been released.
		bool Run(APlayerCharacter* Player, ABossCharacter* Boss, APlayerController* PC)
		{
			switch (Step)
			{
			case 0:
				PlaceSmokePlayer(Player, Boss, 120.f, 0.f);
				Player->SetActorRotation((Boss->GetActorLocation() - Player->GetActorLocation()).GetSafeNormal2D().Rotation());
				PC->SetControlRotation(Player->GetActorRotation());
				if (!Player->IsLockedOn())
				{
					PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Tab, IE_Pressed, 1.f));
					PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Tab, IE_Released, 0.f));
				}
				Step = 1;
				return false;
			case 1:
				if (!Player->IsLockedOn() || Player->GetActions().GetState() != EPlayerState::Free)
				{
					return false;
				}
				PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::RightMouseButton, IE_Pressed, 1.f));
				Step = 2;
				return false;
			default:
				PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::RightMouseButton, IE_Released, 0.f));
				Step = 0;
				return true;
			}
		}
	};
}

struct FLifeWatch
{
	double Start = 0.0;
	double PhaseStart = 0.0;
	int32 Phase = 0;
	FHeavyTap Tap;
	bool bSawPlayerImmune = false;
	bool bSawBossImmune = false;
	bool bSawFraming = false;
	float LongestTransformation = 0.f;
	float PhaseOneGlide = 0.f;
};

// Dormant until you come close, the intro, a real heavy that takes him to 60%, the whole transformation, phase two,
// a real heavy that kills him, the victory and its choice, then fight again: everything back as it started.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FWatchLifecycle, FAutomationTestBase*, Test, TSharedRef<FLifeWatch>, Watch);
bool FWatchLifecycle::Update()
{
	FLifeWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	ABossTestGameMode* Mode = SmokeMode(World);
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!Player || !Boss || !Mode || !PC)
	{
		Test->AddError(TEXT("no player, boss or game mode"));
		return true;
	}
	const double Now = FPlatformTime::Seconds();
	if (W.Start <= 0.0)
	{
		W.Start = W.PhaseStart = Now;
		W.PhaseOneGlide = Boss->GlideSpeed;
	}
	if (Now - W.Start > 60.0)
	{
		Test->AddError(FString::Printf(TEXT("ran out of time in phase %d"), W.Phase));
		return true;
	}
	const FEncounterFlow& Flow = Mode->GetEncounter();
	const FHealthModel& Health = Boss->GetCombatant()->State.Health;
	const EBossState S = Boss->GetStates().GetState();
	auto Next = [&](int32 Phase) { W.Phase = Phase; W.PhaseStart = Now; };
	switch (W.Phase)
	{
	case 0: // dormant while you stay at the entrance
		if (!Boss->IsDormant() || !Boss->IsHidden() || Flow.GetStage() != EEncounterStage::Dormant)
		{
			Test->AddError(TEXT("he should start dormant and hidden"));
			return true;
		}
		if (Now - W.PhaseStart >= 1.0)
		{
			Test->TestTrue(TEXT("you start further away than his wake distance"),
				FVector::Dist2D(Player->GetActorLocation(), Boss->GetHomeLocation()) > Boss->WakeDistance);
			PlaceSmokePlayer(Player, Boss, 500.f, 0.f);
			Next(1);
		}
		return false;
	case 1: // coming close wakes him into the intro
		if (Boss->IsDormant())
		{
			if (Now - W.PhaseStart > 1.0)
			{
				Test->AddError(TEXT("coming close didn't wake him"));
				return true;
			}
			return false;
		}
		Test->TestTrue(TEXT("woken: the intro"), S == EBossState::Intro);
		Test->TestFalse(TEXT("and visible"), Boss->IsHidden());
		Next(2);
		return false;
	case 2:
		if (!SmokeBossReady(Boss))
		{
			return false;
		}
		Boss->SetHealthForTesting(Health.Floor + 50.f);
		Next(3);
		return false;
	case 3: // a real heavy past the 60% floor
		if (W.Tap.Run(Player, Boss, PC))
		{
			Next(4);
		}
		return false;
	case 4:
		if (S != EBossState::Transformation)
		{
			if (Now - W.PhaseStart > 3.0)
			{
				Test->AddError(FString::Printf(TEXT("the heavy didn't start the transformation (health %.0f, state %s)"), Health.Current,
					FBossStateMachine::StateName(S)));
				return true;
			}
			return false;
		}
		Test->TestEqual(TEXT("his health stopped at the floor; the rest of the heavy was thrown away"), Health.Current, 2700.f, 0.5f);
		Next(5);
		return false;
	case 5: // the transformation plays out, both fighters immune, the camera on him
		if (S == EBossState::Transformation)
		{
			W.LongestTransformation = FMath::Max(W.LongestTransformation, Boss->GetTransformationTime());
			W.bSawBossImmune |= Boss->GetCombatant()->State.bImmune;
			W.bSawPlayerImmune |= Player->GetCombatant()->State.bImmune;
			W.bSawFraming |= Player->IsFraming();
			return false;
		}
		Test->TestTrue(FString::Printf(TEXT("the whole transformation played (%.2f s)"), W.LongestTransformation),
			W.LongestTransformation >= Boss->TransformationScript.Length - 0.1f);
		Test->TestTrue(TEXT("he was immune through it"), W.bSawBossImmune);
		Test->TestTrue(TEXT("and so were you"), W.bSawPlayerImmune);
		Test->TestTrue(TEXT("the camera framed him"), W.bSawFraming);
		Test->TestEqual(TEXT("phase two"), Boss->GetPhase(), 2);
		Test->TestEqual(TEXT("his health carried over"), Health.Current, 2700.f, 0.5f);
		Test->TestEqual(TEXT("no floor in phase two"), Health.Floor, 0.f);
		Test->TestEqual(TEXT("phase two's glide"), Boss->GetLiveGlideSpeed(), Boss->PhaseTwoGlideSpeed);
		Test->TestTrue(FString::Printf(TEXT("the arena darkened (%.2f)"), Boss->GetDarkenAlpha()), Boss->GetDarkenAlpha() > 0.9f);
		Next(6);
		return false;
	case 6:
		if (Now - W.PhaseStart < 0.2)
		{
			return false;
		}
		Test->TestTrue(TEXT("the encounter is in phase two"), Flow.GetStage() == EEncounterStage::PhaseTwo);
		Test->TestFalse(TEXT("you can be hurt again"), Player->GetCombatant()->State.bImmune);
		Test->TestFalse(TEXT("the camera is yours again"), Player->IsFraming());
		Boss->SetHealthForTesting(40.f);
		Next(7);
		return false;
	case 7: // a real heavy kills him
		if (W.Tap.Run(Player, Boss, PC))
		{
			Next(8);
		}
		return false;
	case 8: // the victory, then its choice
		if (!Flow.IsChoiceShown())
		{
			if (Now - W.PhaseStart > 8.0)
			{
				Test->AddError(FString::Printf(TEXT("no victory choice (state %s, stage %s)"), FBossStateMachine::StateName(S),
					FEncounterFlow::StageName(Flow.GetStage())));
				return true;
			}
			return false;
		}
		if (const ABossTestPlayerController* C = Cast<ABossTestPlayerController>(PC); C && !(C->GetActiveScreen() && C->GetActiveScreen()->IsA<UCinderVictoryCard>()))
		{
			// The controller puts the card up on its next tick after the choice shows.
			if (Now - W.PhaseStart > 9.0)
			{
				Test->AddError(TEXT("the victory card never came up"));
				return true;
			}
			return false;
		}
		Test->TestTrue(TEXT("he died"), S == EBossState::Dead);
		Test->TestTrue(TEXT("victory"), Flow.GetStage() == EEncounterStage::Victory);
		Test->TestTrue(TEXT("the run: a victory, and the first, so a best time"), Mode->GetLastRun().bVictory && Mode->GetLastRun().bNewBest
			&& Mode->GetRecords().BestTime > 0.f);
		Test->TestEqual(TEXT("it took one attempt"), Mode->GetLastRun().AttemptsTaken, 1);
		Mode->PressFightAgain();
		Next(9);
		return false;
	default: // fight again: everything back as it started
		if (!Boss->IsDormant())
		{
			if (Now - W.PhaseStart > 3.0)
			{
				Test->AddError(TEXT("fight again didn't reset the encounter"));
				return true;
			}
			return false;
		}
		Test->TestEqual(TEXT("full health"), Health.Current, Health.BaseMax, 0.5f);
		Test->TestEqual(TEXT("the floor is back"), Health.Floor, Boss->PhaseTransitionHealth);
		Test->TestEqual(TEXT("phase one"), Boss->GetPhase(), 1);
		Test->TestEqual(TEXT("phase one's glide"), Boss->GetLiveGlideSpeed(), W.PhaseOneGlide);
		Test->TestEqual(TEXT("no darkening"), Boss->GetDarkenAlpha(), 0.f);
		Test->TestEqual(TEXT("no transformation effects"), Boss->GetTransformationEffectCount(), 0);
		Test->TestTrue(TEXT("hidden until you come close"), Boss->IsHidden());
		Test->TestEqual(TEXT("your health is full"), Player->GetCombatant()->State.Health.Current, Player->GetCombatant()->State.Health.BaseMax, 0.5f);
		Test->TestTrue(TEXT("the encounter is dormant"), Flow.GetStage() == EEncounterStage::Dormant);
		Test->TestEqual(TEXT("a second attempt"), Flow.GetAttempt(), 2);
		return true;
	}
}

// ---- Step 10b: the game shell ----

namespace
{
	struct FShellWatch
	{
		double Start = 0.0;
		double PhaseStart = 0.0;
		int32 Phase = 0;
		bool bSawStarting = false;
		bool bKilled = false;
	};

	const UCommonActivatableWidget* ShellScreen(APlayerController* PC)
	{
		const ABossTestPlayerController* C = Cast<ABossTestPlayerController>(PC);
		return C ? C->GetActiveScreen() : nullptr;
	}

	template <typename T>
	bool ScreenIs(APlayerController* PC)
	{
		const UCommonActivatableWidget* Screen = ShellScreen(PC);
		return Screen && Screen->IsA<T>();
	}

	UCinderButton* ShellButton(APlayerController* PC, const TCHAR* Label)
	{
		const UCinderScreen* Screen = Cast<UCinderScreen>(ShellScreen(PC));
		return Screen ? Screen->FindButton(Label) : nullptr;
	}

	// Who gets the input: the menus (Menu) or the fight (Game), as CommonUI's router has it.
	ECommonInputMode InputModeOf(APlayerController* PC)
	{
		const ULocalPlayer* Local = PC ? PC->GetLocalPlayer() : nullptr;
		const UCommonUIActionRouterBase* Router = Local ? Local->GetSubsystem<UCommonUIActionRouterBase>() : nullptr;
		return Router ? Router->GetActiveInputMode() : ECommonInputMode::All;
	}

	// A key as the game's viewport receives it: in a real window a key no widget handles bubbles up to the viewport, and
	// that's where CommonUI's router runs the menus' actions (Back). The headless editor has no viewport widget above the
	// menus to bubble to, so the test hands the key over there itself.
	void PressAtViewport(APlayerController* PC, const FKey& Key)
	{
		ULocalPlayer* Local = PC ? PC->GetLocalPlayer() : nullptr;
		UGameViewportClient* Viewport = Local ? Local->ViewportClient : nullptr;
		if (!Viewport)
		{
			return;
		}
		// From the player's own device (CommonUI finds the player from it), into the real viewport.
		const FInputDeviceId Device = IPlatformInputDeviceMapper::Get().GetPrimaryInputDeviceForUser(Local->GetPlatformUserId());
		Viewport->InputKey(FInputKeyEventArgs(Viewport->Viewport, Device, Key, IE_Pressed, 1.f, false, FPlatformTime::Cycles64()));
		Viewport->InputKey(FInputKeyEventArgs(Viewport->Viewport, Device, Key, IE_Released, 0.f, false, FPlatformTime::Cycles64()));
	}

	// A real key press through Slate, as a keyboard would send it: it goes to whatever has the focus.
	void TapThroughSlate(const FKey& Key)
	{
		FSlateApplication& Slate = FSlateApplication::Get();
		const uint32 User = Slate.GetUserIndexForKeyboard();
		Slate.ProcessKeyDownEvent(FKeyEvent(Key, FModifierKeysState(), User, false, 0, 0));
		Slate.ProcessKeyUpEvent(FKeyEvent(Key, FModifierKeysState(), User, false, 0, 0));
	}
}

// The game from its title and back: a key on the title opens the menu; Settings opens over it and Esc goes back; Play
// moves the camera down and gives you the fight; Esc pauses (the game stops, the menu takes the input), Resume resumes
// and Restart resets the fight; a death brings the death card, which waits, and Retry resets; Quit to menu goes back
// to the title. The right screen is up at each step, the input goes where it should, and the attempts are saved.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FWatchShell, FAutomationTestBase*, Test, TSharedRef<FShellWatch>, Watch);
bool FWatchShell::Update()
{
	FShellWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	ABossTestGameMode* Mode = SmokeMode(World);
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!Player || !Boss || !Mode || !PC)
	{
		Test->AddError(TEXT("no player, boss or game mode"));
		return true;
	}
	const double Now = FPlatformTime::Seconds();
	if (W.Start <= 0.0)
	{
		W.Start = W.PhaseStart = Now;
	}
	const FShellFlow& Shell = Mode->GetShell();
	const FEncounterFlow& Flow = Mode->GetEncounter();
	auto Next = [&](int32 Phase) { W.Phase = Phase; W.PhaseStart = Now; };
	auto Waited = [&](double Seconds) { return Now - W.PhaseStart > Seconds; };
	auto Fail = [&](const TCHAR* What)
	{
		const UCommonActivatableWidget* Screen = ShellScreen(PC);
		Test->AddError(FString::Printf(TEXT("%s (shell %s, encounter %s, screen %s)"), What, FShellFlow::StageName(Shell.GetStage()),
			FEncounterFlow::StageName(Flow.GetStage()), Screen ? *Screen->GetClass()->GetName() : TEXT("none")));
		return true;
	};
	if (Now - W.Start > 90.0)
	{
		return Fail(*FString::Printf(TEXT("ran out of time at step %d"), W.Phase));
	}
	switch (W.Phase)
	{
	case 0: // the title
		if (!ScreenIs<UCinderTitleScreen>(PC))
		{
			return Waited(3.0) ? Fail(TEXT("no title screen")) : false;
		}
		Test->TestTrue(TEXT("it starts on the title"), Shell.GetStage() == EShellStage::Title);
		Test->TestTrue(TEXT("seen through the title camera"), Mode->GetTitleCamera() && PC->GetViewTarget() == Mode->GetTitleCamera());
		Test->TestTrue(TEXT("you can't act on the title"), Player->IsInputBlocked());
		Test->TestTrue(TEXT("he sleeps"), Boss->IsDormant());
		if (InputModeOf(PC) != ECommonInputMode::Menu)
		{
			return Waited(3.0) ? Fail(TEXT("the title doesn't take the input")) : false;
		}
		TapThroughSlate(EKeys::SpaceBar);
		Next(1);
		return false;
	case 1: // any key: the main menu
		if (!ScreenIs<UCinderMainMenu>(PC))
		{
			return Waited(2.0) ? Fail(TEXT("a key on the title didn't open the main menu")) : false;
		}
		Test->TestTrue(TEXT("the menu"), Shell.GetStage() == EShellStage::Menu);
		for (const TCHAR* Label : { TEXT("Play"), TEXT("Settings"), TEXT("Credits"), TEXT("Quit") })
		{
			Test->TestNotNull(FString::Printf(TEXT("the menu has %s"), Label), ShellButton(PC, Label));
		}
		if (UCinderButton* Settings = ShellButton(PC, TEXT("Settings")))
		{
			Settings->Press();
		}
		Next(2);
		return false;
	case 2: // Settings over the menu; Esc goes back
		if (!ScreenIs<UCinderSettingsScreen>(PC))
		{
			return Waited(2.0) ? Fail(TEXT("Settings didn't open")) : false;
		}
		PressAtViewport(PC, EKeys::Escape);
		Next(3);
		return false;
	case 3:
		if (!ScreenIs<UCinderMainMenu>(PC))
		{
			return Waited(2.0) ? Fail(TEXT("Esc didn't go back from Settings")) : false;
		}
		Test->TestTrue(TEXT("still the menu after Settings"), Shell.GetStage() == EShellStage::Menu);
		if (UCinderButton* Play = ShellButton(PC, TEXT("Play")))
		{
			Play->Press();
		}
		Next(4);
		return false;
	case 4: // Play: the camera comes down to you, then the fight is yours
		if (Shell.GetStage() == EShellStage::Menu)
		{
			return Waited(1.0) ? Fail(TEXT("Play didn't start")) : false;
		}
		if (Shell.GetStage() == EShellStage::Starting)
		{
			W.bSawStarting = true;
			Test->TestTrue(TEXT("no acting while the camera moves"), Player->IsInputBlocked());
			return Waited(3.0) ? Fail(TEXT("the camera never finished")) : false;
		}
		Test->TestTrue(TEXT("the camera moved first"), W.bSawStarting);
		Test->TestTrue(TEXT("the fight"), Shell.GetStage() == EShellStage::Fight);
		Test->TestTrue(TEXT("your camera"), PC->GetViewTarget() == Player);
		Test->TestFalse(TEXT("you can act"), Player->IsInputBlocked());
		Test->TestTrue(TEXT("the fight layer is up"), ScreenIs<UCinderFightLayer>(PC));
		Test->TestTrue(TEXT("the fight takes the input"), InputModeOf(PC) == ECommonInputMode::Game);
		PlaceSmokePlayer(Player, Boss, 500.f, 0.f); // close enough to wake him
		Next(5);
		return false;
	case 5: // he wakes and the attempt counts; Esc pauses
		if (Boss->IsDormant())
		{
			return Waited(2.0) ? Fail(TEXT("he didn't wake")) : false;
		}
		Test->TestEqual(TEXT("the attempt counted"), Mode->GetRecords().Attempts, 1);
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Escape, IE_Pressed, 1.f));
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Escape, IE_Released, 0.f));
		Next(6);
		return false;
	case 6:
		if (Shell.GetStage() != EShellStage::Paused || !ScreenIs<UCinderPauseMenu>(PC))
		{
			return Waited(2.0) ? Fail(TEXT("Esc didn't pause")) : false;
		}
		if (InputModeOf(PC) != ECommonInputMode::Menu)
		{
			// CommonUI hands the input over once it has seen the new screen drawn, a frame later.
			return Waited(2.0) ? Fail(TEXT("the pause menu never took the input")) : false;
		}
		Test->TestTrue(TEXT("the game stopped"), World->IsPaused());
		if (UCinderButton* Resume = ShellButton(PC, TEXT("Resume")))
		{
			Resume->Press();
		}
		Next(7);
		return false;
	case 7:
		if (Shell.GetStage() != EShellStage::Fight || World->IsPaused())
		{
			return Waited(2.0) ? Fail(TEXT("Resume didn't resume")) : false;
		}
		Test->TestTrue(TEXT("resumed: the fight layer"), ScreenIs<UCinderFightLayer>(PC));
		Mode->PressPause();
		Next(8);
		return false;
	case 8: // Restart from the pause menu
		if (!ScreenIs<UCinderPauseMenu>(PC))
		{
			return Waited(2.0) ? Fail(TEXT("no pause menu")) : false;
		}
		if (UCinderButton* Restart = ShellButton(PC, TEXT("Restart the fight")))
		{
			Restart->Press();
		}
		Next(9);
		return false;
	case 9:
		if (Shell.GetStage() != EShellStage::Fight || !Boss->IsDormant())
		{
			return Waited(3.0) ? Fail(TEXT("Restart didn't reset the fight")) : false;
		}
		Test->TestFalse(TEXT("running again"), World->IsPaused());
		Test->TestEqual(TEXT("a second attempt"), Flow.GetAttempt(), 2);
		PlaceSmokePlayer(Player, Boss, 500.f, 0.f);
		Next(10);
		return false;
	case 10: // he wakes; you die; the death card
		if (Boss->IsDormant())
		{
			return Waited(2.0) ? Fail(TEXT("he didn't wake the second time")) : false;
		}
		if (!W.bKilled)
		{
			FCombatHitContext Lethal;
			Lethal.Damage = 100000.f;
			Lethal.AttackInstanceId = 900003;
			FHitRegistry Registry;
			W.bKilled = Player->FindComponentByClass<UCombatantComponent>()->ReceiveHit(Lethal, Registry, Boss).bKilled;
			if (!W.bKilled)
			{
				return Waited(3.0) ? Fail(TEXT("couldn't kill you")) : false;
			}
		}
		if (!ScreenIs<UCinderDeathCard>(PC))
		{
			return Waited(6.0) ? Fail(TEXT("no death card")) : false;
		}
		if (InputModeOf(PC) != ECommonInputMode::Menu)
		{
			return Waited(8.0) ? Fail(TEXT("the death card never took the input")) : false;
		}
		Test->TestTrue(TEXT("the card is up on your death"), Flow.GetStage() == EEncounterStage::PlayerDead && Flow.IsChoiceShown());
		Test->TestFalse(TEXT("the run: a death"), Mode->GetLastRun().bVictory);
		Test->TestTrue(FString::Printf(TEXT("its time counted (%.1f s)"), Mode->GetLastRun().Time), Mode->GetLastRun().Time > 0.f);
		Test->TestTrue(FString::Printf(TEXT("the damage you took counted (%.0f)"), Mode->GetLastRun().DamageTaken), Mode->GetLastRun().DamageTaken > 0.f);
		Test->TestEqual(TEXT("his health was full"), Mode->GetLastRun().BossHealthLeft, 1.f, 0.01f);
		Test->TestEqual(TEXT("two attempts recorded"), Mode->GetRecords().Attempts, 2);
		Test->TestEqual(TEXT("and saved"), UCinderwakeSave::LoadRecords().Attempts, 2);
		Test->TestNotNull(TEXT("the card offers Retry"), ShellButton(PC, TEXT("Retry")));
		Test->TestNotNull(TEXT("and Main menu"), ShellButton(PC, TEXT("Main menu")));
		Next(11);
		return false;
	case 11: // the card waits; Retry fades and resets
		if (!Waited(2.0))
		{
			return false;
		}
		Test->TestTrue(TEXT("still waiting on the card"), ScreenIs<UCinderDeathCard>(PC) && Flow.GetFade() == 0.f);
		if (UCinderButton* Retry = ShellButton(PC, TEXT("Retry")))
		{
			Retry->Press();
		}
		Next(12);
		return false;
	case 12:
		if (!Boss->IsDormant() || Flow.GetStage() != EEncounterStage::Dormant || !ScreenIs<UCinderFightLayer>(PC))
		{
			return Waited(3.0) ? Fail(TEXT("Retry didn't reset")) : false;
		}
		Test->TestEqual(TEXT("your health is back"), Player->GetCombatant()->State.Health.Current, Player->GetCombatant()->State.Health.BaseMax, 0.5f);
		Mode->PressPause();
		Next(13);
		return false;
	case 13: // Quit to menu: the title again
		if (!ScreenIs<UCinderPauseMenu>(PC))
		{
			return Waited(2.0) ? Fail(TEXT("no pause menu")) : false;
		}
		if (UCinderButton* ToMenu = ShellButton(PC, TEXT("Quit to menu")))
		{
			ToMenu->Press();
		}
		Next(14);
		return false;
	default:
		if (Shell.GetStage() != EShellStage::Title || !ScreenIs<UCinderTitleScreen>(PC))
		{
			return Waited(3.0) ? Fail(TEXT("Quit to menu didn't reach the title")) : false;
		}
		Test->TestFalse(TEXT("not paused on the title"), World->IsPaused());
		Test->TestTrue(TEXT("the title shot again"), PC->GetViewTarget() == Mode->GetTitleCamera());
		Test->TestTrue(TEXT("he sleeps"), Boss->IsDormant());
		Test->TestTrue(TEXT("you can't act"), Player->IsInputBlocked());
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeShell, "BossTest.Smoke.Shell", SmokeTestFlags)
bool FSmokeShell::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(false);
	SetSmokeCVar(TEXT("BossTest.SkipTitle"), TEXT("0")); // this one starts on the title
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.f));
	ADD_LATENT_AUTOMATION_COMMAND(FWatchShell(this, MakeShared<FShellWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeLifecycle, "BossTest.Smoke.Lifecycle", SmokeTestFlags)
bool FSmokeLifecycle::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(false);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.f));
	ADD_LATENT_AUTOMATION_COMMAND(FWatchLifecycle(this, MakeShared<FLifeWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FCheckNoTimeouts(this));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

struct FRetryCounts
{
	int32 Actors = 0;
	int32 BossComponents = 0;
	int32 PlayerComponents = 0;
	int32 Particles = 0;
};

struct FRetryWatch
{
	double Start = 0.0;
	double PhaseStart = 0.0;
	int32 Round = 0;
	int32 Phase = 0;
	bool bHaveBaseline = false;
	FRetryCounts Baseline;
};

namespace
{
	FRetryCounts CountRetryThings(UWorld* World, const APlayerCharacter* Player, const ABossCharacter* Boss)
	{
		FRetryCounts C;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			++C.Actors;
		}
		C.BossComponents = Boss->GetComponents().Num();
		C.PlayerComponents = Player->GetComponents().Num();
		for (TObjectIterator<UParticleSystemComponent> It; It; ++It)
		{
			C.Particles += It->GetWorld() == World && IsValid(*It) && It->IsRegistered() ? 1 : 0;
		}
		return C;
	}
}

// Ten attempts that each end differently (a reset with his ring in flight, a reset mid-transformation, your death and
// Retry on its card), then nothing may be left over: actors, components, effects, health, phase, habits.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FWatchRetries, FAutomationTestBase*, Test, TSharedRef<FRetryWatch>, Watch);
bool FWatchRetries::Update()
{
	FRetryWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	ABossTestGameMode* Mode = SmokeMode(World);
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
	if (Now - W.Start > 150.0)
	{
		Test->AddError(FString::Printf(TEXT("ran out of time in round %d, phase %d"), W.Round, W.Phase));
		return true;
	}
	auto Next = [&](int32 Phase) { W.Phase = Phase; W.PhaseStart = Now; };
	const int32 Kind = W.Round % 3;
	switch (W.Phase)
	{
	case 0: // ready: past the intro with his AI off
		if (!SmokeBossReady(Boss))
		{
			return false;
		}
		if (!W.bHaveBaseline)
		{
			W.Baseline = CountRetryThings(World, Player, Boss);
			W.bHaveBaseline = true;
		}
		if (Kind == 0)
		{
			PlaceSmokePlayer(Player, Boss, 750.f, 0.f);
			Boss->ForceAction(6); // Judgment Slam: its ring will be in flight at the reset
		}
		else if (Kind == 1)
		{
			// Straight to 60%: the transformation starts at once with his AI off.
			Boss->SetHealthForTesting(Boss->GetCombatant()->State.Health.Floor + 1.f);
			FCombatHitContext Hit;
			Hit.Damage = 10.f;
			Hit.AttackInstanceId = 910000 + W.Round;
			FHitRegistry Registry;
			Boss->FindComponentByClass<UCombatantComponent>()->ReceiveHit(Hit, Registry, Player);
		}
		else
		{
			FCombatHitContext Lethal;
			Lethal.Damage = 100000.f;
			Lethal.AttackInstanceId = 920000 + W.Round;
			FHitRegistry Registry;
			Player->FindComponentByClass<UCombatantComponent>()->ReceiveHit(Lethal, Registry, Boss);
		}
		Next(1);
		return false;
	case 1: // end the attempt
		if (Kind == 2)
		{
			// Your death: the card waits for Retry, which fades and resets.
			if (Mode->GetEncounter().IsChoiceShown())
			{
				Mode->PressFightAgain();
			}
			if (!Boss->IsDormant() && Mode->GetEncounter().GetStage() != EEncounterStage::Dormant)
			{
				return false;
			}
		}
		else
		{
			if (Now - W.PhaseStart < (Kind == 0 ? 2.2 : 3.0))
			{
				return false;
			}
			if (Kind == 1 && !Boss->IsTransforming())
			{
				Test->AddError(FString::Printf(TEXT("round %d: no transformation to reset"), W.Round));
				return true;
			}
			Mode->ResetEncounter();
		}
		{
			const FCombatantState& B = Boss->GetCombatant()->State;
			const FCombatantState& P = Player->GetCombatant()->State;
			const FString R = FString::Printf(TEXT("round %d: "), W.Round);
			Test->TestEqual(R + TEXT("his health full"), B.Health.Current, B.Health.BaseMax, 0.5f);
			Test->TestEqual(R + TEXT("his floor back"), B.Health.Floor, Boss->PhaseTransitionHealth);
			Test->TestEqual(R + TEXT("phase one"), Boss->GetPhase(), 1);
			Test->TestEqual(R + TEXT("no poise"), B.Poise.Current(), 0.f);
			Test->TestEqual(R + TEXT("no darkening"), Boss->GetDarkenAlpha(), 0.f);
			Test->TestEqual(R + TEXT("no transformation effects"), Boss->GetTransformationEffectCount(), 0);
			Test->TestEqual(R + TEXT("no ring or projectile"), Boss->GetDelivery()->GetLiveCount(), 0);
			Test->TestEqual(R + TEXT("no delivery effects"), Boss->GetDelivery()->GetEffectCount(), 0);
			float Habits = 0.f;
			for (float Score : Boss->GetAnalyzer().GetSnapshot().Scores)
			{
				Habits += Score;
			}
			Test->TestEqual(R + TEXT("he forgot your habits"), Habits, 0.f);
			Test->TestEqual(R + TEXT("your health full"), P.Health.Current, P.Health.BaseMax, 0.5f);
			Test->TestEqual(R + TEXT("no fragments"), P.Health.Fragments, 0);
			Test->TestEqual(R + TEXT("every heal"), Player->GetActions().GetHealCharges(), Player->GetActions().Tuning.HealCharges);
			Test->TestEqual(R + TEXT("full stamina"), Player->GetActions().Stamina.Current, Player->GetActions().Stamina.Max, 0.5f);
			Test->TestFalse(R + TEXT("you can be hurt"), P.bImmune);
		}
		++W.Round;
		Next(W.Round < 10 ? 0 : 2);
		return false;
	default: // after the last round, let fading effects finish, then count again
		if (Now - W.PhaseStart < 4.0)
		{
			return false;
		}
		{
			const FRetryCounts C = CountRetryThings(World, Player, Boss);
			Test->TestEqual(TEXT("no extra actors after ten attempts"), C.Actors, W.Baseline.Actors);
			Test->TestEqual(TEXT("no extra components on him"), C.BossComponents, W.Baseline.BossComponents);
			Test->TestEqual(TEXT("no extra components on you"), C.PlayerComponents, W.Baseline.PlayerComponents);
			Test->TestTrue(FString::Printf(TEXT("no effects left behind (%d now, %d at the start)"), C.Particles, W.Baseline.Particles),
				C.Particles <= W.Baseline.Particles);
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeTenRetries, "BossTest.Smoke.TenRetriesLeakNothing", SmokeTestFlags)
bool FSmokeTenRetries::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.f));
	ADD_LATENT_AUTOMATION_COMMAND(FWatchRetries(this, MakeShared<FRetryWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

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

// After a forced transformation he has phase two's eleven moves: each, forced with you placed in its range, reaches its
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
		Test->TestEqual(TEXT("phase two's eleven moves"), Boss->GetActionCount(), 11);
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
// and every one of phase two's eleven moves comes up, at least one combo plays, and nothing times out. Logs how often he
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
	const double Now = FPlatformTime::Seconds();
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
			: Name.StartsWith(TEXT("DA_SoulStep")) ? TEXT("SoulStep") : FString();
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
	const bool bAll = W.Uses.Num() == 11;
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
	UE_LOG(LogTemp, Display, TEXT("BossTest: phase two moves in %.0f s: %s"), Now - W.FightStart, *Counts);
	for (const TCHAR* Move : { TEXT("SoulCleave"), TEXT("ReapingCross"), TEXT("SoulSiphon"), TEXT("HarvestersPursuit"), TEXT("ExecutionersFinale"), TEXT("SoulMark"),
		TEXT("AerialExecution"), TEXT("SoulEruption"), TEXT("HarvestedSouls"), TEXT("TheHarvest"), TEXT("SoulStep") })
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
	case 8: // a cast stopped before its hit window: the new souls fade, his three stay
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
		Test->TestEqual(TEXT("the cast cut short: back to his three"), Delivery->GetCirclingSouls(), 3);
		Test->TestEqual(TEXT("and the faded ones' balls are gone"), Delivery->GetSoulBalls(), 3);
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
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

// ---- Played live: a player who runs instead of dodging ----

struct FRunnerWatch
{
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
	float RunnerLegSeconds(int32 Leg) { return RunnerLegKind(Leg) == ERunnerLeg::Evade ? 40.f : 30.f; }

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
	const double Now = FPlatformTime::Seconds();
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
		UE_LOG(LogTemp, Display, TEXT("BossTest runner: %s: %d hits in %.0f s (first at %.1f s), chasing %.1f s, mean gap %.1f m, %d souls released"),
			*Name, W.Hits, RunnerLegSeconds(W.Leg), W.FirstHitAt, W.ChaseTime, W.GapSamples > 0 ? W.GapSum / W.GapSamples / 100.f : 0.f,
			Boss->GetDelivery()->GetSoulsReleased() - W.SoulsAtStart);
		UE_LOG(LogTemp, Display, TEXT("BossTest runner:   he started: %s"), *Started);
		UE_LOG(LogTemp, Display, TEXT("BossTest runner:   landed: %s"), *Landed);
		UE_LOG(LogTemp, Display, TEXT("BossTest runner:   his time: %s"), *Time);
		if (Kind == ERunnerLeg::Evade)
		{
			UE_LOG(LogTemp, Display, TEXT("BossTest runner:   hit / ran from it with a fair chance: %s"), *Fair);
			UE_LOG(LogTemp, Display, TEXT("BossTest runner:   each, with your gap at its tell: %s"), *W.FairLog);
			// Running from a swing that presses in doesn't work; running from a planted one does. Only judged on a few samples.
			if (W.PressFair >= 3)
			{
				Test->TestTrue(FString::Printf(TEXT("%s: pressing swings caught the runner %d of %d times"), *Name, W.PressLanded, W.PressFair),
					W.PressLanded >= FMath::CeilToInt(0.7f * W.PressFair));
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
	const double Now = FPlatformTime::Seconds();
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
	UE_LOG(LogTemp, Display, TEXT("BossTest pressure: %d moves in 40 s, median %.2f s between starts, longest string %d"), W.Starts.Num(), Median, W.LongestString);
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

// ---- Step 10c: the controller, rebinding, and the Settings screen ----

namespace
{
	// A key or button pressed and let go in the same frame, straight into the player's input.
	void TapPlayerInput(APlayerController* PC, const FKey& Key)
	{
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Pressed, 1.f));
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Released, 0.f));
	}

	// A stick held at Value this frame; the game reads the sticks every frame, so a held stick is sent every frame.
	void HoldPlayerAxis(APlayerController* PC, const FKey& Axis, float Value)
	{
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(Axis, IE_Axis, Value, 1));
	}

	FString PlayerAttackName(const APlayerCharacter* Player)
	{
		const UAttackDefinition* Current = Player->GetAttacks() ? Player->GetAttacks()->GetCurrent() : nullptr;
		return Current ? Current->GetName() : FString();
	}

	bool PlayerIsFree(const APlayerCharacter* Player)
	{
		return Player->GetActions().GetState() == EPlayerState::Free && PlayerAttackName(Player).IsEmpty();
	}

	struct FPadWatch
	{
		double Start = 0.0;
		double PhaseStart = 0.0;
		int32 Phase = 0;
		FVector From = FVector::ZeroVector;
		float Yaw = 0.f;
		bool bSprinted = false;
	};
}

// The fight on a gamepad, with the default layout: RB a light attack, RT a heavy, B a dodge, LB the guard, X the heal,
// A held with the left stick a sprint, the right stick turns the camera, R3 locks on, Start pauses.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FPadFight, FAutomationTestBase*, Test, TSharedRef<FPadWatch>, Watch);
bool FPadFight::Update()
{
	FPadWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	ABossTestGameMode* Mode = SmokeMode(World);
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!Player || !Boss || !Mode || !PC)
	{
		Test->AddError(TEXT("no player, boss, game mode or controller"));
		return true;
	}
	const double Now = FPlatformTime::Seconds();
	if (W.Start <= 0.0)
	{
		W.Start = W.PhaseStart = Now;
	}
	auto Next = [&](int32 Phase) { W.Phase = Phase; W.PhaseStart = Now; };
	auto Waited = [&](double Seconds) { return Now - W.PhaseStart > Seconds; };
	auto Fail = [&](const TCHAR* What)
	{
		Test->AddError(FString::Printf(TEXT("%s (step %d, player state %d, attack '%s')"), What, W.Phase,
			static_cast<int32>(Player->GetActions().GetState()), *PlayerAttackName(Player)));
		return true;
	};
	if (Now - W.Start > 40.0)
	{
		return Fail(TEXT("ran out of time"));
	}
	switch (W.Phase)
	{
	case 0: // he stands still (his AI off), you 5 m in front of him, facing him
		if (!SmokeBossReady(Boss))
		{
			return false;
		}
		PlaceSmokePlayer(Player, Boss, 500.f, 0.f);
		Player->SetActorRotation((Boss->GetActorLocation() - Player->GetActorLocation()).GetSafeNormal2D().Rotation());
		PC->SetControlRotation(Player->GetActorRotation());
		Next(1);
		return false;
	case 1:
		if (!Waited(0.3) || !PlayerIsFree(Player))
		{
			return false;
		}
		TapPlayerInput(PC, EKeys::Gamepad_RightShoulder);
		Next(2);
		return false;
	case 2: // RB: a light attack
		if (PlayerAttackName(Player) != TEXT("DA_Light1"))
		{
			return Waited(1.5) ? Fail(TEXT("RB didn't start a light attack")) : false;
		}
		Next(3);
		return false;
	case 3:
		if (!PlayerIsFree(Player))
		{
			return Waited(4.0) ? Fail(TEXT("the light attack never ended")) : false;
		}
		TapPlayerInput(PC, EKeys::Gamepad_RightTrigger);
		Next(4);
		return false;
	case 4: // RT: a heavy attack
		if (PlayerAttackName(Player) != TEXT("DA_Heavy"))
		{
			return Waited(1.5) ? Fail(TEXT("RT didn't start a heavy attack")) : false;
		}
		Next(5);
		return false;
	case 5:
		if (!PlayerIsFree(Player))
		{
			return Waited(4.0) ? Fail(TEXT("the heavy attack never ended")) : false;
		}
		TapPlayerInput(PC, EKeys::Gamepad_FaceButton_Right);
		Next(6);
		return false;
	case 6: // B: a dodge
		if (Player->GetActions().GetState() != EPlayerState::Dodging)
		{
			return Waited(1.5) ? Fail(TEXT("B didn't dodge")) : false;
		}
		Next(7);
		return false;
	case 7:
		if (!PlayerIsFree(Player))
		{
			return Waited(3.0) ? Fail(TEXT("the dodge never ended")) : false;
		}
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Gamepad_LeftShoulder, IE_Pressed, 1.f));
		Next(8);
		return false;
	case 8: // LB held: the guard
		if (Player->GetActions().GetState() != EPlayerState::Guard)
		{
			return Waited(1.5) ? Fail(TEXT("LB didn't raise the guard")) : false;
		}
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Gamepad_LeftShoulder, IE_Released, 0.f));
		Next(9);
		return false;
	case 9:
		if (!PlayerIsFree(Player))
		{
			return Waited(3.0) ? Fail(TEXT("the guard never dropped")) : false;
		}
		TapPlayerInput(PC, EKeys::Gamepad_FaceButton_Left);
		Next(10);
		return false;
	case 10: // X: the heal
		if (Player->GetActions().GetState() != EPlayerState::Healing)
		{
			return Waited(1.5) ? Fail(TEXT("X didn't heal")) : false;
		}
		Next(11);
		return false;
	case 11:
		if (!PlayerIsFree(Player))
		{
			return Waited(5.0) ? Fail(TEXT("the heal never ended")) : false;
		}
		W.From = Player->GetActorLocation();
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Gamepad_FaceButton_Bottom, IE_Pressed, 1.f));
		Next(12);
		return false;
	case 12: // A held and the left stick to the right: a sprint, sideways past him
		if (!Waited(1.0))
		{
			HoldPlayerAxis(PC, EKeys::Gamepad_LeftX, 1.f);
			W.bSprinted |= Player->GetActions().IsSprinting();
			return false;
		}
		HoldPlayerAxis(PC, EKeys::Gamepad_LeftX, 0.f);
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Gamepad_FaceButton_Bottom, IE_Released, 0.f));
		{
			const float Moved = FVector::Dist2D(W.From, Player->GetActorLocation());
			Test->TestTrue(FString::Printf(TEXT("the left stick moved you (%.0f cm in a second)"), Moved), Moved > 150.f);
		}
		Test->TestTrue(TEXT("A held while moving sprints"), W.bSprinted);
		W.Yaw = PC->GetControlRotation().Yaw;
		Next(13);
		return false;
	case 13: // the right stick turns the camera
		if (!Waited(0.5))
		{
			HoldPlayerAxis(PC, EKeys::Gamepad_RightX, 1.f);
			return false;
		}
		HoldPlayerAxis(PC, EKeys::Gamepad_RightX, 0.f);
		{
			const float Turned = FMath::Abs(FMath::FindDeltaAngleDegrees(W.Yaw, PC->GetControlRotation().Yaw));
			Test->TestTrue(FString::Printf(TEXT("the right stick turned the camera (%.0f deg in half a second)"), Turned), Turned > 30.f);
		}
		PC->SetControlRotation((Boss->GetActorLocation() - Player->GetActorLocation()).GetSafeNormal2D().Rotation());
		Next(14);
		return false;
	case 14:
		if (!Waited(0.2))
		{
			return false;
		}
		TapPlayerInput(PC, EKeys::Gamepad_RightThumbstick);
		Next(15);
		return false;
	case 15: // R3: locked on
		if (!Player->IsLockedOn())
		{
			return Waited(1.5) ? Fail(TEXT("R3 didn't lock on")) : false;
		}
		TapPlayerInput(PC, EKeys::Gamepad_Special_Right);
		Next(16);
		return false;
	default: // Start: paused
		if (Mode->GetShell().GetStage() != EShellStage::Paused)
		{
			return Waited(1.5) ? Fail(TEXT("Start didn't pause")) : false;
		}
		Mode->PressResume();
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeGamepadFight, "BossTest.Smoke.GamepadFight", SmokeTestFlags)
bool FSmokeGamepadFight::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FPadFight(this, MakeShared<FPadWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

namespace
{
	struct FRebindWatch
	{
		double Start = 0.0;
		double PhaseStart = 0.0;
		int32 Phase = 0;
	};

	// Whether the fight's mapping context maps this key to this action now.
	bool FightMaps(const APlayerController* PC, const UInputAction* Action, const FKey& Key)
	{
		const ABossTestPlayerController* C = Cast<ABossTestPlayerController>(PC);
		const UInputMappingContext* Context = C ? C->GetFightContext() : nullptr;
		if (!Context)
		{
			return false;
		}
		for (const FEnhancedActionKeyMapping& Mapping : Context->GetMappings())
		{
			if (Mapping.Action == Action && Mapping.Key == Key)
			{
				return true;
			}
		}
		return false;
	}
}

// A binding made in the settings works at once and the old key stops: light attack on K, then dodge on Y; and Reset
// brings the defaults back.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FRebindRun, FAutomationTestBase*, Test, TSharedRef<FRebindWatch>, Watch);
bool FRebindRun::Update()
{
	FRebindWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	UCinderSettings* Settings = UCinderSettings::Get();
	if (!Player || !Boss || !PC || !Settings)
	{
		Test->AddError(TEXT("no player, boss, controller or settings"));
		return true;
	}
	const double Now = FPlatformTime::Seconds();
	if (W.Start <= 0.0)
	{
		W.Start = W.PhaseStart = Now;
	}
	auto Next = [&](int32 Phase) { W.Phase = Phase; W.PhaseStart = Now; };
	auto Waited = [&](double Seconds) { return Now - W.PhaseStart > Seconds; };
	auto Fail = [&](const TCHAR* What)
	{
		Settings->ResetControls();
		Test->AddError(FString::Printf(TEXT("%s (step %d)"), What, W.Phase));
		return true;
	};
	if (Now - W.Start > 30.0)
	{
		return Fail(TEXT("ran out of time"));
	}
	const UCinderInputActions& IA = UCinderInputActions::Get();
	switch (W.Phase)
	{
	case 0:
		if (!SmokeBossReady(Boss))
		{
			return false;
		}
		PlaceSmokePlayer(Player, Boss, 500.f, 0.f);
		Test->TestTrue(TEXT("light attack on K"), Settings->Bind(ECinderAction::Light, EBindSlot::Key, EKeys::K));
		Next(1);
		return false;
	case 1:
		if (!Waited(0.3) || !PlayerIsFree(Player))
		{
			return false;
		}
		Test->TestTrue(TEXT("the fight's mappings have K on light"), FightMaps(PC, IA.Light, EKeys::K));
		Test->TestFalse(TEXT("and no longer LMB"), FightMaps(PC, IA.Light, EKeys::LeftMouseButton));
		TapPlayerInput(PC, EKeys::K);
		Next(2);
		return false;
	case 2:
		if (PlayerAttackName(Player) != TEXT("DA_Light1"))
		{
			return Waited(1.5) ? Fail(TEXT("K didn't attack after binding it")) : false;
		}
		Next(3);
		return false;
	case 3:
		if (!PlayerIsFree(Player))
		{
			return Waited(4.0) ? Fail(TEXT("the light attack never ended")) : false;
		}
		TapPlayerInput(PC, EKeys::LeftMouseButton);
		Next(4);
		return false;
	case 4: // LMB is free now: nothing happens
		if (!PlayerAttackName(Player).IsEmpty())
		{
			return Fail(TEXT("LMB still attacked after light moved to K"));
		}
		if (!Waited(0.8))
		{
			return false;
		}
		Test->TestTrue(TEXT("dodge on Y"), Settings->Bind(ECinderAction::Dodge, EBindSlot::Pad, EKeys::Gamepad_FaceButton_Top));
		Next(5);
		return false;
	case 5:
		if (!Waited(0.3))
		{
			return false;
		}
		TapPlayerInput(PC, EKeys::Gamepad_FaceButton_Top);
		Next(6);
		return false;
	case 6:
		if (Player->GetActions().GetState() != EPlayerState::Dodging)
		{
			return Waited(1.5) ? Fail(TEXT("Y didn't dodge after binding it")) : false;
		}
		Next(7);
		return false;
	case 7:
		if (!PlayerIsFree(Player))
		{
			return Waited(3.0) ? Fail(TEXT("the dodge never ended")) : false;
		}
		TapPlayerInput(PC, EKeys::Gamepad_FaceButton_Right);
		Next(8);
		return false;
	case 8: // B is free now
		if (Player->GetActions().GetState() == EPlayerState::Dodging)
		{
			return Fail(TEXT("B still dodged after dodge moved to Y"));
		}
		if (!Waited(0.8))
		{
			return false;
		}
		Settings->ResetControls();
		Next(9);
		return false;
	case 9:
		if (!Waited(0.3))
		{
			return false;
		}
		Test->TestTrue(TEXT("reset: LMB is light again"), FightMaps(PC, IA.Light, EKeys::LeftMouseButton));
		TapPlayerInput(PC, EKeys::LeftMouseButton);
		Next(10);
		return false;
	default:
		if (PlayerAttackName(Player) != TEXT("DA_Light1"))
		{
			return Waited(1.5) ? Fail(TEXT("LMB didn't attack after the reset")) : false;
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeRebind, "BossTest.Smoke.Rebind", SmokeTestFlags)
bool FSmokeRebind::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FRebindRun(this, MakeShared<FRebindWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

namespace
{
	struct FSettingsWatch
	{
		double Start = 0.0;
		double PhaseStart = 0.0;
		int32 Phase = 0;
	};
}

// The Settings screen from the main menu and from the pause menu: RB steps the tabs, Left on a row lowers its value, a
// key bound through the capture lands in its slot, Esc and B cancel a capture, A binds in a pad slot (CommonUI would
// otherwise take it as a click), a pad button can't go in a key slot, the prompts follow the device, Reset controls
// restores them, and Back returns to the menu it came from.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FSettingsRun, FAutomationTestBase*, Test, TSharedRef<FSettingsWatch>, Watch);
bool FSettingsRun::Update()
{
	FSettingsWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	ABossTestGameMode* Mode = SmokeMode(World);
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	UCinderSettings* Settings = UCinderSettings::Get();
	if (!Mode || !PC || !Settings)
	{
		Test->AddError(TEXT("no game mode, controller or settings"));
		return true;
	}
	const double Now = FPlatformTime::Seconds();
	if (W.Start <= 0.0)
	{
		W.Start = W.PhaseStart = Now;
	}
	auto Next = [&](int32 Phase) { W.Phase = Phase; W.PhaseStart = Now; };
	auto Waited = [&](double Seconds) { return Now - W.PhaseStart > Seconds; };
	auto Fail = [&](const TCHAR* What)
	{
		Settings->ResetControls();
		Settings->SetVolume(ECinderVolume::Master, 100);
		Settings->SetVolume(ECinderVolume::Effects, 100);
		const UCommonActivatableWidget* Screen = ShellScreen(PC);
		Test->AddError(FString::Printf(TEXT("%s (step %d, screen %s)"), What, W.Phase, Screen ? *Screen->GetClass()->GetName() : TEXT("none")));
		return true;
	};
	if (Now - W.Start > 60.0)
	{
		return Fail(TEXT("ran out of time"));
	}
	UCinderSettingsScreen* Screen = Cast<UCinderSettingsScreen>(const_cast<UCommonActivatableWidget*>(ShellScreen(PC)));
	UCinderKeyCapture* Capture = Cast<UCinderKeyCapture>(const_cast<UCommonActivatableWidget*>(ShellScreen(PC)));
	const FCinderBindings& Bindings = Settings->GetBindings();
	UCommonInputSubsystem* InputType = UCommonInputSubsystem::Get(PC->GetLocalPlayer());
	switch (W.Phase)
	{
	case 0: // the title, then the main menu
		if (!ScreenIs<UCinderTitleScreen>(PC) || InputModeOf(PC) != ECommonInputMode::Menu)
		{
			return Waited(3.0) ? Fail(TEXT("no title")) : false;
		}
		TapThroughSlate(EKeys::SpaceBar);
		Next(1);
		return false;
	case 1:
		if (!ScreenIs<UCinderMainMenu>(PC))
		{
			return Waited(2.0) ? Fail(TEXT("no main menu")) : false;
		}
		if (UCinderButton* Button = ShellButton(PC, TEXT("Settings")))
		{
			Button->Press();
		}
		Next(2);
		return false;
	case 2: // Settings opens on Graphics
		if (!Screen)
		{
			return Waited(2.0) ? Fail(TEXT("Settings didn't open from the main menu")) : false;
		}
		if (!Waited(0.3))
		{
			return false;
		}
		Test->TestTrue(TEXT("it opens on Graphics"), Screen->GetTab() == ECinderSettingsTab::Graphics);
		for (const TCHAR* Row : { TEXT("Overall quality"), TEXT("Shadows"), TEXT("Lighting"), TEXT("Render resolution"), TEXT("Motion blur") })
		{
			Test->TestNotNull(FString::Printf(TEXT("Graphics has %s"), Row), Screen->FindRow(Row));
		}
		Test->TestTrue(FString::Printf(TEXT("the keyboard's prompts ('%s')"), *Screen->GetPrompts()->GetShownText()),
			Screen->GetPrompts()->GetShownText().Contains(TEXT("Esc Back")) && Screen->GetPrompts()->GetShownText().Contains(TEXT("Arrows Change")));
		TapThroughSlate(EKeys::Gamepad_RightShoulder);
		Next(3);
		return false;
	case 3: // RB: Display
		if (Screen->GetTab() != ECinderSettingsTab::Display)
		{
			return Waited(1.0) ? Fail(TEXT("RB didn't open Display")) : false;
		}
		for (const TCHAR* Row : { TEXT("Resolution"), TEXT("Window mode"), TEXT("Vsync"), TEXT("Frame cap"), TEXT("Brightness") })
		{
			Test->TestNotNull(FString::Printf(TEXT("Display has %s"), Row), Screen->FindRow(Row));
		}
		TapThroughSlate(EKeys::Gamepad_RightShoulder);
		Next(4);
		return false;
	case 4: // RB again: Audio, its first row focused; Left lowers it
		if (Screen->GetTab() != ECinderSettingsTab::Audio)
		{
			return Waited(1.0) ? Fail(TEXT("RB didn't open Audio")) : false;
		}
		if (!Waited(0.3))
		{
			return false;
		}
		TapThroughSlate(EKeys::Left);
		Next(5);
		return false;
	case 5:
		if (Settings->GetVolume(ECinderVolume::Master) != 95)
		{
			return Waited(1.0) ? Fail(TEXT("Left on Master volume didn't lower it")) : false;
		}
		if (UCinderOptionRow* Effects = Screen->FindRow(TEXT("Effects")))
		{
			Effects->Step(-1);
			Test->TestEqual(TEXT("a step on Effects"), Settings->GetVolume(ECinderVolume::Effects), 95);
			Test->TestEqual(TEXT("its row shows it"), Effects->GetValueText().ToString(), FString(TEXT("95")));
		}
		else
		{
			Test->AddError(TEXT("Audio has no Effects row"));
		}
		Settings->SetVolume(ECinderVolume::Master, 100);
		Settings->SetVolume(ECinderVolume::Effects, 100);
		if (InputType)
		{
			InputType->SetCurrentInputType(ECommonInputType::Gamepad);
		}
		Next(6);
		return false;
	case 6: // the prompts follow the device
		if (!Screen->GetPrompts()->IsShowingPad())
		{
			return Waited(1.0) ? Fail(TEXT("the prompts didn't switch to the gamepad")) : false;
		}
		Test->TestTrue(FString::Printf(TEXT("the pad's prompts ('%s')"), *Screen->GetPrompts()->GetShownText()),
			Screen->GetPrompts()->GetShownText().Contains(TEXT("B Back")) && Screen->GetPrompts()->GetShownText().Contains(TEXT("LB RB Tabs")));
		if (InputType)
		{
			InputType->SetCurrentInputType(ECommonInputType::MouseAndKeyboard);
		}
		Screen->ShowTab(ECinderSettingsTab::Controls);
		if (UCinderButton* Slot = Screen->FindSlot(ECinderAction::Light, EBindSlot::AltKey))
		{
			Test->TestEqual(TEXT("light's alternate starts empty"), Slot->GetLabel().ToString(), FString(TEXT("-")));
			Slot->Press();
		}
		Next(7);
		return false;
	case 7: // the capture: K goes in light's alternate slot
		if (!Capture)
		{
			return Waited(2.0) ? Fail(TEXT("a slot didn't open the key capture")) : false;
		}
		if (!Waited(0.3))
		{
			return false;
		}
		TapThroughSlate(EKeys::K);
		Next(8);
		return false;
	case 8:
		if (!Screen)
		{
			return Waited(2.0) ? Fail(TEXT("the capture didn't close on K")) : false;
		}
		Test->TestEqual(TEXT("K is light's alternate"), Bindings.Get(ECinderAction::Light, EBindSlot::AltKey), EKeys::K);
		if (UCinderButton* Slot = Screen->FindSlot(ECinderAction::Light, EBindSlot::AltKey))
		{
			Test->TestEqual(TEXT("and its slot says so"), Slot->GetLabel().ToString(), FString(TEXT("K")));
		}
		if (UCinderButton* Slot = Screen->FindSlot(ECinderAction::Light, EBindSlot::Pad))
		{
			Slot->Press();
		}
		Next(9);
		return false;
	case 9: // Esc cancels a capture
		if (!Capture)
		{
			return Waited(2.0) ? Fail(TEXT("the pad slot didn't open the capture")) : false;
		}
		if (!Waited(0.3))
		{
			return false;
		}
		TapThroughSlate(EKeys::Escape);
		Next(10);
		return false;
	case 10:
		if (!Screen)
		{
			return Waited(2.0) ? Fail(TEXT("Esc didn't cancel the capture")) : false;
		}
		Test->TestEqual(TEXT("light's pad button unchanged"), Bindings.Get(ECinderAction::Light, EBindSlot::Pad), EKeys::Gamepad_RightShoulder);
		if (UCinderButton* Slot = Screen->FindSlot(ECinderAction::Light, EBindSlot::Pad))
		{
			Slot->Press();
		}
		Next(20);
		return false;
	case 20: // A, the button CommonUI treats as "accept", still binds: light on A, sprint takes RB
		if (!Capture)
		{
			return Waited(2.0) ? Fail(TEXT("the pad slot didn't open the capture again")) : false;
		}
		if (!Waited(0.3))
		{
			return false;
		}
		TapThroughSlate(EKeys::Gamepad_FaceButton_Bottom);
		Next(21);
		return false;
	case 21:
		if (!Screen)
		{
			return Waited(2.0) ? Fail(TEXT("A didn't bind in a pad slot")) : false;
		}
		Test->TestEqual(TEXT("A is light's pad button"), Bindings.Get(ECinderAction::Light, EBindSlot::Pad), EKeys::Gamepad_FaceButton_Bottom);
		Test->TestEqual(TEXT("sprint took RB"), Bindings.Get(ECinderAction::Sprint, EBindSlot::Pad), EKeys::Gamepad_RightShoulder);
		if (UCinderButton* Slot = Screen->FindSlot(ECinderAction::Dodge, EBindSlot::Key))
		{
			Slot->Press();
		}
		Next(11);
		return false;
	case 11: // a pad button can't go in a key slot; B cancels it
		if (!Capture)
		{
			return Waited(2.0) ? Fail(TEXT("dodge's key slot didn't open the capture")) : false;
		}
		if (!Waited(0.3))
		{
			return false;
		}
		TapThroughSlate(EKeys::Gamepad_FaceButton_Bottom);
		Test->TestTrue(TEXT("A didn't go in a key slot"), ShellScreen(PC) == Capture);
		Test->TestTrue(FString::Printf(TEXT("and the capture says why ('%s')"), *Capture->GetHint().ToString()), Capture->GetHint().ToString().Contains(TEXT("can't")));
		TapThroughSlate(EKeys::Gamepad_FaceButton_Right);
		Next(12);
		return false;
	case 12:
		if (!Screen)
		{
			return Waited(2.0) ? Fail(TEXT("B didn't cancel a key slot's capture")) : false;
		}
		Test->TestEqual(TEXT("dodge's key unchanged"), Bindings.Get(ECinderAction::Dodge, EBindSlot::Key), EKeys::SpaceBar);
		if (UCinderButton* Reset = Screen->FindButton(TEXT("Reset controls")))
		{
			Reset->Press();
		}
		Test->TestTrue(TEXT("Reset controls: the defaults"), Bindings == FCinderBindings::Defaults());
		PressAtViewport(PC, EKeys::Escape);
		Next(13);
		return false;
	case 13: // Back: the main menu; Play
		if (!ScreenIs<UCinderMainMenu>(PC))
		{
			return Waited(2.0) ? Fail(TEXT("Back didn't return to the main menu")) : false;
		}
		if (UCinderButton* Play = ShellButton(PC, TEXT("Play")))
		{
			Play->Press();
		}
		Next(14);
		return false;
	case 14:
		if (Mode->GetShell().GetStage() != EShellStage::Fight)
		{
			return Waited(4.0) ? Fail(TEXT("Play didn't reach the fight")) : false;
		}
		Mode->PressPause();
		Next(15);
		return false;
	case 15: // Settings from the pause menu
		if (!ScreenIs<UCinderPauseMenu>(PC))
		{
			return Waited(2.0) ? Fail(TEXT("no pause menu")) : false;
		}
		if (UCinderButton* Button = ShellButton(PC, TEXT("Settings")))
		{
			Button->Press();
		}
		Next(16);
		return false;
	case 16:
		if (!Screen)
		{
			return Waited(2.0) ? Fail(TEXT("Settings didn't open from the pause menu")) : false;
		}
		Test->TestTrue(TEXT("the game stays stopped under Settings"), World->IsPaused());
		PressAtViewport(PC, EKeys::Escape);
		Next(17);
		return false;
	default:
		if (!ScreenIs<UCinderPauseMenu>(PC))
		{
			return Waited(2.0) ? Fail(TEXT("Back didn't return to the pause menu")) : false;
		}
		Test->TestTrue(TEXT("still paused"), World->IsPaused());
		Mode->PressResume();
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeSettings, "BossTest.Smoke.Settings", SmokeTestFlags)
bool FSmokeSettings::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(false);
	SetSmokeCVar(TEXT("BossTest.SkipTitle"), TEXT("0"));
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.f));
	ADD_LATENT_AUTOMATION_COMMAND(FSettingsRun(this, MakeShared<FSettingsWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

// ---- Step 10e: the controls card ----

namespace
{
	struct FCardWatch
	{
		double Start = 0.0;
		double PhaseStart = 0.0;
		int32 Phase = 0;
	};
}

// The controls card on a first launch: the first Play opens it over the menu with your own keys (a rebound one shows),
// it switches to the pad's buttons when a pad is used and back, and Back returns to the menu without starting or
// saving anything. OK starts the fight and saves that it was seen. The pause menu's Controls opens it too, and both
// Back and OK return to the pause menu with the game still stopped. After Quit to menu, Play goes straight in.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FControlsCardRun, FAutomationTestBase*, Test, TSharedRef<FCardWatch>, Watch);
bool FControlsCardRun::Update()
{
	FCardWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	ABossTestGameMode* Mode = SmokeMode(World);
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	UCinderSettings* Settings = UCinderSettings::Get();
	if (!Mode || !PC || !Settings)
	{
		Test->AddError(TEXT("no game mode, controller or settings"));
		return true;
	}
	const double Now = FPlatformTime::Seconds();
	if (W.Start <= 0.0)
	{
		W.Start = W.PhaseStart = Now;
	}
	UCommonInputSubsystem* InputType = UCommonInputSubsystem::Get(PC->GetLocalPlayer());
	const FShellFlow& Shell = Mode->GetShell();
	auto Next = [&](int32 Phase) { W.Phase = Phase; W.PhaseStart = Now; };
	auto Waited = [&](double Seconds) { return Now - W.PhaseStart > Seconds; };
	auto Tidy = [&]()
	{
		Settings->ResetControls();
		Settings->SetSeenControls(true);
		if (InputType)
		{
			InputType->SetCurrentInputType(ECommonInputType::MouseAndKeyboard);
		}
	};
	auto Fail = [&](const TCHAR* What)
	{
		Tidy();
		const UCommonActivatableWidget* Screen = ShellScreen(PC);
		Test->AddError(FString::Printf(TEXT("%s (step %d, shell %s, screen %s)"), What, W.Phase, FShellFlow::StageName(Shell.GetStage()),
			Screen ? *Screen->GetClass()->GetName() : TEXT("none")));
		return true;
	};
	auto Press = [PC](const TCHAR* Label)
	{
		UCinderButton* Button = ShellButton(PC, Label);
		if (Button)
		{
			Button->Press();
		}
		return Button != nullptr;
	};
	if (Now - W.Start > 60.0)
	{
		return Fail(TEXT("ran out of time"));
	}
	UCinderControlsCard* Card = Cast<UCinderControlsCard>(const_cast<UCommonActivatableWidget*>(ShellScreen(PC)));
	switch (W.Phase)
	{
	case 0: // the title, then the menu
		if (!ScreenIs<UCinderTitleScreen>(PC) || InputModeOf(PC) != ECommonInputMode::Menu)
		{
			return Waited(3.0) ? Fail(TEXT("no title")) : false;
		}
		TapThroughSlate(EKeys::SpaceBar);
		Next(1);
		return false;
	case 1: // light rebound to K, then Play
		if (!ScreenIs<UCinderMainMenu>(PC))
		{
			return Waited(2.0) ? Fail(TEXT("no main menu")) : false;
		}
		Test->TestTrue(TEXT("light to K"), Settings->Bind(ECinderAction::Light, EBindSlot::Key, EKeys::K));
		if (!Press(TEXT("Play")))
		{
			return Fail(TEXT("no Play button"));
		}
		Next(2);
		return false;
	case 2: // the card over the menu, with your keys
		if (!Card)
		{
			return Waited(2.0) ? Fail(TEXT("the first Play didn't open the controls card")) : false;
		}
		Test->TestTrue(TEXT("still the menu: the fight waits for OK"), Shell.GetStage() == EShellStage::Menu);
		Test->TestTrue(TEXT("opened from Play"), Card->StartsFight());
		Test->TestFalse(TEXT("the keyboard's keys"), Card->IsShowingPad());
		Test->TestEqual(TEXT("move"), Card->GetKeysShown(TEXT("Move")), FString(TEXT("W A S D")));
		Test->TestEqual(TEXT("the rebound light attack"), Card->GetKeysShown(TEXT("Light attack")), FString(TEXT("K")));
		Test->TestEqual(TEXT("heavy's two keys"), Card->GetKeysShown(TEXT("Heavy attack")), FString(TEXT("RMB / F")));
		Test->TestNotNull(TEXT("an OK button"), ShellButton(PC, TEXT("OK")));
		if (InputType)
		{
			InputType->SetCurrentInputType(ECommonInputType::Gamepad);
		}
		Next(3);
		return false;
	case 3: // a pad: its buttons
		if (!Card)
		{
			return Fail(TEXT("the card closed on its own"));
		}
		if (!Card->IsShowingPad())
		{
			return Waited(1.0) ? Fail(TEXT("the card didn't switch to the pad")) : false;
		}
		Test->TestEqual(TEXT("pad move"), Card->GetKeysShown(TEXT("Move")), FString(TEXT("Left stick")));
		Test->TestEqual(TEXT("pad light"), Card->GetKeysShown(TEXT("Light attack")), FString(TEXT("RB")));
		Test->TestEqual(TEXT("pad pause"), Card->GetKeysShown(TEXT("Pause")), FString(TEXT("Start")));
		Test->TestTrue(TEXT("the prompts show the pad too"), Card->GetPrompts() && Card->GetPrompts()->IsShowingPad());
		if (InputType)
		{
			InputType->SetCurrentInputType(ECommonInputType::MouseAndKeyboard);
		}
		Next(4);
		return false;
	case 4: // the keyboard again; Esc closes it
		if (!Card)
		{
			return Fail(TEXT("the card closed on its own"));
		}
		if (Card->IsShowingPad())
		{
			return Waited(1.0) ? Fail(TEXT("the card didn't switch back to the keyboard")) : false;
		}
		Test->TestEqual(TEXT("keyboard light again"), Card->GetKeysShown(TEXT("Light attack")), FString(TEXT("K")));
		PressAtViewport(PC, EKeys::Escape);
		Next(5);
		return false;
	case 5: // back on the menu, nothing started or saved; Play again
		if (!ScreenIs<UCinderMainMenu>(PC))
		{
			return Waited(2.0) ? Fail(TEXT("Esc didn't close the card")) : false;
		}
		Test->TestTrue(TEXT("still the menu after Back"), Shell.GetStage() == EShellStage::Menu);
		Test->TestFalse(TEXT("Back doesn't mark it seen"), Settings->HasSeenControls());
		Press(TEXT("Play"));
		Next(6);
		return false;
	case 6: // the card again; OK
		if (!Card)
		{
			return Waited(2.0) ? Fail(TEXT("Play didn't open the card again")) : false;
		}
		Press(TEXT("OK"));
		Next(7);
		return false;
	case 7: // OK: the fight starts and the card is marked seen
		if (Shell.GetStage() == EShellStage::Menu)
		{
			return Waited(2.0) ? Fail(TEXT("OK didn't start the fight")) : false;
		}
		Test->TestTrue(TEXT("OK marks it seen"), Settings->HasSeenControls());
		if (Shell.GetStage() != EShellStage::Fight)
		{
			return Waited(5.0) ? Fail(TEXT("the fight never began")) : false;
		}
		Mode->PressPause();
		Next(8);
		return false;
	case 8: // Controls from the pause menu
		if (!ScreenIs<UCinderPauseMenu>(PC) || InputModeOf(PC) != ECommonInputMode::Menu)
		{
			return Waited(2.0) ? Fail(TEXT("no pause menu")) : false;
		}
		if (!Press(TEXT("Controls")))
		{
			return Fail(TEXT("the pause menu has no Controls"));
		}
		Next(9);
		return false;
	case 9: // the card over the stopped game; Esc
		if (!Card)
		{
			return Waited(2.0) ? Fail(TEXT("Controls didn't open the card")) : false;
		}
		Test->TestFalse(TEXT("from the pause menu it starts nothing"), Card->StartsFight());
		Test->TestTrue(TEXT("the game stays stopped under the card"), World->IsPaused());
		Test->TestEqual(TEXT("still your keys"), Card->GetKeysShown(TEXT("Light attack")), FString(TEXT("K")));
		PressAtViewport(PC, EKeys::Escape);
		Next(10);
		return false;
	case 10: // the pause menu; Controls again, OK this time
		if (!ScreenIs<UCinderPauseMenu>(PC))
		{
			return Waited(2.0) ? Fail(TEXT("Esc didn't return to the pause menu")) : false;
		}
		Test->TestTrue(TEXT("still paused after Back"), World->IsPaused() && Shell.GetStage() == EShellStage::Paused);
		Press(TEXT("Controls"));
		Next(11);
		return false;
	case 11:
		if (!Card)
		{
			return Waited(2.0) ? Fail(TEXT("Controls didn't open the card again")) : false;
		}
		Press(TEXT("OK"));
		Next(12);
		return false;
	case 12: // OK from the pause menu: back to it, still paused; Quit to menu
		if (!ScreenIs<UCinderPauseMenu>(PC))
		{
			return Waited(2.0) ? Fail(TEXT("OK didn't return to the pause menu")) : false;
		}
		Test->TestTrue(TEXT("still paused after OK"), World->IsPaused() && Shell.GetStage() == EShellStage::Paused);
		Press(TEXT("Quit to menu"));
		Next(13);
		return false;
	case 13: // the title; the key waits for it to have the focus (the menus were already in Menu mode from the pause)
		if (!ScreenIs<UCinderTitleScreen>(PC) || !ShellScreen(PC)->HasKeyboardFocus())
		{
			return Waited(3.0) ? Fail(TEXT("Quit to menu didn't reach the title")) : false;
		}
		TapThroughSlate(EKeys::SpaceBar);
		Next(14);
		return false;
	case 14:
		if (!ScreenIs<UCinderMainMenu>(PC))
		{
			return Waited(2.0) ? Fail(TEXT("no main menu the second time")) : false;
		}
		Press(TEXT("Play"));
		Next(15);
		return false;
	default: // seen: Play goes straight in
		if (Card)
		{
			return Fail(TEXT("the card opened again after OK"));
		}
		if (Shell.GetStage() == EShellStage::Menu)
		{
			return Waited(2.0) ? Fail(TEXT("Play didn't start")) : false;
		}
		Tidy();
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeControlsCard, "BossTest.Smoke.ControlsCard", SmokeTestFlags)
bool FSmokeControlsCard::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(false);
	SetSmokeCVar(TEXT("BossTest.SkipTitle"), TEXT("0"));
	if (UCinderSettings* Settings = UCinderSettings::Get())
	{
		Settings->SetSeenControls(false); // as on a first launch
	}
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.f));
	ADD_LATENT_AUTOMATION_COMMAND(FControlsCardRun(this, MakeShared<FCardWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

struct FSoundWatch
{
	double Start = 0.0;
	int32 Phase = 0;
	float Clock = 0.f;
	float Dt = 1.f / 60.f;
	int32 StepsBefore = 0;
	int32 StepsStanding = 0;
	int32 StepsRunning = 0;
	int32 SwingsBefore = 0;
	bool bSwingEarly = false;
	bool bSawWindup = false;
	bool bSawActive = false;
};

// Step 10d: with test sounds in the slots, a light attack plays its swing once, as its hit window opens and not before;
// a dodge plays its whoosh; running plants steps and standing doesn't.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FSoundsFollowActions, FAutomationTestBase*, Test, TSharedRef<FSoundWatch>, Watch);
bool FSoundsFollowActions::Update()
{
	FSoundWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!Player || !Boss || !PC)
	{
		Test->AddError(TEXT("no player, boss or controller"));
		return true;
	}
	auto Finish = [PC]()
	{
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::W, IE_Released, 0.f));
		FApp::SetUseFixedTimeStep(false);
	};
	const double Now = FPlatformTime::Seconds();
	if (W.Start <= 0.0)
	{
		W.Start = Now;
	}
	if (Now - W.Start > 40.0)
	{
		Finish();
		Test->AddError(FString::Printf(TEXT("ran out of time in phase %d"), W.Phase));
		return true;
	}
	UAttackComponent* Attacks = Player->GetAttacks();
	const FPlayerActions& A = Player->GetActions();
	W.Clock += W.Dt;
	switch (W.Phase)
	{
	case 0:
	{
		if (!SmokeBossReady(Boss))
		{
			return false;
		}
		// A sound object with nothing in it: the game picks and counts it, and no audio plays in the test.
		USoundWave* TestSound = NewObject<USoundWave>(GetTransientPackage());
		Player->WeaponSounds.Swing = { TestSound };
		Attacks->SetWeaponSounds(Player->WeaponSounds);
		Player->MoveSounds.Dodge = { TestSound };
		Player->MoveSounds.Footstep = { TestSound };
		PlaceSmokePlayer(Player, Boss, 700.f, 90.f);
		PC->SetControlRotation(Player->GetActorRotation());
		FApp::SetUseFixedTimeStep(true);
		FApp::SetFixedDeltaTime(W.Dt);
		W.StepsBefore = Player->GetStepsTaken();
		W.Clock = 0.f;
		W.Phase = 1;
		return false;
	}
	case 1: // standing still
		if (W.Clock < 0.6f)
		{
			return false;
		}
		W.StepsStanding = Player->GetStepsTaken() - W.StepsBefore;
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::W, IE_Pressed, 1.f));
		W.Phase = 2;
		return false;
	case 2: // up to speed
		if (Player->GetVelocity().Size2D() < 300.f)
		{
			return false;
		}
		W.StepsBefore = Player->GetStepsTaken();
		W.Clock = 0.f;
		W.Phase = 3;
		return false;
	case 3: // a second and a half of running
		if (W.Clock < 1.5f)
		{
			return false;
		}
		W.StepsRunning = Player->GetStepsTaken() - W.StepsBefore;
		// Still running: the dodge comes out of the run.
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::SpaceBar, IE_Pressed, 1.f));
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::SpaceBar, IE_Released, 0.f));
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::W, IE_Released, 0.f));
		W.Phase = 4;
		return false;
	case 4: // the dodge, then free again
		if (A.GetState() != EPlayerState::Free || Player->GetVelocity().Size2D() > 10.f)
		{
			return false;
		}
		W.SwingsBefore = Attacks->GetSwingsPlayed();
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftMouseButton, IE_Pressed, 1.f));
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftMouseButton, IE_Released, 0.f));
		W.Phase = 5;
		return false;
	case 5: // the light attack: no swing sound in the windup, one as the hit window opens
		if (Attacks->IsAttacking())
		{
			const bool bWindup = Attacks->GetSample().Phase < EAttackPhase::Active;
			W.bSawWindup |= bWindup;
			W.bSawActive |= !bWindup;
			W.bSwingEarly |= bWindup && Attacks->GetSwingsPlayed() != W.SwingsBefore;
			return false;
		}
		if (!W.bSawActive)
		{
			return false; // not started yet
		}
		Finish();
		Test->TestEqual(TEXT("standing still plants no steps"), W.StepsStanding, 0);
		const FVector2D Feet = Player->GetFootHeightRange();
		UE_LOG(LogTemp, Display, TEXT("BossTest: footsteps: %d in 1.5 s of running; feet %.1f to %.1f cm over the floor"), W.StepsRunning, Feet.X, Feet.Y);
		Test->TestTrue(FString::Printf(TEXT("running plants steps (%d in 1.5 s; his feet ranged %.1f to %.1f cm over the floor)"),
			W.StepsRunning, Feet.X, Feet.Y), W.StepsRunning >= 3);
		Test->TestEqual(TEXT("one whoosh for the dodge"), Player->GetDodgeSoundsPlayed(), 1);
		Test->TestTrue(TEXT("the attack's windup was seen"), W.bSawWindup);
		Test->TestFalse(TEXT("no swing sound before the hit window"), W.bSwingEarly);
		Test->TestEqual(TEXT("one swing sound for the attack"), Attacks->GetSwingsPlayed() - W.SwingsBefore, 1);
		return true;
	}
	return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeSoundsFollowActions, "BossTest.Smoke.SoundsFollowActions", SmokeTestFlags)
bool FSmokeSoundsFollowActions::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FSoundsFollowActions(this, MakeShared<FSoundWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}


#endif
