#include "DodgePickup.h"

#include "DodgeCharacter.h"
#include "DodgeFX.h"
#include "DodgeGameMode.h"
#include "DodgePowerFX.h"
#include "DodgeProjectile.h"
#include "Animation/AnimSequenceBase.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	// The orb floats at about chest height, so a roll or a slide under it still reaches it.
	constexpr float OrbHeight = 105.f;
	constexpr float BeamHeight = 440.f;
	constexpr int32 SparkleCount = 5;

	UMaterialInstanceDynamic* MakeGlow(UStaticMeshComponent* Part, UObject* Outer, const FLinearColor& Color, float Glow, float Softness,
		float WhiteCore = 0.f, float Radial = 0.f, float FadeDistance = 20.f)
	{
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(DodgeFX::GlowMaterial(), Outer);
		if (Material)
		{
			Material->SetVectorParameterValue(TEXT("Color"), Color);
			Material->SetScalarParameterValue(TEXT("Glow"), Glow);
			Material->SetScalarParameterValue(TEXT("Softness"), Softness);
			Material->SetScalarParameterValue(TEXT("WhiteCore"), WhiteCore);
			Material->SetScalarParameterValue(TEXT("Radial"), Radial);
			Material->SetScalarParameterValue(TEXT("FadeDistance"), FadeDistance);
			Material->SetScalarParameterValue(TEXT("Fade"), 1.f);
			Part->SetMaterial(0, Material);
		}
		return Material;
	}
}

ADodgePickup::ADodgePickup()
{
	PrimaryActorTick.bCanEverTick = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	auto MakePart = [this](const TCHAR* Name)
	{
		UStaticMeshComponent* Part = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Part->SetupAttachment(Root);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetGenerateOverlapEvents(false);
		Part->SetCastShadow(false);
		return Part;
	};
	Core = MakePart(TEXT("Core"));
	InnerGlow = MakePart(TEXT("InnerGlow"));
	Halo = MakePart(TEXT("Halo"));
	Beam = MakePart(TEXT("Beam"));
	BeamCore = MakePart(TEXT("BeamCore"));
	RingA = MakePart(TEXT("RingA"));
	RingB = MakePart(TEXT("RingB"));
	GroundGlow = MakePart(TEXT("GroundGlow"));
	GroundRing = MakePart(TEXT("GroundRing"));
	Fuse = MakePart(TEXT("Fuse"));
	for (int32 Index = 0; Index < SparkleCount; ++Index)
	{
		Sparkles.Add(MakePart(*FString::Printf(TEXT("Sparkle%d"), Index)));
	}

	Light = CreateDefaultSubobject<UPointLightComponent>(TEXT("Light"));
	Light->SetupAttachment(Root);
	Light->SetRelativeLocation(FVector(0.f, 0.f, OrbHeight));
	Light->SetIntensityUnits(ELightUnits::Candelas);
	// Just enough to light the object itself; the coloured pool on the floor is drawn, not lit, so the polished
	// floor gets no glare or colour smear from it.
	Light->SetIntensity(4.f);
	Light->SetAttenuationRadius(170.f);
	Light->SetCastShadows(false);
	Light->SetSpecularScale(0.05f);
}

void ADodgePickup::BeginPlay()
{
	Super::BeginPlay();
	if (ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>())
	{
		GameMode->RegisterPickup(this);
	}
}

void ADodgePickup::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (ADodgeGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<ADodgeGameMode>() : nullptr)
	{
		GameMode->UnregisterPickup(this);
	}
	Super::EndPlay(EndPlayReason);
}

const TCHAR* ADodgePickup::GetCoreMeshName(EDodgePower InPower, float& OutScale)
{
	OutScale = 0.58f;
	switch (InPower)
	{
	case EDodgePower::Shield: OutScale = 0.7f; return TEXT("FX_Shield");
	case EDodgePower::Life:  OutScale = 0.7f; return TEXT("FX_Heart");
	case EDodgePower::Focus: OutScale = 0.5f; return TEXT("FX_Hourglass");
	case EDodgePower::Gold:  OutScale = 0.7f; return TEXT("FX_Coin");
	case EDodgePower::Smoke: OutScale = 0.66f; return TEXT("FX_Bomb");
	case EDodgePower::KickBack: OutScale = 0.66f; return TEXT("FX_Boot");
	case EDodgePower::SuperSpeed: OutScale = 0.66f; return TEXT("FX_Chevron");
	case EDodgePower::StillWater: OutScale = 0.62f; return TEXT("FX_Drop");
	case EDodgePower::ThunderClap: OutScale = 0.62f; return TEXT("FX_Bolt");
	case EDodgePower::CloudStep: OutScale = 0.62f; return TEXT("FX_Cloud");
	case EDodgePower::IceSkates: OutScale = 0.6f; return TEXT("FX_Skate");
	default: return TEXT("FX_Crystal");
	}
}

