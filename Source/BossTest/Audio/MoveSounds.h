// What the player's movement sounds like: a whoosh as a dodge or backstep starts, and a step each time a foot plants.
// The steps are read from his foot bones (Audio/Footsteps.h), so they follow the animation at any speed.
#pragma once

#include "CoreMinimal.h"
#include "MoveSounds.generated.h"

class USoundBase;

USTRUCT()
struct FMoveSounds
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Sound", meta = (ToolTip = "A dodge or backstep starting: one picked each time, never the same twice in a row"))
	TArray<TObjectPtr<USoundBase>> Dodge;

	UPROPERTY(EditAnywhere, Category = "Sound", meta = (ToolTip = "A foot planting while he moves"))
	TArray<TObjectPtr<USoundBase>> Footstep;

	UPROPERTY(EditAnywhere, Category = "Sound")
	float DodgeVolume = 1.f;

	UPROPERTY(EditAnywhere, Category = "Sound")
	float FootstepVolume = 0.5f;

	UPROPERTY(EditAnywhere, Category = "Sound", meta = (ToolTip = "Each sound's pitch varies by up to this much either way"))
	float PitchJitter = 0.06f;

	UPROPERTY(EditAnywhere, Category = "Footsteps", meta = (ToolTip = "The bones whose height over the floor says when a foot plants"))
	FName LeftFoot = TEXT("foot_l");

	UPROPERTY(EditAnywhere, Category = "Footsteps")
	FName RightFoot = TEXT("foot_r");

	UPROPERTY(EditAnywhere, Category = "Footsteps", meta = (ToolTip = "cm over the floor a foot must rise past before it can plant again"))
	float StepUpHeight = 22.f;

	UPROPERTY(EditAnywhere, Category = "Footsteps", meta = (ToolTip = "cm over the floor at which a lifted foot has planted"))
	float StepDownHeight = 14.f;
};
