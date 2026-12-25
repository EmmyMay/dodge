#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DodgeProjectile.h"
#include "DodgeLauncher.generated.h"

class UAnimationAsset;
class UMaterialInstanceDynamic;
class USkeletalMeshComponent;
class UStaticMeshComponent;

/**
 * A ninja thrower on a pedestal at the edge of the arena. It always faces the player. When told
 * to throw, its pedestal glows in the colour of the weapon coming (the warning), it winds up,
 * and it throws where the player is heading.
 */
UCLASS()
class DODGE_API ADodgeLauncher : public AActor
{
	GENERATED_BODY()

public:
	ADodgeLauncher();

	virtual void Tick(float DeltaSeconds) override;

	/** Starts the warning glow, then throws a weapon of this type after WindUpSeconds. */
	void ChargeShot(EDodgeProjectileType InType, float InSpeedMultiplier, float WindUpSeconds);

	bool IsCharging() const { return bCharging; }

	/** Smoke bomb: drops any throw it was readying and does not throw for Seconds (game time). */
	void Stun(float Seconds);
	bool IsStunned() const;
	EDodgeProjectileType GetPendingType() const { return PendingType; }

	/**
	 * Kick-back: struck by its own weapon, sent home by the player. The ninja reels back, is stunned for Seconds
	 * (see Stun), and small glints circle its head until it comes round.
	 */
	void KnockOut(float Seconds, const FVector& HitLocation, const FVector& HitDirection);
	/**
	 * Thunder Clap: rocked by the shockwave from the direction of From. The ninja reels back (no clang: nothing struck
	 * it) and drops any throw it was readying for Seconds, dazed.
	 */
	void Stagger(float Seconds, const FVector& From);
	/**
	 * Still Water: the ninja stops mid-move (its throw held, its clock paused), until thawed; then it carries on, and
	 * any stun or daze it had left lasts as long as it would have.
	 */
	void SetFrozen(bool bFreeze);
	bool IsFrozen() const { return bFrozen; }
	/** Seconds left of a knock-out (0 if not knocked out; a smoke-bomb stun does not count). */
	float GetKnockOutRemaining() const;
	/** Where a weapon sent back at the ninja strikes: the chest. */
	FVector GetChestLocation() const;

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UStaticMeshComponent> Pedestal;

	/** A red lacquer plate on top of the stone, and between them a band that glows in the weapon's colour. */
	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UStaticMeshComponent> PedestalTop;

	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UStaticMeshComponent> PedestalBand;

	/**
	 * The pedestal as seen: the level's carved model (DodgeArenaLook::PedestalMesh), no collision. When it loads, the
	 * block pedestal above is hidden but keeps its collision (the same size and height as ever) and the model's
	 * "Band" slot becomes the warning band.
	 */
	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UStaticMeshComponent> PedestalModel;

	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<USkeletalMeshComponent> Ninja;

	UPROPERTY(EditAnywhere, Category = "Dodge")
	TObjectPtr<UAnimationAsset> IdleAnimation;

	UPROPERTY(EditAnywhere, Category = "Dodge")
	TObjectPtr<UAnimationAsset> ThrowAnimation;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> PedestalMaterial;

	/** The knock-out: tiny star glints circling over the head, on a faint ember orbit. Hidden until needed. */
	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TArray<TObjectPtr<UStaticMeshComponent>> DazeGlints;

	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UStaticMeshComponent> DazeOrbit;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> DazeMaterials;

	/** How far ahead of a moving player to aim: 0 is where they are, 1 is a perfect lead. */
	UPROPERTY(EditAnywhere, Category = "Dodge")
	float MaxLead = 0.85f;

	/** When the weapon leaves the hand in the throw animation, in seconds from its start (Mixamo "Throw": 0.85). */
	UPROPERTY(EditAnywhere, Category = "Dodge")
	float ThrowAnimationLead = 0.85f;

	/** How long after the release the follow-through plays before the ninja settles back into its stance. */
	UPROPERTY(EditAnywhere, Category = "Dodge")
	float FollowThroughSeconds = 0.75f;

private:
	/** Plays the throw from StartAt seconds in, so a short wind-up still lines the release up with Fire. */
	void StartThrowAnimation(float StartAt = 0.f);
	void Fire();
	void ReturnToIdle();
	/** The knock-out's reel, sway and circling glints; puts everything back when it ends. */
	void UpdateKnockOut(float DeltaSeconds);
	/** Turns the body after the player, the head ahead of it, and the flinch and hunch when stunned. */
	void UpdateLook(float DeltaSeconds);
	float LookYaw = 0.f;
	float LookSeed = 0.f;
	float Flinch = 0.f;
	float FlinchVelocity = 0.f;
	float Bend = 0.f;
	/** This thrower's rank (DodgeArenaLook): its stance (degrees the chest leans back) and its idle's tempo. */
	float Posture = 0.f;
	float IdleRate = 1.f;
	/** Dresses the pedestal and the ninja for the level and the thrower's place on the ring. */
	void ApplyLook();

	bool bFrozen = false;
	float FrozenAtTime = 0.f;
	FTimerHandle FireTimer;
	FTimerHandle AnimationTimer;
	bool bCharging = false;
	/** World time until which the ninja is blinded by smoke. */
	float StunnedUntil = -1.f;
	/** World time until which the ninja is knocked out by a returned weapon, and seconds since it was struck. */
	float KnockedOutUntil = -1.f;
	float KnockOutAge = 0.f;
	bool bKnockOutShown = false;
	float ChargeTime = 0.f;
	EDodgeProjectileType PendingType = EDodgeProjectileType::Shuriken;
	float PendingSpeedMultiplier = 1.f;
};
