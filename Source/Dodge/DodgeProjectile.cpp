#include "DodgeProjectile.h"

#include "DodgeCharacter.h"
#include "DodgeFX.h"
#include "DodgeHero.h"
#include "DodgeGameMode.h"
#include "DodgeLauncher.h"
#include "DodgePickup.h"
#include "DodgePlayerController.h"
#include "DodgePowerFX.h"
#include "EngineUtils.h"
#include "Components/SceneComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	/** Kick-back only spends a kick on a weapon that would strike: predicted to pass closer than this (cm, surface to surface). */
	constexpr float KickThreatGap = 30.f;
	/** A returned weapon flies home this much faster than it came, within these speeds (cm/s). */
	constexpr float ReturnSpeedScale = 1.35f;
	constexpr float MinReturnSpeed = 2000.f;
	constexpr float MaxReturnSpeed = 3600.f;

	// The outline (see InkShells), in world cm past the weapon's edge: on the stone courtyard a thin dark line with
	// the colour band glowing outside it (light reads on dark); on level 2's bright snow the other way round, the
	// colour hugging the weapon inside a wider dark edge. Then how bright the band glows, and how much brighter it
	// gets close to the player (and from how far).
	constexpr float InnerWidth = 3.5f;
	constexpr float OuterWidth = 7.5f;
	constexpr float SnowOuterWidth = 7.f;
	constexpr float RimGlow = 1.6f;
	constexpr float RimNearBoost = 1.3f;
	constexpr float RimNearFull = 250.f;
	constexpr float RimNearFrom = 900.f;
	const FLinearColor Ink(0.008f, 0.008f, 0.01f);
}

ADodgeProjectile::ADodgeProjectile()
{
	PrimaryActorTick.bCanEverTick = true;

	Collision = CreateDefaultSubobject<USphereComponent>(TEXT("Collision"));
	Collision->InitSphereRadius(22.f);
	// Projectiles pass through everything; they only react when they touch the player.
	Collision->SetCollisionProfileName(TEXT("OverlapAllDynamic"));
	Collision->SetGenerateOverlapEvents(true);
	RootComponent = Collision;

	Visual = CreateDefaultSubobject<USceneComponent>(TEXT("Visual"));
	Visual->SetupAttachment(Collision);

	static const TCHAR* WeaponNames[] = { TEXT("Shuriken"), TEXT("Kunai"), TEXT("Skimmer"), TEXT("Fuma") };
	static const TCHAR* PartNames[] = { TEXT("Steel"), TEXT("Edge"), TEXT("Wrap") };
	for (const TCHAR* Weapon : WeaponNames)
	{
		for (const TCHAR* Part : PartNames)
		{
			const FString Name = FString::Printf(TEXT("%s_%s"), Weapon, Part);
			const FString Path = FString::Printf(TEXT("/Game/Dodge/Weapons/%s.%s"), *Name, *Name);
			ConstructorHelpers::FObjectFinder<UStaticMesh> Mesh(*Path);
			WeaponMeshes.Add(Mesh.Object);
		}
	}
	SteelPart = MakePart(TEXT("SteelPart"), WeaponMeshes[0], nullptr);
	EdgePart = MakePart(TEXT("EdgePart"), WeaponMeshes[1], nullptr);
	WrapPart = MakePart(TEXT("WrapPart"), WeaponMeshes[2], nullptr);
	for (int32 Index = 0; Index < 3; ++Index)
	{
		InkShells.Add(MakeShell(FName(*FString::Printf(TEXT("InkShell%d"), Index))));
		RimShells.Add(MakeShell(FName(*FString::Printf(TEXT("RimShell%d"), Index))));
	}

	// A glowing streak behind the weapon, so you can read its path at a glance.
	Trail = CreateDefaultSubobject<UDodgeTrailComponent>(TEXT("Trail"));
	Trail->SetupAttachment(Collision);

	ReturnGlow = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ReturnGlow"));
	ReturnGlow->SetupAttachment(Collision);
	ReturnGlow->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ReturnGlow->SetGenerateOverlapEvents(false);
	ReturnGlow->SetCastShadow(false);
	ReturnGlow->SetVisibility(false);

	Movement = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("Movement"));
	Movement->UpdatedComponent = Collision;
	Movement->ProjectileGravityScale = 0.f;
	Movement->bShouldBounce = false;
	Movement->InitialSpeed = 0.f;
	Movement->MaxSpeed = 0.f; // 0 means no speed limit.

	InitialLifeSpan = 6.f;
}

UStaticMeshComponent* ADodgeProjectile::MakePart(FName Name, UStaticMesh* Mesh, UMaterialInterface* Material)
{
	UStaticMeshComponent* Part = CreateDefaultSubobject<UStaticMeshComponent>(Name);
	Part->SetupAttachment(Visual);
	Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Part->SetGenerateOverlapEvents(false);
	if (Mesh)
	{
		Part->SetStaticMesh(Mesh);
	}
	if (Material)
	{
		Part->SetMaterial(0, Material);
	}
	return Part;
}

UStaticMeshComponent* ADodgeProjectile::MakeShell(FName Name)
{
	UStaticMeshComponent* Shell = MakePart(Name, nullptr, nullptr);
	// Back faces only: the hull shows just outside the weapon's own silhouette, never over its face.
	Shell->bReverseCulling = true;
	Shell->SetCastShadow(false);
	Shell->SetVisibility(false);
	return Shell;
}

void ADodgeProjectile::SetupOutline()
{
	const bool bKunai = Type == EDodgeProjectileType::Kunai;
	const float ModelScale = FMath::Max(Visual->GetRelativeScale3D().X, 0.01f);
	const ADodgeGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<ADodgeGameMode>() : nullptr;
	const bool bSnow = GameMode && GameMode->GetLevelNumber() == 2;
	const float InkWidth = bSnow ? SnowOuterWidth : InnerWidth;
	const float RimWidth = bSnow ? InnerWidth : OuterWidth;
	// How much larger a part's hull must be for its outline to stand Width cm proud of a half-size of Half (model cm).
	auto Grow = [ModelScale](float Half, float Width) { return 1.f + Width / (FMath::Max(Half, 0.2f) * ModelScale); };
	// The kunai's parts across (Y) and through (Z), in model cm (Tools/make_weapons.py): steel body and ring, the flat
	// blade's bevel, the cord grip. Its length grows only enough to cap the point.
	static const FVector2D KunaiHalf[] = { FVector2D(1.86f, 2.95f), FVector2D(3.39f, 0.5f), FVector2D(1.23f, 1.23f) };
	UStaticMeshComponent* Parts[] = { SteelPart, EdgePart, WrapPart };
	for (int32 Index = 0; Index < 3; ++Index)
	{
		// The stars' bevel is their whole outline; the kunai needs every part (blade, grip and ring).
		const bool bUse = (bKunai || Index == 1) && Parts[Index]->GetStaticMesh();
		for (UStaticMeshComponent* Shell : { InkShells[Index].Get(), RimShells[Index].Get() })
		{
			Shell->SetVisibility(bUse);
			if (bUse && Shell->GetStaticMesh() != Parts[Index]->GetStaticMesh())
			{
				Shell->SetStaticMesh(Parts[Index]->GetStaticMesh());
			}
		}
		if (!bUse)
		{
			continue;
		}
		FVector InkScale;
		FVector RimScale;
		if (bKunai)
		{
			InkScale = FVector(Grow(26.f, InkWidth), Grow(KunaiHalf[Index].X, InkWidth), Grow(KunaiHalf[Index].Y, InkWidth));
			RimScale = FVector(Grow(26.f, RimWidth), Grow(KunaiHalf[Index].X, RimWidth), Grow(KunaiHalf[Index].Y, RimWidth));
		}
		else
		{
			constexpr float StarRadius = 50.f;
			InkScale = FVector(Grow(StarRadius, InkWidth), Grow(StarRadius, InkWidth), 1.6f);
			RimScale = FVector(Grow(StarRadius, RimWidth), Grow(StarRadius, RimWidth), 2.2f);
		}
		InkShells[Index]->SetRelativeScale3D(InkScale);
		RimShells[Index]->SetRelativeScale3D(RimScale);
		Paint(InkShells[Index], Ink, 0.f, 0.f, 1.f);
		Paint(RimShells[Index], GetColor(Type), RimGlow, 0.f, 1.f);
	}
	RimMaterials.Reset();
	for (UStaticMeshComponent* Shell : RimShells)
	{
		if (UMaterialInstanceDynamic* Material = Shell->IsVisible() ? Cast<UMaterialInstanceDynamic>(Shell->GetMaterial(0)) : nullptr)
		{
			RimMaterials.Add(Material);
		}
	}
	RimShownGlow = -1.f;
	SetRim(GetColor(Type), RimGlow);
}

void ADodgeProjectile::SetRim(const FLinearColor& Color, float Glow)
{
	RimColor = Color;
	RimBaseGlow = Glow;
	for (UMaterialInstanceDynamic* Material : RimMaterials)
	{
		Material->SetVectorParameterValue(TEXT("Color"), Color);
	}
	RimShownGlow = -1.f;
	UpdateRim();
}

void ADodgeProjectile::UpdateRim()
{
	float Glow = RimBaseGlow;
	if (!bReturned && !bSpent)
	{
		if (const APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0))
		{
			const float Distance = FVector::Dist(Player->GetActorLocation(), GetActorLocation()) - GetRadius(Type);
			Glow *= 1.f + RimNearBoost * (1.f - FMath::SmoothStep(RimNearFull, RimNearFrom, Distance));
		}
	}
	if (FMath::Abs(Glow - RimShownGlow) < 0.04f)
	{
		return;
	}
	RimShownGlow = Glow;
	for (UMaterialInstanceDynamic* Material : RimMaterials)
	{
		Material->SetScalarParameterValue(TEXT("Glow"), Glow);
	}
}

void ADodgeProjectile::Paint(UStaticMeshComponent* Part, const FLinearColor& Color, float Glow, float Metallic, float Roughness)
{
	// Repainting (a kick-back's ember edge, Still Water's frost) reuses the part's own instance instead of making another.
	UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(Part->GetMaterial(0));
	if (!Material || Material->Parent != DodgeFX::SurfaceMaterial())
	{
		Material = Part->CreateDynamicMaterialInstance(0, DodgeFX::SurfaceMaterial());
	}
	if (Material)
	{
		Material->SetVectorParameterValue(TEXT("Color"), Color);
		Material->SetScalarParameterValue(TEXT("Glow"), Glow);
		Material->SetScalarParameterValue(TEXT("Metallic"), Metallic);
		Material->SetScalarParameterValue(TEXT("Roughness"), Roughness);
	}
}

void ADodgeProjectile::BeginPlay()
{
	Super::BeginPlay();
	Collision->OnComponentBeginOverlap.AddDynamic(this, &ADodgeProjectile::OnOverlap);
	if (ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>())
	{
		GameMode->RegisterProjectile(this);
	}
}

void ADodgeProjectile::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (ADodgeGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<ADodgeGameMode>() : nullptr)
	{
		GameMode->UnregisterProjectile(this);
	}
	Super::EndPlay(EndPlayReason);
}

void ADodgeProjectile::Launch(EDodgeProjectileType InType, const FVector& InVelocity)
{
	Type = InType;

	const float Radius = GetRadius(Type);
	const FLinearColor Color = GetColor(Type);
	Collision->SetSphereRadius(Radius);

	const bool bIsKunai = Type == EDodgeProjectileType::Kunai;
	const int32 First = static_cast<int32>(Type) * 3;
	UStaticMeshComponent* Parts[] = { SteelPart, EdgePart, WrapPart };
	for (int32 Index = 0; Index < 3; ++Index)
	{
		if (WeaponMeshes.IsValidIndex(First + Index) && WeaponMeshes[First + Index])
		{
			Parts[Index]->SetStaticMesh(WeaponMeshes[First + Index]);
		}
	}

	// Blackened steel, a mirror-polished bevel tinted with the weapon's colour so each kind still reads
	// at a glance, and a dark wrap or hub in a deep shade of the same colour.
	Paint(SteelPart, FLinearColor(0.1f, 0.1f, 0.11f), 0.f, 1.f, 0.38f);
	Paint(EdgePart, FMath::Lerp(FLinearColor(0.95f, 0.95f, 0.97f), Color, 0.55f), 0.7f, 1.f, 0.05f);
	Paint(WrapPart, Color * (bIsKunai ? 0.22f : 0.3f), 0.04f, bIsKunai ? 0.f : 0.6f, bIsKunai ? 0.75f : 0.35f);

	// The star models have a radius of 50 cm (the swept fuma's tips reach about 43), the kunai is 46 cm long.
	// They are drawn a little larger than their hitbox, so they read from the high game camera.
	float ModelScale = 1.f;
	switch (Type)
	{
	case EDodgeProjectileType::Kunai:
		ModelScale = 2.4f;
		break;
	case EDodgeProjectileType::Fuma:
		ModelScale = Radius / 43.f * 1.1f;
		break;
	default:
		ModelScale = Radius / 50.f * 1.35f;
		break;
	}
	Visual->SetRelativeScale3D(FVector(ModelScale));
	SetupOutline();
	// Stars fly banked a little, so their bevels catch the sun as they spin; the kunai rolls along its length.
	Visual->SetRelativeRotation(bIsKunai ? FRotator::ZeroRotator : FRotator(0.f, 0.f, Type == EDodgeProjectileType::Skimmer ? 4.f : 12.f));
	SpinDegreesPerSecond = bIsKunai ? 0.f : (Type == EDodgeProjectileType::Fuma ? 420.f : 960.f);
	RollDegreesPerSecond = bIsKunai ? 420.f : 0.f;

	Movement->Velocity = InVelocity;

	// Thin, soft streaks: fast weapons get short ones, the slow fuma a longer one.
	const float TrailLife = bIsKunai ? 0.12f : (Type == EDodgeProjectileType::Fuma ? 0.3f : 0.18f);
	Trail->Setup(Color, bIsKunai ? 9.f : Radius * 0.55f, TrailLife);

	if (Type == EDodgeProjectileType::Fuma)
	{
		SetLifeSpan(9.f); // Slow, so it needs longer to cross the arena.
	}
}

void ADodgeProjectile::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateRim();

	if (SpinDegreesPerSecond != 0.f)
	{
		Visual->AddLocalRotation(FRotator(0.f, SpinDegreesPerSecond * DeltaSeconds, 0.f));
	}
	if (RollDegreesPerSecond != 0.f)
	{
		Visual->AddLocalRotation(FRotator(0.f, 0.f, RollDegreesPerSecond * DeltaSeconds));
	}
	if (bReturned)
	{
		UpdateReturn(DeltaSeconds);
		if (bSpent)
		{
			return;
		}
		// It sheds embers on the way home, and its light throbs.
		EmberCountdown -= DeltaSeconds;
		if (EmberCountdown <= 0.f)
		{
			EmberCountdown = 0.025f;
			FLinearColor ReturnMain, ReturnBright;
			GetReturnColors(ReturnStyle, ReturnMain, ReturnBright);
			const FLinearColor Ember = FMath::Lerp(ReturnMain, ReturnBright, FMath::FRand());
			DodgeFX::Motes(this, GetActorLocation(), Ember, 1, GetRadius(Type) * 0.5f, 40.f, 0.9f, 0.45f);
		}
		const float Throb = 1.f + 0.12f * FMath::Sin(GetWorld()->GetTimeSeconds() * 40.f);
		ReturnGlow->SetWorldScale3D(FVector(FMath::Max(GetRadius(Type) * 2.6f, 60.f) / 100.f * Throb));
	}
	else if (!bSpent && TryKickBack())
	{
		return;
	}
	if (TryHitPlayerBody())
	{
		return;
	}
	if (bFrozen)
	{
		return; // Held in Still Water: no near misses or wall clangs until it flies again.
	}
	TrackNearMiss();

	// A weapon that reaches a wall clangs off it and is gone (it used to pass straight through).
	const FVector Location = GetActorLocation();
	const float Limit = DodgeArena::HalfSize - GetRadius(Type);
	if (!bSpent && (FMath::Abs(Location.X) > Limit || FMath::Abs(Location.Y) > Limit))
	{
		bSpent = true;
		const float Pitch = Type == EDodgeProjectileType::Fuma ? 0.6f : (Type == EDodgeProjectileType::Kunai ? 1.15f : 1.f);
		ADodgeGameMode::PlayDodgeSoundAt(this, EDodgeSound::Clang, Location, 0.6f, Pitch);

		// Sparks off the wall it hit, thrown back into the arena.
		const bool bHitXWall = FMath::Abs(Location.X) - Limit > FMath::Abs(Location.Y) - Limit;
		const FVector WallNormal = bHitXWall ? FVector(-FMath::Sign(Location.X), 0.f, 0.f) : FVector(0.f, -FMath::Sign(Location.Y), 0.f);
		const FVector ImpactPoint = Location - WallNormal * GetRadius(Type);
		const FLinearColor SparkColor = FMath::Lerp(GetColor(Type), FLinearColor(1.f, 0.7f, 0.3f), 0.4f);
		DodgeFX::Sparks(this, ImpactPoint, WallNormal, SparkColor, Type == EDodgeProjectileType::Fuma ? 16 : 10, 900.f);
		DodgeFX::Flash(this, ImpactPoint, SparkColor, 60.f, 0.12f);
		Destroy();
	}
}

void ADodgeProjectile::SetThrower(ADodgeLauncher* InThrower)
{
	Thrower = InThrower;
}

ADodgeLauncher* ADodgeProjectile::GetThrower() const
{
	return Thrower.Get();
}

bool ADodgeProjectile::TryKickBack()
{
	ADodgeCharacter* Player = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Player || !Player->HasKickBack())
	{
		return false;
	}
	const float Radius = GetRadius(Type);
	const FVector Location = GetActorLocation();
	if (Player->GetGapToSphere(Location, Radius) > Player->GetKickBackReach())
	{
		return false;
	}

	// Only a weapon that would strike him: one he is already dodging keeps its course, and he keeps the kick.
	const FVector RelativeVelocity = Movement->Velocity - Player->GetVelocity();
	const float SpeedSquared = RelativeVelocity.SizeSquared();
	if (SpeedSquared < 1.f)
	{
		return false;
	}
	const float SecondsToClosest = -FVector::DotProduct(Location - Player->GetActorLocation(), RelativeVelocity) / SpeedSquared;
	if (SecondsToClosest < 0.f
		|| Player->GetGapToSphere(Location + RelativeVelocity * SecondsToClosest, Radius) > KickThreatGap)
	{
		return false;
	}
	if (!Player->UseKickBack(Location))
	{
		return false;
	}
	KickBack();
	return true;
}

FVector ADodgeProjectile::GetReturnTarget() const
{
	const ADodgeLauncher* Home = Thrower.Get();
	return Home ? Home->GetChestLocation() : GetActorLocation();
}

void ADodgeProjectile::SetFrozen(bool bFreeze)
{
	if (bFreeze == bFrozen || (bFreeze && (bSpent || bReturned)))
	{
		return;
	}
	bFrozen = bFreeze;
	UMaterialInstanceDynamic* Edge = Cast<UMaterialInstanceDynamic>(EdgePart->GetMaterial(0));
	if (bFreeze)
	{
		// Its flight is put by and the movement stops ticking, so anything reading its velocity sees it standing still;
		// its spin and streak run at a crawl (a frozen weapon still turns, just perceptibly, which reads as held time).
		FrozenVelocity = Movement->Velocity;
		FrozenLifeSpan = GetLifeSpan();
		SetLifeSpan(0.f);
		Movement->Velocity = FVector::ZeroVector;
		Movement->UpdateComponentVelocity();
		Movement->SetComponentTickEnabled(false);
		CustomTimeDilation = 0.02f;
		if (Edge)
		{
			Edge->GetVectorParameterValue(TEXT("Color"), FrozenEdgeColor);
			Edge->SetVectorParameterValue(TEXT("Color"), FMath::Lerp(FrozenEdgeColor, FLinearColor(0.55f, 1.f, 0.95f), 0.6f));
		}
		return;
	}
	CustomTimeDilation = 1.f;
	Movement->SetComponentTickEnabled(true);
	Movement->Velocity = FrozenVelocity;
	Movement->UpdateComponentVelocity();
	if (FrozenLifeSpan > 0.f)
	{
		SetLifeSpan(FMath::Max(FrozenLifeSpan, 0.5f));
	}
	if (Edge && !bReturned)
	{
		Edge->SetVectorParameterValue(TEXT("Color"), FrozenEdgeColor);
	}
	// Measure the next stretch of flight from here, not from where the body test last saw it.
	LastGapLocation = GetActorLocation();
}

void ADodgeProjectile::Shatter(const FLinearColor& Accent)
{
	if (bSpent)
	{
		return;
	}
	bSpent = true;
	const FVector At = GetActorLocation();
	const FLinearColor Color = GetColor(Type);
	DodgeFX::Sparks(this, At, FVector::ZeroVector, Color, 14, 950.f, 0.8f);
	DodgeFX::Sparks(this, At, FVector::UpVector, Accent, 8, 700.f, 0.6f);
	DodgeFX::Flash(this, At, FMath::Lerp(Color, Accent, 0.5f), 75.f, 0.25f);
	Destroy();
}

void ADodgeProjectile::GetReturnColors(int32 Style, FLinearColor& OutMain, FLinearColor& OutBright)
{
	switch (DodgeHero::FromIndex(Style))
	{
	case EDodgeHero::Kaede:
		// Cold steel with her red in it: the blade she turned, not fire.
		OutMain = FLinearColor(0.75f, 0.82f, 1.f);
		OutBright = FLinearColor(1.f, 0.36f, 0.4f);
		break;
	case EDodgeHero::Tsuki:
		// Foxfire: a pale blue flame with a white heart.
		OutMain = FLinearColor(0.3f, 0.62f, 1.f);
		OutBright = FLinearColor(0.85f, 0.95f, 1.f);
		break;
	default:
		OutMain = ADodgePickup::GetColor(EDodgePower::KickBack);
		OutBright = FLinearColor(1.f, 0.72f, 0.32f);
		break;
	}
}

