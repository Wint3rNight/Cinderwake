// Smoke tests that hunt feel bugs no scripted test would hit: a seeded "monkey" that mashes every input and moves
// mid-action through both phases, checking nothing gets stuck, and a detector for animation pops (a bone jumping
// between two frames) that runs alongside it. Both run on the fixed step from the same start, so a failure replays.

#include "Tests/SmokeHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

using namespace BossTestSmoke;

namespace
{
	const TCHAR* PlayerStateName(EPlayerState S)
	{
		static const TCHAR* Names[] = { TEXT("free"), TEXT("attacking"), TEXT("dodging"), TEXT("healing"), TEXT("hit react"), TEXT("knockdown"),
			TEXT("guard"), TEXT("block stun"), TEXT("guard broken"), TEXT("dead") };
		const int32 I = static_cast<int32>(S);
		return I >= 0 && I < UE_ARRAY_COUNT(Names) ? Names[I] : TEXT("?");
	}

	const TCHAR* PhaseName(EAttackPhase P)
	{
		static const TCHAR* Names[] = { TEXT("windup"), TEXT("hold"), TEXT("active"), TEXT("recovery"), TEXT("done") };
		const int32 I = static_cast<int32>(P);
		return I >= 0 && I < UE_ARRAY_COUNT(Names) ? Names[I] : TEXT("?");
	}

	// What a fighter is doing right now, for a log line: the attack and where in it, or the state.
	FString AttackContext(const UAttackComponent* Attacks, const TCHAR* Otherwise)
	{
		if (Attacks && Attacks->IsAttacking() && Attacks->GetCurrent())
		{
			const FAttackSample S = Attacks->GetSample();
			const TCHAR* Span = S.Span == EAttackSpan::LeadIn ? TEXT("lead-in") : S.Span == EAttackSpan::Tail ? TEXT("tail") : TEXT("main");
			return FString::Printf(TEXT("%s, %s, %s clip %.2f s"), *Attacks->GetCurrent()->GetName(), PhaseName(S.Phase), Span, S.ClipTime);
		}
		return Otherwise;
	}

	FString BossContext(const ABossCharacter* Boss)
	{
		return AttackContext(Boss->GetAttacks(), FBossStateMachine::StateName(Boss->GetStates().GetState()));
	}

	FString PlayerContext(const APlayerCharacter* Player)
	{
		return AttackContext(Player->GetAttacks(), PlayerStateName(Player->GetActions().GetState()));
	}
}

// Watches a few bones of one character in its mesh's own space (so walking and turning don't count) and flags a pop:
// one frame where a bone moves much further than on the frames either side of it. A fast swing moves a bone a lot on
// every frame of it, so it doesn't count; a clip that snaps to a new pose moves it once, between two quiet frames.
// Frames in or next to hit-stop are skipped: freezing the pose there is the point.
struct FPopDetector
{
	struct FBoneTrack
	{
		FName Bone;
		int32 Index = INDEX_NONE;
		float Threshold = 0.f;
		FVector Last = FVector::ZeroVector;
		float Step1 = 0.f; // how far it moved on the last frame
		float Step2 = 0.f; // and on the frame before that
	};

	struct FPop
	{
		FString Who;
		FName Bone;
		float Size = 0.f;
		float Before = 0.f;
		float After = 0.f;
		FString Context;
	};

	struct FTrack
	{
		TArray<FBoneTrack> Bones;
		int32 Frames = 0;
		int32 QuietFrames = 0; // frames since the last hit-stop
		FString Last;          // what it was doing on the last frame
		FString BeforeLast;    // and the frame before
	};

	TMap<FString, FTrack> Tracks;
	TArray<FPop> Pops;
	TArray<FString> Missing;

