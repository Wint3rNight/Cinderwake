#include "Combat/DeliveryComponent.h"
#include "BossTestLog.h"

#include "Audio/CinderAudio.h"
#include "Combat/AttackComponent.h"
#include "Combat/AttackDefinition.h"
#include "Combat/CombatantComponent.h"
#include "Combat/Lunge.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "Kismet/GameplayStatics.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"

UDeliveryComponent::UDeliveryComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Plane(TEXT("/Engine/BasicShapes/Plane.Plane"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Ring(TEXT("/Game/BossTest/FX/M_GroundRing.M_GroundRing"));
	WarningRingMesh = Plane.Object;
	WarningRingMaterial = Ring.Object;
}

void UDeliveryComponent::ShowWarningRing(const FVector& Centre, float Radius, float Glow)
{
	WarningCentre = Centre;
	WarningRadius = Radius;
	WarningGlow = FMath::Clamp(Glow, 0.f, 1.f);
	bWarningAsked = true;
}

void UDeliveryComponent::TickWarningRing(float DeltaTime)
{
	// Shown as asked while the attack keeps asking; then it fades out over WarningRingFade.
	WarningShown = bWarningAsked ? WarningGlow : FMath::Max(0.f, WarningShown - DeltaTime / FMath::Max(WarningRingFade, 0.01f));
	bWarningAsked = false;
	if (WarningShown <= 0.f)
	{
		if (UStaticMeshComponent* Mesh = WarningRing.Get())
		{
			Mesh->SetVisibility(false);
		}
		return;
	}
	UStaticMeshComponent* Mesh = WarningRing.Get();
	if (!Mesh && WarningRingMesh && WarningRingMaterial)
	{
		// Made the first time it's needed, then reused: a flat square on the floor, the ring drawn at its edge.
		Mesh = NewObject<UStaticMeshComponent>(GetOwner());
		Mesh->SetStaticMesh(WarningRingMesh);
		WarningRingLook = UMaterialInstanceDynamic::Create(WarningRingMaterial, this);
		Mesh->SetMaterial(0, WarningRingLook);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetCastShadow(false);
		Mesh->SetUsingAbsoluteLocation(true);
		Mesh->SetUsingAbsoluteRotation(true);
		Mesh->SetUsingAbsoluteScale(true);
		Mesh->RegisterComponent();
		OwnedMeshes.Add(Mesh);
		WarningRing = Mesh;
	}
	if (!Mesh)
	{
		return;
	}
	// On the floor under the centre, just above it; the square is 1 m, so its scale is the ring's diameter in metres.
	FVector Floor = WarningCentre;
	if (const ACharacter* Owner = Cast<ACharacter>(GetOwner()))
	{
		Floor.Z = Owner->GetActorLocation().Z - Owner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	}
	const float Size = FMath::Max(0.01f, 2.f * WarningRadius / 100.f);
	Mesh->SetWorldLocationAndRotation(Floor + FVector(0.f, 0.f, 2.f), FRotator::ZeroRotator);
	Mesh->SetWorldScale3D(FVector(Size, Size, 1.f));
	Mesh->SetVisibility(true);
	if (WarningRingLook)
	{
		WarningRingLook->SetScalarParameterValue(TEXT("Glow"), WarningShown);
	}
}

void UDeliveryComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearAll();
	Super::EndPlay(EndPlayReason);
}

int32 UDeliveryComponent::GetEffectCount() const
{
	int32 Count = 0;
	for (const TObjectPtr<UParticleSystemComponent>& P : Owned)
	{
		Count += IsValid(P) ? 1 : 0;
	}
	for (const TObjectPtr<UStaticMeshComponent>& E : OwnedMeshes)
	{
		Count += IsValid(E) ? 1 : 0;
	}
	return Count;
}

void UDeliveryComponent::DestroyEffect(TWeakObjectPtr<UParticleSystemComponent>& Effect)
{
	if (UParticleSystemComponent* P = Effect.Get())
	{
		Owned.Remove(P);
		P->DeactivateSystem();
		P->DestroyComponent();
	}
	Effect = nullptr;
}

void UDeliveryComponent::ClearAll()
{
	for (TObjectPtr<UParticleSystemComponent>& P : Owned)
	{
		if (IsValid(P))
		{
			P->DeactivateSystem();
			P->DestroyComponent();
		}
	}
	Owned.Reset();
	for (TObjectPtr<UStaticMeshComponent>& E : OwnedMeshes)
	{
		if (IsValid(E))
		{
			E->DestroyComponent();
		}
	}
	OwnedMeshes.Reset();
	FadingLines.Reset();
	Rings.Reset();
	Projectiles.Reset();
	Souls.Reset();
	DirectResults.Reset();
	bTether = false;
	Tether = FLiveTether();
}

void UDeliveryComponent::NoteDirectResult(uint32 AttackInstance, int32 TargetKey)
{
	DirectResults.FindOrAdd(AttackInstance).Add(TargetKey);
	for (FLiveRing& R : Rings)
	{
		if (R.AttackInstance == AttackInstance)
		{
			R.Ring.Skip.Add(TargetKey);
		}
	}
}

void UDeliveryComponent::ForgetInstance(uint32 AttackInstance)
{
	DirectResults.Remove(AttackInstance);
}

