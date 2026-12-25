#include "DodgePowerFX.h"

#include "DodgeCharacter.h"
#include "DodgeFX.h"
#include "DodgeGameMode.h"
#include "DodgeLauncher.h"
#include "DodgePlayerController.h"
#include "DodgeProjectile.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkinnedAsset.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"

namespace
{
	const FLinearColor Ember(1.f, 0.26f, 0.06f);
	const FLinearColor EmberGold(1.f, 0.55f, 0.15f);
	const FLinearColor ShieldCyan(0.25f, 0.8f, 1.f);
	const FLinearColor FocusViolet(0.62f, 0.35f, 1.f);
	const FLinearColor StyleGold(1.f, 0.75f, 0.2f);

	/** Moves Value towards Target at Rate per second. */
	float Approach(float Value, float Target, float Rate, float DeltaSeconds)
	{
		return FMath::FInterpConstantTo(Value, Target, DeltaSeconds, Rate);
	}

	void Hide(UPrimitiveComponent* Component)
	{
		if (Component && Component->IsVisible())
		{
			Component->SetVisibility(false);
		}
	}

	void Show(UPrimitiveComponent* Component)
	{
		if (Component && !Component->IsVisible())
		{
			Component->SetVisibility(true);
		}
	}
}

// ---- Subsystem ------------------------------------------------------------------------------

bool UDodgePowerFXSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UDodgePowerFXSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	PowerFX = InWorld.SpawnActor<ADodgePowerFX>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
}

// ---- Power FX -------------------------------------------------------------------------------

ADodgePowerFX* ADodgePowerFX::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const UDodgePowerFXSubsystem* Subsystem = World ? World->GetSubsystem<UDodgePowerFXSubsystem>() : nullptr;
	return Subsystem ? Subsystem->GetPowerFX() : nullptr;
}

ADodgePowerFX::ADodgePowerFX()
{
	PrimaryActorTick.bCanEverTick = true;
	// After the player has moved and been posed this frame, so everything sits on him without lagging.
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	SetCanBeDamaged(false);

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	auto MakeMesh = [this](FName Name)
	{
		UStaticMeshComponent* Mesh = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Mesh->SetupAttachment(Root);
		Mesh->SetUsingAbsoluteLocation(true);
		Mesh->SetUsingAbsoluteRotation(true);
		Mesh->SetUsingAbsoluteScale(true);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetGenerateOverlapEvents(false);
		Mesh->SetCastShadow(false);
		Mesh->SetVisibility(false);
		return Mesh;
	};
	auto MakeTrail = [this](FName Name)
	{
		UDodgeTrailComponent* Trail = CreateDefaultSubobject<UDodgeTrailComponent>(Name);
		Trail->SetupAttachment(Root);
		return Trail;
	};
	for (int32 Index = 0; Index < MaxOrbs; ++Index)
	{
		OrbCores.Add(MakeMesh(*FString::Printf(TEXT("OrbCore%d"), Index)));
		OrbHalos.Add(MakeMesh(*FString::Printf(TEXT("OrbHalo%d"), Index)));
		OrbTrails.Add(MakeTrail(*FString::Printf(TEXT("OrbTrail%d"), Index)));
	}
	for (int32 Index = 0; Index < 2; ++Index)
	{
		FootGlows.Add(MakeMesh(*FString::Printf(TEXT("FootGlow%d"), Index)));
		FootTrails.Add(MakeTrail(*FString::Printf(TEXT("FootTrail%d"), Index)));
	}
	for (int32 Index = 0; Index < ShardCount; ++Index)
	{
		Shards.Add(MakeMesh(*FString::Printf(TEXT("Shard%d"), Index)));
	}
	ShieldRing = MakeMesh(TEXT("ShieldRing"));
	for (int32 Index = 0; Index < 4; ++Index)
	{
		WindTrails.Add(MakeTrail(*FString::Printf(TEXT("WindTrail%d"), Index)));
	}
	for (int32 Index = 0; Index < 2; ++Index)
	{
		SkateTrails.Add(MakeTrail(*FString::Printf(TEXT("SkateTrail%d"), Index)));
		SkateBlades.Add(MakeMesh(*FString::Printf(TEXT("SkateBlade%d"), Index)));
	}
	for (int32 Index = 0; Index < FrostCount; ++Index)
	{
		FrostRings.Add(MakeMesh(*FString::Printf(TEXT("FrostRing%d"), Index)));
		FrostGlows.Add(MakeMesh(*FString::Printf(TEXT("FrostGlow%d"), Index)));
	}
}

void ADodgePowerFX::BeginPlay()
{
	Super::BeginPlay();

	auto Glowing = [](UStaticMeshComponent* Mesh, UStaticMesh* Shape, const FLinearColor& Color, float Glow, float Softness, float WhiteCore)
	{
		Mesh->SetStaticMesh(Shape);
		UMaterialInstanceDynamic* Material = Mesh->CreateDynamicMaterialInstance(0, DodgeFX::GlowMaterial());
		if (Material)
		{
			Material->SetVectorParameterValue(TEXT("Color"), Color);
			Material->SetScalarParameterValue(TEXT("Glow"), Glow);
			Material->SetScalarParameterValue(TEXT("Softness"), Softness);
			Material->SetScalarParameterValue(TEXT("WhiteCore"), WhiteCore);
			Material->SetScalarParameterValue(TEXT("Fade"), 0.f);
		}
		return Material;
	};

	// Kick Back's charge orbs: a hot white-gold seed in a soft ember glow, each drawing a fine comet tail.
	for (int32 Index = 0; Index < MaxOrbs; ++Index)
	{
		OrbCoreMaterials.Add(Glowing(OrbCores[Index], DodgeFX::SphereMesh(), EmberGold, 2.6f, 1.f, 0.55f));
		OrbHaloMaterials.Add(Glowing(OrbHalos[Index], DodgeFX::SphereMesh(), Ember, 0.75f, 2.4f, 0.f));
		OrbTrails[Index]->Setup(Ember, 6.f, 0.22f, 1.6f);
		OrbTrails[Index]->SetHead(OrbCores[Index]);
		OrbTrails[Index]->SetEmitting(false);
	}
	// Glowing feet, and streaks behind them that only show on a fast kick or step.
	for (int32 Index = 0; Index < 2; ++Index)
	{
		FootGlowMaterials.Add(Glowing(FootGlows[Index], DodgeFX::SphereMesh(), Ember, 0.9f, 2.f, 0.f));
		FootTrails[Index]->Setup(Ember, 18.f, 0.2f, 1.8f);
		FootTrails[Index]->SetSpeedForFull(650.f);
		FootTrails[Index]->SetEmitting(false);
	}
	for (UDodgeTrailComponent* Trail : OrbTrails)
	{
		Trail->SetTickGroup(TG_PostUpdateWork);
		Trail->PrimaryComponentTick.AddPrerequisite(this, PrimaryActorTick);
	}
	for (UDodgeTrailComponent* Trail : FootTrails)
	{
		Trail->SetTickGroup(TG_PostUpdateWork);
	}

	// The shield's shards: little cut crystals, lit, with an inner cyan light.
	UStaticMesh* Crystal = DodgeFX::WeaponMesh(TEXT("FX_Crystal"));
	for (UStaticMeshComponent* Shard : Shards)
	{
		Shard->SetStaticMesh(Crystal ? Crystal : DodgeFX::CubeMesh());
		UMaterialInstanceDynamic* Material = Shard->CreateDynamicMaterialInstance(0, DodgeFX::SurfaceMaterial());
		if (Material)
		{
			Material->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.1f, 0.55f, 1.f));
			Material->SetScalarParameterValue(TEXT("Glow"), 0.45f);
			Material->SetScalarParameterValue(TEXT("Roughness"), 0.1f);
			Material->SetScalarParameterValue(TEXT("Metallic"), 0.2f);
		}
		ShardMaterials.Add(Material);
	}
	ShieldRingMaterial = Glowing(ShieldRing, DodgeFX::GlowRingMesh(), ShieldCyan, 1.f, 1.6f, 0.f);

	if (UMaterialInterface* Aura = DodgeFX::AuraMaterial())
	{
		AuraMaterial = UMaterialInstanceDynamic::Create(Aura, this);
	}

	SetupNewPowerFX();

	bShowcase = FParse::Param(FCommandLine::Get(), TEXT("DodgePowerShowcase"));
	bShowcaseShots = !FParse::Param(FCommandLine::Get(), TEXT("DodgePowerShowcaseNoShots"));
	FParse::Value(FCommandLine::Get(), TEXT("DodgeShotPrefix="), ShotPrefix);
	bShowcaseFocusTime = bShowcase && FParse::Param(FCommandLine::Get(), TEXT("DodgePowerShowcaseFocusTime"));
	bOutrunTest = !bShowcase && FParse::Param(FCommandLine::Get(), TEXT("DodgeOutrunTest"));
}

