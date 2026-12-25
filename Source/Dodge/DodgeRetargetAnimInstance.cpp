#include "DodgeRetargetAnimInstance.h"

#include "DodgeCharacter.h"
#include "DodgeHeroStage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Retargeter/IKRetargeter.h"

FAnimInstanceProxy* UDodgeRetargetAnimInstance::CreateAnimInstanceProxy()
{
	FDodgeRetargetProxy* Proxy = new FDodgeRetargetProxy(this);
	// Character select: the hero being played says which retargeter fits the mesh (James's when hers is missing).
	if (!Retargeter)
	{
		const USkeletalMeshComponent* Skin = Cast<USkeletalMeshComponent>(GetOuter());
		if (const ADodgeCharacter* Dodger = Skin ? Cast<ADodgeCharacter>(Skin->GetOwner()) : nullptr)
		{
			Retargeter = Dodger->GetHeroRetargeter();
		}
		// The hero select stage's heroes: each with its own.
		else if (const ADodgeHeroStage* Stage = Skin ? Cast<ADodgeHeroStage>(Skin->GetOwner()) : nullptr)
		{
			Retargeter = Stage->GetRetargeterFor(Skin);
		}
	}
	if (!Retargeter)
	{
		Retargeter = LoadObject<UIKRetargeter>(nullptr, TEXT("/Game/Dodge/Player/RTG_Manny_To_Player.RTG_Manny_To_Player"));
	}
	Proxy->Node.IKRetargeterAsset = Retargeter;
	Proxy->Node.RetargetFrom = ERetargetSourceMode::ParentSkeletalMeshComponent;
	Proxy->HitNode.Source.SetLinkNode(&Proxy->Node);
	return Proxy;
}

void FDodgeRetargetProxy::Initialize(UAnimInstance* InAnimInstance)
{
	FAnimInstanceProxy::Initialize(InAnimInstance);
	// The mesh's own names for the bones the hit reaction turns.
	HitNode.MeshBoneNames.Reset();
	const USkeletalMeshComponent* Skin = InAnimInstance ? InAnimInstance->GetSkelMeshComponent() : nullptr;
	int32 Found = 0;
	for (const FName& Name : FDodgeHitReaction::GetBoneNames())
	{
		const FName MeshName = FDodgeHitReaction::ResolveBone(Skin, Name);
		Found += MeshName.IsNone() ? 0 : 1;
		HitNode.MeshBoneNames.Add(MeshName);
	}
	UE_LOG(LogTemp, Display, TEXT("Dodge hit reaction: %d of %d bones found on %s"), Found, FDodgeHitReaction::GetBoneNames().Num(),
		*GetNameSafe(Skin ? Skin->GetSkeletalMeshAsset() : nullptr));
}

void FDodgeRetargetProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);
	Reaction.Step(DeltaSeconds);
	HitNode.bActive = Reaction.IsActive();
	Reaction.GetBoneOffsets(HitNode.Offsets);
}

void UDodgeRetargetAnimInstance::AddHitImpulse(const FVector& Contact, const FVector& Direction, float Strength)
{
	GetProxyOnGameThread<FDodgeRetargetProxy>().Reaction.AddImpulse(GetSkelMeshComponent(), Contact, Direction, Strength);
}

float UDodgeRetargetAnimInstance::GetHitReactionDegrees()
{
	return GetProxyOnGameThread<FDodgeRetargetProxy>().Reaction.GetLargestAngleDegrees();
}

void UDodgeRetargetAnimInstance::DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy)
{
	delete static_cast<FDodgeRetargetProxy*>(InProxy);
}

void UDodgeRetargetAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	if (!Retargeter)
	{
		UE_LOG(LogTemp, Warning, TEXT("Dodge: no player retargeter; run Tools/import_player.py"));
	}
}
