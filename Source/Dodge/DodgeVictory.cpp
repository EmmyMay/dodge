#include "DodgeVictory.h"

#include "DodgeCharacter.h"
#include "DodgeFX.h"
#include "DodgeGameMode.h"
#include "DodgeNinjaAnimInstance.h"
#include "DodgePlayerController.h"
#include "DodgeProjectile.h"
#include "Components/SkeletalMeshComponent.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"

namespace
{
	const FLinearColor VictoryGold(1.f, 0.72f, 0.28f);
	const FLinearColor VictoryWarm(1.f, 0.88f, 0.6f);
	const FLinearColor PetalPink(0.95f, 0.38f, 0.52f);

	/** The fireworks' colours: gold, vermilion, jade, pale violet and a blossom white. */
	const FLinearColor FireworkColors[] = {
		FLinearColor(1.f, 0.7f, 0.25f), FLinearColor(1.f, 0.28f, 0.16f), FLinearColor(0.35f, 1.f, 0.62f),
		FLinearColor(0.72f, 0.6f, 1.f), FLinearColor(1.f, 0.82f, 0.86f),
	};

	/** The slow motion at the start: how long (real seconds, easing back at the end) and how slow. */
	constexpr float SlowSeconds = 1.25f;
	constexpr float SlowScale = 0.18f;

	/** The ninjas' bow: how deep (degrees of hunch), and when it goes down and comes back up. */
	constexpr float BowDepth = -38.f;
	constexpr float BowDown = 1.3f;
	constexpr float BowDownSeconds = 0.55f;
	constexpr float BowUp = 3.9f;
	constexpr float BowUpSeconds = 0.7f;

	constexpr float FireworksFrom = 1.6f;
}

ADodgeVictory::ADodgeVictory()
{
	PrimaryActorTick.bCanEverTick = true;
	// Ticks after the ninjas, so their bow is not overwritten (see Begin).
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetCanBeDamaged(false);
}

void ADodgeVictory::Begin(ADodgeCharacter* InPlayer, const TArray<AActor*>& InThrowers)
{
	Player = InPlayer;
	bPlaying = true;
	Age = 0.f;

	// The ninjas aim with their upper body every tick (ADodgeLauncher::UpdateLook). This ticks after them, and their
	// skeletons after this, so the bow set here is the one their animation uses.
	for (AActor* Thrower : InThrowers)
	{
		if (!IsValid(Thrower))
		{
			continue;
		}
		Throwers.Add(Thrower);
		AddTickPrerequisiteActor(Thrower);
		USkeletalMeshComponent* Mesh = Thrower->FindComponentByClass<USkeletalMeshComponent>();
		if (Mesh)
		{
			Mesh->AddTickPrerequisiteActor(this);
		}
		ThrowerMeshes.Add(Mesh);
		ThrowerAnimations.Add(Mesh ? Cast<UDodgeNinjaAnimInstance>(Mesh->GetAnimInstance()) : nullptr);
	}

	ADodgeGameMode::MarkEvent(TEXT("VictoryBegin"));
	Shatter();
	if (InPlayer)
	{
		if (ADodgePlayerController* Controller = Cast<ADodgePlayerController>(InPlayer->GetController()))
		{
			Controller->StartVictorySlowMotion(SlowSeconds, SlowScale);
		}
		InPlayer->StartVictoryCamera();
	}
	ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::FocusIn, 0.8f, 0.8f);
	UE_LOG(LogTemp, Display, TEXT("DodgeVictory: begin (%d ninjas)"), Throwers.Num());
}

void ADodgeVictory::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	for (int32 Index = 0; Index < Throwers.Num(); ++Index)
	{
		if (AActor* Actor = Throwers[Index].Get())
		{
			RemoveTickPrerequisiteActor(Actor);
			if (USkeletalMeshComponent* Mesh = ThrowerMeshes.IsValidIndex(Index) ? ThrowerMeshes[Index].Get() : nullptr)
			{
				Mesh->RemoveTickPrerequisiteActor(this);
			}
		}
	}
	Super::EndPlay(EndPlayReason);
}

bool ADodgeVictory::Skip()
{
	if (!bPlaying || Age < SkipAfter)
	{
		return false;
	}
	bSkipped = true;
	UE_LOG(LogTemp, Display, TEXT("DodgeVictory: skipped at %.2f s"), Age);
	Finish();
	return true;
}

void ADodgeVictory::Finish()
{
	if (!bPlaying)
	{
		return;
	}
	bPlaying = false;
	// Put the ninjas straight again (UpdateLook takes over from here).
	for (const TWeakObjectPtr<UDodgeNinjaAnimInstance>& Animation : ThrowerAnimations)
	{
		if (UDodgeNinjaAnimInstance* Found = Animation.Get())
		{
			Found->BendBack = 0.f;
		}
	}
	UE_LOG(LogTemp, Display, TEXT("DodgeVictory: done at %.2f s"), Age);
}

