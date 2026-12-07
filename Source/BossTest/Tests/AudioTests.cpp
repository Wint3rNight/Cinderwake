// Step 10d's sound rules: footsteps read from the feet, the volume sliders, the menu tick's quiet moment, and that every
// sound put in a slot is in the right sound class.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Audio/CinderAudio.h"
#include "Audio/Footsteps.h"

namespace
{
	constexpr EAutomationTestFlags AudioTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioFootstepPlants, "BossTest.Audio.FootstepPlants", AudioTestFlags)
bool FAudioFootstepPlants::RunTest(const FString& Parameters)
{
	const float Dt = 1.f / 60.f;
	const float Run = 480.f;
	{
		// A foot resting on the floor from the start never plants: it has to be lifted first.
		FFootstepDetector D;
		int32 Steps = 0;
		for (int32 i = 0; i < 60; ++i)
		{
			Steps += D.Update(10.f, 10.f, Run, true, Dt) != 0;
		}
		TestEqual(TEXT("feet that never lift make no steps"), Steps, 0);
	}
	{
		// Up past 22 cm, down past 14 cm: one step. Hovering between the two heights does nothing.
		FFootstepDetector D;
		TestEqual(TEXT("lifted"), D.Update(30.f, 10.f, Run, true, Dt), 0);
		TestEqual(TEXT("between the heights: not yet"), D.Update(18.f, 10.f, Run, true, Dt), 0);
		TestEqual(TEXT("down: the left foot planted"), D.Update(12.f, 10.f, Run, true, 0.2f), 1);
		TestEqual(TEXT("still down: no second step"), D.Update(11.f, 10.f, Run, true, Dt), 0);
		TestEqual(TEXT("back up to 18 cm isn't lifted"), D.Update(18.f, 10.f, Run, true, Dt), 0);
		TestEqual(TEXT("so coming down again isn't a step"), D.Update(10.f, 10.f, Run, true, 0.2f), 0);
	}
	{
		// A jog: the feet take turns, and every plant is a step.
		FFootstepDetector D;
		int32 Left = 0, Right = 0;
		for (int32 i = 0; i < 120; ++i)
		{
			const float T = i * Dt;
			const float L = 10.f + 25.f * FMath::Max(0.f, FMath::Sin(T * 2.f * PI * 1.4f));
			const float R = 10.f + 25.f * FMath::Max(0.f, -FMath::Sin(T * 2.f * PI * 1.4f));
			const int32 Planted = D.Update(L, R, Run, true, Dt);
			Left += (Planted & 1) != 0;
			Right += (Planted & 2) != 0;
		}
		TestTrue(FString::Printf(TEXT("both feet step in two seconds of jogging (%d left, %d right)"), Left, Right), Left >= 2 && Right >= 2);
		TestTrue(TEXT("and they take turns"), FMath::Abs(Left - Right) <= 1);
	}
	{
		// Standing (turning on the spot) and in the air: no sound.
		FFootstepDetector D;
		D.Update(30.f, 10.f, 20.f, true, Dt);
		TestEqual(TEXT("too slow: a plant makes no step"), D.Update(10.f, 10.f, 20.f, true, 0.5f), 0);
		D.Update(30.f, 10.f, Run, false, Dt);
		TestEqual(TEXT("in the air the lift doesn't count, so landing isn't a step"), D.Update(10.f, 10.f, Run, true, 0.5f), 0);
	}
	{
		// A foot can't step twice in under 0.18 s, whatever the pose does.
		FFootstepDetector D;
		D.Update(30.f, 10.f, Run, true, Dt);
		TestEqual(TEXT("first plant"), D.Update(10.f, 10.f, Run, true, 0.5f), 1);
		D.Update(30.f, 10.f, Run, true, 0.05f);
		TestEqual(TEXT("0.1 s later: too soon"), D.Update(10.f, 10.f, Run, true, 0.05f), 0);
		D.Update(30.f, 10.f, Run, true, 0.1f);
		TestEqual(TEXT("well after: a step again"), D.Update(10.f, 10.f, Run, true, 0.1f), 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioClassVolumes, "BossTest.Audio.ClassVolumes", AudioTestFlags)
bool FAudioClassVolumes::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("100% is full volume"), CinderAudio::ClassVolume(100), 1.f);
	TestEqual(TEXT("0% is silent"), CinderAudio::ClassVolume(0), 0.f);
	TestEqual(TEXT("halfway"), CinderAudio::ClassVolume(50), 0.5f);
	TestEqual(TEXT("past the ends is clamped"), CinderAudio::ClassVolume(140), 1.f);
	TestEqual(TEXT("below zero is clamped"), CinderAudio::ClassVolume(-5), 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioMenuSoundGate, "BossTest.Audio.MenuSoundGate", AudioTestFlags)
bool FAudioMenuSoundGate::RunTest(const FString& Parameters)
{
	// A confirm at t = 10: the next screen's focus tick right after it stays quiet, a later move plays.
	TestFalse(TEXT("a move 0.05 s after a confirm is quiet"), CinderAudio::MenuSoundAllowed(ECinderMenuSound::Move, 10.05, 10.0));
	TestTrue(TEXT("a move 0.3 s after plays"), CinderAudio::MenuSoundAllowed(ECinderMenuSound::Move, 10.3, 10.0));
	TestTrue(TEXT("a confirm always plays"), CinderAudio::MenuSoundAllowed(ECinderMenuSound::Confirm, 10.01, 10.0));
	TestTrue(TEXT("a back always plays"), CinderAudio::MenuSoundAllowed(ECinderMenuSound::Back, 10.01, 10.0));
	return true;
}

#if WITH_EDITOR

#include "AssetRegistry/AssetRegistryModule.h"
#include "Audio/CinderAudioSettings.h"
#include "Boss/BossCharacter.h"
#include "Combat/AttackDefinition.h"
#include "Player/PlayerCharacter.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "Sound/SoundWave.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAudioSoundsHaveClasses, "BossTest.Data.SoundsHaveClasses", AudioTestFlags)
bool FAudioSoundsHaveClasses::RunTest(const FString& Parameters)
{
	// The classes and the mix exist (Docs/tools/setup_audio.py), so the sliders have something to set.
	const UCinderAudioSettings* Audio = GetDefault<UCinderAudioSettings>();
	USoundClass* Music = Audio->MusicClass.LoadSynchronous();
	USoundClass* Effects = Audio->EffectsClass.LoadSynchronous();
	TestNotNull(TEXT("SC_Music"), Music);
	TestNotNull(TEXT("SC_Effects"), Effects);
	TestNotNull(TEXT("SM_Volumes"), Audio->VolumeMix.LoadSynchronous());
	if (!Music || !Effects)
	{
		return false;
	}

	// Every sound in a slot is in the Effects class (the tracks in Music), or a slider wouldn't reach it.
	int32 Checked = 0;
	auto Check = [&](const FString& Where, const USoundBase* Sound, const USoundClass* Want)
	{
		++Checked;
		TestTrue(FString::Printf(TEXT("%s: %s is in %s"), *Where, *GetNameSafe(Sound), *GetNameSafe(Want)),
			Sound && Sound->SoundClassObject == Want);
	};
	auto CheckSet = [&](const FString& Where, const TArray<TObjectPtr<USoundBase>>& Set)
	{
		for (const TObjectPtr<USoundBase>& Sound : Set)
		{
			Check(Where, Sound, Effects);
		}
	};
	auto CheckWeapon = [&](const FString& Who, const FWeaponSounds& S)
	{
		CheckSet(Who + TEXT(" swing"), S.Swing);
		CheckSet(Who + TEXT(" heavy swing"), S.HeavySwing);
		CheckSet(Who + TEXT(" hit"), S.Hit);
		CheckSet(Who + TEXT(" heavy hit"), S.HeavyHit);
		CheckSet(Who + TEXT(" hit layer"), S.HitLayer);
		CheckSet(Who + TEXT(" block"), S.Block);
		CheckSet(Who + TEXT(" deflect"), S.Deflect);
	};

	const UClass* PlayerClass = LoadClass<APlayerCharacter>(nullptr, TEXT("/Game/BossTest/BP_FengMao.BP_FengMao_C"));
	const UClass* BossClass = LoadClass<ABossCharacter>(nullptr, TEXT("/Game/BossTest/BP_Sevarog.BP_Sevarog_C"));
	const APlayerCharacter* Player = PlayerClass ? PlayerClass->GetDefaultObject<APlayerCharacter>() : nullptr;
	const ABossCharacter* Boss = BossClass ? BossClass->GetDefaultObject<ABossCharacter>() : nullptr;
	if (TestNotNull(TEXT("BP_FengMao"), Player))
	{
		CheckWeapon(TEXT("Feng Mao's"), Player->WeaponSounds);
		CheckSet(TEXT("Feng Mao's dodge"), Player->MoveSounds.Dodge);
		CheckSet(TEXT("Feng Mao's footstep"), Player->MoveSounds.Footstep);
	}
	if (TestNotNull(TEXT("BP_Sevarog"), Boss))
	{
		CheckWeapon(TEXT("Sevarog's"), Boss->WeaponSounds);
	}

	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	Registry.ScanPathsSynchronous({ TEXT("/Game/BossTest/Attacks") }, true);
	TArray<FAssetData> Attacks;
	Registry.GetAssetsByPath(TEXT("/Game/BossTest/Attacks"), Attacks, true);
	for (const FAssetData& Asset : Attacks)
	{
		if (const UAttackDefinition* Def = Cast<UAttackDefinition>(Asset.GetAsset()))
		{
			CheckSet(Def->GetName() + TEXT(" delivery"), Def->DeliverySound);
			CheckSet(Def->GetName() + TEXT(" delivery impact"), Def->DeliveryImpactSound);
		}
	}

	for (const TArray<TSoftObjectPtr<USoundBase>>* Set : { &Audio->MenuMove, &Audio->MenuConfirm, &Audio->MenuBack })
	{
		for (const TSoftObjectPtr<USoundBase>& Soft : *Set)
		{
			Check(TEXT("a menu sound"), Soft.LoadSynchronous(), Effects);
		}
	}
	for (const TSoftObjectPtr<USoundBase>* Track : { &Audio->PhaseOneMusic, &Audio->PhaseTwoMusic })
	{
		if (Track->IsNull())
		{
			continue;
		}
		const USoundBase* Sound = Track->LoadSynchronous();
		Check(TEXT("a music track"), Sound, Music);
		const USoundWave* Wave = Cast<USoundWave>(Sound);
		TestTrue(FString::Printf(TEXT("%s loops"), *GetNameSafe(Sound)), Wave && Wave->bLooping);
	}
	AddInfo(FString::Printf(TEXT("%d sounds checked"), Checked));
	return true;
}

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
