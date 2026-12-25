#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DodgeShadowClone.generated.h"

class UMaterialInstanceDynamic;
class UPoseableMeshComponent;
class USkeletalMeshComponent;

/**
 * The Shadow Clone power-up's decoy: a smoky double of James, frozen in the pose he was in as a move began. Dark and
 * see-through, with a pale violet rim that flickers; wisps of smoke curl off it. The ninjas throw at it about half the
 * time (ADodgeGameMode::PickDecoyTarget). A weapon passing through it, or its time running out, bursts it into dark
 * smoke with a soft whoosh. Made and kept by the game mode (at most three at once).
 */
UCLASS()
class DODGE_API ADodgeShadowClone : public AActor
{
	GENERATED_BODY()

public:
	ADodgeShadowClone();

	virtual void Tick(float DeltaSeconds) override;

	/** Copies Source's pose and place. AimPoint: where weapons should fly (the body's middle). Life in game seconds. */
	void Setup(USkeletalMeshComponent* Source, const FVector& InAimPoint, float InLifeSeconds);
	const FVector& GetAimPoint() const { return AimPoint; }
	/** Its body as a line from the feet to the head (for weapons passing through it). */
	void GetBodyLine(FVector& OutBottom, FVector& OutTop) const;
	/** Bursts into smoke. bStruck: a weapon went through it (a bigger burst). */
	void Pop(bool bStruck);
	bool IsPopped() const { return bPopped; }
	/** Other colours than the clone's smoke (Tsuki's foxfire after-image): the body, its rim and the smoke off it. */
	void SetColors(const FLinearColor& Ink, const FLinearColor& Rim, const FLinearColor& SmokeTint);
	float GetAge() const { return Age; }

private:
	UPROPERTY()
	TObjectPtr<UPoseableMeshComponent> Body;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BodyMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> RimMaterial;

	FLinearColor InkColor = FLinearColor(0.018f, 0.012f, 0.04f);
	FLinearColor RimColor = FLinearColor(0.6f, 0.55f, 1.f);
	FLinearColor SmokeColor = FLinearColor(0.07f, 0.06f, 0.11f);
	FVector AimPoint = FVector::ZeroVector;
	FVector Feet = FVector::ZeroVector;
	float LifeSeconds = 3.f;
	float Age = 0.f;
	float WispCountdown = 0.f;
	float Seed = 0.f;
	bool bPopped = false;
};
