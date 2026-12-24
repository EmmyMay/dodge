#include "DodgeHitReaction.h"

#include "Animation/AnimInstanceProxy.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"

namespace
{
	/** Slots in GetBoneNames(). The first TurnedBones are turned; the rest only give positions (pivots, limb ends). */
	enum EBoneSlot : int32
	{
		Spine, Spine1, Spine2, Neck, Head, LeftShoulder, LeftArm, RightShoulder, RightArm, LeftUpLeg, RightUpLeg,
		LeftLeg, RightLeg,
		TurnedBones,
		Hips = TurnedBones, LeftHand, RightHand, LeftFoot, RightFoot, HeadTop,
		SlotCount
	};

	struct FBoneWeight
	{
		int32 Slot;
		float Weight;
	};

	/** One spring: what it turns, where it turns about, the stretch of body that counts as "it", and its feel. */
	struct FRegionSpec
	{
		int32 Pivot;
		int32 SegmentFrom;
		int32 SegmentTo;
		FBoneWeight Bones[3];
		int32 BoneCount;
		float Frequency;   // Hz: how fast it springs back.
		float Damping;     // Of critical: under 1 it overshoots a little, as flesh does.
		float MaxRadians;  // Never bends further than this.
		float Kick;        // Spin (rad/s) for a full-strength square-on blow right on it.
		float Snap;        // Seconds of that spin applied at once, so the very first frame already shows the blow.
	};

	const FRegionSpec Regions[FDodgeHitReaction::RegionCount] = {
		// Torso: the three spine bones share the bend, so it curves rather than kinks.
		{ Spine, Hips, Neck, { { Spine, 0.28f }, { Spine1, 0.36f }, { Spine2, 0.36f } }, 3, 1.9f, 0.5f, 0.55f, 13.f, 0.042f },
		// Head and neck: softer, so they lag the trunk and whip.
		{ Neck, Neck, HeadTop, { { Neck, 0.45f }, { Head, 0.55f }, {} }, 2, 1.9f, 0.42f, 0.55f, 11.f, 0.035f },
		{ LeftArm, LeftArm, LeftHand, { { LeftShoulder, 0.3f }, { LeftArm, 0.7f }, {} }, 2, 2.0f, 0.4f, 0.95f, 17.f, 0.04f },
		{ RightArm, RightArm, RightHand, { { RightShoulder, 0.3f }, { RightArm, 0.7f }, {} }, 2, 2.0f, 0.4f, 0.95f, 17.f, 0.04f },
		// Thighs: knocked out at the hip.
		{ LeftUpLeg, LeftUpLeg, LeftFoot, { { LeftUpLeg, 1.f }, {}, {} }, 1, 2.2f, 0.5f, 0.5f, 12.f, 0.04f },
		{ RightUpLeg, RightUpLeg, RightFoot, { { RightUpLeg, 1.f }, {}, {} }, 1, 2.2f, 0.5f, 0.5f, 12.f, 0.04f },
		// Knees: only ever buckle (bend the way a knee bends); driven by leg hits, see AddImpulse.
		{ LeftLeg, LeftLeg, LeftFoot, { { LeftLeg, 1.f }, {}, {} }, 1, 2.2f, 0.55f, 0.85f, 0.f, 0.04f },
		{ RightLeg, RightLeg, RightFoot, { { RightLeg, 1.f }, {}, {} }, 1, 2.2f, 0.55f, 0.85f, 0.f, 0.04f },
	};

	/** How near (cm) the blow must be to a part to move it fully; it falls off like a bell curve beyond. */
	constexpr float Reach = 26.f;
}

const TArray<FName>& FDodgeHitReaction::GetBoneNames()
{
	static const TArray<FName> Names = {
		TEXT("Spine"), TEXT("Spine1"), TEXT("Spine2"), TEXT("Neck"), TEXT("Head"), TEXT("LeftShoulder"), TEXT("LeftArm"),
		TEXT("RightShoulder"), TEXT("RightArm"), TEXT("LeftUpLeg"), TEXT("RightUpLeg"), TEXT("LeftLeg"), TEXT("RightLeg"),
		TEXT("Hips"), TEXT("LeftHand"), TEXT("RightHand"), TEXT("LeftFoot"), TEXT("RightFoot"), TEXT("HeadTop_End"),
	};
	static_assert(SlotCount == 19, "One name per slot");
	return Names;
}

