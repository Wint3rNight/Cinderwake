// Feng Mao's attack assets as built. The rule tests fake the chain flag, so this checks the real chain points:
// each comes after its own hit window, and chaining never frees you earlier than finishing.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Combat/AttackDefinition.h"
#include "Combat/AttackTimeline.h"
#include "Combat/Delivery.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Particles/ParticleSystem.h"
#include "Boss/BossCharacter.h"
#include "Combat/CombatantComponent.h"
#include "Player/PlayerActions.h"
#include "Player/PlayerCharacter.h"

namespace
{
	constexpr EAutomationTestFlags AttackDataTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	const UAttackDefinition* LoadAttack(const TCHAR* Name)
	{
		return LoadObject<UAttackDefinition>(nullptr, *FString::Printf(TEXT("/Game/BossTest/Attacks/Player/%s.%s"), Name, Name));
	}

	// The least time between two of his hits: your second dodge plus 0.20 s to react, so a player who dodged one hit can
	// always dodge the next. It's read from BP_FengMao, so moving his second dodge later fails every combo it breaks.
	float MinHitGap()
	{
		const UClass* Class = LoadClass<APlayerCharacter>(nullptr, TEXT("/Game/BossTest/BP_FengMao.BP_FengMao_C"));
		const APlayerCharacter* Player = Class ? Class->GetDefaultObject<APlayerCharacter>() : nullptr;
		return (Player ? Player->Rules.ReDodgeAt : FPlayerTuning().ReDodgeAt) + 0.20f;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAttackDataChainPoints, "BossTest.Data.ChainPoints", AttackDataTestFlags)
bool FAttackDataChainPoints::RunTest(const FString& Parameters)
{
	// Each attack, the light that follows it in its line, its chain point, and the heavy that follows it (heavy 2 after
	// heavy 1, the charged heavy and the slam; heavy 1 after everything else).
	struct FEdge { const TCHAR* Attack; const TCHAR* NextLight; const TCHAR* ChainFrom; const TCHAR* NextHeavy = TEXT("DA_Heavy"); };
	const FEdge Edges[] = {
		{ TEXT("DA_Light1"), TEXT("DA_Light2"), TEXT("0.38") },
		{ TEXT("DA_Light2"), TEXT("DA_Light3"), TEXT("0.32") },
		{ TEXT("DA_Light3"), TEXT("DA_Light4"), TEXT("0.34") },
		{ TEXT("DA_Light4"), TEXT("DA_Light1"), TEXT("0.45") },
		{ TEXT("DA_SprintAttack"), TEXT("DA_Light2"), TEXT("0.55") },
		{ TEXT("DA_DodgeLight1"), TEXT("DA_DodgeLight2"), TEXT("0.32") },
		{ TEXT("DA_DodgeLight2"), TEXT("DA_Light2"), TEXT("0.55") },
		{ TEXT("DA_Heavy"), TEXT("DA_Light1"), TEXT("0.95"), TEXT("DA_Heavy2") },
		{ TEXT("DA_Heavy2"), TEXT("DA_Light1"), TEXT("0.95") },
		{ TEXT("DA_DodgeHeavy"), TEXT("DA_Light1Rise"), TEXT("1.05"), TEXT("DA_Heavy2") },
		{ TEXT("DA_Light1Rise"), TEXT("DA_Light2"), TEXT("0.51") },
	};
	const UAttackDefinition* Heavy = LoadAttack(TEXT("DA_Heavy"));
	if (!TestNotNull(TEXT("DA_Heavy exists"), Heavy))
	{
		return false;
	}
	for (const FEdge& E : Edges)
	{
		const UAttackDefinition* A = LoadAttack(E.Attack);
		const UAttackDefinition* Next = LoadAttack(E.NextLight);
		if (!TestNotNull(FString::Printf(TEXT("%s exists"), E.Attack), A) || !TestNotNull(FString::Printf(TEXT("%s exists"), E.NextLight), Next))
		{
			continue;
		}
		const FAttackTiming T = A->GetTiming();
		TestEqual(FString::Printf(TEXT("%s: chain point %s s"), E.Attack, E.ChainFrom), T.ChainFrom, FCString::Atof(E.ChainFrom), 0.005f);
		TestTrue(FString::Printf(TEXT("%s: the chain point (%.2f) comes after its own hit window (%.2f)"), E.Attack, T.ChainFrom, T.Windup + T.Active),
			T.ChainFrom > T.Windup + T.Active);
		TestTrue(FString::Printf(TEXT("%s: chaining into %s never frees you earlier"), E.Attack, E.NextLight), T.ChainFrom + Next->GetTiming().Total() > T.Total());
		const UAttackDefinition* NextHeavy = LoadAttack(E.NextHeavy);
		TestTrue(FString::Printf(TEXT("%s: nor does chaining into %s"), E.Attack, E.NextHeavy), NextHeavy && T.ChainFrom + NextHeavy->GetTiming().Total() > T.Total());
		TestTrue(FString::Printf(TEXT("%s: the chain point comes before free, or a held attack could never fire"), E.Attack), T.ChainFrom < T.Total());
	}

	// Every player attack has its clip, on Feng Mao's skeleton, and its markers fit the clip. Borrowed clips live in the
	// git-ignored /Game/Retargeted (Scripts/build_borrowed_clips.py); without them this fails by name. (A blend-in longer
	// than the windup is allowed: the sweep follows the real pose.)
	const UAttackDefinition* Reference = LoadAttack(TEXT("DA_Light1"));
	const USkeleton* Skeleton = Reference && Reference->Clip ? Reference->Clip->GetSkeleton() : nullptr;
	for (const TCHAR* Name : { TEXT("DA_Light1"), TEXT("DA_Light2"), TEXT("DA_Light3"), TEXT("DA_Light4"), TEXT("DA_Heavy"), TEXT("DA_Heavy2"),
		TEXT("DA_ChargedHeavy"), TEXT("DA_DodgeLight1"), TEXT("DA_DodgeLight2"), TEXT("DA_DodgeHeavy"), TEXT("DA_SprintAttack"), TEXT("DA_Light1Rise"),
		TEXT("DA_Riposte") })
	{
		const UAttackDefinition* A = LoadAttack(Name);
		if (!TestNotNull(FString::Printf(TEXT("%s exists"), Name), A) || !TestNotNull(FString::Printf(TEXT("%s has its clip"), Name), A->Clip.Get()))
		{
			continue;
		}
		TestTrue(FString::Printf(TEXT("%s: on Feng Mao's skeleton"), Name), A->Clip->GetSkeleton() == Skeleton);
		TestTrue(FString::Printf(TEXT("%s: its clip end (%.2f) fits the clip (%.2f)"), Name, A->ClipEnd, A->Clip->GetPlayLength()), A->ClipEnd <= A->Clip->GetPlayLength() + 0.01f);
	}
	const UAttackDefinition* Heavy2 = LoadAttack(TEXT("DA_Heavy2"));
	TestTrue(TEXT("DA_Heavy2 has no branch (it never charges)"), Heavy2 && Heavy2->BranchAt < 0.f && !Heavy2->BranchVariant);
	// The finishing blow: Kwang's crash from its crouch, a guaranteed hit on him with no lunge, no chain point, no poise
	// and no stamina. Its blade is tuned to cross his slumped chest.
	const UAttackDefinition* Riposte = LoadAttack(TEXT("DA_Riposte"));
	const UAttackDefinition* ChargedClip = LoadAttack(TEXT("DA_ChargedHeavy"));
	if (TestNotNull(TEXT("DA_Riposte exists"), Riposte) && ChargedClip)
	{
		const UAttackDefinition* Charged = ChargedClip;
		const FAttackTiming R = Riposte->GetTiming();
		TestEqual(TEXT("the finishing blow strikes 0.40 s after the press"), R.Windup, 0.40f, 0.005f);
		TestEqual(TEXT("and frees you at 1.40"), R.Total(), 1.40f, 0.005f);
		TestTrue(TEXT("Kwang's crash, from its crouch"), Riposte->Clip && Riposte->Clip->GetName() == TEXT("Kwang_Ability_R_Mirrored") && Riposte->ClipStartAt == 0.f);
		TestTrue(TEXT("no longer the charged heavy's clip"), Riposte->Clip != Charged->Clip);
		TestTrue(TEXT("250 damage, no poise, no stamina, 0.20 s hit-stop"), Riposte->Damage == 250.f && Riposte->PoiseDamage == 0.f
			&& Riposte->StaminaCost == 0.f && FMath::IsNearlyEqual(Riposte->HitStop, 0.20f));
		TestTrue(TEXT("a guaranteed hit, no lunge, no chain point"), Riposte->bStrikesTarget && Riposte->LungeCap == 0.f && R.ChainFrom < 0.f);
	}

	// The charged heavy restarts its own timeline at the heavy's branch, so check it from the press.
	const UAttackDefinition* Charged = LoadAttack(TEXT("DA_ChargedHeavy"));
	const UAttackDefinition* Light1 = LoadAttack(TEXT("DA_Light1"));
	if (TestNotNull(TEXT("DA_ChargedHeavy exists"), Charged) && TestNotNull(TEXT("DA_Light1 exists"), Light1))
	{
		const float At = Heavy->BranchAt;
		const FAttackTiming C = Charged->GetTiming();
		TestEqual(TEXT("charged heavy: decided 0.15 s after the press"), At, 0.15f, 0.005f);
		TestEqual(TEXT("charged heavy: the strike 0.88 s after the press"), At + C.Windup, 0.88f, 0.005f);
		TestEqual(TEXT("charged heavy: its chain point 1.31 s after the press"), At + C.ChainFrom, 1.31f, 0.005f);
		TestEqual(TEXT("charged heavy: free 1.78 s after the press"), At + C.Total(), 1.78f, 0.005f);
		TestTrue(TEXT("charged heavy: the chain point after its hit and before free"), C.ChainFrom > C.Windup + C.Active && C.ChainFrom < C.Total());
		TestTrue(TEXT("charged heavy: chaining into Light 1 never frees you earlier"), C.ChainFrom + Light1->GetTiming().Total() > C.Total());
		// The heavy barely moves before the charge decision, so a charge has no thrust to switch away from, and the gather
		// creeps instead of freezing on a pose.
		const FAttackTiming H = Heavy->GetTiming();
		TestTrue(TEXT("heavy: still creeping in its hold at the branch"), EvaluateAttack(H, At - 0.01f).Phase == EAttackPhase::Hold);
		TestTrue(FString::Printf(TEXT("heavy: at most 0.05 s into its clip at the branch (%.3f)"), EvaluateAttack(H, At).ClipTime), EvaluateAttack(H, At).ClipTime <= 0.05f);
		TestTrue(TEXT("charged heavy: the gather creeps (never a frozen pose)"), C.ClipHoldTo > C.ClipHoldAt && !C.bEaseIntoHold);
	}
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAttackDataBossAttacks, "BossTest.Data.BossAttacks", AttackDataTestFlags)
bool FAttackDataBossAttacks::RunTest(const FString& Parameters)
{
	// His attacks as built: clips on his skeleton with markers inside them, valid timings with no slow-motion warnings,
	// sockets that exist (a misspelt one sweeps his feet), full armour while every blockable swing is active (so a perfect
	// guard's poise can't flinch him out of it), and the designed numbers.
	auto Load = [](const TCHAR* Name)
	{
		return LoadObject<UAttackDefinition>(nullptr, *FString::Printf(TEXT("/Game/BossTest/Attacks/Boss/%s.%s"), Name, Name));
	};
	const USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/ParagonSevarog/Characters/Heroes/Sevarog/Meshes/Sevarog.Sevarog"));
	if (!TestNotNull(TEXT("his mesh"), Mesh))
	{
		return false;
	}
	const USkeleton* Skeleton = Mesh->GetSkeleton();
	auto HasPoint = [Mesh](FName N) { return N.IsNone() || Mesh->FindSocket(N) || Mesh->GetRefSkeleton().FindBoneIndex(N) != INDEX_NONE; };
	struct FExpect { const TCHAR* Name; float Damage; bool bKnockdown; };
	const FExpect All[] = {
		{ TEXT("DA_ExecutionersSwing"), 35.f, false }, { TEXT("DA_DelayedExecution"), 40.f, false }, { TEXT("DA_ReverseSweep"), 35.f, false },
		{ TEXT("DA_CrushingOverhead"), 55.f, true }, { TEXT("DA_DoubleExecution1"), 35.f, false }, { TEXT("DA_DoubleExecutionStop"), 35.f, false },
		{ TEXT("DA_DoubleExecution2Fast"), 40.f, false }, { TEXT("DA_DoubleExecution2Delayed"), 40.f, false }, { TEXT("DA_PunishmentSweep"), 40.f, false },
		{ TEXT("DA_JudgmentSlam"), 60.f, true }, { TEXT("DA_SoulMark"), 0.f, false }, { TEXT("DA_AdvanceDash"), 0.f, false }, { TEXT("DA_AdvanceSwing"), 40.f, false },
		{ TEXT("DA_DoubleExecutionBreak"), 35.f, false }, { TEXT("DA_ReverseSweepE"), 35.f, false }, { TEXT("DA_DoubleExecution1Delayed"), 35.f, false },
	};
	for (const FExpect& E : All)
	{
		const UAttackDefinition* A = Load(E.Name);
		if (!TestNotNull(FString::Printf(TEXT("%s exists"), E.Name), A) || !TestNotNull(FString::Printf(TEXT("%s has its clip"), E.Name), A->Clip.Get()))
		{
			continue;
		}
		TestTrue(FString::Printf(TEXT("%s: on his skeleton"), E.Name), A->Clip->GetSkeleton() == Skeleton);
		TestTrue(FString::Printf(TEXT("%s: its clip end fits the clip"), E.Name), A->ClipEnd <= A->Clip->GetPlayLength() + 0.01f);
		if (A->LeadInClip)
		{
			TestTrue(FString::Printf(TEXT("%s: the lead-in fits its clip, on his skeleton"), E.Name),
				A->LeadInTo <= A->LeadInClip->GetPlayLength() + 0.01f && A->LeadInClip->GetSkeleton() == Skeleton);
		}
		if (A->TailClip)
		{
			TestTrue(FString::Printf(TEXT("%s: the tail fits its clip, on his skeleton"), E.Name),
				A->TailTo <= A->TailClip->GetPlayLength() + 0.01f && A->TailClip->GetSkeleton() == Skeleton);
		}
		const TArray<FString> Messages = ValidateTiming(A->GetTiming());
		TestEqual(FString::Printf(TEXT("%s: timing valid, no warnings (%s)"), E.Name, *FString::Join(Messages, TEXT(" "))), Messages.Num(), 0);
		bool bPoints = HasPoint(A->SocketStart) && HasPoint(A->SocketEnd) && HasPoint(A->DeliverySocket);
		for (const FAttackCue& Cue : A->Cues)
		{
			// A one-shot must really end by itself, or it would pile up on his mesh.
			bPoints &= HasPoint(Cue.Socket) && Cue.Effect != nullptr && !(Cue.bOneShot && Cue.Effect->IsLooping());
		}
		TestTrue(FString::Printf(TEXT("%s: every socket exists, every cue has its effect, no one-shot loops"), E.Name), bPoints);
		if (!A->SocketStart.IsNone() && !A->bUnblockable)
		{
			TestTrue(FString::Printf(TEXT("%s: full armour while active"), E.Name), A->ActiveArmor == EAttackArmor::Full);
		}
		TestEqual(FString::Printf(TEXT("%s: damage"), E.Name), A->Damage, E.Damage);
		TestEqual(FString::Printf(TEXT("%s: knockdown"), E.Name), A->bKnockdown, E.bKnockdown);
		if (A->Delivery != EAttackDelivery::None)
		{
			TestTrue(FString::Printf(TEXT("%s: the delivery launches inside the active window"), E.Name),
				A->DeliveryClipAt >= A->ClipActiveStart - 0.001f && A->DeliveryClipAt <= A->ClipActiveEnd + 0.001f);
		}
	}
	const UAttackDefinition* Slam = Load(TEXT("DA_JudgmentSlam"));
	TestTrue(TEXT("Judgment Slam: a 35-damage ring, 10 m/s out to 5 m"), Slam && Slam->Delivery == EAttackDelivery::Ring && Slam->DeliveryDamage == 35.f
		&& Slam->DeliverySpeed == 1000.f && Slam->DeliveryReach == 500.f);
	const UAttackDefinition* Mark = Load(TEXT("DA_SoulMark"));
	TestTrue(TEXT("Soul Mark: a 30-damage soul projectile at 14 m/s, no sweep"), Mark && Mark->Delivery == EAttackDelivery::Projectile
		&& Mark->DeliveryDamage == 30.f && Mark->DeliverySpeed == 1400.f && Mark->bDeliverySoulFragment && Mark->SocketStart.IsNone());
	// A grasp chasing a sprinter from far away meets them much further out, and a sideways sprinter needs a big lead.
	TestTrue(TEXT("Soul Mark: 12 m, reaching 23 m or more, leading up to 6.5 m"), Mark && Mark->Range == 1200.f && Mark->DeliveryReach >= 2300.f
		&& Mark->DeliveryLeadMax == 650.f);
	const UAttackDefinition* Dash = Load(TEXT("DA_AdvanceDash"));
	TestTrue(TEXT("the Advance's dash: no sweep, aims at an interception point"), Dash && Dash->SocketStart.IsNone() && Dash->LungeAim == ELungeAim::Intercept);

	// Double Execution's second hit window starts long enough after the first to dodge both, at both ends of both
	// timing bands.
	const UAttackDefinition* Hit1 = Load(TEXT("DA_DoubleExecution1"));
	const UAttackDefinition* Fast = Load(TEXT("DA_DoubleExecution2Fast"));
	const UAttackDefinition* Late = Load(TEXT("DA_DoubleExecution2Delayed"));
	if (Hit1 && Fast && Late)
	{
		const FAttackTiming T1 = Hit1->GetTiming();
		auto Gap = [&T1](const UAttackDefinition* Second, float Extra) { return T1.Total() + Second->GetTiming().Windup + Extra - T1.Windup; };
		TestTrue(FString::Printf(TEXT("fast band, earliest: %.2f s apart"), Gap(Fast, 0.f)), Gap(Fast, 0.f) >= MinHitGap() - 0.001f);
		TestTrue(TEXT("fast band, latest: 0.60 s windup"), FMath::IsNearlyEqual(Fast->GetTiming().Windup + 0.05f, 0.60f, 0.001f));
		TestTrue(FString::Printf(TEXT("delayed band, earliest: %.2f s apart"), Gap(Late, 0.f)), Gap(Late, 0.f) >= MinHitGap() - 0.001f);
		TestTrue(TEXT("delayed band: 0.95-1.15 s windup"), FMath::IsNearlyEqual(Late->GetTiming().Windup, 0.95f, 0.001f));
	}
	// Double Execution plays the mirror image of his own clips, a silhouette no other attack of his shares. Every clip of
	// all five steps is a mirrored one, and the guard-break recovery keeps hit 1's clip and timing so he can swap to it
	// mid-swing.
	const UAttackDefinition* Stop = Load(TEXT("DA_DoubleExecutionStop"));
	const UAttackDefinition* Break = Load(TEXT("DA_DoubleExecutionBreak"));
	const UAttackDefinition* Hit1Late = Load(TEXT("DA_DoubleExecution1Delayed"));
	if (Hit1 && Fast && Late && Stop && Break && Hit1Late)
	{
		// The delayed branch's tell: its first hit is hit 1 with embers from the raise, so the guard-break swap (same clip
		// and timing) still works on either branch.
		TestTrue(TEXT("the delayed branch's hit 1: hit 1's clip and timing, plus embers"), Hit1Late->Clip == Hit1->Clip
			&& FMath::IsNearlyEqual(Hit1Late->GetTiming().Windup, Hit1->GetTiming().Windup) && Hit1Late->Cues.Num() > 0 && Hit1->Cues.Num() == 0);
		auto Mirrored = [](const UAnimSequenceBase* C) { return C == nullptr || C->GetPathName().StartsWith(TEXT("/Game/Retargeted/Sevarog/")); };
		for (const UAttackDefinition* A : { Hit1, Hit1Late, Stop, Break, Fast, Late })
		{
			TestTrue(FString::Printf(TEXT("%s: mirrored clips only"), *A->GetName()), A->Clip && Mirrored(A->Clip) && Mirrored(A->LeadInClip) && Mirrored(A->TailClip));
		}
		TestTrue(TEXT("the guard-break recovery: hit 1's clip, windup and active"), Break->Clip == Hit1->Clip
			&& FMath::IsNearlyEqual(Break->GetTiming().Windup, Hit1->GetTiming().Windup) && FMath::IsNearlyEqual(Break->GetTiming().Active, Hit1->GetTiming().Active));
	}
	return true;
}

namespace
{
	const ABossCharacter* BossDefaults()
	{
		const UClass* Class = LoadClass<ABossCharacter>(nullptr, TEXT("/Game/BossTest/BP_Sevarog.BP_Sevarog_C"));
		return Class ? Class->GetDefaultObject<ABossCharacter>() : nullptr;
	}

	const FBossAction* FindAction(const ABossCharacter* Boss, FName Name)
	{
		return Boss->Actions.FindByPredicate([Name](const FBossAction& A) { return A.Name == Name; });
	}

	// From the action's start to its hitting active start, through its first variant's steps (the Advance: the dash's
	// whole length, then the swing's windup), with an extra hold on its last step.
	float ActiveStartOf(const FBossAction& A, float ExtraHold)
	{
		const TArray<TObjectPtr<UAttackDefinition>>& Steps = A.Variants[0].Steps;
		float T = 0.f;
		for (int32 i = 0; i + 1 < Steps.Num(); ++i)
		{
			T += Steps[i]->GetTiming().Total();
		}
		return T + Steps.Last()->GetTiming().Windup + ExtraHold;
	}

	const FAttackTiming LastStepTiming(const FBossAction& A)
	{
		return A.Variants[0].Steps.Last()->GetTiming();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAttackDataPunishLadder, "BossTest.Data.PunishLadder", AttackDataTestFlags)
bool FAttackDataPunishLadder::RunTest(const FString& Parameters)
{
	// The punish ladder (DECISIONS.md): after a clean dodge (t = 0 at his active start), each opening's listed answer
	// frees you a little before his fastest next attack can land: his hit window and recovery, the shortest pause, then
	// Reverse Sweep's windup.
	const ABossCharacter* Boss = BossDefaults();
	if (!TestNotNull(TEXT("BP_Sevarog"), Boss))
	{
		return false;
	}
	// The answers' free times, built from the player's attack data so a change to an attack shows up here.
	// A dodge attack comes out at the dodge-attack point; each chain starts the next at its chain point.
	const float DodgeAttack = FPlayerTuning().DodgeAttackFrom;
	auto Def = [](const TCHAR* Name) { return LoadAttack(Name); };
	const UAttackDefinition* DL1 = Def(TEXT("DA_DodgeLight1"));
	const UAttackDefinition* DL2 = Def(TEXT("DA_DodgeLight2"));
	const UAttackDefinition* L1 = Def(TEXT("DA_Light1"));
	const UAttackDefinition* L2 = Def(TEXT("DA_Light2"));
	const UAttackDefinition* L1R = Def(TEXT("DA_Light1Rise"));
	const UAttackDefinition* DH = Def(TEXT("DA_DodgeHeavy"));
	const UAttackDefinition* H = Def(TEXT("DA_Heavy"));
	const UAttackDefinition* CH = Def(TEXT("DA_ChargedHeavy"));
	if (!TestTrue(TEXT("the player's attacks exist"), DL1 && DL2 && L1 && L2 && L1R && DH && H && CH))
	{
		return false;
	}
	auto Chain = [](const UAttackDefinition* A) { return A->GetTiming().ChainFrom; };
	auto Total = [](const UAttackDefinition* A) { return A->GetTiming().Total(); };
	const float DodgeLightFinisher = DodgeAttack + Chain(DL1) + Total(DL2);
	const float ThreeHits = DodgeAttack + Chain(DL1) + Chain(DL2) + Total(L2);
	const float DodgeSlam = DodgeAttack + Total(DH);
	const float SlamRiseLight2 = DodgeAttack + Chain(DH) + Chain(L1R) + Total(L2);
	const float ChargedLine = DodgeAttack + Chain(DL1) + (H->BranchAt + Chain(CH)) + Total(L1);
	struct FRung { const TCHAR* Action; const TCHAR* Answer; float Free; };
	const FRung Ladder[] = {
		{ TEXT("ExecutionersSwing"), TEXT("dodge light and finisher"), DodgeLightFinisher },
		{ TEXT("ExecutionersAdvance"), TEXT("dodge light and finisher"), DodgeLightFinisher },
		{ TEXT("ReverseSweep"), TEXT("three hits"), ThreeHits },
		{ TEXT("PunishmentSweep"), TEXT("three hits"), ThreeHits },
		{ TEXT("DelayedExecution"), TEXT("the dodge slam"), DodgeSlam },
		{ TEXT("CrushingOverhead"), TEXT("slam, stand-up Light 1, Light 2"), SlamRiseLight2 },
		{ TEXT("JudgmentSlam"), TEXT("dodge light, charged heavy, Light 1"), ChargedLine },
	};
	const float PauseFloor = 0.25f;
	const float FastestOpener = 0.72f;
	for (const FRung& R : Ladder)
	{
		const FBossAction* A = FindAction(Boss, R.Action);
		if (!TestNotNull(FString::Printf(TEXT("%s exists"), R.Action), A))
		{
			continue;
		}
		const FAttackTiming T = LastStepTiming(*A);
		const float NextHit = T.Active + T.Recovery + PauseFloor + FastestOpener;
		TestTrue(FString::Printf(TEXT("%s: %s frees you at %.2f, his next hit at %.2f (0.20 s to spare)"), R.Action, R.Answer, R.Free, NextHit),
			R.Free + 0.20f <= NextHit + 0.001f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAttackDataPhaseTwoAttacks, "BossTest.Data.PhaseTwoAttacks", AttackDataTestFlags)
bool FAttackDataPhaseTwoAttacks::RunTest(const FString& Parameters)
{
	// Phase two's attacks as built: clips on his skeleton with markers inside them, valid timings, sockets and cues that
	// exist, the designed damage, Reaping Cross's hits far enough apart, Soul Siphon's tether and drain, the Finale's
	// rise, ring and exposure, and phase two's quicker Soul Mark.
	auto Load = [](const TCHAR* Name)
	{
		return LoadObject<UAttackDefinition>(nullptr, *FString::Printf(TEXT("/Game/BossTest/Attacks/Boss/%s.%s"), Name, Name));
	};
	const USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/ParagonSevarog/Characters/Heroes/Sevarog/Meshes/Sevarog.Sevarog"));
	if (!TestNotNull(TEXT("his mesh"), Mesh))
	{
		return false;
	}
	auto HasPoint = [Mesh](FName N) { return N.IsNone() || Mesh->FindSocket(N) || Mesh->GetRefSkeleton().FindBoneIndex(N) != INDEX_NONE; };
	struct FExpect { const TCHAR* Name; float Damage; bool bKnockdown; };
	const FExpect All[] = {
		{ TEXT("DA_SoulCleave"), 40.f, false }, { TEXT("DA_SoulCleaveDelayed"), 40.f, false }, { TEXT("DA_ReapingCross1"), 35.f, false },
		{ TEXT("DA_ReapingCross2"), 40.f, false }, { TEXT("DA_SoulSiphon"), 0.f, false }, { TEXT("DA_PursuitDash"), 0.f, false },
		{ TEXT("DA_PursuitSwing"), 45.f, false }, { TEXT("DA_ExecutionersFinale"), 65.f, true }, { TEXT("DA_SoulMarkPhaseTwo"), 0.f, false },
		{ TEXT("DA_AerialExecution"), 0.f, false }, { TEXT("DA_SoulEruption"), 0.f, false }, { TEXT("DA_HarvestedSouls"), 0.f, false },
		{ TEXT("DA_Harvest1"), 30.f, false }, { TEXT("DA_Harvest2"), 30.f, false }, { TEXT("DA_Harvest3"), 35.f, false },
		{ TEXT("DA_Harvest4"), 35.f, false }, { TEXT("DA_Harvest4Delayed"), 35.f, false }, { TEXT("DA_Harvest5"), 55.f, true },
		{ TEXT("DA_Harvest1Stop"), 30.f, false }, { TEXT("DA_Harvest2Stop"), 30.f, false }, { TEXT("DA_Harvest3Stop"), 35.f, false },
		{ TEXT("DA_Harvest4Stop"), 35.f, false }, { TEXT("DA_Harvest4DelayedStop"), 35.f, false },
		{ TEXT("DA_SoulStepLeft"), 0.f, false }, { TEXT("DA_SoulStepRight"), 0.f, false }, { TEXT("DA_SoulStepBack"), 0.f, false },
		{ TEXT("DA_ReapingCross1Delayed"), 35.f, false }, { TEXT("DA_ReapingCross2Delayed"), 40.f, false },
		{ TEXT("DA_ReapingCross1Opener"), 35.f, false },
	};
	for (const FExpect& E : All)
	{
		const UAttackDefinition* A = Load(E.Name);
		if (!TestNotNull(FString::Printf(TEXT("%s exists"), E.Name), A) || !TestNotNull(FString::Printf(TEXT("%s has its clip"), E.Name), A->Clip.Get()))
		{
			continue;
		}
		TestTrue(FString::Printf(TEXT("%s: on his skeleton"), E.Name), A->Clip->GetSkeleton() == Mesh->GetSkeleton());
		TestTrue(FString::Printf(TEXT("%s: its markers fit its clips"), E.Name), A->ClipEnd <= A->Clip->GetPlayLength() + 0.01f
			&& (!A->LeadInClip || A->LeadInTo <= A->LeadInClip->GetPlayLength() + 0.01f) && (!A->TailClip || A->TailTo <= A->TailClip->GetPlayLength() + 0.01f));
		const TArray<FString> Messages = ValidateTiming(A->GetTiming());
		TestEqual(FString::Printf(TEXT("%s: timing valid, no warnings (%s)"), E.Name, *FString::Join(Messages, TEXT(" "))), Messages.Num(), 0);
		bool bPoints = HasPoint(A->SocketStart) && HasPoint(A->SocketEnd) && HasPoint(A->DeliverySocket);
		for (const FAttackCue& Cue : A->Cues)
		{
			bPoints &= HasPoint(Cue.Socket) && Cue.Effect != nullptr && !(Cue.bOneShot && Cue.Effect->IsLooping());
		}
		TestTrue(FString::Printf(TEXT("%s: every socket exists, every cue has its effect, no one-shot loops"), E.Name), bPoints);
		if (!A->SocketStart.IsNone() && !A->bUnblockable)
		{
			TestTrue(FString::Printf(TEXT("%s: full armour while active"), E.Name), A->ActiveArmor == EAttackArmor::Full);
		}
		TestEqual(FString::Printf(TEXT("%s: damage"), E.Name), A->Damage, E.Damage);
		TestEqual(FString::Printf(TEXT("%s: knockdown"), E.Name), A->bKnockdown, E.bKnockdown);
		if (A->Delivery != EAttackDelivery::None && A->Delivery != EAttackDelivery::Souls) // souls appear in the windup
		{
			TestTrue(FString::Printf(TEXT("%s: the delivery happens inside the active window"), E.Name),
				A->DeliveryClipAt >= A->ClipActiveStart - 0.001f && A->DeliveryClipAt <= A->ClipActiveEnd + 0.001f);
		}
	}
	const UAttackDefinition* Cross1 = Load(TEXT("DA_ReapingCross1"));
	const UAttackDefinition* Cross2 = Load(TEXT("DA_ReapingCross2"));
	if (Cross1 && Cross2)
	{
		const FAttackTiming T1 = Cross1->GetTiming();
		const float Gap = T1.Total() + Cross2->GetTiming().Windup - T1.Windup;
		TestTrue(FString::Printf(TEXT("Reaping Cross: its hits go active %.2f s apart (at least your second dodge + 0.20)"), Gap), Gap >= MinHitGap() - 0.001f);
	}
	const UAttackDefinition* Siphon = Load(TEXT("DA_SoulSiphon"));
	TestTrue(TEXT("Soul Siphon: a drain of 35 and a fragment within 8 m and 60 deg, snapping past 10 m, no sweep"), Siphon
		&& Siphon->Delivery == EAttackDelivery::Drain && Siphon->DeliveryDamage == 35.f && Siphon->bDeliverySoulFragment
		&& Siphon->DeliveryReach == 800.f && Siphon->DrainHalfAngle == 60.f && Siphon->TetherBreakDistance == 1000.f && Siphon->SocketStart.IsNone());
	const UAttackDefinition* Finale = Load(TEXT("DA_ExecutionersFinale"));
	TestTrue(TEXT("the Finale: rises 3 m, an unblockable impact, a 35 ring to 5 m, 1.5 s exposed"), Finale && Finale->RiseHeight == 300.f
		&& Finale->bUnblockable && Finale->Delivery == EAttackDelivery::Ring && Finale->DeliveryDamage == 35.f && Finale->DeliveryReach == 500.f
		&& Finale->ExposedFor == 1.5f);
	if (Finale)
	{
		const FAttackTiming T = Finale->GetTiming();
		TestTrue(TEXT("the Finale: back on the floor as the hit window opens, at the top before it commits"),
			RiseOffsetAt(T.Windup, T.Windup, Finale->RiseHeight, Finale->RiseUntil, Finale->DropTime) == 0.f
			&& Finale->RiseUntil <= T.Windup - Finale->TrackingStopsBeforeActive + 0.01f);
		TestTrue(TEXT("the Finale: the exposure fits inside its recovery"), Finale->ExposedFrom + Finale->ExposedFor <= T.Recovery + 0.001f);
	}
	const UAttackDefinition* Mark = Load(TEXT("DA_SoulMark"));
	const UAttackDefinition* Mark2 = Load(TEXT("DA_SoulMarkPhaseTwo"));
	TestTrue(TEXT("phase two's Soul Mark: 15% shorter recovery, otherwise the same"), Mark && Mark2
		&& FMath::IsNearlyEqual(Mark2->GetTiming().Recovery, Mark->GetTiming().Recovery * 0.85f, 0.02f) && Mark2->Clip == Mark->Clip
		&& Mark2->DeliveryDamage == Mark->DeliveryDamage);
	return true;
}

namespace
{
	// Whether an attack hits anything: a weapon sweep, a delivery, or damage of its own.
	bool Hits(const UAttackDefinition* A)
	{
		return A && (!A->SocketStart.IsNone() || A->Delivery != EAttackDelivery::None || A->Damage > 0.f);
	}

	// The soonest any version of the action goes active with its first hit, from the action's start; below 0 if it never hits.
	float SoonestFirstHit(const FBossAction& A)
	{
		float Best = -1.f;
		for (const FBossActionVariant& V : A.Variants)
		{
			float T = 0.f;
			for (const UAttackDefinition* Step : V.Steps)
			{
				if (Hits(Step))
				{
					Best = Best < 0.f ? T + Step->GetTiming().Windup : FMath::Min(Best, T + Step->GetTiming().Windup);
					break;
				}
				T += Step ? Step->GetTiming().Total() : 0.f;
			}
		}
		return Best;
	}

	// How far the action turns toward you before its first hit commits, at the least across its versions.
	float LeastTurn(const FBossAction& A)
	{
		float Least = 1e9f;
		for (const FBossActionVariant& V : A.Variants)
		{
			float Before = 0.f;
			for (const UAttackDefinition* Step : V.Steps)
			{
				// A step with no hit before it (the dash) turns him too.
				const float Turn = Step->TrackingRate * FMath::Max(0.f, Step->GetTiming().Windup - Step->TrackingStopsBeforeActive);
				if (Hits(Step))
				{
					Least = FMath::Min(Least, Before + Turn);
					break;
				}
				Before += Turn;
			}
		}
		return Least;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAttackDataPhaseTwoChains, "BossTest.Data.PhaseTwoChains", AttackDataTestFlags)
bool FAttackDataPhaseTwoChains::RunTest(const FString& Parameters)
{
	// Phase two's moves and strings on BP_Sevarog: section 10's weights and the moves' own rules, no fixed combos, and
	// every link a string can take is fair: its follow-up's first hit comes at least your second dodge + 0.20 s after the
	// move's hit, the chain point sits inside the move's recovery, the follow-up turns 90 degrees or more before it
	// commits. The big moves end strings; Soul Step always goes on.
	const ABossCharacter* Boss = BossDefaults();
	if (!TestNotNull(TEXT("BP_Sevarog"), Boss))
	{
		return false;
	}
	auto Find = [Boss](FName Name) { return Boss->PhaseTwoActions.FindByPredicate([Name](const FBossAction& A) { return A.Name == Name; }); };
	struct FWeights { const TCHAR* Name; float Close, Medium, Far, Extreme; };
	const FWeights Table[] = {
		{ TEXT("SoulCleave"), 1.0f, 0.3f, 0.f, 0.f }, { TEXT("ReapingCross"), 1.0f, 0.2f, 0.f, 0.f }, { TEXT("SoulSiphon"), 0.5f, 0.8f, 0.5f, 0.f },
		{ TEXT("HarvestersPursuit"), 0.f, 0.6f, 1.0f, 1.2f }, { TEXT("ExecutionersFinale"), 0.3f, 0.7f, 0.f, 0.f }, { TEXT("SoulMark"), 0.f, 0.4f, 0.6f, 0.f },
		{ TEXT("AerialExecution"), 0.5f, 0.8f, 0.4f, 0.f }, { TEXT("SoulEruption"), 0.7f, 0.8f, 0.f, 0.f }, { TEXT("HarvestedSouls"), 0.3f, 0.7f, 1.0f, 0.8f },
		{ TEXT("TheHarvest"), 0.6f, 0.3f, 0.f, 0.f }, { TEXT("SoulStep"), 0.5f, 0.5f, 0.f, 0.f },
	};
	TestEqual(TEXT("twelve phase-two moves"), Boss->PhaseTwoActions.Num(), 12);
	const FBossAction* Shot = Find(TEXT("OrbShot"));
	TestTrue(TEXT("the orb shot: flagged, no weights (he never picks it), it ends alone"), Shot && Shot->bOrbShot && Shot->Chains.Num() == 0
		&& Shot->Weights.Close == 0.f && Shot->Weights.Medium == 0.f && Shot->Weights.Far == 0.f && Shot->Weights.Extreme == 0.f);
	TestEqual(TEXT("and it's his only one"), Boss->PhaseTwoActions.FilterByPredicate([](const FBossAction& A) { return A.bOrbShot; }).Num(), 1);
	for (const FWeights& W : Table)
	{
		const FBossAction* A = Find(W.Name);
		if (TestNotNull(FString::Printf(TEXT("%s"), W.Name), A))
		{
			TestTrue(FString::Printf(TEXT("%s: section 10's weights"), W.Name), A->Weights.Close == W.Close && A->Weights.Medium == W.Medium
				&& A->Weights.Far == W.Far && A->Weights.Extreme == W.Extreme);
		}
	}
	const FBossAction* Siphon = Find(TEXT("SoulSiphon"));
	TestTrue(TEXT("Soul Siphon: 100 poise in its first 0.8 s breaks it, then 1.8 s exposed; 16 s cooldown"), Siphon
		&& Siphon->CastBreakThreshold == 100.f && Siphon->CastBreakUntil == 0.8f && Siphon->BrokenExposure == 1.8f && Siphon->Cooldown == 16.f);
	const FBossAction* Pursuit = Find(TEXT("HarvestersPursuit"));
	TestTrue(TEXT("Harvester's Pursuit: 4-11.5 m, 6 s cooldown, a dash then a swing"), Pursuit && Pursuit->MinRange == 400.f
		&& Pursuit->MaxRange == 1150.f && Pursuit->Cooldown == 6.f && Pursuit->Variants.Num() > 0 && Pursuit->Variants[0].Steps.Num() == 2);
	const FBossAction* Finale = Find(TEXT("ExecutionersFinale"));
	TestTrue(TEXT("the Finale: 20 s cooldown"), Finale && Finale->Cooldown == 20.f);
	const FBossAction* Eruption = Find(TEXT("SoulEruption"));
	TestTrue(TEXT("Soul Eruption: valid at every angle, so he has an answer behind him"), Eruption && Eruption->Angle == EBossActionAngle::Any);
	const FBossAction* Souls = Find(TEXT("HarvestedSouls"));
	TestTrue(TEXT("Harvested Souls: up to 16 m, a 10 s cooldown (it only summons, and only when he's nearly out)"), Souls && Souls->MinRange == 0.f
		&& Souls->MaxRange == 1600.f && Souls->Cooldown == 10.f);

	// The mix-ups: some Cleaves and Crosses are held late, with no tell.
	const FBossAction* Cleave = Find(TEXT("SoulCleave"));
	const FBossAction* Cross = Find(TEXT("ReapingCross"));
	TestTrue(TEXT("Soul Cleave: 30% held late"), Cleave && Cleave->Variants.Num() == 2 && FMath::IsNearlyEqual(Cleave->Variants[1].Chance, 0.3f, 0.001f));
	TestTrue(TEXT("Reaping Cross: a quarter with a late first hit, a quarter with a late second"), Cross && Cross->Variants.Num() == 3);
	// Opening with it, the quick first hit is slower to start; in a string it keeps its 0.48 s. Same clip, reach and damage.
	if (Cross)
	{
		for (const FBossActionVariant& V : Cross->Variants)
		{
			const bool bLate = V.Steps[0]->GetName().Contains(TEXT("Delayed"));
			TestTrue(FString::Printf(TEXT("%s: its own opener, unless it's already late"), *V.Steps[0]->GetName()), bLate == (V.Opener == nullptr));
			TestTrue(TEXT("the opener: 0.70 s against 0.48, otherwise the same hit"), !V.Opener || (FMath::IsNearlyEqual(V.Opener->GetTiming().Windup, 0.70f, 0.001f)
				&& FMath::IsNearlyEqual(V.Steps[0]->GetTiming().Windup, 0.48f, 0.001f) && V.Opener->Clip == V.Steps[0]->Clip && V.Opener->Range == V.Steps[0]->Range
				&& V.Opener->ClipEnd == V.Steps[0]->ClipEnd && V.Opener->Damage == V.Steps[0]->Damage && V.Opener->Cues.Num() == 0));
		}
	}
	for (const FBossAction& A : Boss->PhaseTwoActions)
	{
		for (const FBossActionVariant& V : A.Variants)
		{
			for (const UAttackDefinition* Step : V.Steps)
			{
				if (Step && Step->GetName().Contains(TEXT("Delayed")))
				{
					TestEqual(FString::Printf(TEXT("%s: no tell, you read the held pose"), *Step->GetName()), Step->Cues.Num(), 0);
				}
			}
		}
	}

	// The strings.
	const TCHAR* Enders[] = { TEXT("ExecutionersFinale"), TEXT("SoulEruption"), TEXT("HarvestedSouls"), TEXT("SoulSiphon"), TEXT("TheHarvest") };
	for (const TCHAR* Name : Enders)
	{
		const FBossAction* A = Find(Name);
		TestTrue(FString::Printf(TEXT("%s ends a string: it's an opening"), Name), A && A->Chains.Num() == 0);
	}
	const float Gap = MinHitGap();
	int32 Links = 0;
	for (const FBossAction& From : Boss->PhaseTwoActions)
	{
		if (From.Chains.Num() == 0)
		{
			continue;
		}
		const FString Name = From.Name.ToString();
		for (const FBossActionVariant& V : From.Variants)
		{
			const FAttackTiming Last = V.Steps.Last()->GetTiming();
			TestTrue(FString::Printf(TEXT("%s (%s): its chain point %.2f is inside the %.2f s recovery"), *Name, *V.Steps.Last()->GetName(), From.ChainAt, Last.Recovery),
				From.ChainAt >= 0.f && From.ChainAt < Last.Recovery);
		}
		for (const FBossChainLink& L : From.Chains)
		{
			const FBossAction* To = Find(L.Action);
			if (!TestNotNull(FString::Printf(TEXT("%s goes on into %s, one of his moves"), *Name, *L.Action.ToString()), To))
			{
				continue;
			}
			++Links;
			TestTrue(FString::Printf(TEXT("%s into %s: never the same move twice"), *Name, *L.Action.ToString()), To != &From && L.Weight > 0.f);
			const float FirstHit = SoonestFirstHit(*To);
			if (From.bIsStep || FirstHit < 0.f)
			{
				continue; // no hit before or after: no spacing to keep
			}
			// From this move's hit (each version's last step) to the follow-up's first hit.
			for (const FBossActionVariant& V : From.Variants)
			{
				const UAttackDefinition* LastStep = V.Steps.Last();
				const float Between = LastStep->GetTiming().Active + From.ChainAt + FirstHit;
				TestTrue(FString::Printf(TEXT("%s (%s) into %s: hits %.2f s apart (at least your second dodge + 0.20)"), *Name, *LastStep->GetName(),
					*L.Action.ToString(), Between), Between >= Gap - 0.001f);
			}
			const float Turn = LeastTurn(*To);
			TestTrue(FString::Printf(TEXT("%s into %s: it turns %.0f deg before it commits (at least 90)"), *Name, *L.Action.ToString(), Turn), Turn >= 90.f);
		}
	}
	TestTrue(FString::Printf(TEXT("%d links in all"), Links), Links >= 20);
	const FBossAction* Step = Find(TEXT("SoulStep"));
	TestTrue(TEXT("Soul Step goes on at once, into a swing or the Harvest"), Step && Step->bIsStep && Step->ChainAt == 0.f && Step->Chains.Num() >= 2
		&& Step->Chains.ContainsByPredicate([](const FBossChainLink& L) { return L.Action == FName(TEXT("TheHarvest")); }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAttackDataPhaseOneChains, "BossTest.Data.PhaseOneChains", AttackDataTestFlags)
bool FAttackDataPhaseOneChains::RunTest(const FString& Parameters)
{
	// Phase one's strings as built: at most three moves, and every link is as fair as the old combos
	// were (DECISIONS.md): its follow-up goes active at least 1.40 s after the move's hit, so one dodge light is always
	// safe; its start sits inside the move's recovery, never before the move's decision; it turns 90 degrees or more
	// before it commits. The old combos' tuned links are kept: E's own sweep at the exact clip join, F's swing long enough
	// after the grasp lands. Judgment Slam and Punishment Sweep end a string.
	const ABossCharacter* Boss = BossDefaults();
	if (!TestNotNull(TEXT("BP_Sevarog"), Boss))
	{
		return false;
	}
	TestTrue(TEXT("70% after the first move, 45% after the second, never a fourth"), Boss->PhaseOneChainChances.Num() == 2
		&& FMath::IsNearlyEqual(Boss->PhaseOneChainChances[0], 0.7f) && FMath::IsNearlyEqual(Boss->PhaseOneChainChances[1], 0.45f));
	TestTrue(TEXT("a 0.75 s breather after three moves"), FMath::IsNearlyEqual(Boss->Breather, 0.75f) && Boss->MovesBeforeRest == 3);
	for (const TCHAR* Name : { TEXT("JudgmentSlam"), TEXT("PunishmentSweep") })
	{
		const FBossAction* A = FindAction(Boss, Name);
		TestTrue(FString::Printf(TEXT("%s ends a string"), Name), A && A->Chains.Num() == 0);
	}
	const FBossAction* Double = FindAction(Boss, TEXT("DoubleExecution"));
	TestTrue(TEXT("Double Execution's stop branch ends alone"), Double && Double->Variants.Num() == 3 && Double->Variants[2].bEndsAlone
		&& !Double->Variants[0].bEndsAlone && !Double->Variants[1].bEndsAlone);
	const FBossAction* Delayed = FindAction(Boss, TEXT("DelayedExecution"));
	TestTrue(TEXT("Delayed Execution varies +-0.10 s"), Delayed && FMath::IsNearlyEqual(Delayed->Variants[0].HoldExtraMin, -0.10f) && FMath::IsNearlyEqual(Delayed->Variants[0].HoldExtraMax, 0.10f));

	// The soonest a version's first hit goes active from its start, with its hold at the low end of its variation.
	auto FirstHit = [](const FBossActionVariant& V)
	{
		float T = 0.f;
		for (int32 i = 0; i < V.Steps.Num(); ++i)
		{
			if (Hits(V.Steps[i]))
			{
				return T + V.Steps[i]->GetTiming().Windup + (i == V.Steps.Num() - 1 ? V.HoldExtraMin : 0.f);
			}
			T += V.Steps[i]->GetTiming().Total();
		}
		return -1.f;
	};
	// Every attack a move can end on: its versions' last steps (not those that end alone), and links' own versions of it.
	auto EndsOf = [Boss](const FBossAction& A)
	{
		TArray<const UAttackDefinition*> Out;
		for (const FBossActionVariant& V : A.Variants)
		{
			if (!V.bEndsAlone && V.Steps.Num() > 0)
			{
				Out.AddUnique(V.Steps.Last());
			}
		}
		for (const FBossAction& Other : Boss->Actions)
		{
			for (const FBossChainLink& L : Other.Chains)
			{
				if (L.Action == A.Name && L.Attack)
				{
					Out.AddUnique(L.Attack.Get());
				}
			}
		}
		return Out;
	};
	int32 Links = 0;
	for (const FBossAction& From : Boss->Actions)
	{
		for (const FBossChainLink& L : From.Chains)
		{
			const FBossAction* To = FindAction(Boss, L.Action);
			if (!TestNotNull(FString::Printf(TEXT("%s goes on into %s, one of his moves"), *From.Name.ToString(), *L.Action.ToString()), To))
			{
				continue;
			}
			++Links;
			const FString Name = FString::Printf(TEXT("%s into %s"), *From.Name.ToString(), *L.Action.ToString());
			const float At = L.At >= 0.f ? L.At : From.ChainAt;
			TestTrue(FString::Printf(TEXT("%s: starts at %.2f, not before the move decides (%.2f)"), *Name, At, From.ChainAt), At >= From.ChainAt - 0.001f);
			float Soonest = 1e9f;
			if (L.Attack)
			{
				Soonest = L.Attack->GetTiming().Windup;
			}
			else
			{
				for (const FBossActionVariant& V : To->Variants)
				{
					const float T = FirstHit(V);
					Soonest = T >= 0.f ? FMath::Min(Soonest, T) : Soonest;
				}
			}
			for (const UAttackDefinition* End : EndsOf(From))
			{
				const FAttackTiming T = End->GetTiming();
				TestTrue(FString::Printf(TEXT("%s (%s): starts %.2f s into the %.2f s recovery"), *Name, *End->GetName(), At, T.Recovery), At < T.Recovery);
				const float Gap = T.Active + At + Soonest;
				TestTrue(FString::Printf(TEXT("%s (%s): goes active %.2f s after the move's hit (at least 1.40)"), *Name, *End->GetName(), Gap), Gap >= 1.40f - 0.001f);
			}
			const UAttackDefinition* First = L.Attack ? L.Attack.Get() : nullptr;
			const float Turn = First ? First->TrackingRate * FMath::Max(0.f, First->GetTiming().Windup - First->TrackingStopsBeforeActive) : LeastTurn(*To);
			TestTrue(FString::Printf(TEXT("%s: it turns %.0f deg before it commits (at least 90)"), *Name, Turn), Turn >= 90.f);
		}
	}
	TestTrue(FString::Printf(TEXT("%d links in all"), Links), Links >= 20);
	// Backing off after these doesn't end the string: his gap closer reaches you.
	for (const TCHAR* Name : { TEXT("ReverseSweep"), TEXT("CrushingOverhead"), TEXT("DoubleExecution"), TEXT("SoulMark") })
	{
		const FBossAction* A = FindAction(Boss, Name);
		TestTrue(FString::Printf(TEXT("%s goes on into his gap closer"), Name), A && A->Chains.ContainsByPredicate([](const FBossChainLink& L)
		{
			return L.Action == FName(TEXT("ExecutionersAdvance"));
		}));
	}

	// E's own sweep starts at the exact clip join, with no blend.
	const FBossAction* Swing = FindAction(Boss, TEXT("ExecutionersSwing"));
	const FBossChainLink* E = Swing ? Swing->Chains.FindByPredicate([](const FBossChainLink& L) { return L.Action == FName(TEXT("ReverseSweep")); }) : nullptr;
	if (TestTrue(TEXT("Executioner's Swing into Reverse Sweep: its own sweep"), E && E->Attack))
	{
		const UAttackDefinition* S1 = Swing->Variants[0].Steps.Last();
		const UAttackDefinition* Sweep = E->Attack;
		const FAttackTiming T = S1->GetTiming();
		const float ClipAtChain = S1->ClipActiveEnd + E->At * (S1->ClipEnd - S1->ClipActiveEnd) / T.Recovery;
		TestTrue(FString::Printf(TEXT("the swing's clip is at %.3f when the sweep starts (the join, 1.50)"), ClipAtChain), FMath::Abs(ClipAtChain - 1.50f) < 0.01f);
		const UAttackDefinition* Plain = FindAction(Boss, TEXT("ReverseSweep"))->Variants[0].Steps[0];
		TestTrue(TEXT("Reverse Sweep's own clip and damage, from its start, no blend"), Sweep->Clip == Plain->Clip && Sweep->Damage == Plain->Damage
			&& Sweep->ClipStartAt == 0.f && Sweep->BlendIn == 0.f && S1->Clip && S1->Clip->GetName() == TEXT("Swing1_Slow"));
	}
	// Soul Mark's follow-ups: each one's hit comes long enough after the grasp lands from its farthest (the dodge lock
	// plus a reaction), measured at their full range plus your capsule.
	const FBossAction* Mark = FindAction(Boss, TEXT("SoulMark"));
	if (!TestTrue(TEXT("Soul Mark has its follow-ups"), Mark && Mark->Chains.Num() >= 3))
	{
		return false;
	}
	for (const FBossChainLink& F : Mark->Chains)
	{
		const FBossAction* To = FindAction(Boss, F.Action);
		if (!To)
		{
			continue; // already an error above
		}
		const UAttackDefinition* Cast = Mark->Variants[0].Steps[0];
		const FAttackTiming T = Cast->GetTiming();
		const float Arrival = T.Windup + (FMath::Max(To->MaxRange, Mark->MaxRange) + 38.f) / Cast->DeliverySpeed;
		const float Strike = T.Windup + T.Active + (F.At >= 0.f ? F.At : Mark->ChainAt) + ActiveStartOf(*To, 0.f);
		TestTrue(FString::Printf(TEXT("%s: its hit %.2f s after the grasp arrives (at least your second dodge + 0.20)"), *F.Action.ToString(), Strike - Arrival), Strike - Arrival >= MinHitGap() - 0.001f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAttackDataSoulMoves, "BossTest.Data.SoulMoves", AttackDataTestFlags)
bool FAttackDataSoulMoves::RunTest(const FString& Parameters)
{
	// His soul moves as built (Step 9b): the leap's rise, commit and landing burst; Soul Eruption's burst all round him and
	// its exposure; Harvested Souls and their timing; and the bodies of his magic (balls and the Siphon's line). Bursts
	// resolve within 0.10 s, so a timed dodge clears them.
	auto Load = [](const TCHAR* Name)
	{
		return LoadObject<UAttackDefinition>(nullptr, *FString::Printf(TEXT("/Game/BossTest/Attacks/Boss/%s.%s"), Name, Name));
	};
	const UAttackDefinition* Leap = Load(TEXT("DA_AerialExecution"));
	if (TestTrue(TEXT("Aerial Execution: a 55 burst spreading 1.65 m from his body where he lands, in 0.10 s, no sweep"), Leap && Leap->Delivery == EAttackDelivery::Ring
		&& Leap->DeliveryDamage == 55.f && Leap->DeliveryReach == 165.f && Leap->DeliveryReach / Leap->DeliverySpeed <= 0.10f + 0.001f
		&& Leap->DeliverySocket.IsNone() && Leap->SocketStart.IsNone()))
	{
		const FAttackTiming T = Leap->GetTiming();
		TestTrue(TEXT("the leap: rises 2.5 m and is back on the floor as the hit window opens"),
			Leap->RiseHeight == 250.f && RiseOffsetAt(T.Windup, T.Windup, Leap->RiseHeight, Leap->RiseUntil, Leap->DropTime) == 0.f);
		const UClass* YouClass = LoadClass<APlayerCharacter>(nullptr, TEXT("/Game/BossTest/BP_FengMao.BP_FengMao_C"));
		const APlayerCharacter* You = YouClass ? YouClass->GetDefaultObject<APlayerCharacter>() : nullptr;
		const float Run = You ? You->RunSpeed : 480.f;
		TestTrue(FString::Printf(TEXT("the leap: turns toward you until %.2f s before it lands, its dive following you at %.1f m/s (faster than your %.1f m/s run)"),
			Leap->TrackingStopsBeforeActive, Leap->LungeFollowSpeed / 100.f, Run / 100.f),
			Leap->TrackingStopsBeforeActive <= 0.20f && Leap->LungeFollowSpeed > Run && Leap->bEaseLunge);
		TestTrue(TEXT("the leap: the dive lands as the hit window opens"), Leap->LungeEndsIntoActive == 0.f);
		TestTrue(TEXT("the leap: the dive covers its range"), Leap->LungeCap >= Leap->Range - Leap->LungeStopDistance);
	}
	const UAttackDefinition* Eruption = Load(TEXT("DA_SoulEruption"));
	if (TestTrue(TEXT("Soul Eruption: a 50 burst spreading 4.15 m from his body all round, in 0.10 s, no sweep"), Eruption && Eruption->Delivery == EAttackDelivery::Ring
		&& Eruption->DeliveryDamage == 50.f && Eruption->DeliveryReach == 415.f && Eruption->DeliveryReach / Eruption->DeliverySpeed <= 0.10f + 0.001f
		&& Eruption->DeliverySocket.IsNone() && Eruption->SocketStart.IsNone()))
	{
		const FAttackTiming T = Eruption->GetTiming();
		TestTrue(TEXT("Soul Eruption: a 1.40 s windup, exposed 1.2 s inside its recovery"), FMath::IsNearlyEqual(T.Windup, 1.40f, 0.001f)
			&& Eruption->ExposedFor == 1.2f && Eruption->ExposedFrom + Eruption->ExposedFor <= T.Recovery + 0.001f);
		TestTrue(TEXT("Soul Eruption: its warning shows from the start of the windup"), Eruption->Cues.Num() >= 2
			&& Eruption->Cues[0].ClipFrom <= Eruption->ClipStartAt + 0.001f && Eruption->Cues[0].ClipTo >= Eruption->ClipActiveStart - 0.001f);
	}
	const UAttackDefinition* Souls = Load(TEXT("DA_HarvestedSouls"));
	if (TestTrue(TEXT("Harvested Souls: six souls of 25 from his head, no sweep"), Souls && Souls->Delivery == EAttackDelivery::Souls
		&& Souls->SoulCount == 6 && Souls->DeliveryDamage == 25.f && Souls->DeliverySocket == FName(TEXT("head"))
		&& Souls->SocketStart.IsNone()))
	{
		const FAttackTiming T = Souls->GetTiming();
		TestTrue(FString::Printf(TEXT("Harvested Souls: two let go together fly %.2f-%.2f s apart (at least your second dodge + 0.20), each brightening %.2f s first"),
			Souls->SoulInterval, Souls->SoulIntervalMax, Souls->SoulTell),
			Souls->SoulInterval >= MinHitGap() - 0.001f && Souls->SoulIntervalMax >= Souls->SoulInterval && Souls->SoulTell > 0.f && Souls->SoulTell < Souls->SoulInterval);
		TestTrue(TEXT("Harvested Souls: they appear during the windup and are his as the hit window opens (0.85 s)"),
			Souls->DeliveryClipAt >= Souls->ClipStartAt && Souls->DeliveryClipAt < Souls->ClipActiveStart && FMath::IsNearlyEqual(T.Windup, 0.85f, 0.001f));
		TestTrue(FString::Printf(TEXT("Harvested Souls: the cast is a short opening now (%.2f s in all, %.2f s recovery)"), T.Total(), T.Recovery),
			T.Recovery <= 1.5f && T.Total() <= 3.f);
		TestTrue(TEXT("Harvested Souls: they lead where you're heading, the second of two curves in"), Souls->DeliveryLeadMax > 0.f && Souls->SoulArcDegrees > 0.f);
		TestTrue(TEXT("Harvested Souls: a steady 15 m/s, homing at 420 deg/s until 2.2 m from you, reach 45 m"),
			Souls->DeliverySpeed == 1500.f && Souls->SoulHomingRate == 420.f && Souls->SoulCommitDistance == 220.f && Souls->DeliveryReach == 4500.f);
	}
	// The orb shot sends them: he points the hammer at you, the souls he chose brighten through the whole gesture and fly
	// as the point lands. A gesture long enough to read, and no hit of its own.
	const UAttackDefinition* Shot = Load(TEXT("DA_OrbShot"));
	if (TestTrue(TEXT("the orb shot: the pointing gesture, with no sweep, damage or delivery of its own"), Shot && Shot->Clip
		&& Shot->Clip->GetName() == TEXT("Emote_Pointing_MC_T3") && Shot->SocketStart.IsNone() && Shot->Damage == 0.f && Shot->Delivery == EAttackDelivery::None))
	{
		const FAttackTiming T = Shot->GetTiming();
		TestTrue(FString::Printf(TEXT("the orb shot: a %.2f s windup (0.6-0.8, the souls' tell), a short recovery (%.2f s)"), T.Windup, T.Recovery),
			T.Windup >= 0.6f && T.Windup <= 0.8f && T.Recovery <= 0.6f);
	}
	// His magic has a body you can see: each soul and each Soul Mark shot is a ball close to its hit size, and Soul
	// Siphon's tether is a line from his hand to you.
	for (const TCHAR* Name : { TEXT("DA_HarvestedSouls"), TEXT("DA_SoulMark"), TEXT("DA_SoulMarkPhaseTwo") })
	{
		const UAttackDefinition* Def = Load(Name);
		TestTrue(FString::Printf(TEXT("%s: a %.0f cm ball in its own material, close to its %.0f cm hit size"), Name, Def ? Def->DeliveryBodySize : 0.f,
			Def ? 2.f * Def->DeliveryRadius : 0.f), Def && Def->DeliveryBodyMesh && Def->DeliveryBodyMaterial
			&& Def->DeliveryBodySize >= 1.5f * Def->DeliveryRadius && Def->DeliveryBodySize <= 2.f * Def->DeliveryRadius);
	}
	const UAttackDefinition* Siphon = Load(TEXT("DA_SoulSiphon"));
	TestTrue(TEXT("Soul Siphon: its tether is a line in its own material, a few cm thick"), Siphon && Siphon->Delivery == EAttackDelivery::Drain
		&& Siphon->TetherMesh && Siphon->TetherMaterial && Siphon->TetherWidth >= 3.f && Siphon->TetherWidth <= 20.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAttackDataHarvest, "BossTest.Data.Harvest", AttackDataTestFlags)
bool FAttackDataHarvest::RunTest(const FString& Parameters)
{
	// The Harvest as built (Step 9c): five versions rolled at commit with the gap study's chances, five mirrored swings
	// whose hits go active 0.75 s apart (1.05 s for the late hit 4) and never closer than your second dodge + 0.20, a
	// stop version for every hit a later one follows (so a broken guard stops him), five dodges inside your stamina, every
	// hit pressing in, the hammer lit through the string, and a breather after it.
	const ABossCharacter* Boss = BossDefaults();
	const FBossAction* Harvest = Boss ? Boss->PhaseTwoActions.FindByPredicate([](const FBossAction& A) { return A.Name == FName(TEXT("TheHarvest")); }) : nullptr;
	if (!TestNotNull(TEXT("the Harvest on BP_Sevarog's phase-two moves"), Harvest))
	{
		return false;
	}
	const USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/ParagonSevarog/Characters/Heroes/Sevarog/Meshes/Sevarog.Sevarog"));
	TestEqual(TEXT("five versions"), Harvest->Variants.Num(), 5);
	TestTrue(TEXT("0-3.8 m, front and sides, 25 s cooldown, answers dodging"), Harvest->MaxRange == 380.f && Harvest->MinRange == 0.f
		&& Harvest->Angle == EBossActionAngle::FrontAndSides && Harvest->Cooldown == 25.f && Harvest->Counters.bDodging);
	TestEqual(TEXT("it counts as two big attacks, so his breather follows"), Harvest->Majors, 2);
	TestTrue(TEXT("the hammer stays lit through it"), Harvest->LastingEffect != nullptr && Harvest->LastingEffectSocket == FName(TEXT("Weapon_01"))
		&& Mesh && Mesh->FindSocket(Harvest->LastingEffectSocket));

	float Total = 0.f, StopAt3 = 0.f, ToHit4 = 0.f, Late = 0.f, Fifth = 0.f;
	const float Gap = MinHitGap();
	const UClass* PlayerClass = LoadClass<APlayerCharacter>(nullptr, TEXT("/Game/BossTest/BP_FengMao.BP_FengMao_C"));
	const APlayerCharacter* You = PlayerClass ? PlayerClass->GetDefaultObject<APlayerCharacter>() : nullptr;
	const FPlayerTuning Rules = You ? You->Rules : FPlayerTuning();
	for (int32 v = 0; v < Harvest->Variants.Num(); ++v)
	{
		const FBossActionVariant& V = Harvest->Variants[v];
		const TArray<TObjectPtr<UAttackDefinition>>& Steps = V.Steps;
		const int32 N = Steps.Num();
		TestTrue(FString::Printf(TEXT("version %d ends alone (no combo after the Harvest)"), v), V.bEndsAlone);
		Total += V.Chance;
		if (N == 3)
		{
			StopAt3 += V.Chance;
		}
		else if (N >= 4)
		{
			ToHit4 += V.Chance;
			Late += Steps[3] && Steps[3]->GetName().Contains(TEXT("Delayed")) ? V.Chance : 0.f;
			Fifth += N == 5 ? V.Chance : 0.f;
		}
		TestTrue(FString::Printf(TEXT("version %d: three to five hits"), v), N >= 3 && N <= 5);
		TestTrue(FString::Printf(TEXT("version %d: five dodges or fewer fit in your stamina (%d x %.0f of %.0f)"), v, N, Rules.DodgeCost, Rules.StaminaMax),
			N * Rules.DodgeCost <= Rules.StaminaMax);
		for (int32 i = 0; i < N; ++i)
		{
			const UAttackDefinition* A = Steps[i];
			if (!TestNotNull(FString::Printf(TEXT("version %d, hit %d"), v, i + 1), A) || !TestNotNull(TEXT("its clip"), A->Clip.Get()))
			{
				continue;
			}
			const FString Clip = A->Clip->GetPathName();
			TestTrue(FString::Printf(TEXT("%s: a mirrored clip on his skeleton (%s)"), *A->GetName(), *Clip), Clip.Contains(TEXT("/Retargeted/Sevarog/"))
				&& Clip.Contains(TEXT("_Mirrored")) && Mesh && A->Clip->GetSkeleton() == Mesh->GetSkeleton());
			TestTrue(FString::Printf(TEXT("%s: presses in, leading a runner"), *A->GetName()), A->bPressesIn && A->LungeAim == ELungeAim::Intercept);
			if (i + 1 < N)
			{
				const UAttackDefinition* Next = Steps[i + 1];
				const FAttackTiming T = A->GetTiming();
				const float Apart = T.Active + T.Recovery + Next->GetTiming().Windup;
				const float Want = Next->GetName().Contains(TEXT("Delayed")) ? 1.05f : 0.75f;
				TestEqual(FString::Printf(TEXT("%s to %s: actives %.2f s apart"), *A->GetName(), *Next->GetName(), Apart), Apart, Want, 0.005f);
				TestTrue(FString::Printf(TEXT("%s to %s: at least your second dodge + 0.20 (%.2f)"), *A->GetName(), *Next->GetName(), Gap), Apart >= Gap - 0.001f);
				TestEqual(FString::Printf(TEXT("%s: no recovery of its own, the next hit follows"), *A->GetName()), T.Recovery, 0.f, 0.001f);
				// The stop version: same clip, windup and hit window (what SwapRecovery needs), with a recovery.
				const UAttackDefinition* Stop = A->StopVersion;
				if (TestNotNull(FString::Printf(TEXT("%s has a stop version, for a broken guard"), *A->GetName()), Stop))
				{
					const FAttackTiming S = Stop->GetTiming();
					TestTrue(FString::Printf(TEXT("%s: %s can swap in (same clip, windup and hit window) and recovers"), *A->GetName(), *Stop->GetName()),
						Stop->Clip == A->Clip && FMath::IsNearlyEqual(S.Windup, T.Windup, 0.001f) && FMath::IsNearlyEqual(S.Active, T.Active, 0.001f) && S.Recovery >= 1.0f);
				}
			}
			else
			{
				TestTrue(FString::Printf(TEXT("%s ends the string with a long recovery (%.2f s)"), *A->GetName(), A->GetTiming().Recovery), A->GetTiming().Recovery >= 1.2f - 0.001f);
			}
		}
		if (N == 5)
		{
			TestTrue(TEXT("hit 5 is the overhead: 55, knocking you down"), Steps[4] && Steps[4]->bKnockdown && Steps[4]->Damage == 55.f);
		}
	}
	if (Total > 0.f)
	{
		TestEqual(TEXT("he stops after hit 3 30% of the time"), StopAt3 / Total, 0.30f, 0.001f);
		TestEqual(TEXT("he waits before hit 4 (embers) 25% of the time"), Late / Total, 0.25f, 0.001f);
		TestEqual(TEXT("he goes on at the beat 45% of the time"), (ToHit4 - Late) / Total, 0.45f, 0.001f);
		TestEqual(TEXT("after hit 4, a fifth half the time"), ToHit4 > 0.f ? Fifth / ToHit4 : 0.f, 0.5f, 0.001f);
	}
	const UAttackDefinition* First = Harvest->Variants.Num() > 0 && Harvest->Variants[0].Steps.Num() > 0 ? Harvest->Variants[0].Steps[0].Get() : nullptr;
	TestTrue(TEXT("hit 1 starts with a flash on the hammer and a longer windup than his other openers"), First && First->Cues.Num() > 0
		&& First->Cues[0].Socket == FName(TEXT("Weapon_01")) && First->GetTiming().Windup >= 0.8f - 0.001f);
	const UAttackDefinition* LateHit = LoadObject<UAttackDefinition>(nullptr, TEXT("/Game/BossTest/Attacks/Boss/DA_Harvest4Delayed.DA_Harvest4Delayed"));
	TestTrue(TEXT("the late hit 4 has no tell: you read the held pose"), LateHit && LateHit->Cues.Num() == 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAttackDataSoulStep, "BossTest.Data.SoulStep", AttackDataTestFlags)
bool FAttackDataSoulStep::RunTest(const FString& Parameters)
{
	// Soul Step as built: a step action whose versions are left, right and back, each a 0.35 s burst with no hit, held in
	// its lean, that goes to the spot he picks (far enough for his step), leaves afterimages and keeps turning to face you
	// through the burst.
	const ABossCharacter* Boss = BossDefaults();
	const FBossAction* Step = Boss ? Boss->PhaseTwoActions.FindByPredicate([](const FBossAction& A) { return A.Name == FName(TEXT("SoulStep")); }) : nullptr;
	if (!TestNotNull(TEXT("Soul Step on BP_Sevarog's phase-two moves"), Step))
	{
		return false;
	}
	TestTrue(TEXT("a step: it only opens combos"), Step->bIsStep);
	TestTrue(TEXT("0-3.8 m, front and sides, 8 s cooldown, answers circling"), Step->MaxRange == 380.f && Step->Angle == EBossActionAngle::FrontAndSides
		&& Step->Cooldown == 8.f && Step->Counters.bCircling);
	TestTrue(TEXT("the afterimage material is set"), Boss->AfterimageMaterial != nullptr);
	const TCHAR* Names[] = { TEXT("DA_SoulStepLeft"), TEXT("DA_SoulStepRight"), TEXT("DA_SoulStepBack") };
	if (!TestEqual(TEXT("three versions: left, right, back"), Step->Variants.Num(), 3))
	{
		return false;
	}
	const USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/ParagonSevarog/Characters/Heroes/Sevarog/Meshes/Sevarog.Sevarog"));
	for (int32 i = 0; i < 3; ++i)
	{
		const UAttackDefinition* A = Step->Variants[i].Steps.Num() == 1 ? Step->Variants[i].Steps[0].Get() : nullptr;
		if (!TestTrue(FString::Printf(TEXT("version %d is %s"), i, Names[i]), A && A->GetName() == Names[i] && A->Clip))
		{
			continue;
		}
		const FAttackTiming T = A->GetTiming();
		const FLungeWindow Burst = LungeWindow(T, A->LungeStartsBeforeActive, A->LungeEndsIntoActive);
		TestEqual(FString::Printf(TEXT("%s: a 0.35 s burst"), Names[i]), Burst.Duration, 0.35f, 0.001f);
		TestTrue(FString::Printf(TEXT("%s: held in its lean while it bursts"), Names[i]), T.Hold >= Burst.Duration - 0.001f);
		TestTrue(FString::Printf(TEXT("%s: no hit, no weapon"), Names[i]), A->Damage == 0.f && A->SocketStart.IsNone() && A->Delivery == EAttackDelivery::None);
		TestTrue(FString::Printf(TEXT("%s: goes to his spot, as far as his step"), Names[i]), A->LungeAim == ELungeAim::Point && A->LungeCap >= Boss->StepDistance);
		TestTrue(FString::Printf(TEXT("%s: afterimages"), Names[i]), A->bAfterimages);
		TestTrue(FString::Printf(TEXT("%s: turns to face you through the whole burst"), Names[i]), A->TrackingRate > 0.f
			&& T.Windup - A->TrackingStopsBeforeActive >= Burst.Start + Burst.Duration - 0.001f);
		TestTrue(FString::Printf(TEXT("%s: on his skeleton, markers inside the clip"), Names[i]), Mesh && A->Clip->GetSkeleton() == Mesh->GetSkeleton()
			&& A->ClipEnd <= A->Clip->GetPlayLength() + 0.01f);
		const TArray<FString> Messages = ValidateTiming(T);
		TestEqual(FString::Printf(TEXT("%s: timing valid (%s)"), Names[i], *FString::Join(Messages, TEXT(" "))), Messages.Num(), 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAttackDataBossHitStops, "BossTest.Data.BossHitStops", AttackDataTestFlags)
bool FAttackDataBossHitStops::RunTest(const FString& Parameters)
{
	// His hit-stop scales with the hit like yours: 0.10 s for a hit that knocks you down, 0.07 s for the rest, 0.05 s
	// for a harvested soul.
	const TCHAR* Names[] = {
		TEXT("DA_ExecutionersSwing"), TEXT("DA_DelayedExecution"), TEXT("DA_ReverseSweep"), TEXT("DA_CrushingOverhead"), TEXT("DA_DoubleExecution1"),
		TEXT("DA_DoubleExecution2Fast"), TEXT("DA_PunishmentSweep"), TEXT("DA_JudgmentSlam"), TEXT("DA_AdvanceSwing"), TEXT("DA_SoulCleave"),
		TEXT("DA_ReapingCross1"), TEXT("DA_ReapingCross2"), TEXT("DA_PursuitSwing"), TEXT("DA_ExecutionersFinale"), TEXT("DA_Harvest1"),
		TEXT("DA_Harvest2"), TEXT("DA_Harvest3"), TEXT("DA_Harvest4"), TEXT("DA_Harvest4Delayed"), TEXT("DA_Harvest5"),
		TEXT("DA_ReapingCross1Delayed"), TEXT("DA_ReapingCross2Delayed"), TEXT("DA_SoulCleaveDelayed"), TEXT("DA_ReapingCross1Opener"),
	};
	for (const TCHAR* Name : Names)
	{
		const UAttackDefinition* A = LoadObject<UAttackDefinition>(nullptr, *FString::Printf(TEXT("/Game/BossTest/Attacks/Boss/%s.%s"), Name, Name));
		if (!TestNotNull(FString::Printf(TEXT("%s exists"), Name), A))
		{
			continue;
		}
		const float Want = A->bKnockdown ? 0.10f : 0.07f;
		TestTrue(FString::Printf(TEXT("%s: %.2f s (%s)"), Name, A->HitStop, A->bKnockdown ? TEXT("knocks you down") : TEXT("a normal hit")), FMath::IsNearlyEqual(A->HitStop, Want, 0.001f));
	}
	const UAttackDefinition* Souls = LoadObject<UAttackDefinition>(nullptr, TEXT("/Game/BossTest/Attacks/Boss/DA_HarvestedSouls.DA_HarvestedSouls"));
	TestTrue(TEXT("a harvested soul: 0.05 s"), Souls && FMath::IsNearlyEqual(Souls->DeliveryHitStop, 0.05f, 0.001f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAttackDataStaggerWindows, "BossTest.Data.StaggerWindows", AttackDataTestFlags)
bool FAttackDataStaggerWindows::RunTest(const FString& Parameters)
{
	// His staggers: 2.4 s in phase one, 2.0 s in phase two. The finisher window stays open until he starts to stand up, in
	// both long enough to see the slump after the hit that broke him and press then (1.34 s in the 2026-12-17 play, twice,
	// against a window that closed at 1.25). A late one holds him down until it has landed. Phase two's stagger still
	// leaves room for a charged heavy before it ends.
	const ABossCharacter* Boss = BossDefaults();
	if (!TestTrue(TEXT("BP_Sevarog with its stand-up clip"), Boss && Boss->StunEndClip && Boss->GetCombatant()))
	{
		return false;
	}
	const float StandUp = Boss->StunEndClip->GetPlayLength() / Boss->StunEndRate;
	const float One = Boss->GetCombatant()->StaggerDuration;
	const float Two = Boss->PhaseTwoStaggerDuration;
	TestEqual(TEXT("phase one: a 2.4 s stagger"), One, 2.4f, 0.001f);
	TestEqual(TEXT("phase two: a 2.0 s stagger"), Two, 2.0f, 0.001f);
	for (const float Length : { One, Two })
	{
		const float Closes = FMath::Min(Boss->FinisherUntil, Length - StandUp);
		TestTrue(FString::Printf(TEXT("a %.1f s stagger: the finisher window closes at %.2f s, 1.42 or later"), Length, Closes), Closes >= 1.42f);
	}
	const UAttackDefinition* Riposte = LoadObject<UAttackDefinition>(nullptr, TEXT("/Game/BossTest/Attacks/Player/DA_Riposte.DA_Riposte"));
	if (TestNotNull(TEXT("DA_Riposte"), Riposte))
	{
		const FAttackTiming Blow = Riposte->GetTiming();
		TestTrue(FString::Printf(TEXT("it lands %.2f s after the press; he stays down %.2f s"), Blow.Windup, Boss->FinisherHoldsHim), Boss->FinisherHoldsHim >= Blow.Windup + 0.15f);
		TestTrue(TEXT("and he's up before you're free again"), Boss->FinisherHoldsHim + StandUp <= Blow.Total());
	}
	TestTrue(TEXT("with a finisher he stands at 2.40 s, no sooner than either stagger ends"), Boss->FinisherStaggerLength >= One - 0.001f
		&& Boss->FinisherStaggerLength >= Two);
	TestTrue(TEXT("phase two: a charged heavy pressed 0.25 s into his stagger (a reaction) lands before it ends"), 0.25f + 0.88f < Two);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAttackDataStaggerRate, "BossTest.Data.StaggerRate", AttackDataTestFlags)
bool FAttackDataStaggerRate::RunTest(const FString& Parameters)
{
	// His stagger bar (section 9), set from the 2026-12-14 playtest's hits replayed through the rules
	// (Docs/tools/poise_replay.py): about one stagger every minute and a half for that play. Phase one 750; phase two
	// 550, since you hit far less there; both draining 5/s once 5 s pass without poise damage.
	const ABossCharacter* Boss = BossDefaults();
	if (!TestTrue(TEXT("BP_Sevarog"), Boss && Boss->GetCombatant()))
	{
		return false;
	}
	const UCombatantComponent* C = Boss->GetCombatant();
	TestEqual(TEXT("phase one: 750"), C->PoiseThreshold, 750.f, 0.001f);
	TestEqual(TEXT("phase two: 550"), Boss->PhaseTwoPoiseThreshold, 550.f, 0.001f);
	TestEqual(TEXT("draining 5/s"), C->PoiseDecayRate, 5.f, 0.001f);
	TestEqual(TEXT("once 5 s pass without poise damage"), C->PoiseDecayDelay, 5.f, 0.001f);
	// The finishing blow's cue on his chest is bright enough to see in daylight (it was 40 cd and went unnoticed).
	TestTrue(TEXT("a bright finisher glow: 160 cd or more"), Boss->FinisherGlowIntensity >= 160.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAttackDataHitLooks, "BossTest.Data.HitLooks", AttackDataTestFlags)
bool FAttackDataHitLooks::RunTest(const FString& Parameters)
{
	// Your hits on him: his own look in each phase (his melee impact and embers, then soul), never Feng Mao's sparkle
	// burst, at a size you can see from your camera (BossTestShots.Hit shows it).
	const ABossCharacter* Boss = BossDefaults();
	if (!TestTrue(TEXT("BP_Sevarog"), Boss && Boss->GetCombatant()))
	{
		return false;
	}
	auto NoSparkle = [](const TArray<TObjectPtr<UParticleSystem>>& Effects)
	{
		return Effects.Num() > 0 && !Effects.ContainsByPredicate([](const UParticleSystem* E) { return !E || E->GetName().Contains(TEXT("FengMao")); });
	};
	TestTrue(TEXT("phase one: his own hit look, not Feng Mao's sparkle"), NoSparkle(Boss->PhaseOneHitEffects));
	TestTrue(TEXT("phase two: his own too"), NoSparkle(Boss->PhaseTwoHitEffects));
	TestTrue(TEXT("and they differ (he's losing his form)"), Boss->PhaseOneHitEffects != Boss->PhaseTwoHitEffects);
	TestTrue(TEXT("full size: at 0.4 it was a few pixels from your camera"), Boss->GetCombatant()->OwnHitEffectScale >= 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAttackDataPhaseTwoPunishLadder, "BossTest.Data.PhaseTwoPunishLadder", AttackDataTestFlags)
bool FAttackDataPhaseTwoPunishLadder::RunTest(const FString& Parameters)
{
	// Phase two's punish ladder: when a string ends, after a clean dodge of its last hit (t = 0 at that hit's active start),
	// the listed answer frees you a little before his fastest next attack can land: his hit window and recovery, the
	// shortest pause (a hit ends his breather, so it never counts), then the windup of phase two's fastest opener. Ordinary
	// moves leave room for a dodge light; the big ones that end strings pay more.
	const ABossCharacter* Boss = BossDefaults();
	if (!TestNotNull(TEXT("BP_Sevarog"), Boss))
	{
		return false;
	}
	const float DodgeAttack = FPlayerTuning().DodgeAttackFrom;
	const UAttackDefinition* DL1 = LoadAttack(TEXT("DA_DodgeLight1"));
	const UAttackDefinition* DL2 = LoadAttack(TEXT("DA_DodgeLight2"));
	const UAttackDefinition* H = LoadAttack(TEXT("DA_Heavy"));
	const UAttackDefinition* CH = LoadAttack(TEXT("DA_ChargedHeavy"));
	const UAttackDefinition* L1 = LoadAttack(TEXT("DA_Light1"));
	if (!TestTrue(TEXT("the player's attacks exist"), DL1 && DL2 && H && CH && L1))
	{
		return false;
	}
	const float DodgeLight = DodgeAttack + DL1->GetTiming().Total();
	const float DodgeLightFinisher = DodgeAttack + DL1->GetTiming().ChainFrom + DL2->GetTiming().Total();
	const float ChargedLine = DodgeAttack + DL1->GetTiming().ChainFrom + (H->BranchAt + CH->GetTiming().ChainFrom) + L1->GetTiming().Total();

	auto Find = [Boss](FName Name) { return Boss->PhaseTwoActions.FindByPredicate([Name](const FBossAction& A) { return A.Name == Name; }); };
	// His fastest opener: the shortest time from any phase-two move's start to its first hit.
	float Fastest = 100.f;
	for (const FBossAction& A : Boss->PhaseTwoActions)
	{
		if (A.Variants.Num() > 0 && A.Variants[0].Steps.Num() > 0 && !A.Variants[0].Steps[0]->SocketStart.IsNone())
		{
			const UAttackDefinition* First = A.Variants[0].Opener ? A.Variants[0].Opener : A.Variants[0].Steps[0];
			Fastest = FMath::Min(Fastest, First->GetTiming().Windup);
		}
	}
	TestEqual(TEXT("his fastest opener is Soul Cleave's 0.65 s"), Fastest, 0.65f, 0.001f);
	const float PauseFloor = Boss->CommitPause;
	struct FRung { const TCHAR* What; const UAttackDefinition* Last; const TCHAR* Answer; float Free; };
	auto LastOf = [&Find](const TCHAR* Name) -> const UAttackDefinition*
	{
		const FBossAction* A = Find(Name);
		return A && A->Variants.Num() > 0 ? A->Variants[0].Steps.Last().Get() : nullptr;
	};
	auto Attack = [](const TCHAR* Name) { return LoadObject<UAttackDefinition>(nullptr, *FString::Printf(TEXT("/Game/BossTest/Attacks/Boss/%s.%s"), Name, Name)); };
	const FRung Ladder[] = {
		{ TEXT("a string ending on Soul Cleave"), LastOf(TEXT("SoulCleave")), TEXT("a dodge light"), DodgeLight },
		{ TEXT("a string ending on the delayed Cleave"), Attack(TEXT("DA_SoulCleaveDelayed")), TEXT("a dodge light"), DodgeLight },
		{ TEXT("a string ending on Reaping Cross"), LastOf(TEXT("ReapingCross")), TEXT("a dodge light"), DodgeLight },
		{ TEXT("a string ending on its late second hit"), Attack(TEXT("DA_ReapingCross2Delayed")), TEXT("a dodge light"), DodgeLight },
		{ TEXT("a string ending on Harvester's Pursuit"), LastOf(TEXT("HarvestersPursuit")), TEXT("a dodge light"), DodgeLight },
		{ TEXT("Aerial Execution's landing"), LastOf(TEXT("AerialExecution")), TEXT("a dodge light and its finisher"), DodgeLightFinisher },
		{ TEXT("Soul Siphon"), LastOf(TEXT("SoulSiphon")), TEXT("a dodge light and its finisher"), DodgeLightFinisher },
		{ TEXT("the Harvest stopping after hit 3"), Attack(TEXT("DA_Harvest3Stop")), TEXT("a dodge light and its finisher"), DodgeLightFinisher },
		{ TEXT("the Harvest stopping after hit 4"), Attack(TEXT("DA_Harvest4Stop")), TEXT("a dodge light and its finisher"), DodgeLightFinisher },
		{ TEXT("the Harvest stopping after a late hit 4"), Attack(TEXT("DA_Harvest4DelayedStop")), TEXT("a dodge light and its finisher"), DodgeLightFinisher },
		{ TEXT("the Harvest's fifth hit"), Attack(TEXT("DA_Harvest5")), TEXT("a dodge light and its finisher"), DodgeLightFinisher },
		{ TEXT("Executioner's Finale"), LastOf(TEXT("ExecutionersFinale")), TEXT("dodge light, charged heavy, Light 1"), ChargedLine },
		{ TEXT("Soul Eruption"), LastOf(TEXT("SoulEruption")), TEXT("dodge light, charged heavy, Light 1"), ChargedLine },
	};
	for (const FRung& R : Ladder)
	{
		if (!TestNotNull(FString::Printf(TEXT("%s exists"), R.What), R.Last))
		{
			continue;
		}
		const FAttackTiming T = R.Last->GetTiming();
		const float NextHit = T.Active + T.Recovery + PauseFloor + Fastest;
		TestTrue(FString::Printf(TEXT("%s: %s frees you at %.2f, his next hit at %.2f (0.20 s to spare)"), R.What, R.Answer, R.Free, NextHit),
			R.Free + 0.20f <= NextHit + 0.001f);
	}
	return true;
}

#endif
