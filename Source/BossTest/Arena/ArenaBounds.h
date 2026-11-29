// The arena's invisible wall: a ring of boxes that stops both fighters and ragdolls, but not the camera or attacks.
// It also marks where the boss is allowed to move. The visible arena pieces have no collision, so only the floor
// and this wall stop anyone.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ArenaBounds.generated.h"

class UBoxComponent;

namespace ArenaRing
{
	struct FSegment
	{
		FVector Centre = FVector::ZeroVector; // relative to the arena's centre, at half the wall's height
		float Yaw = 0.f;                      // degrees; the box's X axis points out from the centre
		FVector Extent = FVector::ZeroVector; // half sizes: X across the wall, Y along it, Z up
	};

	// One box of the ring. Neighbouring boxes overlap a little at the ends so there's no gap to slip through.
	BOSSTEST_API FSegment Segment(int32 Index, int32 Count, float InnerRadius, float Thickness, float Height, float Overlap = 10.f);
}

UCLASS()
class BOSSTEST_API AArenaBounds : public AActor
{
	GENERATED_BODY()

public:
	AArenaBounds();
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

	UPROPERTY(EditAnywhere, Category = "Arena", meta = (ToolTip = "How far the wall is from the centre (cm)"))
	float WallRadius = 1400.f;

	UPROPERTY(EditAnywhere, Category = "Arena", meta = (ToolTip = "How far from the centre the boss is allowed to move (cm)"))
	float AIRadius = 1300.f;

	UPROPERTY(EditAnywhere, Category = "Arena", meta = (ToolTip = "Tall enough that no jump or knockback gets over it (cm)"))
	float WallHeight = 1200.f;

	UPROPERTY(EditAnywhere, Category = "Arena", meta = (ToolTip = "How thick each wall box is (cm)"))
	float WallThickness = 100.f;

	static constexpr int32 SegmentCount = 48;

	// The centre of the arena, on the floor.
	FVector GetCentre() const { return GetActorLocation(); }

	// The arena in this world, if one is placed.
	static AArenaBounds* Find(const UWorld* World);

private:
	void LayoutWall();

	UPROPERTY(VisibleAnywhere, Category = "Arena")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, Category = "Arena")
	TArray<TObjectPtr<UBoxComponent>> Wall;
};
