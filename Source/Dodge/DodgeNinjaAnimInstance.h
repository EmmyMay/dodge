#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimNode_SequencePlayer.h"
#include "Animation/AnimNodeSpaceConversions.h"
#include "AnimNodes/AnimNode_Slot.h"
#include "BoneControllers/AnimNode_ModifyBone.h"
#include "DodgeNinjaAnimInstance.generated.h"

/**
 * The ninja's little animation graph, built in code (no Blueprint):
 *   idle loop -> slot (the throw plays here, blended in and out) -> upper body turned toward the player -> output.
 * The turn is spread over the spine, neck and head, so the ninja's eyes follow James a moment before the body does.
 */
USTRUCT()
struct FDodgeNinjaProxy : public FAnimInstanceProxy
{
	GENERATED_BODY()

	FDodgeNinjaProxy() = default;
	explicit FDodgeNinjaProxy(UAnimInstance* Instance);

	FAnimNode_SequencePlayer Idle;
	FAnimNode_Slot Slot;
	FAnimNode_ConvertLocalToComponentSpace ToComponent;
	FAnimNode_ModifyBone Spine;
	FAnimNode_ModifyBone Neck;
	FAnimNode_ModifyBone Head;
	FAnimNode_ConvertComponentToLocalSpace ToLocal;

protected:
	virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override;
	virtual FAnimNode_Base* GetCustomRootNode() override { return &ToLocal; }
	virtual void GetCustomNodes(TArray<FAnimNode_Base*>& OutNodes) override;
};

UCLASS(Transient, NotBlueprintable)
class UDodgeNinjaAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	/** Degrees the upper body and head turn (about the vertical) on top of the body's own facing. */
	float LookYaw = 0.f;
	/** Degrees the upper body bends back (a flinch, a reel); negative hunches forward. */
	float BendBack = 0.f;

	/** The bones turned for the look, found on the mesh at start (Mixamo names vary between exports). */
	FName SpineBone;
	FName NeckBone;
	FName HeadBone;

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override;
};