bool ADodgePowerFX::FindPlayer()
{
	ADodgeCharacter* Found = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Found)
	{
		return false;
	}
	if (Found == Player.Get() && Skin.IsValid() && Skeleton.IsValid())
	{
		return true;
	}
	Player = Found;
	Skeleton = Found->GetMesh();
	Skin = nullptr;
	TInlineComponentArray<USkeletalMeshComponent*> Meshes(Found);
	for (USkeletalMeshComponent* Mesh : Meshes)
	{
		if (Mesh != Found->GetMesh() && (Mesh->GetFName() == TEXT("Skin") || !Skin.IsValid()))
		{
			Skin = Mesh;
		}
	}
	if (!Skin.IsValid())
	{
		Skin = Skeleton;
	}
	if (USkeletalMeshComponent* Posed = Skeleton.Get())
	{
		FootTrails[0]->SetHead(Posed, TEXT("ball_l"));
		FootTrails[1]->SetHead(Posed, TEXT("ball_r"));
		for (UDodgeTrailComponent* Trail : FootTrails)
		{
			Trail->ClearTrail();
		}
	}

	// Focus's afterimages: copies of James, posed like him at a moment and left behind as violet light.
	for (UPoseableMeshComponent* Ghost : Ghosts)
	{
		if (Ghost)
		{
			Ghost->DestroyComponent();
		}
	}
	Ghosts.Reset();
	GhostMaterials.Reset();
	USkeletalMeshComponent* Visible = Skin.Get();
	if (Visible && Visible->GetSkinnedAsset())
	{
		for (int32 Index = 0; Index < GhostCount; ++Index)
		{
			UPoseableMeshComponent* Ghost = NewObject<UPoseableMeshComponent>(this);
			Ghost->SetupAttachment(Root);
			Ghost->SetUsingAbsoluteLocation(true);
			Ghost->SetUsingAbsoluteRotation(true);
			Ghost->SetUsingAbsoluteScale(true);
			Ghost->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Ghost->SetCastShadow(false);
			Ghost->SetSkinnedAssetAndUpdate(Visible->GetSkinnedAsset());
			Ghost->SetVisibility(false);
			Ghost->RegisterComponent();
			UMaterialInstanceDynamic* Material = AuraMaterial ? UMaterialInstanceDynamic::Create(DodgeFX::AuraMaterial(), this) : nullptr;
			if (Material)
			{
				Material->SetVectorParameterValue(TEXT("Color"), FocusViolet);
				Material->SetScalarParameterValue(TEXT("Glow"), 0.9f);
				Material->SetScalarParameterValue(TEXT("RimPower"), 1.8f);
				Material->SetScalarParameterValue(TEXT("Core"), 0.12f);
				Material->SetScalarParameterValue(TEXT("BandAmount"), 0.35f);
				Material->SetScalarParameterValue(TEXT("BandScale"), 0.09f);
				Material->SetScalarParameterValue(TEXT("BandSpeed"), 2.f);
				Material->SetScalarParameterValue(TEXT("Fade"), 0.f);
				for (int32 Slot = 0; Slot < Ghost->GetNumMaterials(); ++Slot)
				{
					Ghost->SetMaterial(Slot, Material);
				}
			}
			Ghosts.Add(Ghost);
			GhostMaterials.Add(Material);
			GhostAge[Index] = 100.f;
		}
	}
	BuildSpeedGhosts(Visible);
	bOverlaySet = false;
	return true;
}

FVector ADodgePowerFX::Bone(FName Name, const FVector& Fallback) const
{
	const USkeletalMeshComponent* Posed = Skeleton.Get();
	if (Posed && Posed->GetBoneIndex(Name) != INDEX_NONE)
	{
		return Posed->GetSocketLocation(Name);
	}
	return Fallback;
}

float ADodgePowerFX::EndingFlicker(float Remaining, float Window, float Time)
{
	if (Remaining >= Window)
	{
		return 1.f;
	}
	// Dims through the last seconds, and stutters faster the closer it gets.
	const float Left = FMath::Clamp(Remaining / Window, 0.f, 1.f);
	const float Rate = FMath::Lerp(14.f, 5.f, Left);
	const bool bOff = FMath::Frac(Time * Rate) < FMath::Lerp(0.45f, 0.15f, Left);
	return FMath::Lerp(0.45f, 1.f, Left) * (bOff ? 0.25f : 1.f);
}

void ADodgePowerFX::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float RealDelta = FApp::GetDeltaTime();
	if (bShowcase)
	{
		RunShowcase(RealDelta);
	}
	else if (bOutrunTest)
	{
		RunOutrunTest(RealDelta);
	}
	if (!FindPlayer())
	{
		return;
	}
	ADodgeCharacter* Dodger = Player.Get();
	// Keep pace with the player, who runs at full speed in Focus while the world slows. DeltaSeconds already carries
	// last frame's CustomTimeDilation (the engine passes world delta x dilation), so start again from the world's delta
	// rather than multiplying the dilation in twice.
	CustomTimeDilation = Dodger->CustomTimeDilation;
	const float Delta = GetWorld()->GetDeltaSeconds() * CustomTimeDilation;
	const float Time = GetWorld()->GetTimeSeconds();
	// Quick to give way to a weapon coming in, slower to come back once it has passed (real time, so it works the
	// same in bullet time).
	const float CalmTarget = 1.f - 0.65f * DodgeFX::ThreatNearPlayer(this);
	ThreatCalm = FMath::FInterpConstantTo(ThreatCalm, CalmTarget, RealDelta, CalmTarget < ThreatCalm ? 6.f : 2.5f);

	UpdateKickBack(Delta, Time);
	UpdateShield(Delta, Time);
	UpdateFocus(Delta, RealDelta, Time);
	UpdateGold(Delta, Time);
	UpdateSmoke(Delta, Time);
	UpdateSpeed(Delta, RealDelta, Time);
	UpdateStillWater(Delta, RealDelta, Time);
	UpdateThunder(Delta, Time);
	UpdateCloud(Delta, Time);
	UpdateSkates(Delta, Time);
	UpdateAura(Delta, Time);

	if (bShowcase)
	{
		// The orbs should circle at 150 degrees a second of the player's time, which in Focus is real time too.
		SpinLogClock += RealDelta;
		SpinLogOld += DeltaSeconds * CustomTimeDilation * 150.f;
		if (SpinLogClock >= 1.f)
		{
			UE_LOG(LogTemp, Display, TEXT("DodgePowerFX: orbit %.0f deg per real second (the old double dilation: %.0f) (focus %d, player dilation %.2f, world %.2f)"),
				(OrbSpin - SpinLogFrom) / SpinLogClock, SpinLogOld / SpinLogClock, FocusIntensity > 0.5f ? 1 : 0, CustomTimeDilation,
				UGameplayStatics::GetGlobalTimeDilation(this));
			SpinLogClock = 0.f;
			SpinLogFrom = OrbSpin;
			SpinLogOld = 0.f;
		}
	}
}

