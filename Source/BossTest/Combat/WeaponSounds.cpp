#include "Combat/WeaponSounds.h"

int32 WeaponSound::PickVariant(int32 Count, int32 Last, float Roll)
{
	if (Count <= 0)
	{
		return -1;
	}
	if (Count == 1)
	{
		return 0;
	}
	// Spread the roll over the others, then step past the last one.
	const bool bSkip = Last >= 0 && Last < Count;
	const int32 Choices = bSkip ? Count - 1 : Count;
	int32 Pick = FMath::Clamp(FMath::FloorToInt32(FMath::Clamp(Roll, 0.f, 0.9999f) * Choices), 0, Choices - 1);
	if (bSkip && Pick >= Last)
	{
		++Pick;
	}
	return Pick;
}
