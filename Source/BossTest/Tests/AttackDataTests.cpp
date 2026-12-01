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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAttackDataBossCombos, "BossTest.Data.BossCombos", AttackDataTestFlags)
bool FAttackDataBossCombos::RunTest(const FString& Parameters)
{
	// His combos as built, and the punish-window rules (DECISIONS.md): every follow-up hits late enough after the opener
	// that one dodge light is always safe, Combo F's swing leaves time after the grasp, chain points sit inside the
	// recovery, and every follow-up can turn far enough to reach you.
	const ABossCharacter* Boss = BossDefaults();
	if (!TestNotNull(TEXT("BP_Sevarog"), Boss))
	{
		return false;
	}
	struct FExpect { const TCHAR* Name; const TCHAR* Opener; TArray<const TCHAR*> FollowUps; };
	const FExpect Expected[] = {
		{ TEXT("A"), TEXT("ExecutionersSwing"), { TEXT("PunishmentSweep") } },
		{ TEXT("B"), TEXT("ExecutionersSwing"), { TEXT("DelayedExecution") } },
		{ TEXT("C"), TEXT("ReverseSweep"), { TEXT("CrushingOverhead") } },
		{ TEXT("D"), TEXT("CrushingOverhead"), { TEXT("DelayedExecution") } },
		{ TEXT("E"), TEXT("ExecutionersSwing"), { TEXT("ReverseSweep"), TEXT("JudgmentSlam") } },
		{ TEXT("F"), TEXT("SoulMark"), { TEXT("ExecutionersAdvance") } },
		{ TEXT("G"), TEXT("DoubleExecution"), { TEXT("CrushingOverhead"), TEXT("DelayedExecution") } },
	};
	TestEqual(TEXT("seven combos"), Boss->Combos.Num(), 7);
	const FBossCombo* G = Boss->Combos.FindByPredicate([](const FBossCombo& X) { return X.Name == FName(TEXT("G")); });
	TestTrue(TEXT("G: after a breather, once its moves are known, every 25 s, counting as two majors"),
		G && G->bNeedsFreshBeat && G->bNeedsSeen && G->Cooldown == 25.f && G->Majors == 2);
	const FBossAction* Double = Boss->Actions.FindByPredicate([](const FBossAction& A) { return A.Name == FName(TEXT("DoubleExecution")); });
	TestTrue(TEXT("Double Execution's stop branch ends alone"), Double && Double->Variants.Num() == 3 && Double->Variants[2].bEndsAlone
		&& !Double->Variants[0].bEndsAlone && !Double->Variants[1].bEndsAlone);
	for (const FExpect& E : Expected)
	{
		const FBossCombo* C = Boss->Combos.FindByPredicate([&E](const FBossCombo& X) { return X.Name == FName(E.Name); });
		if (!TestNotNull(FString::Printf(TEXT("combo %s"), E.Name), C) || !TestEqual(FString::Printf(TEXT("%s: its opener"), E.Name), C->Opener, FName(E.Opener))
			|| !TestEqual(FString::Printf(TEXT("%s: its follow-ups"), E.Name), C->FollowUps.Num(), E.FollowUps.Num()))
		{
			continue;
		}
		const FBossAction* Prev = FindAction(Boss, C->Opener);
		const UAttackDefinition* PrevOwn = nullptr;
		for (int32 i = 0; i < C->FollowUps.Num(); ++i)
		{
			const FBossComboLink& Link = C->FollowUps[i];
			TestEqual(FString::Printf(TEXT("%s: follow-up %d"), E.Name, i + 1), Link.Action, FName(E.FollowUps[i]));
			const FBossAction* Next = FindAction(Boss, Link.Action);
			if (!TestTrue(FString::Printf(TEXT("%s: its actions exist"), E.Name), Prev && Next))
			{
				break;
			}
			const FAttackTiming Opener = PrevOwn ? PrevOwn->GetTiming() : LastStepTiming(*Prev);
			TestTrue(FString::Printf(TEXT("%s: chain point %.2f inside the %.2f s recovery"), E.Name, Link.ChainIntoRecovery, Opener.Recovery),
				Link.ChainIntoRecovery >= 0.f && Link.ChainIntoRecovery < Opener.Recovery);
			// The follow-up's shortest timing: its hold at the low end of its variation (a combo's own version has none).
			const UAttackDefinition* Own = Link.Attack;
			const float Gap = Opener.Active + Link.ChainIntoRecovery + (Own ? Own->GetTiming().Windup : ActiveStartOf(*Next, Next->Variants[0].HoldExtraMin));
			TestTrue(FString::Printf(TEXT("%s: follow-up %d goes active %.2f s after the previous one (at least 1.40)"), E.Name, i + 1, Gap), Gap >= 1.40f - 0.001f);
			const UAttackDefinition* First = Own ? Own : Next->Variants[0].Steps[0].Get();
			const float Turn = First->TrackingRate * FMath::Max(0.f, First->GetTiming().Windup - First->TrackingStopsBeforeActive);
			TestTrue(FString::Printf(TEXT("%s: follow-up %d tracks %.0f deg before its cutoff (at least 90)"), E.Name, i + 1, Turn), Turn >= 90.f);
			Prev = Next;
			PrevOwn = Own;
		}
	}
	// Combo E's own sweep starts at the exact clip join, with no blend.
	const FBossCombo* ComboE = Boss->Combos.FindByPredicate([](const FBossCombo& X) { return X.Name == FName(TEXT("E")); });
	const FBossAction* Swing = FindAction(Boss, TEXT("ExecutionersSwing"));
	if (ComboE && Swing && ComboE->FollowUps.Num() > 0 && TestNotNull(TEXT("E: its own sweep"), ComboE->FollowUps[0].Attack.Get()))
	{
		const UAttackDefinition* S1 = Swing->Variants[0].Steps.Last();
		const UAttackDefinition* Sweep = ComboE->FollowUps[0].Attack;
		const FAttackTiming T = S1->GetTiming();
		const float ClipAtChain = S1->ClipActiveEnd + ComboE->FollowUps[0].ChainIntoRecovery * (S1->ClipEnd - S1->ClipActiveEnd) / T.Recovery;
		TestTrue(FString::Printf(TEXT("E: the swing's clip is at %.3f when the sweep starts (the join, 1.50)"), ClipAtChain), FMath::Abs(ClipAtChain - 1.50f) < 0.01f);
		const UAttackDefinition* Plain = FindAction(Boss, TEXT("ReverseSweep"))->Variants[0].Steps[0];
		TestTrue(TEXT("E: Reverse Sweep's own clip and damage, from its start, no blend"), Sweep->Clip == Plain->Clip && Sweep->Damage == Plain->Damage
			&& Sweep->ClipStartAt == 0.f && Sweep->BlendIn == 0.f && S1->Clip && S1->Clip->GetName() == TEXT("Swing1_Slow"));
	}
	// Combo F: the Advance's swing comes long enough after the grasp lands from its farthest (the dodge lock plus a
	// reaction), measured at its full range plus your capsule.
	const FBossAction* Mark = FindAction(Boss, TEXT("SoulMark"));
	const FBossAction* Advance = FindAction(Boss, TEXT("ExecutionersAdvance"));
	const FBossCombo* F = Boss->Combos.FindByPredicate([](const FBossCombo& X) { return X.Name == FName(TEXT("F")); });
	if (Mark && Advance && F && F->FollowUps.Num() == 1)
	{
		const UAttackDefinition* Cast = Mark->Variants[0].Steps[0];
		const FAttackTiming T = Cast->GetTiming();
		const float Arrival = T.Windup + (FMath::Max(Advance->MaxRange, Mark->MaxRange) + 38.f) / Cast->DeliverySpeed;
		const float Strike = T.Windup + T.Active + F->FollowUps[0].ChainIntoRecovery + ActiveStartOf(*Advance, 0.f);
		TestTrue(FString::Printf(TEXT("F: the swing %.2f s after the grasp arrives (at least your second dodge + 0.20)"), Strike - Arrival), Strike - Arrival >= MinHitGap() - 0.001f);
	}
	// Delayed Execution keeps its timing variation as a follow-up (B and D), carried per step.
	const FBossAction* Delayed = FindAction(Boss, TEXT("DelayedExecution"));
	TestTrue(TEXT("Delayed Execution varies +-0.10 s"), Delayed && FMath::IsNearlyEqual(Delayed->Variants[0].HoldExtraMin, -0.10f) && FMath::IsNearlyEqual(Delayed->Variants[0].HoldExtraMax, 0.10f));
	return true;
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAttackDataPhaseTwoCombos, "BossTest.Data.PhaseTwoCombos", AttackDataTestFlags)
bool FAttackDataPhaseTwoCombos::RunTest(const FString& Parameters)
{
	// Phase two's moves and combos on BP_Sevarog: section 7's set with section 10's weights, the Siphon's cast rules, and
	// combos whose follow-ups go active at least 0.70 s after the previous hit, chain inside its recovery and can turn
	// far enough to reach you.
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
		{ TEXT("AerialExecution"), 0.5f, 0.8f, 0.4f, 0.f }, { TEXT("SoulEruption"), 0.7f, 0.8f, 0.f, 0.f }, { TEXT("HarvestedSouls"), 0.f, 0.7f, 1.0f, 0.8f },
	};
	TestEqual(TEXT("nine phase-two moves"), Boss->PhaseTwoActions.Num(), 9);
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
	TestTrue(TEXT("Harvested Souls: 4.5-16 m"), Souls && Souls->MinRange == 450.f && Souls->MaxRange == 1600.f);

	struct FExpect { const TCHAR* Name; const TCHAR* Opener; const TCHAR* FollowUp; };
	const FExpect Expected[] = {
		{ TEXT("A"), TEXT("SoulCleave"), TEXT("ReapingCross") },
		{ TEXT("B"), TEXT("ReapingCross"), TEXT("SoulCleave") },
		{ TEXT("D"), TEXT("HarvestersPursuit"), TEXT("ReapingCross") },
		{ TEXT("F"), TEXT("SoulCleave"), TEXT("SoulSiphon") },
		{ TEXT("C"), TEXT("AerialExecution"), TEXT("SoulEruption") },
		{ TEXT("E"), TEXT("HarvestedSouls"), TEXT("HarvestersPursuit") },
	};
	TestEqual(TEXT("six phase-two combos"), Boss->PhaseTwoCombos.Num(), 6);
	for (const FExpect& E : Expected)
	{
		const FBossCombo* C = Boss->PhaseTwoCombos.FindByPredicate([&E](const FBossCombo& X) { return X.Name == FName(E.Name); });
		if (!TestNotNull(FString::Printf(TEXT("combo %s"), E.Name), C) || !TestEqual(FString::Printf(TEXT("%s: its opener"), E.Name), C->Opener, FName(E.Opener))
			|| !TestEqual(FString::Printf(TEXT("%s: one follow-up"), E.Name), C->FollowUps.Num(), 1))
		{
			continue;
		}
		const FBossComboLink& Link = C->FollowUps[0];
		const FBossAction* Prev = Find(C->Opener);
		const FBossAction* Next = Find(Link.Action);
		if (!TestTrue(FString::Printf(TEXT("%s: %s follows"), E.Name, E.FollowUp), Prev && Next && Link.Action == FName(E.FollowUp)))
		{
			continue;
		}
		const FAttackTiming Opener = Prev->Variants[0].Steps.Last()->GetTiming();
		TestTrue(FString::Printf(TEXT("%s: chain point %.2f inside the %.2f s recovery"), E.Name, Link.ChainIntoRecovery, Opener.Recovery),
			Link.ChainIntoRecovery >= 0.f && Link.ChainIntoRecovery < Opener.Recovery);
		const UAttackDefinition* Own = Link.Attack;
		const UAttackDefinition* First = Own ? Own : Next->Variants[0].Steps[0].Get();
		const float Gap = Opener.Active + Link.ChainIntoRecovery + First->GetTiming().Windup;
		TestTrue(FString::Printf(TEXT("%s: the follow-up goes active %.2f s after the opener (at least your second dodge + 0.20)"), E.Name, Gap), Gap >= MinHitGap() - 0.001f);
		const float Turn = First->TrackingRate * FMath::Max(0.f, First->GetTiming().Windup - First->TrackingStopsBeforeActive);
		TestTrue(FString::Printf(TEXT("%s: the follow-up tracks %.0f deg before its cutoff (at least 90)"), E.Name, Turn), Turn >= 90.f);
	}
	for (const FBossCombo& C : Boss->PhaseTwoCombos)
	{
		TestEqual(FString::Printf(TEXT("%s counts as two big attacks, so it ends in his breather"), *C.Name.ToString()), C.Majors, 2);
	}
	const FBossCombo* B = Boss->PhaseTwoCombos.FindByPredicate([](const FBossCombo& X) { return X.Name == FName(TEXT("B")); });
	TestTrue(TEXT("B: its own delayed Soul Cleave, a 1.00 s windup with embers"), B && B->FollowUps.Num() == 1 && B->FollowUps[0].Attack
		&& FMath::IsNearlyEqual(B->FollowUps[0].Attack->GetTiming().Windup, 1.0f, 0.001f) && B->FollowUps[0].Attack->Cues.Num() > 0);

	// Combo E: the Pursuit only starts once the last soul has flown, and its swing lands at least 0.70 s after that soul could
	// reach you from the Pursuit's farthest range (the last soul curves in, so it's the slowest).
	const FBossCombo* E = Boss->PhaseTwoCombos.FindByPredicate([](const FBossCombo& X) { return X.Name == FName(TEXT("E")); });
	const UAttackDefinition* SoulsAttack = Souls && Souls->Variants.Num() > 0 ? Souls->Variants[0].Steps[0].Get() : nullptr;
	if (TestTrue(TEXT("E, its souls and the Pursuit exist"), E && E->FollowUps.Num() == 1 && SoulsAttack && Pursuit && Pursuit->Variants.Num() > 0))
	{
		const FAttackTiming T = SoulsAttack->GetTiming();
		const float PursuitStart = T.Windup + T.Active + E->FollowUps[0].ChainIntoRecovery;
		const float LastSoul = SoulsAttack->SoulReleaseTime(SoulsAttack->SoulCount - 1);
		TestTrue(FString::Printf(TEXT("E: the Pursuit starts at %.2f, after the last soul flies at %.2f"), PursuitStart, LastSoul), PursuitStart > LastSoul);
		const float Far = Pursuit->MaxRange + 150.f; // his radius and yours, about
		const float Flight = FSoulFlight::Aimed(FVector(0.f, 0.f, 400.f), FVector(Far, 0.f, 100.f), SoulsAttack->DeliverySpeed, SoulsAttack->DeliveryReach,
			SoulsAttack->SoulArcDegrees).ArriveAfter;
		float SwingActive = PursuitStart;
		const TArray<TObjectPtr<UAttackDefinition>>& Steps = Pursuit->Variants[0].Steps;
		for (int32 i = 0; i < Steps.Num(); ++i)
		{
			SwingActive += i + 1 < Steps.Num() ? Steps[i]->GetTiming().Total() : Steps[i]->GetTiming().Windup;
		}
		TestTrue(FString::Printf(TEXT("E: the swing lands %.2f s after the last soul arrives from %.1f m (at least your second dodge + 0.20)"), SwingActive - (LastSoul + Flight), Far / 100.f),
			SwingActive - (LastSoul + Flight) >= MinHitGap() - 0.001f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAttackDataSoulMoves, "BossTest.Data.SoulMoves", AttackDataTestFlags)
bool FAttackDataSoulMoves::RunTest(const FString& Parameters)
{
	// His soul moves as built (Step 9b): the leap's rise, commit and landing burst; Soul Eruption's burst all round him and
	// its exposure; the three Harvested Souls and their timing. Bursts resolve within 0.10 s, so a timed dodge clears them.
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
		const float StopsTurning = T.Windup - Leap->TrackingStopsBeforeActive;
		TestTrue(TEXT("the leap: rises 2.5 m and is back on the floor as the hit window opens"),
			Leap->RiseHeight == 250.f && RiseOffsetAt(T.Windup, T.Windup, Leap->RiseHeight, Leap->RiseUntil, Leap->DropTime) == 0.f);
		TestTrue(FString::Printf(TEXT("the leap: turns toward you only on the way up (stops at %.2f, the top at %.2f)"), StopsTurning, Leap->RiseUntil),
			StopsTurning <= Leap->RiseUntil + 0.001f);
		TestTrue(TEXT("the leap: the dive starts after he commits and lands as the hit window opens"),
			T.Windup - Leap->LungeStartsBeforeActive >= StopsTurning - 0.001f && Leap->LungeEndsIntoActive == 0.f);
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
	if (TestTrue(TEXT("Harvested Souls: three souls of 25 at 14 m/s from his head, no sweep"), Souls && Souls->Delivery == EAttackDelivery::Souls
		&& Souls->SoulCount == 3 && Souls->DeliveryDamage == 25.f && Souls->DeliverySpeed == 1400.f && Souls->DeliverySocket == FName(TEXT("head"))
		&& Souls->SocketStart.IsNone()))
	{
		const FAttackTiming T = Souls->GetTiming();
		TestTrue(FString::Printf(TEXT("Harvested Souls: they fly %.2f s apart (at least your second dodge + 0.20), each brightening %.2f s first"), Souls->SoulInterval, Souls->SoulTell),
			Souls->SoulInterval >= MinHitGap() - 0.001f && Souls->SoulTell > 0.f && Souls->SoulTell < Souls->SoulInterval);
		TestTrue(TEXT("Harvested Souls: they fly at 0.85, 1.60 and 2.35 s"), FMath::IsNearlyEqual(Souls->SoulReleaseTime(0), 0.85f, 0.001f)
			&& FMath::IsNearlyEqual(Souls->SoulReleaseTime(2), 2.35f, 0.001f));
		TestTrue(TEXT("Harvested Souls: they appear during the windup"), Souls->DeliveryClipAt >= Souls->ClipStartAt && Souls->DeliveryClipAt < Souls->ClipActiveStart);
		TestTrue(FString::Printf(TEXT("Harvested Souls: the last flies before he can move again (%.2f of %.2f s)"), Souls->SoulReleaseTime(Souls->SoulCount - 1), T.Total()),
			Souls->SoulReleaseTime(Souls->SoulCount - 1) < T.Total());
		TestTrue(TEXT("Harvested Souls: the second leads, the third curves in"), Souls->DeliveryLeadMax > 0.f && Souls->SoulArcDegrees > 0.f);
		TestTrue(TEXT("Harvested Souls: they home at 300 deg/s until 2.5 m from you, reaching 28 m"), Souls->SoulHomingRate == 300.f
			&& Souls->SoulCommitDistance == 250.f && Souls->DeliveryReach == 2800.f);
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
		TEXT("DA_ReapingCross1"), TEXT("DA_ReapingCross2"), TEXT("DA_PursuitSwing"), TEXT("DA_ExecutionersFinale"),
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
	// The finisher window closes as he starts to stand up. Phase one's stagger keeps its 0.35-1.25 s window; phase two's
	// shorter stagger still leaves a window you can hit, and room for a charged heavy before it ends.
	const ABossCharacter* Boss = BossDefaults();
	if (!TestTrue(TEXT("BP_Sevarog with its stand-up clip"), Boss && Boss->StunEndClip && Boss->GetCombatant()))
	{
		return false;
	}
	const float StandUp = Boss->StunEndClip->GetPlayLength() / Boss->StunEndRate;
	const float One = Boss->GetCombatant()->StaggerDuration;
	const float Two = Boss->PhaseTwoStaggerDuration;
	TestEqual(TEXT("phase one: a 1.8 s stagger"), One, 1.8f, 0.001f);
	TestEqual(TEXT("phase two: a 1.4 s stagger"), Two, 1.4f, 0.001f);
	TestEqual(FString::Printf(TEXT("phase one: he starts to stand at %.2f s, where the window closed before"), One - StandUp), One - StandUp, Boss->FinisherUntil, 0.02f);
	const float WindowTwo = FMath::Min(Boss->FinisherUntil, Two - StandUp) - Boss->FinisherFrom;
	TestTrue(FString::Printf(TEXT("phase two: the finisher window lasts %.2f s (0.45 or more)"), WindowTwo), WindowTwo >= 0.45f);
	TestTrue(TEXT("phase two: a charged heavy pressed 0.25 s into his stagger (a reaction) lands before it ends"), 0.25f + 0.88f < Two);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAttackDataPhaseTwoPunishLadder, "BossTest.Data.PhaseTwoPunishLadder", AttackDataTestFlags)
bool FAttackDataPhaseTwoPunishLadder::RunTest(const FString& Parameters)
{
	// Phase two's punish ladder: after a clean dodge (t = 0 at his last hit's active start), each opening's listed answer
	// frees you a little before his fastest next attack can land: his hit window and recovery, the shortest pause (a hit
	// ends his breather, so it never counts), then the windup of phase two's fastest opener.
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
			Fastest = FMath::Min(Fastest, A.Variants[0].Steps[0]->GetTiming().Windup);
		}
	}
	TestEqual(TEXT("his fastest opener is Reaping Cross's 0.48 s"), Fastest, 0.48f, 0.001f);
	const float PauseFloor = Boss->CommitPause;
	struct FRung { const TCHAR* What; const UAttackDefinition* Last; const TCHAR* Answer; float Free; };
	auto LastOf = [&Find](const TCHAR* Name) -> const UAttackDefinition*
	{
		const FBossAction* A = Find(Name);
		return A && A->Variants.Num() > 0 ? A->Variants[0].Steps.Last().Get() : nullptr;
	};
	const FBossCombo* ComboB = Boss->PhaseTwoCombos.FindByPredicate([](const FBossCombo& X) { return X.Name == FName(TEXT("B")); });
	const UAttackDefinition* DelayedCleave = ComboB && ComboB->FollowUps.Num() > 0 ? ComboB->FollowUps[0].Attack.Get() : nullptr;
	const FRung Ladder[] = {
		{ TEXT("Soul Cleave alone"), LastOf(TEXT("SoulCleave")), TEXT("a dodge light"), DodgeLight },
		{ TEXT("Harvester's Pursuit"), LastOf(TEXT("HarvestersPursuit")), TEXT("a dodge light"), DodgeLight },
		{ TEXT("Reaping Cross (alone, or ending A or D)"), LastOf(TEXT("ReapingCross")), TEXT("a dodge light and its finisher"), DodgeLightFinisher },
		{ TEXT("Combo B's delayed Cleave"), DelayedCleave, TEXT("a dodge light and its finisher"), DodgeLightFinisher },
		{ TEXT("Soul Siphon (alone, or ending F)"), LastOf(TEXT("SoulSiphon")), TEXT("a dodge light and its finisher"), DodgeLightFinisher },
		{ TEXT("Executioner's Finale"), LastOf(TEXT("ExecutionersFinale")), TEXT("dodge light, charged heavy, Light 1"), ChargedLine },
		{ TEXT("Aerial Execution's landing"), LastOf(TEXT("AerialExecution")), TEXT("a dodge light and its finisher"), DodgeLightFinisher },
		{ TEXT("Soul Eruption (alone, or ending C)"), LastOf(TEXT("SoulEruption")), TEXT("dodge light, charged heavy, Light 1"), ChargedLine },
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
