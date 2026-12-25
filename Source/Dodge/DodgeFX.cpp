#include "DodgeFX.h"

#include "DodgeGameMode.h"
#include "DodgeIcicle.h"
#include "DodgeProjectile.h"
#include "Camera/PlayerCameraManager.h"
#include "EngineUtils.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

namespace
{
	template <typename T>
	T* LoadCached(TWeakObjectPtr<T>& Cache, const TCHAR* Path, const TCHAR* FallbackPath = nullptr)
	{
		if (!Cache.IsValid())
		{
			T* Loaded = LoadObject<T>(nullptr, Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (!Loaded && FallbackPath)
			{
				Loaded = LoadObject<T>(nullptr, FallbackPath);
			}
			Cache = Loaded;
		}
		return Cache.Get();
	}

	const TCHAR* ShapeMaterialPath = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");

	ADodgeBurst* SpawnBurst(const UObject* WorldContext, const FVector& At)
	{
		return ADodgeBurst::Acquire(WorldContext, At);
	}

	/** The pool keeps at most this many hidden piece meshes and finished bursts; past that they are destroyed. */
	constexpr int32 MaxFreeMeshes = 640;
	constexpr int32 MaxFreeBursts = 96;

	/** A random direction within ConeDegrees of Axis (any direction if Axis is zero). */
	FVector RandomDirection(const FVector& Axis, float ConeDegrees)
	{
		if (Axis.IsNearlyZero())
		{
			return FMath::VRand();
		}
		return FMath::VRandCone(Axis.GetSafeNormal(), FMath::DegreesToRadians(ConeDegrees));
	}
}

UMaterialInterface* DodgeFX::SurfaceMaterial()
{
	static TWeakObjectPtr<UMaterialInterface> Cache;
	return LoadCached(Cache, TEXT("/Game/Dodge/Materials/M_DodgeSurface.M_DodgeSurface"), ShapeMaterialPath);
}

UMaterialInterface* DodgeFX::AdditiveMaterial()
{
	static TWeakObjectPtr<UMaterialInterface> Cache;
	return LoadCached(Cache, TEXT("/Game/Dodge/Materials/M_DodgeAdditive.M_DodgeAdditive"), ShapeMaterialPath);
}

UMaterialInterface* DodgeFX::SoftMaterial()
{
	static TWeakObjectPtr<UMaterialInterface> Cache;
	return LoadCached(Cache, TEXT("/Game/Dodge/Materials/M_DodgeSoft.M_DodgeSoft"), ShapeMaterialPath);
}

UMaterialInterface* DodgeFX::EnergyMaterial()
{
	static TWeakObjectPtr<UMaterialInterface> Cache;
	UMaterialInterface* Energy = LoadCached(Cache, TEXT("/Game/Dodge/Materials/M_DodgeEnergy.M_DodgeEnergy"));
	return Energy ? Energy : AdditiveMaterial();
}

UMaterialInterface* DodgeFX::GlowMaterial()
{
	static TWeakObjectPtr<UMaterialInterface> Cache;
	UMaterialInterface* Glow = LoadCached(Cache, TEXT("/Game/Dodge/Materials/M_DodgeGlow.M_DodgeGlow"));
	return Glow ? Glow : AdditiveMaterial();
}

UMaterialInterface* DodgeFX::AuraMaterial()
{
	static TWeakObjectPtr<UMaterialInterface> Cache;
	UMaterialInterface* Aura = LoadCached(Cache, TEXT("/Game/Dodge/Materials/M_DodgeAura.M_DodgeAura"));
	return Aura ? Aura : EnergyMaterial();
}

UMaterialInterface* DodgeFX::SmokeMaterial()
{
	static TWeakObjectPtr<UMaterialInterface> Cache;
	UMaterialInterface* Smoke = LoadCached(Cache, TEXT("/Game/Dodge/Materials/M_DodgeSmoke.M_DodgeSmoke"));
	return Smoke ? Smoke : SoftMaterial();
}

UMaterialInterface* DodgeFX::CloneMaterial()
{
	static TWeakObjectPtr<UMaterialInterface> Cache;
	UMaterialInterface* Clone = LoadCached(Cache, TEXT("/Game/Dodge/Materials/M_DodgeShadowClone.M_DodgeShadowClone"));
	return Clone ? Clone : SmokeMaterial();
}

UStaticMesh* DodgeFX::GlowRingMesh()
{
	UStaticMesh* Ring = WeaponMesh(TEXT("FX_GlowRing"));
	return Ring ? Ring : WeaponMesh(TEXT("FX_Torus"));
}

UStaticMesh* DodgeFX::WeaponMesh(const TCHAR* Name)
{
	static TMap<FString, TWeakObjectPtr<UStaticMesh>> Cache;
	TWeakObjectPtr<UStaticMesh>& Entry = Cache.FindOrAdd(Name);
	const FString Path = FString::Printf(TEXT("/Game/Dodge/Weapons/%s.%s"), Name, Name);
	return LoadCached(Entry, *Path);
}

UStaticMesh* DodgeFX::SphereMesh()
{
	static TWeakObjectPtr<UStaticMesh> Cache;
	return LoadCached(Cache, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
}

UStaticMesh* DodgeFX::CubeMesh()
{
	static TWeakObjectPtr<UStaticMesh> Cache;
	return LoadCached(Cache, TEXT("/Engine/BasicShapes/Cube.Cube"));
}

UStaticMesh* DodgeFX::CylinderMesh()
{
	static TWeakObjectPtr<UStaticMesh> Cache;
	return LoadCached(Cache, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
}

void DodgeFX::Sparks(const UObject* WorldContext, const FVector& At, const FVector& Normal, const FLinearColor& Color,
	int32 Count, float Speed, float Size)
{
	ADodgeBurst* Burst = SpawnBurst(WorldContext, At);
	if (!Burst)
	{
		return;
	}
	for (int32 Index = 0; Index < Count; ++Index)
	{
		// Some sparks run white-hot, the rest take the weapon's colour.
		const FLinearColor SparkColor = FMath::FRand() < 0.35f ? FLinearColor(1.f, 0.95f, 0.8f) : Color;
		const FVector Velocity = RandomDirection(Normal, 70.f) * Speed * FMath::FRandRange(0.4f, 1.f);
		// Soft streaks of light, white-hot down the middle, rather than solid little bricks.
		ADodgeBurst::FPiece& Piece = Burst->AddGlow(SphereMesh(), SparkColor, At, Velocity,
			FMath::FRandRange(0.25f, 0.5f), 4.f, 0.8f, 0.5f);
		const float Thick = 0.06f * Size;
		Piece.StartScale = FVector(Thick, Thick, Thick);
		Piece.EndScale = Piece.StartScale * 0.4f;
		Piece.Gravity = 1400.f;
		Piece.Drag = 1.5f;
		Piece.FadeParameter = TEXT("Fade");
		Piece.StartFade = 1.f;
		Piece.bStretch = true;
	}
}

void DodgeFX::Dust(const UObject* WorldContext, const FVector& At, int32 Count, float Spread, float Size, const FVector& Direction)
{
	ADodgeBurst* Burst = SpawnBurst(WorldContext, At);
	if (!Burst)
	{
		return;
	}
	const FVector Flat = Direction.GetSafeNormal2D();
	// Level 2 is deep snow: what a move kicks up there is powder, bright and a little blue, not grey grit (which read
	// as dirty smudges on the white). Level 1 keeps its stone-coloured dust.
	const UWorld* World = Burst->GetWorld();
	const ADodgeGameMode* GameMode = World ? World->GetAuthGameMode<ADodgeGameMode>() : nullptr;
	const bool bSnow = GameMode && GameMode->GetLevelNumber() == 2;
	const FLinearColor DustColor = bSnow ? FLinearColor(0.74f, 0.8f, 0.92f) : FLinearColor(0.22f, 0.205f, 0.185f);
	const float DustOpacity = bSnow ? 0.3f : 0.22f;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		FVector Out;
		if (Flat.IsNearlyZero())
		{
			// An even ring with a little jitter.
			const float Angle = (Index + FMath::FRand() * 0.5f) * UE_TWO_PI / Count;
			Out = FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
		}
		else
		{
			Out = FMath::VRandCone(Flat, FMath::DegreesToRadians(40.f));
			Out.Z = 0.f;
			Out.Normalize();
		}
		const FVector Velocity = Out * Spread * FMath::FRandRange(0.6f, 1.2f) + FVector(0.f, 0.f, FMath::FRandRange(30.f, 90.f));
		const float Shade = bSnow ? FMath::FRandRange(0.92f, 1.05f) : FMath::FRandRange(0.85f, 1.1f);
		// Soft-edged puffs (the smoke material fades at the silhouette and where they meet the floor),
		// pale stone-coloured so they read as kicked-up grit, not grey discs.
		ADodgeBurst::FPiece& Piece = Burst->AddPiece(SphereMesh(), SmokeMaterial(),
			FLinearColor(DustColor.R * Shade, DustColor.G * Shade, DustColor.B * Shade), At + Out * 15.f + FVector(0.f, 0.f, 6.f), Velocity,
			FMath::FRandRange(0.5f, 0.8f));
		if (Piece.Material)
		{
			Piece.Material->SetScalarParameterValue(TEXT("Softness"), 1.8f);
			Piece.Material->SetScalarParameterValue(TEXT("FadeDistance"), 25.f);
		}
		const float Start = 0.22f * Size * FMath::FRandRange(0.8f, 1.2f);
		Piece.StartScale = FVector(Start, Start, Start * 0.55f);
		Piece.EndScale = Piece.StartScale * 2.8f;
		Piece.bEaseOut = true;
		Piece.Drag = 3.5f;
		Piece.FadeParameter = TEXT("Opacity");
		Piece.StartFade = DustOpacity;
		Piece.FadeIn = 0.04f;
	}
}

void DodgeFX::SnowSpray(const UObject* WorldContext, const FVector& At, const FVector& Direction, float Strength, float Chips)
{
	if (Strength <= 0.01f)
	{
		return;
	}
	ADodgeBurst* Burst = SpawnBurst(WorldContext, At);
	if (!Burst)
	{
		return;
	}
	FVector Ahead = Direction.GetSafeNormal2D();
	if (Ahead.IsNearlyZero())
	{
		Ahead = FVector::ForwardVector;
	}
	const FVector Across = FVector::CrossProduct(FVector::UpVector, Ahead);
	const float Ice = FMath::Clamp(Chips, 0.f, 1.f);
	// A touch brighter than the moonlit snow it is thrown off, so it reads against it.
	const FLinearColor Powder(0.95f, 0.98f, 1.f);
	const FLinearColor Glitter = FMath::Lerp(FLinearColor(0.85f, 0.92f, 1.f), FLinearColor(0.6f, 0.85f, 1.f), Ice);
	// Powder: soft puffs thrown low and forward that billow out, hang a moment and settle (fewer off bare ice).
	const int32 Puffs = FMath::Clamp(FMath::RoundToInt((1.f - 0.6f * Ice) * 4.f * Strength), 1, 6);
	for (int32 Index = 0; Index < Puffs; ++Index)
	{
		const FVector Out = (Ahead + Across * FMath::FRandRange(-0.7f, 0.7f)).GetSafeNormal();
		const FVector Velocity = Out * FMath::FRandRange(160.f, 330.f) * Strength + FVector(0.f, 0.f, FMath::FRandRange(70.f, 170.f) * Strength);
		const float Shade = FMath::FRandRange(1.f, 1.2f);
		ADodgeBurst::FPiece& Piece = Burst->AddPiece(SphereMesh(), SmokeMaterial(), Powder * Shade,
			At + Out * 10.f + FVector(0.f, 0.f, 8.f), Velocity, FMath::FRandRange(0.55f, 0.85f));
		if (Piece.Material)
		{
			Piece.Material->SetScalarParameterValue(TEXT("Softness"), 1.6f);
			Piece.Material->SetScalarParameterValue(TEXT("FadeDistance"), 20.f);
		}
		const float Start = 0.28f * FMath::Clamp(Strength, 0.4f, 1.3f) * FMath::FRandRange(0.8f, 1.2f);
		Piece.StartScale = FVector(Start, Start, Start * 0.7f);
		Piece.EndScale = Piece.StartScale * 2.4f;
		Piece.bEaseOut = true;
		Piece.Gravity = 260.f;
		Piece.Drag = 3.f;
		Piece.FadeParameter = TEXT("Opacity");
		Piece.StartFade = 0.42f;
		Piece.FadeIn = 0.05f;
	}
	// Flakes (and chips off ice): a fan of small glints arcing up and out, falling back as they twinkle out.
	const int32 Flakes = FMath::Clamp(FMath::RoundToInt((3.f + 4.f * Ice) * Strength), 2, 9);
	for (int32 Index = 0; Index < Flakes; ++Index)
	{
		const FVector Out = (Ahead + Across * FMath::FRandRange(-0.9f, 0.9f)).GetSafeNormal();
		const FVector Velocity = Out * FMath::FRandRange(220.f, 480.f) * Strength + FVector(0.f, 0.f, FMath::FRandRange(180.f, 380.f) * Strength);
		ADodgeBurst::FPiece& Piece = Burst->AddGlow(SphereMesh(), Glitter, At + FVector(0.f, 0.f, 6.f), Velocity,
			FMath::FRandRange(0.35f, 0.6f), 1.6f + 1.f * Ice, 1.f, 0.5f);
		const float Size = FMath::FRandRange(0.035f, 0.06f) * (Ice > 0.5f ? 1.2f : 1.f);
		Piece.StartScale = FVector(Size);
		Piece.EndScale = FVector(Size * 0.4f);
		Piece.Gravity = 1100.f;
		Piece.Drag = 1.2f;
		Piece.FadeParameter = TEXT("Fade");
		Piece.StartFade = 1.f;
	}
}

void DodgeFX::Flash(const UObject* WorldContext, const FVector& At, const FLinearColor& Color, float Size, float Life)
{
	if (ADodgeBurst* Burst = SpawnBurst(WorldContext, At))
	{
		// A soft ball of light, warm at its heart, swelling quickly then slowly.
		// Kept modest (it used to be brighter and bigger): a flash must never wash over a weapon flying past.
		ADodgeBurst::FPiece& Piece = Burst->AddGlow(SphereMesh(), Color, At, FVector::ZeroVector, Life * 0.85f, 1.05f, 2.3f, 0.15f);
		Piece.StartScale = FVector(Size * 0.0045f);
		Piece.EndScale = FVector(Size * 0.011f);
		Piece.bEaseOut = true;
	}
}

void DodgeFX::Ring(const UObject* WorldContext, const FVector& At, const FLinearColor& Color, float Size, float Life)
{
	Shockwave(WorldContext, At + FVector(0.f, 0.f, 3.f), FVector::UpVector, Color, Size, Life);
}

void DodgeFX::Shockwave(const UObject* WorldContext, const FVector& At, const FVector& Normal, const FLinearColor& Color,
	float Radius, float Life, float Sharpness, float Brightness)
{
	ADodgeBurst* Burst = SpawnBurst(WorldContext, At);
	if (!Burst)
	{
		return;
	}
	const FVector Up = Normal.IsNearlyZero() ? FVector::UpVector : Normal.GetSafeNormal();
	// Rings on the floor sit right where the skimmers fly: a fine, quick line, not a bright band.
	ADodgeBurst::FPiece& Piece = Burst->AddGlow(GlowRingMesh(), Color, At, FVector::ZeroVector, Life * 0.8f, 0.95f * Brightness,
		Sharpness * 0.6f, 0.1f);
	Piece.Rotation = FRotationMatrix::MakeFromZ(Up).Rotator();
	// The ring mesh is 50 across its middle; it stays thin across Normal and spreads in its own plane.
	const float From = FMath::Max(Radius * 0.15f, 10.f) / 50.f;
	const float To = Radius / 50.f;
	Piece.StartScale = FVector(From, From, From * 0.6f);
	Piece.EndScale = FVector(To, To, FMath::Min(To * 0.25f, 1.2f));
	Piece.bEaseOut = true;
}

void DodgeFX::Motes(const UObject* WorldContext, const FVector& At, const FLinearColor& Color, int32 Count, float Spread,
	float Rise, float Size, float Life)
{
	ADodgeBurst* Burst = SpawnBurst(WorldContext, At);
	if (!Burst)
	{
		return;
	}
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FVector Offset = FMath::VRand() * FMath::FRandRange(0.f, Spread);
		const FVector Velocity(FMath::FRandRange(-20.f, 20.f), FMath::FRandRange(-20.f, 20.f), Rise * FMath::FRandRange(0.6f, 1.3f));
		const FLinearColor MoteColor = FMath::FRand() < 0.3f ? FMath::Lerp(Color, FLinearColor::White, 0.6f) : Color;
		ADodgeBurst::FPiece& Piece = Burst->AddGlow(SphereMesh(), MoteColor, At + Offset, Velocity, Life * FMath::FRandRange(0.6f, 1.1f),
			2.4f, 1.2f, 0.5f);
		const float Scale = 0.045f * Size * FMath::FRandRange(0.7f, 1.3f);
		Piece.StartScale = FVector(Scale);
		Piece.EndScale = FVector(Scale * 0.3f);
		Piece.Drag = 1.2f;
		Piece.Wobble = 40.f;
		Piece.Phase = FMath::FRandRange(0.f, UE_TWO_PI);
		Piece.FadeIn = 0.15f;
	}
}

void DodgeFX::Gather(const UObject* WorldContext, const FVector& From, USceneComponent* Target, const FVector& TargetOffset,
	const FLinearColor& Color, int32 Count, float Size)
{
	ADodgeBurst* Burst = SpawnBurst(WorldContext, From);
	if (!Burst)
	{
		return;
	}
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FVector Out = FMath::VRand() * FMath::FRandRange(250.f, 520.f) + FVector(0.f, 0.f, 220.f);
		const FLinearColor MoteColor = FMath::FRand() < 0.35f ? FMath::Lerp(Color, FLinearColor::White, 0.6f) : Color;
		ADodgeBurst::FPiece& Piece = Burst->AddGlow(SphereMesh(), MoteColor, From, Out, FMath::FRandRange(0.7f, 1.0f), 3.f, 0.9f, 0.5f);
		const float Scale = 0.06f * Size * FMath::FRandRange(0.7f, 1.2f);
		Piece.StartScale = FVector(Scale);
		Piece.EndScale = FVector(Scale * 0.6f);
		Piece.bStretch = true;
		Piece.Home = Target;
		Piece.HomeOffset = TargetOffset + FVector(FMath::FRandRange(-25.f, 25.f), FMath::FRandRange(-25.f, 25.f), FMath::FRandRange(-50.f, 50.f));
		Piece.HomeAccel = FMath::FRandRange(5.f, 8.f);
		Piece.Hold = 0.7f;
	}
}

void DodgeFX::LightFlash(const UObject* WorldContext, const FVector& At, const FLinearColor& Color, float Candelas, float Radius, float Life)
{
	if (ADodgeBurst* Burst = SpawnBurst(WorldContext, At))
	{
		Burst->AddLight(Color, Candelas, Radius, Life);
	}
}

void DodgeFX::Smoke(const UObject* WorldContext, const FVector& At, int32 Count, float Spread, float Size, float Life,
	const FLinearColor& Color, float Opacity)
{
	ADodgeBurst* Burst = SpawnBurst(WorldContext, At);
	if (!Burst)
	{
		return;
	}
	// A quick puff (a clone appearing, a cloud step, a wisp) is thinner, smaller and shorter than it was, so it never
	// hangs as a curtain in front of the next weapon; the long smoke round blinded ninjas (seconds) keeps its body.
	if (Life < 2.5f)
	{
		Opacity *= 0.6f;
		Size *= 0.8f;
		Life *= 0.75f;
	}
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const float Angle = (Index + FMath::FRand() * 0.6f) * UE_TWO_PI / FMath::Max(Count, 1);
		const FVector Out(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
		const FVector Start = At + Out * FMath::FRandRange(0.1f, 0.5f) * Spread + FVector(0.f, 0.f, FMath::FRandRange(-0.3f, 0.6f) * Spread);
		const FVector Velocity = Out * Spread * FMath::FRandRange(0.8f, 1.4f) + FVector(0.f, 0.f, FMath::FRandRange(10.f, 40.f));
		const float Shade = FMath::FRandRange(0.8f, 1.15f);
		ADodgeBurst::FPiece& Piece = Burst->AddPiece(SphereMesh(), SmokeMaterial(), Color * Shade, Start, Velocity,
			Life * FMath::FRandRange(0.85f, 1.15f));
		if (Piece.Material)
		{
			Piece.Material->SetScalarParameterValue(TEXT("Softness"), 1.3f);
		}
		const float Scale = Size * FMath::FRandRange(0.75f, 1.25f); // Size: about a puff's width in metres.
		Piece.StartScale = FVector(Scale * 0.6f, Scale * 0.6f, Scale * 0.5f);
		Piece.EndScale = FVector(Scale * 1.6f, Scale * 1.6f, Scale * 1.3f);
		Piece.bEaseOut = true;
		Piece.Drag = 2.2f;
		Piece.Wobble = 12.f;
		Piece.Phase = FMath::FRandRange(0.f, UE_TWO_PI);
		Piece.FadeParameter = TEXT("Opacity");
		Piece.StartFade = Opacity;
		Piece.FadeIn = 0.06f;
		Piece.Hold = 0.6f;
		Piece.Spin = FMath::FRandRange(-30.f, 30.f);
	}
}

ADodgeBurst::ADodgeBurst()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetCanBeDamaged(false);
}

ADodgeBurst* ADodgeBurst::Acquire(const UObject* WorldContext, const FVector& At)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World)
	{
		return nullptr;
	}
	if (UDodgeFXPool* Pool = World->GetSubsystem<UDodgeFXPool>())
	{
		return Pool->AcquireBurst(At);
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return World->SpawnActor<ADodgeBurst>(At, FRotator::ZeroRotator, Params);
}

ADodgeBurst::FPiece& ADodgeBurst::AddPiece(UStaticMesh* Mesh, UMaterialInterface* Material, const FLinearColor& Color,
	const FVector& Location, const FVector& Velocity, float Life)
{
	UMaterialInstanceDynamic* Instance = nullptr;
	UStaticMeshComponent* Component = nullptr;
	if (UDodgeFXPool* Pool = UDodgeFXPool::Get(this))
	{
		Component = Pool->AcquireMesh(Mesh, Material, Instance);
	}
	else
	{
		// No pool (a world type it does not support): a mesh of its own, as before.
		Component = NewObject<UStaticMeshComponent>(this);
		Component->SetupAttachment(RootComponent);
		Component->SetUsingAbsoluteLocation(true);
		Component->SetUsingAbsoluteRotation(true);
		Component->SetUsingAbsoluteScale(true);
		Component->SetStaticMesh(Mesh);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetCastShadow(false);
		Component->SetGenerateOverlapEvents(false);
		Component->SetMobility(EComponentMobility::Movable);
		Component->RegisterComponent();
		Instance = Material ? Component->CreateDynamicMaterialInstance(0, Material) : nullptr;
	}
	PieceMeshes.Add(Component);

	FPiece& Piece = Pieces.AddDefaulted_GetRef();
	Piece.Mesh = Component;
	Piece.Material = Instance;
	Piece.ParentMaterial = Material;
	if (Piece.Material)
	{
		Piece.Material->SetVectorParameterValue(TEXT("Color"), Color);
	}
	Piece.Location = Location;
	Piece.Velocity = Velocity;
	Piece.Life = FMath::Max(Life, 0.01f);
	Piece.Rotation = FRotator(FMath::FRandRange(0.f, 360.f), FMath::FRandRange(0.f, 360.f), 0.f);
	// Its scale and fade are set by the caller after this returns, so it is not drawn as it is now: a piece added after
	// the burst has ticked this frame would show for a frame at the mesh's full size (a 1 m white ball for a mote).
	// It stays a speck until its first Tick places it.
	Component->SetWorldTransform(FTransform(Piece.Rotation, Location, FVector(0.001f)));
	return Piece;
}

