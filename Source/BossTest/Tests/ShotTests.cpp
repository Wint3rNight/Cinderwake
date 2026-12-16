// Screenshots of the arena with real rendering, so its look can be checked without opening the editor. Not under
// "BossTest." so the normal headless runs (no GPU) skip it. Run with rendering:
// UnrealEditor-Cmd BossTest.uproject -ExecCmds="Automation RunTests BossTestShots;Quit" -RenderOffscreen -unattended
// Writes Saved/Screenshots/arena_*.png.
#include "Misc/AutomationTest.h"
#include "HAL/IConsoleManager.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Camera/CameraActor.h"
#include "ContentStreaming.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HighResScreenshot.h"
#include "Misc/Paths.h"
#include "ShaderCompiler.h"
#include "Tests/AutomationCommon.h"
#include "Tests/AutomationEditorCommon.h"
#include "UnrealClient.h"
#include "Combat/DeliveryComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Tests/SmokeHelpers.h"

namespace
{
	constexpr EAutomationTestFlags ShotTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	UWorld* ShotWorld()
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

struct FShotState
{
	double Start = 0.0;
	double ShotAt = 0.0;
};

// Points the view from From at To (or keeps the player's own camera when bOwnCamera), lets shaders and textures finish, then
// takes a 1600x900 shot and waits a second for it to be written.
DEFINE_LATENT_AUTOMATION_COMMAND_FIVE_PARAMETER(FArenaShot, FString, Name, FVector, From, FVector, To, bool, bOwnCamera, TSharedRef<FShotState>, State);
bool FArenaShot::Update()
{
	UWorld* World = ShotWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!PC || !GEngine->GameViewport || !GEngine->GameViewport->Viewport)
	{
		return true;
	}
	FShotState& S = State.Get();
	const double Now = FPlatformTime::Seconds();
	if (S.Start <= 0.0)
	{
		S.Start = Now;
		if (!bOwnCamera)
		{
			ACameraActor* Camera = World->SpawnActor<ACameraActor>(From, (To - From).Rotation());
			PC->SetViewTarget(Camera);
		}
		if (GShaderCompilingManager)
		{
			GShaderCompilingManager->FinishAllCompilation();
		}
		IStreamingManager::Get().StreamAllResources(3.f);
		return false;
	}
	if (S.ShotAt <= 0.0)
	{
		if (Now - S.Start < 2.0)
		{
			return false;
		}
		FHighResScreenshotConfig& Config = GetHighResScreenshotConfig();
		Config.SetResolution(1600, 900);
		Config.SetFilename(FPaths::ProjectSavedDir() / TEXT("Screenshots") / (TEXT("arena_") + Name + TEXT(".png")));
		GEngine->GameViewport->Viewport->TakeHighResScreenShot();
		S.ShotAt = Now;
		return false;
	}
	return Now - S.ShotAt > 1.0;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShotsArena, "BossTestShots.Arena", ShotTestFlags)
