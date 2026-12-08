#include "Player/BossTestPlayerController.h"
#include "BossTestGameMode.h"

#include "Boss/BossCharacter.h"
#include "Combat/AttackComponent.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "EnhancedInputSubsystems.h"
#include "InputMappingContext.h"
#include "Player/CinderInputActions.h"
#include "Player/PlayerCharacter.h"
#include "Settings/CinderSettings.h"
#include "UI/CinderRootLayout.h"
#include "UI/CinderScreens.h"
#include "Widgets/CommonActivatableWidgetContainer.h"

ABossTestPlayerController::ABossTestPlayerController()
{
	bShowMouseCursor = false;
	bShouldPerformFullTickWhenPaused = true; // the pause menu is kept up from here while the game is stopped
}

void ABossTestPlayerController::BeginPlay()
{
	Super::BeginPlay();
	SetInputMode(FInputModeGameOnly());
	if (PlayerCameraManager)
	{
		// The normal combat camera.
		PlayerCameraManager->ViewPitchMin = -40.f;
		PlayerCameraManager->ViewPitchMax = 20.f;
	}
	if (IsLocalController())
	{
		RootLayout = CreateWidget<UCinderRootLayout>(this, UCinderRootLayout::StaticClass());
		RootLayout->AddToPlayerScreen(10);
		SyncScreens();

		FightContext = NewObject<UInputMappingContext>(this, TEXT("FightContext"));
		if (UCinderSettings* Settings = UCinderSettings::Get())
		{
			BindingsChangedHandle = Settings->OnBindingsChanged.AddUObject(this, &ABossTestPlayerController::RebuildFightContext);
			Settings->ApplyLook(); // the motion blur switch lives on the viewport, which exists now
			Settings->DetectQualityOnFirstLaunch();
		}
		if (UEnhancedInputLocalPlayerSubsystem* Input = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
		{
			Input->AddMappingContext(FightContext, 0);
		}
		RebuildFightContext();
	}
}

void ABossTestPlayerController::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UCinderSettings* Settings = UCinderSettings::Get())
	{
		Settings->OnBindingsChanged.Remove(BindingsChangedHandle);
	}
	Super::EndPlay(Reason);
}

void ABossTestPlayerController::RebuildFightContext()
{
	const UCinderSettings* Settings = UCinderSettings::Get();
	if (!FightContext)
	{
		return;
	}
	UCinderInputActions::Get().BuildContext(*FightContext, Settings ? Settings->GetBindings() : FCinderBindings::Defaults());
	if (UEnhancedInputLocalPlayerSubsystem* Input = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
	{
		Input->RequestRebuildControlMappings();
	}
}

UCommonActivatableWidget* ABossTestPlayerController::PushScreen(TSubclassOf<UCommonActivatableWidget> ScreenClass)
{
	return RootLayout && RootLayout->GetStack() ? RootLayout->GetStack()->AddWidget(ScreenClass) : nullptr;
}

UCommonActivatableWidget* ABossTestPlayerController::GetActiveScreen() const
{
	return RootLayout && RootLayout->GetStack() ? RootLayout->GetStack()->GetActiveWidget() : nullptr;
}

void ABossTestPlayerController::SyncScreens()
{
	// The screen at the bottom of the stack follows the shell's stage (and in the fight, whether a card is up). Through
	// the fades to black the screen stays as it was.
	const ABossTestGameMode* Mode = GetWorld()->GetAuthGameMode<ABossTestGameMode>();
	if (!Mode || !RootLayout || !RootLayout->GetStack())
	{
		return;
	}
	const FEncounterFlow& Flow = Mode->GetEncounter();
	TSubclassOf<UCommonActivatableWidget> Want = BaseScreen;
	switch (Mode->GetShell().GetStage())
	{
	case EShellStage::Title: Want = UCinderTitleScreen::StaticClass(); break;
	case EShellStage::Menu: Want = UCinderMainMenu::StaticClass(); break;
	case EShellStage::Paused: Want = UCinderPauseMenu::StaticClass(); break;
	case EShellStage::Starting:
	case EShellStage::Fight:
		if (!Flow.IsChoiceShown())
		{
			Want = UCinderFightLayer::StaticClass();
		}
		else
		{
			Want = Flow.GetStage() == EEncounterStage::Victory ? UCinderVictoryCard::StaticClass() : UCinderDeathCard::StaticClass();
		}
		break;
	default:
		break;
	}
	if (Want && Want != BaseScreen)
	{
		RootLayout->GetStack()->ClearWidgets();
		RootLayout->GetStack()->AddWidget(Want);
		BaseScreen = Want;
	}
}

ABossCharacter* ABossTestPlayerController::Boss() const
{
	if (!CachedBoss.IsValid())
	{
		if (TActorIterator<ABossCharacter> It(GetWorld()); It)
		{
			CachedBoss = *It;
		}
	}
	return CachedBoss.Get();
}

void ABossTestPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	SyncScreens();
	ABossTestGameMode* Mode = GetWorld()->GetAuthGameMode<ABossTestGameMode>();
	const bool bFighting = !Mode || Mode->GetShell().GetStage() == EShellStage::Fight;
	// Esc or Start pauses the fight (the pause menu's own Back resumes it).
	if (Mode && bFighting && (WasInputKeyJustPressed(EKeys::Escape) || WasInputKeyJustPressed(EKeys::Gamepad_Special_Right)))
	{
		Mode->PressPause();
	}
#if !UE_BUILD_SHIPPING
	if (bFighting)
	{
		HandleDebugKeys();
		DrawDebugText();
	}
#endif
}

