// The settings' rules: the bindings (the defaults, what each slot holds, the swap), the values the Settings screen
// offers, our settings through a config file and back, and the controls card's lines.
#include "Misc/AutomationTest.h"
#include "HAL/FileManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"
#include "Settings/CinderBindings.h"
#include "Settings/CinderSettings.h"
#include "UI/CinderControlsCard.h"
#include "Scalability.h"
#include "HAL/IConsoleManager.h"
#include "Tests/AutomationCommon.h"
#if WITH_EDITOR
#include "Tests/AutomationEditorCommon.h"
#endif
#include "UnrealClient.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr EAutomationTestFlags SettingsTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSettingsBindingsTest, "BossTest.UI.Bindings", SettingsTestFlags)
bool FSettingsBindingsTest::RunTest(const FString& Parameters)
{
	const FCinderBindings Defaults = FCinderBindings::Defaults();
	TestTrue(TEXT("the defaults put no key in two places"), Defaults.IsValid());

	// The keyboard keeps the old layout; the pad has the souls layout.
	TestEqual(TEXT("light: LMB"), Defaults.Get(ECinderAction::Light, EBindSlot::Key), EKeys::LeftMouseButton);
	TestEqual(TEXT("heavy: RMB or F"), Defaults.Get(ECinderAction::Heavy, EBindSlot::AltKey), EKeys::F);
	TestEqual(TEXT("guard: Q or mouse 4"), Defaults.Get(ECinderAction::Guard, EBindSlot::AltKey), EKeys::ThumbMouseButton);
	TestEqual(TEXT("lock on: Tab or MMB"), Defaults.Get(ECinderAction::LockOn, EBindSlot::AltKey), EKeys::MiddleMouseButton);
	TestEqual(TEXT("light on RB"), Defaults.Get(ECinderAction::Light, EBindSlot::Pad), EKeys::Gamepad_RightShoulder);
	TestEqual(TEXT("heavy on RT"), Defaults.Get(ECinderAction::Heavy, EBindSlot::Pad), EKeys::Gamepad_RightTrigger);
	TestEqual(TEXT("guard on LB"), Defaults.Get(ECinderAction::Guard, EBindSlot::Pad), EKeys::Gamepad_LeftShoulder);
	TestEqual(TEXT("dodge on B"), Defaults.Get(ECinderAction::Dodge, EBindSlot::Pad), EKeys::Gamepad_FaceButton_Right);
	TestEqual(TEXT("sprint on A"), Defaults.Get(ECinderAction::Sprint, EBindSlot::Pad), EKeys::Gamepad_FaceButton_Bottom);
	TestEqual(TEXT("heal on X"), Defaults.Get(ECinderAction::Heal, EBindSlot::Pad), EKeys::Gamepad_FaceButton_Left);
	TestEqual(TEXT("lock on R3"), Defaults.Get(ECinderAction::LockOn, EBindSlot::Pad), EKeys::Gamepad_RightThumbstick);
	for (int32 A = 0; A < FCinderBindings::NumActions; ++A)
	{
		const ECinderAction Action = static_cast<ECinderAction>(A);
		TestTrue(FString::Printf(TEXT("%s has a key"), FCinderBindings::ActionName(Action)), Defaults.Get(Action, EBindSlot::Key).IsValid());
		TestEqual(FString::Printf(TEXT("%s has a pad button unless it's a move"), FCinderBindings::ActionName(Action)),
			Defaults.Get(Action, EBindSlot::Pad).IsValid(), FCinderBindings::HasPadSlot(Action));
	}

	// What a slot can hold.
	TestFalse(TEXT("never Esc"), FCinderBindings::CanHold(EBindSlot::Key, EKeys::Escape));
	TestFalse(TEXT("never the console key"), FCinderBindings::CanHold(EBindSlot::Key, EKeys::Tilde));
	TestFalse(TEXT("never Start"), FCinderBindings::CanHold(EBindSlot::Pad, EKeys::Gamepad_Special_Right));
	TestFalse(TEXT("never the wheel"), FCinderBindings::CanHold(EBindSlot::Key, EKeys::MouseScrollUp));
	TestFalse(TEXT("never the mouse's movement"), FCinderBindings::CanHold(EBindSlot::Key, EKeys::Mouse2D));
	TestFalse(TEXT("never a stick"), FCinderBindings::CanHold(EBindSlot::Pad, EKeys::Gamepad_Left2D));
	TestFalse(TEXT("never a stick's direction"), FCinderBindings::CanHold(EBindSlot::Pad, EKeys::Gamepad_LeftStick_Up));
	TestTrue(TEXT("a key in a key slot"), FCinderBindings::CanHold(EBindSlot::AltKey, EKeys::K));
	TestTrue(TEXT("a mouse button in a key slot"), FCinderBindings::CanHold(EBindSlot::Key, EKeys::ThumbMouseButton2));
	TestFalse(TEXT("no pad button in a key slot"), FCinderBindings::CanHold(EBindSlot::Key, EKeys::Gamepad_FaceButton_Bottom));
	TestFalse(TEXT("no key in the pad slot"), FCinderBindings::CanHold(EBindSlot::Pad, EKeys::K));
	TestTrue(TEXT("a trigger in the pad slot"), FCinderBindings::CanHold(EBindSlot::Pad, EKeys::Gamepad_LeftTrigger));
	TestTrue(TEXT("the D-pad in the pad slot"), FCinderBindings::CanHold(EBindSlot::Pad, EKeys::Gamepad_DPad_Down));

	// A free key just moves in.
	FCinderBindings B = Defaults;
	TestTrue(TEXT("light to K"), B.Bind(ECinderAction::Light, EBindSlot::Key, EKeys::K));
	TestEqual(TEXT("light is K"), B.Get(ECinderAction::Light, EBindSlot::Key), EKeys::K);
	// A taken key swaps: dodge gets light's old key.
	TestTrue(TEXT("light to Space"), B.Bind(ECinderAction::Light, EBindSlot::Key, EKeys::SpaceBar));
	TestEqual(TEXT("light is Space"), B.Get(ECinderAction::Light, EBindSlot::Key), EKeys::SpaceBar);
	TestEqual(TEXT("dodge took K"), B.Get(ECinderAction::Dodge, EBindSlot::Key), EKeys::K);
	// Within one action the two key slots swap too.
	TestTrue(TEXT("heavy's key to F"), B.Bind(ECinderAction::Heavy, EBindSlot::Key, EKeys::F));
	TestEqual(TEXT("heavy's key is F"), B.Get(ECinderAction::Heavy, EBindSlot::Key), EKeys::F);
	TestEqual(TEXT("heavy's alternate is RMB"), B.Get(ECinderAction::Heavy, EBindSlot::AltKey), EKeys::RightMouseButton);
	// A key slot can take a key from a move direction.
	TestTrue(TEXT("heal to W"), B.Bind(ECinderAction::Heal, EBindSlot::Key, EKeys::W));
	TestEqual(TEXT("forward took E"), B.Get(ECinderAction::MoveForward, EBindSlot::Key), EKeys::E);
	// The pad swaps among pad slots only.
	TestTrue(TEXT("light to B"), B.Bind(ECinderAction::Light, EBindSlot::Pad, EKeys::Gamepad_FaceButton_Right));
	TestEqual(TEXT("dodge took RB"), B.Get(ECinderAction::Dodge, EBindSlot::Pad), EKeys::Gamepad_RightShoulder);
	// The same key again changes nothing.
	const FCinderBindings Before = B;
	TestTrue(TEXT("light to B again"), B.Bind(ECinderAction::Light, EBindSlot::Pad, EKeys::Gamepad_FaceButton_Right));
	TestTrue(TEXT("nothing moved"), B == Before);
	// Refused, and nothing changes.
	TestFalse(TEXT("no key in a pad slot"), B.Bind(ECinderAction::Light, EBindSlot::Pad, EKeys::K));
	TestFalse(TEXT("no pad slot on a move"), B.Bind(ECinderAction::MoveForward, EBindSlot::Pad, EKeys::Gamepad_FaceButton_Top));
	TestFalse(TEXT("no Esc"), B.Bind(ECinderAction::Light, EBindSlot::Key, EKeys::Escape));
	TestTrue(TEXT("refusals changed nothing"), B == Before);
	TestTrue(TEXT("still no key in two places"), B.IsValid());

	// Through text and back, as the settings file holds them.
	FCinderBindings Read = Defaults;
	for (int32 A = 0; A < FCinderBindings::NumActions; ++A)
	{
		TestTrue(TEXT("a line reads"), Read.FromLine(B.ToLine(static_cast<ECinderAction>(A))));
	}
	TestTrue(TEXT("the same bindings back"), Read == B);
	TestEqual(TEXT("an action as a line"), Defaults.ToLine(ECinderAction::Light), FString(TEXT("Light=LeftMouseButton,None,Gamepad_RightShoulder")));
	TestFalse(TEXT("an unknown action doesn't read"), Read.FromLine(TEXT("Jump=SpaceBar,None,None")));
	FCinderBindings Partial = Defaults;
	TestTrue(TEXT("a line with a bad key reads"), Partial.FromLine(TEXT("Dodge=Escape,K,Gamepad_FaceButton_Top")));
	TestEqual(TEXT("the bad key leaves its slot"), Partial.Get(ECinderAction::Dodge, EBindSlot::Key), EKeys::SpaceBar);
	TestEqual(TEXT("the good ones go in"), Partial.Get(ECinderAction::Dodge, EBindSlot::AltKey), EKeys::K);
	TestEqual(TEXT("and the pad's"), Partial.Get(ECinderAction::Dodge, EBindSlot::Pad), EKeys::Gamepad_FaceButton_Top);

	// The names the prompts show.
	TestEqual(TEXT("LMB"), CinderKeyLabel(EKeys::LeftMouseButton).ToString(), FString(TEXT("LMB")));
	TestEqual(TEXT("A"), CinderKeyLabel(EKeys::Gamepad_FaceButton_Bottom).ToString(), FString(TEXT("A")));
	TestEqual(TEXT("RT"), CinderKeyLabel(EKeys::Gamepad_RightTrigger).ToString(), FString(TEXT("RT")));
	TestEqual(TEXT("Space"), CinderKeyLabel(EKeys::SpaceBar).ToString(), FString(TEXT("Space")));
	TestEqual(TEXT("an empty slot"), CinderKeyLabel(FKey()).ToString(), FString(TEXT("-")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSettingsOptionsTest, "BossTest.UI.SettingsOptions", SettingsTestFlags)
bool FSettingsOptionsTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("brightness 50 is the engine's 2.2"), CinderOptions::GammaFromBrightness(50), 2.2f, 0.001f);
	TestEqual(TEXT("brightness 0 is 1.7"), CinderOptions::GammaFromBrightness(0), 1.7f, 0.001f);
	TestEqual(TEXT("brightness 100 is 2.7"), CinderOptions::GammaFromBrightness(100), 2.7f, 0.001f);
	TestEqual(TEXT("past 100 stays 2.7"), CinderOptions::GammaFromBrightness(150), 2.7f, 0.001f);
	TestEqual(TEXT("the frame caps"), CinderOptions::FrameCaps(), TArray<int32>{ 30, 60, 120, 144, 0 });
	TestEqual(TEXT("Low"), CinderOptions::QualityName(0).ToString(), FString(TEXT("Low")));
	TestEqual(TEXT("Epic"), CinderOptions::QualityName(3).ToString(), FString(TEXT("Epic")));
	TestEqual(TEXT("Custom"), CinderOptions::QualityName(INDEX_NONE).ToString(), FString(TEXT("Custom")));

	// Sensitivity stays on the slider's stops.
	UCinderSettings* S = NewObject<UCinderSettings>(GetTransientPackage());
	S->SetMouseSensitivity(9.f);
	TestEqual(TEXT("sensitivity tops out at 3"), S->GetMouseSensitivity(), 3.f, 0.001f);
	S->SetMouseSensitivity(0.f);
	TestEqual(TEXT("and bottoms out at 0.1"), S->GetMouseSensitivity(), 0.1f, 0.001f);
	S->SetStickSensitivity(1.26f);
	TestEqual(TEXT("and lands on a tenth"), S->GetStickSensitivity(), 1.3f, 0.001f);
	S->SetVolume(ECinderVolume::Music, 140);
	TestEqual(TEXT("a volume tops out at 100"), S->GetVolume(ECinderVolume::Music), 100);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSettingsSavedTest, "BossTest.UI.SettingsSaved", SettingsTestFlags)
