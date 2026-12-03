// Afterimages: fading copies of a fighter's pose, left where it was a moment ago. The player's evade and Sevarog's Soul
// Step use them. A fixed pool made once, so a burst allocates nothing.
#pragma once

#include "CoreMinimal.h"
#include "Afterimages.generated.h"

class AActor;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UPoseableMeshComponent;
class USkeletalMeshComponent;

USTRUCT()
struct BOSSTEST_API FAfterimagePool
{
	GENERATED_BODY()

	// Makes Count hidden copies of Source's mesh on Owner, each with its own copy of Material (needs Opacity and Color
	// parameters) tinted Color. Does nothing without a material or a mesh, or if the pool is already made.
	void Make(AActor* Owner, USkeletalMeshComponent* Source, UMaterialInterface* Material, int32 Count, const FLinearColor& Color);

	// Starts a new burst: the copies appear again from the first one.
	void Restart() { Shown = 0; }

	// Call every tick. While bSpawning, copy i appears once Clock (seconds since the burst started, on the move's own clock)
	// passes i x Interval, so at any frame rate every copy appears in the same part of the move. Copies fade out over Life
	// seconds, from Opacity, whether or not a burst is running.
	void Tick(float DeltaSeconds, float Clock, bool bSpawning, float Interval, float Life, float Opacity);

	void HideAll();
	int32 NumVisible() const;
	int32 Num() const { return Copies.Num(); }

private:
	void Spawn(float Opacity);

	UPROPERTY()
	TArray<TObjectPtr<UPoseableMeshComponent>> Copies;

	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Materials;

	UPROPERTY()
	TWeakObjectPtr<USkeletalMeshComponent> Source;

	TArray<float> Age;  // per copy, seconds since it appeared; below 0 when hidden
	int32 Shown = 0;    // copies spawned in this burst so far
};
