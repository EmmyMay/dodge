// Level 2's falling icicles: the icicle itself (ADodgeIcicle), and the game mode's side of them (when and where
// they fall in each wave, and the level's own sounds). See DodgeIcicle.h for how one is telegraphed and dodged.
#include "DodgeIcicle.h"
#include "DodgeAutopilot.h"

#include "DodgeCharacter.h"
#include "DodgeFX.h"
#include "DodgeGameMode.h"
#include "DodgePlayerController.h"
#include "DodgeProjectile.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"

namespace
{
	/**
	 * Level 2's assets by name, looked up once a session: each icicle used to resolve 4 to 6 package paths (each a
	 * string format and a LoadObject), and a 7-icicle line did them all in one frame. A missing asset is remembered too.
	 * The game mode keeps them loaded (ADodgeIcicle::PreloadAssets, from BuildSnowArena), so nothing loads mid-wave.
	 */
	template <typename T>
	T* FindLevelAsset(FName Key, const TCHAR* Folder, const TCHAR* Name, int32 Take = INDEX_NONE)
	{
		struct FEntry
		{
			TWeakObjectPtr<UObject> Object;
			bool bMissing = false;
		};
		static TMap<FName, FEntry> Cache;
		FEntry& Entry = Cache.FindOrAdd(Key);
		if (UObject* Found = Entry.Object.Get())
		{
			return Cast<T>(Found);
		}
		if (Entry.bMissing)
		{
			return nullptr;
		}
		const FString Asset = Take == INDEX_NONE ? FString(Name) : FString::Printf(TEXT("%s_%d"), Name, Take);
		T* Loaded = LoadObject<T>(nullptr, *FString::Printf(TEXT("%s/%s.%s"), Folder, *Asset, *Asset), nullptr, LOAD_NoWarn | LOAD_Quiet);
		Entry.Object = Loaded;
		Entry.bMissing = Loaded == nullptr;
		return Loaded;
	}

	UStaticMesh* LevelMesh(const TCHAR* Name)
	{
		return FindLevelAsset<UStaticMesh>(FName(Name), TEXT("/Game/Dodge/Level2"), Name);
	}

	UMaterialInterface* LevelMaterial(const TCHAR* Name)
	{
		return FindLevelAsset<UMaterialInterface>(FName(Name), TEXT("/Game/Dodge/Level2"), Name);
	}

	/** One of a level 2 sound's takes, /Game/Dodge/Level2/Sounds/<Name>_<0..Takes-1>, at random. */
	USoundBase* LevelSound(const TCHAR* Name, int32 Takes)
	{
		const int32 Take = FMath::RandRange(0, FMath::Max(0, Takes - 1));
		return FindLevelAsset<USoundBase>(FName(Name, Take + 1), TEXT("/Game/Dodge/Level2/Sounds"), Name, Take);
	}

	/** Everything an icicle uses, for PreloadAssets: the meshes, the materials, and each sound's takes. */
	const TCHAR* const IcicleMeshes[] = { TEXT("FX_SoftDisc"), TEXT("FX_Annulus"), TEXT("Ice_Icicle"), TEXT("Ice_Shard") };
	const TCHAR* const IcicleMaterials[] = { TEXT("M_IceTelegraph"), TEXT("M_Ice") };
	struct FIcicleSound
	{
		const TCHAR* Name;
		int32 Takes;
	};
	const FIcicleSound IcicleSounds[] = { { TEXT("S_IceCreak"), 4 }, { TEXT("S_IceShatter"), 5 } };

	const FLinearColor IceBlue(0.3f, 0.75f, 1.f);
	const FLinearColor ShadowBlue(0.004f, 0.01f, 0.03f);
}

// ---- The icicle -------------------------------------------------------------------------------------

void ADodgeIcicle::PreloadAssets(TArray<TObjectPtr<UObject>>& Keep)
{
	for (const TCHAR* Name : IcicleMeshes)
	{
		if (UStaticMesh* Mesh = LevelMesh(Name))
		{
			Keep.AddUnique(Mesh);
		}
	}
	for (const TCHAR* Name : IcicleMaterials)
	{
		if (UMaterialInterface* Material = LevelMaterial(Name))
		{
			Keep.AddUnique(Material);
		}
	}
	for (const FIcicleSound& Sound : IcicleSounds)
	{
		for (int32 Take = 0; Take < Sound.Takes; ++Take)
		{
			if (USoundBase* Found = FindLevelAsset<USoundBase>(FName(Sound.Name, Take + 1), TEXT("/Game/Dodge/Level2/Sounds"), Sound.Name, Take))
			{
				Keep.AddUnique(Found);
			}
		}
	}
}

ADodgeIcicle::ADodgeIcicle()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	auto MakePart = [this](FName Name)
	{
		UStaticMeshComponent* Part = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Part->SetupAttachment(Root);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetGenerateOverlapEvents(false);
		// No shadow: the moon would throw it off to one side of where it lands, and the ring is the truth.
		Part->SetCastShadow(false);
		Part->SetMobility(EComponentMobility::Movable);
		return Part;
	};
	Ice = MakePart(TEXT("Ice"));
	Ice->SetUsingAbsoluteLocation(true);
	Ice->SetUsingAbsoluteRotation(true);
	Shadow = MakePart(TEXT("Shadow"));
	Ring = MakePart(TEXT("Ring"));
}

void ADodgeIcicle::Setup(const FVector& InTarget, float WarnSeconds, float InRadius)
{
	Target = InTarget;
	Warn = FMath::Max(WarnSeconds, 0.3f);
	Radius = InRadius;
	SetActorLocation(Target);

	UMaterialInterface* Telegraph = LevelMaterial(TEXT("M_IceTelegraph"));
	if (!Telegraph)
	{
		Telegraph = DodgeFX::SoftMaterial();
	}
	UStaticMesh* Disc = LevelMesh(TEXT("FX_SoftDisc"));
	UStaticMesh* Annulus = LevelMesh(TEXT("FX_Annulus"));
	// The meshes are 100 in radius (DodgeFX's fallbacks are 50).
	Shadow->SetStaticMesh(Disc ? Disc : DodgeFX::CylinderMesh());
	Ring->SetStaticMesh(Annulus ? Annulus : DodgeFX::GlowRingMesh());
	// Above the snow (its top is 0.9 over FloorTopZ) and the ice patches on it (up to 1.6), so both read over either.
	Shadow->SetRelativeLocation(FVector(0.f, 0.f, 2.2f));
	Ring->SetRelativeLocation(FVector(0.f, 0.f, 2.8f));
	Ring->SetRelativeScale3D(FVector(Radius / (Annulus ? 100.f : 50.f), Radius / (Annulus ? 100.f : 50.f), Annulus ? 1.f : 0.05f));
	Shadow->SetRelativeScale3D(FVector(0.01f));
	ShadowMaterial = Shadow->CreateDynamicMaterialInstance(0, Telegraph);
	RingMaterial = Ring->CreateDynamicMaterialInstance(0, Telegraph);
	if (ShadowMaterial)
	{
		ShadowMaterial->SetVectorParameterValue(TEXT("Color"), ShadowBlue);
		ShadowMaterial->SetScalarParameterValue(TEXT("Glow"), 1.f);
		ShadowMaterial->SetScalarParameterValue(TEXT("Opacity"), 0.f);
	}
	if (RingMaterial)
	{
		RingMaterial->SetVectorParameterValue(TEXT("Color"), IceBlue);
		RingMaterial->SetScalarParameterValue(TEXT("Opacity"), 0.f);
	}
	Ring->SetTranslucentSortPriority(2);
	Shadow->SetTranslucentSortPriority(1);

	UStaticMesh* IcicleMesh = LevelMesh(TEXT("Ice_Icicle"));
	Ice->SetStaticMesh(IcicleMesh ? IcicleMesh : DodgeFX::CylinderMesh());
	if (UMaterialInterface* IceMaterial = LevelMaterial(TEXT("M_Ice")))
	{
		UMaterialInstanceDynamic* Material = Ice->CreateDynamicMaterialInstance(0, IceMaterial);
		Material->SetScalarParameterValue(TEXT("Glow"), 1.2f);
	}
	const float Size = FMath::FRandRange(0.9f, 1.15f);
	Ice->SetWorldScale3D(FVector(2.2f * Size, 2.2f * Size, 2.4f * Size));
	Lean = FRotator(FMath::FRandRange(-4.f, 4.f), FMath::FRandRange(0.f, 360.f), FMath::FRandRange(-4.f, 4.f));
	Spin = FMath::FRandRange(-40.f, 40.f);
	LastTip = GetTip(0.f);
	Ice->SetWorldLocationAndRotation(LastTip, Lean);

	// It breaks off with a creak and a crack, high above.
	ADodgeGameMode::PlayArenaSoundAt(this, LevelSound(TEXT("S_IceCreak"), 4), Target + FVector(0.f, 0.f, 700.f), 0.7f,
		FMath::FRandRange(0.9f, 1.15f));
}