bool FShotsArena::RunTest(const FString& Parameters)
{
	if (IConsoleVariable* Awake = IConsoleManager::Get().FindConsoleVariable(TEXT("BossTest.StartAwake"))) { Awake->Set(1, ECVF_SetByConsole); } // start with him awake
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(6.f));
	ADD_LATENT_AUTOMATION_COMMAND(FArenaShot(TEXT("1_player"), FVector::ZeroVector, FVector::ZeroVector, true, MakeShared<FShotState>()));
	ADD_LATENT_AUTOMATION_COMMAND(FArenaShot(TEXT("2_overview"), FVector(-2600.f, -2200.f, 2000.f), FVector(0.f, 0.f, 0.f), false, MakeShared<FShotState>()));
	ADD_LATENT_AUTOMATION_COMMAND(FArenaShot(TEXT("3_toward_entrance"), FVector(1500.f, 500.f, 450.f), FVector(-1400.f, 0.f, 300.f), false, MakeShared<FShotState>()));
	ADD_LATENT_AUTOMATION_COMMAND(FArenaShot(TEXT("4_rim"), FVector(-300.f, -1100.f, 260.f), FVector(400.f, 1600.f, 300.f), false, MakeShared<FShotState>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

// Into phase two, and on once he's done transforming and the arena has finished darkening.
DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FIntoPhaseTwo, double, AskedAt);
bool FIntoPhaseTwo::Update()
{
	ABossCharacter* Boss = BossTestSmoke::SmokeBoss(ShotWorld());
	if (!Boss)
	{
		return true;
	}
	if (AskedAt <= 0.0)
	{
		Boss->ForceTransformation();
		AskedAt = FPlatformTime::Seconds();
		return false;
	}
	return (Boss->GetPhase() == 2 && !Boss->IsTransforming() && Boss->GetDarkenAlpha() >= 1.f) || FPlatformTime::Seconds() - AskedAt > 20.0;
}

// The arena's light in both phases, from the same two spots, to compare their brightness.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShotsLight, "BossTestShots.Light", ShotTestFlags)
bool FShotsLight::RunTest(const FString& Parameters)
{
	BossTestSmoke::SetSmokeStartAwake(true);
	const FVector Low(-900.f, -500.f, 260.f), LowAt(200.f, 100.f, 160.f), High(-2000.f, 0.f, 700.f), HighAt(400.f, 0.f, 100.f);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FSmokeBossStillFromStart(0.0));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(6.f));
	ADD_LATENT_AUTOMATION_COMMAND(FArenaShot(TEXT("light_p1_low"), Low, LowAt, false, MakeShared<FShotState>()));
	ADD_LATENT_AUTOMATION_COMMAND(FArenaShot(TEXT("light_p1_high"), High, HighAt, false, MakeShared<FShotState>()));
	ADD_LATENT_AUTOMATION_COMMAND(FIntoPhaseTwo(0.0));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FArenaShot(TEXT("light_p2_low"), Low, LowAt, false, MakeShared<FShotState>()));
	ADD_LATENT_AUTOMATION_COMMAND(FArenaShot(TEXT("light_p2_high"), High, HighAt, false, MakeShared<FShotState>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

// Sets up a warning ring to look at: with his AI off and you 6 m away, he winds up Judgment Slam, and the game pauses
// once the ring is 80% lit (the world still draws while paused). Logs what the ring is made of.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FPauseAtRing, FAutomationTestBase*, Test, TSharedRef<FShotState>, State);
bool FPauseAtRing::Update()
{
	UWorld* World = ShotWorld();
	APlayerCharacter* Player = World ? BossTestSmoke::SmokePlayer(World) : nullptr;
	ABossCharacter* Boss = World ? BossTestSmoke::SmokeBoss(World) : nullptr;
	FShotState& S = State.Get();
	const double Now = FPlatformTime::Seconds();
	if (S.Start <= 0.0)
	{
		S.Start = Now;
	}
	if (Now - S.Start > 30.0)
	{
		Test->AddError(TEXT("no warning ring to shoot in 30 s"));
		return true;
	}
	if (!Player || !Boss)
	{
		return false;
	}
	const UDeliveryComponent* Delivery = Boss->GetDelivery();
	if (S.ShotAt <= 0.0)
	{
		if (!BossTestSmoke::SmokeBossReady(Boss))
		{
			return false;
		}
		int32 Slam = INDEX_NONE;
		for (int32 i = 0; i < Boss->Actions.Num(); ++i)
		{
			Slam = Boss->Actions[i].Name == FName(TEXT("JudgmentSlam")) ? i : Slam;
		}
		BossTestSmoke::PlaceSmokePlayer(Player, Boss, 600.f, 0.f);
		if (Slam != INDEX_NONE && Boss->ForceAction(Slam))
		{
			S.ShotAt = Now; // forced: now wait for the ring
			Test->AddInfo(FString::Printf(TEXT("ring mesh %s, material %s"), Delivery->WarningRingMesh ? *Delivery->WarningRingMesh->GetName() : TEXT("none"),
				Delivery->WarningRingMaterial ? *Delivery->WarningRingMaterial->GetName() : TEXT("none")));
		}
		return false;
	}
	if (Delivery->GetWarningRingGlow() < 0.8f)
	{
		return false;
	}
	UGameplayStatics::SetGamePaused(World, true);
	const FString What = FString::Printf(TEXT("ring at %s, radius %.0f, glow %.2f; mesh %s, material %s"), *Delivery->GetWarningRingCentre().ToString(),
		Delivery->GetWarningRingRadius(), Delivery->GetWarningRingGlow(), Delivery->WarningRingMesh ? *Delivery->WarningRingMesh->GetName() : TEXT("none"),
		Delivery->WarningRingMaterial ? *Delivery->WarningRingMaterial->GetName() : TEXT("none"));
	UE_LOG(LogTemp, Display, TEXT("RINGSHOT %s"), *What);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShotsRing, "BossTestShots.Ring", ShotTestFlags)
bool FShotsRing::RunTest(const FString& Parameters)
{
	BossTestSmoke::SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FPauseAtRing(this, MakeShared<FShotState>()));
	ADD_LATENT_AUTOMATION_COMMAND(FArenaShot(TEXT("5_ring_player"), FVector::ZeroVector, FVector::ZeroVector, true, MakeShared<FShotState>()));
	ADD_LATENT_AUTOMATION_COMMAND(FArenaShot(TEXT("6_ring_above"), FVector(-1500.f, -900.f, 1300.f), FVector(-300.f, 0.f, 0.f), false, MakeShared<FShotState>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

// Sets up a hit on him to look at: his AI off, him in the middle facing +X, you 0.8 m in front facing him; one light
// attack, and the game pauses 0.12 s after it lands, while his hit effect plays.
struct FHitShotState
{
	double Start = 0.0;
	double HitAt = 0.0;
	int32 Step = 0;
	float Health = 0.f;
	bool bPhaseTwo = false;   // shoot it in phase two (he transforms first)
	bool bTransformAsked = false;
};

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FPauseAtHit, FAutomationTestBase*, Test, TSharedRef<FHitShotState>, State);
bool FPauseAtHit::Update()
{
	UWorld* World = ShotWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	APlayerCharacter* Player = World ? BossTestSmoke::SmokePlayer(World) : nullptr;
	ABossCharacter* Boss = World ? BossTestSmoke::SmokeBoss(World) : nullptr;
	FHitShotState& S = State.Get();
	const double Now = FPlatformTime::Seconds();
	if (S.Start <= 0.0)
	{
		S.Start = Now;
	}
	if (Now - S.Start > 40.0)
	{
		Test->AddError(FString::Printf(TEXT("no hit on him to shoot in 40 s (step %d)"), S.Step));
		return true;
	}
	if (!PC || !Player || !Boss)
	{
		return false;
	}
	const float Health = Boss->GetCombatant()->State.Health.Current;
	switch (S.Step)
	{
	case 0:
		if (!BossTestSmoke::SmokeBossReady(Boss))
		{
			return false;
		}
		if (S.bPhaseTwo && Boss->GetPhase() != 2)
		{
			if (!S.bTransformAsked)
			{
				Boss->ForceTransformation();
				S.bTransformAsked = true;
			}
			return false;
		}
		BossTestSmoke::CentreSmokeBoss(Boss);
		BossTestSmoke::PlaceSmokePlayer(Player, Boss, 80.f, 0.f);
		{
			const FRotator Facing = (Boss->GetActorLocation() - Player->GetActorLocation()).GetSafeNormal2D().Rotation();
			Player->SetActorRotation(Facing);
			PC->SetControlRotation(Facing);
		}
		S.Health = Health;
		S.Step = 1;
		return false;
	case 1:
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftMouseButton, IE_Pressed, 1.f));
		S.Step = 2;
		return false;
	case 2:
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftMouseButton, IE_Released, 0.f));
		S.Step = 3;
		return false;
	case 3:
		if (Health < S.Health - 0.5f)
		{
			S.HitAt = Now;
			S.Step = 4;
		}
		return false;
	default:
		if (Now - S.HitAt < 0.12)
		{
			return false;
		}
		UGameplayStatics::SetGamePaused(World, true);
		UE_LOG(LogTemp, Display, TEXT("HITSHOT hit for %.0f; his hit looks: %d at scale %.2f"), S.Health - Health,
			Boss->GetCombatant()->OwnHitEffects.Num(), Boss->GetCombatant()->OwnHitEffectScale);
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShotsHit, "BossTestShots.Hit", ShotTestFlags)
bool FShotsHit::RunTest(const FString& Parameters)
{
	BossTestSmoke::SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FPauseAtHit(this, MakeShared<FHitShotState>()));
	ADD_LATENT_AUTOMATION_COMMAND(FArenaShot(TEXT("7_hit_player"), FVector::ZeroVector, FVector::ZeroVector, true, MakeShared<FShotState>()));
	ADD_LATENT_AUTOMATION_COMMAND(FArenaShot(TEXT("8_hit_side"), FVector(120.f, -420.f, 200.f), FVector(40.f, 0.f, 150.f), false, MakeShared<FShotState>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShotsHitPhaseTwo, "BossTestShots.HitPhaseTwo", ShotTestFlags)
bool FShotsHitPhaseTwo::RunTest(const FString& Parameters)
{
	BossTestSmoke::SetSmokeStartAwake(true);
	const TSharedRef<FHitShotState> State = MakeShared<FHitShotState>();
	State->bPhaseTwo = true;
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FPauseAtHit(this, State));
	ADD_LATENT_AUTOMATION_COMMAND(FArenaShot(TEXT("9_hit2_player"), FVector::ZeroVector, FVector::ZeroVector, true, MakeShared<FShotState>()));
	ADD_LATENT_AUTOMATION_COMMAND(FArenaShot(TEXT("10_hit2_side"), FVector(120.f, -420.f, 230.f), FVector(40.f, 0.f, 180.f), false, MakeShared<FShotState>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif
