#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DodgeProjectile.generated.h"

class USceneComponent;
class USphereComponent;
class UStaticMeshComponent;
class UProjectileMovementComponent;
class UStaticMesh;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UDodgeTrailComponent;
class ADodgeLauncher;

namespace DodgeArena
{
	// Height of the top of the arena floor. Everything is placed relative to it.
	constexpr float FloorTopZ = 5.f;
	// Distance from the centre to the inside of each wall (ADodgeGameMode::ArenaHalfSize's default).
	constexpr float HalfSize = 1400.f;
}

/** The ninja weapons the throwers use. Each one asks for a different dodge. */
UENUM(BlueprintType)
enum class EDodgeProjectileType : uint8
{
	Shuriken, // Gold star at chest height: step aside, or slide or roll under it.
	Kunai,    // Red knife at head height, the fastest: slide or roll under it.
	Skimmer,  // Blue star skimming the floor: jump or flip over it.
	Fuma      // Giant orange star, slow: flip over it or roll out of its path.
};

UCLASS()
class DODGE_API ADodgeProjectile : public AActor
{
	GENERATED_BODY()

public:
	ADodgeProjectile();

	virtual void Tick(float DeltaSeconds) override;

	/** Sets the projectile's look and size for its type, and sends it flying. */
	void Launch(EDodgeProjectileType InType, const FVector& InVelocity);

	static float GetRadius(EDodgeProjectileType Type);
	static float GetBaseSpeed(EDodgeProjectileType Type);
	static float GetFlightHeight(EDodgeProjectileType Type);
	static FLinearColor GetColor(EDodgeProjectileType Type);

	EDodgeProjectileType GetType() const { return Type; }
	/** Still flying towards the player (not yet past them, not stopped by a wall, not kicked back). */
	bool IsIncoming() const { return !bSpent && !bPassed && !bReturned; }

	/** The ninja who threw it: a kicked-back weapon flies home to them. */
	void SetThrower(ADodgeLauncher* InThrower);
	ADodgeLauncher* GetThrower() const;
	/** Kicked back by the player: on its way home, harmless to the player. */
	bool IsReturned() const { return bReturned; }

	/**
	 * Kick-back: turns the weapon round, faster, at the ninja who threw it. Style: the hero who sent it (EDodgeHero, its
	 * look: James's ember, Kaede's cold steel, Tsuki's foxfire); -1 is the hero being played.
	 */
	void KickBack(int32 Style = -1);
	/** The colours of a weapon sent home by this hero (EDodgeHero): the glow, and the brighter thread through it. */
	static void GetReturnColors(int32 Style, FLinearColor& OutMain, FLinearColor& OutBright);

	/**
	 * Still Water: the weapon stops dead in the air (its flight, spin and streak held, its lifespan paused), its edge
	 * frosted, until thawed; then it flies on along its path at its old speed. It still hits James if he walks into it.
	 */
	void SetFrozen(bool bFreeze);
	bool IsFrozen() const { return bFrozen; }
	/** While frozen: the flight it will go on with. */
	FVector GetFrozenVelocity() const { return FrozenVelocity; }
	/** Thunder Clap: bursts apart in its own colour and a storm-blue spark, and is gone. */
	void Shatter(const FLinearColor& Accent);

	/** A dodge closer than this (in cm, surface to surface) scores style points. */
	static constexpr float NearMissGap = 130.f;
	/** A predicted pass this close to the body (cm) while mid-move starts bullet time. */
	static constexpr float BulletTimeGap = 55.f;

protected:
	virtual void BeginPlay() override;
	/** Leaves the game mode's list of weapons (it joins in BeginPlay). */
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION()
	void OnOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<USphereComponent> Collision;

	/** Parent of all the visible parts. Spins for the star weapons. */
	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<USceneComponent> Visual;

	// The weapon model in three parts, each with its own material: the steel body, the polished bevel that carries
	// the weapon's colour, and the cord wrap or hub. The meshes are swapped for each weapon type at launch.
	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UStaticMeshComponent> SteelPart;

	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UStaticMeshComponent> EdgePart;

	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UStaticMeshComponent> WrapPart;

