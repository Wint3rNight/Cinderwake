// Anything that can be hit: owns its combat state, ticks it on the owner's clock, sends incoming hits through the
// one shared hit pipeline and announces the result.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Combat/HitResolver.h"
#include "Combat/HitStop.h"
#include "Engine/EngineTypes.h"
#include "CombatantComponent.generated.h"

DECLARE_MULTICAST_DELEGATE_TwoParams(FOnCombatHitResolved, const FHitOutcome& /*Outcome*/, AActor* /*Attacker*/);

class UParticleSystem;

UCLASS(ClassGroup = (Combat), meta = (BlueprintSpawnableComponent))
class BOSSTEST_API UCombatantComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	void ApplyTuning(); // copies the editable numbers (max health, poise, stagger) into the combat state
	UCombatantComponent();
	virtual void BeginPlay() override;
#if WITH_EDITOR
	// Max health, poise and stagger numbers changed in the Details panel while playing take effect at once.
	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
#endif
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	UPROPERTY(EditAnywhere, Category = "Combatant")
	float MaxHealth = 300.f;

	UPROPERTY(EditAnywhere, Category = "Combatant|Hits", meta = (ToolTip = "Effects where a hit lands on this fighter, in place of the attacker's own hit effect. Empty: the attacker's. Sevarog's change at his transformation"))
	TArray<TObjectPtr<UParticleSystem>> OwnHitEffects;

	UPROPERTY(EditAnywhere, Category = "Combatant|Hits", meta = (ToolTip = "Their size, times the attack's own hit effect scale (a heavy's look is bigger than a light's)"))
	float OwnHitEffectScale = 0.4f;

	UPROPERTY(EditAnywhere, Category = "Combatant|Poise")
	float PoiseThreshold = 650.f;

	UPROPERTY(EditAnywhere, Category = "Combatant|Poise")
	float PoiseDecayRate = 10.f;

	UPROPERTY(EditAnywhere, Category = "Combatant|Poise")
	float PoiseDecayDelay = 3.f;

	UPROPERTY(EditAnywhere, Category = "Combatant|Poise")
	float StaggerDuration = 1.25f;

	UPROPERTY(EditAnywhere, Category = "Combatant|Poise")
	float StaggerImmunity = 8.f;

	UPROPERTY(EditAnywhere, Category = "Combatant|Death", meta = (ToolTip = "Used for the death ragdoll when the mesh's own physics asset isn't a full ragdoll. Empty: use the mesh's"))
	TObjectPtr<class UPhysicsAsset> RagdollPhysicsAsset;

	// Fills in the target key, resolves the hit and broadcasts the outcome.
	FHitOutcome ReceiveHit(FCombatHitContext Hit, FHitRegistry& Registry, AActor* Attacker);

	// How fast attackers may aim ahead of this fighter. The owner sets it only while moving freely, and to zero while
	// dodging, attacking or reacting. Owners that don't set it use their velocity, zero under root motion.
	FVector LeadVelocity = FVector::ZeroVector;
	bool bReportsLeadVelocity = false;
	static FVector LeadVelocityOf(const AActor* Target);
	// Freezes the owner for Duration (real time). With a tremble, the mesh shakes TrembleCm along TrembleDir, fading out.
	void StartHitStop(float Duration, const FVector& TrembleDir = FVector::ZeroVector, float TrembleCm = 0.f);
	void ResetCombatant();       // also undoes a ragdoll (the mesh goes back on the capsule)
	// The death clips end mid-fall, so after Seconds the mesh turns into a ragdoll and drops the rest of the way.
	void RagdollAfter(float Seconds);
	bool IsRagdoll() const { return bRagdoll; }

	bool IsDead() const { return State.Health.IsDead(); }
	int32 GetTargetKey() const { return TargetKey; }

	FCombatantState State;
	FOnCombatHitResolved OnHitResolved;

private:

	class USkeletalMeshComponent* OwnerMesh() const;
	void StartRagdoll();
	void StopRagdoll();
	void TickTremble();
	void StopTremble();

	FHitStop HitStop;
	bool bHitStopApplied = false;
	bool bTrembling = false;
	FVector TrembleDir = FVector::ZeroVector;
	float TrembleCm = 0.f;
	float TrembleDuration = 0.f;
	double TrembleStart = 0.0;
	FVector MeshBase = FVector::ZeroVector;  // the mesh's relative location before the tremble
	float TrembleSign = 1.f;
	bool bRagdoll = false;
	bool bRagdollPending = false;
	float RagdollIn = 0.f;
	FName MeshProfile;                // the mesh's collision before the ragdoll: a named profile, or "Custom" with the three below
	TEnumAsByte<ECollisionEnabled::Type> MeshCollisionEnabled = ECollisionEnabled::QueryOnly;
	TEnumAsByte<ECollisionChannel> MeshObjectType = ECC_Pawn;
	FCollisionResponseContainer MeshResponses;
	FTransform MeshRelative;          // ...and its place on the capsule

	UPROPERTY()
	TObjectPtr<class UPhysicsAsset> SavedPhysicsOverride; // the mesh's physics asset override before the ragdoll
	int32 TargetKey = 0;
	static int32 NextTargetKey;
};