FName FDodgeHitReaction::ResolveBone(const USkeletalMeshComponent* Mesh, FName Logical)
{
	if (!Mesh || !Mesh->GetSkeletalMeshAsset())
	{
		return NAME_None;
	}
	const FReferenceSkeleton& Skeleton = Mesh->GetSkeletalMeshAsset()->GetRefSkeleton();
	if (Skeleton.FindBoneIndex(Logical) != INDEX_NONE)
	{
		return Logical;
	}
	const FString Suffix = TEXT(":") + Logical.ToString();
	for (int32 Index = 0; Index < Skeleton.GetNum(); ++Index)
	{
		const FString Name = Skeleton.GetBoneName(Index).ToString();
		if (Name.EndsWith(Suffix, ESearchCase::IgnoreCase))
		{
			return Skeleton.GetBoneName(Index);
		}
	}
	return NAME_None;
}

void FDodgeHitReaction::AddImpulse(const USkeletalMeshComponent* Skin, const FVector& Contact, const FVector& Direction, float Strength)
{
	if (!Skin || !Skin->GetSkeletalMeshAsset() || Direction.IsNearlyZero() || !FMath::IsFinite(Strength) || Contact.ContainsNaN())
	{
		return;
	}
	const TArray<FName>& Names = GetBoneNames();
	if (ResolvedFor.Get() != Skin)
	{
		Resolved.Reset();
		for (const FName& Name : Names)
		{
			Resolved.Add(Name, ResolveBone(Skin, Name));
		}
		ResolvedFor = Skin;
	}
	FVector Where[SlotCount];
	bool bHave[SlotCount];
	for (int32 Slot = 0; Slot < SlotCount; ++Slot)
	{
		const FName Bone = Resolved.FindRef(Names[Slot]);
		bHave[Slot] = !Bone.IsNone();
		Where[Slot] = bHave[Slot] ? Skin->GetBoneLocation(Bone) : FVector::ZeroVector;
	}
	if (!bHave[HeadTop] && bHave[Head] && bHave[Neck])
	{
		Where[HeadTop] = Where[Head] + (Where[Head] - Where[Neck]).GetSafeNormal() * 16.f;
		bHave[HeadTop] = true;
	}
	const FTransform ToSkin = Skin->GetComponentTransform();
	const FVector Push = Direction.GetSafeNormal();
	Strength = FMath::Clamp(Strength, 0.f, 2.f);

	FVector Added[RegionCount];
	float Nearness[RegionCount];
	for (int32 Region = 0; Region < RegionCount; ++Region)
	{
		Added[Region] = FVector::ZeroVector;
		Nearness[Region] = 0.f;
		const FRegionSpec& Spec = Regions[Region];
		if (!bHave[Spec.Pivot] || !bHave[Spec.SegmentFrom] || !bHave[Spec.SegmentTo])
		{
			continue;
		}
		const FVector OnPart = FMath::ClosestPointOnSegment(Contact, Where[Spec.SegmentFrom], Where[Spec.SegmentTo]);
		Nearness[Region] = FMath::Exp(-FVector::DistSquared(Contact, OnPart) / (Reach * Reach));
	}
	// A blow anywhere above the hips carries into the trunk; one on the legs only a little.
	if (bHave[Hips])
	{
		const bool bUpper = Contact.Z > Where[Hips].Z - 8.f;
		Nearness[Torso] = FMath::Max(Nearness[Torso], bUpper ? 0.6f : 0.2f);
	}

	// The spin each part gets: the lever from its pivot to the blow, crossed with the push.
	for (int32 Region = 0; Region <= LegR; ++Region)
	{
		const FRegionSpec& Spec = Regions[Region];
		if (Nearness[Region] < 0.01f)
		{
			continue;
		}
		FVector Lever = Contact - Where[Spec.Pivot];
		if (Lever.SizeSquared() < 100.f)
		{
			// Right on the pivot: lever toward the middle of the part, so it still turns.
			Lever = (Where[Spec.SegmentTo] - Where[Spec.SegmentFrom]) * 0.5f;
		}
		Added[Region] = FVector::CrossProduct(Lever.GetSafeNormal(), Push) * Spec.Kick * Nearness[Region] * Strength;
	}
	// Whiplash: the head and the arms stay behind as the trunk is knocked away, then catch up.
	Added[Head] -= Added[Torso] * 0.45f;
	Added[ArmL] -= Added[Torso] * 0.3f;
	Added[ArmR] -= Added[Torso] * 0.3f;
	// Knees buckle under a blow to the leg: the shin swings back under the thigh.
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const int32 Leg = Side == 0 ? LegL : LegR;
		const int32 Knee = Side == 0 ? KneeL : KneeR;
		const int32 KneeBone = Side == 0 ? LeftLeg : RightLeg;
		const int32 FootBone = Side == 0 ? LeftFoot : RightFoot;
		const int32 HipBone = Side == 0 ? LeftUpLeg : RightUpLeg;
		if (Nearness[Leg] < 0.05f || !bHave[KneeBone] || !bHave[FootBone] || !bHave[HipBone])
		{
			continue;
		}
		const FVector Shin = (Where[FootBone] - Where[KneeBone]).GetSafeNormal();
		const FVector Thigh = (Where[KneeBone] - Where[HipBone]).GetSafeNormal();
		// The way the knee points: the thigh and shin make a shallow V; with a straight leg, the body's forward.
		FVector KneeForward = (Thigh - Shin).GetSafeNormal();
		if (KneeForward.SizeSquared() < 0.5f || FVector::DotProduct(Thigh, Shin) > 0.985f)
		{
			KneeForward = Skin->GetRightVector(); // The skin's +Y is the body's forward (the mesh is turned -90).
		}
		// Turning the shin about Forward x Shin sends the foot backward: the knee bends.
		const FVector Hinge = FVector::CrossProduct(KneeForward, Shin).GetSafeNormal();
		const float Buckle = 14.f * Nearness[Leg] * Strength * (0.55f + 0.45f * FMath::Abs(FVector::DotProduct(Push, KneeForward)));
		Added[Knee] += Hinge * Buckle;
	}

	for (int32 Region = 0; Region < RegionCount; ++Region)
	{
		if (Added[Region].IsNearlyZero())
		{
			continue;
		}
		const FVector Local = ToSkin.InverseTransformVectorNoScale(Added[Region]);
		Spin[Region] += Local;
		Angle[Region] += Local * Regions[Region].Snap;
	}
	bActive = true;
}