void UDeliveryComponent::LaunchRing(const UAttackDefinition& Definition, uint32 AttackInstance, const FVector& Center)
{
	FLiveRing& R = Rings.AddDefaulted_GetRef();
	R.Ring.Speed = Definition.DeliverySpeed;
	// A burst centred on him (no socket) starts at his body's edge, so its reach counts from his body, like every other
	// distance in the fight.
	const ACharacter* Body = Cast<ACharacter>(GetOwner());
	const float Start = Definition.DeliverySocket.IsNone() && Body ? Body->GetCapsuleComponent()->GetScaledCapsuleRadius() : 0.f;
	R.Ring.Radius = Start;
	R.Ring.MaxRadius = Start + Definition.DeliveryReach;
	R.Ring.Skip = DirectResults.FindRef(AttackInstance); // a copy: it survives the slam being interrupted
	R.AttackInstance = AttackInstance;
	R.Id = UAttackComponent::AllocateInstanceId();
	R.Damage = Definition.DeliveryDamage;
	R.HitStop = Definition.DeliveryHitStop;
	// On the floor under the impact.
	FVector Floor = Center;
	if (const ACharacter* Owner = Cast<ACharacter>(GetOwner()))
	{
		Floor.Z = Owner->GetActorLocation().Z - Owner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	}
	R.Center = Floor;
	++RingsLaunched;
	LastRingCentre = Floor;
	if (Definition.DeliveryEffect)
	{
		if (UParticleSystemComponent* P = UGameplayStatics::SpawnEmitterAtLocation(GetWorld(), Definition.DeliveryEffect, Floor,
			FRotator::ZeroRotator, FVector(Definition.DeliveryEffectScale), false))
		{
			Owned.Add(P);
			R.Effect = P;
		}
	}
	if (Definition.DeliveryRingMesh)
	{
		UStaticMeshComponent* Edge = NewObject<UStaticMeshComponent>(GetOwner());
		Edge->SetStaticMesh(Definition.DeliveryRingMesh);
		if (Definition.DeliveryRingMaterial)
		{
			Edge->SetMaterial(0, Definition.DeliveryRingMaterial);
		}
		Edge->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Edge->SetCastShadow(false);
		Edge->SetUsingAbsoluteLocation(true);
		Edge->SetUsingAbsoluteRotation(true);
		Edge->SetUsingAbsoluteScale(true);
		Edge->RegisterComponent();
		Edge->SetWorldLocationAndRotation(Floor + FVector(0.f, 0.f, 3.f), FRotator::ZeroRotator);
		Edge->SetWorldScale3D(FVector(0.01f, 0.01f, 1.f));
		OwnedMeshes.Add(Edge);
		R.Edge = Edge;
		R.EdgeScale = Definition.DeliveryRingMeshScale;
	}
	PlayDeliverySound(&Definition, false, Floor);
	UE_LOG(LogBossTest, Log, TEXT("BossTest: %s's %s ring from (%.0f, %.0f), skipping %d"), *GetOwner()->GetName(), *Definition.GetName(), Floor.X, Floor.Y, R.Ring.Skip.Num());
}

void UDeliveryComponent::LaunchProjectile(const UAttackDefinition& Definition, const FVector& Start, const FVector& Direction)
{
	FLiveProjectile& P = Projectiles.AddDefaulted_GetRef();
	P.Flight.Position = Start;
	P.Flight.Velocity = Direction.GetSafeNormal() * Definition.DeliverySpeed;
	P.Flight.MaxRange = Definition.DeliveryReach;
	P.Id = UAttackComponent::AllocateInstanceId();
	P.Radius = Definition.DeliveryRadius;
	P.Damage = Definition.DeliveryDamage;
	P.HitStop = Definition.DeliveryHitStop;
	P.bSoulFragment = Definition.bDeliverySoulFragment;
	P.Impact = Definition.DeliveryImpactEffect;
	P.Source = &Definition;
	PlayDeliverySound(&Definition, false, Start);
	if (Definition.DeliveryEffect)
	{
		if (UParticleSystemComponent* Look = UGameplayStatics::SpawnEmitterAtLocation(GetWorld(), Definition.DeliveryEffect, Start,
			Direction.Rotation(), FVector(Definition.DeliveryEffectScale), false))
		{
			Owned.Add(Look);
			P.Effect = Look;
		}
	}
	if (Definition.DeliveryBodyMesh)
	{
		float Scale = 1.f;
		P.Ball = SpawnBody(Definition.DeliveryBodyMesh, Definition.DeliveryBodyMaterial, Definition.DeliveryBodySize, Scale);
		P.Ball->SetWorldLocation(Start);
	}
	UE_LOG(LogBossTest, Log, TEXT("BossTest: %s's %s projectile launched"), *GetOwner()->GetName(), *Definition.GetName());
}

TArray<UCombatantComponent*, TInlineAllocator<4>> UDeliveryComponent::Targets() const
{
	TArray<UCombatantComponent*, TInlineAllocator<4>> Out;
	for (TActorIterator<ACharacter> It(GetWorld()); It; ++It)
	{
		if (*It == GetOwner())
		{
			continue;
		}
		if (UCombatantComponent* C = It->FindComponentByClass<UCombatantComponent>())
		{
			if (!C->IsDead())
			{
				Out.Add(C);
			}
		}
	}
	return Out;
}

FHitOutcome UDeliveryComponent::Resolve(UCombatantComponent* Victim, uint32 Id, float Damage, bool bSoulFragment, float Age, FHitRegistry& Registry, float HitStop)
{
	FCombatHitContext Hit;
	Hit.AttackInstanceId = Id;
	Hit.Damage = Damage;
	Hit.bBlockable = false; // rings and projectiles: a guard can't stop them
	Hit.bSoulFragment = bSoulFragment;
	Hit.Time = Age;
	Hit.WorldTime = GetWorld()->GetTimeSeconds();
	const FHitOutcome Outcome = Victim->ReceiveHit(Hit, Registry, GetOwner());
	if (Outcome.Result == EHitResult::Hit)
	{
		Victim->StartHitStop(HitStop); // the victim only: he's metres away
		UE_LOG(LogBossTest, Log, TEXT("BossTest: %s's delivery hits %s for %.0f%s"), *GetOwner()->GetName(), *Victim->GetOwner()->GetName(),
			Outcome.DamageDealt, Outcome.bFragmentTaken ? TEXT(", a soul fragment") : TEXT(""));
	}
	return Outcome;
}

void UDeliveryComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	TickWarningRing(DeltaTime);
	TickTether();
	TickFadingLines(DeltaTime);
	if (Rings.Num() == 0 && Projectiles.Num() == 0 && Souls.Num() == 0)
	{
		return;
	}
	const TArray<UCombatantComponent*, TInlineAllocator<4>> Victims = Targets();
	const bool bDraw = UAttackComponent::ShouldDrawDebug();

	for (int32 i = Rings.Num() - 1; i >= 0; --i)
	{
		FLiveRing& R = Rings[i];
		R.Age += DeltaTime;
		if (!R.Ring.IsDone())
		{
			const FRingBand Band = R.Ring.Advance(DeltaTime);
			for (UCombatantComponent* Victim : Victims)
			{
				const ACharacter* Body = Cast<ACharacter>(Victim->GetOwner());
				const float Radius = Body ? Body->GetCapsuleComponent()->GetScaledCapsuleRadius() : 40.f;
				const float Distance = FVector::Dist2D(Victim->GetOwner()->GetActorLocation(), R.Center);
				if (R.Ring.CanHit(Victim->GetTargetKey()) && Band.Touches(Distance, Radius))
				{
					OnRingResolved.Broadcast(Resolve(Victim, R.Id, R.Damage, false, R.Age, R.Registry, R.HitStop), Victim->GetOwner(), R.AttackInstance);
				}
			}
			if (UStaticMeshComponent* Edge = R.Edge.Get())
			{
				const float S = FMath::Max(0.01f, R.Ring.Radius * R.EdgeScale);
				Edge->SetWorldScale3D(FVector(S, S, 1.f));
			}
			if (R.Ring.IsDone() && R.Edge.IsValid())
			{
				OwnedMeshes.Remove(R.Edge.Get());
				R.Edge->DestroyComponent(); // the edge has gone as far as it hits
				R.Edge = nullptr;
			}
			if (bDraw)
			{
				DrawDebugCircle(GetWorld(), R.Center + FVector(0, 0, 5), R.Ring.Radius, 48, FColor::Orange, false, 0.f, 0, 3.f, FVector(1, 0, 0), FVector(0, 1, 0), false);
			}
		}
		else if (R.Age >= R.Ring.MaxRadius / FMath::Max(1.f, R.Ring.Speed) + RingLinger)
		{
			DestroyEffect(R.Effect);
			Rings.RemoveAtSwap(i);
		}
	}

	for (int32 i = Projectiles.Num() - 1; i >= 0; --i)
	{
		FLiveProjectile& P = Projectiles[i];
		P.Age += DeltaTime;
		const FVector From = P.Flight.Position;
		FVector To = P.Flight.Advance(DeltaTime);
		bool bEnded = P.Flight.IsSpent();
		if (StepShot(From, To, P.Radius, P.Id, P.Damage, P.bSoulFragment, P.Age, P.Registry, P.HitStop, Victims))
		{
			P.Flight.Position = To;
			bEnded = true;
		}
		if (UParticleSystemComponent* Look = P.Effect.Get())
		{
			Look->SetWorldLocation(To);
		}
		if (UStaticMeshComponent* Ball = P.Ball.Get())
		{
			Ball->SetWorldLocation(To);
		}
		if (bDraw)
		{
			DrawDebugSphere(GetWorld(), To, P.Radius, 8, FColor::Cyan, false, 0.f);
		}
		if (bEnded)
		{
			if (UParticleSystem* Impact = P.Impact.Get())
			{
				UGameplayStatics::SpawnEmitterAtLocation(GetWorld(), Impact, To, FRotator::ZeroRotator, true);
			}
			PlayDeliverySound(P.Source.Get(), true, To);
			DestroyEffect(P.Effect);
			DestroyMesh(P.Ball);
			Projectiles.RemoveAtSwap(i);
		}
	}
	TickSouls(DeltaTime, Victims, bDraw);
}

bool UDeliveryComponent::StepShot(const FVector& From, FVector& To, float Radius, uint32 Id, float Damage, bool bSoulFragment, float Age,
	FHitRegistry& Registry, float HitStop, TConstArrayView<UCombatantComponent*> Victims)
{
	bool bEnded = false;
	// Walls stop it. Static geometry only: a channel trace would also stop at the player's capsule, and a dodged shot must
	// fly on.
	FHitResult Wall;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(DeliveryProjectile), false, GetOwner());
	if (GetWorld()->SweepSingleByObjectType(Wall, From, To, FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(Radius), Params))
	{
		To = Wall.Location;
		bEnded = true;
	}
	for (UCombatantComponent* Victim : Victims)
	{
		const ACharacter* Body = Cast<ACharacter>(Victim->GetOwner());
		if (!Body)
		{
			continue;
		}
		const UCapsuleComponent* Capsule = Body->GetCapsuleComponent();
		if (SegmentHitsCapsule(From, To, Radius, Capsule->GetComponentLocation(), Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleHalfHeight()))
		{
			if (Resolve(Victim, Id, Damage, bSoulFragment, Age, Registry, HitStop).Result == EHitResult::Hit)
			{
				bEnded = true; // resolved on contact; a dodged one flies on
			}
		}
	}
	return bEnded;
}

void UDeliveryComponent::SummonSouls(const UAttackDefinition& Definition, uint32 AttackInstance, float BindIn)
{
	const int32 Count = FMath::Max(0, FMath::Max(1, Definition.SoulCount) - GetCirclingSouls());
	for (int32 i = 0; i < Count; ++i)
	{
		FLiveSoul& S = Souls.AddDefaulted_GetRef();
		S.AttackInstance = AttackInstance;
		S.BindIn = FMath::Max(0.f, BindIn);
		S.Id = UAttackComponent::AllocateInstanceId();
		S.Order = SoulsSummoned++;
		S.Socket = Definition.DeliverySocket;
		S.OrbitRadius = Definition.SoulOrbitRadius;
		S.OrbitHeight = Definition.SoulOrbitHeight;
		S.OrbitSpeed = Definition.SoulOrbitSpeed;
		S.Interval = Definition.SoulInterval;
		S.IntervalMax = Definition.SoulIntervalMax;
		S.Tell = Definition.SoulTell;
		S.TellScale = Definition.SoulTellScale;
		S.ArcDegrees = Definition.SoulArcDegrees;
		S.HomingRate = Definition.SoulHomingRate;
		S.CommitDistance = Definition.SoulCommitDistance;
		S.Speed = Definition.DeliverySpeed;
		S.Reach = Definition.DeliveryReach;
		S.LeadMax = Definition.DeliveryLeadMax;
		S.Radius = Definition.DeliveryRadius;
		S.Damage = Definition.DeliveryDamage;
		S.HitStop = Definition.DeliveryHitStop;
		S.EffectScale = Definition.DeliveryEffectScale;
		S.bSoulFragment = Definition.bDeliverySoulFragment;
		S.Impact = Definition.DeliveryImpactEffect;
		S.Source = &Definition;
		S.TellEffect = Definition.SoulTellEffect;
	}
	if (Count > 0)
	{
		PlayDeliverySound(&Definition, false, GetOwner()->GetActorLocation()); // one sound for the summon, not one per soul
	}
	SpaceSouls(0.f); // the new ones start in their places, the old ones ease over to make room
	for (FLiveSoul& S : Souls)
	{
		if (S.AttackInstance != AttackInstance)
		{
			continue;
		}
		if (!S.Effect.IsValid() && Definition.DeliveryEffect)
		{
			if (UParticleSystemComponent* Look = UGameplayStatics::SpawnEmitterAtLocation(GetWorld(), Definition.DeliveryEffect, SoulPosition(S),
				FRotator::ZeroRotator, FVector(S.EffectScale), false))
			{
				Owned.Add(Look);
				S.Effect = Look;
			}
		}
		if (!S.Ball.IsValid() && Definition.DeliveryBodyMesh)
		{
			S.Ball = SpawnBody(Definition.DeliveryBodyMesh, Definition.DeliveryBodyMaterial, Definition.DeliveryBodySize, S.BallScale);
		}
		PlaceSoulLook(S, SoulPosition(S), 0.f);
	}
	UE_LOG(LogBossTest, Log, TEXT("BossTest: %s summons %d souls (%d circling him, his in %.2f s)"), *GetOwner()->GetName(), Count, GetCirclingSouls(), BindIn);
}

void UDeliveryComponent::DismissSouls(uint32 AttackInstance)
{
	for (int32 i = Souls.Num() - 1; i >= 0; --i)
	{
		if (AttackInstance != 0 && Souls[i].AttackInstance == AttackInstance && !Souls[i].bFlying)
		{
			DestroySoulLook(Souls[i]);
			Souls.RemoveAt(i);
		}
	}
}

void UDeliveryComponent::PlaceSoulLook(FLiveSoul& Soul, const FVector& At, float Grow)
{
	const float Size = FMath::Lerp(1.f, Soul.TellScale, FMath::Clamp(Grow, 0.f, 1.f));
	if (UParticleSystemComponent* Look = Soul.Effect.Get())
	{
		Look->SetWorldLocation(At);
		Look->SetWorldScale3D(FVector(Soul.EffectScale * Size));
	}
	if (UStaticMeshComponent* Ball = Soul.Ball.Get())
	{
		Ball->SetWorldLocation(At);
		Ball->SetWorldScale3D(FVector(Soul.BallScale * Size));
	}
}

void UDeliveryComponent::DestroySoulLook(FLiveSoul& Soul)
{
	DestroyEffect(Soul.Effect);
	DestroyMesh(Soul.Ball);
}

