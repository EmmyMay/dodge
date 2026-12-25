#include "DodgeLauncher.h"

#include "DodgeArenaLook.h"
#include "DodgeFX.h"
#include "DodgeGameMode.h"
#include "DodgeNinjaAnimInstance.h"

#include "Animation/AnimationAsset.h"
#include "Animation/AnimSequenceBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	const FLinearColor PedestalIdleColor(0.45f, 0.3f, 0.1f); // Dull gold until a throw is readied.
	constexpr float PedestalHeight = 40.f;
	const FRotator NinjaBaseRotation(0.f, -90.f, 0.f);
	constexpr int32 DazeGlintCount = 5;
	/** The kick-back's colours: ember red-orange (as ADodgePickup::GetColor) and a soft gold. */
	const FLinearColor EmberColor(1.f, 0.32f, 0.12f);
	const FLinearColor GlintGold(1.f, 0.72f, 0.32f);
	const FName ThrowSlot(TEXT("DefaultSlot"));
}

ADodgeLauncher::ADodgeLauncher()
{
	PrimaryActorTick.bCanEverTick = true;

	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> ShapeMaterial(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	// The Mixamo "Ninja" with its own Mixamo animations (Tools/import_ninja.py makes them).
	static ConstructorHelpers::FObjectFinder<USkeletalMesh> NinjaMesh(TEXT("/Game/Dodge/Ninja/SK_Ninja.SK_Ninja"));
	static ConstructorHelpers::FObjectFinder<UAnimationAsset> Idle(TEXT("/Game/Dodge/Ninja/A_Ninja_Idle.A_Ninja_Idle"));
	static ConstructorHelpers::FObjectFinder<UAnimationAsset> Throw(TEXT("/Game/Dodge/Ninja/A_Ninja_Throw.A_Ninja_Throw"));

	Pedestal = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Pedestal"));
	Pedestal->SetupAttachment(RootComponent);
	Pedestal->SetRelativeLocation(FVector(0.f, 0.f, PedestalHeight * 0.5f));
	Pedestal->SetRelativeScale3D(FVector(1.3f, 1.3f, PedestalHeight / 100.f));
	Pedestal->SetCollisionProfileName(TEXT("BlockAll"));
	if (CubeMesh.Succeeded())
	{
		Pedestal->SetStaticMesh(CubeMesh.Object);
	}
	if (ShapeMaterial.Succeeded())
	{
		Pedestal->SetMaterial(0, ShapeMaterial.Object);
	}

	// Stone base (Pedestal), a glowing band, then a lacquered plate the ninja stands on.
	auto MakeLayer = [this](const TCHAR* Name, float Z, const FVector& Size)
	{
		UStaticMeshComponent* Layer = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Layer->SetupAttachment(RootComponent);
		Layer->SetRelativeLocation(FVector(0.f, 0.f, Z));
		Layer->SetRelativeScale3D(Size / 100.f);
		Layer->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		if (CubeMesh.Succeeded())
		{
			Layer->SetStaticMesh(CubeMesh.Object);
		}
		return Layer;
	};
	Pedestal->SetRelativeLocation(FVector(0.f, 0.f, (PedestalHeight - 14.f) * 0.5f));
	Pedestal->SetRelativeScale3D(FVector(1.4f, 1.4f, (PedestalHeight - 14.f) / 100.f));
	PedestalBand = MakeLayer(TEXT("PedestalBand"), PedestalHeight - 11.f, FVector(126.f, 126.f, 6.f));
	PedestalTop = MakeLayer(TEXT("PedestalTop"), PedestalHeight - 4.f, FVector(132.f, 132.f, 8.f));
	PedestalModel = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PedestalModel"));
	PedestalModel->SetupAttachment(RootComponent);
	PedestalModel->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PedestalModel->SetGenerateOverlapEvents(false);
	PedestalModel->SetHiddenInGame(true);

	Ninja = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Ninja"));
	Ninja->SetupAttachment(RootComponent);
	Ninja->SetRelativeLocationAndRotation(FVector(0.f, 0.f, PedestalHeight), FRotator(0.f, -90.f, 0.f));
	Ninja->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	// A small graph made in code: the idle loop, the throw blended in and out over it, and the head turning to follow.
	Ninja->SetAnimationMode(EAnimationMode::AnimationBlueprint);
	Ninja->SetAnimInstanceClass(UDodgeNinjaAnimInstance::StaticClass());
	if (NinjaMesh.Succeeded())
	{
		Ninja->SetSkeletalMeshAsset(NinjaMesh.Object);
	}

	IdleAnimation = Idle.Object;
	ThrowAnimation = Throw.Object;

	auto MakeDazePart = [this](const FString& Name)
	{
		UStaticMeshComponent* Part = CreateDefaultSubobject<UStaticMeshComponent>(*Name);
		Part->SetupAttachment(RootComponent);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetGenerateOverlapEvents(false);
		Part->SetCastShadow(false);
		Part->SetHiddenInGame(true);
		return Part;
	};
	for (int32 Index = 0; Index < DazeGlintCount; ++Index)
	{
		DazeGlints.Add(MakeDazePart(FString::Printf(TEXT("DazeGlint%d"), Index)));
	}
	DazeOrbit = MakeDazePart(TEXT("DazeOrbit"));
}

void ADodgeLauncher::BeginPlay()
{
	Super::BeginPlay();

	// Megascans stone for the base, red lacquer with a gold rim on top, and the band that lights up in the colour
	// of the weapon being readied.
	if (UMaterialInterface* Stone = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Dodge/Fab/stone_wall/MI_stone_wall_surface.MI_stone_wall_surface")))
	{
		UMaterialInstanceDynamic* StoneMaterial = Pedestal->CreateDynamicMaterialInstance(0, Stone);
		StoneMaterial->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.5f, 0.48f, 0.46f));
		StoneMaterial->SetScalarParameterValue(TEXT("Tiling"), 120.f);
	}
	if (UMaterialInstanceDynamic* Lacquer = PedestalTop->CreateDynamicMaterialInstance(0, DodgeFX::SurfaceMaterial()))
	{
		Lacquer->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.3f, 0.02f, 0.015f));
		Lacquer->SetScalarParameterValue(TEXT("Roughness"), 0.28f);
		Lacquer->SetScalarParameterValue(TEXT("Metallic"), 0.f);
	}
	PedestalMaterial = PedestalBand->CreateDynamicMaterialInstance(0, DodgeFX::SurfaceMaterial());
	if (PedestalMaterial)
	{
		PedestalMaterial->SetVectorParameterValue(TEXT("Color"), PedestalIdleColor);
		PedestalMaterial->SetScalarParameterValue(TEXT("Roughness"), 0.35f);
		PedestalMaterial->SetScalarParameterValue(TEXT("Metallic"), 1.f);
	}

	ApplyLook();

	// The knock-out glints: tiny four-point stars, alternately gold and warm white, on a hair-thin ember orbit.
	// Additive and kept dim: the scene's exposure is high, and they should glint, not glare.
	UMaterialInterface* Additive = DodgeFX::AdditiveMaterial();
	UStaticMesh* Star = DodgeFX::WeaponMesh(TEXT("Shuriken_Edge"));
	for (int32 Index = 0; Index < DazeGlints.Num(); ++Index)
	{
		DazeGlints[Index]->SetStaticMesh(Star ? Star : DodgeFX::SphereMesh());
		UMaterialInstanceDynamic* Glint = Additive ? DazeGlints[Index]->CreateDynamicMaterialInstance(0, Additive) : nullptr;
		if (Glint)
		{
			Glint->SetVectorParameterValue(TEXT("Color"), Index % 2 ? FLinearColor(1.f, 0.9f, 0.72f) : GlintGold);
			Glint->SetScalarParameterValue(TEXT("Glow"), 1.f);
			Glint->SetScalarParameterValue(TEXT("Fade"), 0.f);
		}
		DazeMaterials.Add(Glint);
	}
	DazeOrbit->SetStaticMesh(DodgeFX::WeaponMesh(TEXT("FX_Torus")));
	if (UMaterialInstanceDynamic* Orbit = Additive ? DazeOrbit->CreateDynamicMaterialInstance(0, Additive) : nullptr)
	{
		Orbit->SetVectorParameterValue(TEXT("Color"), EmberColor);
		Orbit->SetScalarParameterValue(TEXT("Glow"), 0.8f);
		Orbit->SetScalarParameterValue(TEXT("Fade"), 0.f);
		DazeMaterials.Add(Orbit);
	}

	ReturnToIdle();
	LookSeed = FMath::FRandRange(0.f, 10.f);
	if (const UDodgeNinjaAnimInstance* Animation = Cast<UDodgeNinjaAnimInstance>(Ninja->GetAnimInstance()))
	{
		static bool bLogged = false;
		if (!bLogged)
		{
			bLogged = true;
			UE_LOG(LogTemp, Display, TEXT("Dodge ninja look bones: spine %s, neck %s, head %s"),
				*Animation->SpineBone.ToString(), *Animation->NeckBone.ToString(), *Animation->HeadBone.ToString());
		}
	}
	SetActorRotation(FRotator(0.f, GetActorRotation().Yaw, 0.f));
}

void ADodgeLauncher::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (KnockedOutUntil > GetWorld()->GetTimeSeconds() || bKnockOutShown)
	{
		UpdateKnockOut(DeltaSeconds);
	}

	UpdateLook(DeltaSeconds);

	// While charging, pulse the pedestal between dark and the colour of what is coming.
	if (bCharging && PedestalMaterial)
	{
		ChargeTime += DeltaSeconds;
		const float Pulse = 0.5f + 0.5f * FMath::Sin(ChargeTime * 25.f);
		const FLinearColor Glow = FMath::Lerp(PedestalIdleColor, ADodgeProjectile::GetColor(PendingType), 0.4f + 0.6f * Pulse);
		PedestalMaterial->SetVectorParameterValue(TEXT("Color"), Glow);
		PedestalMaterial->SetScalarParameterValue(TEXT("Glow"), 0.9f * Pulse);
	}
}

void ADodgeLauncher::ChargeShot(EDodgeProjectileType InType, float InSpeedMultiplier, float WindUpSeconds)
{
	if (bCharging || IsStunned() || bFrozen)
	{
		return;
	}

	bCharging = true;
	ChargeTime = 0.f;
	ADodgeGameMode::PlayDodgeSoundAt(this, EDodgeSound::Draw, GetActorLocation() + FVector(0.f, 0.f, 120.f), 0.55f);
	PendingType = InType;
	PendingSpeedMultiplier = InSpeedMultiplier;

	const float WindUp = FMath::Max(WindUpSeconds, 0.05f);
	GetWorldTimerManager().SetTimer(FireTimer, this, &ADodgeLauncher::Fire, WindUp, false);

	// Start the throwing motion so the hand comes through just as the weapon is released.
	const float AnimationDelay = WindUp - ThrowAnimationLead;
	if (AnimationDelay > 0.f)
	{
		GetWorldTimerManager().SetTimer(AnimationTimer, FTimerDelegate::CreateUObject(this, &ADodgeLauncher::StartThrowAnimation, 0.f),
			AnimationDelay, false);
	}
	else
	{
		StartThrowAnimation(-AnimationDelay);
	}
}

void ADodgeLauncher::Stun(float Seconds)
{
	// Smoke in the face: the ninja jerks back from it.
	if (!IsStunned())
	{
		FlinchVelocity += 280.f;
	}
	StunnedUntil = GetWorld()->GetTimeSeconds() + Seconds;
	if (bCharging)
	{
		bCharging = false;
		GetWorldTimerManager().ClearTimer(FireTimer);
		GetWorldTimerManager().ClearTimer(AnimationTimer);
		if (PedestalMaterial)
		{
			PedestalMaterial->SetVectorParameterValue(TEXT("Color"), PedestalIdleColor);
			PedestalMaterial->SetScalarParameterValue(TEXT("Glow"), 0.f);
		}
		ReturnToIdle();
	}
}

bool ADodgeLauncher::IsStunned() const
{
	return GetWorld() && GetWorld()->GetTimeSeconds() < StunnedUntil;
}

FVector ADodgeLauncher::GetChestLocation() const
{
	// The ninja is about 175 cm tall, standing on the pedestal.
	return GetActorLocation() + FVector(0.f, 0.f, PedestalHeight + 128.f);
}

float ADodgeLauncher::GetKnockOutRemaining() const
{
	return GetWorld() ? FMath::Max(0.f, KnockedOutUntil - GetWorld()->GetTimeSeconds()) : 0.f;
}

void ADodgeLauncher::Stagger(float Seconds, const FVector& From)
{
	Stun(Seconds);
	KnockedOutUntil = FMath::Max(KnockedOutUntil, GetWorld()->GetTimeSeconds() + Seconds);
	KnockOutAge = 0.f;
	bKnockOutShown = true;
	FlinchVelocity += 420.f;
	const FVector Chest = GetChestLocation();
	const FVector Away = (Chest - From).GetSafeNormal2D();
	DodgeFX::Sparks(this, Chest, Away + FVector(0.f, 0.f, 0.5f), FLinearColor(0.62f, 0.72f, 1.f), 10, 700.f, 0.5f);
}

void ADodgeLauncher::SetFrozen(bool bFreeze)
{
	if (bFreeze == bFrozen)
	{
		return;
	}
	bFrozen = bFreeze;
	FTimerManager& Timers = GetWorldTimerManager();
	const float Now = GetWorld()->GetTimeSeconds();
	if (bFreeze)
	{
		FrozenAtTime = Now;
		CustomTimeDilation = 0.02f;
		Timers.PauseTimer(FireTimer);
		Timers.PauseTimer(AnimationTimer);
		return;
	}
	CustomTimeDilation = 1.f;
	Timers.UnPauseTimer(FireTimer);
	Timers.UnPauseTimer(AnimationTimer);
	// The stun and daze clocks are world time: give back what the freeze took.
	const float Held = FMath::Max(0.f, Now - FrozenAtTime);
	if (StunnedUntil > FrozenAtTime)
	{
		StunnedUntil += Held;
	}
	if (KnockedOutUntil > FrozenAtTime)
	{
		KnockedOutUntil += Held;
	}
}

void ADodgeLauncher::KnockOut(float Seconds, const FVector& HitLocation, const FVector& HitDirection)
{
	Stun(Seconds);
	KnockedOutUntil = FMath::Max(KnockedOutUntil, GetWorld()->GetTimeSeconds() + Seconds);
	KnockOutAge = 0.f;
	bKnockOutShown = true;

	// The beat: a ringing clang, one brief warm flash, and sparks that arc up and back out into the arena and fall.
	const FVector Back = -HitDirection.GetSafeNormal2D();
	ADodgeGameMode::PlayDodgeSoundAt(this, EDodgeSound::Clang, HitLocation, 1.f, 0.8f);
	ADodgeGameMode::PlayDodgeSoundAt(this, EDodgeSound::Hit, HitLocation, 0.5f, 1.1f);
	DodgeFX::Flash(this, HitLocation, EmberColor * 0.55f, 70.f, 0.12f);
	DodgeFX::Sparks(this, HitLocation, Back + FVector(0.f, 0.f, 0.7f), EmberColor, 14, 760.f, 0.6f);
	DodgeFX::Sparks(this, HitLocation, Back + FVector(0.f, 0.f, 0.4f), GlintGold, 7, 1050.f, 0.45f);
}

void ADodgeLauncher::UpdateKnockOut(float DeltaSeconds)
{
	const float Left = GetKnockOutRemaining();
	if (Left <= 0.f)
	{
		bKnockOutShown = false;
		Ninja->SetRelativeRotation(NinjaBaseRotation);
		for (UStaticMeshComponent* Glint : DazeGlints)
		{
			Glint->SetHiddenInGame(true);
		}
		DazeOrbit->SetHiddenInGame(true);
		if (PedestalMaterial && !bCharging)
		{
			PedestalMaterial->SetVectorParameterValue(TEXT("Color"), PedestalIdleColor);
			PedestalMaterial->SetScalarParameterValue(TEXT("Glow"), 0.f);
		}
		return;
	}
	KnockOutAge += DeltaSeconds;

	// Reel back from the blow on a damped spring, then sway gently, groggy, settling as it comes round.
	const float Reel = 15.f * FMath::Exp(-KnockOutAge * 4.5f) * FMath::Cos(KnockOutAge * 8.f);
	const float Settle = FMath::Clamp(Left / 0.8f, 0.f, 1.f) * FMath::Clamp(KnockOutAge / 0.6f, 0.f, 1.f);
	const float Sway = 4.f * Settle * FMath::Sin(KnockOutAge * 2.4f);
	const float Nod = 2.5f * Settle * FMath::Sin(KnockOutAge * 1.7f + 1.f);
	// Leaning back means the head goes the way the ninja does not face (-X): pick the sign that does that.
	FQuat Lean(FVector(0.f, 1.f, 0.f), FMath::DegreesToRadians(Reel + Nod));
	if ((Lean.RotateVector(FVector::UpVector).X > 0.f) == ((Reel + Nod) > 0.f))
	{
		Lean = Lean.Inverse();
	}
	const FQuat SideSway(FVector(1.f, 0.f, 0.f), FMath::DegreesToRadians(Sway));
	Ninja->SetRelativeRotation(Lean * SideSway * NinjaBaseRotation.Quaternion());

	// The pedestal band glows ember at the blow and cools.
	if (PedestalMaterial && !bCharging)
	{
		const float Heat = FMath::Exp(-KnockOutAge * 3.f);
		PedestalMaterial->SetVectorParameterValue(TEXT("Color"), FMath::Lerp(PedestalIdleColor, EmberColor, Heat));
		PedestalMaterial->SetScalarParameterValue(TEXT("Glow"), 0.5f * Heat);
	}

	// Glints circle the head on a slowly tilting orbit, twinkling; they gather in quickly and thin out at the end.
	static const FName HeadBone(TEXT("Head"));
	FVector Head = Ninja->DoesSocketExist(HeadBone) ? Ninja->GetSocketLocation(HeadBone)
		: GetActorLocation() + FVector(0.f, 0.f, PedestalHeight + 160.f);
	const FVector Centre = Head + FVector(0.f, 0.f, 30.f);
	const float Appear = FMath::SmoothStep(0.f, 1.f, FMath::Clamp(KnockOutAge / 0.35f, 0.f, 1.f));
	const float Leave = FMath::SmoothStep(0.f, 1.f, FMath::Clamp(Left / 0.7f, 0.f, 1.f));
	const float Visible = Appear * Leave;
	const float Radius = 27.f * (0.6f + 0.4f * Appear);
	const FQuat Tilt = FQuat(FVector::UpVector, KnockOutAge * 0.9f) * FQuat(FVector::ForwardVector, FMath::DegreesToRadians(16.f));
	for (int32 Index = 0; Index < DazeGlints.Num(); ++Index)
	{
		const float Angle = KnockOutAge * 3.4f + Index * UE_TWO_PI / DazeGlints.Num();
		const FVector Offset = Tilt.RotateVector(FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * Radius);
		const float Twinkle = 0.7f + 0.3f * FMath::Sin(KnockOutAge * 9.f + Index * 1.9f);
		UStaticMeshComponent* Glint = DazeGlints[Index];
		Glint->SetHiddenInGame(false);
		Glint->SetWorldLocationAndRotation(Centre + Offset, FRotator(0.f, KnockOutAge * 260.f + Index * 40.f, 0.f));
		// The star mesh is 100 cm across: these are about 8 cm.
		Glint->SetWorldScale3D(FVector(0.08f * Twinkle * FMath::Max(Visible, 0.01f)));
		if (DazeMaterials.IsValidIndex(Index) && DazeMaterials[Index])
		{
			DazeMaterials[Index]->SetScalarParameterValue(TEXT("Fade"), 0.75f * Visible * Twinkle);
		}
	}
	DazeOrbit->SetHiddenInGame(DazeOrbit->GetStaticMesh() == nullptr);
	DazeOrbit->SetWorldLocationAndRotation(Centre, Tilt.Rotator());
	DazeOrbit->SetWorldScale3D(FVector(Radius / 50.f));
	if (DazeMaterials.IsValidIndex(DazeGlints.Num()) && DazeMaterials[DazeGlints.Num()])
	{
		DazeMaterials[DazeGlints.Num()]->SetScalarParameterValue(TEXT("Fade"), 0.22f * Visible);
	}
}

void ADodgeLauncher::StartThrowAnimation(float StartAt)
{
	// Blended in from the stance (no snap), however far into the throw a short wind-up has to start it.
	UAnimSequenceBase* Throw = Cast<UAnimSequenceBase>(ThrowAnimation);
	// The throw runs at its own tempo whatever the rank's idle does, so the release stays on the beat.
	Ninja->GlobalAnimRateScale = 1.f;
	if (UAnimInstance* Animation = Ninja->GetAnimInstance(); Animation && Throw)
	{
		Animation->PlaySlotAnimationAsDynamicMontage(Throw, ThrowSlot, StartAt > 0.3f ? 0.12f : 0.22f, 0.4f, 1.f, 1, -1.f,
			FMath::Max(StartAt, 0.f));
	}
}

void ADodgeLauncher::ReturnToIdle()
{
	// The idle loop never stops under the throw, so settling back is just the throw fading out.
	if (UAnimInstance* Animation = Ninja->GetAnimInstance())
	{
		Animation->StopSlotAnimation(0.45f, ThrowSlot);
	}
	Ninja->GlobalAnimRateScale = IdleRate;
}

void ADodgeLauncher::UpdateLook(float DeltaSeconds)
{
	UWorld* World = GetWorld();
	const float Now = World->GetTimeSeconds();
	APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	const bool bKnockedOut = GetKnockOutRemaining() > 0.f;
	const bool bBlinded = IsStunned() && !bKnockedOut;

	// The body turns after James with a little weight (fast while readying a throw, so the aim reads); the head and
	// chest turn first and make up the rest. Knocked out, nothing tracks; blinded by smoke, the head searches about.
	float Look = 0.f;
	if (Player && !bKnockedOut && !bBlinded)
	{
		const FVector ToPlayer = Player->GetActorLocation() - GetActorLocation();
		if (!ToPlayer.IsNearlyZero())
		{
			const float Wanted = ToPlayer.Rotation().Yaw;
			const float TurnSpeed = bCharging ? 9.f : 2.2f;
			const FRotator Body = FMath::RInterpTo(GetActorRotation(), FRotator(0.f, Wanted, 0.f), DeltaSeconds, TurnSpeed);
			SetActorRotation(Body);
			Look = FMath::Clamp(FRotator::NormalizeAxis(Wanted - Body.Yaw), -75.f, 75.f);
		}
	}
	else if (bBlinded)
	{
		Look = 55.f * FMath::Sin(Now * 1.3f + LookSeed) * FMath::Sin(Now * 0.47f + 2.f * LookSeed);
	}
	// Mid-throw the clip aims the body itself: let the look ease off.
	const bool bThrowing = Ninja->GetAnimInstance() && Ninja->GetAnimInstance()->IsAnyMontagePlaying();
	LookYaw = FMath::FInterpTo(LookYaw, Look * (bThrowing ? 0.35f : 1.f), DeltaSeconds, 6.f);

	// A flinch when smoke or a blade lands, settling on a spring; blinded, a slight hunch, coughing in the smoke.
	FlinchVelocity += (-90.f * Flinch - 11.f * FlinchVelocity) * DeltaSeconds;
	Flinch += FlinchVelocity * DeltaSeconds;
	// Coughing: short forward jerks, a couple of times a second, over a hunch.
	const float Cough = FMath::Pow(FMath::Max(0.f, FMath::Sin(Now * 9.f + LookSeed)), 6.f) * FMath::Max(0.f, FMath::Sin(Now * 1.7f));
	const float Hunch = bBlinded ? -11.f - 9.f * Cough : 0.f;
	Bend = FMath::FInterpTo(Bend, Hunch, DeltaSeconds, 10.f);

	if (UDodgeNinjaAnimInstance* Animation = Cast<UDodgeNinjaAnimInstance>(Ninja->GetAnimInstance()))
	{
		Animation->LookYaw = LookYaw;
		Animation->BendBack = Bend + Flinch + Posture;
	}
}

void ADodgeLauncher::Fire()
{
	bCharging = false;
	if (PedestalMaterial)
	{
		PedestalMaterial->SetVectorParameterValue(TEXT("Color"), PedestalIdleColor);
		PedestalMaterial->SetScalarParameterValue(TEXT("Glow"), 0.f);
	}
	GetWorldTimerManager().SetTimer(AnimationTimer, this, &ADodgeLauncher::ReturnToIdle, FollowThroughSeconds, false);

	APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	UWorld* World = GetWorld();
	if (!Player || !World)
	{
		return;
	}

	const float ThrowPitch = PendingType == EDodgeProjectileType::Kunai ? 1.25f
		: PendingType == EDodgeProjectileType::Skimmer ? 0.85f
		: PendingType == EDodgeProjectileType::Fuma ? 0.6f : 1.f;
	ADodgeGameMode::PlayDodgeSoundAt(this, EDodgeSound::Throw, GetActorLocation() + FVector(0.f, 0.f, 150.f), 0.8f, ThrowPitch);

	const float Height = DodgeArena::FloorTopZ + ADodgeProjectile::GetFlightHeight(PendingType);
	const float Speed = ADodgeProjectile::GetBaseSpeed(PendingType) * PendingSpeedMultiplier;

	FVector Start = GetActorLocation() + GetActorForwardVector() * 110.f;
	Start.Z = Height;

	// Aim where the player is heading, by a random amount, so running in a straight line is not safe.
	FVector Target = Player->GetActorLocation();
	FVector PlayerVelocity = Player->GetVelocity();
	// Shadow Clone hook (owned by the power-ups work): about half the throws go at one of James's smoky decoys
	// instead, aimed straight at it (it stands still). See ADodgeGameMode::PickDecoyTarget.
	if (ADodgeGameMode* Decoys = World->GetAuthGameMode<ADodgeGameMode>(); Decoys && Decoys->PickDecoyTarget(Target)) { PlayerVelocity = FVector::ZeroVector; }
	PlayerVelocity.Z = 0.f;
	const float FlightTime = FVector::Dist2D(Start, Target) / Speed;
	Target += PlayerVelocity * FlightTime * FMath::FRandRange(0.f, MaxLead);
	Target.Z = Height;

	const FVector Direction = (Target - Start).GetSafeNormal();

	FActorSpawnParameters Params;
	Params.Owner = this;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	if (ADodgeProjectile* Projectile = World->SpawnActor<ADodgeProjectile>(ADodgeProjectile::StaticClass(), Start, Direction.Rotation(), Params))
	{
		Projectile->SetThrower(this); // So a kick-back can send it home.
		Projectile->Launch(PendingType, Direction * Speed);
	}
	// A flash and a few sparks off the hand as the weapon leaves it.
	const FLinearColor Color = ADodgeProjectile::GetColor(PendingType);
	DodgeFX::Flash(this, Start, Color, 70.f, 0.12f);
	DodgeFX::Sparks(this, Start, Direction, Color, 5, 500.f, 0.7f);
}

void ADodgeLauncher::ApplyLook()
{
	if (!DodgeArenaLook::IsEnabled())
	{
		return;
	}
	const ADodgeGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<ADodgeGameMode>() : nullptr;
	const int32 Level = GameMode ? GameMode->GetLevelNumber() : 1;
	const int32 Slot = DodgeArenaLook::RingSlotAt(GetActorLocation());

	// The pedestal: the level's carved model over the (now hidden) collision block, the warning band in its Band slot.
	const DodgeArenaLook::FNinjaLook& Look = DodgeArenaLook::NinjaLookFor(Level, Slot);
	// Masters stand on their own gold-trimmed plinth in the second look pass (on the first, the ordinary model in
	// black lacquer).
	UStaticMesh* MasterModel = Look.bMasterPlinth && DodgeArenaLook::IsSecondPass() ? DodgeArenaLook::PedestalMesh(Level, true) : nullptr;
	if (UStaticMesh* Model = MasterModel ? MasterModel : DodgeArenaLook::PedestalMesh(Level))
	{
		PedestalModel->SetStaticMesh(Model);
		PedestalModel->SetRelativeLocation(FVector::ZeroVector);
		const TArray<FStaticMaterial>& Slots = Model->GetStaticMaterials();
		for (int32 Index = 0; Index < Slots.Num(); ++Index)
		{
			FName SlotName = Slots[Index].MaterialSlotName;
			if (!MasterModel && Look.bMasterPlinth && SlotName == FName(TEXT("PedLacquer")))
			{
				SlotName = FName(TEXT("PedLacquerBlack"));
			}
			UMaterialInterface* Material = SlotName == FName(TEXT("Band")) ? static_cast<UMaterialInterface*>(PedestalMaterial)
				: DodgeArenaLook::PedestalSurface(Level, SlotName);
			if (Material)
			{
				PedestalModel->SetMaterial(Index, Material);
			}
		}
		PedestalModel->SetHiddenInGame(false);
		// The block keeps its collision; only its look goes.
		Pedestal->SetVisibility(false);
		PedestalTop->SetVisibility(false);
		PedestalBand->SetVisibility(false);
	}

	// The thrower's rank: its colours, size, stance and idle tempo, and where in its idle it starts, so no two move
	// together.
	if (UMaterialInterface* Suit = DodgeArenaLook::NinjaMaterial(Level, Slot))
	{
		for (int32 Index = 0; Index < Ninja->GetNumMaterials(); ++Index)
		{
			Ninja->SetMaterial(Index, Suit);
		}
	}
	Ninja->SetRelativeScale3D(FVector(Look.Scale));
	Posture = Look.Posture;
	IdleRate = Look.IdleRate;
	Ninja->GlobalAnimRateScale = IdleRate;
	if (Ninja->GetAnimInstance())
	{
		// Each thrower a different way into its loop (the idle clip is 3.3 s).
		const float Offset = 0.41f * Slot + FMath::FRandRange(0.f, 0.35f);
		Ninja->TickAnimation(Offset, false);
	}
	UE_LOG(LogTemp, Verbose, TEXT("Dodge thrower %d: %s"), Slot, Look.Name);
}