// ---- Kick Back ------------------------------------------------------------------------------

void ADodgePowerFX::UpdateKickBack(float DeltaSeconds, float Time)
{
	ADodgeCharacter* Dodger = Player.Get();
	const bool bDead = Dodger->IsDead();
	const int32 Charges = bDead ? 0 : Dodger->GetKickBackCharges();
	const float Remaining = Dodger->GetKickBackRemaining();
	const bool bActive = Charges > 0;
	const float Flicker = bActive ? EndingFlicker(Remaining, 3.f, Time) : 1.f;
	KickIntensity = Approach(KickIntensity, bActive ? 1.f : 0.f, bActive ? 4.f : 5.f, DeltaSeconds);

	const FVector Center = Dodger->GetActorLocation() + FVector(0.f, 0.f, -8.f);
	auto OrbLocation = [&](int32 Index)
	{
		const float Angle = FMath::DegreesToRadians(OrbSpin + Index * 120.f);
		return Center + FVector(FMath::Cos(Angle) * 80.f, FMath::Sin(Angle) * 80.f, 14.f * FMath::Sin(Time * 2.3f + Index * 2.1f));
	};

	// Charges coming and going: new orbs bloom in; a kick spends one into the strike; time running out bursts the rest.
	if (Charges > OrbsShown)
	{
		for (int32 Index = OrbsShown; Index < FMath::Min(Charges, MaxOrbs); ++Index)
		{
			OrbScale[Index] = 0.f;
			OrbTrails[Index]->ClearTrail();
			DodgeFX::Flash(this, OrbLocation(Index), Ember, 20.f, 0.25f);
		}
		OrbsShown = FMath::Min(Charges, MaxOrbs);
	}
	else if (Charges < OrbsShown)
	{
		const bool bKicked = Time - LastStrikeTime < 0.3f;
		for (int32 Index = OrbsShown - 1; Index >= Charges; --Index)
		{
			if (bKicked && Index == OrbsShown - 1)
			{
				SpendOrb(Index, LastStrike);
			}
			else
			{
				BurstOrb(Index);
			}
		}
		if (Charges == 0)
		{
			// The power is over: a last ember breath off the feet.
			const FVector Feet = Dodger->GetFeetLocation();
			DodgeFX::Shockwave(this, Feet + FVector(0.f, 0.f, 4.f), FVector::UpVector, Ember, 170.f, 0.5f, 3.f, 0.8f);
			DodgeFX::Motes(this, Feet + FVector(0.f, 0.f, 30.f), EmberGold, 12, 40.f, 160.f, 1.f, 0.9f);
			PulseAura(EmberGold, 0.45f, 0.6f, 0.f);
		}
		OrbsShown = Charges;
	}

	OrbSpin += DeltaSeconds * 150.f;
	for (int32 Index = 0; Index < MaxOrbs; ++Index)
	{
		const bool bShown = Index < OrbsShown && !bDead;
		if (!bShown)
		{
			Hide(OrbCores[Index]);
			Hide(OrbHalos[Index]);
			OrbTrails[Index]->SetEmitting(false);
			continue;
		}
		OrbScale[Index] = Approach(OrbScale[Index], 1.f, 4.f, DeltaSeconds);
		const float Grow = 1.f - FMath::Square(1.f - OrbScale[Index]);
		const FVector Location = OrbLocation(Index);
		const float Throb = 1.f + 0.15f * FMath::Sin(Time * 9.f + Index * 1.7f);
		Show(OrbCores[Index]);
		Show(OrbHalos[Index]);
		OrbCores[Index]->SetWorldLocation(Location);
		OrbHalos[Index]->SetWorldLocation(Location);
		OrbCores[Index]->SetWorldScale3D(FVector(0.065f * Grow * Throb));
		OrbHalos[Index]->SetWorldScale3D(FVector(0.24f * Grow));
		if (OrbCoreMaterials[Index])
		{
			OrbCoreMaterials[Index]->SetScalarParameterValue(TEXT("Fade"), Flicker * ThreatCalm);
		}
		if (OrbHaloMaterials[Index])
		{
			OrbHaloMaterials[Index]->SetScalarParameterValue(TEXT("Fade"), 0.7f * Flicker * ThreatCalm * (0.8f + 0.2f * Throb));
		}
		OrbTrails[Index]->SetEmitting(true);
		OrbTrails[Index]->SetIntensity(Flicker * ThreatCalm);
	}

	// Feet wrapped in ember light, guttering like a flame, with streaks off fast kicks.
	const FName Feet[2] = { TEXT("ball_l"), TEXT("ball_r") };
	const FName Ankles[2] = { TEXT("foot_l"), TEXT("foot_r") };
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const float Strength = KickIntensity * Flicker;
		FootTrails[Side]->SetEmitting(Strength > 0.05f);
		FootTrails[Side]->SetIntensity(Strength * ThreatCalm);
		if (Strength <= 0.01f)
		{
			Hide(FootGlows[Side]);
			continue;
		}
		const FVector Foot = (Bone(Feet[Side], Dodger->GetFeetLocation()) + Bone(Ankles[Side], Dodger->GetFeetLocation())) * 0.5f;
		const float Gutter = 0.8f + 0.2f * FMath::Sin(Time * 23.f + Side * 1.7f) * FMath::Sin(Time * 7.3f + Side);
		Show(FootGlows[Side]);
		FootGlows[Side]->SetWorldLocation(Foot + FVector(0.f, 0.f, 4.f));
		FootGlows[Side]->SetWorldScale3D(FVector(0.24f, 0.24f, 0.18f) * (0.9f + 0.1f * Gutter));
		if (FootGlowMaterials[Side])
		{
			FootGlowMaterials[Side]->SetScalarParameterValue(TEXT("Fade"), Strength * Gutter * ThreatCalm);
		}
	}

	// Embers lift off the legs.
	if (KickIntensity > 0.2f)
	{
		EmberCountdown -= DeltaSeconds;
		if (EmberCountdown <= 0.f)
		{
			EmberCountdown = FMath::FRandRange(0.05f, 0.09f) / Flicker;
			static const FName Legs[] = { TEXT("ball_l"), TEXT("ball_r"), TEXT("calf_l"), TEXT("calf_r"), TEXT("foot_l"), TEXT("foot_r") };
			const FVector From = Bone(Legs[FMath::RandRange(0, UE_ARRAY_COUNT(Legs) - 1)], Dodger->GetFeetLocation());
			const FLinearColor Color = FMath::Lerp(Ember, EmberGold, FMath::FRand());
			DodgeFX::Motes(this, From, Color, 1, 10.f, FMath::FRandRange(90.f, 170.f), 0.75f, 0.75f);
		}
	}
	KickBackLastRemaining = Remaining;
}

void ADodgePowerFX::SpendOrb(int32 Index, const FVector& Toward)
{
	if (!OrbCores.IsValidIndex(Index))
	{
		return;
	}
	const FVector From = OrbCores[Index]->GetComponentLocation();
	// The orb streaks into the strike, where the weapon is turned round.
	if (ADodgeBurst* Burst = ADodgeBurst::Acquire(this, From))
	{
		const float Seconds = 0.08f;
		ADodgeBurst::FPiece& Piece = Burst->AddGlow(DodgeFX::SphereMesh(), EmberGold, From, (Toward - From) / Seconds, Seconds, 4.f, 0.8f, 0.7f);
		Piece.StartScale = FVector(0.1f);
		Piece.EndScale = FVector(0.08f);
		Piece.bStretch = true;
	}
	DodgeFX::Flash(this, From, EmberGold, 25.f, 0.15f);
	OrbScale[Index] = 0.f;
	Hide(OrbCores[Index]);
	Hide(OrbHalos[Index]);
	OrbTrails[Index]->SetEmitting(false);
}

