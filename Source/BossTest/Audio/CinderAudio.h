// Small helpers the game's sounds go through: playing one take of a set, the menu sounds, and writing the Music and
// Effects sliders into the volume mix.
#pragma once

#include "CoreMinimal.h"

class UObject;
class USoundBase;

enum class ECinderMenuSound : uint8
{
	Move,    // the focus moved to another entry, or an option changed
	Confirm, // an entry was pressed
	Back,    // backed out of a screen
	Count
};

namespace CinderAudio
{
	// A slider's percent (0 to 100) as a sound class volume (0 to 1).
	BOSSTEST_API float ClassVolume(int32 Percent);

	// Writes the Music and Effects volumes into the mix on every audio device. Does nothing until
	// Docs/tools/setup_audio.py has made the classes and the mix.
	BOSSTEST_API void ApplyVolumes(int32 MusicPercent, int32 EffectsPercent);

	// Plays one take of Set at At, never the one played last time (Last remembers it), its pitch varied by up to
	// Jitter either way. At = null plays it flat, as a menu sound that keeps playing while the game is paused. Returns
	// whether a take was chosen; that counts even with no audio device, so the tests can see it.
	BOSSTEST_API bool PlayVariant(const UObject* Context, const TArray<TObjectPtr<USoundBase>>& Set, int32& Last,
		const FVector* At, float Volume = 1.f, float Pitch = 1.f, float Jitter = 0.f);

	// Whether a menu sound may play at Now (seconds): a move stays quiet for a moment after a confirm or a back, so
	// opening a screen plays one sound and not two.
	BOSSTEST_API bool MenuSoundAllowed(ECinderMenuSound Sound, double Now, double LastConfirmOrBack);

	// Plays one of Cinderwake Audio's menu sounds, if the gate above allows it.
	BOSSTEST_API void PlayMenu(const UObject* Context, ECinderMenuSound Sound);

	// Tests: how many menu sounds of a kind passed the gate (counted even when its set is empty).
	BOSSTEST_API int32 MenuSoundsAllowed(ECinderMenuSound Sound);
}
