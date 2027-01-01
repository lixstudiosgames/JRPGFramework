#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "JRPGAfterImage.generated.h"

class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPoseableMeshComponent;
class USkeletalMeshComponent;

/** Uma cópia do corpo: as partes congeladas numa pose e os materiais delas. */
USTRUCT()
struct FJRPGAfterImageCopy
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	TArray<TObjectPtr<UPoseableMeshComponent>> Parts;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Materials;

	float Age = 0.0f;
	float Life = 0.0f;
	bool bAlive = false;
};

/**
 * AJRPGAfterImage
 * O after image de um personagem: enquanto está ligado, a cada Interval deixa no mundo uma cópia do corpo congelada na pose do
 * momento, que some em Lifetime. É um ator à parte, e não componentes do pawn, para as cópias não entrarem no volume nem nos
 * materiais do corpo dele. O visual é todo do material (M_AfterImage do projeto), pelos parâmetros:
 *   BaseTexture (a do corpo), Idade (0 nasceu, 1 sumiu), Semente (0..1, por cópia) e Forca.
 * As cópias escrevem na Custom Depth: o material a lê para desenhar só a frente de cada uma e o contorno.
 */
UCLASS(NotBlueprintable, Transient)
class JRPGFRAMEWORK_API AJRPGAfterImage : public AActor
{
	GENERATED_BODY()

public:
	AJRPGAfterImage();

	virtual void Tick(float DeltaSeconds) override;

	/** Leader: a malha que conduz a pose; Pieces: as partes desenhadas (vazio = a própria Leader). */
	void Setup(USkeletalMeshComponent* InLeader, const TArray<TObjectPtr<USkeletalMeshComponent>>& InPieces, UMaterialInterface* InMaterial);

	/** 0 = para de soltar cópias (as vivas somem sozinhas); 1 = normal; mais que 1 = cópias mais fortes e que duram mais. */
	void SetStrength(float InStrength) { Strength = FMath::Max(InStrength, 0.0f); }

	/** Os segundos entre duas cópias. */
	static constexpr float Interval = 0.075f;
	/** Os segundos de vida de uma cópia, com Strength 1. */
	static constexpr float Lifetime = 0.4f;
	/** As cópias que existem, reusadas em roda: cobre Lifetime com Strength até 1,5. */
	static constexpr int32 MaxCopies = 8;
	/** O quanto (cm) algum osso precisa andar desde a última cópia para sair outra: cópias no mesmo lugar piscam disputando a frente. */
	static constexpr float MinMove = 8.0f;

private:
	void Stamp();
	/** O corpo saiu do lugar da última cópia? Se saiu, guarda o lugar de agora. */
	bool LeaderMoved();

	UPROPERTY(Transient)
	TArray<TObjectPtr<USkeletalMeshComponent>> Sources;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> Leader;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> Material;

	UPROPERTY(Transient)
	TArray<FJRPGAfterImageCopy> Copies;

	TArray<FVector> LastBones;
	int32 NextCopy = 0;
	float Strength = 0.0f;
	float SinceStamp = 0.0f;
};
