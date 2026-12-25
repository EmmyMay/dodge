#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DodgePickup.generated.h"

class UMaterialInstanceDynamic;
class UPointLightComponent;
class UStaticMeshComponent;

/** What a power-up does when the player reaches it. */
UENUM(BlueprintType)
enum class EDodgePower : uint8
{
	Shield, // A bubble that stops the next hit (for 12 s).
	Life,   // One life back.
	Focus,  // Focus full, and free for 6 s: slow time without using the meter.
	Smoke,  // A smoke bomb on every ninja: nobody throws for 4 s.
	Gold,   // Double style points for 10 s.
	KickBack, // 3 kicks for 15 s: a weapon about to hit is kicked back at its thrower, who is stunned for 6 s.
	ShadowClone, // For 10 s every move leaves a smoky double of James; about half the throws go at a double instead.
	SuperSpeed, // For 8 s James runs, dodges and flips much faster; moving fast, weapons pass through his afterimage (TOO FAST).
	StillWater, // For 3 s every weapon in the air hangs frozen in a ring of frost and the ninjas stop mid-throw.
	ThunderClap, // A stored charge: the Thunder button (touchpad / G) shatters every weapon near him and staggers the ninjas.
	CloudStep, // For 12 s he can jump again in mid-air off a puff of cloud, once per jump.
	IceSkates, // Level 2 only: for 10 s he skates, 1.6x his run with long carving turns; moves on the ice score ON ICE / CARVE.
	Count UMETA(Hidden)
};

/**
 * A power-up waiting on the arena floor: a precious little object in its colour (a shield, a heart, an hourglass,
 * a bomb, a coin, a boot) that bobs and turns inside a soft bubble of light, ringed by two orbits, over a pool of
 * light on the floor, with a pillar of light and rising motes so it can be seen from anywhere. It lands with a
 * flash of light from the sky. The player collects it by running (or rolling, sliding, flipping) through it.
 * It lasts LifeSeconds, flickers before it goes, and fades away in a puff of motes.
 */
UCLASS()
class DODGE_API ADodgePickup : public AActor
{
	GENERATED_BODY()

public:
	ADodgePickup();

	virtual void Tick(float DeltaSeconds) override;
	/** Joins and leaves the game mode's list of power-ups (what the HUD's arrows and labels read). */
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	void Setup(EDodgePower InPower, float InLifeSeconds);
	EDodgePower GetPower() const { return Power; }
	/** 0 to 1: how much of its time is left. */
	float GetTimeLeftFraction() const { return LifeSeconds > 0.f ? FMath::Clamp(1.f - Age / LifeSeconds, 0.f, 1.f) : 0.f; }

	static FLinearColor GetColor(EDodgePower InPower);
	/** As shown on screen, for example "SHIELD". */
	static const TCHAR* GetName(EDodgePower InPower);
	/** What it does, in a few words, for the HUD. */
	static const TCHAR* GetDescription(EDodgePower InPower);
	/** The model at its heart (in /Game/Dodge/Weapons, from Tools/make_weapons.py), and the scale it is drawn at. */
	static const TCHAR* GetCoreMeshName(EDodgePower InPower, float& OutScale);
	/** Loads every power-up's models into Keep (held by the game mode), so none loads mid-round. */
	static void PreloadAssets(TArray<TObjectPtr<UObject>>& Keep);
	static constexpr const TCHAR* CloneFigureMeshPath = TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple");
	static constexpr const TCHAR* CloneFigurePosePath = TEXT("/Game/Dodge/Animations/A_Dodge_Cartwheel.A_Dodge_Cartwheel");

protected:
	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UStaticMeshComponent> Core;

	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UStaticMeshComponent> Halo;

	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UStaticMeshComponent> Beam;

	// Two thin rings orbiting the orb on tilted axes.
	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UStaticMeshComponent> RingA;

	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UStaticMeshComponent> RingB;

	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UPointLightComponent> Light;

	// Soft light behind the core, a thin bright core to the beam, a pool and a ring of light on the floor, motes
	// rising up the beam, and (on the smoke bomb) a fizzing fuse.
	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UStaticMeshComponent> InnerGlow;

	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UStaticMeshComponent> BeamCore;

	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UStaticMeshComponent> GroundGlow;

	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UStaticMeshComponent> GroundRing;

	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TArray<TObjectPtr<UStaticMeshComponent>> Sparkles;

	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UStaticMeshComponent> Fuse;

	/** Shadow Clone: a little ink-black figure of James frozen mid-cartwheel, in place of the core. */
	UPROPERTY(Transient)
	TObjectPtr<class USkeletalMeshComponent> Figure;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> SparkleMaterials;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> GroundRingMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> InnerGlowMaterial;

	float CoreScale = 0.42f;
	float FuseCountdown = 0.f;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CoreMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> HaloMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BeamMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BeamCoreMaterial;

	/** How close (cm, from the orb to the player's middle, flat) counts as reaching it. */
	UPROPERTY(EditAnywhere, Category = "Dodge")
	float CollectRadius = 120.f;

private:
	void Collect();
	/** Shadow Clone only: builds the little shadow figure that stands in for the core. */
	void SetupCloneFigure();

	EDodgePower Power = EDodgePower::Shield;
	float LifeSeconds = 9.f;
	float Age = 0.f;
	bool bCollected = false;
};