	/**
	 * Readability: each part's silhouette drawn twice more around it (inverted hulls: the same mesh a little larger,
	 * back faces only, so they show only outside the weapon's own outline). A thin near-black line hugs the weapon
	 * (it reads on bright snow) and a band of its danger colour glows outside that (it reads on dark stone), so every
	 * weapon is outlined the same way on both levels. The colour brightens as it nears the player.
	 */
	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TArray<TObjectPtr<UStaticMeshComponent>> InkShells;

	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TArray<TObjectPtr<UStaticMeshComponent>> RimShells;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> RimMaterials;

	/** Meshes from Tools/make_weapons.py: [type * 3 + part], parts in the order steel, edge, wrap. */
	UPROPERTY()
	TArray<TObjectPtr<UStaticMesh>> WeaponMeshes;

	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UProjectileMovementComponent> Movement;

	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UDodgeTrailComponent> Trail;

	/** Kicked back: a soft ember light round the weapon on its way home. Hidden until then. */
	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UStaticMeshComponent> ReturnGlow;

private:
	UStaticMeshComponent* MakePart(FName Name, UStaticMesh* Mesh, UMaterialInterface* Material);
	/** An outline hull (see InkShells), hidden until Launch gives it a mesh. */
	UStaticMeshComponent* MakeShell(FName Name);
	/** Sizes, paints and shows the outline hulls for this weapon type. */
	void SetupOutline();
	/** The danger rim's colour and brightness (it brightens near the player; a returned weapon's rim is ember). */
	void SetRim(const FLinearColor& Color, float Glow);
	/** Each frame: the rim brightens as the weapon nears the player, so it is the most striking thing round him. */
	void UpdateRim();
	FLinearColor RimColor = FLinearColor::White;
	float RimBaseGlow = 1.f;
	float RimShownGlow = -1.f;
	void Paint(UStaticMeshComponent* Part, const FLinearColor& Color, float Glow, float Metallic, float Roughness);
	void TrackNearMiss();
	/** Kick-back is ready and this weapon is about to hit: kick it home. Returns true if it was kicked. */
	bool TryKickBack();
	/** On its way home: steer at the thrower, and stun them when it gets there. */
	void UpdateReturn(float DeltaSeconds);
	/** Where on the thrower a returned weapon strikes (the chest). */
	FVector GetReturnTarget() const;

	EDodgeProjectileType Type = EDodgeProjectileType::Shuriken;
	float SpinDegreesPerSecond = 0.f;
	float RollDegreesPerSecond = 0.f;
	bool bSpent = false;
	/** Where it was last frame: hits test the whole path flown since, against the player's limbs. */
	FVector LastBodyTestLocation = FVector::ZeroVector;
	bool bHasLastBodyTest = false;
	bool bLoggedBodyContact = false;
	/** Super Speed: it went through his afterimage (ADodgeCharacter::TryOutrunHit) and flies on, never to hit him now. */
	bool bOutran = false;
	/** Hits the player's body (not his capsule) somewhere between last frame and now. */
	bool TryHitPlayerBody();

	// Near-miss tracking: the closest the projectile came, and whether the player was mid-move then.
	float BestGap = TNumericLimits<float>::Max();
	FVector LastGapLocation = FVector::ZeroVector;
	bool bHasGapLocation = false;
	bool bAcrobaticAtBest = false;
	bool bPassed = false;
	bool bDodgeCamChecked = false;

	// Still Water: frozen in the air, the flight it will go on with, and the lifespan it had left.
	bool bFrozen = false;
	FVector FrozenVelocity = FVector::ZeroVector;
	float FrozenLifeSpan = 0.f;
	FLinearColor FrozenEdgeColor = FLinearColor::White;

	TWeakObjectPtr<ADodgeLauncher> Thrower;
	bool bReturned = false;
	/** Who sent it home (EDodgeHero), for its colours. */
	int32 ReturnStyle = 0;
	float ReturnSpeed = 0.f;
	float EmberCountdown = 0.f;
};
