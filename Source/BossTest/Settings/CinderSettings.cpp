#include "Settings/CinderSettings.h"

#include "Audio/CinderAudio.h"
#include "AudioDevice.h"
#include "AudioDeviceManager.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ConfigCacheIni.h"

#define LOCTEXT_NAMESPACE "Cinderwake"

namespace
{
	TAutoConsoleVariable<int32> CVarSettingsInMemory(TEXT("BossTest.SettingsInMemory"), 0,
		TEXT("1: the settings change in memory but are never written to GameUserSettings.ini (the tests set it)"));

	constexpr float SettingsMidGamma = 2.2f;
	constexpr float SettingsGammaSpread = 0.5f; // brightness 0 and 100 sit this far either side of the middle

	int32 ClampSettingPercent(int32 Value)
	{
		return FMath::Clamp(Value, 0, 100);
	}

	float ClampSettingSensitivity(float Value)
	{
		// Kept on the slider's 0.1 steps, so a value read back from the file lands on one of its stops.
		return FMath::Clamp(FMath::RoundToFloat(Value * 10.f) / 10.f, CinderOptions::MinSensitivity, CinderOptions::MaxSensitivity);
	}
}

const TArray<int32>& CinderOptions::FrameCaps()
{
	static const TArray<int32> Caps = { 30, 60, 120, 144, 0 };
	return Caps;
}

float CinderOptions::GammaFromBrightness(int32 Brightness)
{
	return SettingsMidGamma + (ClampSettingPercent(Brightness) - 50) / 50.f * SettingsGammaSpread;
}

FText CinderOptions::QualityName(int32 Level)
{
	switch (Level)
	{
	case 0: return LOCTEXT("QLow", "Low");
	case 1: return LOCTEXT("QMedium", "Medium");
	case 2: return LOCTEXT("QHigh", "High");
	case 3: return LOCTEXT("QEpic", "Epic");
	default: return LOCTEXT("QCustom", "Custom");
	}
}