UStaticMeshComponent* UDeliveryComponent::SpawnBody(UStaticMesh* Mesh, UMaterialInterface* Material, float Size, float& OutScale)
{
	// Not attached to him: it goes where the soul, the shot or the line goes.
	UStaticMeshComponent* Body = NewObject<UStaticMeshComponent>(GetOwner());
	Body->SetStaticMesh(Mesh);
	if (Material)
	{
		Body->SetMaterial(0, Material);
	}
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetCastShadow(false);
	Body->SetUsingAbsoluteLocation(true);
	Body->SetUsingAbsoluteRotation(true);
	Body->SetUsingAbsoluteScale(true);
	Body->RegisterComponent();
	const float MeshWidth = FMath::Max(1.f, 2.f * Mesh->GetBounds().BoxExtent.GetMax());
	OutScale = FMath::Max(0.01f, Size) / MeshWidth;
	Body->SetWorldScale3D(FVector(OutScale));
	OwnedMeshes.Add(Body);
	return Body;
}

void UDeliveryComponent::PlaceLine(UStaticMeshComponent* Line, const FVector& From, const FVector& To, float Width)
{
	// The mesh's own height runs along its Z axis; turn that axis from From to To and stretch it to the distance between.
	const UStaticMesh* Mesh = Line ? Line->GetStaticMesh() : nullptr;
	if (!Mesh)
	{
		return;
	}
	const FBoxSphereBounds Bounds = Mesh->GetBounds();
	const FVector Along = To - From;
	const float Length = Along.Size();
	const FRotator Facing = FRotationMatrix::MakeFromZ(Length > KINDA_SMALL_NUMBER ? Along / Length : FVector::UpVector).Rotator();
	const FVector Scale(FMath::Max(0.001f, Width) / FMath::Max(1.f, 2.f * Bounds.BoxExtent.X),
		FMath::Max(0.001f, Width) / FMath::Max(1.f, 2.f * Bounds.BoxExtent.Y), FMath::Max(0.001f, Length) / FMath::Max(1.f, 2.f * Bounds.BoxExtent.Z));
	// Its middle goes halfway along, whatever the mesh's pivot.
	const FVector Middle = (From + To) * 0.5f - Facing.RotateVector(Bounds.Origin * Scale);
	Line->SetWorldLocationAndRotation(Middle, Facing);
	Line->SetWorldScale3D(Scale);
}

void UDeliveryComponent::DestroyMesh(TWeakObjectPtr<UStaticMeshComponent>& Mesh)
{
	if (UStaticMeshComponent* M = Mesh.Get())
	{
		OwnedMeshes.Remove(M);
		M->DestroyComponent();
	}
	Mesh = nullptr;
}

int32 UDeliveryComponent::GetProjectileBalls() const
{
	int32 Count = 0;
	for (const FLiveProjectile& P : Projectiles)
	{
		Count += P.Ball.IsValid() ? 1 : 0;
	}
	return Count;
}

int32 UDeliveryComponent::GetSoulBalls() const
{
	int32 Count = 0;
	for (const FLiveSoul& S : Souls)
	{
		Count += S.Ball.IsValid() ? 1 : 0;
	}
	return Count;
}

int32 UDeliveryComponent::GetCirclingSouls() const
{
	int32 Count = 0;
	for (const FLiveSoul& S : Souls)
	{
		Count += S.bFlying ? 0 : 1;
	}
	return Count;
}

int32 UDeliveryComponent::GetReadySouls() const
{
	int32 Count = 0;
	for (const FLiveSoul& S : Souls)
	{
		Count += !S.bFlying && !S.bScheduled && S.AttackInstance == 0 ? 1 : 0;
	}
	return Count;
}

float UDeliveryComponent::GetSoulsBusyFor() const
{
	float Busy = 0.f;
	for (const FLiveSoul& S : Souls)
	{
		const AActor* Target = S.Target.Get();
		if (!Target || (!S.bFlying && !S.bScheduled))
		{
			continue;
		}
		const FVector From = S.bFlying ? S.Flight.Position : SoulPosition(S);
		const FVector2D To(Target->GetActorLocation().X - From.X, Target->GetActorLocation().Y - From.Y);
		if (S.bFlying && S.Flight.bCommitted && FVector2D::DotProduct(S.Flight.Heading, To) < 0.f)
		{
			continue; // it's past you and flying straight on: it can't come back
		}
		const float Left = (S.bFlying ? 0.f : FMath::Max(0.f, S.FlyIn)) + To.Size() / FMath::Max(1.f, S.Speed);
		Busy = FMath::Max(Busy, FMath::Min(Left, 3.f)); // a soul that keeps missing never holds him up for long
	}
	return Busy;
}

float UDeliveryComponent::GetSoulArrival(const AActor* Target) const
{
	if (!Target)
	{
		return -1.f;
	}
	const ACharacter* Body = Cast<ACharacter>(Target);
	const float TargetRadius = Body ? Body->GetCapsuleComponent()->GetScaledCapsuleRadius() : 0.f;
	float Best = -1.f;
	for (const FLiveSoul& S : Souls)
	{
		if (S.bFlying || S.bScheduled || S.AttackInstance != 0)
		{
			continue;
		}
		const float Gap = FMath::Max(0.f, static_cast<float>(FVector::Dist2D(SoulPosition(S), Target->GetActorLocation())) - S.Radius - TargetRadius);
		const float T = S.Tell + Gap / FMath::Max(1.f, S.Speed);
		Best = Best < 0.f ? T : FMath::Min(Best, T);
	}
	return Best;
}

