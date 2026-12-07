#include "Audio/CinderAudioSettings.h"

UCinderAudioSettings::UCinderAudioSettings()
{
	CategoryName = TEXT("Game");
	// Made by Docs/tools/setup_audio.py. The sounds themselves are filled in by Docs/tools/import_sounds.py.
	MusicClass = TSoftObjectPtr<USoundClass>(FSoftObjectPath(TEXT("/Game/BossTest/Audio/SC_Music.SC_Music")));
	EffectsClass = TSoftObjectPtr<USoundClass>(FSoftObjectPath(TEXT("/Game/BossTest/Audio/SC_Effects.SC_Effects")));
	VolumeMix = TSoftObjectPtr<USoundMix>(FSoftObjectPath(TEXT("/Game/BossTest/Audio/SM_Volumes.SM_Volumes")));
}
