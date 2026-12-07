#include "BossTestGameMode.h"

#include "Audio/CinderAudioSettings.h"
#include "Boss/BossCharacter.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "BossTestLog.h"
#include "Combat/CombatantComponent.h"
#include "Components/AudioComponent.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "GameFramework/PlayerStart.h"
#include "Player/BossTestPlayerController.h"
#include "Player/PlayerCharacter.h"
#include "Shell/CinderwakeSave.h"
#include "ICommonInputModule.h"
#include "CommonInputSettings.h"
#include "UI/BossTestHUD.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	TAutoConsoleVariable<int32> CVarStartAwake(TEXT("BossTest.StartAwake"), 0,
		TEXT("1: the boss wakes as soon as play starts, without waiting for the player to come close (the smoke tests)"));
	TAutoConsoleVariable<int32> CVarSkipTitle(TEXT("BossTest.SkipTitle"), 0,
		TEXT("1: play starts in the fight, without the title and menu (the smoke tests, quick runs)"));
}

ABossTestGameMode::ABossTestGameMode()
{
	// The Blueprint versions carry the data (attacks, clips), so use them when they exist.
	static ConstructorHelpers::FClassFinder<APawn> PlayerBlueprint(TEXT("/Game/BossTest/BP_FengMao"));
	DefaultPawnClass = PlayerBlueprint.Succeeded() ? PlayerBlueprint.Class : TSubclassOf<APawn>(APlayerCharacter::StaticClass());
	PlayerControllerClass = ABossTestPlayerController::StaticClass();
	HUDClass = ABossTestHUD::StaticClass();
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true; // the shell runs the pause menu's fades while the game is stopped
}

void ABossTestGameMode::StartPlay()
{
	Super::StartPlay();
	Records = UCinderwakeSave::LoadRecords();
	Shell.Start(CVarSkipTitle.GetValueOnGameThread() != 0 || CVarStartAwake.GetValueOnGameThread() != 0);
	UE_LOG(LogBossTest, Log, TEXT("Shell: starts at %s (records: %d attempts, %d victories, best %.1f s)"), FShellFlow::StageName(Shell.GetStage()),
		Records.Attempts, Records.Victories, Records.BestTime);
	UE_LOG(LogBossTest, Log, TEXT("Shell: CommonUI's back action is %s"), *ICommonInputModule::GetSettings().GetDefaultBackAction().ToDebugString());

	// The arena places the boss. Only spawn one on levels without a boss.
	if (TActorIterator<ABossCharacter> It(GetWorld()); It)
	{
		return;
	}
	FVector Origin = FVector(100.f, 0.f, 92.f);
	FVector Forward = FVector::ForwardVector;
	if (TActorIterator<APlayerStart> It(GetWorld()); It)
	{
		Origin = It->GetActorLocation();
		Forward = It->GetActorForwardVector().GetSafeNormal2D();
	}
	FVector BossLocation = Origin + Forward * 1200.f;
	BossLocation.Z = Origin.Z + 150.f;

	UClass* BossClass = LoadClass<ABossCharacter>(nullptr, TEXT("/Game/BossTest/BP_Sevarog.BP_Sevarog_C"));
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	GetWorld()->SpawnActor<ABossCharacter>(BossClass ? BossClass : ABossCharacter::StaticClass(), BossLocation, (-Forward).Rotation(), Params);
}

ABossCharacter* ABossTestGameMode::FindBoss()
{
	if (!CachedBoss.IsValid())
	{
		TActorIterator<ABossCharacter> It(GetWorld());
		CachedBoss = It ? *It : nullptr;
	}
	return CachedBoss.Get();
}

APlayerCharacter* ABossTestGameMode::FindPlayer() const
{
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	return PC ? Cast<APlayerCharacter>(PC->GetPawn()) : nullptr;
}

void ABossTestGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	ABossCharacter* Boss = FindBoss();
	APlayerCharacter* Player = FindPlayer();
	if (!Boss || !Player)
	{
		return;
	}
	WatchPlayer(Player);
	TickShell(DeltaSeconds, Player);
	if (GetWorld()->IsPaused())
	{
		return; // the fight stands still under the pause menu
	}
	if (bRunActive)
	{
		Run.Time += DeltaSeconds;
	}

	// What the encounter can see this frame.
	FEncounterView View;
	View.bPlayerNear = CVarStartAwake.GetValueOnGameThread() != 0
		|| FVector::Dist2D(Player->GetActorLocation(), Boss->GetHomeLocation()) < Boss->WakeDistance;
	switch (Boss->GetStates().GetState())
	{
	case EBossState::Dormant: View.Boss = EBossSituation::Dormant; break;
	case EBossState::Intro: View.Boss = EBossSituation::Intro; break;
	case EBossState::Transformation: View.Boss = EBossSituation::Transforming; break;
	case EBossState::Dead: View.Boss = EBossSituation::Dead; break;
	default: View.Boss = EBossSituation::Fighting; break;
	}
	View.bPhaseTwo = Boss->GetPhase() == 2;
	UCombatantComponent* PlayerCombat = Player->FindComponentByClass<UCombatantComponent>();
	View.bPlayerDead = PlayerCombat && PlayerCombat->IsDead();
	View.bFightAgainPressed = bFightAgainPressed;
	View.bQuitPressed = bQuitPressed;
	bFightAgainPressed = false;
	bQuitPressed = false;

	const EEncounterStage Was = Flow.GetStage();
	TArray<EEncounterCommand> Commands;
	Flow.Tick(DeltaSeconds, View, Commands);
	for (EEncounterCommand Command : Commands)
	{
		Execute(Command, Boss, Player);
	}
	if (Flow.GetStage() != Was)
	{
		OnStageChanged(Was, Flow.GetStage());
	}

	// While he transforms you can't be hurt, and the camera watches him from further back. Immunity is only switched
	// when the transformation starts and ends, so anything else that sets it (a test) isn't overwritten.
	const bool bTransforming = Boss->IsTransforming();
	if (PlayerCombat && bTransforming != bPlayerShielded)
	{
		PlayerCombat->State.bImmune = bTransforming || Player->IsInvincible();
		bPlayerShielded = bTransforming;
	}
	Player->SetFraming(bTransforming ? Boss : nullptr, TransformationArmLength);
}

void ABossTestGameMode::Execute(EEncounterCommand Command, ABossCharacter* Boss, APlayerCharacter* Player)
{
	switch (Command)
	{
	case EEncounterCommand::WakeBoss:
		Boss->Wake(Flow.GetAttempt() > 1);
		BeginRun();
		break;
	case EEncounterCommand::ResetAll:
		bPlayerShielded = false;
		Player->ResetPlayer();
		Boss->ResetBoss(true);
		StopMusic(0.f);
		break;
	case EEncounterCommand::Quit:
		UKismetSystemLibrary::QuitGame(GetWorld(), GetWorld()->GetFirstPlayerController(), EQuitPreference::Quit, false);
		break;
	}
}

void ABossTestGameMode::ResetEncounter()
{
	bPlayerShielded = false;
	bRunActive = false; // an attempt cut short keeps its count but has no card
	if (APlayerCharacter* Player = FindPlayer())
	{
		Player->ResetPlayer();
	}
	if (ABossCharacter* Boss = FindBoss())
	{
		Boss->ResetBoss(true);
	}
	const EEncounterStage Was = Flow.GetStage();
	Flow.ResetNow();
	OnStageChanged(Was, Flow.GetStage());
}

