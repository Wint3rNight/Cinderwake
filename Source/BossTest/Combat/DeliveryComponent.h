// Runs an attacker's rings, projectiles and souls on his own clock, so hit-stop pauses them too. Each hit goes through the
// victim's combatant like a sweep; a guard can't stop them but a timed dodge can. ClearAll removes everything it spawned.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Combat/Delivery.h"
#include "Combat/HitResolver.h"
#include "DeliveryComponent.generated.h"

class UAttackDefinition;
class UCombatantComponent;
class UParticleSystem;
class UParticleSystemComponent;
class UStaticMeshComponent;

UCLASS(ClassGroup = (Combat), meta = (BlueprintSpawnableComponent))
class BOSSTEST_API UDeliveryComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDeliveryComponent();
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// The ring grows along the floor under Center. It skips anyone the attack's own sweep already met (AttackInstance).
	void LaunchRing(const UAttackDefinition& Definition, uint32 AttackInstance, const FVector& Center);
	void LaunchProjectile(const UAttackDefinition& Definition, const FVector& Start, const FVector& Direction);

	// Soul Siphon's tether, from his delivery socket to Target, through the windup; it snaps for good if the target gets
	// too far. Drain resolves it once (true if it landed) and ends it.
	void StartTether(const UAttackDefinition& Definition, uint32 AttackInstance, AActor* Target);
	bool Drain(uint32 AttackInstance);
	void EndTether();
	bool IsTethered() const { return bTether && !Tether.Rule.bBroken; }
	bool HasTether() const { return bTether; }
	int32 GetDrainsLanded() const { return DrainsLanded; }

	// Harvested Souls: the attack's souls appear circling his delivery socket and fly at Target one at a time, the first
	// FirstFlightIn seconds from now, then one every Soul Interval. Each brightens Soul Tell seconds before it flies.
	void SummonSouls(const UAttackDefinition& Definition, uint32 AttackInstance, AActor* Target, float FirstFlightIn);
	// The attack that summoned them ended early (a stagger, a reset): souls still circling fade away without flying.
	void DismissSouls(uint32 AttackInstance);
	int32 GetCirclingSouls() const;
	int32 GetSoulsReleased() const { return SoulsReleased; }

	// The attack's sweep met this target (hit, dodged, blocked or deflected): its ring will skip them.
	void NoteDirectResult(uint32 AttackInstance, int32 TargetKey);
	void ForgetInstance(uint32 AttackInstance);

	void ClearAll();
	int32 GetLiveCount() const { return Rings.Num() + Projectiles.Num() + Souls.Num(); }
	int32 GetEffectCount() const; // live particle and ring-edge components

private:
	struct FLiveRing
	{
		FShockwaveRing Ring;
		FVector Center = FVector::ZeroVector;
		uint32 AttackInstance = 0;
		uint32 Id = 0;
		float Damage = 0.f;
		float HitStop = 0.f;
		float Age = 0.f;
		FHitRegistry Registry;
		TWeakObjectPtr<UParticleSystemComponent> Effect;
		TWeakObjectPtr<UStaticMeshComponent> Edge; // the ring's look, rescaled to its radius every tick
		float EdgeScale = 0.02f;
	};
	struct FLiveProjectile
	{
		FProjectileFlight Flight;
		uint32 Id = 0;
		float Radius = 20.f;
		float Damage = 0.f;
		float HitStop = 0.f;
		bool bSoulFragment = false;
		float Age = 0.f;
		FHitRegistry Registry;
		TWeakObjectPtr<UParticleSystemComponent> Effect;
		TWeakObjectPtr<UParticleSystem> Impact;
	};

	struct FLiveSoul
	{
		uint32 AttackInstance = 0;
		uint32 Id = 0;
		int32 Index = 0;            // 0 flies at you, 1 where you're heading, the rest curve in from the side
		int32 Count = 3;
		bool bFlying = false;
		bool bTold = false;
		float FlyIn = 0.f;          // seconds until it flies
		float Angle = 0.f;          // degrees round the circle, shared by the whole group
		FSoulFlight Flight;
		TWeakObjectPtr<AActor> Target;
		FName Socket;
		float OrbitRadius = 90.f;
		float OrbitHeight = 60.f;
		float OrbitSpeed = 200.f;
		float Tell = 0.25f;
		float TellScale = 1.6f;
		float ArcDegrees = 50.f;
		float HomingRate = 0.f;     // degrees per second it turns toward you in flight (0: aimed once)
		float CommitDistance = 0.f; // it stops turning once this close to you
		float HangDistance = 0.f;   // it stops this close to you, hangs, then strikes (0: no hang)
		float HangTime = 0.f;       // seconds it hangs (rolled per soul)
		float StrikeSpeed = 0.f;
		float StrikeTurnRate = 0.f; // degrees per second
		bool bStruck = false;       // its strike's flash has played
		float Speed = 1400.f;
		float Reach = 1600.f;
		float LeadMax = 0.f;
		float Radius = 30.f;
		float Damage = 0.f;
		float HitStop = 0.f;
		float EffectScale = 1.f;
		bool bSoulFragment = false;
		FHitRegistry Registry;
		TWeakObjectPtr<UParticleSystemComponent> Effect;
		TWeakObjectPtr<UParticleSystem> Impact;
		TWeakObjectPtr<UParticleSystem> TellEffect;
	};

	TArray<UCombatantComponent*> Targets() const;
	FHitOutcome Resolve(UCombatantComponent* Victim, uint32 Id, float Damage, bool bSoulFragment, float Age, FHitRegistry& Registry, float HitStop);
	// One step of a flying shot from From to To: a wall stops it (To moves back to the wall) and anyone it passes through
	// is resolved. True if it's done: it hit someone or a wall.
	bool StepShot(const FVector& From, FVector& To, float Radius, uint32 Id, float Damage, bool bSoulFragment, float Age, FHitRegistry& Registry,
		float HitStop, const TArray<UCombatantComponent*>& Victims);
	void TickSouls(float DeltaTime, const TArray<UCombatantComponent*>& Victims, bool bDraw);
	FVector SoulPosition(const FLiveSoul& Soul) const; // where a circling soul is now
	void ReleaseSoul(FLiveSoul& Soul);
	void DestroyEffect(TWeakObjectPtr<UParticleSystemComponent>& Effect);

	TArray<FLiveRing> Rings;
	TArray<FLiveProjectile> Projectiles;
	TArray<FLiveSoul> Souls;
	int32 SoulsReleased = 0;
	TMap<uint32, TSet<int32>> DirectResults;

	struct FLiveTether
	{
		FTether Rule;
		uint32 AttackInstance = 0;
		TWeakObjectPtr<AActor> Target;
		FName Socket;
		float Reach = 800.f;
		float HalfAngle = 60.f;
		float Damage = 0.f;
		bool bSoulFragment = false;
		float HitStop = 0.f;
		TWeakObjectPtr<UParticleSystemComponent> Effect;
		TWeakObjectPtr<UParticleSystem> ImpactEffect;
	};
	bool bTether = false;
	FLiveTether Tether;
	int32 DrainsLanded = 0;
	void TickTether(); // per attack instance, until the attack ends

	// Every effect this component spawned and hasn't destroyed yet, so none outlives a reset.
	UPROPERTY()
	TArray<TObjectPtr<UParticleSystemComponent>> Owned;

	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> OwnedEdges;

	static constexpr float RingLinger = 1.0f; // seconds the ring's look stays after it stops hitting
};