bool FSettingsSavedTest::RunTest(const FString& Parameters)
{
	const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("CinderSettingsTest.ini"));
	IFileManager::Get().Delete(*File);

	// These objects aren't the game's settings, so changing them changes nothing on screen. A new object copies whatever
	// this machine's settings file holds, so it starts from the defaults, the way a first-time player's would.
	UCinderSettings* Saved = NewObject<UCinderSettings>(GetTransientPackage());
	Saved->SetToDefaults();
	Saved->SetBrightness(70);
	Saved->SetMotionBlur(false);
	Saved->SetVolume(ECinderVolume::Master, 55);
	Saved->SetVolume(ECinderVolume::Effects, 20);
	Saved->SetSeenControls(true);
	TestFalse(TEXT("no finishing blow landed yet: its prompt shows"), Saved->HasLandedFinisher());
	Saved->SetLandedFinisher(true);
	Saved->SetMouseSensitivity(1.7f);
	Saved->SetStickSensitivity(0.6f);
	Saved->SetInvertY(true);
	Saved->SetScreenShake(false);
	TestTrue(TEXT("light to K"), Saved->Bind(ECinderAction::Light, EBindSlot::Key, EKeys::K));
	TestTrue(TEXT("dodge to A"), Saved->Bind(ECinderAction::Dodge, EBindSlot::Pad, EKeys::Gamepad_FaceButton_Bottom));
	Saved->SaveOursTo(File);

	UCinderSettings* Loaded = NewObject<UCinderSettings>(GetTransientPackage());
	Loaded->LoadOursFrom(File);
	TestEqual(TEXT("brightness"), Loaded->GetBrightness(), 70);
	TestFalse(TEXT("motion blur"), Loaded->IsMotionBlurOn());
	TestEqual(TEXT("master volume"), Loaded->GetVolume(ECinderVolume::Master), 55);
	TestEqual(TEXT("effects volume"), Loaded->GetVolume(ECinderVolume::Effects), 20);
	TestTrue(TEXT("the controls card was seen"), Loaded->HasSeenControls());
	TestTrue(TEXT("a finishing blow was landed, so its prompt stays away"), Loaded->HasLandedFinisher());
	TestEqual(TEXT("mouse sensitivity"), Loaded->GetMouseSensitivity(), 1.7f, 0.001f);
	TestEqual(TEXT("stick sensitivity"), Loaded->GetStickSensitivity(), 0.6f, 0.001f);
	TestTrue(TEXT("invert"), Loaded->IsInvertY());
	TestFalse(TEXT("screen shake"), Loaded->IsScreenShakeOn());
	TestTrue(TEXT("the bindings"), Loaded->GetBindings() == Saved->GetBindings());
	TestEqual(TEXT("sprint took dodge's B"), Loaded->GetBindings().Get(ECinderAction::Sprint, EBindSlot::Pad), EKeys::Gamepad_FaceButton_Right);

	// A file with a key in two places (edited by hand) falls back to the default bindings.
	const FString Section = UCinderSettings::StaticClass()->GetPathName();
	const TArray<FString> TwoPlaces = { FString(TEXT("Light=K,None,None")), FString(TEXT("Dodge=K,None,None")) };
	GConfig->SetArray(*Section, TEXT("BindingLines"), TwoPlaces, File);
	UCinderSettings* Broken = NewObject<UCinderSettings>(GetTransientPackage());
	Broken->LoadOursFrom(File);
	TestTrue(TEXT("a broken file gives the defaults"), Broken->GetBindings() == FCinderBindings::Defaults());

	// Reset puts the bindings and the camera back.
	Loaded->ResetControls();
	TestTrue(TEXT("reset: the default bindings"), Loaded->GetBindings() == FCinderBindings::Defaults());
	TestEqual(TEXT("reset: sensitivity 1"), Loaded->GetMouseSensitivity(), 1.f, 0.001f);
	TestFalse(TEXT("reset: no invert"), Loaded->IsInvertY());
	TestTrue(TEXT("reset: shake on"), Loaded->IsScreenShakeOn());
	TestTrue(TEXT("reset: the controls card stays seen"), Loaded->HasSeenControls());

	GConfig->UnloadFile(File);
	IFileManager::Get().Delete(*File);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlsCardLinesTest, "BossTest.UI.ControlsCardLines", SettingsTestFlags)