void ABossTestPlayerController::HandleDebugKeys()
{
	APlayerCharacter* Player = Cast<APlayerCharacter>(GetPawn());
	ABossCharacter* B = Boss();

	if (WasInputKeyJustPressed(EKeys::H)) bShowDebug = !bShowDebug;
	if (WasInputKeyJustPressed(EKeys::Two)) UAttackComponent::SetDrawDebug(!UAttackComponent::ShouldDrawDebug());
	// R: on a card, its Retry or Fight again; any other time, the debug reset.
	if (ABossTestGameMode* Mode = GetWorld()->GetAuthGameMode<ABossTestGameMode>())
	{
		if (WasInputKeyJustPressed(EKeys::R))
		{
			if (Mode->GetEncounter().IsChoiceShown())
			{
				Mode->PressFightAgain();
			}
			else
			{
				Mode->ResetEncounter();
			}
		}
	}
	else if (WasInputKeyJustPressed(EKeys::R))
	{
		if (Player) Player->ResetPlayer();
		if (B) B->ResetBoss(false);
	}
	if (Player && WasInputKeyJustPressed(EKeys::Seven)) Player->AddFragmentForTesting();
	if (Player && WasInputKeyJustPressed(EKeys::Six)) Player->ToggleInvincible();

	if (!B)
	{
		return;
	}
	if (WasInputKeyJustPressed(EKeys::One)) B->ToggleAI();
	if (WasInputKeyJustPressed(EKeys::Three)) B->ForceSwing();
	if (WasInputKeyJustPressed(EKeys::Four)) B->SelectNextAction();
	if (WasInputKeyJustPressed(EKeys::Nine)) B->ForceStagger();
	if (WasInputKeyJustPressed(EKeys::Eight)) B->ForcePosture(); // the aura circle, skipping its usual conditions
	if (WasInputKeyJustPressed(EKeys::Five)) B->ForceTransformation();
	if (WasInputKeyJustPressed(EKeys::Zero)) B->KillForDebug();
}

void ABossTestPlayerController::DrawDebugText() const
{
	if (!GEngine || !bShowDebug)
	{
		return;
	}
	int32 Key = 1000;
	auto Line = [&Key](const FString& Text, const FColor& Color)
	{
		GEngine->AddOnScreenDebugMessage(Key++, 0.f, Color, Text);
	};

	{
		Line(TEXT("H hide this | WASD move, mouse look, Shift sprint (LMB = sprint attack) | LMB light, RMB or F heavy (hold to charge) | Space dodge (LMB / RMB after: dodge attacks) | Q or mouse back button: guard | E heal | Tab lock-on"), FColor::Silver);
		Line(TEXT("1 boss AI on/off | 2 hitboxes | 3 force his selected action, 4 select the next (shown in his debug lines) | 8 force his aura circle (stand at mid range) | 9 force a stagger | 7 take a soul fragment | R reset"), FColor::Silver);
		Line(TEXT("5 transform him now (phase two) | 0 kill him | 6 you're invincible on/off"), FColor::Silver);
	}
	if (const ABossCharacter* B = Boss())
	{
		for (const FString& BossLine : B->DebugLines())
		{
			Line(BossLine, FColor::Orange);
		}
	}
	if (const APlayerCharacter* Player = Cast<APlayerCharacter>(GetPawn()))
	{
		Line(Player->DebugLine(), FColor::Green);
		const FString Event = Player->LastEventText();
		if (!Event.IsEmpty())
		{
			Line(Event, FColor::White);
		}
	}
}
