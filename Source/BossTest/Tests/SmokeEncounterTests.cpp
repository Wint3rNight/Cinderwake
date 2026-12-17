// Smoke tests of the encounter and the game shell, played live: the title and menus, the lifecycle from dormant to
// victory, and ten retries leaving nothing behind.

#include "Tests/SmokeHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

using namespace BossTestSmoke;

// ---- Played live: the encounter from start to finish ----

namespace
{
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
	bool bCheckedKneel = false;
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
	case 0: // dormant while you stay at the entrance: kneeling in plain sight, solid, nothing hurts him
		if (!Boss->IsDormant() || Flow.GetStage() != EEncounterStage::Dormant)
		{
			Test->AddError(TEXT("he should start dormant"));
			return true;
		}
		if (Now - W.PhaseStart >= 0.5 && !W.bCheckedKneel)
		{
			W.bCheckedKneel = true;
			Test->TestTrue(TEXT("he's there from the start, kneeling"), Boss->IsKneeling());
			Test->TestTrue(TEXT("solid, and nothing hurts him yet"), Boss->GetActorEnableCollision() && Boss->GetCombatant()->State.bImmune);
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
		Test->TestEqual(TEXT("his health stopped at the floor; the rest of the heavy was thrown away"), Health.Current, Boss->PhaseTransitionHealth(), 0.5f);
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
		Test->TestEqual(TEXT("his health carried over"), Health.Current, Boss->PhaseTransitionHealth(), 0.5f);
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
		Test->TestEqual(TEXT("the floor is back"), Health.Floor, Boss->PhaseTransitionHealth());
		Test->TestEqual(TEXT("phase one"), Boss->GetPhase(), 1);
		Test->TestEqual(TEXT("phase one's glide"), Boss->GetLiveGlideSpeed(), W.PhaseOneGlide);
		Test->TestEqual(TEXT("no darkening"), Boss->GetDarkenAlpha(), 0.f);
		Test->TestEqual(TEXT("no transformation effects"), Boss->GetTransformationEffectCount(), 0);
		Test->TestTrue(TEXT("kneeling again until you come close"), !Boss->IsHidden() && Boss->IsDormant());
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
			Test->TestEqual(R + TEXT("his floor back"), B.Health.Floor, Boss->PhaseTransitionHealth());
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
			Test->TestTrue(R + TEXT("but not that you've met Judgment Slam (round 0's move), so his strings can use it"), Boss->GetDirector().HasSeen(6));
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

#endif
