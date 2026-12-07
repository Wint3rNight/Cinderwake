// What a fighter's weapon sounds like: the swing as its hit window opens, and the hit, the block or the deflect where
// the blade met the body. The attack component plays them.
#pragma once

#include "CoreMinimal.h"
#include "WeaponSounds.generated.h"

class USoundBase;

USTRUCT()
struct FWeaponSounds
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Sound", meta = (ToolTip = "The weapon cutting the air as the hit window opens (not before, so it never warns of a delayed swing)"))
	TArray<TObjectPtr<USoundBase>> Swing;

	UPROPERTY(EditAnywhere, Category = "Sound", meta = (ToolTip = "A heavy attack's swing (empty: Swing)"))
	TArray<TObjectPtr<USoundBase>> HeavySwing;

	UPROPERTY(EditAnywhere, Category = "Sound", meta = (ToolTip = "A hit landing on a body: one picked each time, never the same twice in a row"))
	TArray<TObjectPtr<USoundBase>> Hit;

	UPROPERTY(EditAnywhere, Category = "Sound", meta = (ToolTip = "A heavy attack's hit (empty: Hit)"))
	TArray<TObjectPtr<USoundBase>> HeavyHit;

	UPROPERTY(EditAnywhere, Category = "Sound", meta = (ToolTip = "Played on top of every hit, like a blade's slice over the thud"))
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

	UPROPERTY(EditAnywhere, Category = "Sound")
	float SwingVolume = 0.8f;
};

namespace WeaponSound
{
	// Which of Count variants to play, from Roll in [0, 1): never Last again when there's another to choose. -1 when Count is 0.
	BOSSTEST_API int32 PickVariant(int32 Count, int32 Last, float Roll);
}
