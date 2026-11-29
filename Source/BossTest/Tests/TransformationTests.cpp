// The transformation's script: the clip moment at each second and its beats.
#include "Misc/AutomationTest.h"
#include "Boss/Transformation.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr EAutomationTestFlags TransformTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;
	constexpr int32 BeatCount = static_cast<int32>(ETransformBeat::Count);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTransformClipMap, "BossTest.Boss.Transformation.ClipFollowsKeys", TransformTestFlags)
bool FTransformClipMap::RunTest(const FString& Parameters)
{
	// Straight lines between the keys, held at both ends, and never running backwards.
	const FTransformationScript S;
	TestEqual(TEXT("starts at the raised hammer"), S.ClipTimeAt(0.f), 1.5f, 0.001f);
	TestEqual(TEXT("halfway to the kneel"), S.ClipTimeAt(0.4f), 2.05f, 0.001f);
	TestEqual(TEXT("planted and kneeling"), S.ClipTimeAt(0.8f), 2.6f, 0.001f);
	TestEqual(TEXT("the head thrown back at the roar"), S.ClipTimeAt(S.RoarAt), 6.0f, 0.001f);
	TestEqual(TEXT("lifted at the end"), S.ClipTimeAt(S.Length), 8.0f, 0.001f);
	TestEqual(TEXT("held after the end"), S.ClipTimeAt(9.f), 8.0f, 0.001f);
	TestEqual(TEXT("held before the start"), S.ClipTimeAt(-1.f), 1.5f, 0.001f);
	float Last = -1.f;
	bool bBackwards = false;
	for (float T = 0.f; T <= S.Length + 0.5f; T += 0.05f)
	{
		bBackwards |= S.ClipTimeAt(T) < Last - 0.0001f;
		Last = S.ClipTimeAt(T);
	}
	TestFalse(TEXT("the clip never runs backwards"), bBackwards);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTransformBeats, "BossTest.Boss.Transformation.EveryBeatOnceInOrder", TransformTestFlags)
bool FTransformBeats::RunTest(const FString& Parameters)
{
	// Stepping through frame by frame, every beat fires exactly once, in order; one long frame still catches them all.
	const FTransformationScript S;
	for (int32 i = 1; i < BeatCount; ++i)
	{
		TestTrue(FString::Printf(TEXT("beat %d comes after beat %d"), i, i - 1),
			S.TimeOf(static_cast<ETransformBeat>(i)) > S.TimeOf(static_cast<ETransformBeat>(i - 1)));
	}
	int32 Fired[BeatCount] = {};
	float FirstAt[BeatCount] = {};
	float T = -1.f;
	for (float Now = 0.f; Now <= S.Length + 0.2f; Now += 1.f / 30.f)
	{
		const uint32 Bits = S.BeatsBetween(T, Now);
		for (int32 i = 0; i < BeatCount; ++i)
		{
			if (Bits & (1u << i))
			{
				FirstAt[i] = Fired[i] == 0 ? Now : FirstAt[i];
				++Fired[i];
			}
		}
		T = Now;
	}
	for (int32 i = 0; i < BeatCount; ++i)
	{
		TestEqual(FString::Printf(TEXT("beat %d fires once"), i), Fired[i], 1);
		TestTrue(FString::Printf(TEXT("beat %d fires within a frame of its time"), i),
			FMath::Abs(FirstAt[i] - S.TimeOf(static_cast<ETransformBeat>(i))) <= 1.f / 30.f + 0.001f);
	}
	TestEqual(TEXT("one long frame catches every beat"), S.BeatsBetween(-1.f, 10.f), (1u << BeatCount) - 1u);
	TestEqual(TEXT("nothing fires twice when time stands still"), S.BeatsBetween(S.RoarAt, S.RoarAt), 0u);
	return true;
}

#endif
