#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ProceduralMeshComponent.h"
#include "Subsystems/WorldSubsystem.h"
#include "DodgeFX.generated.h"

class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * Dodge's effects, all built from the engine's basic shapes and three materials made by
 * Tools/make_materials.py, so there are no particle assets to author.
 *
 * Effects run in game time: Focus slows them with the world, and hit-stop freezes them mid-burst.
 */
namespace DodgeFX
{
	/** Lit surface with Color, Roughness, Metallic and Glow parameters. Falls back to the engine's shape material. */
	UMaterialInterface* SurfaceMaterial();
	/** Unlit additive glow: Color, Glow, Fade. */
	UMaterialInterface* AdditiveMaterial();
	/** Unlit translucent: Color, Opacity. */
	UMaterialInterface* SoftMaterial();
	/** Unlit additive energy shell that glows at its rim: Color, Glow, Fade, RimPower, Core. Falls back to additive. */
	UMaterialInterface* EnergyMaterial();
	/**
	 * Unlit additive soft light (Tools/make_fx_materials.py): Color, Glow, Fade, Softness (how quickly it falls off
	 * towards the silhouette), WhiteCore (0 to 1: how white-hot the middle runs), Radial (1: falls off from the
	 * object's centre instead, for flat discs of light on the floor), FadeDistance (soft where it meets geometry).
	 * Falls back to the additive material.
	 */
	UMaterialInterface* GlowMaterial();
	/** Additive rim overlay for the player's mesh while a power is active (Color, Glow, Fade, RimPower, Core,
	 *  MaskTopZ, MaskSoft, BandScale, BandSpeed, BandAmount). Falls back to the energy material. */
	UMaterialInterface* AuraMaterial();
	/** Unlit translucent soft puffs: Color, Opacity, Softness, FadeDistance. Falls back to the soft material. */
	UMaterialInterface* SmokeMaterial();
	/** Unlit translucent body for the Shadow Clone's decoys, usable on skinned meshes (Tools/make_clone_material.py):
	 *  Color, Opacity, Softness, Edge (how see-through the silhouette is). Falls back to the smoke material. */
	UMaterialInterface* CloneMaterial();
	/** A mesh made by Tools/make_weapons.py, by name (for example FX_Torus). */
	UStaticMesh* WeaponMesh(const TCHAR* Name);
	/** A smooth ring, radius 50 in the XY plane (FX_GlowRing, or FX_Torus if it is missing). */
	UStaticMesh* GlowRingMesh();

	UStaticMesh* SphereMesh();
	UStaticMesh* CubeMesh();
	UStaticMesh* CylinderMesh();

