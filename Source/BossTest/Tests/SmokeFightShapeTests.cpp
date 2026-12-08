// A competent bot fights the whole encounter, and the test logs the fight's shape against the spec's balance targets
// (section 18): how long the kill takes, how often he staggers, what hits you, how often the bot would have died, how
// much of his time he spends attacking and how often he repeats himself. The bot can't die: each time it would have,
// it's counted and its health refilled, so the fight always runs to his death. It reacts faster than a person (it
// reads his timeline, not his tells), so its fight is the short end of what a player who knows him would see.

#include "Tests/SmokeHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

using namespace BossTestSmoke;

struct FFightBotWatch
{
	bool bSameFight = false;
	double Start = 0.0;
	double PhaseTwoAt = -1.0;
	double DodgeUntil = -1.0;      // the hit this dodge is for has opened by then
	double ReleaseSideAt = -1.0;
	double NextSwing = 0.0;
	double NextHeal = 0.0;
	FKey SideKey;
	bool bForward = false;
	bool bPendingDodge = false;
	int32 Side = 1;
	int32 Staggers = 0;
	bool bWasStaggered = false;
	int32 HisAttacks = 0;
	int32 Repeats = 0;
	FString LastAttack;
	const UAttackDefinition* Last = nullptr;
	float LastHealth = -1.f;
	float DamageTaken = 0.f;
	TMap<FString, int32> HitsBy;
	TMap<FString, float> HisTime;
	int32 Dodges = 0;
	int32 Swings = 0;
	int32 Heals = 0;
	int32 Timeouts = 0;
	int32 Heavies = 0;
	int32 DodgeAttacks = 0;
	double DodgedAt = -1.0;
	bool bDodgeAnswered = true;
	TArray<FString> Deaths;    // when and where the bot would have died
};

