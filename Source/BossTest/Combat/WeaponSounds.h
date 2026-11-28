// The weapons' sounds (feel round 1, 2026-11-29: "I dont think the characters making sound is the sound effect we should go
// for... the weapon hitting the body"): what a fighter's weapon sounds like when it lands, is blocked or is deflected. The
// attack component plays them where the blade met the body.
#pragma once

#include "CoreMinimal.h"
#include "WeaponSounds.generated.h"

class USoundBase;

USTRUCT()
struct FWeaponSounds
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Sound", meta = (ToolTip = "A hit landing on a body: one picked each time, never the same twice in a row"))
	TArray<TObjectPtr<USoundBase>> Hit;

	UPROPERTY(EditAnywhere, Category = "Sound", meta = (ToolTip = "A heavy attack's hit (empty: Hit)"))
	TArray<TObjectPtr<USoundBase>> HeavyHit;

	UPROPERTY(EditAnywhere, Category = "Sound", meta = (ToolTip = "Played under every hit: a blade's slice over the thud"))
	TArray<TObjectPtr<USoundBase>> HitLayer;

	UPROPERTY(EditAnywhere, Category = "Sound", meta = (ToolTip = "The guard stopped it"))
	TArray<TObjectPtr<USoundBase>> Block;

	UPROPERTY(EditAnywhere, Category = "Sound", meta = (ToolTip = "A perfect guard deflected it"))
	TArray<TObjectPtr<USoundBase>> Deflect;

	UPROPERTY(EditAnywhere, Category = "Sound", meta = (ToolTip = "Below 1 for a bigger, heavier weapon"))
	float Pitch = 1.f;

	UPROPERTY(EditAnywhere, Category = "Sound", meta = (ToolTip = "Each sound's pitch varies by up to this much either way, so repeats don't sound copied"))
	float PitchJitter = 0.05f;

	UPROPERTY(EditAnywhere, Category = "Sound")
	float Volume = 1.f;

	UPROPERTY(EditAnywhere, Category = "Sound")
	float LayerVolume = 0.7f;
};

namespace WeaponSound
{
	// Which of Count variants to play, from Roll in [0, 1): never Last again when there's another to choose. -1 when Count is 0.
	BOSSTEST_API int32 PickVariant(int32 Count, int32 Last, float Roll);
}