void FDodgeHitReaction::Step(float DeltaSeconds)
{
	if (!bActive || DeltaSeconds <= 0.f)
	{
		return;
	}
	DeltaSeconds = FMath::Min(DeltaSeconds, 0.1f);
	const int32 Steps = FMath::Clamp(FMath::CeilToInt(DeltaSeconds * 240.f), 1, 24);
	const float Dt = DeltaSeconds / Steps;
	float Largest = 0.f;
	for (int32 Region = 0; Region < RegionCount; ++Region)
	{
		const FRegionSpec& Spec = Regions[Region];
		const float Omega = 2.f * PI * Spec.Frequency;
		const float Stiffness = Omega * Omega;
		const float Friction = 2.f * Spec.Damping * Omega;
		FVector& A = Angle[Region];
		FVector& W = Spin[Region];
		for (int32 Step = 0; Step < Steps; ++Step)
		{
			W += (-Stiffness * A - Friction * W) * Dt;
			A += W * Dt;
			const float Size = A.Size();
			if (Size > Spec.MaxRadians)
			{
				// At the limit: stop there, and lose the spin pushing further out.
				const FVector Axis = A / Size;
				A = Axis * Spec.MaxRadians;
				const float Out = FVector::DotProduct(W, Axis);
				if (Out > 0.f)
				{
					W -= Axis * Out * 1.6f;
				}
			}
		}
		if (A.ContainsNaN() || W.ContainsNaN())
		{
			A = FVector::ZeroVector;
			W = FVector::ZeroVector;
		}
		Largest = FMath::Max(Largest, FMath::Max(A.Size(), W.Size() * 0.05f));
	}
	if (Largest < 0.002f)
	{
		for (int32 Region = 0; Region < RegionCount; ++Region)
		{
			Angle[Region] = FVector::ZeroVector;
			Spin[Region] = FVector::ZeroVector;
		}
		bActive = false;
	}
}

void FDodgeHitReaction::GetBoneOffsets(TArray<FQuat>& OutOffsets) const
{
	OutOffsets.Init(FQuat::Identity, SlotCount);
	if (!bActive)
	{
		return;
	}
	for (int32 Region = 0; Region < RegionCount; ++Region)
	{
		const FRegionSpec& Spec = Regions[Region];
		const float Radians = Angle[Region].Size();
		if (Radians < 1.e-4f)
		{
			continue;
		}
		const FVector Axis = Angle[Region] / Radians;
		for (int32 Index = 0; Index < Spec.BoneCount; ++Index)
		{
			const FBoneWeight& Bone = Spec.Bones[Index];
			OutOffsets[Bone.Slot] = FQuat(Axis, Radians * Bone.Weight) * OutOffsets[Bone.Slot];
		}
	}
}