void ABossTestGameMode::OnStageChanged(EEncounterStage From, EEncounterStage To)
{
	UE_LOG(LogBossTest, Log, TEXT("Encounter: %s -> %s (attempt %d)"), FEncounterFlow::StageName(From), FEncounterFlow::StageName(To), Flow.GetAttempt());
	// Phase one's music from his intro, phase two's from the transformation, silence after a death or the victory.
	// The tracks are in Cinderwake Audio, in the Music sound class, so the Music slider sets their volume.
	const UCinderAudioSettings* Audio = GetDefault<UCinderAudioSettings>();
	const float MusicFade = Audio->MusicFade;
	switch (To)
	{
	case EEncounterStage::Intro:
		StopMusic(0.f);
		if (USoundBase* PhaseOneMusic = Audio->PhaseOneMusic.LoadSynchronous())
		{
			MusicOne = UGameplayStatics::SpawnSound2D(this, PhaseOneMusic, 1.f, 1.f, 0.f, nullptr, false, true);
			if (MusicOne)
			{
				MusicOne->FadeIn(MusicFade);
			}
		}
		break;
	case EEncounterStage::Transformation:
		if (IsValid(MusicOne))
		{
			MusicOne->FadeOut(MusicFade, 0.f);
		}
		MusicOne = nullptr;
		if (USoundBase* PhaseTwoMusic = Audio->PhaseTwoMusic.LoadSynchronous(); PhaseTwoMusic && !MusicTwo)
		{
			MusicTwo = UGameplayStatics::SpawnSound2D(this, PhaseTwoMusic, 1.f, 1.f, 0.f, nullptr, false, true);
			if (MusicTwo)
			{
				MusicTwo->FadeIn(MusicFade);
			}
		}
		break;
	case EEncounterStage::Victory:
	case EEncounterStage::PlayerDead:
		StopMusic(MusicFade);
		EndRun(To == EEncounterStage::Victory, FindBoss());
		break;
	case EEncounterStage::Dormant:
		StopMusic(0.f);
		break;
	default:
		break;
	}
}

void ABossTestGameMode::StopMusic(float FadeSeconds)
{
	// The music removes itself once it has stopped.
	for (TObjectPtr<UAudioComponent>* Music : { &MusicOne, &MusicTwo })
	{
		if (IsValid(*Music))
		{
			if (FadeSeconds > 0.f)
			{
				(*Music)->FadeOut(FadeSeconds, 0.f);
			}
			else
			{
				(*Music)->Stop();
			}
		}
		*Music = nullptr;
	}
}

// ---- The game around the fight ----

void ABossTestGameMode::TickShell(float DeltaSeconds, APlayerCharacter* Player)
{
	FShellInput In = Presses;
	Presses = FShellInput();
	In.bCardUp = Flow.IsChoiceShown();
	const EShellStage Was = Shell.GetStage();
	TArray<EShellCommand> Commands;
	Shell.Tick(DeltaSeconds, In, Commands);
	for (EShellCommand Command : Commands)
	{
		ExecuteShell(Command, Player);
	}
	if (Shell.GetStage() != Was)
	{
		UE_LOG(LogBossTest, Log, TEXT("Shell: %s -> %s"), FShellFlow::StageName(Was), FShellFlow::StageName(Shell.GetStage()));
	}
	// You can only act in the fight itself: not on the title, in a menu or while the camera comes down to you.
	Player->SetInputBlocked(Shell.GetStage() != EShellStage::Fight);
	if (!Shell.IsPlaying())
	{
		TitleClock += DeltaSeconds;
		ShowTitleShot();
	}
}

void ABossTestGameMode::ExecuteShell(EShellCommand Command, APlayerCharacter* Player)
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	switch (Command)
	{
	case EShellCommand::StartPlay:
		if (PC)
		{
			PC->SetViewTargetWithBlend(Player, Shell.Tuning.BlendTime, VTBlend_Cubic);
		}
		break;
	case EShellCommand::Pause:
		UGameplayStatics::SetGamePaused(this, true);
		break;
	case EShellCommand::Unpause:
		UGameplayStatics::SetGamePaused(this, false);
		break;
	case EShellCommand::ResetFight:
		UGameplayStatics::SetGamePaused(this, false);
		ResetEncounter();
		if (PC)
		{
			PC->SetViewTarget(Player);
		}
		break;
	case EShellCommand::ResetToTitle:
		UGameplayStatics::SetGamePaused(this, false);
		ResetEncounter();
		ShowTitleShot();
		break;
	case EShellCommand::Quit:
		UKismetSystemLibrary::QuitGame(GetWorld(), PC, EQuitPreference::Quit, false);
		break;
	}
}