	// A snap of the body's core shows at a few cm; hands and feet move more anyway, so they need a bigger one.
	void Add(const FString& Who, const USkeletalMeshComponent* Mesh)
	{
		FTrack& T = Tracks.FindOrAdd(Who);
		static const TPair<const TCHAR*, float> Wanted[] = {
			{ TEXT("pelvis"), 6.f }, { TEXT("spine_03"), 6.f }, { TEXT("head"), 8.f },
			{ TEXT("hand_r"), 12.f }, { TEXT("hand_l"), 12.f }, { TEXT("foot_r"), 12.f }, { TEXT("foot_l"), 12.f } };
		for (const TPair<const TCHAR*, float>& W : Wanted)
		{
			const int32 Index = Mesh->GetBoneIndex(FName(W.Key));
			if (Index == INDEX_NONE)
			{
				Missing.Add(FString::Printf(TEXT("%s has no %s"), *Who, W.Key));
				continue;
			}
			FBoneTrack& B = T.Bones.AddDefaulted_GetRef();
			B.Bone = FName(W.Key);
			B.Index = Index;
			B.Threshold = W.Value;
		}
	}

	void Tick(const FString& Who, const ACharacter* C, const FString& Context)
	{
		FTrack* T = Tracks.Find(Who);
		const USkeletalMeshComponent* Mesh = C ? C->GetMesh() : nullptr;
		if (!T || !Mesh)
		{
			return;
		}
		const bool bFrozen = !FMath::IsNearlyEqual(C->CustomTimeDilation, 1.f) || Mesh->IsSimulatingPhysics();
		T->QuietFrames = bFrozen ? 0 : T->QuietFrames + 1;
		const TArray<FTransform>& Pose = Mesh->GetComponentSpaceTransforms();
		for (FBoneTrack& B : T->Bones)
		{
			if (!Pose.IsValidIndex(B.Index))
			{
				continue;
			}
			const FVector P = Pose[B.Index].GetLocation();
			const float Step = T->Frames >= 1 ? static_cast<float>((P - B.Last).Size()) : 0.f;
			// The last frame's step is judged now that the step after it is known.
			if (T->Frames >= 3 && T->QuietFrames >= 4 && B.Step1 > B.Threshold && B.Step1 > 3.f * FMath::Max(B.Step2, Step))
			{
				Pops.Add({ Who, B.Bone, B.Step1, B.Step2, Step, FString::Printf(TEXT("%s (frame before: %s)"), *T->Last, *T->BeforeLast) });
			}
			B.Step2 = B.Step1;
			B.Step1 = Step;
			B.Last = P;
		}
		++T->Frames;
		T->BeforeLast = T->Last;
		T->Last = Context;
	}

	// One line per place it popped (the same clip moment counts once), biggest first.
	TArray<FString> Report() const
	{
		TMap<FString, FPop> Worst;
		TMap<FString, int32> Count;
		for (const FPop& P : Pops)
		{
			const FString Key = P.Who + TEXT(" ") + P.Bone.ToString() + TEXT(": ") + P.Context;
			++Count.FindOrAdd(Key);
			FPop* W = Worst.Find(Key);
			if (!W || W->Size < P.Size)
			{
				Worst.Add(Key, P);
			}
		}
		TArray<FString> Keys;
		Worst.GetKeys(Keys);
		Keys.Sort([&Worst](const FString& A, const FString& B) { return Worst[A].Size > Worst[B].Size; });
		TArray<FString> Lines;
		for (const FString& K : Keys)
		{
			const FPop& P = Worst[K];
			Lines.Add(FString::Printf(TEXT("%s %s moved %.0f cm in one frame (%.1f before, %.1f after, seen %d times): %s"), *P.Who, *P.Bone.ToString(),
				P.Size, P.Before, P.After, Count[K], *P.Context));
		}
		return Lines;
	}
};

// ---- The monkey: mashing and moving mid-action through both phases ----

struct FMonkeyWatch
{
	bool bSameFight = false;
	double Start = 0.0;
	double PhaseStart = 0.0;
	double NextAction = 0.0;
	double NextCheck = 0.0;
	double CheckStart = 0.0;
	int32 Phase = 0;         // 0 phase one, 1 into phase two, 2 phase two, 3 done
	bool bChecking = false;  // hands off, waiting for control to come back
	FRandomStream Rng{ SmokeSeed + 1 };
	TMap<FKey, double> HeldUntil;
	TSet<FKey> MoveKeys;
	int32 Presses = 0;
	int32 Checks = 0;
	float LongestWait = 0.f;
	FString LongestWaitWhat;
	FString WaitWhat;        // what you were doing at the start of this hands-off wait
	TMap<FString, int32> StatesSeen;
	int32 Timeouts = 0;
	FPopDetector Pops;
};

