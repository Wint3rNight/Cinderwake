#include "Combat/Afterimages.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"

void FAfterimagePool::Make(AActor* Owner, USkeletalMeshComponent* InSource, UMaterialInterface* Material, int32 Count, const FLinearColor& Color)
{
	if (!Owner || !InSource || !Material || !InSource->GetSkeletalMeshAsset() || Copies.Num() > 0)
	{
		return;
	}
	Source = InSource;
	const int32 Slots = InSource->GetNumMaterials();
	for (int32 i = 0; i < FMath::Clamp(Count, 0, 8); ++i)
	{
		UPoseableMeshComponent* Copy = NewObject<UPoseableMeshComponent>(Owner);
		Copy->SetSkinnedAssetAndUpdate(InSource->GetSkeletalMeshAsset());
		Copy->SetUsingAbsoluteLocation(true);
		Copy->SetUsingAbsoluteRotation(true);
		Copy->SetUsingAbsoluteScale(true);
		Copy->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Copy->SetCastShadow(false);
		Copy->SetVisibility(false);
		Copy->SetupAttachment(Owner->GetRootComponent());
		Copy->RegisterComponent();
		UMaterialInstanceDynamic* Mat = UMaterialInstanceDynamic::Create(Material, Owner);
		Mat->SetVectorParameterValue(TEXT("Color"), Color);
		for (int32 Slot = 0; Slot < Slots; ++Slot)
		{
			Copy->SetMaterial(Slot, Mat);
		}
		Copies.Add(Copy);
		Materials.Add(Mat);
		Age.Add(-1.f);
	}
}

void FAfterimagePool::Spawn(float Opacity)
{
	// The oldest copy (or a hidden one) takes the pose where the fighter is now.
	USkeletalMeshComponent* From = Source.Get();
	int32 Pick = INDEX_NONE;
	for (int32 i = 0; i < Copies.Num(); ++i)
	{
		if (Pick == INDEX_NONE || Age[i] < 0.f || (Age[Pick] >= 0.f && Age[i] > Age[Pick]))
		{
			Pick = i;
			if (Age[i] < 0.f)
			{
				break;
			}
		}
	}
	if (Pick == INDEX_NONE || !From)
	{
		return;
	}
	UPoseableMeshComponent* Copy = Copies[Pick];
	Copy->SetWorldTransform(From->GetComponentTransform());
	Copy->CopyPoseFromSkeletalComponent(From);
	Copy->SetVisibility(true);
	Materials[Pick]->SetScalarParameterValue(TEXT("Opacity"), Opacity);
	Age[Pick] = 0.f;
}

void FAfterimagePool::Tick(float DeltaSeconds, float Clock, bool bSpawning, float Interval, float Life, float Opacity)
{
	if (Copies.Num() == 0)
	{
		return;
	}
	while (bSpawning && Clock > 0.f && Shown < Copies.Num() && Clock >= Shown * Interval - KINDA_SMALL_NUMBER)
	{
		++Shown;
		Spawn(Opacity);
	}
	for (int32 i = 0; i < Copies.Num(); ++i)
	{
		if (Age[i] < 0.f)
		{
			continue;
		}
		Age[i] += DeltaSeconds;
		const float Left = 1.f - Age[i] / FMath::Max(Life, 0.01f);
		if (Left <= 0.f)
		{
			Copies[i]->SetVisibility(false);
			Age[i] = -1.f;
			continue;
		}
		Materials[i]->SetScalarParameterValue(TEXT("Opacity"), Opacity * Left * Left); // fades fast, then lingers
	}
}

void FAfterimagePool::HideAll()
{
	for (int32 i = 0; i < Copies.Num(); ++i)
	{
		Copies[i]->SetVisibility(false);
		Age[i] = -1.f;
	}
	Shown = 0;
}

int32 FAfterimagePool::NumVisible() const
{
	int32 N = 0;
	for (const float A : Age)
	{
		N += A >= 0.f ? 1 : 0;
	}
	return N;
}
