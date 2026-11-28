// Feel round 1: the weapon sounds' variant pick.
#include "Misc/AutomationTest.h"
#include "Combat/WeaponSounds.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWeaponSoundVariants, "BossTest.Combat.WeaponSound.NeverTheSameTwice", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FWeaponSoundVariants::RunTest(const FString& Parameters)
{
	// Five takes of a hit: every roll picks one of the other four, all four come up, and none is picked twice in a row.
	TestEqual(TEXT("no takes: nothing"), WeaponSound::PickVariant(0, -1, 0.5f), -1);
	TestEqual(TEXT("one take: always it"), WeaponSound::PickVariant(1, 0, 0.7f), 0);
	TSet<int32> Seen;
	bool bRepeat = false;
	int32 Last = -1;
	for (int32 i = 0; i < 200; ++i)
	{
		const int32 Pick = WeaponSound::PickVariant(5, Last, FMath::Frac(i * 0.618034f));
		bRepeat |= Pick == Last;
		Seen.Add(Pick);
		TestTrue(TEXT("in range"), Pick >= 0 && Pick < 5);
		Last = Pick;
	}
	TestFalse(TEXT("never the same take twice in a row"), bRepeat);
	TestEqual(TEXT("all five come up"), Seen.Num(), 5);
	TestEqual(TEXT("the top of the roll after take 4 is take 3"), WeaponSound::PickVariant(5, 4, 0.9999f), 3);
	TestEqual(TEXT("the bottom of the roll after take 0 is take 1"), WeaponSound::PickVariant(5, 0, 0.f), 1);
	return true;
}

#endif
