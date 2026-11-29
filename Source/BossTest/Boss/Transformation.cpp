#include "Boss/Transformation.h"

float FTransformationScript::TimeOf(ETransformBeat Beat) const
{
	switch (Beat)
	{
	case ETransformBeat::Kneel: return KneelAt;
	case ETransformBeat::Consume: return ConsumeAt;
	case ETransformBeat::Darken: return DarkenAt;
	case ETransformBeat::Roar: return RoarAt;
	case ETransformBeat::Burst: return BurstAt;
	case ETransformBeat::Lift: return LiftAt;
	default: return Length;
	}
}

float FTransformationScript::ClipTimeAt(float T) const
{
	if (ClipKeys.Num() == 0)
	{
		return 0.f;
	}
	if (T <= ClipKeys[0].X)
	{
		return ClipKeys[0].Y;
	}
	for (int32 i = 1; i < ClipKeys.Num(); ++i)
	{
		const FVector2D& A = ClipKeys[i - 1];
		const FVector2D& B = ClipKeys[i];
		if (T <= B.X)
		{
			const float Span = B.X - A.X;
			return Span > KINDA_SMALL_NUMBER ? FMath::Lerp(A.Y, B.Y, (T - A.X) / Span) : B.Y;
		}
	}
	return ClipKeys.Last().Y;
}

uint32 FTransformationScript::BeatsBetween(float From, float To) const
{
	uint32 Bits = 0;
	for (int32 i = 0; i < static_cast<int32>(ETransformBeat::Count); ++i)
	{
		const float At = TimeOf(static_cast<ETransformBeat>(i));
		if (At > From && At <= To)
		{
			Bits |= 1u << i;
		}
	}
	return Bits;
}
