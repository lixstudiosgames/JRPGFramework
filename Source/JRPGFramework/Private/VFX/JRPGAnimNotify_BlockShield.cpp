#include "VFX/JRPGAnimNotify_BlockShield.h"
#include "VFX/JRPGVFXRecipe.h"
#include "VFX/JRPGVFXSubsystem.h"
#include "Battle/JRPGBattlePawn.h"
#include "Components/SkeletalMeshComponent.h"

void UJRPGAnimNotify_BlockShield::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	// Sem chamar o Super, como os outros notifies de luta: nenhum retorno ao Blueprint
	if (!MeshComp || !Recipe)
	{
		return;
	}
	const FTransform World = FTransform(Rotation, Location) * MeshComp->GetComponentTransform();
	FJRPGVFXContext Context;
	Context.Instigator = MeshComp->GetOwner();
	Context.Target = MeshComp->GetOwner();
	Context.Location = World.GetLocation();
	Context.Rotation = World.Rotator();
	Context.AttachTo = MeshComp;
	// O tamanho acompanha o do modelo na luta
	Context.Scale = Scale * MeshComp->GetComponentScale().GetAbsMax();

	if (AJRPGBattlePawn* Pawn = Cast<AJRPGBattlePawn>(MeshComp->GetOwner()))
	{
		Pawn->RaiseBlockShield(Recipe, Context);
	}
	else if (UJRPGVFXSubsystem* VFX = UJRPGVFXSubsystem::Get(MeshComp))
	{
		// O preview: ninguém conta golpes, então ele quebra sozinho
		const FJRPGVFXHandle Shield = VFX->PlayEffect(Recipe, Context);
		VFX->SetEffectFloat(Shield, AJRPGBattlePawn::BlockShieldBreakParameter, 0.0f);
		VFX->SetEffectFloat(Shield, AJRPGBattlePawn::BlockShieldBreakParameter, 1.0f, 0.5f);
	}
}