// Section 18's targets: a player who knows him takes 3-5 minutes, and he staggers about once every 60-90 s.
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FFightBot, FAutomationTestBase*, Test, TSharedRef<FFightBotWatch>, Watch);
bool FFightBot::Update()
{
	FFightBotWatch& W = Watch.Get();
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
	auto Key = [PC](const FKey& K, bool bDown) { PC->InputKey(FInputKeyEventArgs::CreateSimulated(K, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f)); };
	auto Tap = [&](const FKey& K) { Key(K, true); Key(K, false); };
	UCombatantComponent* Mine = Player->FindComponentByClass<UCombatantComponent>();
	if (W.Start <= 0.0)
	{
		W.Start = Now;
		W.Timeouts = Boss->GetStates().GetTimeoutCount();
		W.LastHealth = Mine->State.Health.Current;
		Mine->State.Health.Floor = 1.f; // damage stops at 1: the death is counted below instead
		if (!Boss->bAIEnabled)
		{
			Boss->ToggleAI();
		}
		PlaceSmokePlayer(Player, Boss, 400.f, 0.f);
	}
	const bool bPlayerDead = Mine->IsDead();
	const bool bBossDead = Boss->GetStates().GetState() == EBossState::Dead;
	if (bPlayerDead || bBossDead || Now - W.Start > 1200.0)
	{
		for (const FKey& K : { EKeys::W, EKeys::A, EKeys::D })
		{
			Key(K, false);
		}
		const double Length = Now - W.Start;
		const double PhaseOne = W.PhaseTwoAt > 0.0 ? W.PhaseTwoAt - W.Start : Length;
		FString Hits, Time;
		for (const TPair<FString, int32>& It : W.HitsBy)
		{
			Hits += FString::Printf(TEXT("%s %d, "), *It.Key, It.Value);
		}
		float Total = 0.f;
		for (const TPair<FString, float>& It : W.HisTime)
		{
			Total += It.Value;
		}
		for (const TPair<FString, float>& It : W.HisTime)
		{
			Time += FString::Printf(TEXT("%s %.0f%%, "), *It.Key, Total > 0.f ? 100.f * It.Value / Total : 0.f);
		}
		const FString Outcome = bBossDead ? FString::Printf(TEXT("he died, the bot having 'died' %d times (%s)"), W.Deaths.Num(), *FString::Join(W.Deaths, TEXT(", ")))
			: bPlayerDead ? TEXT("the bot really died (it shouldn't be able to)") : TEXT("no end in 20 min");
		const FString Lines[] = {
			FString::Printf(TEXT("%s after %.0f s (%d:%02d): phase one %.0f s, phase two %.0f s"), *Outcome, Length, static_cast<int32>(Length) / 60,
				static_cast<int32>(Length) % 60, PhaseOne, W.PhaseTwoAt > 0.0 ? Now - W.PhaseTwoAt : 0.0),
			FString::Printf(TEXT("he staggered %d times (one per %.0f s); he started %d attacks, %d of them the same as the one before"), W.Staggers,
				W.Staggers > 0 ? Length / W.Staggers : 0.0, W.HisAttacks, W.Repeats),
			FString::Printf(TEXT("the bot took %.0f damage: %s"), W.DamageTaken, *Hits),
			FString::Printf(TEXT("the bot dodged %d times, answered %d dodges with the dodge attack, swung %d lights and %d heavies, healed %d times"),
				W.Dodges, W.DodgeAttacks, W.Swings, W.Heavies, W.Heals),
			FString::Printf(TEXT("his time: %s"), *Time) };
		for (const FString& L : Lines)
		{
			Test->AddInfo(L);
			UE_LOG(LogBossTest, Display, TEXT("BossTest fight shape: %s"), *L);
		}
		Test->TestTrue(TEXT("he died within 20 minutes"), bBossDead);
		Test->TestEqual(TEXT("no state of his timed out"), Boss->GetStates().GetTimeoutCount(), W.Timeouts);
		return true;
	}

	// The record.
	const float Dt = 1.f / 60.f;
	const EBossState S = Boss->GetStates().GetState();
	W.HisTime.FindOrAdd(FBossStateMachine::StateName(S)) += Dt;
	if (Boss->GetPhase() == 2 && W.PhaseTwoAt < 0.0)
	{
		W.PhaseTwoAt = Now;
	}
	const bool bStaggered = S == EBossState::Stagger;
	W.Staggers += bStaggered && !W.bWasStaggered ? 1 : 0;
	W.bWasStaggered = bStaggered;
	const UAttackComponent* Attacks = Boss->GetAttacks();
	const UAttackDefinition* Current = Attacks->IsAttacking() ? Attacks->GetCurrent() : nullptr;
	if (Current && Current != W.Last)
	{
		++W.HisAttacks;
		const FString Name = Current->GetName();
		W.Repeats += Name == W.LastAttack ? 1 : 0;
		W.LastAttack = Name;
	}
	W.Last = Current;
	float Health = Mine->State.Health.Current;
	if (Health < W.LastHealth - 0.5f)
	{
		W.DamageTaken += W.LastHealth - Health;
		++W.HitsBy.FindOrAdd(Current ? Current->GetName() : FString(TEXT("his magic")));
	}
	if (Health <= 1.5f)
	{
		W.Deaths.Add(FString::Printf(TEXT("%.0f s, phase %d, by %s"), Now - W.Start, Boss->GetPhase(), Current ? *Current->GetName() : TEXT("his magic")));
		Mine->State.Health.Current = Health = Mine->State.Health.Max();
	}
	W.LastHealth = Health;

	// The bot. Locked on, so the camera and the keys are always about him.
	if (!Player->IsLockedOn() && S != EBossState::Transformation)
	{
		Tap(EKeys::Tab);
	}
	const float Edge = SmokeEdge(Player, Boss);
	const EPlayerState PS = Player->GetActions().GetState();
	if (W.ReleaseSideAt > 0.0 && Now >= W.ReleaseSideAt)
	{
		Key(W.SideKey, false);
		W.ReleaseSideAt = -1.0;
	}
	if (W.bPendingDodge)
	{
		Tap(EKeys::SpaceBar);
		W.bPendingDodge = false;
		++W.Dodges;
		W.DodgedAt = Now;
		W.bDodgeAnswered = false;
		return false;
	}
	// The dodge attack: a light 0.55 s into the dodge comes out as its quick combo, with a lunge that reaches him from
	// his side. A second press 0.35 s later adds the finisher.
	const float Stamina = Player->GetActions().Stamina.Current;
	if (!W.bDodgeAnswered && Now - W.DodgedAt >= 0.55)
	{
		W.bDodgeAnswered = true;
		if (Edge < 400.f && Stamina > 30.f && !(Attacks->GetTimeToActive() >= 0.f && Attacks->GetTimeToActive() < 0.5f))
		{
			Tap(EKeys::LeftMouseButton);
			++W.DodgeAttacks;
			W.NextSwing = Now + 0.35;
		}
		return false;
	}
	// Dodge sideways just before each of his hits opens, if it could reach you (one dodge per hit).
	const float ToActive = Attacks->GetTimeToActive();
	if (ToActive >= 0.f && ToActive <= 0.12f && Now > W.DodgeUntil && Edge < 600.f && Mine->State.Health.Current > 0.f)
	{
		if (W.bForward)
		{
			Key(EKeys::W, false);
			W.bForward = false;
		}
		W.SideKey = W.Side > 0 ? EKeys::D : EKeys::A;
		W.Side = -W.Side;
		Key(W.SideKey, true);
		W.ReleaseSideAt = Now + 0.35;
		W.bPendingDodge = true; // the direction first, the dodge on the next frame
		W.DodgeUntil = Now + ToActive + 0.1;
		return false;
	}
	// Punish his recovery and his stagger with lights, while there's stamina to dodge after.
	const bool bOpening = (Current && Attacks->GetSample().Phase == EAttackPhase::Recovery) || bStaggered;
	if (bOpening && Edge < 220.f && Stamina > 35.f && Now >= W.NextSwing && (PS == EPlayerState::Free || PS == EPlayerState::Attacking))
	{
		// A heavy when his recovery leaves time for it (its hit comes 0.44 s in) and there's stamina to dodge after;
		// otherwise lights. On his stagger a light is the finishing blow.
		if (!bStaggered && Attacks->GetTimeLeft() > 1.f && Stamina > 70.f && PS == EPlayerState::Free)
		{
			Tap(EKeys::RightMouseButton);
			++W.Heavies;
			W.NextSwing = Now + 1.f;
		}
		else
		{
			Tap(EKeys::LeftMouseButton);
			++W.Swings;
			W.NextSwing = Now + 0.3;
		}
	}
	// Heal below 45% when he's far off or busy recovering.
	const float MaxHealth = Mine->State.Health.Max();
	if (Health < 0.45f * MaxHealth && Now >= W.NextHeal && PS == EPlayerState::Free && Player->GetActions().GetHealCharges() > 0 && (Edge > 600.f || bOpening))
	{
		Tap(EKeys::E);
		++W.Heals;
		W.NextHeal = Now + 3.0;
	}
	// Close in when he's not about to swing; hold your ground up close.
	const bool bWantForward = Edge > 180.f && !(ToActive >= 0.f && ToActive < 0.6f) && S != EBossState::Transformation;
	if (bWantForward != W.bForward && W.ReleaseSideAt < 0.0)
	{
		Key(EKeys::W, bWantForward);
		W.bForward = bWantForward;
	}
	return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmokeFightShape, "BossTest.Smoke.FightShape", SmokeTestFlags)
bool FSmokeFightShape::RunTest(const FString& Parameters)
{
	SetSmokeStartAwake(true);
	ADD_LATENT_AUTOMATION_COMMAND(FEditorLoadMap(TEXT("/Game/BossTest/BossArena")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
	ADD_LATENT_AUTOMATION_COMMAND(FFightBot(this, MakeShared<FFightBotWatch>()));
	ADD_LATENT_AUTOMATION_COMMAND(FEndFixedStep());
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif
