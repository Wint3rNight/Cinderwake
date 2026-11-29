// The transformation's script: when each beat happens, and which moment of his clip shows at each second.
// Plain data and maths, so it's unit tested; ABossCharacter plays it.
#pragma once

#include "CoreMinimal.h"
#include "Transformation.generated.h"

// The beats, in the order they happen.
enum class ETransformBeat : uint8 { Kneel, Consume, Darken, Roar, Burst, Lift, End, Count };

USTRUCT(BlueprintType)
struct FTransformationScript
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Transformation", meta = (ToolTip = "Seconds in: the hammer is planted and he kneels"))
	float KneelAt = 0.8f;

	UPROPERTY(EditAnywhere, Category = "Transformation", meta = (ToolTip = "Seconds in: the souls start flowing into him"))
	float ConsumeAt = 1.5f;

	UPROPERTY(EditAnywhere, Category = "Transformation", meta = (ToolTip = "Seconds in: the arena starts to darken"))
	float DarkenAt = 2.0f;

	UPROPERTY(EditAnywhere, Category = "Transformation", meta = (ToolTip = "Seconds in: the roar, when the clip throws his head back"))
	float RoarAt = 3.6f;

	UPROPERTY(EditAnywhere, Category = "Transformation", meta = (ToolTip = "Seconds in: the soul burst (looks only, it hurts nobody)"))
	float BurstAt = 4.2f;

	UPROPERTY(EditAnywhere, Category = "Transformation", meta = (ToolTip = "Seconds in: he leaves the floor and the green flames take him"))
	float LiftAt = 4.8f;

	UPROPERTY(EditAnywhere, Category = "Transformation", meta = (ToolTip = "Seconds in: phase two begins"))
	float Length = 6.0f;

	UPROPERTY(EditAnywhere, Category = "Transformation", meta = (ToolTip = "Pairs of (seconds in, clip second), in order; the clip moves in a straight line between them"))
	TArray<FVector2D> ClipKeys = { {0.f, 1.5f}, {0.8f, 2.6f}, {2.2f, 3.5f}, {3.6f, 6.0f}, {4.2f, 6.5f}, {6.0f, 8.0f} };

	float TimeOf(ETransformBeat Beat) const;
	// The clip second to show T seconds in; held at the first and last keys outside them.
	float ClipTimeAt(float T) const;
	// The beats whose time falls in (From, To], as bits (1 << beat). A From below 0 also catches a beat at 0.
	uint32 BeatsBetween(float From, float To) const;
};
