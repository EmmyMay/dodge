#include "DodgeNinjaAnimInstance.h"

#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"

FDodgeNinjaProxy::FDodgeNinjaProxy(UAnimInstance* Instance)
	: FAnimInstanceProxy(Instance)
{
	// Output <- local space <- head <- neck <- spine <- component space <- slot <- idle.
	ToLocal.ComponentPose.SetLinkNode(&Head);
	Head.ComponentPose.SetLinkNode(&Neck);
	Neck.ComponentPose.SetLinkNode(&Spine);
	Spine.ComponentPose.SetLinkNode(&ToComponent);
	ToComponent.LocalPose.SetLinkNode(&Slot);
	Slot.Source.SetLinkNode(&Idle);
	Slot.SlotName = FName(TEXT("DefaultSlot"));

	for (FAnimNode_ModifyBone* Bone : { &Spine, &Neck, &Head })
	{
		Bone->TranslationMode = BMM_Ignore;
		Bone->ScaleMode = BMM_Ignore;
		Bone->RotationMode = BMM_Additive;
		Bone->RotationSpace = BCS_ComponentSpace;
		Bone->Alpha = 1.f;
	}
}

void FDodgeNinjaProxy::GetCustomNodes(TArray<FAnimNode_Base*>& OutNodes)
{
	OutNodes.Append({ &ToLocal, &Head, &Neck, &Spine, &ToComponent, &Slot, &Idle });
}

void FDodgeNinjaProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);
	const UDodgeNinjaAnimInstance* Ninja = CastChecked<UDodgeNinjaAnimInstance>(InAnimInstance);
	// Turns about the vertical (component Z), in component space, so they do not depend on each bone's own axes.
	// Each bone adds to the one below it: 30% at the chest, 30% at the neck, 40% at the head.
	const float Yaw = FMath::DegreesToRadians(Ninja->LookYaw);
	const float Bend = FMath::DegreesToRadians(Ninja->BendBack);
	// The mesh faces its +Y: bending back is a turn about its X axis that tips the top of the chest toward -Y.
	Spine.Rotation = (FQuat(FVector::UpVector, Yaw * 0.3f) * FQuat(FVector::ForwardVector, Bend * 0.7f)).Rotator();
	Neck.Rotation = (FQuat(FVector::UpVector, Yaw * 0.3f) * FQuat(FVector::ForwardVector, Bend * 0.3f)).Rotator();
	Head.Rotation = FQuat(FVector::UpVector, Yaw * 0.4f).Rotator();
}

FAnimInstanceProxy* UDodgeNinjaAnimInstance::CreateAnimInstanceProxy()
{
	FDodgeNinjaProxy* Proxy = new FDodgeNinjaProxy(this);
	if (HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject))
	{
		return Proxy; // The class default object has no mesh and plays nothing.
	}

	// The bones to turn, by the end of their names (Mixamo exports name them "Spine2" or "mixamorig:Spine2").
	if (const USkeletalMeshComponent* Mesh = Cast<USkeletalMeshComponent>(GetOuter()))
	{
		if (const USkeletalMesh* Asset = Mesh->GetSkeletalMeshAsset())
		{
			const FReferenceSkeleton& Skeleton = Asset->GetRefSkeleton();
			auto Find = [&Skeleton](std::initializer_list<const TCHAR*> Endings) -> FName
			{
				for (const TCHAR* Ending : Endings)
				{
					for (int32 Index = 0; Index < Skeleton.GetNum(); ++Index)
					{
						const FString Name = Skeleton.GetBoneName(Index).ToString();
						if (Name.EndsWith(Ending, ESearchCase::IgnoreCase) && !Name.EndsWith(TEXT("_End"), ESearchCase::IgnoreCase))
						{
							return Skeleton.GetBoneName(Index);
						}
					}
				}
				return NAME_None;
			};
			SpineBone = Find({ TEXT("Spine2"), TEXT("Spine1"), TEXT("spine_03") });
			NeckBone = Find({ TEXT("Neck"), TEXT("neck_01") });
			HeadBone = Find({ TEXT("Head") });
		}
	}
	Proxy->Spine.BoneToModify.BoneName = SpineBone;
	Proxy->Neck.BoneToModify.BoneName = NeckBone;
	Proxy->Head.BoneToModify.BoneName = HeadBone;

	// Each ninja breathes and shifts its weight at its own pace, out of step with the others.
	if (UAnimSequenceBase* IdleClip = LoadObject<UAnimSequenceBase>(nullptr, TEXT("/Game/Dodge/Ninja/A_Ninja_Idle.A_Ninja_Idle")))
	{
		Proxy->Idle.SetSequence(IdleClip);
		Proxy->Idle.SetLoopAnimation(true);
		Proxy->Idle.SetPlayRate(FMath::FRandRange(0.85f, 1.08f));
		Proxy->Idle.SetStartPosition(FMath::FRand() * IdleClip->GetPlayLength());
	}
	return Proxy;
}

void UDodgeNinjaAnimInstance::DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy)
{
	delete static_cast<FDodgeNinjaProxy*>(InProxy);
}