int32 UDeliveryComponent::ReleaseSouls(int32 Count, AActor* Target, float GapRoll, float Lead)
{
	if (!Target || Count <= 0)
	{
		return 0;
	}
	// The ones nearest you go: the first after its tell, each next one a rolled gap after the one before.
	TArray<FLiveSoul*, TInlineAllocator<8>> Ready;
	for (FLiveSoul& S : Souls)
	{
		if (!S.bFlying && !S.bScheduled && S.AttackInstance == 0)
		{
			Ready.Add(&S);
		}
	}
	const FVector At = Target->GetActorLocation();
	Ready.Sort([this, &At](const FLiveSoul& A, const FLiveSoul& B) { return FVector::DistSquared(SoulPosition(A), At) < FVector::DistSquared(SoulPosition(B), At); });
	const int32 Going = FMath::Min(Count, Ready.Num());
	float FlyIn = 0.f;
	for (int32 i = 0; i < Going; ++i)
	{
		FLiveSoul& S = *Ready[i];
		S.TellNow = i == 0 && Lead >= 0.f ? Lead : S.Tell;
		FlyIn += i == 0 ? S.TellNow : (S.IntervalMax > S.Interval ? FMath::Lerp(S.Interval, S.IntervalMax, FMath::Clamp(GapRoll, 0.f, 1.f)) : S.Interval);
		S.bScheduled = true;
		S.FlyIn = FlyIn;
		S.bArc = i > 0;
		S.Target = Target;
	}
	if (Going > 0)
	{
		UE_LOG(LogBossTest, Log, TEXT("BossTest: %s lets %d soul%s go (%d left circling)"), *GetOwner()->GetName(), Going, Going == 1 ? TEXT("") : TEXT("s"),
			GetCirclingSouls() - Going);
	}
	return Going;
}

void UDeliveryComponent::CancelScheduledSouls()
{
	for (FLiveSoul& S : Souls)
	{
		if (S.bScheduled && !S.bFlying)
		{
			S.bScheduled = false;
			S.bTold = false;
			S.FlyIn = 0.f;
			S.Target = nullptr;
		}
	}
}

FVector UDeliveryComponent::SoulCentre(const FLiveSoul& Soul) const
{
	const ACharacter* Owner = Cast<ACharacter>(GetOwner());
	const FVector Base = Owner && !Soul.Socket.IsNone() ? Owner->GetMesh()->GetSocketLocation(Soul.Socket) : GetOwner()->GetActorLocation();
	return Base + FVector(0.f, 0.f, Soul.OrbitHeight);
}

FVector UDeliveryComponent::SoulPosition(const FLiveSoul& Soul) const
{
	// Round a circle above the socket (his head), all turning together.
	const float Angle = FMath::DegreesToRadians(SoulAngle + Soul.Offset);
	return SoulCentre(Soul) + FVector(FMath::Cos(Angle) * Soul.OrbitRadius, FMath::Sin(Angle) * Soul.OrbitRadius, 0.f);
}

void UDeliveryComponent::SpaceSouls(float DeltaTime)
{
	// Evenly spaced in the order they came: when one leaves, the rest slide round to close the gap.
	TArray<FLiveSoul*, TInlineAllocator<8>> Circling;
	float Speed = 0.f;
	for (FLiveSoul& S : Souls)
	{
		if (!S.bFlying)
		{
			Circling.Add(&S);
			Speed = S.OrbitSpeed;
		}
	}
	SoulAngle = FMath::Fmod(SoulAngle + Speed * DeltaTime, 360.f);
	Circling.Sort([](const FLiveSoul& A, const FLiveSoul& B) { return A.Order < B.Order; });
	for (int32 i = 0; i < Circling.Num(); ++i)
	{
		FLiveSoul& S = *Circling[i];
		const float Place = 360.f * i / Circling.Num();
		if (!S.bPlaced)
		{
			S.Offset = Place; // a new soul starts in its place
			S.bPlaced = true;
			continue;
		}
		const float Off = FMath::FindDeltaAngleDegrees(S.Offset, Place);
		S.Offset += FMath::Clamp(Off, -SoulEaseRate * DeltaTime, SoulEaseRate * DeltaTime);
	}
}

void UDeliveryComponent::ReleaseSoul(FLiveSoul& Soul)
{
	const FVector Here = SoulPosition(Soul);
	const AActor* Target = Soul.Target.Get();
	FVector Aim = Target ? Target->GetActorLocation() : Here + GetOwner()->GetActorForwardVector() * 1000.f;
	if (Target && Soul.LeadMax > 0.f)
	{
		// It flies where you're heading (never ahead of a dodge); the flight time depends on the aim, so refine once.
		const FVector Lead = UCombatantComponent::LeadVelocityOf(Target);
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			Aim = InterceptPoint(Target->GetActorLocation(), Lead, FVector::Dist(Here, Aim) / FMath::Max(1.f, Soul.Speed), Soul.LeadMax);
		}
	}
	float Arc = 0.f;
	if (Soul.bArc)
	{
		// It swings out on the side of the circle it's on, then curves in.
		const FVector Out = Here - SoulCentre(Soul);
		const FVector ToAim = Aim - Here;
		Arc = ToAim.X * Out.Y - ToAim.Y * Out.X >= 0.f ? Soul.ArcDegrees : -Soul.ArcDegrees;
	}
	Soul.Flight = FSoulFlight::Aimed(Here, Aim, Soul.Speed, Soul.Reach, Arc);
	Soul.Flight.HomingRate = FMath::DegreesToRadians(FMath::Max(0.f, Soul.HomingRate));
	Soul.Flight.CommitDistance = Soul.CommitDistance;
	Soul.bFlying = true;
	++SoulsReleased;
	PlaceSoulLook(Soul, Here, 0.f); // back to its own size as it flies
	UE_LOG(LogBossTest, Log, TEXT("BossTest: %s's soul flies (arc %.0f deg, there in %.2f s)"), *GetOwner()->GetName(), Arc, Soul.Flight.ArriveAfter);
}

