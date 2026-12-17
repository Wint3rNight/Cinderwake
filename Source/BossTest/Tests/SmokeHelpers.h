// Shared setup for the smoke tests, which play the arena in the editor (headless): the test cvars, finding and
// placing the fighters, and driving the menus. Every smoke test starts in the fight with a test save slot and
// default settings, and an error-level log fails it, so a missing asset or a broken tick order shows up.

#pragma once

#include "Misc/AutomationTest.h"
#include "BossTestLog.h"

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

namespace BossTestSmoke
{
	inline constexpr EAutomationTestFlags SmokeTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	// The smoke tests start with him awake; the lifecycle tests start him dormant, waiting for the player.
	inline void SetSmokeCVar(const TCHAR* Name, const TCHAR* Value)
	{
		if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			Var->Set(Value, ECVF_SetByConsole);
		}
	}

	// Every smoke test starts in the fight (no title), with its own empty records in a test save slot, never yours, on
	// the default bindings and camera, and past the controls card (Play goes straight in), with the settings kept in
	// memory so your settings file is never written.
	inline void SetSmokeStartAwake(bool bAwake)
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

	inline UWorld* PlayWorld()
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

	// The checks that watch a whole stretch of fight seed his rolls with this, so every run plays the same fight and a
	// pass or a fail means something, instead of depending on what he happened to roll.
	inline constexpr int32 SmokeSeed = 20261208;

	// Runs the game on a fixed 1/60 s step. With his rolls seeded, a long check then plays the same fight every run,
	// whatever the frame rate. FEndFixedStep turns it off again.
	inline void StartFixedStep()
	{
		FApp::SetUseFixedTimeStep(true);
		FApp::SetFixedDeltaTime(1.0 / 60.0);
	}

	inline APlayerCharacter* SmokePlayer(UWorld* World)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		return PC ? Cast<APlayerCharacter>(PC->GetPawn()) : nullptr;
	}

	inline ABossCharacter* SmokeBoss(UWorld* World)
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

	inline float HeadAboveFloor(const ACharacter* Character, float FloorZ)
	{
		return Character->GetMesh()->GetSocketLocation(TEXT("head")).Z - FloorZ;
	}

	// Puts the player Edge cm (edge to edge) from the boss, AngleDeg off his facing.
	inline void PlaceSmokePlayer(APlayerCharacter* Player, const ABossCharacter* Boss, float Edge, float AngleDeg)
	{
		const float Radii = Boss->GetCapsuleComponent()->GetScaledCapsuleRadius() + Player->GetCapsuleComponent()->GetScaledCapsuleRadius();
		const FVector Dir = Boss->GetActorForwardVector().GetSafeNormal2D().RotateAngleAxis(AngleDeg, FVector::UpVector);
		FVector At = Boss->GetActorLocation() + Dir * (Edge + Radii);
		At.Z = Player->GetActorLocation().Z;
		Player->SetActorLocation(At, false, nullptr, ETeleportType::TeleportPhysics);
		Player->GetCharacterMovement()->StopMovementImmediately();
	}

	inline float SmokeEdge(const ACharacter* A, const ACharacter* B)
	{
		return FVector::Dist2D(A->GetActorLocation(), B->GetActorLocation()) - A->GetCapsuleComponent()->GetScaledCapsuleRadius() - B->GetCapsuleComponent()->GetScaledCapsuleRadius();
	}

	// Puts him back in the arena's middle facing +X, so a forced move never starts against the wall.
	inline void CentreSmokeBoss(ABossCharacter* Boss, const FVector& Offset = FVector::ZeroVector)
	{
		const FVector Centre = Boss->GetArenaCentre();
		Boss->SetActorLocation(FVector(Centre.X + Offset.X, Centre.Y + Offset.Y, Boss->GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
		Boss->SetActorRotation(FRotator::ZeroRotator);
		Boss->GetCharacterMovement()->StopMovementImmediately();
	}

	// Past the intro with his AI off, so only forced actions run.
	inline bool SmokeBossReady(ABossCharacter* Boss)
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

	// For tests of the player's own moves: his AI goes off, so he stays where he is instead of walking over and
	// interrupting them (his rise from the kneel takes under two seconds).
	inline void SmokeBossStandsStill(UWorld* World)
	{
		if (ABossCharacter* Boss = SmokeBoss(World); Boss && Boss->bAIEnabled)
		{
			Boss->ToggleAI();
		}
	}

	inline ABossTestGameMode* SmokeMode(UWorld* World)
	{
		return World ? World->GetAuthGameMode<ABossTestGameMode>() : nullptr;
	}

	// The long checks start from the same point every run: the fixed step on, his rolls seeded, the encounter reset, and
	// then they wait for him to be up. The warm-up before a test's first frame runs on real time, so without the reset
	// his state at that moment differs from run to run. Returns true once the fight is ready.
	inline bool StartSameFight(bool& bStarted, UWorld* World, ABossCharacter* Boss)
	{
		if (!bStarted)
		{
			StartFixedStep();
			int32 Seed = SmokeSeed;
			FParse::Value(FCommandLine::Get(), TEXT("SmokeSeed="), Seed); // -SmokeSeed=N: a different fight, to measure more than one
			Boss->UseSeed(Seed);
			if (ABossTestGameMode* Mode = SmokeMode(World))
			{
				Mode->ResetEncounter();
			}
			bStarted = true;
			return false;
		}
		const EBossState S = Boss->GetStates().GetState();
		return S != EBossState::Dormant && S != EBossState::Intro;
	}

	inline const UCommonActivatableWidget* ShellScreen(APlayerController* PC)
	{
		const ABossTestPlayerController* C = Cast<ABossTestPlayerController>(PC);
		return C ? C->GetActiveScreen() : nullptr;
	}

	template <typename T>
	inline bool ScreenIs(APlayerController* PC)
	{
		const UCommonActivatableWidget* Screen = ShellScreen(PC);
		return Screen && Screen->IsA<T>();
	}

	inline UCinderButton* ShellButton(APlayerController* PC, const TCHAR* Label)
	{
		const UCinderScreen* Screen = Cast<UCinderScreen>(ShellScreen(PC));
		return Screen ? Screen->FindButton(Label) : nullptr;
	}

	// Who gets the input: the menus (Menu) or the fight (Game), as CommonUI's router has it.
	inline ECommonInputMode InputModeOf(APlayerController* PC)
	{
		const ULocalPlayer* Local = PC ? PC->GetLocalPlayer() : nullptr;
		const UCommonUIActionRouterBase* Router = Local ? Local->GetSubsystem<UCommonUIActionRouterBase>() : nullptr;
		return Router ? Router->GetActiveInputMode() : ECommonInputMode::All;
	}

	// A key as the game's viewport receives it: in a real window a key no widget handles bubbles up to the viewport, and
	// that's where CommonUI's router runs the menus' actions (Back). The headless editor has no viewport widget above the
	// menus to bubble to, so the test hands the key over there itself.
	inline void PressAtViewport(APlayerController* PC, const FKey& Key)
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
	inline void TapThroughSlate(const FKey& Key)
	{
		FSlateApplication& Slate = FSlateApplication::Get();
		const uint32 User = Slate.GetUserIndexForKeyboard();
		Slate.ProcessKeyDownEvent(FKeyEvent(Key, FModifierKeysState(), User, false, 0, 0));
		Slate.ProcessKeyUpEvent(FKeyEvent(Key, FModifierKeysState(), User, false, 0, 0));
	}
}

// Back to the real frame time after a check that ran on the fixed step.
DEFINE_LATENT_AUTOMATION_COMMAND(FEndFixedStep);
inline bool FEndFixedStep::Update()
{
	FApp::SetUseFixedTimeStep(false);
	return true;
}

// Turns his AI off as soon as play has started (gives up after 5 s), for tests that need a clean start: his rise from
// the kneel is short enough that he'd otherwise open with a move of his own during the test's warm-up wait.
DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FSmokeBossStillFromStart, double, StartTime);
inline bool FSmokeBossStillFromStart::Update()
{
	if (StartTime <= 0.0)
	{
		StartTime = FPlatformTime::Seconds();
	}
	UWorld* World = BossTestSmoke::PlayWorld();
	if (World && BossTestSmoke::SmokeBoss(World))
	{
		BossTestSmoke::SmokeBossStandsStill(World);
		return true;
	}
	return FPlatformTime::Seconds() - StartTime > 5.0;
}

DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FCheckNoTimeouts, FAutomationTestBase*, Test);
inline bool FCheckNoTimeouts::Update()
{
	UWorld* World = BossTestSmoke::PlayWorld();
	if (World)
	{
		if (TActorIterator<ABossCharacter> It(World); It)
		{
			Test->TestEqual(TEXT("no boss state timed out during the whole run"), It->GetStates().GetTimeoutCount(), 0);
		}
	}
	return true;
}

#endif
