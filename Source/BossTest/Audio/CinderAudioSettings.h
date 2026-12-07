// The game's sound choices that don't belong to a fighter: the volume classes and their mix, the menu sounds, the two
// music tracks and the sound credits. It shows in Project Settings as "Cinderwake Audio" and is saved in
// DefaultGame.ini, since the game mode and the menus are plain C++ with no Blueprint to hold sounds.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "CinderAudioSettings.generated.h"

class USoundBase;
class USoundClass;
class USoundMix;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Cinderwake Audio"))
class BOSSTEST_API UCinderAudioSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UCinderAudioSettings();

	// Every sound in the game is in one of these two classes; the Music and Effects sliders set their volumes.
	UPROPERTY(Config, EditAnywhere, Category = "Volumes")
	TSoftObjectPtr<USoundClass> MusicClass;

	UPROPERTY(Config, EditAnywhere, Category = "Volumes")
	TSoftObjectPtr<USoundClass> EffectsClass;

	UPROPERTY(Config, EditAnywhere, Category = "Volumes", meta = (ToolTip = "The mix the sliders' volumes are written into"))
	TSoftObjectPtr<USoundMix> VolumeMix;

	UPROPERTY(Config, EditAnywhere, Category = "Menus", meta = (ToolTip = "The focus moved to another entry, or an option changed"))
	TArray<TSoftObjectPtr<USoundBase>> MenuMove;

	UPROPERTY(Config, EditAnywhere, Category = "Menus", meta = (ToolTip = "An entry was pressed"))
	TArray<TSoftObjectPtr<USoundBase>> MenuConfirm;

	UPROPERTY(Config, EditAnywhere, Category = "Menus", meta = (ToolTip = "Back out of a screen"))
	TArray<TSoftObjectPtr<USoundBase>> MenuBack;

	UPROPERTY(Config, EditAnywhere, Category = "Music", meta = (ToolTip = "Plays from his intro until the transformation. Empty: no music"))
	TSoftObjectPtr<USoundBase> PhaseOneMusic;

	UPROPERTY(Config, EditAnywhere, Category = "Music", meta = (ToolTip = "Takes over at the transformation"))
	TSoftObjectPtr<USoundBase> PhaseTwoMusic;

	UPROPERTY(Config, EditAnywhere, Category = "Music", meta = (ToolTip = "Seconds the music takes to fade in or out"))
	float MusicFade = 2.f;

	UPROPERTY(Config, EditAnywhere, Category = "Credits", meta = (ToolTip = "One line per sound pack or track, with its author and licence, shown on the Credits screen"))
	TArray<FString> SoundCredits;
};