void ADodgePowerFX::BurstOrb(int32 Index)
{
	if (!OrbCores.IsValidIndex(Index))
	{
		return;
	}
	const FVector At = OrbCores[Index]->GetComponentLocation();
	DodgeFX::Flash(this, At, Ember, 30.f, 0.22f);
	DodgeFX::Sparks(this, At, FVector::ZeroVector, EmberGold, 8, 420.f, 0.6f);
	DodgeFX::Motes(this, At, Ember, 5, 15.f, 70.f, 0.8f, 0.6f);
	OrbScale[Index] = 0.f;
	Hide(OrbCores[Index]);
	Hide(OrbHalos[Index]);
	OrbTrails[Index]->SetEmitting(false);
}

void ADodgePowerFX::QueueShots(std::initializer_list<float> Delays)
{
	if ((bShowcase || bOutrunTest) && bShowcaseShots)
	{
		for (const float Delay : Delays)
		{
			PendingShots.Add(ShowcaseClock + Delay);
		}
	}
}

void ADodgePowerFX::OnKickBack(const FVector& Strike, const FVector& Direction)
{
	QueueShots({ 0.f, 0.07f, 0.17f });
	LastStrike = Strike;
	LastStrikeTime = GetWorld()->GetTimeSeconds();
	// The strike flares the kicking foot and sends a ring of ember light out along the weapon's new way.
	DodgeFX::Shockwave(this, Strike, Direction, Ember, 95.f, 0.28f, 3.f, 0.8f);
	DodgeFX::Flash(this, Strike, EmberGold, 45.f, 0.16f);
	if (const ADodgeCharacter* Dodger = Player.Get())
	{
		const FVector Left = Bone(TEXT("ball_l"), Dodger->GetFeetLocation());
		const FVector Right = Bone(TEXT("ball_r"), Dodger->GetFeetLocation());
		const FVector Foot = FVector::DistSquared(Left, Strike) < FVector::DistSquared(Right, Strike) ? Left : Right;
		DodgeFX::Flash(this, Foot, Ember, 30.f, 0.2f);
	}
	PulseAura(EmberGold, 0.3f, 0.6f, 0.f);
}

// ---- Shield ---------------------------------------------------------------------------------

void ADodgePowerFX::UpdateShield(float DeltaSeconds, float Time)
{
	ADodgeCharacter* Dodger = Player.Get();
	const float Remaining = Dodger->IsDead() ? 0.f : Dodger->GetShieldRemaining();
	const FVector Feet = Dodger->GetFeetLocation();
	if (LastShieldRemaining > 0.f && Remaining <= 0.f)
	{
		if (LastShieldRemaining > 0.25f)
		{
			// Blocked a hit: the shards burst outward and the bubble's light snaps out in a ring.
			const FVector Chest = Dodger->GetActorLocation() + FVector(0.f, 0.f, 20.f);
			if (ADodgeBurst* Burst = ADodgeBurst::Acquire(this, Chest))
			{
				UStaticMesh* Crystal = DodgeFX::WeaponMesh(TEXT("FX_Crystal"));
				for (int32 Index = 0; Index < 9; ++Index)
				{
					const FVector Out = FMath::VRand() * FMath::FRandRange(500.f, 900.f) + FVector(0.f, 0.f, 250.f);
					ADodgeBurst::FPiece& Piece = Burst->AddGlow(Crystal ? Crystal : DodgeFX::CubeMesh(), ShieldCyan, Chest + Out * 0.1f, Out,
						FMath::FRandRange(0.45f, 0.7f), 1.6f, 0.4f, 0.2f);
					Piece.StartScale = FVector(FMath::FRandRange(0.14f, 0.24f));
					Piece.EndScale = Piece.StartScale * 0.4f;
					Piece.Gravity = 900.f;
					Piece.Drag = 1.5f;
					Piece.Spin = FMath::FRandRange(-600.f, 600.f);
				}
			}
			DodgeFX::Flash(this, Chest, ShieldCyan, 70.f, 0.2f);
			DodgeFX::Shockwave(this, Chest, FVector::UpVector, ShieldCyan, 260.f, 0.4f, 3.f, 1.f);
			DodgeFX::LightFlash(this, Chest, ShieldCyan, 25.f, 450.f, 0.3f);
		}
		else
		{
			// Ran out: the light folds away gently.
			DodgeFX::Shockwave(this, Feet + FVector(0.f, 0.f, 4.f), FVector::UpVector, ShieldCyan, 160.f, 0.5f, 3.f, 0.7f);
			DodgeFX::Motes(this, Dodger->GetActorLocation(), ShieldCyan, 14, 90.f, 120.f, 1.f, 0.8f);
		}
	}
	LastShieldRemaining = Remaining;

	const bool bActive = Remaining > 0.f;
	const float Flicker = bActive ? EndingFlicker(Remaining, 2.f, Time) : 1.f;
	ShieldIntensity = Approach(ShieldIntensity, bActive ? 1.f : 0.f, bActive ? 3.f : 8.f, DeltaSeconds);
	const float Strength = ShieldIntensity * Flicker;
	if (ShieldIntensity <= 0.01f)
	{
		for (UStaticMeshComponent* Shard : Shards)
		{
			Hide(Shard);
		}
		Hide(ShieldRing);
		return;
	}
	const float Grow = 1.f - FMath::Square(1.f - ShieldIntensity);
	for (int32 Index = 0; Index < ShardCount; ++Index)
	{
		const float Angle = FMath::DegreesToRadians(-Time * 70.f + Index * 120.f);
		const float Height = 50.f + Index * 55.f + 10.f * FMath::Sin(Time * 1.7f + Index * 2.f);
		const FVector Location = Feet + FVector(FMath::Cos(Angle) * 122.f, FMath::Sin(Angle) * 122.f, Height);
		Show(Shards[Index]);
		Shards[Index]->SetWorldLocation(Location);
		Shards[Index]->SetWorldRotation(FRotator(18.f * FMath::Sin(Time + Index), Time * 160.f + Index * 40.f, 0.f));
		Shards[Index]->SetWorldScale3D(FVector(0.2f * Grow * (Flicker > 0.5f ? 1.f : 0.85f)));
		if (ShardMaterials[Index])
		{
			ShardMaterials[Index]->SetScalarParameterValue(TEXT("Glow"), 0.45f * Strength * ThreatCalm);
		}
	}
	Show(ShieldRing);
	ShieldRing->SetWorldLocation(Feet + FVector(0.f, 0.f, 3.f));
	ShieldRing->SetWorldRotation(FRotator::ZeroRotator);
	ShieldRing->SetWorldScale3D(FVector(2.3f * Grow, 2.3f * Grow, 0.25f));
	if (ShieldRingMaterial)
	{
		ShieldRingMaterial->SetScalarParameterValue(TEXT("Fade"), 0.4f * Strength * ThreatCalm * (0.85f + 0.15f * FMath::Sin(Time * 3.f)));
	}
}

// ---- Focus Surge ----------------------------------------------------------------------------

