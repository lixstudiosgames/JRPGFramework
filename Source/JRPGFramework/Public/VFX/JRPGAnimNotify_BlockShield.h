#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "JRPGAnimNotify_BlockShield.generated.h"

class UJRPGVFXRecipe;

/**
 * UJRPGAnimNotify_BlockShield
 * O escudo da defesa, aberto pelo clip de block (no original o código do efeito também mora no clip). O clip diz ONDE e QUANDO;
 * quem conta os golpes e manda quebrar é a luta: o pawn mantém um escudo só durante a sequência inteira
 * (AJRPGBattlePawn::RaiseBlockShield), então o clip tocando de novo a cada golpe não abre outro.
 *
 * No preview de animação, sem luta, o escudo abre e quebra sozinho, para acertar o lugar olhando.
 * Trilha sugerida: "VFX".
 */
UCLASS(meta = (DisplayName = "Block Shield"))
class JRPGFRAMEWORK_API UJRPGAnimNotify_BlockShield : public UAnimNotify
{
	GENERATED_BODY()

public:
	virtual void Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;
	virtual FString GetNotifyName_Implementation() const override { return TEXT("Block Shield"); }

	/** A receita do escudo (a forma e as cores de quem defende). As camadas dela se apoiam em Location. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX")
	TObjectPtr<UJRPGVFXRecipe> Recipe;

	/** O centro do escudo, no espaço da malha (o ponto na frente das mãos). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX")
	FVector Location = FVector(0.0, -60.0, 120.0);

	/** A direção de onde vem o golpe, no espaço da malha: o padrão aponta para a frente dos modelos do Legaia (-Y). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX")
	FRotator Rotation = FRotator(0.0, -90.0, 0.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VFX", meta = (ClampMin = "0.01"))
	float Scale = 0.4f;
};
