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
class UStaticMesh;
class UMaterialInterface;
class UMaterialInstanceDynamic;

UCLASS(ClassGroup = (Combat), meta = (BlueprintSpawnableComponent))
class BOSSTEST_API UDeliveryComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	// A ring's edge reached someone: what happened, to whom, and which attack it came from.
	DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnRingResolved, const FHitOutcome& /*Outcome*/, AActor* /*Victim*/, uint32 /*InstanceId*/);
	FOnRingResolved OnRingResolved;

	UDeliveryComponent();
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// The ring grows along the floor under Center. It skips anyone the attack's own sweep already met (AttackInstance).
	void LaunchRing(const UAttackDefinition& Definition, uint32 AttackInstance, const FVector& Center);
	void LaunchProjectile(const UAttackDefinition& Definition, const FVector& Start, const FVector& Direction);

	// The warning before a ring: a ring on the floor at the burst's full reach, where it will start, brightening as the
	// windup runs (Glow 0 to 1). The attack calls this every frame of its windup; once the calls stop (the burst went
	// off, or he was interrupted) it fades out.
	void ShowWarningRing(const FVector& Centre, float Radius, float Glow);
	float GetWarningRingGlow() const { return WarningShown; }  // how bright it is now (0: not showing)
	FVector GetWarningRingCentre() const { return WarningCentre; }
	float GetWarningRingRadius() const { return WarningRadius; }
	int32 GetRingsLaunched() const { return RingsLaunched; }        // tests: rings launched so far
	FVector GetLastRingCentre() const { return LastRingCentre; }    // tests: where the last one started

	UPROPERTY(EditAnywhere, Category = "Delivery|Warning ring", meta = (ToolTip = "The flat mesh the warning ring is drawn on (a 1 m square)"))
	TObjectPtr<UStaticMesh> WarningRingMesh;

	UPROPERTY(EditAnywhere, Category = "Delivery|Warning ring", meta = (ToolTip = "Its material: a ring at the square's edge, brightness from its Glow parameter"))
	TObjectPtr<UMaterialInterface> WarningRingMaterial;

	UPROPERTY(EditAnywhere, Category = "Delivery|Warning ring", meta = (ToolTip = "Seconds it takes to fade once the attack stops updating it"))
	float WarningRingFade = 0.2f;

	// Soul Siphon's tether, from his delivery socket to Target, through the windup; it snaps for good if the target gets
	// too far. Drain resolves it once (true if it landed) and ends it.
	void StartTether(const UAttackDefinition& Definition, uint32 AttackInstance, AActor* Target);
	bool Drain(uint32 AttackInstance);
	void EndTether();
	bool IsTethered() const { return bTether && !Tether.Rule.bBroken; }
	const UStaticMeshComponent* GetTetherLine() const { return Tether.Line.Get(); } // the tether's line while it holds
	bool HasTether() const { return bTether; }
	int32 GetDeliverySoundsPlayed() const { return DeliverySoundsPlayed; } // tests: counted even with no audio device
	int32 GetDrainsLanded() const { return DrainsLanded; }

	// Harvested Souls: souls appear circling his delivery socket, topping his souls up to the attack's Soul Count. Until
	// BindIn seconds from now (the cast's hit window) they belong to the cast, and fade if it's cut short (DismissSouls).
	// After that they're his: they circle him through everything else he does until he lets them go (ReleaseSouls).
	void SummonSouls(const UAttackDefinition& Definition, uint32 AttackInstance, float BindIn);
	void DismissSouls(uint32 AttackInstance);
	// Lets up to Count of his souls go at Target: the one nearest it flies after its tell, the next a rolled gap later
	// (GapRoll 0 to 1 picks it between the souls' Soul Interval and Soul Interval Max), curving in from its side.
	// Lead (seconds, if not negative) replaces the first one's tell: it brightens that long and flies when it ends (the
	// orb shot sends it as he points). Returns how many it let go.
	int32 ReleaseSouls(int32 Count, AActor* Target, float GapRoll, float Lead = -1.f);
	// Souls about to fly that haven't left yet go back to circling (he was interrupted before he sent them).
	void CancelScheduledSouls();
	int32 GetCirclingSouls() const;  // every soul still circling him, his or still the cast's, about to fly or not
	int32 GetReadySouls() const;     // his souls that are circling and not about to fly
	// Seconds until every soul he's let go has reached its target or passed it for good (0: none on the way).
	float GetSoulsBusyFor() const;
	// Seconds a soul let go at Target right now would take to reach it: its tell, then its flight from the nearest one.
	// Below 0 if he has none ready.
	float GetSoulArrival(const AActor* Target) const;
	int32 GetSoulsReleased() const { return SoulsReleased; }
	int32 GetSoulBalls() const;      // souls that have a ball showing
	int32 GetProjectileBalls() const; // projectiles in flight that have a ball showing

	// The attack's sweep met this target (hit, dodged, blocked or deflected): its ring will skip them.
	void NoteDirectResult(uint32 AttackInstance, int32 TargetKey);
	void ForgetInstance(uint32 AttackInstance);

	void ClearAll();
	int32 GetLiveCount() const { return Rings.Num() + Projectiles.Num() + Souls.Num(); }
	int32 GetEffectCount() const; // live particle and ring-edge components