void ADodgePowerFX::UpdateFocus(float DeltaSeconds, float RealDeltaSeconds, float Time)
{
	ADodgeCharacter* Dodger = Player.Get();
	const ADodgePlayerController* Controller = Cast<ADodgePlayerController>(Dodger->GetController());
	const float Remaining = (Controller && !Dodger->IsDead()) ? Controller->GetFreeFocusRemaining() : 0.f;
	const bool bActive = Remaining > 0.f;
	if (LastFreeFocus > 0.f && !bActive)
	{
		DodgeFX::Shockwave(this, Dodger->GetFeetLocation() + FVector(0.f, 0.f, 4.f), FVector::UpVector, FocusViolet, 200.f, 0.6f, 3.f, 0.8f);
		DodgeFX::Motes(this, Dodger->GetActorLocation(), FocusViolet, 14, 80.f, 110.f, 1.f, 0.9f);
		PulseAura(FocusViolet, 0.4f, 0.5f);
	}
	LastFreeFocus = Remaining;
	const float Flicker = bActive ? EndingFlicker(Remaining, 2.f, Time) : 1.f;
	FocusIntensity = Approach(FocusIntensity, bActive ? 1.f : 0.f, 4.f, RealDeltaSeconds);

	// Afterimages: each a copy of his pose a moment ago, fading where he was. More of them while he moves fast.
	USkeletalMeshComponent* Visible = Skin.Get();
	if (bActive && Visible && Ghosts.Num() == GhostCount)
	{
		const bool bFocusing = Controller && Controller->IsFocusing();
		const bool bMoving = Dodger->GetVelocity().Size() > 160.f || Dodger->IsPerformingMove();
		GhostCountdown -= RealDeltaSeconds;
		if (bMoving && GhostCountdown <= 0.f)
		{
			GhostCountdown = bFocusing ? 0.08f : 0.11f;
			UPoseableMeshComponent* Ghost = Ghosts[NextGhost];
			Ghost->SetWorldTransform(Visible->GetComponentTransform());
			Ghost->CopyPoseFromSkeletalComponent(Visible);
			GhostAge[NextGhost] = 0.f;
			NextGhost = (NextGhost + 1) % GhostCount;
		}
	}
	for (int32 Index = 0; Index < Ghosts.Num(); ++Index)
	{
		GhostAge[Index] += RealDeltaSeconds;
		const float Life = 0.28f;
		if (GhostAge[Index] >= Life)
		{
			Hide(Ghosts[Index]);
			continue;
		}
		Show(Ghosts[Index]);
		if (GhostMaterials[Index])
		{
			GhostMaterials[Index]->SetScalarParameterValue(TEXT("Fade"),
				0.4f * Flicker * FocusIntensity * ThreatCalm * FMath::Square(1.f - GhostAge[Index] / Life));
		}
	}

	// Slow ripples of time spread across the floor from his feet.
	if (bActive)
	{
		RippleCountdown -= RealDeltaSeconds;
		if (RippleCountdown <= 0.f)
		{
			RippleCountdown = 0.85f;
			DodgeFX::Shockwave(this, Dodger->GetFeetLocation() + FVector(0.f, 0.f, 3.f), FVector::UpVector, FocusViolet,
				210.f, 1.1f, 3.5f, 0.32f * Flicker * ThreatCalm);
		}
	}
}

// ---- Double Style ---------------------------------------------------------------------------

void ADodgePowerFX::UpdateGold(float DeltaSeconds, float Time)
{
	ADodgeCharacter* Dodger = Player.Get();
	const ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	const float Remaining = (GameMode && !Dodger->IsDead()) ? GameMode->GetGoldRemaining() : 0.f;
	const bool bActive = Remaining > 0.f;
	if (LastGold > 0.f && !bActive)
	{
		DodgeFX::Motes(this, Dodger->GetActorLocation(), StyleGold, 18, 80.f, 150.f, 1.1f, 0.9f);
		DodgeFX::Shockwave(this, Dodger->GetFeetLocation() + FVector(0.f, 0.f, 4.f), FVector::UpVector, StyleGold, 180.f, 0.5f, 3.f, 0.7f);
		PulseAura(StyleGold, 0.4f, 0.5f);
	}
	LastGold = Remaining;
	const float Flicker = bActive ? EndingFlicker(Remaining, 2.f, Time) : 1.f;
	GoldIntensity = Approach(GoldIntensity, bActive ? Flicker : 0.f, 6.f, DeltaSeconds);
	if (!bActive)
	{
		return;
	}

	// Glints twinkle on him: a four-point star of light that flares and goes.
	GlintCountdown -= DeltaSeconds;
	if (GlintCountdown <= 0.f && Flicker > 0.5f)
	{
		GlintCountdown = FMath::FRandRange(0.05f, 0.11f);
		static const FName Spots[] = { TEXT("head"), TEXT("spine_03"), TEXT("spine_05"), TEXT("hand_l"), TEXT("hand_r"),
			TEXT("upperarm_l"), TEXT("upperarm_r"), TEXT("pelvis"), TEXT("calf_l"), TEXT("calf_r"), TEXT("lowerarm_l"), TEXT("lowerarm_r") };
		const FVector At = Bone(Spots[FMath::RandRange(0, UE_ARRAY_COUNT(Spots) - 1)], Dodger->GetActorLocation())
			+ FMath::VRand() * FMath::FRandRange(5.f, 18.f);
		FRotator View = FRotator::ZeroRotator;
		if (const APlayerCameraManager* Camera = UGameplayStatics::GetPlayerCameraManager(this, 0))
		{
			View = Camera->GetCameraRotation();
		}
		const FRotationMatrix Facing(View);
		if (ADodgeBurst* Burst = ADodgeBurst::Acquire(this, At))
		{
			const float Life = FMath::FRandRange(0.3f, 0.45f);
			const float Size = FMath::FRandRange(0.8f, 1.3f);
			for (int32 Arm = 0; Arm < 2; ++Arm)
			{
				const FVector Along = Arm == 0 ? Facing.GetUnitAxis(EAxis::Y) : Facing.GetUnitAxis(EAxis::Z);
				ADodgeBurst::FPiece& Piece = Burst->AddGlow(DodgeFX::SphereMesh(), FMath::Lerp(StyleGold, FLinearColor::White, 0.45f),
					At, FVector::ZeroVector, Life, 4.f, 0.9f, 0.7f);
				Piece.Rotation = Along.Rotation();
				Piece.StartScale = FVector(0.2f, 0.018f, 0.018f) * Size;
				Piece.EndScale = FVector(0.05f, 0.01f, 0.01f) * Size;
				Piece.FadeIn = 0.3f;
			}
			ADodgeBurst::FPiece& Heart = Burst->AddGlow(DodgeFX::SphereMesh(), StyleGold, At, FVector::ZeroVector, Life, 2.f, 2.f, 0.6f);
			Heart.StartScale = FVector(0.09f * Size);
			Heart.EndScale = FVector(0.02f);
			Heart.FadeIn = 0.3f;
		}
	}
}

// ---- Smoke Bomb -----------------------------------------------------------------------------

void ADodgePowerFX::UpdateSmoke(float DeltaSeconds, float Time)
{
	ADodgeCharacter* Dodger = Player.Get();
	const ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	const float Remaining = GameMode ? GameMode->GetSmokeRemaining() : 0.f;
	if (Remaining > LastSmoke + 0.5f)
	{
		// Thick smoke rolls round every ninja and hangs there while they're blind.
		for (TActorIterator<ADodgeLauncher> It(GetWorld()); It; ++It)
		{
			const FVector At = It->GetActorLocation();
			DodgeFX::Smoke(this, At + FVector(0.f, 0.f, 150.f), 6, 95.f, 1.5f, Remaining + 1.2f);
			DodgeFX::Smoke(this, At + FVector(0.f, 0.f, 60.f), 4, 140.f, 1.1f, Remaining + 0.8f, FLinearColor(0.26f, 0.25f, 0.27f));
		}
	}
	LastSmoke = Remaining;
	if (Remaining <= 0.f || Dodger->IsDead())
	{
		return;
	}
	// Wisps curl off James's heels: he's moving unseen.
	WispCountdown -= DeltaSeconds;
	if (WispCountdown <= 0.f && Dodger->GetVelocity().Size2D() > 120.f)
	{
		WispCountdown = FMath::FRandRange(0.05f, 0.1f);
		const FVector Side = FVector::CrossProduct(Dodger->GetVelocity().GetSafeNormal2D(), FVector::UpVector) * FMath::FRandRange(-18.f, 18.f);
		DodgeFX::Smoke(this, Dodger->GetFeetLocation() + FVector(0.f, 0.f, FMath::FRandRange(10.f, 45.f)) + Side
			- Dodger->GetVelocity().GetSafeNormal2D() * 25.f, 1, 30.f, FMath::FRandRange(0.25f, 0.4f), 0.8f,
			FLinearColor(0.14f, 0.14f, 0.16f), 0.3f);
	}
}