void UDeliveryComponent::TickSouls(float DeltaTime, TConstArrayView<UCombatantComponent*> Victims, bool bDraw)
{
	SpaceSouls(DeltaTime);
	for (int32 i = Souls.Num() - 1; i >= 0; --i)
	{
		FLiveSoul& S = Souls[i];
		if (!S.bFlying)
		{
			if (S.AttackInstance != 0)
			{
				S.BindIn -= DeltaTime;
				if (S.BindIn <= 0.f)
				{
					S.AttackInstance = 0; // the cast reached its hit window: the soul is his now
				}
			}
			const FVector At = SoulPosition(S);
			if (S.bScheduled)
			{
				S.FlyIn -= DeltaTime;
				if (!S.bTold && S.FlyIn <= S.TellNow)
				{
					// Its tell: a flash, and it grows until it flies.
					S.bTold = true;
					if (UParticleSystem* Flash = S.TellEffect.Get())
					{
						UGameplayStatics::SpawnEmitterAtLocation(GetWorld(), Flash, At, FRotator::ZeroRotator, FVector(S.EffectScale), true);
					}
				}
			}
			PlaceSoulLook(S, At, S.bTold && S.TellNow > 0.f ? 1.f - S.FlyIn / S.TellNow : 0.f);
			if (bDraw)
			{
				DrawDebugSphere(GetWorld(), At, S.Radius, 8, S.bTold ? FColor::White : FColor::Purple, false, 0.f);
			}
			if (S.bScheduled && S.FlyIn <= 0.f)
			{
				if (S.Target.IsValid())
				{
					ReleaseSoul(S);
				}
				else
				{
					S.bScheduled = false; // nobody to fly at: back in the circle
					S.bTold = false;
				}
			}
			continue;
		}
		if (const AActor* Target = S.Target.Get(); Target && S.Flight.HomingRate > 0.f && !S.Flight.bCommitted)
		{
			// It turns toward where you'll be when it gets there. A dodge is never led (your velocity reads zero during
			// one), so dodging early just moves the point it turns to; once it's close it stops turning.
			const FVector At = Target->GetActorLocation();
			const float Flight = FVector::Dist2D(S.Flight.Position, At) / FMath::Max(1.f, S.Flight.Speed);
			S.Flight.Home(At, InterceptPoint(At, UCombatantComponent::LeadVelocityOf(Target), Flight, S.LeadMax), DeltaTime);
		}
		const FVector From = S.Flight.Position;
		FVector To = S.Flight.Advance(DeltaTime);
		bool bEnded = S.Flight.IsSpent();
		if (StepShot(From, To, S.Radius, S.Id, S.Damage, S.bSoulFragment, S.Flight.Age, S.Registry, S.HitStop, Victims))
		{
			S.Flight.Position = To;
			bEnded = true;
		}
		PlaceSoulLook(S, To, 0.f);
		if (bDraw)
		{
			DrawDebugSphere(GetWorld(), To, S.Radius, 8, FColor::Purple, false, 0.f);
		}
		if (bEnded)
		{
			if (UParticleSystem* Impact = S.Impact.Get())
			{
				UGameplayStatics::SpawnEmitterAtLocation(GetWorld(), Impact, To, FRotator::ZeroRotator, true);
			}
			PlayDeliverySound(S.Source.Get(), true, To);
			DestroySoulLook(S);
			Souls.RemoveAt(i);
		}
	}
}

void UDeliveryComponent::StartTether(const UAttackDefinition& Definition, uint32 AttackInstance, AActor* Target)
{
	EndTether();
	if (!Target)
	{
		return;
	}
	bTether = true;
	Tether.Rule.BreakDistance = Definition.TetherBreakDistance;
	Tether.AttackInstance = AttackInstance;
	Tether.Target = Target;
	Tether.Socket = Definition.DeliverySocket;
	Tether.Reach = Definition.DeliveryReach;
	Tether.HalfAngle = Definition.DrainHalfAngle;
	Tether.Damage = Definition.DeliveryDamage;
	Tether.bSoulFragment = Definition.bDeliverySoulFragment;
	Tether.HitStop = Definition.DeliveryHitStop;
	Tether.ImpactEffect = Definition.DeliveryImpactEffect;
	Tether.Source = &Definition;
	PlayDeliverySound(&Definition, false, GetOwner()->GetActorLocation());
	const ACharacter* Owner = Cast<ACharacter>(GetOwner());
	if (Definition.TetherEffect && Owner)
	{
		UParticleSystemComponent* FX = UGameplayStatics::SpawnEmitterAttached(Definition.TetherEffect, Owner->GetMesh(), Tether.Socket,
			FVector::ZeroVector, FRotator::ZeroRotator, EAttachLocation::SnapToTarget, false);
		if (FX)
		{
			Owned.Add(FX);
			Tether.Effect = FX;
		}
	}
	if (Definition.TetherMesh)
	{
		float Unused = 1.f; // PlaceLine sets its scale every frame
		Tether.Line = SpawnBody(Definition.TetherMesh, Definition.TetherMaterial, Definition.TetherWidth, Unused);
		Tether.LineWidth = Definition.TetherWidth;
	}
	TickTether();
}