void ADodgeProjectile::KickBack(int32 Style)
{
	if (bReturned || bSpent)
	{
		return;
	}
	if (Style < 0)
	{
		const ADodgeCharacter* Dodger = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
		Style = static_cast<int32>(Dodger ? Dodger->GetHero() : EDodgeHero::James);
	}
	ReturnStyle = Style;
	// Kicked out of Still Water: it flies again (home, from here).
	SetFrozen(false);
	bReturned = true;
	bPassed = true; // No near miss for it now.
	const FVector Strike = GetActorLocation();
	const FVector Incoming = Movement->Velocity.GetSafeNormal();

	// Thrown by no one we know (a test throw): send it to the ninja most nearly back along its path.
	if (!Thrower.IsValid())
	{
		float BestDot = 0.5f;
		for (TActorIterator<ADodgeLauncher> It(GetWorld()); It; ++It)
		{
			const float Dot = FVector::DotProduct((It->GetActorLocation() - Strike).GetSafeNormal2D(), -Incoming.GetSafeNormal2D());
			if (Dot > BestDot)
			{
				BestDot = Dot;
				Thrower = *It;
			}
		}
	}

	ReturnSpeed = FMath::Clamp(Movement->Velocity.Size() * ReturnSpeedScale, MinReturnSpeed, MaxReturnSpeed);
	const FVector Direction = Thrower.IsValid() ? (GetReturnTarget() - Strike).GetSafeNormal() : -Incoming;
	Movement->Velocity = Direction * ReturnSpeed;
	SetActorRotation(Direction.Rotation()); // The kunai flies point first again.
	// It leaves the foot spinning the other way, harder.
	SpinDegreesPerSecond *= -1.5f;
	RollDegreesPerSecond *= 1.5f;
	SetLifeSpan(3.f);

	// The bevel warms to an ember glint, and the streak behind it becomes a fine ember thread: a thin bright core
	// that fades out along its length, so the way home reads as one clean line.
	FLinearColor Ember, Gold;
	GetReturnColors(ReturnStyle, Ember, Gold);
	Paint(EdgePart, FMath::Lerp(FLinearColor(1.f, 0.9f, 0.78f), Ember, 0.5f), 0.55f, 1.f, 0.05f);
	SetRim(Ember, RimGlow * 0.8f); // On its way home it is no threat: a calmer ember outline.
	const float Radius = GetRadius(Type);
	Trail->Setup(FMath::Lerp(Ember, Gold, 0.35f), Type == EDodgeProjectileType::Kunai ? 12.f : FMath::Min(Radius * 0.6f, 30.f), 0.34f, 3.2f);
	Trail->ClearTrail();
	// A soft ember light rides with it, so the way home reads from anywhere.
	ReturnGlow->SetStaticMesh(DodgeFX::SphereMesh());
	if (UMaterialInstanceDynamic* Glow = ReturnGlow->CreateDynamicMaterialInstance(0, DodgeFX::GlowMaterial()))
	{
		Glow->SetVectorParameterValue(TEXT("Color"), Ember);
		Glow->SetScalarParameterValue(TEXT("Glow"), 0.6f);
		Glow->SetScalarParameterValue(TEXT("Softness"), 2.4f);
		Glow->SetScalarParameterValue(TEXT("WhiteCore"), 0.f);
		Glow->SetScalarParameterValue(TEXT("Fade"), 1.f);
	}
	ReturnGlow->SetUsingAbsoluteRotation(true);
	ReturnGlow->SetUsingAbsoluteScale(true);
	ReturnGlow->SetWorldScale3D(FVector(FMath::Max(Radius * 2.6f, 60.f) / 100.f));
	ReturnGlow->SetVisibility(true);

	// The strike: a quick clang, a flash, and sparks that arc away the way it now flies.
	DodgeFX::Sparks(this, Strike, Direction + FVector(0.f, 0.f, 0.45f), Ember, 14, 820.f, 0.65f);
	DodgeFX::Sparks(this, Strike, Direction, Gold, 7, 1150.f, 0.5f);
	DodgeFX::Sparks(this, Strike, -Direction + FVector(0.f, 0.f, 0.3f), FLinearColor(1.f, 0.9f, 0.7f), 6, 500.f, 0.45f);
	DodgeFX::Flash(this, Strike, Ember * 0.6f, 50.f, 0.1f);
	if (ADodgePowerFX* PowerFX = ADodgePowerFX::Get(this))
	{
		PowerFX->OnKickBack(Strike, Direction);
	}
	ADodgeGameMode::PlayDodgeSoundAt(this, EDodgeSound::Clang, Strike, 0.85f, Type == EDodgeProjectileType::Fuma ? 0.75f : 1.2f);
}

void ADodgeProjectile::UpdateReturn(float DeltaSeconds)
{
	ADodgeLauncher* Home = Thrower.Get();
	if (!Home)
	{
		return; // Nobody to go home to: it flies on and clangs off the wall.
	}
	// Homes in, so it lands even though the ninja turns on the spot.
	const FVector Target = GetReturnTarget();
	const FVector ToTarget = Target - GetActorLocation();
	const float Distance = ToTarget.Size();
	if (Distance > FMath::Max(ReturnSpeed * DeltaSeconds, 45.f + GetRadius(Type) * 0.5f))
	{
		Movement->Velocity = ToTarget / Distance * ReturnSpeed;
		if (Type == EDodgeProjectileType::Kunai)
		{
			SetActorRotation(Movement->Velocity.Rotation());
		}
		return;
	}

	// Home: the thrower is knocked silly, and the player is paid for it.
	bSpent = true;
	const FVector Direction = Movement->Velocity.GetSafeNormal();
	ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	// The hit: a white-hot burst on the ninja, a ring of ember light thrown off them, another across their
	// pedestal, a shower of embers and a brief warm light over the spot.
	{
		FLinearColor Ember, Gold;
		GetReturnColors(ReturnStyle, Ember, Gold);
		DodgeFX::Flash(this, Target, ReturnStyle == 0 ? FLinearColor(1.f, 0.42f, 0.1f) : Ember, 70.f, 0.22f);
		DodgeFX::Flash(this, Target, ReturnStyle == 0 ? FLinearColor(1.f, 0.8f, 0.55f) : Gold, 22.f, 0.1f);
		DodgeFX::Shockwave(this, Target, Direction, Ember, 170.f, 0.35f, 3.5f, 1.f);
		DodgeFX::Shockwave(this, FVector(Home->GetActorLocation().X, Home->GetActorLocation().Y, Target.Z - 60.f), FVector::UpVector,
			Ember, 260.f, 0.55f, 3.f, 0.9f);
		DodgeFX::Sparks(this, Target, -Direction + FVector(0.f, 0.f, 0.6f), Gold, 16, 900.f, 0.7f);
		DodgeFX::Motes(this, Target, Ember, 10, 40.f, 140.f, 1.1f, 0.9f);
		DodgeFX::LightFlash(this, Target, ReturnStyle == 0 ? FLinearColor(1.f, 0.5f, 0.22f) : Ember, 60.f, 520.f, 0.4f);
	}
	Home->KnockOut(GameMode ? GameMode->GetKickBackStunSeconds() : 6.f, Target, Direction);
	// The payoff lands with a small thump of the camera.
	if (ADodgeCharacter* Dodger = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0)))
	{
		Dodger->AddCameraTrauma(0.2f);
	}
	if (GameMode)
	{
		GameMode->RegisterReturnToSender(Target, ReturnStyle);
	}
	Destroy();
}

void ADodgeProjectile::TrackNearMiss()
{
	if (bSpent || bPassed || bReturned)
	{
		return;
	}

	ADodgeCharacter* Player = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Player || Player->IsDead())
	{
		return;
	}

	// Fast weapons cover half a metre a frame: measure along the path since last frame, not just where it is now.
	const FVector Here = GetActorLocation();
	const FVector Was = bHasGapLocation ? LastGapLocation : Here;
	LastGapLocation = Here;
	bHasGapLocation = true;
	for (int32 Step = 1; Step <= 4; ++Step)
	{
		const float Gap = Player->GetGapToSphere(FMath::Lerp(Was, Here, Step / 4.f), GetRadius(Type));
		if (Gap < BestGap)
		{
			BestGap = Gap;
			bAcrobaticAtBest = Player->IsDodging();
		}
	}

	// Just before a close pass while the player is mid-move, start the dodge moment, so the pass is seen in slow motion.
	const FVector Velocity = Movement->Velocity;
	if (!bDodgeCamChecked && Player->IsDodging() && Velocity.SizeSquared() > 1.f)
	{
		const FVector Offset = Player->GetActorLocation() - GetActorLocation();
		const float SecondsToClosest = FVector::DotProduct(Offset, Velocity) / Velocity.SizeSquared();
		if (SecondsToClosest > 0.f && SecondsToClosest < 0.09f)
		{
			bDodgeCamChecked = true;
			// Bullet time is for perfect dodges only, so it stays special: the weapon must be about to
			// pass within a hair of the body (a little looser than scoring, as the pose keeps moving).
			const float PredictedGap = Player->GetGapToSphere(GetActorLocation() + Velocity * SecondsToClosest, GetRadius(Type));
			if (PredictedGap > -12.f && PredictedGap < BulletTimeGap)
			{
				if (ADodgePlayerController* PlayerController = Cast<ADodgePlayerController>(Player->GetController()))
				{
					PlayerController->TriggerDodgeCam();
				}
			}
		}
	}

	// Once the projectile is moving away from the player, it has passed: score the dodge if it was close.
	const FVector ToPlayer = Player->GetActorLocation() - GetActorLocation();
	if (FVector::DotProduct(ToPlayer, Movement->Velocity) < 0.f)
	{
		bPassed = true;
		static const bool bLabLog = FCString::Stristr(FCommandLine::Get(), TEXT("-DodgeAnimLab")) != nullptr;
		if (bLabLog)
		{
			UE_LOG(LogTemp, Display, TEXT("Dodge: weapon passed, closest %.0f cm, mid-move %d"), BestGap, bAcrobaticAtBest ? 1 : 0);
		}
		// Practice's close-call meter: how near every blade came (one that touched him is shown as the hit instead).
		if (!bLoggedBodyContact)
		{
			if (ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>(); GameMode && GameMode->IsPractice())
			{
				GameMode->NotePracticePass(BestGap, false);
			}
		}
		// A negative gap means it went through the player while they were recovering from a hit: no score.
		// It counts if it never touched him: a pass that only kissed his outline (the hit test is a little
		// forgiving) is as close as a dodge gets, gap 0. One that went through him while he recovered is no dodge.
		if (!bLoggedBodyContact && BestGap > -12.f && BestGap < NearMissGap)
		{
			ADodgeGameMode::PlayDodgeSoundAt(this, EDodgeSound::NearMiss, GetActorLocation(), 0.85f, Type == EDodgeProjectileType::Fuma ? 0.7f : 1.f);
			// A light buzz as it goes past, a little stronger for the big fuma.
			if (ADodgePlayerController* PlayerController = Cast<ADodgePlayerController>(Player->GetController()))
			{
				PlayerController->Rumble(Type == EDodgeProjectileType::Fuma ? 0.35f : 0.22f, 0.1f);
			}
			if (ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>())
			{
				GameMode->RegisterDodge(bAcrobaticAtBest, FMath::Max(BestGap, 0.f));
			}
		}
	}
}

void ADodgeProjectile::OnOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	if (bSpent)
	{
		return;
	}

	if (ADodgeCharacter* Player = Cast<ADodgeCharacter>(OtherActor))
	{
		// A returned weapon never hurts the player. A weapon fast enough to reach the body between two checks
		// is still kicked, if a kick is left.
		if (bReturned)
		{
			return;
		}
		if (Player->HasKickBack() && Player->UseKickBack(GetActorLocation()))
		{
			KickBack();
			return;
		}
		// Reaching the capsule is not a hit: the capsule is far bigger than he is, mid-flip most of all.
		// TryHitPlayerBody (every frame) decides, against his actual limbs.
	}
}

bool ADodgeProjectile::TryHitPlayerBody()
{
	const FVector Location = GetActorLocation();
	const FVector From = bHasLastBodyTest ? LastBodyTestLocation : Location;
	LastBodyTestLocation = Location;
	bHasLastBodyTest = true;
	if (bSpent || bReturned || bOutran)
	{
		return false;
	}
	ADodgeCharacter* Player = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Player || Player->IsDead())
	{
		return false;
	}
	// Only worth the limb test once it is near him.
	const float Radius = GetRadius(Type);
	const FVector Centre = Player->GetActorLocation();
	if (FVector::DistSquared(FMath::ClosestPointOnSegment(Centre, From, Location), Centre) > FMath::Square(260.f + Radius))
	{
		return false;
	}
	FVector Where;
	if (!Player->SweepHitsBody(From, Location, Radius, &Where))
	{
		return false;
	}
	if (!bLoggedBodyContact)
	{
		bLoggedBodyContact = true;
		UE_LOG(LogTemp, Display, TEXT("Dodge: weapon touched the body at %.0f cm up%s"),
			Where.Z - Player->GetActorLocation().Z + 96.f, Player->HasShield() ? TEXT(" (shield)") : TEXT(""));
	}
	if (Player->HasKickBack() && Player->UseKickBack(Where))
	{
		SetActorLocation(Where);
		KickBack();
		return true;
	}
	// Super Speed, moving fast: it meets only his afterimage and flies on through (TOO FAST), whatever he does next.
	if (Player->TryOutrunHit(Where, Movement->Velocity))
	{
		bOutran = true;
		return false;
	}
	// While the player is recovering from a hit, projectiles fly straight through.
	Player->SetHitContact(Where); // Where the blade met him: the hit reaction bends that part of the body away.
	if (Player->TryTakeHit(Movement->Velocity))
	{
		bSpent = true;
		Destroy();
		return true;
	}
	return false;
}

float ADodgeProjectile::GetRadius(EDodgeProjectileType InType)
{
	switch (InType)
	{
	case EDodgeProjectileType::Kunai:   return 16.f;
	case EDodgeProjectileType::Skimmer: return 26.f;
	case EDodgeProjectileType::Fuma:    return 80.f;
	default:                            return 22.f;
	}
}

float ADodgeProjectile::GetBaseSpeed(EDodgeProjectileType InType)
{
	switch (InType)
	{
	case EDodgeProjectileType::Kunai:   return 1900.f;
	case EDodgeProjectileType::Skimmer: return 1150.f;
	case EDodgeProjectileType::Fuma:    return 650.f;
	default:                            return 1500.f;
	}
}

float ADodgeProjectile::GetFlightHeight(EDodgeProjectileType InType)
{
	// Height of the projectile's centre above the floor. Standing, the player is 192 cm tall;
	// rolling or sliding, 90 cm.
	switch (InType)
	{
	case EDodgeProjectileType::Kunai:   return 150.f; // Clears a roll or slide.
	case EDodgeProjectileType::Skimmer: return 30.f;  // Clears a jump.
	case EDodgeProjectileType::Fuma:    return 95.f;  // Clears only a flip (double jump).
	default:                            return 120.f; // Clears a roll or slide.
	}
}

FLinearColor ADodgeProjectile::GetColor(EDodgeProjectileType InType)
{
	switch (InType)
	{
	case EDodgeProjectileType::Kunai:   return FLinearColor(1.f, 0.12f, 0.15f);  // Red
	case EDodgeProjectileType::Skimmer: return FLinearColor(0.1f, 0.75f, 1.f);   // Blue
	case EDodgeProjectileType::Fuma:    return FLinearColor(1.f, 0.4f, 0.05f);   // Orange
	default:                            return FLinearColor(1.f, 0.82f, 0.25f);  // Gold
	}
}
