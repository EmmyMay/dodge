#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DodgeIcicle.generated.h"

class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class ADodgeCharacter;

/**
 * Level 2's hazard: an icicle breaking off the ice above and falling onto the arena.
 *
 * It is always telegraphed. From the moment it breaks (WarnSeconds before it lands, about 1 s) a bright ring on the
 * snow marks exactly where it will burst, and a dark shadow inside grows and deepens as it comes down; a creak and
 * a crack sound as it breaks, and a rush of air just before it lands. Anything of the player's body inside the ring
 * when it lands is hit (the same body test as the weapons: ADodgeCharacter::GetGapToSphere), as is anything right
 * under it on the way down (SweepHitsBody). Getting out of the ring just in time scores a dodge like a weapon does
 * (a perfect dodge within 45 cm of the ring's edge). Hits go through TryTakeHit, so god mode, the shield and the
 * moment of invulnerability after a hit all apply.
 */
UCLASS()
class DODGE_API ADodgeIcicle : public AActor
{
	GENERATED_BODY()

public:
	ADodgeIcicle();

	virtual void Tick(float DeltaSeconds) override;

	/** Falls to Target (a point on the floor) and bursts there WarnSeconds from now; the ring's radius is Radius. */
	void Setup(const FVector& Target, float WarnSeconds, float Radius = DefaultRadius);

	/** The radius of the ring (cm): what the burst reaches. */
	static constexpr float DefaultRadius = 85.f;
	/** How high above the floor it breaks off (out of the camera's view; the ring is the warning). */
	static constexpr float FallHeight = 1500.f;
	/** The falling icicle's own thickness for the hit test on the way down. */
	static constexpr float FallRadius = 20.f;

	/** Loads everything an icicle uses (meshes, materials, sounds) into Keep, so none of it loads mid-wave. */
	static void PreloadAssets(TArray<TObjectPtr<UObject>>& Keep);

	/** The closest the player's body is to the burst (cm, negative inside it). */
	static float GetGapToBurst(const ADodgeCharacter* Player, const FVector& Target, float Radius);

	// For the trailer autopilot (DodgeAutopilot.cpp): where it lands, how wide its ring is, and how long until it lands.
	const FVector& GetTarget() const { return Target; }
	float GetRingRadius() const { return Radius; }
	float GetSecondsToLand() const { return bLanded ? -1.f : Warn - Age; }

protected:
	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UStaticMeshComponent> Ice;

	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UStaticMeshComponent> Shadow;

	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UStaticMeshComponent> Ring;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ShadowMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> RingMaterial;

private:
	void Land();
	void Shatter(const FVector& At, bool bOnPlayer);
	FVector GetTip(float Through) const;
	FVector GetHitVelocity(const ADodgeCharacter* Player) const;

	FVector Target = FVector::ZeroVector;
	float Warn = 1.f;
	float Radius = DefaultRadius;
	float Age = 0.f;
	float Spin = 0.f;
	FRotator Lean = FRotator::ZeroRotator;
	FVector LastTip = FVector::ZeroVector;
	bool bLanded = false;
	bool bHitPlayer = false;
	/** Super Speed: it already fell through his afterimage (TOO FAST); it can no longer hit or score. */
	bool bOutran = false;
	bool bDodgeCamChecked = false;
	bool bWhooshed = false;
};
