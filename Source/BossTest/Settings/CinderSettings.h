// The player's settings in one object: Unreal's own (resolution, window mode, vsync, the frame cap, the quality groups,
// render resolution) and ours (brightness, motion blur, the volumes, the camera, screen shake, the bindings, whether
// the controls card has been seen). The
// engine makes it at startup from the class named in DefaultEngine.ini and reads the window and quality from it before
// the first frame; it lives in GameUserSettings.ini.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameUserSettings.h"
#include "Settings/CinderBindings.h"
#include "CinderSettings.generated.h"

enum class ECinderVolume : uint8
{
	Master,
	Music,
	Effects,
	Count
};

// The values the Settings screen offers, kept here so they're tested.
namespace CinderOptions
{
	// The frame caps, in order; 0 is unlimited.
	const TArray<int32>& FrameCaps();

	// Brightness runs 0 to 100 with 50 in the middle; the engine's display gamma runs 1.7 to 2.7 with 2.2 in the middle.
	float GammaFromBrightness(int32 Brightness);

	// Sensitivity runs 0.1 to 3.0 in steps of 0.1; volumes and brightness 0 to 100 in steps of 5; render resolution 50 to
	// 100% in steps of 5.
	constexpr float MinSensitivity = 0.1f;
	constexpr float MaxSensitivity = 3.f;
	constexpr int32 PercentStep = 5;
	constexpr int32 MinRenderScale = 50;

	// Low, Medium, High, Epic.
	FText QualityName(int32 Level);
}

UCLASS()
class BOSSTEST_API UCinderSettings : public UGameUserSettings
{
	GENERATED_BODY()

public:
	UCinderSettings(const FObjectInitializer& ObjectInitializer);

	// The game's settings object (null if DefaultEngine.ini doesn't name this class).
	static UCinderSettings* Get();

	virtual void SetToDefaults() override;
	virtual void LoadSettings(bool bForceReload = false) override;
	// Writes GameUserSettings.ini, unless BossTest.SettingsInMemory is 1 (the tests never write your file).
	virtual void SaveSettings() override;
	virtual void ApplyNonResolutionSettings() override;

	// Brightness, motion blur and the volumes, applied now. Also run once the game's viewport exists, since the
	// motion blur switch lives on the viewport.
	void ApplyLook();

	// The three volume sliders, applied now: Master on the audio device, Music and Effects in the volume mix.
	void ApplyVolumes();

	// On a first launch outside the editor, Unreal's hardware benchmark picks the quality (in the editor it would change
	// the editor's own quality).
	void DetectQualityOnFirstLaunch();

	int32 GetBrightness() const { return Brightness; }
	void SetBrightness(int32 Value);
	bool IsMotionBlurOn() const { return bMotionBlur; }
	void SetMotionBlur(bool bOn);
	int32 GetVolume(ECinderVolume Which) const;
	void SetVolume(ECinderVolume Which, int32 Value);

	// The camera. The fight reads these every frame.
	float GetMouseSensitivity() const { return MouseSensitivity; }
	void SetMouseSensitivity(float Value);
	float GetStickSensitivity() const { return StickSensitivity; }
	void SetStickSensitivity(float Value);
	bool IsInvertY() const { return bInvertY; }
	void SetInvertY(bool bOn);
	bool IsScreenShakeOn() const { return bScreenShake; }
	void SetScreenShake(bool bOn);

	const FCinderBindings& GetBindings() const { return Bindings; }
	// Binds a key (swapping it with wherever it was); false if the slot can't hold it.
	bool Bind(ECinderAction Action, EBindSlot Slot, const FKey& Key);
	// Every binding and camera option back to the defaults.
	void ResetControls();

	// Whether the player has seen the controls card and pressed OK. Until then, Play opens the card first.
	bool HasSeenControls() const { return bSeenControls; }
	void SetSeenControls(bool bSeen) { bSeenControls = bSeen; }

	// Whether the player has landed a finishing blow. Until then, its button shows while it's on offer.
	bool HasLandedFinisher() const { return bLandedFinisher; }
	void SetLandedFinisher(bool bLanded) { bLandedFinisher = bLanded; }

	// After the bindings change: the player controller rebuilds the fight's mapping context.
	FSimpleMulticastDelegate OnBindingsChanged;

	// For the tests: our part of the settings through any config file and back.
	void SaveOursTo(const FString& IniFile);
	void LoadOursFrom(const FString& IniFile);

private:
	void WriteBindingLines();
	void ReadBindingLines();

	UPROPERTY(config)
	int32 Brightness = 50;

	UPROPERTY(config)
	bool bMotionBlur = true;

	UPROPERTY(config)
	int32 MasterVolume = 100;

	UPROPERTY(config)
	int32 MusicVolume = 100;

	UPROPERTY(config)
	int32 EffectsVolume = 100;

	UPROPERTY(config)
	float MouseSensitivity = 1.f;

	UPROPERTY(config)
	float StickSensitivity = 1.f;

	UPROPERTY(config)
	bool bInvertY = false;

	UPROPERTY(config)
	bool bScreenShake = true;

	UPROPERTY(config)
	bool bSeenControls = false;

	UPROPERTY(config)
	bool bLandedFinisher = false;

	// One line per action, "Light=LeftMouseButton,None,Gamepad_RightShoulder" (FCinderBindings::ToLine).
	UPROPERTY(config)
	TArray<FString> BindingLines;

	FCinderBindings Bindings = FCinderBindings::Defaults();
};