bool FControlsCardLinesTest::RunTest(const FString& Parameters)
{
	auto KeysOn = [](const TArray<FCinderControlLine>& Lines, const TCHAR* What)
	{
		const FCinderControlLine* Found = Lines.FindByPredicate([What](const FCinderControlLine& L) { return L.What.ToString() == What; });
		return Found ? Found->Keys.ToString() : FString(TEXT("(no line)"));
	};
	auto HintOn = [](const TArray<FCinderControlLine>& Lines, const TCHAR* What)
	{
		const FCinderControlLine* Found = Lines.FindByPredicate([What](const FCinderControlLine& L) { return L.What.ToString() == What; });
		return Found ? Found->Hint.ToString() : FString();
	};

	// The default keyboard: both keys where an action has two.
	FCinderBindings Bindings = FCinderBindings::Defaults();
	TArray<FCinderControlLine> Keyboard = CinderControlLines(Bindings, false);
	TestEqual(TEXT("ten lines"), Keyboard.Num(), 10);
	TestEqual(TEXT("move"), KeysOn(Keyboard, TEXT("Move")), FString(TEXT("W A S D")));
	TestEqual(TEXT("camera"), KeysOn(Keyboard, TEXT("Camera")), FString(TEXT("Mouse")));
	TestEqual(TEXT("light"), KeysOn(Keyboard, TEXT("Light attack")), FString(TEXT("LMB")));
	TestEqual(TEXT("heavy: both keys"), KeysOn(Keyboard, TEXT("Heavy attack")), FString(TEXT("RMB / F")));
	TestEqual(TEXT("guard: both keys"), KeysOn(Keyboard, TEXT("Guard")), FString(TEXT("Q / Mouse 4")));
	TestEqual(TEXT("dodge"), KeysOn(Keyboard, TEXT("Dodge")), FString(TEXT("Space")));
	TestEqual(TEXT("sprint"), KeysOn(Keyboard, TEXT("Sprint")), FString(TEXT("Left Shift")));
	TestEqual(TEXT("heal"), KeysOn(Keyboard, TEXT("Heal")), FString(TEXT("E")));
	TestEqual(TEXT("lock on"), KeysOn(Keyboard, TEXT("Lock on")), FString(TEXT("Tab / MMB")));
	TestEqual(TEXT("pause"), KeysOn(Keyboard, TEXT("Pause")), FString(TEXT("Esc")));
	TestFalse(TEXT("the heavy says it charges"), HintOn(Keyboard, TEXT("Heavy attack")).IsEmpty());
	TestFalse(TEXT("guard explains the perfect guard"), HintOn(Keyboard, TEXT("Guard")).IsEmpty());
	TestFalse(TEXT("sprint says hold"), HintOn(Keyboard, TEXT("Sprint")).IsEmpty());

	// The default pad: the souls layout.
	const TArray<FCinderControlLine> Pad = CinderControlLines(Bindings, true);
	TestEqual(TEXT("pad move"), KeysOn(Pad, TEXT("Move")), FString(TEXT("Left stick")));
	TestEqual(TEXT("pad camera"), KeysOn(Pad, TEXT("Camera")), FString(TEXT("Right stick")));
	TestEqual(TEXT("pad light"), KeysOn(Pad, TEXT("Light attack")), FString(TEXT("RB")));
	TestEqual(TEXT("pad heavy"), KeysOn(Pad, TEXT("Heavy attack")), FString(TEXT("RT")));
	TestEqual(TEXT("pad guard"), KeysOn(Pad, TEXT("Guard")), FString(TEXT("LB")));
	TestEqual(TEXT("pad dodge"), KeysOn(Pad, TEXT("Dodge")), FString(TEXT("B")));
	TestEqual(TEXT("pad sprint"), KeysOn(Pad, TEXT("Sprint")), FString(TEXT("A")));
	TestEqual(TEXT("pad heal"), KeysOn(Pad, TEXT("Heal")), FString(TEXT("X")));
	TestEqual(TEXT("pad lock on"), KeysOn(Pad, TEXT("Lock on")), FString(TEXT("R3")));
	TestEqual(TEXT("pad pause"), KeysOn(Pad, TEXT("Pause")), FString(TEXT("Start")));

	// Rebound keys show up. Light to K; then F onto light's second key, which leaves heavy with RMB alone.
	TestTrue(TEXT("light to K"), Bindings.Bind(ECinderAction::Light, EBindSlot::Key, EKeys::K));
	TestTrue(TEXT("F to light's second key"), Bindings.Bind(ECinderAction::Light, EBindSlot::AltKey, EKeys::F));
	Keyboard = CinderControlLines(Bindings, false);
	TestEqual(TEXT("light shows both new keys"), KeysOn(Keyboard, TEXT("Light attack")), FString(TEXT("K / F")));
	TestEqual(TEXT("heavy shows its one key"), KeysOn(Keyboard, TEXT("Heavy attack")), FString(TEXT("RMB")));
	TestTrue(TEXT("move forward to Up"), Bindings.Bind(ECinderAction::MoveForward, EBindSlot::Key, EKeys::Up));
	TestEqual(TEXT("move shows the new key"), KeysOn(CinderControlLines(Bindings, false), TEXT("Move")), FString(TEXT("Up A S D")));

	// Dodge's Space moved into its own second slot empties the first: the line shows Space alone, no stray slash.
	TestTrue(TEXT("Space onto dodge's second key"), Bindings.Bind(ECinderAction::Dodge, EBindSlot::AltKey, EKeys::SpaceBar));
	TestFalse(TEXT("dodge's first key is empty"), Bindings.Get(ECinderAction::Dodge, EBindSlot::Key).IsValid());
	TestEqual(TEXT("dodge shows its one key"), KeysOn(CinderControlLines(Bindings, false), TEXT("Dodge")), FString(TEXT("Space")));
	TestTrue(TEXT("dodge to A"), Bindings.Bind(ECinderAction::Dodge, EBindSlot::Pad, EKeys::Gamepad_FaceButton_Bottom));
	const TArray<FCinderControlLine> PadAfter = CinderControlLines(Bindings, true);
	TestEqual(TEXT("pad dodge shows A"), KeysOn(PadAfter, TEXT("Dodge")), FString(TEXT("A")));
	TestEqual(TEXT("pad sprint took B"), KeysOn(PadAfter, TEXT("Sprint")), FString(TEXT("B")));
	return true;
}

