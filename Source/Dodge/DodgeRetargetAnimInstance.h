#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "AnimNodes/AnimNode_RetargetPoseFromMesh.h"
#include "DodgeHitReaction.h"
#include "DodgeRetargetAnimInstance.generated.h"

class UIKRetargeter;

/**
 * Runs one Retarget Pose From Mesh node, which copies the parent mesh's pose through an IK Retargeter, and on top of
 * it the hit reaction (FDodgeHitReactNode): the struck body part springing away from a blow.
 */
USTRUCT()
struct FDodgeRetargetProxy : public FAnimInstanceProxy
{
	GENERATED_BODY()

	FDodgeRetargetProxy() = default;
	explicit FDodgeRetargetProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}

	FAnimNode_RetargetPoseFromMesh Node;
	FDodgeHitReactNode HitNode;
	FDodgeHitReaction Reaction;

protected:
	virtual void Initialize(UAnimInstance* InAnimInstance) override;
	virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override;
	virtual FAnimNode_Base* GetCustomRootNode() override { return &HitNode; }
	virtual void GetCustomNodes(TArray<FAnimNode_Base*>& OutNodes) override
	{
		OutNodes.Add(&HitNode);
		OutNodes.Add(&Node);
	}
};

/**
 * The anim instance of the player's visible body (a Mixamo character). The game animates an invisible UE5 mannequin,
 * this mesh's attach parent, and this instance retargets that pose onto the character every frame.
 */
UCLASS(Transient, NotBlueprintable)
class UDodgeRetargetAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	/** The retargeter from the mannequin to the character (made by Tools/import_player.py). */
	UPROPERTY(Transient)
	TObjectPtr<UIKRetargeter> Retargeter;

	/**
	 * A blow to the visible body: at Contact (world), travelling along Direction, Strength 1 for a normal hit
	 * (more for the fatal one, less for a shield flinch). See FDodgeHitReaction.
	 */
	void AddHitImpulse(const FVector& Contact, const FVector& Direction, float Strength);
	/** Largest bend of the hit reaction now, in degrees (0 at rest). */
	float GetHitReactionDegrees();

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override;
	virtual void NativeInitializeAnimation() override;
};
