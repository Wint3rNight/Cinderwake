// Smoke tests of the controls, played live: the fight on a gamepad, rebinding, the Settings screen, the controls
// card and the sounds following the actions.

#include "Tests/SmokeHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

using namespace BossTestSmoke;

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
		UE_LOG(LogBossTest, Display, TEXT("BossTest: footsteps: %d in 1.5 s of running; feet %.1f to %.1f cm over the floor"), W.StepsRunning, Feet.X, Feet.Y);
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