void ADodgeVictory::Shatter()
{
	// Every weapon still flying bursts apart in its own colour, slowed with the world, so the last wave ends on a
	// spray of sparks instead of blades thudding in after the fact.
	int32 Count = 0;
	for (TActorIterator<ADodgeProjectile> It(GetWorld()); It; ++It)
	{
		ADodgeProjectile* Projectile = *It;
		if (!IsValid(Projectile) || Projectile->GetVelocity().SizeSquared() < FMath::Square(100.f))
		{
			continue;
		}
		const FVector At = Projectile->GetActorLocation();
		const FLinearColor Color = ADodgeProjectile::GetColor(Projectile->GetType());
		DodgeFX::Sparks(this, At, FVector::ZeroVector, Color, 16, 900.f, 0.9f);
		DodgeFX::Sparks(this, At, FVector::ZeroVector, VictoryWarm, 6, 600.f, 0.6f);
		DodgeFX::Flash(this, At, Color, 70.f, 0.3f);
		DodgeFX::Shockwave(this, At, Projectile->GetVelocity().GetSafeNormal(), Color, 90.f, 0.4f, 3.f, 0.8f);
		if (Count < 4)
		{
			// Scripted: all four rising clangs play (the usual 60 ms thinning of clangs would keep only the first).
			ADodgeGameMode::PlayDodgeSoundAt(this, EDodgeSound::Clang, At, 0.45f, 1.35f + 0.08f * Count, true);
		}
		Projectile->Destroy();
		++Count;
	}
	if (Count > 0)
	{
		UE_LOG(LogTemp, Display, TEXT("DodgeVictory: shattered %d weapons"), Count);
	}
}

void ADodgeVictory::GoldenBurst()
{
	const ADodgeCharacter* Hero = Player.Get();
	if (!Hero)
	{
		return;
	}
	ADodgeGameMode::MarkEvent(TEXT("VictoryGoldenBurst"));
	const FVector Center = Hero->GetActorLocation();
	const FVector Feet = Center - FVector(0.f, 0.f, 88.f);
	const FVector Chest = Center + FVector(0.f, 0.f, 30.f);

	// Light pours out of him: a soft gold bloom, a ring racing across the floor, a halo standing up behind him,
	// sparks thrown high, and motes rising round him like embers.
	DodgeFX::Flash(this, Chest, VictoryGold, 230.f, 0.55f);
	DodgeFX::Flash(this, Chest, VictoryWarm, 110.f, 0.3f);
	DodgeFX::Shockwave(this, Feet + FVector(0.f, 0.f, 4.f), FVector::UpVector, VictoryGold, 950.f, 1.0f, 2.2f, 1.2f);
	DodgeFX::Shockwave(this, Feet + FVector(0.f, 0.f, 4.f), FVector::UpVector, VictoryWarm, 520.f, 0.7f, 3.5f, 0.8f);
	DodgeFX::Sparks(this, Chest, FVector::UpVector, VictoryGold, 36, 1300.f, 1.1f);
	DodgeFX::Sparks(this, Chest, FVector::ZeroVector, VictoryWarm, 18, 900.f, 0.8f);
	DodgeFX::Motes(this, Center, VictoryGold, 26, 130.f, 170.f, 1.3f, 2.2f);
	DodgeFX::LightFlash(this, Chest, VictoryGold, 70.f, 700.f, 0.9f);

	// Petals: a swirl thrown up round him that tumbles down slowly.
	ADodgeBurst* Petals = ADodgeBurst::Acquire(this, Center);
	UStaticMesh* PetalMesh = DodgeFX::WeaponMesh(TEXT("FX_Petal"));
	UMaterialInterface* Surface = DodgeFX::SurfaceMaterial();
	if (Petals && PetalMesh && Surface)
	{
		for (int32 Index = 0; Index < 46; ++Index)
		{
			const float Angle = FMath::FRandRange(0.f, UE_TWO_PI);
			const FVector Out(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
			const FVector From = Center + Out * FMath::FRandRange(20.f, 90.f) + FVector(0.f, 0.f, FMath::FRandRange(-40.f, 60.f));
			const FVector Velocity = Out * FMath::FRandRange(180.f, 520.f) + FVector(0.f, 0.f, FMath::FRandRange(380.f, 820.f));
			const float Shade = FMath::FRandRange(0.9f, 1.08f);
			FLinearColor Color = FMath::FRand() < 0.2f ? FLinearColor(1.f, 0.7f, 0.78f) : PetalPink;
			Color *= Shade;
			ADodgeBurst::FPiece& Piece = Petals->AddPiece(PetalMesh, Surface, Color, From, Velocity, FMath::FRandRange(2.6f, 3.6f));
			if (Piece.Material)
			{
				Piece.Material->SetScalarParameterValue(TEXT("Roughness"), 0.55f);
				Piece.Material->SetScalarParameterValue(TEXT("Metallic"), 0.f);
				Piece.Material->SetScalarParameterValue(TEXT("Glow"), 0.45f);
			}
			const float Size = FMath::FRandRange(3.f, 4.4f);
			Piece.StartScale = FVector(Size);
			Piece.EndScale = FVector(Size * 0.6f);
			Piece.Gravity = 420.f;
			Piece.Drag = 2.2f;
			Piece.Wobble = FMath::FRandRange(40.f, 90.f);
			Piece.Phase = FMath::FRandRange(0.f, UE_TWO_PI);
			Piece.Spin = FMath::FRandRange(160.f, 360.f) * (FMath::RandBool() ? 1.f : -1.f);
			Piece.Rotation = FRotator(FMath::FRandRange(-60.f, 60.f), FMath::FRandRange(0.f, 360.f), FMath::FRandRange(-60.f, 60.f));
		}
	}

	ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Victory, 1.f, 1.f);
	ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Style, 0.45f, 0.75f);
}