ADodgeBurst::FPiece& ADodgeBurst::AddGlow(UStaticMesh* Mesh, const FLinearColor& Color, const FVector& Location,
	const FVector& Velocity, float Life, float Glow, float Softness, float WhiteCore)
{
	FPiece& Piece = AddPiece(Mesh, DodgeFX::GlowMaterial(), Color, Location, Velocity, Life);
	if (Piece.Material)
	{
		Piece.Material->SetScalarParameterValue(TEXT("Glow"), Glow);
		Piece.Material->SetScalarParameterValue(TEXT("Softness"), Softness);
		Piece.Material->SetScalarParameterValue(TEXT("WhiteCore"), WhiteCore);
	}
	Piece.FadeParameter = TEXT("Fade");
	Piece.StartFade = 1.f;
	return Piece;
}

void ADodgeBurst::AddLight(const FLinearColor& Color, float Candelas, float Radius, float Life)
{
	if (!Light)
	{
		Light = NewObject<UPointLightComponent>(this);
		Light->SetupAttachment(RootComponent);
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetIntensityUnits(ELightUnits::Candelas);
		Light->SetCastShadows(false);
		// Lights the scene round it without a mirror-bright pool in the polished floor.
		Light->SetSpecularScale(0.1f);
		Light->RegisterComponent();
	}
	Light->SetVisibility(true);
	Light->SetLightColor(Color);
	Light->SetAttenuationRadius(Radius);
	Light->SetIntensity(Candelas);
	LightCandelas = Candelas;
	LightLife = FMath::Max(Life, 0.01f);
	LightAge = 0.f;
}