	/** Hot streaks flying out around Normal (zero: in every direction), falling as they cool. */
	void Sparks(const UObject* WorldContext, const FVector& At, const FVector& Normal, const FLinearColor& Color,
		int32 Count, float Speed, float Size = 1.f);
	/** Puffs of floor dust that spread, rise a little and fade. Direction biases them (zero: a ring). */
	void Dust(const UObject* WorldContext, const FVector& At, int32 Count, float Spread, float Size = 1.f,
		const FVector& Direction = FVector::ZeroVector);
	/**
	 * Snow thrown up by a skid, a slide or a landing on level 2 (or ice chips off the skates' blades): soft powder that
	 * billows and settles, and a fan of glittering flakes arcing out along Direction and falling. Strength 0..1.5;
	 * Chips 0 (all powder) to 1 (mostly glittering ice).
	 */
	void SnowSpray(const UObject* WorldContext, const FVector& At, const FVector& Direction, float Strength, float Chips = 0.f);
	/** A quick soft ball of light, white-hot in the middle, that swells and fades. */
	void Flash(const UObject* WorldContext, const FVector& At, const FLinearColor& Color, float Size, float Life = 0.18f);
	/** A soft ring of light on the floor that spreads out (a shockwave on the floor; see Shockwave). */
	void Ring(const UObject* WorldContext, const FVector& At, const FLinearColor& Color, float Size, float Life = 0.35f);
	/**
	 * A soft ring of light that spreads from At out to Radius (cm) while it fades, lying across Normal
	 * (FVector::UpVector: flat on the floor). Sharpness 1 is a soft band, 4 a fine bright line.
	 */
	void Shockwave(const UObject* WorldContext, const FVector& At, const FVector& Normal, const FLinearColor& Color,
		float Radius, float Life = 0.4f, float Sharpness = 2.5f, float Brightness = 1.f);
	/** Tiny soft lights that drift up from around At (within Spread cm), sway, and twinkle out. */
	void Motes(const UObject* WorldContext, const FVector& At, const FLinearColor& Color, int32 Count, float Spread,
		float Rise = 90.f, float Size = 1.f, float Life = 0.8f);
	/** Motes burst out of From, then rush into Target (offset by TargetOffset) and vanish into it. */
	void Gather(const UObject* WorldContext, const FVector& From, USceneComponent* Target, const FVector& TargetOffset,
		const FLinearColor& Color, int32 Count, float Size = 1.f);
	/** A brief point light, fading out over Life (for the biggest moments only). Low specular, so the floor doesn't glare. */
	void LightFlash(const UObject* WorldContext, const FVector& At, const FLinearColor& Color, float Candelas, float Radius, float Life);
	/** Soft translucent puffs that billow out around At and linger for Life seconds before thinning away. */
	void Smoke(const UObject* WorldContext, const FVector& At, int32 Count, float Spread, float Size, float Life,
		const FLinearColor& Color = FLinearColor(0.22f, 0.22f, 0.25f), float Opacity = 0.55f);

	/**
	 * The threat always reads first. How strongly an effect at At (about Radius cm round) may draw: 1 in the clear,
	 * down to about 0.2 where, seen from the camera, it would sit over (or right around) an incoming weapon or a
	 * falling icicle's ring. Every burst piece is faded by this each frame; other effects can ask too.
	 */
	float ThreatClearance(const UObject* WorldContext, const FVector& At, float Radius);
	/** 0 to 1: how close the nearest incoming threat is to the player (1: one is about to pass him). Effects on him
	 *  (afterimages, auras, orbiting orbs) dim by it, so the blade near him is the brightest thing there. */
	float ThreatNearPlayer(const UObject* WorldContext);
}

/**
 * One burst of short-lived pieces. When the last piece fades it goes back to its world's UDodgeFXPool (no actor is
 * destroyed), and its pieces' meshes and materials go back as each one fades. Get one with ADodgeBurst::Acquire
 * (a plain SpawnActor<ADodgeBurst> still works, and joins the pool when it is done).
 */
UCLASS()
class DODGE_API ADodgeBurst : public AActor
{
	GENERATED_BODY()

public:
	ADodgeBurst();
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** A burst at At, ready for pieces: a pooled one if there is one free, else a new one. Null without a world. */
	static ADodgeBurst* Acquire(const UObject* WorldContext, const FVector& At);

	struct FPiece
	{
		UStaticMeshComponent* Mesh = nullptr;
		UMaterialInstanceDynamic* Material = nullptr;
		/** The material the piece's instance was made from (which of the pool's free lists it goes back to). */
		UMaterialInterface* ParentMaterial = nullptr;
		FVector Location = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		FVector StartScale = FVector::OneVector;
		FVector EndScale = FVector::OneVector;
		FRotator Rotation = FRotator::ZeroRotator;
		float Gravity = 0.f;
		/** Fraction of speed lost per second. */
		float Drag = 0.f;
		float Age = 0.f;
		float Life = 0.3f;
		/** Material scalar that fades to zero ("Fade" for glow, "Opacity" for dust), and its start value. */
		FName FadeParameter;
		float StartFade = 1.f;
		/** Point the piece along its velocity, stretched by speed (for sparks). */
		bool bStretch = false;
		/** Pulled into this component (plus HomeOffset); it vanishes when it arrives. HomeAccel: how hard (1/s). */
		TWeakObjectPtr<USceneComponent> Home;
		FVector HomeOffset = FVector::ZeroVector;
		float HomeAccel = 0.f;
		/** Scale eases out (quick at first, slow at the end), for shockwaves. */
		bool bEaseOut = false;
		/** Sideways sway (cm/s) and its phase, for drifting motes. */
		float Wobble = 0.f;
		float Phase = 0.f;
		/** Fraction of its life it takes to fade in, and the fraction it holds full before fading out. */
		float FadeIn = 0.f;
		float Hold = 0.f;
		/** Yaw spin, degrees per second. */
		float Spin = 0.f;
	};

	/** Adds a piece. Returns it so the caller can tweak it. */
	FPiece& AddPiece(UStaticMesh* Mesh, UMaterialInterface* Material, const FLinearColor& Color, const FVector& Location,
		const FVector& Velocity, float Life);
	/** Adds a soft glowing piece (the glow material), fading by "Fade". */
	FPiece& AddGlow(UStaticMesh* Mesh, const FLinearColor& Color, const FVector& Location, const FVector& Velocity, float Life,
		float Glow, float Softness, float WhiteCore = 0.f);
	/** A point light at the burst's location that fades out over Life. */
	void AddLight(const FLinearColor& Color, float Candelas, float Radius, float Life);

private:
	friend class UDodgeFXPool;

	void UpdatePiece(FPiece& Piece);
	/** Hands a finished piece's mesh and material back to the pool. */
	void ReleasePiece(FPiece& Piece);
	/** Every piece has faded: back to the pool (or destroyed if there is none). */
	void Finish();
	/** Clears it for reuse: pieces released, light off, tick off. */
	void ResetForPool();

	UPROPERTY()
	TObjectPtr<class UPointLightComponent> Light;
	float LightCandelas = 0.f;
	float LightLife = 0.f;
	float LightAge = 0.f;

	/** The meshes of the pieces still alive (the pool owns them; this keeps the in-use ones referenced). */
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> PieceMeshes;

	TArray<FPiece> Pieces;
	bool bInPool = false;
};

/** The pool's free piece meshes made with one material, and their material instances (same order). */
USTRUCT()
struct FDodgeFXFreeList
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> Meshes;

	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Materials;
};

/**
 * Per-world pool behind DodgeFX: finished bursts and their pieces' mesh components (each with its own material
 * instance, keyed by the material it was made from) are kept hidden and reused, so the frequent effects (embers,
 * dust, sparks, wisps, motes) and the big moments (the victory, icicle shatters) spawn no actors or components once
 * the pool is warm. The meshes belong to one hidden host actor and use absolute transforms, so any burst can drive
 * them. A reused material instance has its parameters cleared back to the material's defaults first, so an effect
 * looks exactly as it would with a fresh one. Warmed at the start of play with enough for the victory.
 */