UCinderSettings::UCinderSettings(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

UCinderSettings* UCinderSettings::Get()
{
	return GEngine ? Cast<UCinderSettings>(GEngine->GetGameUserSettings()) : nullptr;
}

void UCinderSettings::SetToDefaults()
{
	Super::SetToDefaults();
	Brightness = 50;
	bMotionBlur = true;
	MasterVolume = MusicVolume = EffectsVolume = 100;
	MouseSensitivity = StickSensitivity = 1.f;
	bInvertY = false;
	bScreenShake = true;
	bSeenControls = false;
	bLandedFinisher = false;
	Bindings = FCinderBindings::Defaults();
	OnBindingsChanged.Broadcast();
}

void UCinderSettings::LoadSettings(bool bForceReload)
{
	Super::LoadSettings(bForceReload);
	ReadBindingLines();
}

void UCinderSettings::SaveSettings()
{
	WriteBindingLines();
	if (CVarSettingsInMemory.GetValueOnGameThread() != 0)
	{
		return;
	}
	Super::SaveSettings();
}

void UCinderSettings::ApplyNonResolutionSettings()
{
	Super::ApplyNonResolutionSettings();
	ApplyLook();
}

void UCinderSettings::ApplyLook()
{
	// Only the game's own settings object touches the screen and the sound (the tests make others).
	if (!GEngine || Get() != this)
	{
		return;
	}
	GEngine->DisplayGamma = CinderOptions::GammaFromBrightness(Brightness);
	if (GEngine->GameViewport)
	{
		GEngine->GameViewport->EngineShowFlags.SetMotionBlur(bMotionBlur);
	}
	ApplyVolumes();
}

void UCinderSettings::ApplyVolumes()
{
	if (!GEngine || Get() != this)
	{
		return;
	}
	// Master is the audio device's own volume; Music and Effects are the two sound classes' volumes in the mix.
	if (FAudioDeviceManager* Audio = GEngine->GetAudioDeviceManager())
	{
		const float Volume = MasterVolume / 100.f;
		Audio->IterateOverAllDevices([Volume](Audio::FDeviceId, FAudioDevice* Device)
		{
			if (Device)
			{
				Device->SetTransientPrimaryVolume(Volume);
			}
		});
	}
	CinderAudio::ApplyVolumes(MusicVolume, EffectsVolume);
}

void UCinderSettings::DetectQualityOnFirstLaunch()
{
	// The benchmark's results start below zero until it has run once.
	if (GIsEditor || GetLastCPUBenchmarkResult() >= 0.f || GetLastGPUBenchmarkResult() >= 0.f)
	{
		return;
	}
	RunHardwareBenchmark();
	ApplyHardwareBenchmarkResults(); // applies and saves
}

void UCinderSettings::SetBrightness(int32 Value)
{
	Brightness = ClampSettingPercent(Value);
	ApplyLook();
}

void UCinderSettings::SetMotionBlur(bool bOn)
{
	bMotionBlur = bOn;
	ApplyLook();
}

int32 UCinderSettings::GetVolume(ECinderVolume Which) const
{
	switch (Which)
	{
	case ECinderVolume::Master: return MasterVolume;
	case ECinderVolume::Music: return MusicVolume;
	case ECinderVolume::Effects: return EffectsVolume;
	default: return 0;
	}
}

void UCinderSettings::SetVolume(ECinderVolume Which, int32 Value)
{
	Value = ClampSettingPercent(Value);
	switch (Which)
	{
	case ECinderVolume::Master: MasterVolume = Value; break;
	case ECinderVolume::Music: MusicVolume = Value; break;
	case ECinderVolume::Effects: EffectsVolume = Value; break;
	default: return;
	}
	ApplyVolumes(); // heard as the slider moves
}

void UCinderSettings::SetMouseSensitivity(float Value)
{
	MouseSensitivity = ClampSettingSensitivity(Value);
}

void UCinderSettings::SetStickSensitivity(float Value)
{
	StickSensitivity = ClampSettingSensitivity(Value);
}

void UCinderSettings::SetInvertY(bool bOn)
{
	bInvertY = bOn;
}

void UCinderSettings::SetScreenShake(bool bOn)
{
	bScreenShake = bOn;
}

bool UCinderSettings::Bind(ECinderAction Action, EBindSlot Slot, const FKey& Key)
{
	if (!Bindings.Bind(Action, Slot, Key))
	{
		return false;
	}
	OnBindingsChanged.Broadcast();
	return true;
}

void UCinderSettings::ResetControls()
{
	Bindings = FCinderBindings::Defaults();
	MouseSensitivity = StickSensitivity = 1.f;
	bInvertY = false;
	bScreenShake = true;
	OnBindingsChanged.Broadcast();
}

void UCinderSettings::WriteBindingLines()
{
	BindingLines.Reset();
	for (int32 A = 0; A < FCinderBindings::NumActions; ++A)
	{
		BindingLines.Add(Bindings.ToLine(static_cast<ECinderAction>(A)));
	}
}

void UCinderSettings::ReadBindingLines()
{
	// Start from the defaults, so an action missing from the file (one added later) keeps its default keys.
	FCinderBindings Read = FCinderBindings::Defaults();
	for (const FString& Line : BindingLines)
	{
		Read.FromLine(Line);
	}
	// A key in two places (a file edited by hand) would fire two actions: fall back to the defaults.
	Bindings = Read.IsValid() ? Read : FCinderBindings::Defaults();
	MouseSensitivity = ClampSettingSensitivity(MouseSensitivity);
	StickSensitivity = ClampSettingSensitivity(StickSensitivity);
	Brightness = ClampSettingPercent(Brightness);
	MasterVolume = ClampSettingPercent(MasterVolume);
	MusicVolume = ClampSettingPercent(MusicVolume);
	EffectsVolume = ClampSettingPercent(EffectsVolume);
	OnBindingsChanged.Broadcast();
}

void UCinderSettings::SaveOursTo(const FString& IniFile)
{
	WriteBindingLines();
	SaveConfig(CPF_Config, *IniFile);
}

void UCinderSettings::LoadOursFrom(const FString& IniFile)
{
	LoadConfig(GetClass(), *IniFile);
	ReadBindingLines();
}

#undef LOCTEXT_NAMESPACE