void ABossTestGameMode::ShowTitleShot()
{
	if (!TitleCamera)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		TitleCamera = GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), FTransform::Identity, Params);
		if (TitleCamera)
		{
			TitleCamera->GetCameraComponent()->SetConstraintAspectRatio(false);
			TitleCamera->GetCameraComponent()->SetFieldOfView(62.f);
		}
	}
	PlaceTitleCamera();
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (PC && TitleCamera && PC->GetViewTarget() != TitleCamera)
	{
		PC->SetViewTarget(TitleCamera);
	}
}

void ABossTestGameMode::PlaceTitleCamera()
{
	// Behind and above where you start, looking across the arena at the spot he rises from, drifting slowly to and fro.
	ABossCharacter* Boss = FindBoss();
	if (!TitleCamera || !Boss)
	{
		return;
	}
	const FVector Home = Boss->GetHomeLocation();
	if (!TitleAnchor.IsSet())
	{
		TActorIterator<APlayerStart> It(GetWorld());
		TitleAnchor = It ? It->GetActorLocation() : Home - FVector(1200.f, 0.f, 0.f);
	}
	const FVector Start = TitleAnchor.GetValue();
	const float Drift = TitleDriftDegrees * FMath::Sin(TitleClock * 2.f * PI / FMath::Max(TitleDriftSeconds, 1.f));
	const FVector Out = (Start - Home).GetSafeNormal2D().RotateAngleAxis(Drift, FVector::UpVector);
	const FVector Eye = Home + Out * (FVector::Dist2D(Start, Home) + TitleCameraBack) + FVector(0.f, 0.f, TitleCameraHeight);
	const FVector LookAt = Home + FVector(0.f, 0.f, 150.f);
	TitleCamera->SetActorLocationAndRotation(Eye, (LookAt - Eye).Rotation());
}

void ABossTestGameMode::WatchPlayer(APlayerCharacter* Player)
{
	UCombatantComponent* Combat = Player->FindComponentByClass<UCombatantComponent>();
	if (!Combat || WatchedPlayer.Get() == Combat)
	{
		return;
	}
	Combat->OnHitResolved.AddUObject(this, &ABossTestGameMode::HandlePlayerHit);
	WatchedPlayer = Combat;
}

void ABossTestGameMode::HandlePlayerHit(const FHitOutcome& Outcome, AActor* Attacker)
{
	if (bRunActive)
	{
		Run.DamageTaken += Outcome.DamageDealt;
	}
}

void ABossTestGameMode::BeginRun()
{
	Run = FRunStats();
	bRunActive = true;
	Records.NoteAttempt();
	UCinderwakeSave::SaveRecords(Records);
}

void ABossTestGameMode::EndRun(bool bVictory, ABossCharacter* Boss)
{
	if (!bRunActive)
	{
		return;
	}
	bRunActive = false;
	Run.bVictory = bVictory;
	if (Boss)
	{
		const FHealthModel& Health = Boss->GetCombatant()->State.Health;
		Run.BossHealthLeft = Health.BaseMax > 0.f ? FMath::Clamp(Health.Current / Health.BaseMax, 0.f, 1.f) : 0.f;
		Run.Phase = Boss->GetPhase();
	}
	if (bVictory)
	{
		Run.bNewBest = Records.NoteVictory(Run.Time, Run.AttemptsTaken);
	}
	LastRun = Run;
	UCinderwakeSave::SaveRecords(Records);
	UE_LOG(LogBossTest, Log, TEXT("Run: %s after %.1f s, %.0f damage taken, his health %.0f%%, phase %d%s"), bVictory ? TEXT("victory") : TEXT("death"),
		Run.Time, Run.DamageTaken, Run.BossHealthLeft * 100.f, Run.Phase, Run.bNewBest ? TEXT(", a new best") : TEXT(""));
}