// A seeded bot plays the fight for 90 game seconds in each phase: lights, heavies held and tapped, dodges, guard, heal,
// sprint and lock-on, in bursts and on top of each other, while it steers at him and away. It can't die and he can't
// die. Every 12 s it lets go of everything, and control must come back (free, or up from a knockdown) within 4 s. Both
// stay inside the arena and on the floor, his states never time out, and any animation pops are logged.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FMonkeyPlays, FAutomationTestBase*, Test, TSharedRef<FMonkeyWatch>, Watch);
bool FMonkeyPlays::Update()
{
	FMonkeyWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	if (!PC || !Player || !Boss)
	{
		Test->AddError(TEXT("no player, boss or controller"));
		return true;
	}
	const double Now = World->GetTimeSeconds();
	if (W.Start <= 0.0 && !StartSameFight(W.bSameFight, World, Boss))
	{
		return false;
	}
	auto Key = [PC, &W](const FKey& K, bool bDown)
	{
		PC->InputKey(FInputKeyEventArgs::CreateSimulated(K, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f));
		W.Presses += bDown ? 1 : 0;
	};
	auto ReleaseAll = [&]()
	{
		for (const TPair<FKey, double>& H : W.HeldUntil)
		{
			Key(H.Key, false);
		}
		W.HeldUntil.Reset();
		for (const FKey& K : W.MoveKeys)
		{
			Key(K, false);
		}
		W.MoveKeys.Reset();
	};
	if (W.Start <= 0.0)
	{
		W.Start = W.PhaseStart = W.NextAction = Now;
		W.NextCheck = Now + 12.0;
		W.Timeouts = Boss->GetStates().GetTimeoutCount();
		if (!Boss->bAIEnabled)
		{
			Boss->ToggleAI();
		}
		W.Pops.Add(TEXT("Feng Mao"), Player->GetMesh());
		W.Pops.Add(TEXT("Sevarog"), Boss->GetMesh());
		for (const FString& M : W.Pops.Missing)
		{
			Test->AddWarning(M);
		}
	}
	if (Now - W.Start > 400.0)
	{
		ReleaseAll();
		Test->AddError(FString::Printf(TEXT("ran out of time in phase %d"), W.Phase));
		return true;
	}

	// Neither of them can die: the point is everything else.
	UCombatantComponent* Mine = Player->FindComponentByClass<UCombatantComponent>();
	Mine->State.Health.Current = Mine->State.Health.Max();
	UCombatantComponent* His = Boss->FindComponentByClass<UCombatantComponent>();
	if (W.Phase == 2)
	{
		His->State.Health.Current = FMath::Max(His->State.Health.Current, 400.f);
	}

	// What's checked every frame.
	const FVector Centre = Boss->GetArenaCentre();
	for (const ACharacter* C : { static_cast<const ACharacter*>(Player), static_cast<const ACharacter*>(Boss) })
	{
		const FVector At = C->GetActorLocation();
		if (At.ContainsNaN() || FVector::Dist2D(At, Centre) > Boss->ArenaRadius + 200.f || At.Z < Centre.Z - 200.f)
		{
			Test->AddError(FString::Printf(TEXT("%s left the arena or the floor at %.0f %.0f %.0f (%s)"), *C->GetName(), At.X, At.Y, At.Z,
				C == Player ? *PlayerContext(Player) : *BossContext(Boss)));
			ReleaseAll();
			return true;
		}
	}
	const float Stamina = Player->GetActions().Stamina.Current;
	if (!FMath::IsFinite(Stamina) || Stamina < -0.01f || Stamina > Player->GetActions().Stamina.Max + 0.01f)
	{
		Test->AddError(FString::Printf(TEXT("stamina out of range: %.1f"), Stamina));
	}
	++W.StatesSeen.FindOrAdd(PlayerStateName(Player->GetActions().GetState()));
	W.Pops.Tick(TEXT("Feng Mao"), Player, PlayerContext(Player));
	W.Pops.Tick(TEXT("Sevarog"), Boss, BossContext(Boss));

	// The phases: 90 s of phase one (he may cross the threshold on his own), then phase two for 90 s.
	if (W.Phase == 0 && (Now - W.PhaseStart > 90.0 || Boss->GetPhase() == 2 || Boss->IsTransforming()))
	{
		ReleaseAll();
		W.bChecking = false;
		if (Boss->GetPhase() == 1 && !Boss->IsTransforming())
		{
			Boss->ForceTransformation();
		}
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
		W.PhaseStart = W.NextAction = Now;
		W.NextCheck = Now + 12.0;
		return false;
	}
	if (W.Phase == 2 && Now - W.PhaseStart > 90.0)
	{
		ReleaseAll();
		Test->AddInfo(FString::Printf(TEXT("%d presses, %d hands-off checks, longest wait for control %.2f s (%s)"), W.Presses, W.Checks,
			W.LongestWait, *W.LongestWaitWhat));
		FString States;
		for (const TPair<FString, int32>& It : W.StatesSeen)
		{
			States += FString::Printf(TEXT("%s %d, "), *It.Key, It.Value);
		}
		UE_LOG(LogBossTest, Display, TEXT("BossTest monkey: %d presses, %d checks, longest wait %.2f s (%s); frames by state: %s"), W.Presses, W.Checks,
			W.LongestWait, *W.LongestWaitWhat, *States);
		const TArray<FString> Report = W.Pops.Report();
		UE_LOG(LogBossTest, Display, TEXT("BossTest pops: %d frames, %d places"), W.Pops.Pops.Num(), Report.Num());
		for (const FString& Line : Report)
		{
			UE_LOG(LogBossTest, Display, TEXT("BossTest pop: %s"), *Line);
		}
		Test->TestEqual(TEXT("no state of his timed out"), Boss->GetStates().GetTimeoutCount(), W.Timeouts);
		return true;
	}

	// Hands off: control has to come back.
	if (W.bChecking)
	{
		const EPlayerState S = Player->GetActions().GetState();
		const float Waited = static_cast<float>(Now - W.CheckStart);
		if (S == EPlayerState::Free)
		{
			if (Waited > W.LongestWait)
			{
				W.LongestWait = Waited;
				W.LongestWaitWhat = W.WaitWhat;
			}
			W.bChecking = false;
			W.NextCheck = Now + 12.0;
			W.NextAction = Now + 0.2;
			++W.Checks;
			return false;
		}
		if (Waited > 4.f)
		{
			Test->AddError(FString::Printf(TEXT("hands off for 4 s and still %s (%s); he was %s"), PlayerStateName(S), *PlayerContext(Player), *BossContext(Boss)));
			W.bChecking = false;
			W.NextCheck = Now + 12.0;
		}
		return false;
	}
	if (Now >= W.NextCheck)
	{
		ReleaseAll();
		W.bChecking = true;
		W.CheckStart = Now;
		W.WaitWhat = PlayerContext(Player);
		return false;
	}

	// Let go of held keys whose time is up.
	for (auto It = W.HeldUntil.CreateIterator(); It; ++It)
	{
		if (Now >= It.Value())
		{
			Key(It.Key(), false);
			It.RemoveCurrent();
		}
	}
	// Mostly face him, so the attacks are aimed; sometimes turn away.
	const float ToHim = (Boss->GetActorLocation() - Player->GetActorLocation()).Rotation().Yaw;
	if (Now < W.NextAction)
	{
		return false;
	}
	if (!Player->IsLockedOn())
	{
		PC->SetControlRotation(FRotator(0.f, ToHim + (W.Rng.FRand() < 0.8f ? W.Rng.FRandRange(-30.f, 30.f) : W.Rng.FRandRange(90.f, 270.f)), 0.f));
	}
	auto Tap = [&](const FKey& K) { Key(K, true); Key(K, false); };
	auto Hold = [&](const FKey& K, double For)
	{
		if (!W.HeldUntil.Contains(K))
		{
			Key(K, true);
			W.HeldUntil.Add(K, Now + For);
		}
	};
	const float Roll = W.Rng.FRand();
	if (Roll < 0.25f)
	{
		Tap(EKeys::LeftMouseButton);
	}
	else if (Roll < 0.33f)
	{
		Tap(EKeys::RightMouseButton);
	}
	else if (Roll < 0.38f)
	{
		// the charged heavy: both buttons together, in either order
		const bool bHeavyFirst = W.Rng.FRand() < 0.5f;
		Tap(bHeavyFirst ? EKeys::RightMouseButton : EKeys::LeftMouseButton);
		Tap(bHeavyFirst ? EKeys::LeftMouseButton : EKeys::RightMouseButton);
	}
	else if (Roll < 0.56f)
	{
		Tap(EKeys::SpaceBar);
	}
	else if (Roll < 0.64f)
	{
		Hold(EKeys::Q, W.Rng.FRandRange(0.2f, 2.5f));
	}
	else if (Roll < 0.68f)
	{
		Tap(EKeys::E);
	}
	else if (Roll < 0.73f)
	{
		Hold(EKeys::LeftShift, W.Rng.FRandRange(0.3f, 3.f));
	}
	else if (Roll < 0.89f)
	{
		// A new direction: any of the four keys, alone or in pairs, or none.
		static const FKey Dirs[] = { EKeys::W, EKeys::A, EKeys::S, EKeys::D };
		for (const FKey& K : Dirs)
		{
			const bool bWant = W.Rng.FRand() < 0.35f;
			if (bWant != W.MoveKeys.Contains(K))
			{
				Key(K, bWant);
				bWant ? (void)W.MoveKeys.Add(K) : (void)W.MoveKeys.Remove(K);
			}
		}
	}
	else if (Roll < 0.91f)
	{
		Tap(EKeys::Tab);
	}
	else
	{
		// A mash: five quick presses of light, heavy and dodge in a row.
		static const FKey Mash[] = { EKeys::LeftMouseButton, EKeys::RightMouseButton, EKeys::SpaceBar };
		for (int32 i = 0; i < 5; ++i)
		{
			Tap(Mash[W.Rng.RandRange(0, 2)]);
		}
	}
	W.NextAction = Now + W.Rng.FRandRange(0.03f, 0.4f);
	return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeMonkey, "BossTest.Smoke.MonkeyMashes", SmokeTestFlags)
