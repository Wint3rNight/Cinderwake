#include "Shell/RunRecords.h"

void FRunRecords::NoteAttempt()
{
	++Attempts;
	++AttemptsSinceWin;
}

bool FRunRecords::NoteVictory(float Time, int32& OutAttemptsTaken)
{
	++Victories;
	OutAttemptsTaken = FMath::Max(1, AttemptsSinceWin);
	if (AttemptsToFirstWin == 0)
	{
		AttemptsToFirstWin = FMath::Max(1, Attempts);
	}
	AttemptsSinceWin = 0;
	const bool bNewBest = BestTime <= 0.f || Time < BestTime;
	if (bNewBest)
	{
		BestTime = Time;
	}
	return bNewBest;
}