void ADodgePickup::PreloadAssets(TArray<TObjectPtr<UObject>>& Keep)
{
	// Loaded once with the level, so the first of each kind to land doesn't stall the frame it spawns on.
	for (int32 Index = 0; Index < static_cast<int32>(EDodgePower::Count); ++Index)
	{
		float Scale = 0.f;
		if (UStaticMesh* Mesh = DodgeFX::WeaponMesh(GetCoreMeshName(static_cast<EDodgePower>(Index), Scale)))
		{
			Keep.Add(Mesh);
		}
	}
	for (const TCHAR* Name : { TEXT("FX_Crystal"), TEXT("FX_Torus") })
	{
		if (UStaticMesh* Mesh = DodgeFX::WeaponMesh(Name))
		{
			Keep.Add(Mesh);
		}
	}
	if (UObject* Mesh = LoadObject<USkeletalMesh>(nullptr, CloneFigureMeshPath))
	{
		Keep.Add(Mesh);
	}
	if (UObject* Pose = LoadObject<UAnimSequenceBase>(nullptr, CloneFigurePosePath))
	{
		Keep.Add(Pose);
	}
}

void ADodgePickup::Setup(EDodgePower InPower, float InLifeSeconds)
{
	Power = InPower;
	LifeSeconds = InLifeSeconds;
	Age = 0.f;
	const FLinearColor Color = GetColor(Power);

	// The core's shape says what it is at a glance: a heater shield, a heart for a life, an hourglass for Focus,
	// a smoke bomb, an old square-holed coin for gold, a kicking boot for kick-back, a double chevron for speed, a drop
	// of water, a lightning bolt and a little cloud.
	const TCHAR* CoreName = GetCoreMeshName(Power, CoreScale);
	UStaticMesh* CoreMesh = DodgeFX::WeaponMesh(CoreName);
	if (!CoreMesh)
	{
		CoreMesh = DodgeFX::WeaponMesh(TEXT("FX_Crystal"));
	}
	Core->SetStaticMesh(CoreMesh ? CoreMesh : DodgeFX::SphereMesh());
	CoreScale = CoreMesh ? CoreScale : 0.45f;
	Core->SetRelativeScale3D(FVector(CoreScale));
	Core->SetCastShadow(true);

	Halo->SetStaticMesh(DodgeFX::SphereMesh());
	Halo->SetRelativeScale3D(FVector(0.95f));
	InnerGlow->SetStaticMesh(DodgeFX::SphereMesh());
	Beam->SetStaticMesh(DodgeFX::CylinderMesh());
	Beam->SetRelativeScale3D(FVector(0.6f, 0.6f, BeamHeight / 100.f));
	Beam->SetRelativeLocation(FVector(0.f, 0.f, BeamHeight * 0.5f));
	BeamCore->SetStaticMesh(DodgeFX::CylinderMesh());
	BeamCore->SetRelativeScale3D(FVector(0.3f, 0.3f, 3.4f));
	BeamCore->SetRelativeLocation(FVector(0.f, 0.f, 170.f));
	GroundGlow->SetStaticMesh(DodgeFX::SphereMesh());
	GroundGlow->SetRelativeLocation(FVector(0.f, 0.f, 1.f));
	GroundGlow->SetRelativeScale3D(FVector(2.4f, 2.4f, 0.04f));
	GroundRing->SetStaticMesh(DodgeFX::GlowRingMesh());
	GroundRing->SetRelativeLocation(FVector(0.f, 0.f, 2.f));
	UStaticMesh* Torus = DodgeFX::WeaponMesh(TEXT("FX_Torus"));
	RingA->SetStaticMesh(Torus);
	RingB->SetStaticMesh(Torus);
	RingA->SetVisibility(Torus != nullptr);
	RingB->SetVisibility(Torus != nullptr);

	const bool bSmoke = Power == EDodgePower::Smoke;
	const bool bKick = Power == EDodgePower::KickBack;
	if (UMaterialInterface* Surface = DodgeFX::SurfaceMaterial())
	{
		// Lit, so the shape's facets and bevels catch the light, with an inner glow in the power's colour.
		CoreMaterial = UMaterialInstanceDynamic::Create(Surface, this);
		FLinearColor CoreColor = Color;
		float Glow = 0.4f;
		float Roughness = 0.12f;
		float Metallic = 0.15f;
		switch (Power)
		{
		case EDodgePower::Smoke: CoreColor = FLinearColor(0.035f, 0.035f, 0.04f); Glow = 0.f; Metallic = 0.4f; Roughness = 0.25f; break;
		// The boot is lacquered leather, not crystal: a deeper ember red that glows less, so its shape reads.
		case EDodgePower::KickBack: CoreColor = FLinearColor(0.75f, 0.17f, 0.06f); Glow = 0.28f; Roughness = 0.3f; Metallic = 0.25f; break;
		case EDodgePower::Gold: Glow = 0.3f; Roughness = 0.22f; Metallic = 1.f; break;
		// Polished steel with a cyan enamel glow.
		case EDodgePower::Shield: CoreColor = FLinearColor(0.35f, 0.85f, 1.f); Glow = 0.32f; Roughness = 0.18f; Metallic = 0.7f; break;
		case EDodgePower::Focus: Glow = 0.5f; Roughness = 0.08f; break;
		// Lime enamel on bright metal: it reads as fast.
		case EDodgePower::SuperSpeed: CoreColor = FLinearColor(0.7f, 1.f, 0.16f); Glow = 0.42f; Roughness = 0.15f; Metallic = 0.6f; break;
		// Clear water: almost all glow, glassy, faceted like cut crystal.
		case EDodgePower::StillWater: CoreColor = FLinearColor(0.4f, 0.95f, 0.9f); Glow = 0.55f; Roughness = 0.04f; Metallic = 0.1f; break;
		// A white-hot storm bolt.
		case EDodgePower::ThunderClap: CoreColor = FLinearColor(0.62f, 0.7f, 1.f); Glow = 0.75f; Roughness = 0.1f; Metallic = 0.3f; break;
		// A soft dawn cloud: rough, pale pink, lit from inside.
		case EDodgePower::CloudStep: CoreColor = FLinearColor(1.f, 0.86f, 0.92f); Glow = 0.32f; Roughness = 0.85f; Metallic = 0.f; break;
		// Frosted steel: a pale ice-blue skate, polished like its blade.
		case EDodgePower::IceSkates: CoreColor = FLinearColor(0.62f, 0.86f, 1.f); Glow = 0.4f; Roughness = 0.12f; Metallic = 0.75f; break;
		default: break;
		}
		CoreMaterial->SetVectorParameterValue(TEXT("Color"), CoreColor);
		CoreMaterial->SetScalarParameterValue(TEXT("Glow"), Glow);
		CoreMaterial->SetScalarParameterValue(TEXT("Roughness"), Roughness);
		CoreMaterial->SetScalarParameterValue(TEXT("Metallic"), Metallic);
		Core->SetMaterial(0, CoreMaterial);
	}
	if (UMaterialInterface* Energy = DodgeFX::EnergyMaterial())
	{
		// A faint energy bubble round the core: a fine bright edge, clear in the middle.
		HaloMaterial = UMaterialInstanceDynamic::Create(Energy, this);
		HaloMaterial->SetVectorParameterValue(TEXT("Color"), Color);
		HaloMaterial->SetScalarParameterValue(TEXT("Glow"), 0.32f);
		HaloMaterial->SetScalarParameterValue(TEXT("Fade"), 1.f);
		HaloMaterial->SetScalarParameterValue(TEXT("RimPower"), 3.2f);
		HaloMaterial->SetScalarParameterValue(TEXT("Core"), 0.015f);
		Halo->SetMaterial(0, HaloMaterial);
	}
	// A soft light behind the object, so it seems to shine from within.
	InnerGlowMaterial = MakeGlow(InnerGlow, this, bSmoke ? FLinearColor(0.6f, 0.6f, 0.65f) : Color, bSmoke ? 0.1f : 0.16f, 2.6f, 0.f);
	// A soft pillar of light marking the spot from across the arena, brighter down its middle.
	BeamMaterial = MakeGlow(Beam, this, Color, 0.07f, 1.4f, 0.f, 0.f, 60.f);
	BeamCoreMaterial = MakeGlow(BeamCore, this, Color, 0.09f, 1.6f, 0.f, 0.f, 40.f);
	// A pool of the power's light on the floor, drawn rather than lit, and a fine ring of light round it.
	MakeGlow(GroundGlow, this, Color, 0.3f, 1.8f, 0.f, 1.f, 1.5f);
	GroundRingMaterial = MakeGlow(GroundRing, this, Color, 0.9f, 1.4f, 0.f, 0.f, 1.5f);
	SparkleMaterials.Reset();
	for (UStaticMeshComponent* Sparkle : Sparkles)
	{
		Sparkle->SetStaticMesh(DodgeFX::SphereMesh());
		SparkleMaterials.Add(MakeGlow(Sparkle, this, FMath::Lerp(Color, FLinearColor::White, 0.4f), 3.5f, 1.2f, 0.6f));
	}
	Fuse->SetVisibility(bSmoke);
	if (bSmoke)
	{
		Fuse->SetStaticMesh(DodgeFX::SphereMesh());
		MakeGlow(Fuse, this, FLinearColor(1.f, 0.55f, 0.2f), 3.f, 1.2f, 0.7f);
	}
	if (UMaterialInterface* Additive = DodgeFX::AdditiveMaterial())
	{
		UMaterialInstanceDynamic* RingMaterial = UMaterialInstanceDynamic::Create(Additive, this);
		RingMaterial->SetVectorParameterValue(TEXT("Color"), Color);
		RingMaterial->SetScalarParameterValue(TEXT("Glow"), 1.2f);
		RingMaterial->SetScalarParameterValue(TEXT("Fade"), 0.28f);
		RingA->SetMaterial(0, RingMaterial);
		RingB->SetMaterial(0, RingMaterial);
		if (bKick)
		{
			// One ember ring and one fine gold one: the kick-back's two colours, from the boot to the stunned stars.
			UMaterialInstanceDynamic* GoldRing = UMaterialInstanceDynamic::Create(Additive, this);
			GoldRing->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.f, 0.72f, 0.32f));
			GoldRing->SetScalarParameterValue(TEXT("Glow"), 1.f);
			GoldRing->SetScalarParameterValue(TEXT("Fade"), 0.4f);
			RingB->SetMaterial(0, GoldRing);
		}
	}
	Light->SetLightColor(Color);
	SetupCloneFigure();

	// It arrives on a shaft of light from the sky, which narrows to its beam, with a ring across the floor and a
	// shower of sparks, so a new one catches the eye wherever you are looking.
	const FVector Base = GetActorLocation();
	if (ADodgeBurst* Burst = ADodgeBurst::Acquire(this, Base))
	{
		ADodgeBurst::FPiece& Shaft = Burst->AddGlow(DodgeFX::CylinderMesh(), Color,
			Base + FVector(0.f, 0.f, 500.f), FVector::ZeroVector, 0.55f, 0.35f, 1.3f, 0.f);
		Shaft.Rotation = FRotator::ZeroRotator;
		Shaft.StartScale = FVector(1.1f, 1.1f, 10.f);
		Shaft.EndScale = FVector(0.3f, 0.3f, 10.f);
		Shaft.bEaseOut = true;
		if (Shaft.Material)
		{
			Shaft.Material->SetScalarParameterValue(TEXT("FadeDistance"), 60.f);
		}
	}
	DodgeFX::Shockwave(this, Base + FVector(0.f, 0.f, 3.f), FVector::UpVector, Color, 300.f, 0.7f, 3.f, 1.1f);
	DodgeFX::Flash(this, Base + FVector(0.f, 0.f, OrbHeight), Color, 55.f, 0.3f);
	DodgeFX::Sparks(this, Base + FVector(0.f, 0.f, OrbHeight), FVector::UpVector, Color, 12, 450.f, 0.6f);
}

void ADodgePickup::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bCollected)
	{
		return;
	}
	Age += DeltaSeconds;
	if (Age >= LifeSeconds)
	{
		// Gone: it folds away into a puff of its own light.
		const FLinearColor Color = GetColor(Power);
		const FVector Orb = Core->GetComponentLocation();
		DodgeFX::Flash(this, Orb, Color, 30.f, 0.2f);
		DodgeFX::Motes(this, Orb, Color, 10, 30.f, 110.f, 1.f, 0.8f);
		DodgeFX::Shockwave(this, GetActorLocation() + FVector(0.f, 0.f, 3.f), FVector::UpVector, Color, 130.f, 0.4f, 3.f, 0.6f);
		Destroy();
		return;
	}

	// Bob and turn; grow in over the first moment; flicker in the last two seconds.
	const float Grow = FMath::Clamp(Age / 0.35f, 0.f, 1.f);
	const float Ease = 1.f - FMath::Square(1.f - Grow);
	const FVector OrbLocation(0.f, 0.f, OrbHeight + 12.f * FMath::Sin(Age * 3.f));
	Core->SetRelativeLocation(OrbLocation);
	Halo->SetRelativeLocation(OrbLocation);
	InnerGlow->SetRelativeLocation(OrbLocation);
	// The flat ones stand up and turn to show their face; the hourglass turns over every few seconds as if timing
	// something; the rest spin upright.
	FRotator Turn(0.f, Age * 110.f, 0.f);
	if (Power == EDodgePower::Focus)
	{
		const float Cycle = FMath::Frac(Age / 2.8f);
		const float Flip = FMath::SmoothStep(0.7f, 1.f, Cycle);
		Turn = FRotator(0.f, Age * 50.f, (FMath::FloorToFloat(Age / 2.8f) + Flip) * 180.f);
	}
	Core->SetRelativeRotation(Turn);
	Core->SetRelativeScale3D(FVector(Ease * CoreScale));
	Halo->SetRelativeScale3D(FVector(Ease * (1.12f + 0.04f * FMath::Sin(Age * 5.f))));
	InnerGlow->SetRelativeScale3D(FVector(Ease * (0.95f + 0.08f * FMath::Sin(Age * 4.f))));
	RingA->SetRelativeLocation(OrbLocation);
	RingB->SetRelativeLocation(OrbLocation);
	RingA->SetRelativeRotation(FRotator(62.f, Age * 90.f, 0.f));
	RingB->SetRelativeRotation(FRotator(-58.f, -Age * 120.f + 90.f, 0.f));
	RingA->SetRelativeScale3D(FVector(Ease * 0.92f));
	RingB->SetRelativeScale3D(FVector(Ease * 1.02f));
	// The ring on the floor breathes in and out.
	const float Breath = 0.5f + 0.5f * FMath::Sin(Age * 2.6f);
	GroundRing->SetRelativeScale3D(FVector(Ease * (1.35f + 0.15f * Breath), Ease * (1.35f + 0.15f * Breath), 0.12f));
	if (GroundRingMaterial)
	{
		GroundRingMaterial->SetScalarParameterValue(TEXT("Fade"), 0.6f + 0.4f * Breath);
	}
	// Motes of light spiral up the beam and fade as they go.
	for (int32 Index = 0; Index < Sparkles.Num(); ++Index)
	{
		const float Phase = FMath::Frac(Age * 0.42f + Index / static_cast<float>(Sparkles.Num()));
		const float Angle = Age * 2.2f + Index * (UE_TWO_PI / Sparkles.Num());
		const float Radius = 42.f - Phase * 18.f;
		Sparkles[Index]->SetRelativeLocation(FVector(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius, 15.f + Phase * 260.f));
		Sparkles[Index]->SetRelativeScale3D(FVector(0.04f * Ease));
		if (SparkleMaterials.IsValidIndex(Index) && SparkleMaterials[Index])
		{
			SparkleMaterials[Index]->SetScalarParameterValue(TEXT("Fade"), FMath::Sin(Phase * UE_PI));
		}
	}
	// The smoke bomb's fuse fizzes.
	if (Power == EDodgePower::Smoke)
	{
		const FVector FuseTip = OrbLocation + Turn.RotateVector(FVector(0.f, 0.f, 66.f)) * CoreScale;
		Fuse->SetRelativeLocation(FuseTip);
		Fuse->SetRelativeScale3D(FVector(Ease * (0.07f + 0.03f * FMath::Sin(Age * 40.f))));
		FuseCountdown -= DeltaSeconds;
		if (FuseCountdown <= 0.f && Grow >= 1.f)
		{
			FuseCountdown = FMath::FRandRange(0.08f, 0.16f);
			DodgeFX::Sparks(this, GetActorLocation() + FuseTip, FVector::UpVector, FLinearColor(1.f, 0.6f, 0.25f), 2, 220.f, 0.35f);
		}
	}
	const float Left = LifeSeconds - Age;
	const bool bVisible = Left > 2.f || FMath::Frac(Left * 4.f) > 0.3f;
	SetActorHiddenInGame(!bVisible);
	// The beam is for finding it from afar: it thins away as James comes close, so it never hides him.
	const ADodgeCharacter* Player = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	const float Near = Player ? FMath::GetMappedRangeValueClamped(FVector2D(140.f, 360.f), FVector2D(0.25f, 1.f),
		FVector::Dist2D(Player->GetActorLocation(), GetActorLocation())) : 1.f;
	if (BeamMaterial)
	{
		BeamMaterial->SetScalarParameterValue(TEXT("Fade"), Grow * Near);
	}
	if (BeamCoreMaterial)
	{
		BeamCoreMaterial->SetScalarParameterValue(TEXT("Fade"), Grow * Near);
	}

	// Reached: the player's middle is close enough, at any height a move can be at.
	if (Player)
	{
		const FVector Orb = GetActorLocation() + OrbLocation;
		const FVector ToPlayer = Player->GetActorLocation() - Orb;
		if (!Player->IsDead() && ToPlayer.Size2D() < CollectRadius && FMath::Abs(ToPlayer.Z) < 220.f)
		{
			Collect();
		}
	}
}

void ADodgePickup::SetupCloneFigure()
{
	if (Power != EDodgePower::ShadowClone)
	{
		return;
	}
	// A small mannequin frozen mid-cartwheel, ink black with a pale rim: James's shadow, in miniature.
	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, CloneFigureMeshPath);
	UAnimSequenceBase* Pose = LoadObject<UAnimSequenceBase>(nullptr, CloneFigurePosePath);
	if (!Mesh)
	{
		return;
	}
	Figure = NewObject<USkeletalMeshComponent>(this, TEXT("CloneFigure"));
	Figure->SetupAttachment(Core);
	Figure->SetSkeletalMeshAsset(Mesh);
	Figure->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Figure->SetCastShadow(true);
	Figure->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	Figure->RegisterComponent();
	if (Pose)
	{
		Figure->SetAnimationMode(EAnimationMode::AnimationSingleNode);
		Figure->PlayAnimation(Pose, false);
		Figure->SetPosition(FMath::Min(0.62f, Pose->GetPlayLength() * 0.5f), false);
		Figure->SetPlayRate(0.f);
	}
	// The core is scaled by CoreScale: undo it so the figure is about 70 cm tall, centred on the orb, facing +X.
	constexpr float FigureScale = 0.4f;
	Figure->SetRelativeScale3D(FVector(FigureScale / CoreScale));
	Figure->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -92.f * FigureScale / CoreScale), FRotator(0.f, -90.f, 0.f));
	UMaterialInstanceDynamic* Body = DodgeFX::CloneMaterial() ? UMaterialInstanceDynamic::Create(DodgeFX::CloneMaterial(), this) : nullptr;
	if (Body)
	{
		Body->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.02f, 0.015f, 0.04f));
		Body->SetScalarParameterValue(TEXT("Opacity"), 0.95f);
		Body->SetScalarParameterValue(TEXT("Softness"), 0.5f);
		Body->SetScalarParameterValue(TEXT("Edge"), 0.3f);
		for (int32 Slot = 0; Slot < Figure->GetNumMaterials(); ++Slot)
		{
			Figure->SetMaterial(Slot, Body);
		}
	}
	if (UMaterialInterface* AuraBase = DodgeFX::AuraMaterial())
	{
		UMaterialInstanceDynamic* Rim = UMaterialInstanceDynamic::Create(AuraBase, this);
		Rim->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.62f, 0.58f, 1.f));
		Rim->SetScalarParameterValue(TEXT("Glow"), 2.2f);
		Rim->SetScalarParameterValue(TEXT("Fade"), 1.f);
		Rim->SetScalarParameterValue(TEXT("RimPower"), 2.2f);
		Rim->SetScalarParameterValue(TEXT("Core"), 0.03f);
		Rim->SetScalarParameterValue(TEXT("BandAmount"), 0.f);
		Rim->SetScalarParameterValue(TEXT("MaskTopZ"), 100000.f);
		Figure->SetOverlayMaterial(Rim);
	}
	Core->SetVisibility(false, false);
}