void ADodgeBurst::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	bool bAnyAlive = false;
	if (Light && LightAge < LightLife)
	{
		LightAge += DeltaSeconds;
		const float T = FMath::Clamp(LightAge / LightLife, 0.f, 1.f);
		Light->SetIntensity(LightCandelas * FMath::Square(1.f - T));
		bAnyAlive = LightAge < LightLife;
	}
	for (FPiece& Piece : Pieces)
	{
		if (!Piece.Mesh)
		{
			continue;
		}
		Piece.Age += DeltaSeconds;
		if (Piece.Age >= Piece.Life)
		{
			ReleasePiece(Piece);
			continue;
		}
		bAnyAlive = true;
		if (Piece.HomeAccel > 0.f)
		{
			if (const USceneComponent* Home = Piece.Home.Get())
			{
				// Steer into the target, harder as time goes on, and vanish on arrival.
				const FVector Target = Home->GetComponentLocation() + Piece.HomeOffset;
				const FVector ToTarget = Target - Piece.Location;
				const float Distance = ToTarget.Size();
				if (Distance < 22.f && Piece.Age > 0.12f)
				{
					ReleasePiece(Piece);
					continue;
				}
				const float Pull = FMath::Clamp(Piece.HomeAccel * DeltaSeconds * (0.4f + Piece.Age * 3.f), 0.f, 1.f);
				const FVector Desired = ToTarget / FMath::Max(Distance, 1.f) * FMath::Max(900.f, Distance * 6.f);
				Piece.Velocity = FMath::Lerp(Piece.Velocity, Desired, Pull);
			}
		}
		Piece.Velocity *= FMath::Max(0.f, 1.f - Piece.Drag * DeltaSeconds);
		Piece.Velocity.Z -= Piece.Gravity * DeltaSeconds;
		Piece.Location += Piece.Velocity * DeltaSeconds;
		if (Piece.Wobble > 0.f)
		{
			const float Sway = Piece.Phase + Piece.Age * 5.f;
			Piece.Location += FVector(FMath::Cos(Sway), FMath::Sin(Sway * 1.3f), 0.f) * Piece.Wobble * DeltaSeconds;
		}
		if (Piece.Spin != 0.f)
		{
			Piece.Rotation.Yaw += Piece.Spin * DeltaSeconds;
		}
		UpdatePiece(Piece);
	}
	if (!bAnyAlive)
	{
		Finish();
	}
}

void ADodgeBurst::ReleasePiece(FPiece& Piece)
{
	if (!Piece.Mesh)
	{
		return;
	}
	PieceMeshes.RemoveSingleSwap(Piece.Mesh, EAllowShrinking::No);
	if (UDodgeFXPool* Pool = UDodgeFXPool::Get(this); Pool && Piece.Mesh->GetOwner() != this)
	{
		Pool->ReleaseMesh(Piece.Mesh, Piece.Material, Piece.ParentMaterial);
	}
	else
	{
		Piece.Mesh->SetVisibility(false);
	}
	Piece.Mesh = nullptr;
	Piece.Material = nullptr;
}

void ADodgeBurst::Finish()
{
	UDodgeFXPool* Pool = UDodgeFXPool::Get(this);
	if (Pool && !bInPool)
	{
		Pool->ReleaseBurst(this);
	}
	else if (!Pool)
	{
		Destroy();
	}
}

void ADodgeBurst::ResetForPool()
{
	for (FPiece& Piece : Pieces)
	{
		ReleasePiece(Piece);
	}
	Pieces.Reset();
	PieceMeshes.Reset();
	if (Light)
	{
		Light->SetIntensity(0.f);
		Light->SetVisibility(false);
	}
	LightCandelas = 0.f;
	LightLife = 0.f;
	LightAge = 0.f;
	CustomTimeDilation = 1.f;
	SetActorTickEnabled(false);
}

void ADodgeBurst::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Destroyed with pieces still out (the world ending, or the pool full): hand their meshes back.
	for (FPiece& Piece : Pieces)
	{
		ReleasePiece(Piece);
	}
	Pieces.Reset();
	Super::EndPlay(EndPlayReason);
}

void ADodgeBurst::UpdatePiece(FPiece& Piece)
{
	const float T = FMath::Clamp(Piece.Age / Piece.Life, 0.f, 1.f);
	const float Grow = Piece.bEaseOut ? 1.f - FMath::Square(1.f - T) : T;
	FVector Scale = FMath::Lerp(Piece.StartScale, Piece.EndScale, Grow);
	FRotator Rotation = Piece.Rotation;
	if (Piece.bStretch)
	{
		// Streak along the direction of travel: faster is longer.
		const float Speed = Piece.Velocity.Size();
		if (Speed > 1.f)
		{
			Rotation = Piece.Velocity.Rotation();
		}
		Scale.X = Scale.Y + Speed * 0.00012f;
	}
	// One transform update (location, rotation and scale together) rather than two.
	Piece.Mesh->SetWorldTransform(FTransform(Rotation, Piece.Location, Scale));
	if (Piece.Material && !Piece.FadeParameter.IsNone())
	{
		// Hold most of the brightness, then drop off at the end.
		const float Out = Piece.Hold > 0.f ? FMath::Clamp((T - Piece.Hold) / (1.f - Piece.Hold), 0.f, 1.f) : T;
		const float In = Piece.FadeIn > 0.f ? FMath::Clamp(T / Piece.FadeIn, 0.f, 1.f) : 1.f;
		float Fade = Piece.StartFade * (1.f - Out * Out) * In;
		// Never over a weapon: thinned where it would sit across one from the camera's view.
		if (UDodgeFXPool* Pool = UDodgeFXPool::Get(this); Pool && !Pool->HasNoThreats())
		{
			Fade *= Pool->GetThreatClearance(Piece.Location, 50.f * Scale.GetMax());
		}
		Piece.Material->SetScalarParameterValue(Piece.FadeParameter, Fade);
	}
}

