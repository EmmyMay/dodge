#include "DodgeShadowClone.h"

#include "DodgeFX.h"
#include "DodgeGameMode.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"

ADodgeShadowClone::ADodgeShadowClone()
{
	PrimaryActorTick.bCanEverTick = true;
	Body = CreateDefaultSubobject<UPoseableMeshComponent>(TEXT("Body"));
	RootComponent = Body;
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetCastShadow(false);
	Body->SetGenerateOverlapEvents(false);
}

void ADodgeShadowClone::Setup(USkeletalMeshComponent* Source, const FVector& InAimPoint, float InLifeSeconds)
{
	AimPoint = InAimPoint;
	LifeSeconds = FMath::Max(InLifeSeconds, 0.5f);
	Seed = FMath::FRandRange(0.f, 10.f);
	if (!Source || !Source->GetSkinnedAsset())
	{
		return;
	}
	Body->SetSkinnedAssetAndUpdate(Source->GetSkinnedAsset());
	SetActorTransform(Source->GetComponentTransform());
	Body->CopyPoseFromSkeletalComponent(Source);
	Feet = FVector(AimPoint.X, AimPoint.Y, AimPoint.Z - 90.f);

	// The body: ink-dark smoke, thickest where it faces you and thinning to nothing at the edges.
	if (UMaterialInterface* Smoke = DodgeFX::CloneMaterial())
	{
		BodyMaterial = UMaterialInstanceDynamic::Create(Smoke, this);
		BodyMaterial->SetVectorParameterValue(TEXT("Color"), InkColor);
		BodyMaterial->SetScalarParameterValue(TEXT("Opacity"), 0.f);
		BodyMaterial->SetScalarParameterValue(TEXT("Softness"), 0.7f);
		BodyMaterial->SetScalarParameterValue(TEXT("Edge"), 0.12f);
		for (int32 Slot = 0; Slot < Body->GetNumMaterials(); ++Slot)
		{
			Body->SetMaterial(Slot, BodyMaterial);
		}
	}
	// Over it, a pale violet rim with slow bands drifting up through it, like light caught in smoke.
	if (UMaterialInterface* Aura = DodgeFX::AuraMaterial())
	{
		RimMaterial = UMaterialInstanceDynamic::Create(Aura, this);
		RimMaterial->SetVectorParameterValue(TEXT("Color"), RimColor);
		RimMaterial->SetScalarParameterValue(TEXT("Glow"), 0.45f);
		RimMaterial->SetScalarParameterValue(TEXT("RimPower"), 3.6f);
		RimMaterial->SetScalarParameterValue(TEXT("Core"), 0.02f);
		RimMaterial->SetScalarParameterValue(TEXT("BandAmount"), 0.35f);
		RimMaterial->SetScalarParameterValue(TEXT("BandScale"), 0.06f);
		RimMaterial->SetScalarParameterValue(TEXT("BandSpeed"), -1.2f);
		RimMaterial->SetScalarParameterValue(TEXT("MaskTopZ"), 100000.f);
		RimMaterial->SetScalarParameterValue(TEXT("Fade"), 0.f);
		Body->SetOverlayMaterial(RimMaterial);
	}
	// It peels off him in a puff.
	DodgeFX::Smoke(this, AimPoint, 5, 50.f, 0.7f, 0.7f, SmokeColor, 0.45f);
	DodgeFX::Motes(this, AimPoint, RimColor, 6, 50.f, 60.f, 0.8f, 0.6f);
}

void ADodgeShadowClone::GetBodyLine(FVector& OutBottom, FVector& OutTop) const
{
	OutBottom = Feet + FVector(0.f, 0.f, 15.f);
	OutTop = Feet + FVector(0.f, 0.f, 175.f);
}

void ADodgeShadowClone::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bPopped)
	{
		return;
	}
	Age += DeltaSeconds;
	if (Age >= LifeSeconds)
	{
		Pop(false);
		return;
	}
	// In quickly, a soft flicker while it lasts, thinning through its last half second.
	const float In = FMath::Clamp(Age / 0.12f, 0.f, 1.f);
	const float Out = FMath::Clamp((LifeSeconds - Age) / 0.5f, 0.f, 1.f);
	const float Flicker = 0.86f + 0.14f * FMath::Sin(Age * 23.f + Seed) * FMath::Sin(Age * 7.3f + 2.f * Seed);
	const float Strength = In * Out * Flicker;
	if (BodyMaterial)
	{
		BodyMaterial->SetScalarParameterValue(TEXT("Opacity"), 0.82f * In * Out);
	}
	if (RimMaterial)
	{
		RimMaterial->SetScalarParameterValue(TEXT("Fade"), 0.9f * Strength);
	}

	// Wisps curl up off it.
	WispCountdown -= DeltaSeconds;
	if (WispCountdown <= 0.f)
	{
		WispCountdown = FMath::FRandRange(0.18f, 0.3f);
		const FVector At = Feet + FVector(FMath::FRandRange(-25.f, 25.f), FMath::FRandRange(-25.f, 25.f), FMath::FRandRange(30.f, 160.f));
		DodgeFX::Smoke(this, At, 1, 22.f, 0.45f, 0.9f, SmokeColor, 0.3f * Out);
	}
}

void ADodgeShadowClone::Pop(bool bStruck)
{
	if (bPopped)
	{
		return;
	}
	bPopped = true;
	// It comes apart into dark smoke, a breath of violet light, and is gone.
	DodgeFX::Smoke(this, AimPoint, bStruck ? 12 : 8, bStruck ? 110.f : 70.f, bStruck ? 1.1f : 0.85f, bStruck ? 1.3f : 1.f, SmokeColor,
		bStruck ? 0.6f : 0.45f);
	DodgeFX::Motes(this, AimPoint, RimColor, bStruck ? 14 : 8, 70.f, 120.f, 1.f, 0.8f);
	if (bStruck)
	{
		DodgeFX::Flash(this, AimPoint, RimColor, 70.f, 0.2f);
		DodgeFX::Shockwave(this, Feet + FVector(0.f, 0.f, 3.f), FVector::UpVector, RimColor, 160.f, 0.4f, 3.f, 0.6f);
	}
	ADodgeGameMode::PlayDodgeSoundAt(this, EDodgeSound::Whoosh, AimPoint, bStruck ? 0.7f : 0.4f, bStruck ? 0.62f : 0.75f);
	Destroy();
}

void ADodgeShadowClone::SetColors(const FLinearColor& Ink, const FLinearColor& Rim, const FLinearColor& SmokeTint)
{
	InkColor = Ink;
	RimColor = Rim;
	SmokeColor = SmokeTint;
	if (BodyMaterial)
	{
		BodyMaterial->SetVectorParameterValue(TEXT("Color"), InkColor);
	}
	if (RimMaterial)
	{
		RimMaterial->SetVectorParameterValue(TEXT("Color"), RimColor);
	}
}