// The four presets' look, for a person to judge: with real rendering (no -nullrhi), it plays the arena on the title
// shot, sets each preset in turn, gives the lighting a few seconds to settle, and saves a screenshot to
// Saved/LookShots. Not part of the normal runs (they're headless). Run it with:
// UnrealEditor-Cmd BossTest.uproject -ExecCmds="Automation RunTests BossTest.Look.Presets;Quit" -unattended -RenderOffscreen -nosound -nocrashreports
namespace
{
	struct FLookWatch
	{
		int32 Level = 0;
		double Since = 0.0;
		bool bShot = false;
	};
}

DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FShootPresets, TSharedRef<FLookWatch>, Watch);
bool FShootPresets::Update()
{
	FLookWatch& W = Watch.Get();
	if (W.Level > 3)
	{
		return true;
	}
	const double Now = FPlatformTime::Seconds();
	if (W.Since <= 0.0)
	{
		Scalability::FQualityLevels Levels = Scalability::GetQualityLevels();
		Levels.SetFromSingleQualityLevel(W.Level);
		Scalability::SetQualityLevels(Levels);
		W.Since = Now;
		return false;
	}
	if (!W.bShot && Now - W.Since > 5.0)
	{
		const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("LookShots") / FString::Printf(TEXT("Preset%d.png"), W.Level));
		FScreenshotRequest::RequestScreenshot(File, false, false);
		W.bShot = true;
		W.Since = Now;
		return false;
	}
	if (W.bShot && Now - W.Since > 2.0)
	{
		++W.Level;
		W.bShot = false;
		W.Since = 0.0;
	}
	return false;
}

#if WITH_EDITOR
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLookPresetsTest, "BossTest.Look.Presets", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FLookPresetsTest::RunTest(const FString& Parameters)
{
	// The title over the sleeping arena, a test save slot, and settings that stay in memory.
	for (const TPair<const TCHAR*, const TCHAR*>& Var : { TPair<const TCHAR*, const TCHAR*>(TEXT("BossTest.SkipTitle"), TEXT("0")),
		TPair<const TCHAR*, const TCHAR*>(TEXT("BossTest.StartAwake"), TEXT("0")), TPair<const TCHAR*, const TCHAR*>(TEXT("BossTest.SaveSlot"), TEXT("CinderwakeTest")),
		TPair<const TCHAR*, const TCHAR*>(TEXT("BossTest.SettingsInMemory"), TEXT("1")) })
	{
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(Var.Key))
		{
			CVar->Set(Var.Value, ECVF_SetByConsole);
		}
	}
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(5.f));
	ADD_LATENT_AUTOMATION_COMMAND(FShootPresets(MakeShared<FLookWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}
#endif

#endif