bool FSmokeMonkey::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FMonkeyPlays(this, MakeShared<FMonkeyWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndFixedStep());
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

// ---- Every one of his moves, watched for pops ----

struct FPopSweepWatch
{
	bool bSameFight = false;
	double Start = 0.0;
	double MoveStart = 0.0;
	double QuietSince = -1.0;
	int32 Phase = 0;   // 0 phase one, 1 into phase two, 2 phase two, 3 done
	int32 Action = 0;
	int32 Variant = 0;
	bool bRunning = false;
	int32 Moves = 0;
	FPopDetector Pops;
};

// With his AI off, forces every version of every action he has, in phase one and then phase two, with you standing
// 3 m in front of him (immune). Each move has to finish and settle. Any pop in his animation is listed for a person to
// look at: a clip that doesn't join the next one, or a recovery that suddenly plays much faster than the swing before
// it, shows as his feet or body jumping between two frames, but only eyes can say whether it reads as wrong.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FPopSweep, FAutomationTestBase*, Test, TSharedRef<FPopSweepWatch>, Watch);
bool FPopSweep::Update()
{
	FPopSweepWatch& W = Watch.Get();
	UWorld* World = PlayWorld();
	APlayerCharacter* Player = SmokePlayer(World);
	ABossCharacter* Boss = SmokeBoss(World);
	if (!Player || !Boss)
	{
		Test->AddError(TEXT("no player or boss"));
		return true;
	}
	const double Now = World->GetTimeSeconds();
	if (W.Start <= 0.0 && !StartSameFight(W.bSameFight, World, Boss))
	{
		return false;
	}
	if (W.Start <= 0.0)
	{
		W.Start = Now;
		W.Pops.Add(TEXT("Sevarog"), Boss->GetMesh());
	}
	if (Now - W.Start > 900.0)
	{
		Test->AddError(FString::Printf(TEXT("ran out of time in phase %d at action %d"), W.Phase, W.Action));
		return true;
	}
	Player->FindComponentByClass<UCombatantComponent>()->State.bImmune = true;
	UCombatantComponent* His = Boss->FindComponentByClass<UCombatantComponent>();
	His->State.Health.Current = FMath::Max(His->State.Health.Current, W.Phase == 0 ? Boss->PhaseTransitionHealth() + 500.f : 1000.f);
	W.Pops.Tick(TEXT("Sevarog"), Boss, BossContext(Boss));

	const EBossState S = Boss->GetStates().GetState();
	const bool bSettled = S == EBossState::Paused || S == EBossState::Evaluate || S == EBossState::Neutral;
	if (W.Phase == 1)
	{
		if (Boss->GetPhase() == 2 && !Boss->IsTransforming() && SmokeBossReady(Boss))
		{
			W.Phase = 2;
			W.Action = W.Variant = 0;
		}
		return false;
	}
	if (W.bRunning)
	{
		// A move is over once he's been settled for half a second (a string he goes on into counts as the same move).
		W.QuietSince = bSettled ? (W.QuietSince < 0.0 ? Now : W.QuietSince) : -1.0;
		if (W.QuietSince >= 0.0 && Now - W.QuietSince >= 0.5)
		{
			W.bRunning = false;
		}
		else if (Now - W.MoveStart > 20.0)
		{
			Test->AddError(FString::Printf(TEXT("%s version %d never settled (%s)"), *Boss->Actions[W.Action].Name.ToString(), W.Variant, *BossContext(Boss)));
			W.bRunning = false;
		}
		if (!W.bRunning)
		{
			// Next version, or the next action.
			if (++W.Variant >= FMath::Max(1, Boss->Actions[W.Action].Variants.Num()))
			{
				W.Variant = 0;
				++W.Action;
			}
		}
		return false;
	}
	if (W.Action >= Boss->Actions.Num())
	{
		if (W.Phase == 0)
		{
			Boss->ForceTransformation();
			W.Phase = 1;
			return false;
		}
		const TArray<FString> Report = W.Pops.Report();
		UE_LOG(LogBossTest, Display, TEXT("BossTest pop sweep: %d moves, %d pops in %d places"), W.Moves, W.Pops.Pops.Num(), Report.Num());
		for (const FString& Line : Report)
		{
			UE_LOG(LogBossTest, Display, TEXT("BossTest pop: %s"), *Line);
			Test->AddInfo(FString::Printf(TEXT("pop: %s"), *Line));
		}
		return true;
	}
	if (!SmokeBossReady(Boss))
	{
		return false;
	}
	CentreSmokeBoss(Boss);
	PlaceSmokePlayer(Player, Boss, 300.f, 0.f);
	if (Boss->ForceAction(W.Action, Boss->Actions[W.Action].Variants.Num() > 1 ? W.Variant : -1))
	{
		++W.Moves;
		W.bRunning = true;
		W.MoveStart = Now;
		W.QuietSince = -1.0;
	}
	else
	{
		Test->AddInfo(FString::Printf(TEXT("%s version %d wouldn't start"), *Boss->Actions[W.Action].Name.ToString(), W.Variant));
		W.Variant = 0;
		++W.Action;
	}
	return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokePopSweep, "BossTest.Smoke.PopSweep", SmokeTestFlags)
bool FSmokePopSweep::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FPopSweep(this, MakeShared<FPopSweepWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndFixedStep());
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif
