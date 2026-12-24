#include "DodgeAmbience.h"

#include "DodgeFX.h"
#include "DodgeProjectile.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Camera/PlayerCameraManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "HAL/PlatformTime.h"
#include "GameFramework/Pawn.h"

ADodgeAmbience::ADodgeAmbience()
{
	PrimaryActorTick.bCanEverTick = true;
	// Ticks while paused too, only so -DodgeLogFrameTime counts those frames (a pause is not one long frame); nothing
	// moves while paused (see Tick).
	PrimaryActorTick.bTickEvenWhenPaused = true;
	Petals = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Petals"));
	RootComponent = Petals;
	Petals->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Petals->SetGenerateOverlapEvents(false);
	Petals->SetCastShadow(false);
	Petals->SetMobility(EComponentMobility::Movable);
	FarFlakes = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("FarFlakes"));
	FarFlakes->SetupAttachment(Petals);
	FarFlakes->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FarFlakes->SetGenerateOverlapEvents(false);
	FarFlakes->SetCastShadow(false);
	FarFlakes->SetMobility(EComponentMobility::Movable);
}

void ADodgeAmbience::BeginPlay()
{
	Super::BeginPlay();
	FrameTimes.Reset();
	LastFrameSeconds = 0.0;
	if (bSnow)
	{
		SetupSnow();
		return;
	}

	// A petal is a small, flat, slightly cupped blossom-pink shape: the engine plane, squashed into an oval.
	Petals->SetStaticMesh(DodgeFX::WeaponMesh(TEXT("FX_Petal")));
	if (!Petals->GetStaticMesh())
	{
		Petals->SetStaticMesh(DodgeFX::SphereMesh());
	}
	if (UMaterialInterface* Surface = DodgeFX::SurfaceMaterial())
	{
		// Lit, so the low sun catches them; a faint glow of their own keeps them pink in the shade.
		// The petal mesh has faces both ways, so it shows from either side.
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Surface, this);
		Material->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.95f, 0.5f, 0.6f));
		Material->SetScalarParameterValue(TEXT("Roughness"), 0.55f);
		Material->SetScalarParameterValue(TEXT("Metallic"), 0.f);
		Material->SetScalarParameterValue(TEXT("Glow"), 0.9f);
		Petals->SetMaterial(0, Material);
	}

	State.SetNum(PetalCount);
	Transforms.SetNum(PetalCount);
	for (int32 Index = 0; Index < PetalCount; ++Index)
	{
		Respawn(State[Index], true);
		Transforms[Index] = FTransform::Identity;
	}
	Petals->AddInstances(Transforms, false, true);
}

void ADodgeAmbience::Respawn(FPetal& Petal, bool bAnywhere)
{
	// Petals come in upwind and high, so they drift across the arena as they fall.
	Petal.Location = FVector(FMath::FRandRange(-AreaHalfSize, AreaHalfSize), FMath::FRandRange(-AreaHalfSize, AreaHalfSize),
		bAnywhere ? FMath::FRandRange(0.f, AreaHeight) : AreaHeight + FMath::FRandRange(0.f, 200.f));
	if (!bAnywhere)
	{
		Petal.Location -= Wind.GetSafeNormal() * FMath::FRandRange(0.f, AreaHalfSize * 0.5f);
	}
	Petal.FallSpeed = FMath::FRandRange(45.f, 90.f);
	Petal.SwayPhase = FMath::FRandRange(0.f, UE_TWO_PI);
	Petal.SwayRate = FMath::FRandRange(1.2f, 2.4f);
	Petal.Tumble = FMath::FRandRange(0.f, 360.f);
	Petal.TumbleRate = FMath::FRandRange(120.f, 320.f) * (FMath::RandBool() ? 1.f : -1.f);
	Petal.Yaw = FMath::FRandRange(0.f, 360.f);
	Petal.Size = FMath::FRandRange(2.6f, 3.8f);
}

void ADodgeAmbience::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	LogFrameTime();
	if (GetWorld()->IsPaused())
	{
		return;
	}
	// -DodgeProfileGPU: once, 12 s in, dump a GPU timing breakdown to the log.
	static const bool bProfileGPU = FParse::Param(FCommandLine::Get(), TEXT("DodgeProfileGPU"));
	static bool bProfiledGPU = false;
	if (bProfileGPU && !bProfiledGPU && GetWorld()->GetRealTimeSeconds() > 12.f && GEngine)
	{
		bProfiledGPU = true;
		GEngine->Exec(GetWorld(), TEXT("ProfileGPU"));
	}
	if (bSnow)
	{
		TickSnow(DeltaSeconds);
		return;
	}
	// Hidden petals need no moving.
	if (State.Num() == 0 || !Petals->IsVisible())
	{
		return;
	}
	const float Time = GetWorld()->GetTimeSeconds();
	FVector Camera = FVector(0.f, 0.f, 100000.f);
	if (const APlayerCameraManager* CameraManager = UGameplayStatics::GetPlayerCameraManager(this, 0))
	{
		Camera = CameraManager->GetCameraLocation();
	}
	// Gusts: the breeze swells and drops slowly.
	const float Gust = 0.7f + 0.5f * FMath::Sin(Time * 0.35f) + 0.2f * FMath::Sin(Time * 1.1f);
	for (int32 Index = 0; Index < State.Num(); ++Index)
	{
		FPetal& Petal = State[Index];
		Petal.SwayPhase += Petal.SwayRate * DeltaSeconds;
		Petal.Tumble += Petal.TumbleRate * DeltaSeconds;
		const FVector Sway(FMath::Cos(Petal.SwayPhase) * 60.f, FMath::Sin(Petal.SwayPhase * 0.7f) * 45.f, 0.f);
		Petal.Location += (Wind * Gust + Sway + FVector(0.f, 0.f, -Petal.FallSpeed)) * DeltaSeconds;
		const bool bLanded = Petal.Location.Z < DodgeArena::FloorTopZ + 1.f;
		const bool bGone = FMath::Abs(Petal.Location.X) > AreaHalfSize * 1.3f || FMath::Abs(Petal.Location.Y) > AreaHalfSize * 1.3f;
		if (bLanded || bGone)
		{
			Respawn(Petal, false);
		}
		const FRotator Rotation(Petal.Tumble, Petal.Yaw, Petal.Tumble * 0.6f);
		// Petals right in front of the lens would fill the screen: they shrink away as they come close.
		const float Near = FMath::GetMappedRangeValueClamped(FVector2D(250.f, 600.f), FVector2D(0.f, 1.f), FVector::Dist(Petal.Location, Camera));
		Transforms[Index] = FTransform(Rotation, Petal.Location, FVector(Petal.Size * Near));
	}
	// bMarkRenderStateDirty false: the instance data goes over as an update (the engine tracks each changed instance
	// and refreshes the bounds), instead of tearing down and rebuilding the whole render proxy every frame.
	Petals->BatchUpdateInstancesTransforms(0, Transforms, true, false, true);
}

// ---- Snow (level 2) ---------------------------------------------------------------------------------
// The near layer lives in a box that follows the player (flakes leaving one side come back in the other), so the
// snow is always as thick round him wherever he goes; the far layer fills a wide ring beyond it with bigger flakes,
// so it reads against the cliffs and the dark valley. Wind blows across the arena from the open (-Y) side, gusting.

namespace
{
	constexpr float NearHalf = 1500.f;
	constexpr float NearTop = 1300.f;
	constexpr float FarInner = 1500.f;
	constexpr float FarOuter = 7000.f;
	const FVector SnowWind(-70.f, 230.f, 0.f);

	FVector SnowCentre(const UObject* Context)
	{
		if (const APawn* Pawn = UGameplayStatics::GetPlayerPawn(Context, 0))
		{
			return FVector(Pawn->GetActorLocation().X, Pawn->GetActorLocation().Y, DodgeArena::FloorTopZ);
		}
		return FVector(0.f, 0.f, DodgeArena::FloorTopZ);
	}
}

void ADodgeAmbience::SetupSnow()
{
	UStaticMesh* Flake = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Dodge/Level2/Snow_Flake.Snow_Flake"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Flake)
	{
		Flake = DodgeFX::SphereMesh();
	}
	FlakeMeshScale = Flake == DodgeFX::SphereMesh() ? 0.02f : 1.f; // The engine sphere is 100 across.
	auto Setup = [this, Flake](UInstancedStaticMeshComponent* Component, float Glow)
	{
		Component->SetStaticMesh(Flake);
		// M_SnowFlake is made for instanced meshes (the shared glow material is not, and would render as the
		// default material); fall back to it only if the level 2 material is missing.
		UMaterialInterface* FlakeMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Dodge/Level2/M_SnowFlake.M_SnowFlake"),
			nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!FlakeMaterial)
		{
			FlakeMaterial = DodgeFX::GlowMaterial();
		}
		if (FlakeMaterial)
		{
			// Soft, faintly glowing specks: they read against the dark cliffs and sky, and just show over the snow.
			UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(FlakeMaterial, this);
			Material->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.75f, 0.85f, 1.f));
			Material->SetScalarParameterValue(TEXT("Glow"), Glow);
			Material->SetScalarParameterValue(TEXT("Softness"), 1.2f);
			Component->SetMaterial(0, Material);
		}
		Component->SetTranslucentSortPriority(-1);
	};
	Setup(Petals, 1.4f);
	Setup(FarFlakes, 1.1f);
	// -DodgeNoFlakes: hide the snowfall (for checking what it adds to a frame).
	if (FParse::Param(FCommandLine::Get(), TEXT("DodgeNoFlakes")))
	{
		Petals->SetVisibility(false);
		FarFlakes->SetVisibility(false);
	}
	const FVector Centre = SnowCentre(this);
	State.SetNum(NearFlakeCount);
	Transforms.SetNum(NearFlakeCount);
	for (FPetal& Flake_ : State)
	{
		RespawnFlake(Flake_, false, true, Centre);
	}
	FarState.SetNum(FarFlakeCount);
	FarTransforms.SetNum(FarFlakeCount);
	for (FPetal& Flake_ : FarState)
	{
		RespawnFlake(Flake_, true, true, Centre);
	}
	for (FTransform& T : Transforms) { T = FTransform::Identity; }
	for (FTransform& T : FarTransforms) { T = FTransform::Identity; }
	Petals->AddInstances(Transforms, false, true);
	FarFlakes->AddInstances(FarTransforms, false, true);
}

void ADodgeAmbience::RespawnFlake(FPetal& Flake, bool bFar, bool bAnywhere, const FVector& Centre)
{
	if (bFar)
	{
		const float Angle = FMath::FRandRange(0.f, UE_TWO_PI);
		const float Radius = FMath::Sqrt(FMath::FRandRange(FMath::Square(FarInner), FMath::Square(FarOuter)));
		Flake.Location = FVector(Centre.X + Radius * FMath::Cos(Angle), Centre.Y + Radius * FMath::Sin(Angle),
			bAnywhere ? FMath::FRandRange(-600.f, 3200.f) : 3200.f + FMath::FRandRange(0.f, 300.f));
		Flake.Size = FMath::FRandRange(4.5f, 8.f);
		Flake.FallSpeed = FMath::FRandRange(70.f, 120.f);
	}
	else
	{
		Flake.Location = FVector(Centre.X + FMath::FRandRange(-NearHalf, NearHalf), Centre.Y + FMath::FRandRange(-NearHalf, NearHalf),
			Centre.Z + (bAnywhere ? FMath::FRandRange(0.f, NearTop) : NearTop + FMath::FRandRange(0.f, 100.f)));
		Flake.Size = FMath::FRandRange(1.3f, 2.6f);
		Flake.FallSpeed = FMath::FRandRange(65.f, 125.f);
	}
	Flake.SwayPhase = FMath::FRandRange(0.f, UE_TWO_PI);
	Flake.SwayRate = FMath::FRandRange(0.8f, 2.f);
	Flake.Tumble = FMath::FRandRange(0.f, 360.f);
	Flake.TumbleRate = FMath::FRandRange(60.f, 200.f);
	Flake.Yaw = FMath::FRandRange(0.f, 360.f);
}

void ADodgeAmbience::TickSnow(float DeltaSeconds)
{
	// -DodgeNoFlakes (or anything else hiding them): no simulation at all, so an A/B with the flag measures it all.
	const bool bNearShown = Petals->IsVisible();
	const bool bFarShown = FarFlakes->IsVisible();
	if (!bNearShown && !bFarShown)
	{
		return;
	}
	const float Time = GetWorld()->GetTimeSeconds();
	const FVector Centre = SnowCentre(this);
	FVector Camera = FVector(0.f, 0.f, 100000.f);
	if (const APlayerCameraManager* CameraManager = UGameplayStatics::GetPlayerCameraManager(this, 0))
	{
		Camera = CameraManager->GetCameraLocation();
	}
	// Gusts: the wind swells, drops and now and then rushes.
	const float Gust = 0.75f + 0.45f * FMath::Sin(Time * 0.3f) + 0.25f * FMath::Sin(Time * 0.83f + 1.f)
		+ 0.5f * FMath::Max(0.f, FMath::Sin(Time * 0.17f + 2.f) - 0.6f) * 2.5f;
	const FVector Blow = SnowWind * Gust;
	auto Update = [&](TArray<FPetal>& Flakes, TArray<FTransform>& Out, bool bFar)
	{
		for (int32 Index = 0; Index < Flakes.Num(); ++Index)
		{
			FPetal& Flake = Flakes[Index];
			Flake.SwayPhase += Flake.SwayRate * DeltaSeconds;
			Flake.Tumble += Flake.TumbleRate * DeltaSeconds;
			const FVector Sway(FMath::Cos(Flake.SwayPhase) * 30.f, FMath::Sin(Flake.SwayPhase * 0.8f) * 30.f, 0.f);
			Flake.Location += (Blow + Sway + FVector(0.f, 0.f, -Flake.FallSpeed)) * DeltaSeconds;
			if (bFar)
			{
				const float Distance = FVector::Dist2D(Flake.Location, Centre);
				if (Flake.Location.Z < -700.f || Distance > FarOuter * 1.1f || Distance < FarInner * 0.8f)
				{
					RespawnFlake(Flake, true, false, Centre);
				}
			}
			else
			{
				// Keep to the box round the player: wrap sideways, start again at the top once landed.
				for (int32 Axis = 0; Axis < 2; ++Axis)
				{
					const float Offset = Flake.Location[Axis] - Centre[Axis];
					if (Offset > NearHalf) { Flake.Location[Axis] -= 2.f * NearHalf; }
					else if (Offset < -NearHalf) { Flake.Location[Axis] += 2.f * NearHalf; }
				}
				if (Flake.Location.Z < Centre.Z + 1.f)
				{
					RespawnFlake(Flake, false, false, Centre);
				}
			}
			// Flakes right in front of the lens would be blobs: they shrink away as they come close.
			const float Near = FMath::GetMappedRangeValueClamped(FVector2D(200.f, 500.f), FVector2D(0.f, 1.f), FVector::Dist(Flake.Location, Camera));
			Out[Index] = FTransform(FRotator(Flake.Tumble, Flake.Yaw, Flake.Tumble * 0.5f), Flake.Location, FVector(Flake.Size * Near * FlakeMeshScale));
		}
	};
	// As for the petals: an instance update, not a new render proxy every frame.
	if (bNearShown)
	{
		Update(State, Transforms, false);
		Petals->BatchUpdateInstancesTransforms(0, Transforms, true, false, true);
	}
	if (bFarShown)
	{
		Update(FarState, FarTransforms, true);
		FarFlakes->BatchUpdateInstancesTransforms(0, FarTransforms, true, false, true);
	}
}

void ADodgeAmbience::LogFrameTime()
{
	// -DodgeLogFrameTime: every 120 frames, the real frame times' median, spread and tail (for the performance goals:
	// p99 and the worst frame catch hitches the median hides). Reset with each level, so a load is never a "frame".
	static const bool bLogFrameTime = FParse::Param(FCommandLine::Get(), TEXT("DodgeLogFrameTime"));
	if (!bLogFrameTime)
	{
		return;
	}
	const double Now = FPlatformTime::Seconds();
	if (LastFrameSeconds > 0.0)
	{
		FrameTimes.Add((Now - LastFrameSeconds) * 1000.0);
	}
	LastFrameSeconds = Now;
	if (FrameTimes.Num() >= 120)
	{
		FrameTimes.Sort();
		const int32 Count = FrameTimes.Num();
		auto At = [this, Count](double Fraction) { return FrameTimes[FMath::Clamp(FMath::CeilToInt(Fraction * Count) - 1, 0, Count - 1)]; };
		UE_LOG(LogTemp, Display, TEXT("Dodge: frame time median %.1f ms (p10 %.1f, p90 %.1f, p99 %.1f, max %.1f)"),
			FrameTimes[Count / 2], FrameTimes[Count / 10], FrameTimes[Count * 9 / 10], At(0.99), FrameTimes.Last());
		FrameTimes.Reset();
	}
}