// ---- The pool ---------------------------------------------------------------------------------------

UDodgeFXPool* UDodgeFXPool::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	UDodgeFXPool* Pool = World ? World->GetSubsystem<UDodgeFXPool>() : nullptr;
	return Pool && !Pool->bShuttingDown ? Pool : nullptr;
}

bool UDodgeFXPool::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UDodgeFXPool::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	// Enough for the victory's first moments and a golden burst on top of what is already flying (about 100 glows
	// in Shatter with four weapons, 84 glows and 46 petals in GoldenBurst), so they create nothing mid-celebration.
	const double Start = FPlatformTime::Seconds();
	Prewarm(DodgeFX::GlowMaterial(), 200);
	Prewarm(DodgeFX::SmokeMaterial(), 40);
	Prewarm(DodgeFX::SurfaceMaterial(), 64);
	TArray<ADodgeBurst*, TInlineAllocator<24>> Warm;
	for (int32 Index = 0; Index < 24; ++Index)
	{
		Warm.Add(AcquireBurst(FVector::ZeroVector));
	}
	for (ADodgeBurst* Burst : Warm)
	{
		ReleaseBurst(Burst);
	}
	UE_LOG(LogTemp, Display, TEXT("DodgeFX pool: warmed %d meshes and %d bursts in %.1f ms"), MeshesMade, BurstsMade,
		(FPlatformTime::Seconds() - Start) * 1000.0);
}

void UDodgeFXPool::Deinitialize()
{
	UE_LOG(LogTemp, Display, TEXT("DodgeFX pool: %d meshes and %d bursts made this level (%d meshes free at the end)"),
		MeshesMade, BurstsMade, FreeMeshCount);
	bShuttingDown = true;
	FreeBursts.Reset();
	FreeMeshes.Reset();
	FreeMeshCount = 0;
	Host = nullptr;
	Super::Deinitialize();
}

AActor* UDodgeFXPool::GetHost()
{
	if (!IsValid(Host))
	{
		UWorld* World = GetWorld();
		if (!World)
		{
			return nullptr;
		}
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Params.Name = MakeUniqueObjectName(World->PersistentLevel, AActor::StaticClass(), TEXT("DodgeFXPoolHost"));
		Host = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
		if (Host)
		{
			USceneComponent* Root = NewObject<USceneComponent>(Host, TEXT("Root"));
			Host->SetRootComponent(Root);
			Root->RegisterComponent();
			Host->SetActorTickEnabled(false);
		}
	}
	return Host;
}

UStaticMeshComponent* UDodgeFXPool::MakeMesh(UStaticMesh* Mesh, UMaterialInterface* Material, UMaterialInstanceDynamic*& OutMaterial)
{
	AActor* Owner = GetHost();
	if (!Owner)
	{
		OutMaterial = nullptr;
		return nullptr;
	}
	UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(Owner);
	Component->SetupAttachment(Owner->GetRootComponent());
	Component->SetUsingAbsoluteLocation(true);
	Component->SetUsingAbsoluteRotation(true);
	Component->SetUsingAbsoluteScale(true);
	Component->SetStaticMesh(Mesh);
	Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Component->SetCastShadow(false);
	Component->SetGenerateOverlapEvents(false);
	Component->SetMobility(EComponentMobility::Movable);
	Component->RegisterComponent();
	OutMaterial = Material ? Component->CreateDynamicMaterialInstance(0, Material) : nullptr;
	++MeshesMade;
	return Component;
}

void UDodgeFXPool::Prewarm(UMaterialInterface* Material, int32 Count)
{
	if (!Material)
	{
		return;
	}
	for (int32 Index = 0; Index < Count; ++Index)
	{
		UMaterialInstanceDynamic* Instance = nullptr;
		if (UStaticMeshComponent* Component = MakeMesh(DodgeFX::SphereMesh(), Material, Instance))
		{
			ReleaseMesh(Component, Instance, Material);
		}
	}
}

UStaticMeshComponent* UDodgeFXPool::AcquireMesh(UStaticMesh* Mesh, UMaterialInterface* Material, UMaterialInstanceDynamic*& OutMaterial)
{
	OutMaterial = nullptr;
	if (Material)
	{
		if (FDodgeFXFreeList* List = FreeMeshes.Find(Material))
		{
			while (!List->Meshes.IsEmpty())
			{
				UStaticMeshComponent* Component = List->Meshes.Pop(EAllowShrinking::No);
				UMaterialInstanceDynamic* Instance = List->Materials.Pop(EAllowShrinking::No);
				--FreeMeshCount;
				if (!IsValid(Component) || !IsValid(Instance) || !Component->IsRegistered())
				{
					continue;
				}
				if (Component->GetStaticMesh() != Mesh)
				{
					Component->SetStaticMesh(Mesh);
				}
				// Back to the material's own values, as a new instance would start.
				Instance->ClearParameterValues();
				if (Component->GetMaterial(0) != Instance)
				{
					Component->SetMaterial(0, Instance);
				}
				Component->SetVisibility(true);
				OutMaterial = Instance;
				return Component;
			}
		}
	}
	return MakeMesh(Mesh, Material, OutMaterial);
}

void UDodgeFXPool::ReleaseMesh(UStaticMeshComponent* Mesh, UMaterialInstanceDynamic* Material, UMaterialInterface* Parent)
{
	if (!IsValid(Mesh))
	{
		return;
	}
	Mesh->SetVisibility(false);
	if (bShuttingDown || !Parent || !Material || FreeMeshCount >= MaxFreeMeshes || Mesh->GetOwner() != Host)
	{
		if (Mesh->GetOwner() == Host)
		{
			Mesh->DestroyComponent();
		}
		return;
	}
	FDodgeFXFreeList& List = FreeMeshes.FindOrAdd(Parent);
	List.Meshes.Add(Mesh);
	List.Materials.Add(Material);
	++FreeMeshCount;
}

// ---- Keeping the threats clear ----------------------------------------------------------------------

namespace
{
	/** The faintest an effect gets over a weapon, and how far (cm, at the weapon's distance) the fade reaches past it. */
	constexpr float MinClearance = 0.2f;
	constexpr float ClearanceFeather = 90.f;
	/** A threat this near the player (cm, edge to body centre) counts fully for ThreatNearPlayer; past Far, not at all. */
	constexpr float NearPlayerFull = 160.f;
	constexpr float NearPlayerFar = 520.f;
}

float DodgeFX::ThreatClearance(const UObject* WorldContext, const FVector& At, float Radius)
{
	UDodgeFXPool* Pool = UDodgeFXPool::Get(WorldContext);
	return Pool ? Pool->GetThreatClearance(At, Radius) : 1.f;
}

float DodgeFX::ThreatNearPlayer(const UObject* WorldContext)
{
	UDodgeFXPool* Pool = UDodgeFXPool::Get(WorldContext);
	return Pool ? Pool->GetThreatNearPlayer() : 0.f;
}

void UDodgeFXPool::RefreshThreats()
{
	if (ThreatFrame == GFrameCounter)
	{
		return;
	}
	ThreatFrame = GFrameCounter;
	Threats.Reset();
	NearPlayer = 0.f;
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const APlayerCameraManager* Camera = UGameplayStatics::GetPlayerCameraManager(World, 0);
	if (!Camera)
	{
		return;
	}
	ThreatCamera = Camera->GetCameraLocation();
	const APawn* Player = UGameplayStatics::GetPlayerPawn(World, 0);
	const FVector PlayerAt = Player ? Player->GetActorLocation() : FVector(BIG_NUMBER);
	auto Note = [this, &PlayerAt](const FVector& Location, float Radius, bool bFlat)
	{
		Threats.Add({ Location, Radius });
		const float Gap = (bFlat ? FVector::Dist2D(Location, PlayerAt) : FVector::Dist(Location, PlayerAt)) - Radius;
		NearPlayer = FMath::Max(NearPlayer, 1.f - FMath::SmoothStep(NearPlayerFull, NearPlayerFar, Gap));
	};
	if (const ADodgeGameMode* GameMode = World->GetAuthGameMode<ADodgeGameMode>())
	{
		for (const TWeakObjectPtr<ADodgeProjectile>& Entry : GameMode->GetProjectiles())
		{
			const ADodgeProjectile* Weapon = Entry.Get();
			if (IsValid(Weapon) && Weapon->IsIncoming())
			{
				Note(Weapon->GetActorLocation(), ADodgeProjectile::GetRadius(Weapon->GetType()) * 1.35f, false);
			}
		}
		if (GameMode->GetLevelNumber() == 2)
		{
			for (TActorIterator<ADodgeIcicle> It(World); It; ++It)
			{
				if (It->GetSecondsToLand() >= 0.f)
				{
					Note(It->GetTarget(), It->GetRingRadius(), true);
				}
			}
		}
	}
}

bool UDodgeFXPool::HasNoThreats()
{
	RefreshThreats();
	return Threats.IsEmpty();
}

float UDodgeFXPool::GetThreatNearPlayer()
{
	RefreshThreats();
	return NearPlayer;
}

float UDodgeFXPool::GetThreatClearance(const FVector& At, float Radius)
{
	RefreshThreats();
	float Clear = 1.f;
	const FVector ToEffect = At - ThreatCamera;
	for (const FThreat& Threat : Threats)
	{
		const FVector ToThreat = Threat.Location - ThreatCamera;
		const float Depth = ToThreat.Size();
		if (Depth < 1.f)
		{
			continue;
		}
		const FVector Sight = ToThreat / Depth;
		const float Along = FVector::DotProduct(ToEffect, Sight);
		if (Along < 10.f)
		{
			continue; // Behind the camera.
		}
		// How far off the line of sight to the threat the effect's edge is, measured at the threat's distance (so
		// a puff close to the lens counts as big as it looks).
		const float Scale = Depth / Along;
		const float Off = (ToEffect - Sight * Along).Size() * Scale - Radius * Scale - Threat.Radius;
		Clear = FMath::Min(Clear, FMath::Lerp(MinClearance, 1.f, FMath::SmoothStep(0.f, ClearanceFeather, Off)));
	}
	return Clear;
}

ADodgeBurst* UDodgeFXPool::AcquireBurst(const FVector& At)
{
	while (!FreeBursts.IsEmpty())
	{
		ADodgeBurst* Burst = FreeBursts.Pop(EAllowShrinking::No);
		if (!IsValid(Burst))
		{
			continue;
		}
		Burst->bInPool = false;
		Burst->SetActorLocation(At);
		Burst->SetActorTickEnabled(true);
		return Burst;
	}
	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADodgeBurst* Burst = World->SpawnActor<ADodgeBurst>(At, FRotator::ZeroRotator, Params);
	BurstsMade += Burst ? 1 : 0;
	return Burst;
}

void UDodgeFXPool::ReleaseBurst(ADodgeBurst* Burst)
{
	if (!IsValid(Burst) || Burst->bInPool)
	{
		return;
	}
	Burst->ResetForPool();
	if (bShuttingDown || FreeBursts.Num() >= MaxFreeBursts)
	{
		Burst->Destroy();
		return;
	}
	Burst->bInPool = true;
	FreeBursts.Add(Burst);
}

UDodgeTrailComponent::UDodgeTrailComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
	SetUsingAbsoluteLocation(true);
	SetUsingAbsoluteRotation(true);
	SetUsingAbsoluteScale(true);
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetGenerateOverlapEvents(false);
	CastShadow = false;
	bUseAsyncCooking = false;
}

void UDodgeTrailComponent::Setup(const FLinearColor& Color, float Width, float Lifetime, float Glow)
{
	TrailWidth = Width;
	TrailLifetime = Lifetime;
	SetWorldTransform(FTransform::Identity);
	UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(GetMaterial(0));
	if (!Material)
	{
		Material = CreateDynamicMaterialInstance(0, DodgeFX::AdditiveMaterial());
	}
	if (Material)
	{
		Material->SetVectorParameterValue(TEXT("Color"), Color);
		Material->SetScalarParameterValue(TEXT("Glow"), Glow);
	}
	Points.Reset();
	bReady = true;
}