FVector ADodgeIcicle::GetTip(float Through) const
{
	return Target + FVector(0.f, 0.f, FallHeight * (1.f - Through * Through));
}

FVector ADodgeIcicle::GetHitVelocity(const ADodgeCharacter* Player) const
{
	// The blow knocks him away from where it lands (the hit reaction picks its direction from this).
	FVector Away = (Player->GetActorLocation() - Target).GetSafeNormal2D();
	if (Away.IsNearlyZero())
	{
		Away = FMath::VRand().GetSafeNormal2D();
	}
	return Away * 1500.f + FVector(0.f, 0.f, -1500.f);
}

float ADodgeIcicle::GetGapToBurst(const ADodgeCharacter* Player, const FVector& InTarget, float InRadius)
{
	// The burst: a column of spheres, so its reach is the ring's radius from the snow up to about 2.1 m.
	float Gap = TNumericLimits<float>::Max();
	for (const float Height : { 18.f, 55.f, 92.f, 130.f })
	{
		Gap = FMath::Min(Gap, Player->GetGapToSphere(InTarget + FVector(0.f, 0.f, Height), InRadius));
	}
	return Gap;
}

void ADodgeIcicle::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bLanded)
	{
		return;
	}
	Age += DeltaSeconds;
	const float Through = FMath::Clamp(Age / Warn, 0.f, 1.f);
	const float Left = Warn - Age;

	// The ring: there from the start at its full size, brightening and then flickering white as it comes.
	if (RingMaterial)
	{
		const float In = FMath::Clamp(Age / 0.12f, 0.f, 1.f);
		const float Hurry = FMath::Clamp(1.f - Left / 0.3f, 0.f, 1.f);
		const float Pulse = 0.5f + 0.5f * FMath::Sin(Age * (14.f + 26.f * Through));
		RingMaterial->SetScalarParameterValue(TEXT("Opacity"), 0.95f * In);
		RingMaterial->SetScalarParameterValue(TEXT("Glow"), 2.2f + 2.5f * Through * Through + 1.5f * Hurry * Pulse);
		RingMaterial->SetVectorParameterValue(TEXT("Color"), FMath::Lerp(IceBlue, FLinearColor(0.85f, 0.95f, 1.f), Hurry));
	}
	// The shadow: grows and darkens as the icicle comes down, like a real one sharpening under it.
	if (ShadowMaterial)
	{
		const float Grow = FMath::Lerp(0.25f, 1.f, FMath::Sqrt(Through));
		Shadow->SetRelativeScale3D(FVector(Radius / 100.f * Grow, Radius / 100.f * Grow, 1.f));
		ShadowMaterial->SetScalarParameterValue(TEXT("Opacity"), FMath::Lerp(0.3f, 0.92f, Through));
	}

	const FVector Tip = GetTip(Through);
	Ice->SetWorldLocationAndRotation(Tip, FRotator(Lean.Pitch, Lean.Yaw + Spin * Age, Lean.Roll));

	ADodgeCharacter* Player = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	const bool bPlayerAlive = Player && !Player->IsDead();

	// A rush of air just before it lands.
	if (!bWhooshed && Left < 0.32f)
	{
		bWhooshed = true;
		ADodgeGameMode::PlayDodgeSoundAt(this, EDodgeSound::Whoosh, Target + FVector(0.f, 0.f, 250.f), 0.5f, 0.7f);
	}
	// Bullet time, as for weapons: only if he is mid-move and about to come out of the ring by a hair.
	if (!bDodgeCamChecked && Left < 0.1f && bPlayerAlive)
	{
		bDodgeCamChecked = true;
		if (Player->IsDodging())
		{
			const float Gap = GetGapToBurst(Player, Target, Radius);
			if (Gap > -12.f && Gap < ADodgeProjectile::BulletTimeGap)
			{
				if (ADodgePlayerController* Controller = Cast<ADodgePlayerController>(Player->GetController()))
				{
					Controller->TriggerDodgeCam();
				}
			}
		}
	}
	// Right under it on the way down: struck by the icicle itself.
	if (bPlayerAlive && !bHitPlayer && !bOutran && Tip.Z < Target.Z + 450.f
		&& FVector::DistSquared2D(Player->GetActorLocation(), Target) < FMath::Square(Radius + 150.f))
	{
		FVector Where;
		if (Player->SweepHitsBody(LastTip, Tip, FallRadius, &Where))
		{
			if (Player->TryOutrunHit(Where, GetHitVelocity(Player), true))
			{
				// Super Speed, moving fast: it falls through his afterimage (TOO FAST) and shatters on the snow as usual.
				bOutran = true;
			}
			else if (Player->TryTakeHit(GetHitVelocity(Player)))
			{
				bHitPlayer = true;
				Shatter(Where, true);
				bLanded = true;
				Destroy();
				return;
			}
		}
	}
	LastTip = Tip;
	if (Through >= 1.f)
	{
		Land();
	}
}

void ADodgeIcicle::Land()
{
	bLanded = true;
	ADodgeCharacter* Player = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	if (Player && !Player->IsDead() && !bHitPlayer && !bOutran)
	{
		const float Gap = GetGapToBurst(Player, Target, Radius);
		if (Gap < 0.f)
		{
			// Caught in the burst: unless he is too fast for it (Super Speed), when it bursts on his afterimage.
			const FVector Where = Player->GetActorLocation();
			if (!Player->TryOutrunHit(Where, GetHitVelocity(Player), true))
			{
				bHitPlayer = Player->TryTakeHit(GetHitVelocity(Player));
			}
		}
		else if (Gap < ADodgeProjectile::NearMissGap && GameMode && !GameMode->IsGameOver())
		{
			// Out of the ring in time: a dodge, scored like a weapon's (closer is worth more).
			ADodgeGameMode::PlayDodgeSoundAt(this, EDodgeSound::NearMiss, Target + FVector(0.f, 0.f, 80.f), 0.7f, 0.8f);
			if (ADodgePlayerController* Controller = Cast<ADodgePlayerController>(Player->GetController()))
			{
				Controller->Rumble(0.25f, 0.1f);
			}
			GameMode->RegisterDodge(Player->IsDodging(), Gap);
		}
		if (Gap >= 0.f && GameMode && GameMode->IsPractice())
		{
			GameMode->NotePracticePass(Gap, true); // Practice's close-call meter.
		}
		UE_LOG(LogTemp, Verbose, TEXT("Dodge: icicle landed, gap %.0f cm"), Gap);
	}
	Shatter(Target, bHitPlayer);
	Destroy();
}

void ADodgeIcicle::Shatter(const FVector& At, bool bOnPlayer)
{
	const FVector Floor(At.X, At.Y, Target.Z);
	DodgeFX::Shockwave(this, Floor + FVector(0.f, 0.f, 3.f), FVector::UpVector, FLinearColor(0.55f, 0.85f, 1.f), Radius * 1.7f, 0.4f, 3.f, 1.3f);
	DodgeFX::Flash(this, At + FVector(0.f, 0.f, 30.f), FLinearColor(0.5f, 0.8f, 1.f), 70.f, 0.15f);
	DodgeFX::Sparks(this, At + FVector(0.f, 0.f, 15.f), FVector::UpVector, FLinearColor(0.7f, 0.9f, 1.f), 16, 750.f, 0.8f);
	DodgeFX::Smoke(this, Floor + FVector(0.f, 0.f, 15.f), 5, Radius * 0.5f, 0.3f, 0.7f, FLinearColor(0.7f, 0.76f, 0.88f), 0.2f);

	// Shards of ice skittering out.
	if (ADodgeBurst* Burst = ADodgeBurst::Acquire(this, At))
	{
		UStaticMesh* ShardMesh = LevelMesh(TEXT("Ice_Shard"));
		for (int32 Index = 0; Index < 12; ++Index)
		{
			const FVector Out = FMath::VRand().GetSafeNormal2D();
			const FVector Velocity = Out * FMath::FRandRange(250.f, 650.f) + FVector(0.f, 0.f, FMath::FRandRange(250.f, 600.f));
			ADodgeBurst::FPiece& Piece = Burst->AddPiece(ShardMesh ? ShardMesh : DodgeFX::CubeMesh(), DodgeFX::SurfaceMaterial(),
				FLinearColor(0.55f, 0.75f, 0.92f), At + FVector(0.f, 0.f, 20.f), Velocity, FMath::FRandRange(0.35f, 0.55f));
			const float Scale = FMath::FRandRange(1.2f, 2.4f) * (ShardMesh ? 1.f : 0.08f);
			Piece.StartScale = FVector(Scale);
			Piece.EndScale = FVector(Scale * 0.5f);
			Piece.Gravity = 1800.f;
			Piece.Drag = 0.6f;
			Piece.Spin = FMath::FRandRange(-500.f, 500.f);
			if (Piece.Material)
			{
				Piece.Material->SetScalarParameterValue(TEXT("Roughness"), 0.15f);
				Piece.Material->SetScalarParameterValue(TEXT("Glow"), 0.6f);
			}
		}
	}

	ADodgeGameMode::PlayArenaSoundAt(this, LevelSound(TEXT("S_IceShatter"), 5), At, bOnPlayer ? 1.f : 0.85f, FMath::FRandRange(0.9f, 1.12f));
	if (ADodgeCharacter* Player = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0)))
	{
		const float Close = 1.f - FMath::Clamp(FVector::Dist2D(Player->GetActorLocation(), At) / 700.f, 0.f, 1.f);
		if (Close > 0.f && !bOnPlayer)
		{
			Player->AddCameraTrauma(0.22f * Close);
		}
	}
}

// ---- The game mode's side: when and where they fall ----------------------------------------------------

namespace
{
	/** Level 2's icicles, per wave: seconds between falls at the wave's start and end, the warning, and which
	 *  patterns can come (1 single icicles, 2 + a scatter of a few, 3 + a line across the arena). */
	struct FIcicleWave
	{
		float IntervalStart;
		float IntervalEnd;
		float Warn;
		int32 Patterns;
		int32 ScatterMax;
	};
	const FIcicleWave LevelTwoIcicles[] = {
		{ 3.4f, 2.5f, 1.05f, 1, 1 },
		{ 3.0f, 2.1f, 1.0f, 2, 3 },
		{ 2.7f, 1.9f, 0.95f, 3, 3 },
		{ 2.3f, 1.5f, 0.9f, 3, 4 },
	};

	/** Inside the kerb, so the whole ring is on the play area. */
	FVector ClampToArena(const FVector& Point, float Radius)
	{
		const float Limit = DodgeArena::HalfSize - Radius - 40.f;
		return FVector(FMath::Clamp(Point.X, -Limit, Limit), FMath::Clamp(Point.Y, -Limit, Limit), DodgeArena::FloorTopZ);
	}
}

void ADodgeGameMode::SpawnIcicle(const FVector& Where, float WarnSeconds)
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FVector OnFloor(Where.X, Where.Y, DodgeArena::FloorTopZ);
	if (ADodgeIcicle* Icicle = GetWorld()->SpawnActor<ADodgeIcicle>(ADodgeIcicle::StaticClass(), OnFloor, FRotator::ZeroRotator, Params))
	{
		Icicle->Setup(OnFloor, WarnSeconds);
	}
}

void ADodgeGameMode::UpdateIcicles(float DeltaSeconds)
{
	IcicleCountdown -= DeltaSeconds;
	if (IcicleCountdown > 0.f || GetPhaseTimeLeft() < 1.5f)
	{
		return;
	}
	const ADodgeCharacter* Player = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Player || Player->IsDead())
	{
		return;
	}
	const FIcicleWave& Config = LevelTwoIcicles[FMath::Clamp(WaveIndex, 0, static_cast<int32>(UE_ARRAY_COUNT(LevelTwoIcicles)) - 1)];
	const float Through = FMath::Clamp(PhaseTime / FMath::Max(GetWave().Seconds, 1.f), 0.f, 1.f);
	IcicleCountdown = FMath::Lerp(Config.IntervalStart, Config.IntervalEnd, Through) * FMath::FRandRange(0.8f, 1.2f);
	++IciclePatternCount;

	const float Radius = ADodgeIcicle::DefaultRadius;
	const FVector Here = Player->GetActorLocation();
	// Aimed where he is heading, so standing still or running straight both get caught.
	const FVector Lead = (Player->GetVelocity() * FVector(1.f, 1.f, 0.f) * Config.Warn * 0.5f).GetClampedToMaxSize(250.f);
	const FVector Aim = ClampToArena(Here + Lead + FMath::VRand().GetSafeNormal2D() * FMath::FRandRange(0.f, 50.f), Radius);

	// Wave 1 starts gently: the very first one falls in plain view in front of him, to show what to look for.
	if (WaveIndex == 0 && IciclePatternCount <= 1)
	{
		SpawnIcicle(ClampToArena(Here + FVector(320.f, 60.f, 0.f), Radius), Config.Warn + 0.2f);
		IcicleCountdown = 2.6f;
		return;
	}

	const float Roll = FMath::FRand();
	const bool bLine = Config.Patterns >= 3 && Roll < 0.25f;
	const bool bScatter = !bLine && Config.Patterns >= 2 && Roll < 0.6f;
	if (bLine)
	{
		MarkEvent(TEXT("IcicleLine"));
		// A row of icicles across the arena through where he is, falling one after the other from one end:
		// step off the line.
		static const FVector Directions[] = { FVector(1.f, 0.f, 0.f), FVector(0.f, 1.f, 0.f), FVector(0.7071f, 0.7071f, 0.f),
			FVector(0.7071f, -0.7071f, 0.f) };
		const FVector Along = Directions[FMath::RandRange(0, 3)] * (FMath::RandBool() ? 1.f : -1.f);
		const int32 Count = 7;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const FVector Spot = Aim + Along * (2.f * Radius) * (Index - (Count - 1) * 0.5f);
			if (FMath::Abs(Spot.X) > DodgeArena::HalfSize - Radius - 40.f || FMath::Abs(Spot.Y) > DodgeArena::HalfSize - Radius - 40.f)
			{
				continue;
			}
			SpawnIcicle(Spot, Config.Warn + 0.1f + 0.09f * Index);
		}
		IcicleCountdown += 0.8f;
	}
	else if (bScatter)
	{
		// One at him and a few round about, spaced so there is always room between them.
		TArray<FVector> Spots = { Aim };
		const int32 Count = FMath::RandRange(2, FMath::Max(2, Config.ScatterMax));
		for (int32 Attempt = 0; Attempt < 40 && Spots.Num() < Count; ++Attempt)
		{
			const FVector Candidate = ClampToArena(Here + FMath::VRand().GetSafeNormal2D() * FMath::FRandRange(260.f, 700.f), Radius);
			bool bClear = true;
			for (const FVector& Spot : Spots)
			{
				bClear &= FVector::Dist2D(Spot, Candidate) > 2.f * Radius + 90.f;
			}
			if (bClear)
			{
				Spots.Add(Candidate);
			}
		}
		for (int32 Index = 0; Index < Spots.Num(); ++Index)
		{
			SpawnIcicle(Spots[Index], Config.Warn + 0.14f * Index);
		}
	}
	else
	{
		SpawnIcicle(Aim, Config.Warn);
	}
}

void ADodgeGameMode::PlayArenaSoundAt(const UObject* WorldContext, USoundBase* Sound, const FVector& Location, float Volume, float Pitch)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	ADodgeGameMode* GameMode = World ? World->GetAuthGameMode<ADodgeGameMode>() : nullptr;
	if (!Sound || !GameMode)
	{
		return;
	}
	// Slowed time lowers it, like the other world sounds.
	Pitch *= FMath::Clamp(FMath::Sqrt(UGameplayStatics::GetGlobalTimeDilation(World)), 0.5f, 1.f);
	DodgeAutopilot::LogSound(GameMode, Sound, Volume * GameMode->MasterVolume, Pitch, &Location); // Trailer sound log (flag only).
	UGameplayStatics::PlaySoundAtLocation(GameMode, Sound, Location, Volume * GameMode->MasterVolume, Pitch, 0.f, GameMode->WorldAttenuation);
}