float FDodgeHitReaction::GetLargestAngleDegrees() const
{
	float Largest = 0.f;
	for (int32 Region = 0; Region < RegionCount; ++Region)
	{
		Largest = FMath::Max(Largest, Angle[Region].Size());
	}
	return FMath::RadiansToDegrees(Largest);
}

// ---- The node ----------------------------------------------------------------------------------

void FDodgeHitReactNode::Initialize_AnyThread(const FAnimationInitializeContext& Context)
{
	FAnimNode_Base::Initialize_AnyThread(Context);
	Source.Initialize(Context);
}

void FDodgeHitReactNode::CacheBones_AnyThread(const FAnimationCacheBonesContext& Context)
{
	Source.CacheBones(Context);
	CacheCompactBones(Context.AnimInstanceProxy->GetRequiredBones());
}

void FDodgeHitReactNode::CacheCompactBones(const FBoneContainer& RequiredBones)
{
	CompactBones.Reset();
	CachedNameCount = MeshBoneNames.Num();
	for (const FName& Name : MeshBoneNames)
	{
		FCompactPoseBoneIndex Compact(INDEX_NONE);
		if (!Name.IsNone())
		{
			const int32 MeshIndex = RequiredBones.GetPoseBoneIndexForBoneName(Name);
			if (MeshIndex != INDEX_NONE)
			{
				Compact = RequiredBones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex));
			}
		}
		CompactBones.Add(Compact);
	}
	bBonesCached = true;
}

void FDodgeHitReactNode::Update_AnyThread(const FAnimationUpdateContext& Context)
{
	Source.Update(Context);
}

void FDodgeHitReactNode::Evaluate_AnyThread(FPoseContext& Output)
{
	Source.Evaluate(Output);
	if (!bActive || Offsets.IsEmpty())
	{
		return;
	}
	FCompactPose& Pose = Output.Pose;
	const FBoneContainer& Bones = Pose.GetBoneContainer();
	if (!bBonesCached || CachedNameCount != MeshBoneNames.Num())
	{
		CacheCompactBones(Bones);
	}

	// Which compact bones turn, and by how much.
	TArray<FQuat, TInlineAllocator<160>> Extra;
	TArray<bool, TInlineAllocator<160>> HasExtra;
	Extra.Init(FQuat::Identity, Pose.GetNumBones());
	HasExtra.Init(false, Pose.GetNumBones());
	bool bAny = false;
	for (int32 Slot = 0; Slot < CompactBones.Num() && Slot < Offsets.Num(); ++Slot)
	{
		const FCompactPoseBoneIndex Bone = CompactBones[Slot];
		if (Bone.GetInt() == INDEX_NONE || Bone.GetInt() >= Pose.GetNumBones() || Offsets[Slot].Equals(FQuat::Identity, 1.e-5f))
		{
			continue;
		}
		Extra[Bone.GetInt()] = Offsets[Slot];
		HasExtra[Bone.GetInt()] = true;
		bAny = true;
	}
	if (!bAny)
	{
		return;
	}

	// Walk parents before children, keeping each bone's component-space rotation as changed so far. A bone to turn by
	// Q (component space) about its own joint gets the local rotation ParentCS^-1 * Q * ParentCS * Local.
	TArray<FQuat, TInlineAllocator<160>> ComponentRotation;
	ComponentRotation.SetNumUninitialized(Pose.GetNumBones());
	for (const FCompactPoseBoneIndex Bone : Pose.ForEachBoneIndex())
	{
		const FCompactPoseBoneIndex Parent = Bones.GetParentBoneIndex(Bone);
		const FQuat ParentRotation = Parent.GetInt() != INDEX_NONE ? ComponentRotation[Parent.GetInt()] : FQuat::Identity;
		FQuat Local = Pose[Bone].GetRotation();
		if (HasExtra[Bone.GetInt()])
		{
			Local = ParentRotation.Inverse() * Extra[Bone.GetInt()] * ParentRotation * Local;
			Local.Normalize();
			Pose[Bone].SetRotation(Local);
		}
		ComponentRotation[Bone.GetInt()] = ParentRotation * Local;
	}
}

void FDodgeHitReactNode::GatherDebugData(FNodeDebugData& DebugData)
{
	DebugData.AddDebugItem(FString::Printf(TEXT("DodgeHitReact (%s)"), bActive ? TEXT("active") : TEXT("at rest")));
	Source.GatherDebugData(DebugData);
}
