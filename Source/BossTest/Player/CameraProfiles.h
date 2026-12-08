// How far back the camera sits and how far it may tilt, by what the fight is doing: normal, close to him, him high in
// the air, or one of his wide attacks (a ring, a soul volley). Section 13 of the spec gives the
// starting numbers. The camera eases between profiles, so a change never snaps. Plain C++ so it's unit tested.
#pragma once

#include "CoreMinimal.h"
#include "CameraProfiles.generated.h"

// One camera setting: the arm's length, the pitch range while locked on, and how far below his lock-on point the
// camera aims (so it frames his chest, not his head, when he's high up).
USTRUCT(BlueprintType)
struct FCameraProfile
{
	GENERATED_BODY()

	FCameraProfile() = default;
	FCameraProfile(float InArmLength, float InPitchMin, float InPitchMax, float InAimDrop)
		: ArmLength(InArmLength), PitchMin(InPitchMin), PitchMax(InPitchMax), AimDrop(InAimDrop)
	{
	}

	UPROPERTY(EditAnywhere, Category = "Camera", meta = (ToolTip = "cm from the player to the camera"))
	float ArmLength = 520.f;

	UPROPERTY(EditAnywhere, Category = "Camera", meta = (ToolTip = "Lowest pitch while locked on, degrees (negative looks down)"))
	float PitchMin = -40.f;

	UPROPERTY(EditAnywhere, Category = "Camera", meta = (ToolTip = "Highest pitch while locked on, degrees"))
	float PitchMax = 20.f;

	UPROPERTY(EditAnywhere, Category = "Camera", meta = (ToolTip = "cm below his lock-on point the camera aims"))
	float AimDrop = 0.f;
};

// What the camera needs to know about the fight this frame.
struct FCameraSituation
{
	float EdgeDistance = 1e6f;  // cm between your capsule and his
	float BossRise = 0.f;       // cm his body is lifted off the floor (the Finale's rise, his flight)
	bool bWideAttack = false;   // one of his attacks that covers a wide area (a ring, a soul volley) is under way
};

// The four profiles and when each applies. Air beats wide beats close beats normal: an attack he rises for often lands
// with a ring, and the camera still has to look up at him while he's up there.
USTRUCT(BlueprintType)
struct FCameraProfiles
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Camera")
	FCameraProfile Normal{520.f, -40.f, 20.f, 0.f};

	UPROPERTY(EditAnywhere, Category = "Camera", meta = (ToolTip = "When you're right up against him"))
	FCameraProfile Close{450.f, -40.f, 20.f, 0.f};

	UPROPERTY(EditAnywhere, Category = "Camera", meta = (ToolTip = "When he's high in the air: further back, tilted up"))
	FCameraProfile Air{650.f, -10.f, 35.f, 40.f};

	UPROPERTY(EditAnywhere, Category = "Camera", meta = (ToolTip = "During his wide attacks: far enough back to see the whole thing"))
	FCameraProfile Wide{700.f, -40.f, 20.f, 0.f};

	UPROPERTY(EditAnywhere, Category = "Camera", meta = (ToolTip = "cm between your bodies under which the close profile applies"))
	float CloseBelow = 250.f;

	UPROPERTY(EditAnywhere, Category = "Camera", meta = (ToolTip = "cm he has to be lifted for the air profile"))
	float AirAbove = 120.f;

	UPROPERTY(EditAnywhere, Category = "Camera", meta = (ToolTip = "How quickly the camera eases to a new profile; higher is quicker"))
	float BlendSpeed = 2.5f;

	// The profile this situation calls for.
	const FCameraProfile& Pick(const FCameraSituation& S) const
	{
		if (S.BossRise >= AirAbove)
		{
			return Air;
		}
		if (S.bWideAttack)
		{
			return Wide;
		}
		return S.EdgeDistance < CloseBelow ? Close : Normal;
	}
};

// Moves From toward To by one frame of easing, every field at the same rate, so the arm and the tilt arrive together.
inline FCameraProfile EaseProfile(const FCameraProfile& From, const FCameraProfile& To, float DeltaTime, float Speed)
{
	FCameraProfile Out;
	Out.ArmLength = FMath::FInterpTo(From.ArmLength, To.ArmLength, DeltaTime, Speed);
	Out.PitchMin = FMath::FInterpTo(From.PitchMin, To.PitchMin, DeltaTime, Speed);
	Out.PitchMax = FMath::FInterpTo(From.PitchMax, To.PitchMax, DeltaTime, Speed);
	Out.AimDrop = FMath::FInterpTo(From.AimDrop, To.AimDrop, DeltaTime, Speed);
	return Out;
}

// A camera shake that moves smoothly: two slow waves per axis at odd frequencies, so it never repeats in an obvious
// way, fading out over the kick. Time is seconds since the kick; Phase is picked once per kick.
inline FVector2D ShakeOffset(float Time, float Strength, const FVector4f& Phase)
{
	const float Y = FMath::Sin(Time * 31.f + Phase.X) * 0.65f + FMath::Sin(Time * 53.f + Phase.Y) * 0.35f;
	const float Z = FMath::Sin(Time * 37.f + Phase.Z) * 0.65f + FMath::Sin(Time * 59.f + Phase.W) * 0.35f;
	return FVector2D(Y, Z) * Strength;
}