UCLASS()
class DODGE_API UDodgeFXPool : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UDodgeFXPool* Get(const UObject* WorldContext);

	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	/** A burst at At (pooled or new). */
	ADodgeBurst* AcquireBurst(const FVector& At);
	/** A burst whose pieces have all faded. */
	void ReleaseBurst(ADodgeBurst* Burst);

	/** A visible piece mesh showing Mesh, with a fresh-looking instance of Material in OutMaterial (null if Material is). */
	UStaticMeshComponent* AcquireMesh(UStaticMesh* Mesh, UMaterialInterface* Material, UMaterialInstanceDynamic*& OutMaterial);
	/** Hides a piece mesh and keeps it for reuse. */
	void ReleaseMesh(UStaticMeshComponent* Mesh, UMaterialInstanceDynamic* Material, UMaterialInterface* Parent);

	/** See DodgeFX::ThreatClearance and DodgeFX::ThreatNearPlayer. */
	float GetThreatClearance(const FVector& At, float Radius);
	float GetThreatNearPlayer();
	/** True when there is no threat in flight (nothing to keep clear of). */
	bool HasNoThreats();

	/** For checking it works: how many piece meshes and bursts it has made, and how many are free now. */
	int32 GetMeshesMade() const { return MeshesMade; }
	int32 GetBurstsMade() const { return BurstsMade; }

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	UStaticMeshComponent* MakeMesh(UStaticMesh* Mesh, UMaterialInterface* Material, UMaterialInstanceDynamic*& OutMaterial);
	void Prewarm(UMaterialInterface* Material, int32 Count);
	AActor* GetHost();

	UPROPERTY()
	TObjectPtr<AActor> Host;

	UPROPERTY()
	TArray<TObjectPtr<ADodgeBurst>> FreeBursts;

	UPROPERTY()
	TMap<TObjectPtr<UMaterialInterface>, FDodgeFXFreeList> FreeMeshes;

	/** The incoming weapons and falling icicles' rings this frame, and the camera they are seen from. */
	struct FThreat
	{
		FVector Location;
		float Radius;
	};
	void RefreshThreats();
	TArray<FThreat> Threats;
	FVector ThreatCamera = FVector::ZeroVector;
	float NearPlayer = 0.f;
	uint64 ThreatFrame = MAX_uint64;

	int32 FreeMeshCount = 0;
	int32 MeshesMade = 0;
	int32 BurstsMade = 0;
	bool bShuttingDown = false;
};

/**
 * A glowing ribbon left behind its owner, made fresh each frame from where the owner has been.
 * It faces the camera, tapers and fades toward the tail.
 */
UCLASS()
class DODGE_API UDodgeTrailComponent : public UProceduralMeshComponent
{
	GENERATED_BODY()

public:
	UDodgeTrailComponent(const FObjectInitializer& ObjectInitializer);

	/** Colour, width at the head (cm) and how long a point stays in the trail (game seconds). */
	void Setup(const FLinearColor& Color, float Width, float Lifetime, float Glow = 3.f);

	/** Follow this component (or one of its sockets or bones) instead of the owning actor. */
	void SetHead(USceneComponent* Component, FName Socket = NAME_None);
	/** While off, no new points are added and the trail runs out behind its head. */
	void SetEmitting(bool bInEmitting);
	/** Above zero: points laid down slower than this (cm/s) are faint, so the trail only shows on fast moves. */
	void SetSpeedForFull(float Speed) { SpeedForFull = Speed; }
	/** Brightness of the whole trail, 0 to 1. */
	void SetIntensity(float InIntensity) { Intensity = InIntensity; }
	/**
	 * Lays the trail flat on the floor at FloorZ (a scratch on the ice) instead of facing the camera, a new point
	 * only every MinSpacing cm. Call each frame with the floor's height; bFlat false goes back to the ribbon.
	 */
	void SetFlatOnFloor(bool bInFlat, float FloorZ = 0.f, float InMinSpacing = 12.f);
	/** Forgets the trail (for example after its head jumps). */
	void ClearTrail();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	struct FTrailPoint
	{
		FVector Location;
		float Time;
		float Weight = 1.f;
	};

	FVector GetHeadLocation() const;
	/** Removes the mesh section, if there is one (only then: clearing dirties the render state). */
	void ClearSection();

	TArray<FTrailPoint> Points;
	// The mesh is rebuilt into these each frame (reset, not reallocated). The topology only depends on the point
	// count, so while that stays the same the section is updated in place rather than recreated.
	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FColor> Colors;
	TArray<FProcMeshTangent> Tangents;
	/** Points in the mesh section now (0: no section). */
	int32 SectionPoints = 0;
	TWeakObjectPtr<USceneComponent> HeadComponent;
	FName HeadSocket;
	float TrailWidth = 30.f;
	float TrailLifetime = 0.15f;
	float SpeedForFull = 0.f;
	float Intensity = 1.f;
	bool bFlat = false;
	float FlatZ = 0.f;
	float MinSpacing = 2.f;
	bool bEmitting = true;
	bool bReady = false;
};