// ---- The aura on James ----------------------------------------------------------------------

void ADodgePowerFX::PulseAura(const FLinearColor& Color, float Seconds, float Strength, float Coverage)
{
	PulseCoverage = Coverage;
	PulseColor = Color;
	PulseSeconds = FMath::Max(Seconds, 0.01f);
	PulseRemaining = PulseSeconds;
	PulseStrength = Strength;
}

void ADodgePowerFX::UpdateAura(float DeltaSeconds, float Time)
{
	ADodgeCharacter* Dodger = Player.Get();
	USkeletalMeshComponent* Visible = Skin.Get();
	if (!Visible || !AuraMaterial)
	{
		return;
	}

	// One look at a time, the strongest power first: kick-back fire on the legs, Focus violet, Style gold, Shield cyan.
	FLinearColor TargetColor = AuraColor;
	float TargetStrength = 0.f;
	float Coverage = 1.f;
	float Bands = 0.3f;
	float BandSpeed = 3.f;
	// Fire clings to the whole surface of the legs; the other auras are a fine rim at his outline only.
	float RimPower = 3.5f;
	float CoreGlow = 0.f;
	if (KickIntensity > 0.01f)
	{
		TargetColor = Ember;
		TargetStrength = 0.75f * KickIntensity * EndingFlicker(Dodger->GetKickBackRemaining(), 3.f, Time);
		Coverage = 0.f;
		Bands = 0.8f;
		BandSpeed = 7.f;
		RimPower = 1.8f;
		CoreGlow = 0.16f;
	}
	else if (FocusIntensity > 0.01f)
	{
		TargetColor = FocusViolet;
		TargetStrength = 0.45f * FocusIntensity;
		Bands = 0.35f;
	}
	else if (GoldIntensity > 0.01f)
	{
		TargetColor = StyleGold;
		TargetStrength = 0.38f * GoldIntensity;
		Bands = 0.7f;
		BandSpeed = 2.5f;
	}
	else if (SpeedIntensity > 0.01f)
	{
		// Super Speed: a lime rim that ripples fast.
		TargetColor = FLinearColor(0.7f, 1.f, 0.2f);
		TargetStrength = 0.2f * SpeedIntensity;
		Bands = 0.5f;
		BandSpeed = 9.f;
	}
	else if (SkatesIntensity > 0.01f)
	{
		// Ice Skates: a cold glacier-blue rim, gliding slowly up him.
		TargetColor = FLinearColor(0.55f, 0.85f, 1.f);
		TargetStrength = 0.28f * SkatesIntensity;
		Bands = 0.3f;
		BandSpeed = 2.f;
	}
	else if (CloudIntensity > 0.01f)
	{
		// Cloud Step: a soft dawn-pink rim, rising slowly.
		TargetColor = FLinearColor(1.f, 0.66f, 0.84f);
		TargetStrength = 0.32f * CloudIntensity;
		Bands = 0.25f;
		BandSpeed = 1.5f;
	}
	else if (StillIntensity > 0.01f)
	{
		TargetColor = FLinearColor(0.4f, 1.f, 0.9f);
		TargetStrength = 0.3f * StillIntensity;
		Bands = 0.15f;
		BandSpeed = 0.6f;
	}
	else if (ShieldIntensity > 0.01f)
	{
		TargetColor = ShieldCyan;
		TargetStrength = 0.22f * ShieldIntensity;
	}
	if (TargetStrength > 0.01f)
	{
		AuraColor = FMath::Lerp(AuraColor, TargetColor, FMath::Clamp(DeltaSeconds * 8.f, 0.f, 1.f));
	}
	AuraStrength = Approach(AuraStrength, TargetStrength, 6.f, DeltaSeconds);

	FLinearColor Color = AuraColor;
	float Strength = AuraStrength;
	if (PulseRemaining > 0.f)
	{
		PulseRemaining = FMath::Max(0.f, PulseRemaining - DeltaSeconds);
		const float Pulse = FMath::Square(PulseRemaining / PulseSeconds);
		Color = FMath::Lerp(Color, PulseColor, Strength > 0.01f ? Pulse : 1.f);
		Strength += PulseStrength * Pulse;
		// A pulse washes up over him as a bright outline, never a solid coat of paint.
		Coverage = FMath::Lerp(Coverage, FMath::Max(Coverage, PulseCoverage), Pulse);
		RimPower = FMath::Lerp(RimPower, PulseCoverage > 0.5f ? 3.f : RimPower, Pulse);
	}

	const bool bWant = Strength > 0.005f && !Dodger->IsDead();
	if (bWant != bOverlaySet)
	{
		// Only ever put our own overlay on, or take it off: never replace somebody else's.
		// A hero shown on James's stand-in mesh (her own is not imported yet) wears a tint, which the aura may cover.
		UMaterialInterface* Current = Visible->GetOverlayMaterial();
		UMaterialInterface* HeroTint = Dodger->GetHeroOverlay();
		if (bWant && (Current == nullptr || Current == AuraMaterial || (HeroTint && Current == HeroTint)))
		{
			Visible->SetOverlayMaterial(AuraMaterial);
			bOverlaySet = true;
		}
		else if (!bWant && Current == AuraMaterial)
		{
			Visible->SetOverlayMaterial(HeroTint);
			bOverlaySet = false;
		}
		else if (!bWant)
		{
			bOverlaySet = false;
		}
	}
	if (!bOverlaySet)
	{
		return;
	}
	// The fire's top edge sits just above the knees and licks up and down.
	const float Floor = Dodger->GetFeetLocation().Z;
	const float Knees = FMath::Max(Bone(TEXT("calf_l"), FVector(0.f, 0.f, Floor + 50.f)).Z,
		Bone(TEXT("calf_r"), FVector(0.f, 0.f, Floor + 50.f)).Z) + 18.f + 8.f * FMath::Sin(Time * 9.f);
	const float Top = FMath::Lerp(Knees, Floor + 260.f, Coverage);
	AuraMaterial->SetVectorParameterValue(TEXT("Color"), Color);
	AuraMaterial->SetScalarParameterValue(TEXT("Glow"), 1.35f);
	AuraMaterial->SetScalarParameterValue(TEXT("Fade"), Strength * ThreatCalm);
	AuraMaterial->SetScalarParameterValue(TEXT("RimPower"), RimPower);
	AuraMaterial->SetScalarParameterValue(TEXT("Core"), CoreGlow);
	AuraMaterial->SetScalarParameterValue(TEXT("MaskTopZ"), Top);
	AuraMaterial->SetScalarParameterValue(TEXT("MaskSoft"), FMath::Lerp(40.f, 80.f, Coverage));
	AuraMaterial->SetScalarParameterValue(TEXT("BandScale"), 0.08f);
	AuraMaterial->SetScalarParameterValue(TEXT("BandSpeed"), BandSpeed);
	AuraMaterial->SetScalarParameterValue(TEXT("BandAmount"), Bands);
}

// ---- Collecting -----------------------------------------------------------------------------

void ADodgePowerFX::OnPickupCollected(EDodgePower Power, const FVector& At)
{
	const FLinearColor Color = ADodgePickup::GetColor(Power);
	const FVector Ground(At.X, At.Y, DodgeArena::FloorTopZ + 3.f);
	QueueShots({ 0.f, 0.1f, 0.25f, 0.5f, 0.9f });
	RunTargetFrom = -1.f;
	// At the orb: a soft burst in the power's colour, a ring across the floor and a quick light.
	DodgeFX::Flash(this, At, Color, 55.f, 0.28f);
	DodgeFX::Shockwave(this, Ground, FVector::UpVector, Color, 280.f, 0.6f, 3.f, 1.f);
	DodgeFX::LightFlash(this, At, Color, 18.f, 380.f, 0.3f);

	ADodgeCharacter* Dodger = Player.Get();
	if (!Dodger)
	{
		return;
	}
	// Its light rushes into James, then a ring of it runs up his body and he glows with it for a moment.
	DodgeFX::Gather(this, At, Dodger->GetRootComponent(), FVector(0.f, 0.f, 10.f), Color, 16);
	const FVector Feet = Dodger->GetFeetLocation();
	if (ADodgeBurst* Burst = ADodgeBurst::Acquire(this, Feet))
	{
		ADodgeBurst::FPiece& Ring = Burst->AddGlow(DodgeFX::GlowRingMesh(), Color, Feet + FVector(0.f, 0.f, 10.f),
			Dodger->GetVelocity() + FVector(0.f, 0.f, 480.f), 0.45f, 1.6f, 1.6f, 0.1f);
		Ring.Rotation = FRotator::ZeroRotator;
		Ring.StartScale = FVector(1.6f, 1.6f, 0.5f);
		Ring.EndScale = FVector(0.9f, 0.9f, 0.3f);
		Ring.FadeIn = 0.1f;
	}
	PulseAura(Color, 0.6f, 0.3f, Power == EDodgePower::KickBack ? 0.f : 1.f);
	Dodger->AddCameraTrauma(0.15f);

	if (Power == EDodgePower::Life)
	{
		// A heart of green light rises out of his chest, with motes spiralling up round him.
		const FVector Chest = Dodger->GetActorLocation() + FVector(0.f, 0.f, 40.f);
		float Yaw = 0.f;
		if (const APlayerCameraManager* Camera = UGameplayStatics::GetPlayerCameraManager(this, 0))
		{
			Yaw = Camera->GetCameraRotation().Yaw;
		}
		if (ADodgeBurst* Burst = ADodgeBurst::Acquire(this, Chest))
		{
			UStaticMesh* HeartMesh = DodgeFX::WeaponMesh(TEXT("FX_Heart"));
			ADodgeBurst::FPiece& Heart = Burst->AddGlow(HeartMesh ? HeartMesh : DodgeFX::SphereMesh(), Color, Chest,
				FVector(0.f, 0.f, 110.f), 1.3f, 1.1f, 0.6f, 0.1f);
			// The heart stands in its XZ plane: turn its face to the camera.
			Heart.Rotation = FRotator(0.f, Yaw + 90.f, 0.f);
			Heart.StartScale = FVector(0.3f);
			Heart.EndScale = FVector(0.55f);
			Heart.bEaseOut = true;
			Heart.Drag = 1.2f;
			Heart.FadeIn = 0.12f;
			Heart.Hold = 0.45f;
		}
		DodgeFX::Motes(this, Feet + FVector(0.f, 0.f, 60.f), Color, 22, 70.f, 200.f, 1.1f, 1.2f);
		DodgeFX::Shockwave(this, Feet + FVector(0.f, 0.f, 3.f), FVector::UpVector, Color, 200.f, 0.7f, 3.f, 0.9f);
	}
}

// ---- Showcase -------------------------------------------------------------------------------

