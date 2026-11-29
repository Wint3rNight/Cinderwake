// Player health and soul fragments.
#pragma once

#include "CoreMinimal.h"

struct FHealthModel
{
	float BaseMax = 300.f;
	float FragmentFraction = 0.15f;     // each fragment lowers max health by this share of BaseMax
	int32 MaxFragments = 2;             // the most fragments you can lose
	float ReclaimPerFragment = 250.f;   // damage dealt to the boss that reclaims one fragment

	float Current = 300.f;
	int32 Fragments = 0;
	float Floor = 0.f;                  // damage can't take health below this (the boss's 60% before he transforms); 0 = none

	float Max() const;                      // BaseMax * (1 - FragmentFraction * Fragments)
	bool IsDead() const;
	bool IsAtFloor() const { return Floor > 0.f && Current <= Floor; }
	float ApplyDamage(float Amount);        // returns the damage actually dealt
	void AddFragment();                     // clamps Current to Max(), never below 1
	void OnDamageDealtToBoss(float Amount); // reclaims fragments: raises Max, not Current
	void Heal(float Amount);                // up to Max()
	void ResetRuntime();                    // full health, no fragments or reclaim progress; keeps the tuning
	float GetReclaimProgress() const { return ReclaimProgress; } // damage dealt toward the next fragment

private:
	float ReclaimProgress = 0.f;
};