private:
	void TickWarningRing(float DeltaTime);
	TWeakObjectPtr<UStaticMeshComponent> WarningRing;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> WarningRingLook;
	FVector WarningCentre = FVector::ZeroVector;
	float WarningRadius = 0.f;
	float WarningGlow = 0.f;     // what the attack asked for this frame
	float WarningShown = 0.f;    // what's drawn: the asked glow, or fading after the asks stop
	bool bWarningAsked = false;  // the attack updated it since the last tick
	int32 RingsLaunched = 0;
	FVector LastRingCentre = FVector::ZeroVector;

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
		TWeakObjectPtr<UStaticMeshComponent> Ball;
		TWeakObjectPtr<UParticleSystem> Impact;
		TWeakObjectPtr<const UAttackDefinition> Source; // its sounds
	};

	struct FLiveSoul
	{
		uint32 AttackInstance = 0;  // the cast that summoned it, until it's bound (then 0: it's his)
		float BindIn = 0.f;         // seconds until it's his
		uint32 Id = 0;
		int32 Order = 0;            // when it was summoned: its place round the circle follows this
		float Offset = 0.f;         // degrees round the circle from the shared angle, easing to its place as others leave
		bool bPlaced = false;       // it has a place round the circle (a new one starts right there)
		bool bScheduled = false;    // he's letting it go: it brightens, then flies
		bool bFlying = false;
		bool bTold = false;
		bool bArc = false;          // it curves in from its side
		float FlyIn = 0.f;          // seconds until it flies, once scheduled
		FSoulFlight Flight;
		TWeakObjectPtr<AActor> Target;
		FName Socket;
		float OrbitRadius = 90.f;
		float OrbitHeight = 60.f;
		float OrbitSpeed = 200.f;
		float Interval = 0.75f;
		float IntervalMax = 0.f;
		float Tell = 0.25f;
		float TellNow = 0.25f;      // this release's tell: its own, or the orb shot's longer one
		float TellScale = 1.6f;
		float ArcDegrees = 50.f;
		float HomingRate = 0.f;     // degrees per second it turns toward you in flight (0: aimed once)
		float CommitDistance = 0.f; // it stops turning once this close to you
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
		TWeakObjectPtr<UStaticMeshComponent> Ball;
		float BallScale = 1.f;      // the ball's scale at its own size, before its tell grows it
		TWeakObjectPtr<UParticleSystem> Impact;
		TWeakObjectPtr<UParticleSystem> TellEffect;
		TWeakObjectPtr<const UAttackDefinition> Source; // its sounds
	};
	// Moves a soul's ball and effect to At, Grow (0 to 1) of the way to its tell size.
	void PlaceSoulLook(FLiveSoul& Soul, const FVector& At, float Grow);
	void DestroySoulLook(FLiveSoul& Soul);

	TArray<UCombatantComponent*, TInlineAllocator<4>> Targets() const;
	FHitOutcome Resolve(UCombatantComponent* Victim, uint32 Id, float Damage, bool bSoulFragment, float Age, FHitRegistry& Registry, float HitStop);
	// One step of a flying shot from From to To: a wall stops it (To moves back to the wall) and anyone it passes through
	// is resolved. True if it's done: it hit someone or a wall.
	bool StepShot(const FVector& From, FVector& To, float Radius, uint32 Id, float Damage, bool bSoulFragment, float Age, FHitRegistry& Registry,
		float HitStop, TConstArrayView<UCombatantComponent*> Victims);
	void TickSouls(float DeltaTime, TConstArrayView<UCombatantComponent*> Victims, bool bDraw);
	FVector SoulPosition(const FLiveSoul& Soul) const; // where a circling soul is now
	FVector SoulCentre(const FLiveSoul& Soul) const;   // the middle of the circle it's on
	void SpaceSouls(float DeltaTime);                  // turns the circle and eases each soul to its place round it
	void ReleaseSoul(FLiveSoul& Soul);
	void DestroyEffect(TWeakObjectPtr<UParticleSystemComponent>& Effect);

	TArray<FLiveRing> Rings;
	TArray<FLiveProjectile> Projectiles;
	TArray<FLiveSoul> Souls;
	int32 SoulsReleased = 0;
	int32 SoulsSummoned = 0;
	float SoulAngle = 0.f; // degrees: the circle's turn, shared by every soul on it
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
		TWeakObjectPtr<UStaticMeshComponent> Line; // a stretched mesh from his hand to your chest
		float LineWidth = 8.f;
		TWeakObjectPtr<UParticleSystem> ImpactEffect;
		TWeakObjectPtr<const UAttackDefinition> Source; // its sounds
	};
	// A tether line that has let go: it stays where it was and thins away. It starts at Flare times its width (the drain's
	// flash), or at its width when it simply ends.
	struct FFadingLine
	{
		TWeakObjectPtr<UStaticMeshComponent> Mesh;
		float Width = 8.f;
		float Flare = 1.f;
		float Age = 0.f;
	};
	TArray<FFadingLine> FadingLines;
	static constexpr float LineFade = 0.25f; // seconds a let-go line takes to thin away
	void LetGoOfLine(float Flare);
	void TickFadingLines(float DeltaTime);
	// A plain mesh in the world with no collision or shadow, sized to Size cm across: the ball for a soul or a projectile,
	// or the tether's line (which PlaceLine then stretches).
	UStaticMeshComponent* SpawnBody(UStaticMesh* Mesh, UMaterialInterface* Material, float Size, float& OutScale);
	// A mesh stretched along its Z axis from From to To, Width cm thick.
	static void PlaceLine(UStaticMeshComponent* Line, const FVector& From, const FVector& To, float Width);
	void DestroyMesh(TWeakObjectPtr<UStaticMeshComponent>& Mesh);
	bool bTether = false;
	FLiveTether Tether;
	int32 DrainsLanded = 0;

	// One take of a delivery's launch or impact sounds (Source's), never the same twice running.
	void PlayDeliverySound(const UAttackDefinition* Source, bool bImpact, const FVector& At);
	int32 LastLaunchSound = -1;
	int32 LastImpactSound = -1;
	int32 DeliverySoundsPlayed = 0;
	void TickTether(); // per attack instance, until the attack ends

	// Every effect this component spawned and hasn't destroyed yet, so none outlives a reset.
	UPROPERTY()
	TArray<TObjectPtr<UParticleSystemComponent>> Owned;

	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> OwnedMeshes; // ring edges and soul balls

	static constexpr float RingLinger = 1.0f; // seconds the ring's look stays after it stops hitting
	static constexpr float SoulEaseRate = 120.f; // degrees per second a soul slides round the circle to its new place
};