void UDeliveryComponent::TickTether()
{
	if (!bTether)
	{
		return;
	}
	const AActor* Target = Tether.Target.Get();
	if (!Target)
	{
		EndTether();
		return;
	}
	const bool bWasBroken = Tether.Rule.bBroken;
	Tether.Rule.Track(FVector::Dist2D(GetOwner()->GetActorLocation(), Target->GetActorLocation()));
	if (bWasBroken)
	{
		return; // a snapped tether stays snapped, and its line is already gone
	}
	// The line runs from his hand to your chest every frame, including the one it snaps on (it thins away from there).
	const FVector Chest = Target->GetActorLocation() + FVector(0.f, 0.f, 40.f);
	if (UStaticMeshComponent* Line = Tether.Line.Get())
	{
		const ACharacter* Owner = Cast<ACharacter>(GetOwner());
		const FVector Hand = Owner && Owner->GetMesh() ? Owner->GetMesh()->GetSocketLocation(Tether.Socket) : GetOwner()->GetActorLocation();
		PlaceLine(Line, Hand, Chest, Tether.LineWidth);
	}
	UParticleSystemComponent* FX = Tether.Effect.Get();
	if (Tether.Rule.bBroken)
	{
		UE_LOG(LogBossTest, Log, TEXT("BossTest: %s's tether snapped: %s got too far"), *GetOwner()->GetName(), *Target->GetName());
		if (FX)
		{
			FX->DeactivateSystem();
		}
		LetGoOfLine(1.f);
	}
	else if (FX)
	{
		// A beam effect reaches from his hand to your chest; other effects simply stay on his hand.
		FX->SetBeamEndPoint(0, Chest);
	}
}

bool UDeliveryComponent::Drain(uint32 AttackInstance)
{
	if (!bTether || Tether.AttackInstance != AttackInstance)
	{
		return false;
	}
	bool bLanded = false;
	AActor* Target = Tether.Target.Get();
	UCombatantComponent* Victim = Target ? Target->FindComponentByClass<UCombatantComponent>() : nullptr;
	if (!Tether.Rule.bBroken && Victim && !Victim->IsDead()
		&& FTether::Catches(GetOwner()->GetActorLocation(), GetOwner()->GetActorForwardVector(), Target->GetActorLocation(), Tether.Reach, Tether.HalfAngle))
	{
		FHitRegistry Registry;
		const FHitOutcome Outcome = Resolve(Victim, AttackInstance, Tether.Damage, Tether.bSoulFragment, 0.f, Registry, Tether.HitStop);
		bLanded = Outcome.Result == EHitResult::Hit;
		if (bLanded)
		{
			++DrainsLanded;
			if (UParticleSystem* Impact = Tether.ImpactEffect.Get())
			{
				UGameplayStatics::SpawnEmitterAtLocation(GetWorld(), Impact, Target->GetActorLocation(), FRotator::ZeroRotator, FVector(1.f), true);
			}
			PlayDeliverySound(Tether.Source.Get(), true, Target->GetActorLocation());
		}
	}
	LetGoOfLine(3.f); // the drain's flash: the line flares and thins away, whether it caught you or you dodged
	EndTether();
	return bLanded;
}

void UDeliveryComponent::EndTether()
{
	if (UParticleSystemComponent* FX = Tether.Effect.Get())
	{
		Owned.Remove(FX);
		FX->DeactivateSystem();
		FX->DestroyComponent();
	}
	LetGoOfLine(1.f); // a tether cut short (he was hit out of it) thins away too
	bTether = false;
	Tether = FLiveTether();
}

void UDeliveryComponent::LetGoOfLine(float Flare)
{
	if (Tether.Line.IsValid())
	{
		FadingLines.Add({ Tether.Line, Tether.LineWidth, Flare, 0.f });
		Tether.Line = nullptr;
	}
}

void UDeliveryComponent::TickFadingLines(float DeltaTime)
{
	for (int32 i = FadingLines.Num() - 1; i >= 0; --i)
	{
		FFadingLine& F = FadingLines[i];
		F.Age += DeltaTime;
		UStaticMeshComponent* Line = F.Mesh.Get();
		if (!Line || F.Age >= LineFade)
		{
			DestroyMesh(F.Mesh);
			FadingLines.RemoveAtSwap(i);
			continue;
		}
		// Only its thickness changes: it flares at once, then thins to nothing where it was.
		const FVector Scale = Line->GetComponentScale();
		const UStaticMesh* Mesh = Line->GetStaticMesh();
		const float Across = Mesh ? FMath::Max(1.f, 2.f * Mesh->GetBounds().BoxExtent.X) : 100.f;
		const float Width = F.Width * F.Flare * (1.f - F.Age / LineFade);
		Line->SetWorldScale3D(FVector(FMath::Max(0.001f, Width) / Across, FMath::Max(0.001f, Width) / Across, Scale.Z));
	}
}

void UDeliveryComponent::PlayDeliverySound(const UAttackDefinition* Source, bool bImpact, const FVector& At)
{
	if (Source && CinderAudio::PlayVariant(this, bImpact ? Source->DeliveryImpactSound : Source->DeliverySound,
		bImpact ? LastImpactSound : LastLaunchSound, &At, 1.f, 1.f, 0.05f))
	{
		++DeliverySoundsPlayed;
	}
}
