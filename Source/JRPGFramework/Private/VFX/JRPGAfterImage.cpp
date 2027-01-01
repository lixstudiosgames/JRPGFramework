#include "VFX/JRPGAfterImage.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/Texture.h"
#include "Materials/MaterialInstanceDynamic.h"

AJRPGAfterImage::AJRPGAfterImage()
{
	PrimaryActorTick.bCanEverTick = true;
	// Depois da animação: a cópia sai na pose deste quadro
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void AJRPGAfterImage::Setup(USkeletalMeshComponent* InLeader, const TArray<TObjectPtr<USkeletalMeshComponent>>& InPieces, UMaterialInterface* InMaterial)
{
	Leader = InLeader;
	Material = InMaterial;
	Sources = InPieces;
	if (Sources.Num() == 0)
	{
		Sources.Add(InLeader);
	}
	Copies.SetNum(MaxCopies);
}

void AJRPGAfterImage::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	static const FName AgeName(TEXT("Idade"));
	for (FJRPGAfterImageCopy& Copy : Copies)
	{
		if (!Copy.bAlive)
		{
			continue;
		}
		Copy.Age += DeltaSeconds;
		Copy.bAlive = Copy.Age < Copy.Life;
		if (!Copy.bAlive)
		{
			for (UPoseableMeshComponent* Part : Copy.Parts)
			{
				Part->SetVisibility(false);
			}
			continue;
		}
		for (UMaterialInstanceDynamic* Dynamic : Copy.Materials)
		{
			Dynamic->SetScalarParameterValue(AgeName, Copy.Age / Copy.Life);
		}
	}

	SinceStamp += DeltaSeconds;
	if (Strength > 0.0f && SinceStamp >= Interval && LeaderMoved())
	{
		SinceStamp = 0.0f;
		Stamp();
	}
}

bool AJRPGAfterImage::LeaderMoved()
{
	if (!IsValid(Leader))
	{
		return false;
	}
	const FTransform& ToWorld = Leader->GetComponentTransform();
	TArray<FVector> Bones;
	for (const FTransform& Bone : Leader->GetComponentSpaceTransforms())
	{
		Bones.Add(ToWorld.TransformPosition(Bone.GetLocation()));
	}
	bool bMoved = Bones.Num() != LastBones.Num();
	for (int32 Index = 0; Index < Bones.Num() && !bMoved; ++Index)
	{
		bMoved = FVector::DistSquared(Bones[Index], LastBones[Index]) > FMath::Square(MinMove);
	}
	if (bMoved)
	{
		LastBones = MoveTemp(Bones);
	}
	return bMoved;
}

void AJRPGAfterImage::Stamp()
{
	if (!IsValid(Leader) || !Material || Copies.Num() == 0)
	{
		return;
	}
	static const FName BaseTexture(TEXT("BaseTexture"));
	static const FName AgeName(TEXT("Idade"));
	static const FName SeedName(TEXT("Semente"));
	static const FName StrengthName(TEXT("Forca"));

	const int32 Index = NextCopy;
	NextCopy = (NextCopy + 1) % Copies.Num();
	FJRPGAfterImageCopy& Copy = Copies[Index];

	if (Copy.Parts.Num() == 0)
	{
		for (USkeletalMeshComponent* Source : Sources)
		{
			if (!IsValid(Source) || !Source->GetSkeletalMeshAsset())
			{
				continue;
			}
			UPoseableMeshComponent* Part = NewObject<UPoseableMeshComponent>(this);
			Part->SetupAttachment(RootComponent);
			Part->SetUsingAbsoluteLocation(true);
			Part->SetUsingAbsoluteRotation(true);
			Part->SetUsingAbsoluteScale(true);
			Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Part->SetCanEverAffectNavigation(false);
			Part->SetCastShadow(false);
			Part->SetRenderCustomDepth(true);
			Part->SetSkinnedAssetAndUpdate(Source->GetSkeletalMeshAsset());
			Part->RegisterComponent();
			for (int32 Slot = 0; Slot < Part->GetNumMaterials(); ++Slot)
			{
				UMaterialInstanceDynamic* Dynamic = UMaterialInstanceDynamic::Create(Material, this);
				UTexture* Texture = nullptr;
				const UMaterialInterface* Body = Source->GetMaterial(Slot);
				if (Body && Body->GetTextureParameterValue(FHashedMaterialParameterInfo(BaseTexture), Texture) && Texture)
				{
					Dynamic->SetTextureParameterValue(BaseTexture, Texture);
				}
				Dynamic->SetScalarParameterValue(SeedName, FMath::Frac(static_cast<float>(Index) * 0.37f));
				Part->SetMaterial(Slot, Dynamic);
				Copy.Materials.Add(Dynamic);
			}
			Copy.Parts.Add(Part);
		}
	}

	int32 PartIndex = 0;
	for (USkeletalMeshComponent* Source : Sources)
	{
		if (!IsValid(Source) || !Source->GetSkeletalMeshAsset() || !Copy.Parts.IsValidIndex(PartIndex))
		{
			continue;
		}
		UPoseableMeshComponent* Part = Copy.Parts[PartIndex++];
		Part->SetWorldTransform(Source->GetComponentTransform());
		Part->CopyPoseFromSkeletalComponent(Leader);
		// Já neste quadro: o tick da parte já passou, e sem isto ela aparecia um quadro no lugar novo com a pose da cópia anterior
		Part->RefreshBoneTransforms();
		// A mão que não aparece no corpo (a troca de mão do clip) também não aparece na cópia
		for (int32 LOD = 0; LOD < Source->GetNumLODs(); ++LOD)
		{
			for (int32 Slot = 0; Slot < Source->GetNumMaterials(); ++Slot)
			{
				Part->ShowMaterialSection(Slot, Slot, Source->IsMaterialSectionShown(Slot, LOD), LOD);
			}
		}
		Part->SetVisibility(true);
	}
	for (UMaterialInstanceDynamic* Dynamic : Copy.Materials)
	{
		Dynamic->SetScalarParameterValue(AgeName, 0.0f);
		Dynamic->SetScalarParameterValue(StrengthName, Strength);
	}
	Copy.Age = 0.0f;
	Copy.Life = Lifetime * Strength;
	Copy.bAlive = true;
}
