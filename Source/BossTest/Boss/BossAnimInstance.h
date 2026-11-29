#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "BossAnimInstance.generated.h"

// Runs Sevarog's animation blueprint as usual, then tilts his upper body on top of the result for the hit flinch
// and the held-swing strain.
struct FBossAnimInstanceProxy : public FAnimInstanceProxy
{
	FBossAnimInstanceProxy() = default;
	explicit FBossAnimInstanceProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}

protected:
	virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override;
	virtual bool Evaluate_WithRoot(FPoseContext& Output, FAnimNode_Base* InRootNode) override;

private:
	FVector FlinchAxis = FVector::ZeroVector;
	float FlinchAngle = 0.f;
	FVector StrainAxis = FVector::ZeroVector;
	float StrainAngle = 0.f;
};

// The parent class of Sevarog's animation blueprint. The blueprint keeps its own graph and this adds the tilt on top.
// ABossCharacter sets the tilt every frame.
UCLASS(Transient, Blueprintable, BlueprintType)
class BOSSTEST_API UBossAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	FVector FlinchAxis = FVector::ZeroVector; // component space
	float FlinchAngle = 0.f;                  // degrees
	FVector StrainAxis = FVector::ZeroVector; // the lean and tremble while he holds a swing
	float StrainAngle = 0.f;

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override { return new FBossAnimInstanceProxy(this); }
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override { delete static_cast<FBossAnimInstanceProxy*>(InProxy); }
};
