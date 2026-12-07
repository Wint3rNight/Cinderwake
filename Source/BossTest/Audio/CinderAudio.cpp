#include "Audio/CinderAudio.h"

#include "Audio/CinderAudioSettings.h"
#include "AudioDevice.h"
#include "AudioDeviceManager.h"
#include "Combat/WeaponSounds.h"
#include "Engine/Engine.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"

namespace
{
	// How long a move stays quiet after a confirm or a back.
	constexpr double MenuMoveQuiet = 0.15;

	double LastConfirmOrBackTime = -1000.0;
	int32 LastMenuTake[(int32)ECinderMenuSound::Count] = { -1, -1, -1 };
	int32 MenuAllowedCount[(int32)ECinderMenuSound::Count] = { 0, 0, 0 };

	const TArray<TSoftObjectPtr<USoundBase>>& MenuSet(const UCinderAudioSettings& Settings, ECinderMenuSound Sound)
	{
		switch (Sound)
		{
		case ECinderMenuSound::Confirm: return Settings.MenuConfirm;
		case ECinderMenuSound::Back: return Settings.MenuBack;
		default: return Settings.MenuMove;
		}
	}
}

float CinderAudio::ClassVolume(int32 Percent)
{
	return FMath::Clamp(Percent, 0, 100) / 100.f;
}

void CinderAudio::ApplyVolumes(int32 MusicPercent, int32 EffectsPercent)
{
	const UCinderAudioSettings* Settings = GetDefault<UCinderAudioSettings>();
	USoundMix* Mix = Settings->VolumeMix.LoadSynchronous();
	USoundClass* Music = Settings->MusicClass.LoadSynchronous();
	USoundClass* Effects = Settings->EffectsClass.LoadSynchronous();
	FAudioDeviceManager* Devices = GEngine ? GEngine->GetAudioDeviceManager() : nullptr;
	if (!Mix || !Devices)
	{
		return;
	}
	const float MusicVolume = ClassVolume(MusicPercent);
	const float EffectsVolume = ClassVolume(EffectsPercent);
	Devices->IterateOverAllDevices([=](Audio::FDeviceId, FAudioDevice* Device)
	{
		if (!Device)
		{
			return;
		}
		if (Music)
		{
			Device->SetSoundMixClassOverride(Mix, Music, MusicVolume, 1.f, 0.f, true);
		}
		if (Effects)
		{
			Device->SetSoundMixClassOverride(Mix, Effects, EffectsVolume, 1.f, 0.f, true);
		}
		// The overrides only count while the mix is active. Pushing it again just raises its count.
		Device->PushSoundMixModifier(Mix);
	});
}

bool CinderAudio::PlayVariant(const UObject* Context, const TArray<TObjectPtr<USoundBase>>& Set, int32& Last,
	const FVector* At, float Volume, float Pitch, float Jitter)
{
	const int32 Pick = WeaponSound::PickVariant(Set.Num(), Last, FMath::FRand());
	if (Pick < 0 || !Set[Pick])
	{
		return false;
	}
	Last = Pick;
	const float Played = Pitch * FMath::FRandRange(1.f - Jitter, 1.f + Jitter);
	if (At)
	{
		UGameplayStatics::PlaySoundAtLocation(Context, Set[Pick], *At, Volume, Played);
	}
	else
	{
		UGameplayStatics::PlaySound2D(Context, Set[Pick], Volume, Played, 0.f, nullptr, nullptr, true);
	}
	return true;
}

bool CinderAudio::MenuSoundAllowed(ECinderMenuSound Sound, double Now, double LastConfirmOrBack)
{
	return Sound != ECinderMenuSound::Move || Now - LastConfirmOrBack >= MenuMoveQuiet;
}

void CinderAudio::PlayMenu(const UObject* Context, ECinderMenuSound Sound)
{
	// Real time, not the game's clock: the menus work while the game is paused.
	const double Now = FPlatformTime::Seconds();
	if (!MenuSoundAllowed(Sound, Now, LastConfirmOrBackTime))
	{
		return;
	}
	if (Sound != ECinderMenuSound::Move)
	{
		LastConfirmOrBackTime = Now;
	}
	++MenuAllowedCount[(int32)Sound];
	TArray<TObjectPtr<USoundBase>> Loaded;
	for (const TSoftObjectPtr<USoundBase>& Soft : MenuSet(*GetDefault<UCinderAudioSettings>(), Sound))
	{
		if (USoundBase* Take = Soft.LoadSynchronous())
		{
			Loaded.Add(Take);
		}
	}
	PlayVariant(Context, Loaded, LastMenuTake[(int32)Sound], nullptr);
}

int32 CinderAudio::MenuSoundsAllowed(ECinderMenuSound Sound)
{
	return MenuAllowedCount[(int32)Sound];
}
