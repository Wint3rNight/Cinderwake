// An attempt's numbers for its card, and the records that last between sessions. Plain C++, so it's unit tested; the
// save game (UCinderwakeSave) stores the records.
#pragma once

#include "CoreMinimal.h"

// One attempt, from his wake to its end.
struct FRunStats
{
	float Time = 0.f;             // seconds from his wake, paused time excluded
	float DamageTaken = 0.f;      // health you lost to his hits
	float BossHealthLeft = 1.f;   // the fraction of his full health he had at the end
	int32 Phase = 1;              // the phase you reached
	bool bVictory = false;
	bool bNewBest = false;        // a victory faster than every one before
	int32 AttemptsTaken = 0;      // on a victory: the attempts since the last victory, this one included
};

struct FRunRecords
{
	float BestTime = 0.f;          // the fastest victory in seconds; 0 until the first
	int32 Attempts = 0;            // every attempt ever started (he woke)
	int32 Victories = 0;
	int32 AttemptsToFirstWin = 0;  // 0 until the first victory
	int32 AttemptsSinceWin = 0;    // attempts started since the last victory

	// An attempt started.
	void NoteAttempt();
	// A victory in Time seconds: whether it's a new best, and how many attempts it took (since the last victory).
	bool NoteVictory(float Time, int32& OutAttemptsTaken);
};
