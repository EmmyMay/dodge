#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNodeBase.h"

class USkeletalMeshComponent;

/**
 * The physical part of a hit: the struck part of James's body snaps away from the blow and springs back, on top of
 * whatever the hidden mannequin is playing (the stagger clip, the death fall, a shield flinch).
 *
 * It is a handful of damped angular springs (the trunk, the head, each arm, each thigh, each knee). A blow at a point
 * P travelling along D spins each spring by (P - pivot) x D, weighted by how near P is to that part: a hit on the
 * right shoulder twists the trunk and flings that arm, a chest hit bends the trunk back and whips the head, a shin
 * hit kicks the leg out and buckles the knee. The head and arms also lag the trunk a little (whiplash).
 *
 * Only the visible skin is bent; the hidden mannequin, whose bones the hit test uses, is untouched. Each spring is
 * clamped and always settles back to zero, so the body can never stay bent, vanish or explode.
 */
struct FDodgeHitReaction
{
	/** The parts that react. */
	enum ERegion : uint8 { Torso, Head, ArmL, ArmR, LegL, LegR, KneeL, KneeR, RegionCount };

	/** The bones the springs turn (logical Mixamo names, matched to the mesh's bones with or without "mixamorig:"). */
	static const TArray<FName>& GetBoneNames();

	/** Finds the mesh's own name for a logical bone ("Spine1" matches "mixamorig:Spine1"). NAME_None if absent. */
	static FName ResolveBone(const USkeletalMeshComponent* Mesh, FName Logical);

	/**
	 * A blow at Contact (world) travelling along Direction (world), Strength 1 for a normal hit. Skin is the visible
	 * mesh: its bones give the pivots, and its transform turns the spin into its own space.
	 */
	void AddImpulse(const USkeletalMeshComponent* Skin, const FVector& Contact, const FVector& Direction, float Strength);

	/** Steps the springs (game seconds; frozen while time is). */
	void Step(float DeltaSeconds);

	/** The rotation (component space) to add to each bone of GetBoneNames(), identity when at rest. */
	void GetBoneOffsets(TArray<FQuat>& OutOffsets) const;

	bool IsActive() const { return bActive; }

	/** Largest spring angle now (degrees), for the lab's log. */
	float GetLargestAngleDegrees() const;

private:
	FVector Angle[RegionCount];    // Axis * radians, the skin's component space.
	FVector Spin[RegionCount];     // Radians per second.
	bool bActive = false;
	bool bHasAngles = false;
	TMap<FName, FName> Resolved;   // Logical -> mesh bone names, filled on the first impulse.
	TWeakObjectPtr<const USkeletalMeshComponent> ResolvedFor;

public:
	FDodgeHitReaction()
	{
		for (int32 Index = 0; Index < RegionCount; ++Index)
		{
			Angle[Index] = FVector::ZeroVector;
			Spin[Index] = FVector::ZeroVector;
		}
	}
};

/**
 * The anim node that applies FDodgeHitReaction's offsets after the retarget: Source is evaluated, then each listed
 * bone is turned in component space (its children follow).
 */
struct FDodgeHitReactNode : public FAnimNode_Base
{
	FPoseLink Source;

	/** Set on the game thread each frame (FDodgeRetargetProxy::PreUpdate), one per FDodgeHitReaction::GetBoneNames(). */
	TArray<FQuat> Offsets;
	bool bActive = false;
	/** The mesh's bone names for GetBoneNames() (resolved on the game thread before the first evaluation). */
	TArray<FName> MeshBoneNames;

	virtual void Initialize_AnyThread(const FAnimationInitializeContext& Context) override;
	virtual void CacheBones_AnyThread(const FAnimationCacheBonesContext& Context) override;
	virtual void Update_AnyThread(const FAnimationUpdateContext& Context) override;
	virtual void Evaluate_AnyThread(FPoseContext& Output) override;
	virtual void GatherDebugData(FNodeDebugData& DebugData) override;

private:
	TArray<FCompactPoseBoneIndex> CompactBones;
	bool bBonesCached = false;
	int32 CachedNameCount = 0;
	void CacheCompactBones(const FBoneContainer& RequiredBones);
};