void UDodgeTrailComponent::SetHead(USceneComponent* Component, FName Socket)
{
	HeadComponent = Component;
	HeadSocket = Socket;
}

void UDodgeTrailComponent::SetFlatOnFloor(bool bInFlat, float FloorZ, float InMinSpacing)
{
	bFlat = bInFlat;
	FlatZ = FloorZ;
	MinSpacing = bInFlat ? FMath::Max(InMinSpacing, 1.f) : 2.f;
}

void UDodgeTrailComponent::SetEmitting(bool bInEmitting)
{
	bEmitting = bInEmitting;
}

void UDodgeTrailComponent::ClearTrail()
{
	Points.Reset();
	ClearSection();
}

void UDodgeTrailComponent::ClearSection()
{
	if (SectionPoints > 0 || GetNumSections() > 0)
	{
		ClearAllMeshSections();
	}
	SectionPoints = 0;
}

FVector UDodgeTrailComponent::GetHeadLocation() const
{
	if (const USceneComponent* Head = HeadComponent.Get())
	{
		return HeadSocket.IsNone() ? Head->GetComponentLocation() : Head->GetSocketLocation(HeadSocket);
	}
	const AActor* Owner = GetOwner();
	return Owner ? Owner->GetActorLocation() : FVector::ZeroVector;
}

void UDodgeTrailComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const AActor* Owner = GetOwner();
	const UWorld* World = GetWorld();
	if (!bReady || !Owner || !World)
	{
		return;
	}
	// Idle (not emitting and run out): nothing to do, and nothing to clear once the section is gone.
	if (!bEmitting && Points.Num() == 0 && SectionPoints == 0)
	{
		return;
	}

	const float Now = World->GetTimeSeconds();
	FVector Head = GetHeadLocation();
	if (bFlat)
	{
		Head.Z = FlatZ;
	}
	if (bEmitting && (Points.Num() == 0 || FVector::DistSquared(Points.Last().Location, Head) > MinSpacing * MinSpacing))
	{
		float Weight = 1.f;
		if (SpeedForFull > 0.f && Points.Num() > 0)
		{
			// Fast moves only: a point laid down slowly hardly shows.
			const float Seconds = FMath::Max(Now - Points.Last().Time, 1e-3f);
			const float Speed = FVector::Dist(Points.Last().Location, Head) / Seconds;
			Weight = FMath::Clamp((Speed - SpeedForFull * 0.35f) / (SpeedForFull * 0.65f), 0.f, 1.f);
		}
		else if (SpeedForFull > 0.f)
		{
			Weight = 0.f;
		}
		Points.Add({ Head, Now, Weight });
	}
	int32 Expired = 0;
	while (Points.Num() - Expired > (bEmitting ? 2 : 0) && Now - Points[Expired].Time > TrailLifetime)
	{
		++Expired;
	}
	if (Expired > 0)
	{
		Points.RemoveAt(0, Expired, EAllowShrinking::No);
	}
	// Fewer than two points, or even the newest has aged out (every point then has zero width, so the ribbon would be
	// lines of zero area): nothing to draw. The points stay, so the next one joins on exactly as before.
	if (Points.Num() < 2 || Now - Points.Last().Time >= TrailLifetime)
	{
		ClearSection();
		return;
	}

	FVector CameraLocation = Head + FVector(0.f, 0.f, 1000.f);
	if (const APlayerCameraManager* Camera = UGameplayStatics::GetPlayerCameraManager(this, 0))
	{
		CameraLocation = Camera->GetCameraLocation();
	}

	// Three vertices across each point, newest last: a bright core down the middle fading to nothing at both edges,
	// so the streak looks like light rather than a solid ribbon. It tapers to a point at the tail.
	const int32 Count = Points.Num();
	const bool bSameTopology = SectionPoints == Count;
	Vertices.Reset(Count * 3);
	Normals.Reset(Count * 3);
	UVs.Reset(Count * 3);
	Colors.Reset(Count * 3);
	if (!bSameTopology)
	{
		Triangles.Reset((Count - 1) * 12);
	}
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FVector& Location = Points[Index].Location;
		const FVector Along = (Index + 1 < Count ? Points[Index + 1].Location - Location : Location - Points[Index - 1].Location).GetSafeNormal();
		// Flat on the floor (a scratch on the ice), or turned to face the camera (a streak of light).
		const FVector ToCamera = bFlat ? FVector::UpVector : (CameraLocation - Location).GetSafeNormal();
		FVector Side = FVector::CrossProduct(Along, ToCamera).GetSafeNormal();
		if (Side.IsNearlyZero())
		{
			Side = FVector::RightVector;
		}
		const float Age = FMath::Clamp((Now - Points[Index].Time) / TrailLifetime, 0.f, 1.f);
		const float Weight = Points[Index].Weight;
		const float Width = TrailWidth * (1.f - Age) * 0.5f * (0.4f + 0.6f * Weight);
		const float Alpha = FMath::Square(1.f - Age) * Weight * Intensity;
		Vertices.Add(Location + Side * Width);
		Vertices.Add(Location);
		Vertices.Add(Location - Side * Width);
		for (int32 Column = 0; Column < 3; ++Column)
		{
			Normals.Add(ToCamera);
			UVs.Add(FVector2D(Age, Column * 0.5f));
			// Linear to 8-bit without sRGB conversion, as CreateMeshSection_LinearColor's default does.
			Colors.Add(FLinearColor(1.f, 1.f, 1.f, Column == 1 ? Alpha : 0.f).ToFColor(false));
		}
		if (!bSameTopology && Index + 1 < Count)
		{
			const int32 A = Index * 3;
			const int32 B = A + 3;
			Triangles.Append({ A, B, A + 1, A + 1, B, B + 1 });
			Triangles.Append({ A + 1, B + 1, A + 2, A + 2, B + 1, B + 2 });
		}
	}
	if (bSameTopology && GetNumSections() > 0)
	{
		// Same number of points: new positions and colours into the existing buffers, no new render proxy.
		UpdateMeshSection(0, Vertices, Normals, UVs, Colors, Tangents);
	}
	else
	{
		CreateMeshSection(0, Vertices, Triangles, Normals, UVs, Colors, Tangents, false);
		SectionPoints = Count;
	}
}