void ADodgePowerFX::RunShowcase(float RealDeltaSeconds)
{
	ADodgeCharacter* Dodger = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	APlayerController* Controller = GetWorld()->GetFirstPlayerController();
	if (!Dodger || !GameMode || !Controller)
	{
		return;
	}
	ShowcaseClock += RealDeltaSeconds;
	if (bShowcaseFocusTime)
	{
		// Focus's time scales (ADodgePlayerController::ApplyTimeDilation) from just after the Focus Surge is picked
		// up until it runs out, as if Focus were held: the world at 0.3, James sped back up to normal.
		const bool bWant = ShowcaseClock >= 21.6f && ShowcaseClock < 27.8f;
		if (bWant != bShowcaseFocusApplied)
		{
			bShowcaseFocusApplied = bWant;
			UGameplayStatics::SetGlobalTimeDilation(this, bWant ? 0.3f : 1.f);
			Dodger->CustomTimeDilation = bWant ? 1.f / 0.3f : 1.f;
		}
	}

	enum : int32
	{
		Setup = 1, Shot, Row, CloseCamera, PowerCamera, Run = 20, KickDemo, ShieldHit,
		CloneSlide = 30, CloneRoll, CloneWheel, CloneSnap, Volley, DashRoll, Clap, Jump, JumpLeft,
		GiveHere = 50, Collect = 70, Quit = 99
	};
	struct FStep { float Time; int32 Action; };
	static const FStep Steps[] = {
		{ 0.5f, Setup },
		{ 1.0f, Row }, { 1.12f, Shot }, { 1.35f, Shot }, { 2.4f, Shot },             // Six power-ups arrive, then wait
		{ 2.6f, CloseCamera }, { 3.4f, Shot }, { 4.4f, Shot },
		{ 8.7f, Shot }, { 9.97f, Shot }, { 10.05f, Shot },                          // Flickering out, and gone
		{ 10.5f, PowerCamera },
		{ 10.6f, Collect + 5 },                                                      // Kick Back (shots on collecting)
		{ 12.4f, Run }, { 13.0f, Shot }, { 13.6f, Shot },                           // ...active, running
		{ 14.6f, KickDemo }, { 16.0f, Shot }, { 16.15f, Shot }, { 16.3f, Shot }, { 16.45f, Shot }, { 16.6f, Shot },
		{ 16.75f, Shot }, { 16.9f, Shot }, { 17.3f, Shot },                         // ...the payoff (the kick queues its own)
		{ 17.6f, Collect + 0 }, { 19.3f, Shot },                                    // Shield
		{ 19.8f, ShieldHit }, { 19.83f, Shot }, { 19.95f, Shot }, { 20.15f, Shot },
		{ 20.6f, Collect + 2 }, { 22.0f, Run }, { 22.3f, Shot }, { 22.8f, Shot }, { 23.3f, Shot }, // Focus Surge
		{ 24.6f, Collect + 4 }, { 26.0f, Run }, { 26.5f, Shot }, { 27.2f, Shot },  // Double Style
		{ 28.0f, Shot }, { 28.9f, Shot }, { 29.55f, Shot }, { 29.7f, Shot },        // Focus ends; kick back flickers and ends
		{ 30.2f, Collect + 3 }, { 31.6f, Run }, { 32.0f, Shot }, { 33.0f, Shot }, { 34.2f, Shot }, // Smoke
		{ 35.2f, Collect + 1 }, { 37.0f, Shot },                                    // Extra life
		{ 38.0f, Collect + 6 }, { 39.5f, Shot },                                    // Shadow Clone
		{ 39.8f, CloneSlide }, { 39.92f, CloneSnap }, { 40.2f, Shot },              // ...each move leaves a decoy
		{ 40.6f, CloneRoll }, { 40.72f, CloneSnap }, { 41.0f, Shot },
		{ 41.4f, CloneWheel }, { 41.52f, CloneSnap }, { 41.8f, Shot },
		{ 41.9f, Volley }, { 42.5f, Shot }, { 42.8f, Shot }, { 43.2f, Shot }, { 44.0f, Shot }, // ...throws at them; they pop
		// 23 Dec 2026: the four new powers.
		{ 45.0f, Collect + 7 }, { 46.6f, Run }, { 46.9f, Shot }, { 47.25f, Shot }, { 47.6f, Shot }, { 48.2f, Shot }, // Super Speed
		{ 48.6f, DashRoll }, { 48.75f, Shot }, { 48.9f, Shot },
		{ 49.6f, Volley }, { 50.55f, GiveHere + 8 }, { 50.62f, Shot }, { 50.9f, Shot }, // Still Water, weapons arriving
		{ 51.0f, Run }, { 51.4f, Shot }, { 52.0f, Shot }, { 52.9f, Shot }, { 53.5f, Shot }, { 53.65f, Shot }, { 54.0f, Shot },
		{ 54.6f, Collect + 9 }, { 56.0f, Shot },                                    // Thunder Clap: the charge in its slot
		{ 56.3f, Volley }, { 57.4f, Clap }, { 57.42f, Shot }, { 57.48f, Shot }, { 57.6f, Shot }, { 57.85f, Shot }, { 58.3f, Shot },
		{ 58.8f, Collect + 10 }, { 60.4f, Shot },                                   // Cloud Step
		{ 60.7f, Jump }, { 61.0f, Jump }, { 61.3f, Jump }, { 61.33f, Shot }, { 61.45f, Shot }, { 61.65f, Shot }, { 61.9f, Shot },
		{ 62.8f, Jump }, { 63.05f, JumpLeft }, { 63.4f, Jump }, { 63.43f, Shot }, { 63.6f, Shot }, { 63.9f, Shot },
		// 23 Dec 2026: Ice Skates (level 2's power; best run with -DodgeLevel=2). The card, carving back and forth, a roll.
		// The pair is dropped straight ahead (in clear view) and he skates to it a moment later.
		{ 65.0f, Collect + static_cast<int32>(EDodgePower::IceSkates) }, { 67.2f, Shot },
		{ 67.4f, Run }, { 67.8f, Shot }, { 68.2f, Shot }, { 68.6f, Shot }, { 69.0f, Shot }, { 69.4f, Shot },
		{ 69.8f, DashRoll }, { 69.95f, Shot }, { 70.2f, Shot }, { 70.5f, Shot },
		{ 71.4f, Quit },
	};


	for (int32 Index = PendingShots.Num() - 1; Index >= 0; --Index)
	{
		if (ShowcaseClock >= PendingShots[Index])
		{
			TakeShowcaseShot(Controller);
			PendingShots.RemoveAt(Index);
		}
	}
	if (RunTargetFrom >= 0.f && ShowcaseClock >= RunTargetFrom)
	{
		const FVector To = (RunTarget - Dodger->GetActorLocation()).GetSafeNormal2D();
		Dodger->AddMovementInput(To, 1.f);
	}
	else if (ShowcaseClock < RunUntil)
	{
		// Run back and forth across the shot.
		Dodger->AddMovementInput(FVector(0.f, FMath::Sin(ShowcaseClock * 2.4f) >= 0.f ? 1.f : -1.f, 0.f), 1.f);
	}
	while (ShowcaseStep < static_cast<int32>(UE_ARRAY_COUNT(Steps)) && ShowcaseClock >= Steps[ShowcaseStep].Time)
	{
		const int32 Action = Steps[ShowcaseStep].Action;
		UE_LOG(LogTemp, Display, TEXT("DodgePowerShowcase: step %d (action %d) at %.2fs"), ShowcaseStep, Action, ShowcaseClock);
		const FVector Floor(Dodger->GetActorLocation().X, Dodger->GetActorLocation().Y, DodgeArena::FloorTopZ);
		switch (Action)
		{
		case Setup:
			GameMode->SetTitleShownForShowcase(false);
			Dodger->SetGodMode(true);
			Dodger->SetCameraAngle(-40.f, 0.f);
			Dodger->SetCameraDistance(1250.f, false);
			break;
		case Shot:
			if (bShowcaseShots)
			{
				TakeShowcaseShot(Controller);
			}
			break;
		case Row:
			// The first seven in a row in front of him, the four added on 23 Dec 2026 in a second row behind them.
			for (int32 Power = 0; Power < static_cast<int32>(EDodgePower::Count); ++Power)
			{
				const bool bBack = Power >= 7;
				const int32 InRow = bBack ? Power - 7 : Power;
				const int32 RowCount = bBack ? static_cast<int32>(EDodgePower::Count) - 7 : 7;
				GameMode->SpawnShowcasePickup(static_cast<EDodgePower>(Power),
					Floor + FVector(bBack ? 640.f : 380.f, (InRow - (RowCount - 1) * 0.5f) * (bBack ? 240.f : 210.f), 0.f));
			}
			break;
		case CloseCamera:
			Dodger->SetCameraAngle(-22.f, 0.f);
			Dodger->SetCameraDistance(820.f, false);
			break;
		case PowerCamera:
			Dodger->SetCameraAngle(-32.f, 0.f);
			Dodger->SetCameraDistance(900.f, false);
			break;
		case Run:
			RunUntil = ShowcaseClock + 2.4f;
			break;
		case KickDemo:
			GameMode->ShowcaseKickBack();
			break;
		case ShieldHit:
			Dodger->ShowcaseHit(FVector::RightVector * 1800.f, false);
			break;
		case CloneSlide:
			Dodger->TrySlide(FVector::RightVector);
			break;
		case CloneRoll:
			Dodger->TryRoll(-FVector::RightVector);
			break;
		case CloneWheel:
			Dodger->TryCartwheel(FVector::RightVector);
			break;
		case CloneSnap:
			// The game mode's own trigger waits for a round; here the decoy is left by hand, a moment into the move.
			GameMode->ShowcaseShadowClone();
			break;
		case Volley:
			GameMode->FireShowcaseVolley();
			break;
		case DashRoll:
			Dodger->TryRoll(FVector::RightVector);
			break;
		case Clap:
			GameMode->ShowcaseThunderClap();
			break;
		case Jump:
		case JumpLeft:
		{
			// No one holds the jump button here: a jump from the floor is launched by hand (as the autopilot does).
			UCharacterMovementComponent* Move = Dodger->GetCharacterMovement();
			const bool bFromFloor = !Move->IsFalling() && !Dodger->IsInGroundMove();
			Dodger->JumpOrFlip(Action == JumpLeft ? -FVector::RightVector : FVector::ZeroVector);
			Dodger->StopJumping();
			if (bFromFloor)
			{
				Dodger->LaunchCharacter(FVector(0.f, 0.f, Move->JumpZVelocity), false, true);
			}
			break;
		}
		case Quit:
			Controller->ConsoleCommand(TEXT("quit"));
			break;
		default:
			if (Action >= GiveHere && Action < GiveHere + static_cast<int32>(EDodgePower::Count))
			{
				// Right at his feet: collected on the next frame (Still Water wants the weapons close when it starts).
				GameMode->SpawnShowcasePickup(static_cast<EDodgePower>(Action - GiveHere), Floor);
				QueueShots({ 0.08f });
			}
			else if (Action >= Collect && Action < Collect + static_cast<int32>(EDodgePower::Count))
			{
				// Drop it a few steps away (to his left, then his right, in turn), and run him into it a moment later.
				// The skates go straight ahead of him instead, and wait longer, so the pickup itself is seen.
				const EDodgePower Dropped = static_cast<EDodgePower>(Action - Collect);
				const bool bAhead = Dropped == EDodgePower::IceSkates;
				RunTarget = Floor + (bAhead ? FVector(320.f, 0.f, 0.f) : FVector(0.f, 300.f * CollectSide, 0.f));
				CollectSide = bAhead ? CollectSide : -CollectSide;
				GameMode->SpawnShowcasePickup(Dropped, RunTarget);
				RunTargetFrom = ShowcaseClock + (bAhead ? 1.4f : 0.8f);
				if (bAhead)
				{
					QueueShots({ 0.6f, 1.1f });
				}
				else
				{
					QueueShots({ 0.12f, 0.6f });
				}
			}
			break;
		}
		++ShowcaseStep;
	}
}

void ADodgePowerFX::TakeShowcaseShot(APlayerController* Controller)
{
	if (ShotPrefix.IsEmpty())
	{
		Controller->ConsoleCommand(TEXT("HighResShot 1"));
		return;
	}
	const FString File = FPaths::ConvertRelativePathToFull(FPaths::ScreenShotDir() / TEXT("Showcase") / FString::Printf(TEXT("%s_%03d.png"), *ShotPrefix, ShotCount++));
	Controller->ConsoleCommand(FString::Printf(TEXT("HighResShot 1 filename=\"%s\""), *File));
}