void ADodgePickup::Collect()
{
	bCollected = true;
	const FVector Orb = Core->GetComponentLocation();
	const FLinearColor Color = GetColor(Power);
	DodgeFX::Sparks(this, Orb, FVector::UpVector, Color, 16, 600.f, 0.8f);
	if (ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>())
	{
		GameMode->CollectPower(Power);
	}
	// The burst, the light rushing into James and his glow are the power effects' (they know what he carries).
	if (ADodgePowerFX* PowerFX = ADodgePowerFX::Get(this))
	{
		PowerFX->OnPickupCollected(Power, Orb);
	}
	else
	{
		DodgeFX::Flash(this, Orb, Color, 60.f, 0.2f);
	}
	Destroy();
}

FLinearColor ADodgePickup::GetColor(EDodgePower InPower)
{
	switch (InPower)
	{
	case EDodgePower::Shield: return FLinearColor(0.25f, 0.8f, 1.f);   // Cyan
	case EDodgePower::Life:   return FLinearColor(0.15f, 1.f, 0.45f);   // Green, like the lives on screen
	case EDodgePower::Focus:  return FLinearColor(0.65f, 0.35f, 1.f);   // Violet, like Focus
	case EDodgePower::Smoke:  return FLinearColor(0.85f, 0.85f, 0.9f);  // Smoke white
	case EDodgePower::Gold:   return FLinearColor(1.f, 0.75f, 0.15f);   // Gold, like style points
	case EDodgePower::KickBack: return FLinearColor(1.f, 0.32f, 0.12f); // Ember red-orange
	case EDodgePower::ShadowClone: return FLinearColor(0.36f, 0.3f, 0.92f); // Twilight indigo: ink with a pale rim
	case EDodgePower::SuperSpeed: return FLinearColor(0.75f, 1.f, 0.2f);  // Lime: quick, bright
	case EDodgePower::StillWater: return FLinearColor(0.4f, 1.f, 0.9f);   // Teal: still water, frost
	case EDodgePower::ThunderClap: return FLinearColor(0.5f, 0.6f, 1.f);  // Storm blue
	case EDodgePower::CloudStep: return FLinearColor(1.f, 0.68f, 0.84f);  // Dawn pink
	case EDodgePower::IceSkates: return FLinearColor(0.55f, 0.85f, 1.f);  // Glacier blue: pale, cold
	default:                  return FLinearColor::White;
	}
}

