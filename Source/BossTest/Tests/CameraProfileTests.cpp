// The camera's profiles: which one each situation picks, that moving between them eases instead of snapping, and that
// the shake moves smoothly from frame to frame.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Player/CameraProfiles.h"

namespace
{
	constexpr EAutomationTestFlags CameraTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCameraPicksProfile, "BossTest.Player.Camera.PicksProfile", CameraTestFlags)
bool FCameraPicksProfile::RunTest(const FString& Parameters)
{
	const FCameraProfiles P;
	FCameraSituation S;
	S.EdgeDistance = 500.f;
	TestEqual(TEXT("5 m away: normal"), P.Pick(S).ArmLength, P.Normal.ArmLength);
	S.EdgeDistance = 150.f;
	TestEqual(TEXT("1.5 m away: close"), P.Pick(S).ArmLength, P.Close.ArmLength);
	S.BossRise = 200.f;
	TestEqual(TEXT("close, but he's 2 m up: air"), P.Pick(S).ArmLength, P.Air.ArmLength);
	TestTrue(TEXT("the air profile can look up further"), P.Pick(S).PitchMax > P.Normal.PitchMax);
	S.bWideAttack = true;
	TestEqual(TEXT("he's up there and his attack lands with a ring: still air, so the camera can look up at him"), P.Pick(S).ArmLength, P.Air.ArmLength);
	S.BossRise = 0.f;
	TestEqual(TEXT("a wide attack on the ground beats close"), P.Pick(S).ArmLength, P.Wide.ArmLength);
	S = FCameraSituation();
	S.EdgeDistance = 500.f;
	S.BossRise = 60.f;
	TestEqual(TEXT("a small lift isn't the air profile"), P.Pick(S).ArmLength, P.Normal.ArmLength);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCameraEases, "BossTest.Player.Camera.EasesWithoutSnap", CameraTestFlags)
bool FCameraEases::RunTest(const FString& Parameters)
{
	const FCameraProfiles P;
	const float Frame = 1.f / 60.f;
	FCameraProfile Now = P.Normal;
	const FCameraProfile After = EaseProfile(Now, P.Wide, Frame, P.BlendSpeed);
	const float Gap = P.Wide.ArmLength - P.Normal.ArmLength;
	TestTrue(TEXT("one frame covers under a tenth of the gap"), After.ArmLength - Now.ArmLength < Gap * 0.1f);
	TestTrue(TEXT("but it does move"), After.ArmLength > Now.ArmLength);
	for (int32 i = 0; i < 180; ++i)
	{
		Now = EaseProfile(Now, P.Wide, Frame, P.BlendSpeed);
	}
	TestTrue(TEXT("after 3 s the arm is within 5 cm"), FMath::Abs(Now.ArmLength - P.Wide.ArmLength) < 5.f);
	TestTrue(TEXT("and the pitch range came with it"), FMath::Abs(Now.PitchMax - P.Wide.PitchMax) < 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCameraShakeSmooth, "BossTest.Player.Camera.ShakeIsSmooth", CameraTestFlags)
bool FCameraShakeSmooth::RunTest(const FString& Parameters)
{
	const FVector4f Phase(0.3f, 1.7f, 2.9f, 4.1f);
	const float Strength = 10.f;
	float Largest = 0.f;
	float WorstStep = 0.f;
	FVector2D Last = ShakeOffset(0.f, Strength, Phase);
	for (int32 i = 1; i <= 60; ++i)
	{
		const FVector2D Now = ShakeOffset(i / 120.f, Strength, Phase);
		Largest = FMath::Max(Largest, FMath::Max(FMath::Abs(Now.X), FMath::Abs(Now.Y)));
		WorstStep = FMath::Max(WorstStep, static_cast<float>((Now - Last).Size()));
		Last = Now;
	}
	TestTrue(TEXT("it never goes past its strength"), Largest <= Strength + KINDA_SMALL_NUMBER);
	TestTrue(TEXT("it reaches a good part of it"), Largest > Strength * 0.5f);
	// Random jitter can jump the whole width (2 x strength) between frames; a smooth shake moves a fraction of that.
	TestTrue(TEXT("one frame at 120 fps moves under half the strength"), WorstStep < Strength * 0.5f);
	return true;
}

#endif
