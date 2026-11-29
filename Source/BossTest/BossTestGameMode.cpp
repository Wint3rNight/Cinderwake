#include "BossTestGameMode.h"

#include "Boss/BossCharacter.h"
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
#include "UI/BossTestHUD.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	TAutoConsoleVariable<int32> CVarStartAwake(TEXT("BossTest.StartAwake"), 0,
		TEXT("1: the boss wakes as soon as play starts, without waiting for the player to come close (the smoke tests)"));
}

ABossTestGameMode::ABossTestGameMode()
{
	// The Blueprint versions carry the data (attacks, clips), so use them when they exist.
	static ConstructorHelpers::FClassFinder<APawn> PlayerBlueprint(TEXT("/Game/BossTest/BP_FengMao"));
	DefaultPawnClass = PlayerBlueprint.Succeeded() ? PlayerBlueprint.Class : TSubclassOf<APawn>(APlayerCharacter::StaticClass());
	PlayerControllerClass = ABossTestPlayerController::StaticClass();
	HUDClass = ABossTestHUD::StaticClass();
	PrimaryActorTick.bCanEverTick = true;
}

void ABossTestGameMode::StartPlay()
{
	Super::StartPlay();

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
	switch (To)
	{
	case EEncounterStage::Intro:
		StopMusic(0.f);
		if (PhaseOneMusic)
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
		if (PhaseTwoMusic && !MusicTwo)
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