const TCHAR* ADodgePickup::GetName(EDodgePower InPower)
{
	switch (InPower)
	{
	case EDodgePower::Shield: return TEXT("SHIELD");
	case EDodgePower::Life:   return TEXT("EXTRA LIFE");
	case EDodgePower::Focus:  return TEXT("FOCUS SURGE");
	case EDodgePower::Smoke:  return TEXT("SMOKE BOMB");
	case EDodgePower::Gold:   return TEXT("DOUBLE STYLE");
	case EDodgePower::KickBack: return TEXT("KICK BACK");
	case EDodgePower::ShadowClone: return TEXT("SHADOW CLONE");
	case EDodgePower::SuperSpeed: return TEXT("SUPER SPEED");
	case EDodgePower::StillWater: return TEXT("STILL WATER");
	case EDodgePower::ThunderClap: return TEXT("THUNDER CLAP");
	case EDodgePower::CloudStep: return TEXT("CLOUD STEP");
	case EDodgePower::IceSkates: return TEXT("ICE SKATES");
	default:                  return TEXT("");
	}
}

const TCHAR* ADodgePickup::GetDescription(EDodgePower InPower)
{
	switch (InPower)
	{
	case EDodgePower::Shield: return TEXT("Stops the next hit");
	case EDodgePower::Life:   return TEXT("One life back");
	case EDodgePower::Focus:  return TEXT("Slow time for free");
	case EDodgePower::Smoke:  return TEXT("The ninjas can't see you");
	case EDodgePower::Gold:   return TEXT("Style points x2");
	case EDodgePower::KickBack: return TEXT("Kick weapons back at the ninjas");
	case EDodgePower::ShadowClone: return TEXT("Every move leaves a decoy");
	case EDodgePower::SuperSpeed: return TEXT("Run fast and nothing can touch you");
	case EDodgePower::StillWater: return TEXT("Every weapon stops in the air");
	case EDodgePower::ThunderClap: return TEXT("Press Thunder: shatter the weapons near you");
	case EDodgePower::CloudStep: return TEXT("Jump again in mid-air");
	case EDodgePower::IceSkates: return TEXT("Skate fast: dodges on the ice score more");
	default:                  return TEXT("");
	}
}