ADodgeVictory::FFirework ADodgeVictory::GetFirework(int32 Index)
{
	// Alternately left and right of the title, high in the sky, one about every half second from 1.6 s.
	FRandomStream Random(9127 + Index * 131);
	FFirework Firework;
	Firework.LaunchAt = FireworksFrom + 0.46f * Index + Random.FRandRange(0.f, 0.14f);
	Firework.BurstAt = Firework.LaunchAt + FireworkRise;
	const bool bLeft = Index % 2 == 0;
	Firework.Screen = FVector2D(bLeft ? Random.FRandRange(0.07f, 0.26f) : Random.FRandRange(0.74f, 0.93f), Random.FRandRange(0.15f, 0.36f));
	Firework.Color = FireworkColors[Index % UE_ARRAY_COUNT(FireworkColors)];
	Firework.Inner = FireworkColors[(Index + 2) % UE_ARRAY_COUNT(FireworkColors)];
	Firework.Seed = 7001 + Index * 37;
	return Firework;
}

void ADodgeVictory::UpdateFireworks()
{
	// The HUD draws them; this gives each its sound: a thin whistle going up, a far thump and crackle as it bursts.
	while (FireworksLaunched < FireworkCount && Age >= GetFirework(FireworksLaunched).LaunchAt)
	{
		ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::NearMiss, 0.12f, 1.7f, true); // Not thinned with the weapons' sounds.
		++FireworksLaunched;
	}
	while (FireworksBurst < FireworkCount && Age >= GetFirework(FireworksBurst).BurstAt)
	{
		ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Land, 0.35f, 0.55f);
		ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Clang, 0.07f, 2.2f, true);
		++FireworksBurst;
	}
}

void ADodgeVictory::UpdateBows()
{
	for (int32 Order = 0; Order < ThrowerAnimations.Num(); ++Order)
	{
		// Found once in Begin (it used to search each ninja's components every frame of the celebration).
		UDodgeNinjaAnimInstance* Animation = ThrowerAnimations[Order].Get();
		if (!Animation && ThrowerMeshes[Order].IsValid())
		{
			// Its animation was remade since Begin: find it again.
			Animation = Cast<UDodgeNinjaAnimInstance>(ThrowerMeshes[Order]->GetAnimInstance());
			ThrowerAnimations[Order] = Animation;
		}
		if (!Animation || !Throwers[Order].IsValid())
		{
			continue;
		}
		// One after another round the ring, a slow formal bow, held, then upright again.
		const float Start = BowDown + 0.1f * Order;
		const float Down = FMath::SmoothStep(Start, Start + BowDownSeconds, Age);
		const float Up = FMath::SmoothStep(BowUp + 0.05f * Order, BowUp + 0.05f * Order + BowUpSeconds, Age);
		const float Weight = Down * (1.f - Up);
		if (Weight > 0.f)
		{
			Animation->BendBack = FMath::Lerp(Animation->BendBack, BowDepth, Weight);
			Animation->LookYaw *= 1.f - 0.6f * Weight;
		}
	}
}

void ADodgeVictory::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bPlaying)
	{
		return;
	}

	// Real time: the slow motion does not stretch the celebration.
	const float Delta = FMath::Min(static_cast<float>(FApp::GetDeltaTime()), 0.1f);
	Age += Delta;
	ADodgeCharacter* Hero = Player.Get();
	if (Hero)
	{
		Hero->UpdateVictoryCamera(Delta);
	}

	if (!bBurst && Age >= BurstAt)
	{
		bBurst = true;
		GoldenBurst();
	}
	// His flourish, as soon as he is on his feet and between moves (tries until 3 s, then lets it go).
	if (bBurst && !bPosed && Hero && Age < 3.f)
	{
		bPosed = Hero->PlayVictoryPose();
	}

	const ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	const int32 Stars = GameMode ? GameMode->GetStars() : 1;
	while (StarsChimed < Stars && Age >= StarAt(StarsChimed))
	{
		ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Star, 0.9f, 1.f + 0.12f * StarsChimed);
		++StarsChimed;
	}
	if (!bBestShown && GameMode && GameMode->IsNewBest() && Age >= BestAt)
	{
		bBestShown = true;
		ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Style, 0.7f, 1.2f);
	}

	UpdateFireworks();
	UpdateBows();

	if (Age >= Length)
	{
		Finish();
	}
}
