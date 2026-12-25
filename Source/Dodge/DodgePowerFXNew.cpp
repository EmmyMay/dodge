// What the four powers added on 23 Dec 2026 look like (see the class comment in DodgePowerFX.h): Super Speed,
// Still Water, Thunder Clap and Cloud Step. Everything here is pooled components made once (afterimages, wind
// streaks, frost rings) or pooled bursts from DodgeFX; nothing is allocated per frame.

#include "DodgePowerFX.h"

#include "DodgeCharacter.h"
#include "DodgeFX.h"
#include "DodgeGameMode.h"
#include "DodgeIcicle.h"
#include "DodgeProjectile.h"
#include "DodgeScore.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkinnedAsset.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"

namespace
{
	/** Super Speed's afterimages: the trail's, and the one an outrun leaves where a blade went through (OnOutrun). */
	constexpr float TrailGhostLife = 0.19f;
	constexpr float TrailGhostPeak = 0.36f;
	constexpr float OutrunGhostLife = 0.34f;
	constexpr float OutrunGhostPeak = 0.5f;

	const FLinearColor SpeedLime(0.72f, 1.f, 0.22f);
	const FLinearColor SpeedPale(0.92f, 1.f, 0.75f);
	const FLinearColor WaterTeal(0.4f, 1.f, 0.9f);
	const FLinearColor FrostWhite(0.82f, 1.f, 0.98f);
	const FLinearColor StormBlue(0.5f, 0.6f, 1.f);
	const FLinearColor StormWhite(0.85f, 0.9f, 1.f);
	const FLinearColor CloudPink(1.f, 0.7f, 0.85f);
	const FLinearColor CloudWhite(1.f, 0.93f, 0.96f);
	const FLinearColor SkateIce(0.62f, 0.88f, 1.f);
	const FLinearColor SkateFrost(0.9f, 0.97f, 1.f);

	float ApproachNew(float Value, float Target, float Rate, float DeltaSeconds)
	{
		return FMath::FInterpConstantTo(Value, Target, DeltaSeconds, Rate);
	}

	void SetShown(UPrimitiveComponent* Component, bool bShown)
	{
		if (Component && Component->IsVisible() != bShown)
		{
			Component->SetVisibility(bShown);
		}
	}

	UMaterialInstanceDynamic* MakeGlowMaterial(UStaticMeshComponent* Mesh, UStaticMesh* Shape, const FLinearColor& Color, float Glow,
		float Softness, float WhiteCore)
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
	}
}

void ADodgePowerFX::SetupNewPowerFX()
{
	// Super Speed: fine streaks of wind off the hands and feet, pale lime, only when they move fast.
	for (UDodgeTrailComponent* Trail : WindTrails)
	{
		Trail->Setup(SpeedPale, 5.f, 0.12f, 1.05f);
		Trail->SetSpeedForFull(900.f);
		Trail->SetEmitting(false);
		Trail->SetTickGroup(TG_PostUpdateWork);
	}
	// Ice Skates: a fine pale scratch on the floor behind each blade, lasting a second and a half.
	for (UDodgeTrailComponent* Trail : SkateTrails)
	{
		Trail->Setup(SkateIce, 9.f, 1.5f, 1.4f);
		Trail->SetEmitting(false);
		Trail->SetTickGroup(TG_PostUpdateWork);
	}
	// ...and the blades themselves: thin bright steel under each sole, a touch of ice-blue light in them.
	for (UStaticMeshComponent* Blade : SkateBlades)
	{
		Blade->SetStaticMesh(DodgeFX::CubeMesh());
		if (UMaterialInstanceDynamic* Steel = Blade->CreateDynamicMaterialInstance(0, DodgeFX::SurfaceMaterial()))
		{
			Steel->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.78f, 0.88f, 0.98f));
			Steel->SetScalarParameterValue(TEXT("Metallic"), 1.f);
			Steel->SetScalarParameterValue(TEXT("Roughness"), 0.14f);
			Steel->SetScalarParameterValue(TEXT("Glow"), 0.55f);
		}
	}
	// Still Water: each frozen weapon sits in a fine ring of frost (facing the way it was flying) inside a soft bubble.
	for (int32 Index = 0; Index < FrostCount; ++Index)
	{
		FrostRingMaterials.Add(MakeGlowMaterial(FrostRings[Index], DodgeFX::GlowRingMesh(), FrostWhite, 1.6f, 1.4f, 0.25f));
		FrostGlowMaterials.Add(MakeGlowMaterial(FrostGlows[Index], DodgeFX::SphereMesh(), WaterTeal, 0.22f, 2.6f, 0.f));
	}
}

void ADodgePowerFX::BuildSpeedGhosts(USkeletalMeshComponent* Visible)
{
	for (UPoseableMeshComponent* Ghost : SpeedGhosts)
	{
		if (Ghost)
		{
			Ghost->DestroyComponent();
		}
	}
	SpeedGhosts.Reset();
	SpeedGhostMaterials.Reset();
	if (USkeletalMeshComponent* Posed = Skeleton.Get())
	{
		static const FName Ends[] = { TEXT("hand_l"), TEXT("hand_r"), TEXT("ball_l"), TEXT("ball_r") };
		for (int32 Index = 0; Index < WindTrails.Num(); ++Index)
		{
			WindTrails[Index]->SetHead(Posed, Ends[Index]);
			WindTrails[Index]->ClearTrail();
		}
		// The skates' scratches follow the balls of the feet (where the blade meets the ice).
		for (int32 Index = 0; Index < SkateTrails.Num(); ++Index)
		{
			SkateTrails[Index]->SetHead(Posed, Ends[2 + Index]);
			SkateTrails[Index]->ClearTrail();
		}
	}
	if (!Visible || !Visible->GetSkinnedAsset() || !DodgeFX::AuraMaterial())
	{
		return;
	}
	// Super Speed's afterimages: lime copies of his pose a moment ago, streaming off him.
	for (int32 Index = 0; Index < SpeedGhostCount; ++Index)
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
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(DodgeFX::AuraMaterial(), this);
		Material->SetVectorParameterValue(TEXT("Color"), SpeedLime);
		Material->SetScalarParameterValue(TEXT("Glow"), 0.9f);
		Material->SetScalarParameterValue(TEXT("RimPower"), 1.8f);
		Material->SetScalarParameterValue(TEXT("Core"), 0.08f);
		Material->SetScalarParameterValue(TEXT("BandAmount"), 0.5f);
		Material->SetScalarParameterValue(TEXT("BandScale"), 0.12f);
		Material->SetScalarParameterValue(TEXT("BandSpeed"), 6.f);
		Material->SetScalarParameterValue(TEXT("MaskTopZ"), 100000.f);
		Material->SetScalarParameterValue(TEXT("Fade"), 0.f);
		for (int32 Slot = 0; Slot < Ghost->GetNumMaterials(); ++Slot)
		{
			Ghost->SetMaterial(Slot, Material);
		}
		SpeedGhosts.Add(Ghost);
		SpeedGhostMaterials.Add(Material);
		SpeedGhostAge[Index] = 100.f;
		SpeedGhostLife[Index] = TrailGhostLife;
		SpeedGhostPeak[Index] = TrailGhostPeak;
	}
}

// ---- Super Speed ----------------------------------------------------------------------------

void ADodgePowerFX::UpdateSpeed(float DeltaSeconds, float RealDeltaSeconds, float Time)
{
	ADodgeCharacter* Dodger = Player.Get();
	const ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	const float Remaining = (GameMode && !Dodger->IsDead()) ? GameMode->GetSpeedRemaining() : 0.f;
	const bool bActive = Remaining > 0.f;
	if (LastSpeed <= 0.f && bActive)
	{
		// It takes hold: the view widens with a jolt forward, and a ring of wind bursts off him.
		Dodger->AddCameraKick(Dodger->GetActorForwardVector(), 6.f, 7.f);
		DodgeFX::Shockwave(this, Dodger->GetFeetLocation() + FVector(0.f, 0.f, 5.f), FVector::UpVector, SpeedLime, 320.f, 0.4f, 3.5f, 1.f);
		DodgeFX::Dust(this, Dodger->GetFeetLocation(), 12, 260.f, 1.f);
	}
	if (LastSpeed > 0.f && !bActive)
	{
		DodgeFX::Shockwave(this, Dodger->GetFeetLocation() + FVector(0.f, 0.f, 4.f), FVector::UpVector, SpeedLime, 200.f, 0.5f, 3.f, 0.7f);
		DodgeFX::Motes(this, Dodger->GetActorLocation(), SpeedLime, 12, 70.f, 110.f, 1.f, 0.7f);
		PulseAura(SpeedLime, 0.35f, 0.5f);
	}
	LastSpeed = Remaining;
	const float Flicker = bActive ? EndingFlicker(Remaining, 2.f, Time) : 1.f;
	SpeedIntensity = ApproachNew(SpeedIntensity, bActive ? 1.f : 0.f, 5.f, RealDeltaSeconds);

	const FVector Velocity = Dodger->GetVelocity();
	const bool bMoving = Velocity.Size2D() > 220.f || Dodger->IsPerformingMove();
	for (UDodgeTrailComponent* Trail : WindTrails)
	{
		Trail->SetEmitting(bActive && SpeedIntensity > 0.2f);
		Trail->SetIntensity(SpeedIntensity * Flicker * ThreatCalm);
	}

	// Afterimages: one every few hundredths of a second while he moves, each fading where he was.
	USkeletalMeshComponent* Visible = Skin.Get();
	if (bActive && bMoving && Visible && SpeedGhosts.Num() == SpeedGhostCount)
	{
		SpeedGhostCountdown -= RealDeltaSeconds;
		if (SpeedGhostCountdown <= 0.f)
		{
			SpeedGhostCountdown = 0.065f;
			UPoseableMeshComponent* Ghost = SpeedGhosts[NextSpeedGhost];
			Ghost->SetWorldTransform(Visible->GetComponentTransform());
			Ghost->CopyPoseFromSkeletalComponent(Visible);
			SpeedGhostAge[NextSpeedGhost] = 0.f;
			SpeedGhostLife[NextSpeedGhost] = TrailGhostLife;
			SpeedGhostPeak[NextSpeedGhost] = TrailGhostPeak;
			NextSpeedGhost = (NextSpeedGhost + 1) % SpeedGhostCount;
		}
	}
	for (int32 Index = 0; Index < SpeedGhosts.Num(); ++Index)
	{
		SpeedGhostAge[Index] += RealDeltaSeconds;
		const float Life = SpeedGhostLife[Index] > 0.f ? SpeedGhostLife[Index] : TrailGhostLife;
		if (SpeedGhostAge[Index] >= Life)
		{
			SetShown(SpeedGhosts[Index], false);
			continue;
		}
		SetShown(SpeedGhosts[Index], true);
		if (SpeedGhostMaterials[Index])
		{
			// An outrun's ghost is left as the blade is already through it: the threat calming need not hide it.
			const float Calm = Life > TrailGhostLife ? FMath::Max(ThreatCalm, 0.7f) : ThreatCalm;
			SpeedGhostMaterials[Index]->SetScalarParameterValue(TEXT("Fade"),
				// Faint while it still overlaps him (else he reads as tinted green), brightest once he has left it.
				SpeedGhostPeak[Index] * Flicker * SpeedIntensity * Calm * FMath::Square(1.f - SpeedGhostAge[Index] / Life)
					* FMath::SmoothStep(0.f, 0.07f, SpeedGhostAge[Index]));
		}
	}

	// Dust kicked up behind him as he runs on the floor.
	if (bActive && Velocity.Size2D() > 500.f && !Dodger->GetCharacterMovement()->IsFalling())
	{
		SpeedDustCountdown -= DeltaSeconds;
		if (SpeedDustCountdown <= 0.f)
		{
			SpeedDustCountdown = 0.1f;
			DodgeFX::Dust(this, Dodger->GetFeetLocation(), 2, 70.f, 0.55f, -Velocity);
		}
	}
}

void ADodgePowerFX::OnOutrun(const FVector& Where, const FVector& WeaponVelocity)
{
	// A ghost left now, where the blade is cutting through him: he is gone from it a moment later.
	USkeletalMeshComponent* Visible = Skin.Get();
	if (Visible && SpeedGhosts.Num() == SpeedGhostCount)
	{
		UPoseableMeshComponent* Ghost = SpeedGhosts[NextSpeedGhost];
		Ghost->SetWorldTransform(Visible->GetComponentTransform());
		Ghost->CopyPoseFromSkeletalComponent(Visible);
		SpeedGhostAge[NextSpeedGhost] = 0.f;
		SpeedGhostLife[NextSpeedGhost] = OutrunGhostLife;
		SpeedGhostPeak[NextSpeedGhost] = OutrunGhostPeak;
		NextSpeedGhost = (NextSpeedGhost + 1) % SpeedGhostCount;
		SpeedGhostCountdown = 0.065f; // The trail's next ghost waits, so this one reads on its own.
	}
	// A few pale lime motes along the blade's line where it went through, and a breath of wind off it.
	const FVector Along = WeaponVelocity.GetSafeNormal();
	DodgeFX::Motes(this, Where, SpeedPale, 4, 22.f, 50.f, 0.55f, 0.35f);
	DodgeFX::Motes(this, Where + Along * 45.f, SpeedLime, 3, 18.f, 40.f, 0.45f, 0.3f);
}

// ---- Still Water ----------------------------------------------------------------------------

void ADodgePowerFX::OnStillWater(bool bFreeze, const FVector& Center)
{
	const ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	const FVector Feet(Center.X, Center.Y, DodgeArena::FloorTopZ + 4.f);
	if (bFreeze)
	{
		// Time stops: a ripple of teal light races out across the whole floor, a finer white one behind it, and James
		// flashes with it. Every weapon in the air gets a ring of frost at once (UpdateStillWater draws them).
		DodgeFX::Shockwave(this, Feet, FVector::UpVector, WaterTeal, 1500.f, 0.9f, 2.6f, 1.2f);
		DodgeFX::Shockwave(this, Feet, FVector::UpVector, FrostWhite, 900.f, 0.7f, 4.f, 0.9f);
		DodgeFX::Flash(this, Center, WaterTeal, 120.f, 0.3f);
		DodgeFX::LightFlash(this, Center + FVector(0.f, 0.f, 80.f), WaterTeal, 50.f, 900.f, 0.5f);
		PulseAura(WaterTeal, 0.7f, 0.8f);
		if (ADodgeCharacter* Dodger = Player.Get())
		{
			Dodger->AddCameraKick(Dodger->GetActorForwardVector(), 4.f, -3.f);
		}
		StillClock = 0.f;
		StillRippleCountdown = 0.25f;
		if (GameMode)
		{
			for (const TWeakObjectPtr<ADodgeProjectile>& Entry : GameMode->GetProjectiles())
			{
				if (const ADodgeProjectile* Weapon = Entry.Get(); Weapon && Weapon->IsFrozen())
				{
					DodgeFX::Flash(this, Weapon->GetActorLocation(), WaterTeal * 0.6f, 22.f, 0.18f);
					DodgeFX::Sparks(this, Weapon->GetActorLocation(), FVector::ZeroVector, FrostWhite, 6, 260.f, 0.35f);
				}
			}
		}
		return;
	}
	// Time runs again: every weapon bursts out of its frost with a spray of shards and a ripple along its path, and a
	// last ripple runs out from James.
	if (GameMode)
	{
		for (const TWeakObjectPtr<ADodgeProjectile>& Entry : GameMode->GetProjectiles())
		{
			if (const ADodgeProjectile* Weapon = Entry.Get())
			{
				const FVector At = Weapon->GetActorLocation();
				const FVector Along = Weapon->GetVelocity().GetSafeNormal();
				DodgeFX::Sparks(this, At, -Along, FrostWhite, 8, 420.f, 0.4f);
				DodgeFX::Shockwave(this, At, Along.IsNearlyZero() ? FVector::UpVector : Along, WaterTeal, 120.f, 0.4f, 3.f, 1.f);
			}
		}
	}
	DodgeFX::Shockwave(this, Feet, FVector::UpVector, WaterTeal, 700.f, 0.6f, 3.f, 0.8f);
	DodgeFX::Motes(this, Center, FrostWhite, 14, 120.f, 100.f, 1.f, 0.8f);
}

void ADodgePowerFX::UpdateStillWater(float DeltaSeconds, float RealDeltaSeconds, float Time)
{
	const ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	const float Remaining = GameMode ? GameMode->GetStillWaterRemaining() : 0.f;
	const bool bActive = Remaining > 0.f;
	StillIntensity = ApproachNew(StillIntensity, bActive ? 1.f : 0.f, 6.f, RealDeltaSeconds);
	if (StillIntensity <= 0.f && !bActive)
	{
		for (int32 Index = 0; Index < FrostCount; ++Index)
		{
			SetShown(FrostRings[Index], false);
			SetShown(FrostGlows[Index], false);
		}
		return;
	}
	// The world's clock has stopped, so this one runs in real time.
	StillClock += RealDeltaSeconds;
	const float Flicker = bActive ? EndingFlicker(Remaining, 0.8f, StillClock) : 1.f;
	const float Grow = 1.f - FMath::Square(1.f - FMath::Clamp(StillClock / 0.3f, 0.f, 1.f));

	// A ring of frost round each frozen weapon, across its flight, breathing slowly; a soft bubble round it.
	int32 Used = 0;
	StillRippleCountdown -= RealDeltaSeconds;
	const bool bRipple = StillRippleCountdown <= 0.f;
	if (bRipple)
	{
		StillRippleCountdown = 0.7f;
	}
	if (GameMode && bActive)
	{
		for (const TWeakObjectPtr<ADodgeProjectile>& Entry : GameMode->GetProjectiles())
		{
			const ADodgeProjectile* Weapon = Entry.Get();
			if (!Weapon || !Weapon->IsFrozen() || Used >= FrostCount)
			{
				continue;
			}
			const FVector At = Weapon->GetActorLocation();
			const FVector Along = Weapon->GetFrozenVelocity().GetSafeNormal();
			const float Radius = ADodgeProjectile::GetRadius(Weapon->GetType());
			const float Breathe = 1.f + 0.06f * FMath::Sin(StillClock * 3.f + Used * 1.3f);
			UStaticMeshComponent* Ring = FrostRings[Used];
			const FRotator Facing = Along.IsNearlyZero() ? FRotator::ZeroRotator : FRotationMatrix::MakeFromZ(Along).Rotator();
			Ring->SetWorldLocationAndRotation(At, Facing);
			Ring->SetWorldScale3D(FVector(FMath::Max(Radius * 1.9f, 46.f) / 50.f * Breathe * Grow));
			SetShown(Ring, true);
			if (FrostRingMaterials[Used])
			{
				FrostRingMaterials[Used]->SetScalarParameterValue(TEXT("Fade"), 0.85f * Flicker * StillIntensity);
			}
			// (A soft bubble round each weapon was tried and cut: from this camera it read as a solid white ball.)
			SetShown(FrostGlows[Used], false);
			// Now and then a ripple spreads from it along its path, as if it hung in still water.
			if (bRipple)
			{
				DodgeFX::Shockwave(this, At, Along.IsNearlyZero() ? FVector::UpVector : Along, WaterTeal,
					FMath::Max(Radius * 3.5f, 110.f), 1.1f, 3.f, 0.5f * Flicker);
			}
			++Used;
		}
	}
	for (int32 Index = Used; Index < FrostCount; ++Index)
	{
		SetShown(FrostRings[Index], false);
		SetShown(FrostGlows[Index], false);
	}

	// Frost glinting in the air round James.
	if (bActive)
	{
		StillMoteCountdown -= RealDeltaSeconds;
		if (StillMoteCountdown <= 0.f && Player.IsValid())
		{
			StillMoteCountdown = 0.12f;
			DodgeFX::Motes(this, Player->GetActorLocation() + FVector(0.f, 0.f, 40.f), FrostWhite, 2, 260.f, 25.f, 0.8f, 1.4f);
		}
	}
}

// ---- Thunder Clap ---------------------------------------------------------------------------

void ADodgePowerFX::Bolt(const FVector& From, const FVector& To, int32 Segments, float Jag, float Width, float Life,
	const FLinearColor& Color)
{
	ADodgeBurst* Burst = ADodgeBurst::Acquire(this, From);
	UStaticMesh* Cylinder = DodgeFX::CylinderMesh();
	if (!Burst || !Cylinder || Segments < 1)
	{
		return;
	}
	const FVector Line = To - From;
	const FVector Side = FVector::CrossProduct(Line.GetSafeNormal(), FVector::UpVector).GetSafeNormal();
	const FVector Other = FVector::CrossProduct(Line.GetSafeNormal(), Side.IsNearlyZero() ? FVector::ForwardVector : Side).GetSafeNormal();
	FVector Last = From;
	for (int32 Index = 1; Index <= Segments; ++Index)
	{
		// Kinks along the way, none at the ends; the middle ones swing furthest.
		const float T = static_cast<float>(Index) / Segments;
		const float Swing = Index == Segments ? 0.f : Jag * FMath::Sin(PI * T);
		const FVector Next = From + Line * T + Side * FMath::FRandRange(-Swing, Swing) + Other * FMath::FRandRange(-Swing, Swing) * 0.6f;
		const FVector Piece = Next - Last;
		const float Length = Piece.Size();
		if (Length > 1.f)
		{
			// A white-hot core with a wider soft glow round it.
			ADodgeBurst::FPiece& Core = Burst->AddGlow(Cylinder, StormWhite, (Last + Next) * 0.5f, FVector::ZeroVector, Life, 3.f, 0.8f, 0.9f);
			Core.Rotation = FRotationMatrix::MakeFromZ(Piece).Rotator();
			Core.StartScale = FVector(Width / 50.f, Width / 50.f, Length / 100.f);
			Core.EndScale = FVector(Width / 50.f * 0.3f, Width / 50.f * 0.3f, Length / 100.f);
			ADodgeBurst::FPiece& Halo = Burst->AddGlow(Cylinder, Color, (Last + Next) * 0.5f, FVector::ZeroVector, Life * 1.4f, 0.8f, 2.2f, 0.f);
			Halo.Rotation = Core.Rotation;
			Halo.StartScale = FVector(Width * 4.f / 50.f, Width * 4.f / 50.f, Length / 100.f);
			Halo.EndScale = FVector(Width * 2.f / 50.f, Width * 2.f / 50.f, Length / 100.f);
		}
		Last = Next;
	}
}

void ADodgePowerFX::OnThunderClap(const FVector& Center, float Radius, TConstArrayView<FVector> Struck)
{
	LastThunderRealTime = FApp::GetCurrentTime();
	const FVector Feet(Center.X, Center.Y, DodgeArena::FloorTopZ + 4.f);
	const FVector Chest = Center + FVector(0.f, 0.f, 30.f);
	// Lightning comes down on him: a main bolt from the sky and a thinner fork beside it.
	const FVector Sky = Center + FVector(FMath::FRandRange(-160.f, 160.f), FMath::FRandRange(-160.f, 160.f), 1700.f);
	Bolt(Sky, Feet + FVector(0.f, 0.f, 20.f), 13, 170.f, 6.f, 0.3f, StormBlue);
	Bolt(Sky + FVector(0.f, 0.f, -300.f), Chest + FVector(FMath::FRandRange(-120.f, 120.f), FMath::FRandRange(-120.f, 120.f), 160.f),
		8, 110.f, 3.f, 0.22f, StormBlue);
	// Arcs out to each weapon it breaks.
	for (const FVector& At : Struck)
	{
		Bolt(Chest, At, 4, 35.f, 3.f, 0.22f, StormBlue);
	}
	// The blast: a ring of storm light out to its reach, a white one inside it, a flash on him and a cold light over
	// the arena, sparks thrown up and the floor's dust blown out.
	DodgeFX::Shockwave(this, Feet, FVector::UpVector, StormBlue, Radius, 0.45f, 3.2f, 1.5f);
	DodgeFX::Shockwave(this, Feet, FVector::UpVector, StormWhite, Radius * 0.55f, 0.3f, 2.f, 1.f);
	DodgeFX::Shockwave(this, Chest, FVector::UpVector, StormBlue, Radius * 0.35f, 0.25f, 4.f, 0.8f);
	DodgeFX::Flash(this, Chest, StormBlue, 150.f, 0.3f);
	DodgeFX::Flash(this, Chest, StormWhite, 60.f, 0.1f);
	DodgeFX::LightFlash(this, Chest + FVector(0.f, 0.f, 220.f), StormBlue, 140.f, 2000.f, 0.4f);
	DodgeFX::Sparks(this, Feet + FVector(0.f, 0.f, 20.f), FVector::UpVector, StormWhite, 26, 1300.f, 0.9f);
	DodgeFX::Sparks(this, Chest, FVector::ZeroVector, StormBlue, 14, 900.f, 0.7f);
	DodgeFX::Dust(this, Feet, 18, Radius * 0.5f, 1.4f);
	PulseAura(StormBlue, 0.5f, 1.2f);
}

void ADodgePowerFX::UpdateThunder(float DeltaSeconds, float Time)
{
	ADodgeCharacter* Dodger = Player.Get();
	const ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	const int32 Charges = (GameMode && !Dodger->IsDead()) ? GameMode->GetThunderCharges() : 0;
	if (Charges > LastThunderCharges)
	{
		// The charge settles into his hands.
		DodgeFX::Sparks(this, Bone(TEXT("hand_r"), Dodger->GetActorLocation()), FVector::UpVector, StormWhite, 8, 380.f, 0.4f);
		DodgeFX::Sparks(this, Bone(TEXT("hand_l"), Dodger->GetActorLocation()), FVector::UpVector, StormWhite, 8, 380.f, 0.4f);
	}
	LastThunderCharges = Charges;
	if (Charges <= 0)
	{
		return;
	}
	// While he holds a charge, little arcs crackle at his fists now and then.
	CrackleCountdown -= DeltaSeconds;
	if (CrackleCountdown <= 0.f)
	{
		CrackleCountdown = FMath::FRandRange(0.25f, 0.6f);
		const FVector Hand = Bone(FMath::RandBool() ? TEXT("hand_r") : TEXT("hand_l"), Dodger->GetActorLocation());
		Bolt(Hand, Hand + FMath::VRand() * FMath::FRandRange(18.f, 32.f), 3, 7.f, 1.2f, 0.09f, StormBlue);
		DodgeFX::Sparks(this, Hand, FVector::ZeroVector, StormWhite, 2, 180.f, 0.25f);
	}
}

// ---- Cloud Step -----------------------------------------------------------------------------

void ADodgePowerFX::OnCloudStep(const FVector& Feet, const FVector& Velocity)
{
	// A soft puff of cloud where he steps: little pink-white clouds that swell and drift down, a wisp of smoke round
	// them, a soft ring and a few motes.
	UStaticMesh* CloudMesh = DodgeFX::WeaponMesh(TEXT("FX_Cloud"));
	if (ADodgeBurst* Burst = ADodgeBurst::Acquire(this, Feet))
	{
		for (int32 Index = 0; Index < 4; ++Index)
		{
			const FVector Offset(FMath::FRandRange(-45.f, 45.f), FMath::FRandRange(-45.f, 45.f), FMath::FRandRange(-20.f, 5.f));
			ADodgeBurst::FPiece& Puff = Burst->AddGlow(CloudMesh ? CloudMesh : DodgeFX::SphereMesh(), Index == 0 ? CloudWhite : CloudPink,
				Feet + Offset, Velocity * 0.08f + Offset * 0.6f + FVector(0.f, 0.f, -70.f), 0.9f, 0.55f, 2.2f, 0.15f);
			Puff.Rotation = FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f);
			Puff.StartScale = FVector(0.35f + 0.1f * Index);
			Puff.EndScale = FVector(0.8f + 0.15f * Index);
			Puff.bEaseOut = true;
			Puff.Drag = 2.5f;
			Puff.FadeIn = 0.08f;
			Puff.Hold = 0.25f;
		}
	}
	DodgeFX::Smoke(this, Feet, 5, 55.f, 0.7f, 0.8f, CloudWhite, 0.45f);
	DodgeFX::Shockwave(this, Feet, FVector::UpVector, CloudPink, 160.f, 0.5f, 2.5f, 0.9f);
	DodgeFX::Motes(this, Feet, CloudWhite, 8, 50.f, 60.f, 0.9f, 0.7f);
	PulseAura(CloudPink, 0.3f, 0.4f, 0.f);
}

void ADodgePowerFX::UpdateCloud(float DeltaSeconds, float Time)
{
	ADodgeCharacter* Dodger = Player.Get();
	const ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	const float Remaining = (GameMode && !Dodger->IsDead()) ? GameMode->GetCloudRemaining() : 0.f;
	const bool bActive = Remaining > 0.f;
	if (LastCloud > 0.f && !bActive)
	{
		DodgeFX::Smoke(this, Dodger->GetFeetLocation(), 4, 60.f, 0.6f, 0.6f, CloudWhite, 0.35f);
		PulseAura(CloudPink, 0.35f, 0.45f);
	}
	LastCloud = Remaining;
	CloudIntensity = ApproachNew(CloudIntensity, bActive ? EndingFlicker(Remaining, 2.f, Time) : 0.f, 4.f, DeltaSeconds);
	if (!bActive)
	{
		return;
	}
	// Wisps of cloud under his feet while he is in the air (fewer once his cloud steps are spent).
	if (Dodger->GetCharacterMovement()->IsFalling())
	{
		CloudWispCountdown -= DeltaSeconds;
		if (CloudWispCountdown <= 0.f)
		{
			const bool bStepsLeft = Dodger->GetCloudStepsUsed() < GameMode->GetCloudJumps();
			CloudWispCountdown = bStepsLeft ? 0.07f : 0.16f;
			DodgeFX::Smoke(this, Dodger->GetFeetLocation() + FVector(0.f, 0.f, -10.f), 1, 18.f, 0.32f, 0.45f, CloudWhite,
				bStepsLeft ? 0.35f : 0.2f);
		}
	}
}

// ---- Ice Skates ------------------------------------------------------------------------------

void ADodgePowerFX::UpdateSkates(float DeltaSeconds, float Time)
{
	ADodgeCharacter* Dodger = Player.Get();
	const ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	const float Remaining = (GameMode && !Dodger->IsDead()) ? GameMode->GetSkatesRemaining() : 0.f;
	const bool bActive = Remaining > 0.f;
	const FVector Feet = Dodger->GetFeetLocation();
	if (LastSkates <= 0.f && bActive)
	{
		// The blades go on: a ring of frost across the floor, frost glinting up him, a spray of ice chips.
		DodgeFX::Shockwave(this, Feet + FVector(0.f, 0.f, 4.f), FVector::UpVector, SkateIce, 300.f, 0.5f, 3.5f, 1.f);
		DodgeFX::Motes(this, Feet + FVector(0.f, 0.f, 20.f), SkateFrost, 12, 45.f, 150.f, 1.f, 0.8f);
		DodgeFX::SnowSpray(this, Feet, Dodger->GetActorForwardVector(), 1.f, 1.f);
		DodgeFX::SnowSpray(this, Feet, -Dodger->GetActorForwardVector(), 0.8f, 1.f);
		PulseAura(SkateIce, 0.5f, 0.7f);
	}
	if (LastSkates > 0.f && !bActive)
	{
		DodgeFX::Motes(this, Feet + FVector(0.f, 0.f, 10.f), SkateFrost, 10, 40.f, 90.f, 0.9f, 0.6f);
		DodgeFX::Shockwave(this, Feet + FVector(0.f, 0.f, 4.f), FVector::UpVector, SkateIce, 180.f, 0.45f, 3.f, 0.7f);
		PulseAura(SkateIce, 0.35f, 0.45f);
	}
	LastSkates = Remaining;
	SkatesIntensity = ApproachNew(SkatesIntensity, bActive ? EndingFlicker(Remaining, 2.f, Time) : 0.f, 4.f, DeltaSeconds);

	// The scratches: laid flat on the floor while he skates on it (not in the air, not planted by the stand button).
	const bool bOnIce = bActive && Dodger->IsSkating() && !Dodger->GetCharacterMovement()->IsFalling()
		&& Dodger->GetVelocity().Size2D() > 120.f;
	const float FloorZ = Feet.Z + 1.2f;
	for (UDodgeTrailComponent* Trail : SkateTrails)
	{
		Trail->SetFlatOnFloor(true, FloorZ, 14.f);
		Trail->SetEmitting(bOnIce);
		Trail->SetIntensity(FMath::Max(SkatesIntensity, bActive ? 0.f : 0.6f));
	}
	// The blades: under each sole from heel to past the toe, along the foot (its sole, not the ankle-to-ball line,
	// which points down about 24 degrees), growing in as the skates go on and shrinking away as they come off.
	const float BladeSize = FMath::Clamp(SkatesIntensity * 1.6f, 0.f, 1.f);
	static const FName BladeAnkles[2] = { TEXT("foot_l"), TEXT("foot_r") };
	static const FName BladeBalls[2] = { TEXT("ball_l"), TEXT("ball_r") };
	for (int32 Side = 0; Side < SkateBlades.Num(); ++Side)
	{
		UStaticMeshComponent* Blade = SkateBlades[Side];
		const bool bShow = BladeSize > 0.02f && !Dodger->IsDead() && !Dodger->IsHidden();
		Blade->SetVisibility(bShow);
		if (!bShow)
		{
			continue;
		}
		const FVector Ankle = Bone(BladeAnkles[Side], Feet + FVector(0.f, 0.f, 11.f));
		const FVector Ball = Bone(BladeBalls[Side], Feet + FVector(0.f, 0.f, 4.f));
		FVector Along = (Ball - Ankle).GetSafeNormal();
		if (Along.IsNearlyZero())
		{
			Along = Dodger->GetActorForwardVector();
		}
		const FVector Lift = (FVector::UpVector - Along * FVector::DotProduct(FVector::UpVector, Along)).GetSafeNormal();
		const float Tilt = FMath::DegreesToRadians(24.f);
		const FVector Sole = (Along * FMath::Cos(Tilt) + Lift * FMath::Sin(Tilt)).GetSafeNormal();
		const FVector Up = (FVector::UpVector - Sole * FVector::DotProduct(FVector::UpVector, Sole)).GetSafeNormal();
		// The ball joint is about 4 cm over the floor and his feet stay on it, so the blade (3.5 cm deep, 36 long) sits
		// up in the bottom of the sole rather than under it: a bright steel edge along the shoe, out past toe and heel.
		const FVector Centre = Ball - Up * 2.2f - Sole * 5.f;
		Blade->SetWorldLocationAndRotation(Centre, FRotationMatrix::MakeFromXZ(Sole, Up).Rotator());
		Blade->SetWorldScale3D(FVector(0.36f * BladeSize, 0.012f, 0.035f * BladeSize));
	}
	if (!bActive)
	{
		return;
	}
	// Now and then a glint of frost off his feet.
	SkateGlintCountdown -= DeltaSeconds;
	if (SkateGlintCountdown <= 0.f)
	{
		SkateGlintCountdown = FMath::FRandRange(0.18f, 0.35f);
		const FVector Foot = Bone(FMath::RandBool() ? TEXT("ball_l") : TEXT("ball_r"), Feet);
		DodgeFX::Motes(this, Foot + FVector(0.f, 0.f, 4.f), SkateFrost, 1, 8.f, 50.f, 0.7f, 0.5f);
	}
}

// ---- -DodgeOutrunTest: Super Speed's defence, checked in the real game -----------------------------------------

void ADodgePowerFX::ThrowOutrunTestWeapon(const FVector& Side, float Distance)
{
	ADodgeCharacter* Dodger = Player.Get();
	if (!Dodger)
	{
		return;
	}
	// Aimed at chest height where he will be when it arrives (he keeps running at the speed measured last frame).
	const EDodgeProjectileType Type = EDodgeProjectileType::Shuriken;
	const float Speed = ADodgeProjectile::GetBaseSpeed(Type);
	FVector Aim = Dodger->GetActorLocation() + OutrunTestVelocity * (Distance / Speed);
	Aim.Z = DodgeArena::FloorTopZ + ADodgeProjectile::GetFlightHeight(Type);
	const FVector Start = Aim + Side.GetSafeNormal() * Distance;
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (ADodgeProjectile* Weapon = GetWorld()->SpawnActor<ADodgeProjectile>(ADodgeProjectile::StaticClass(), Start, (Aim - Start).Rotation(), Params))
	{
		Weapon->Launch(Type, (Aim - Start).GetSafeNormal() * Speed);
	}
	UE_LOG(LogTemp, Display, TEXT("DodgeOutrunTest: threw a shuriken from %.0f cm at him (moving %.0f cm/s, outrunning now %d)"), Distance,
		OutrunTestVelocity.Size2D(), Dodger->IsOutrunning() ? 1 : 0);
}

void ADodgePowerFX::DropOutrunTestIcicle(float LandIn)
{
	ADodgeCharacter* Dodger = Player.Get();
	if (!Dodger)
	{
		return;
	}
	// Right where he will be when it lands (running on at the speed measured last frame).
	FVector Target = Dodger->GetActorLocation() + OutrunTestVelocity * LandIn;
	Target.Z = DodgeArena::FloorTopZ;
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (ADodgeIcicle* Icicle = GetWorld()->SpawnActor<ADodgeIcicle>(ADodgeIcicle::StaticClass(), Target, FRotator::ZeroRotator, Params))
	{
		Icicle->Setup(Target, LandIn);
	}
	UE_LOG(LogTemp, Display, TEXT("DodgeOutrunTest: dropped an icicle on him, landing in %.1f s (moving %.0f cm/s)"), LandIn, OutrunTestVelocity.Size2D());
}

void ADodgePowerFX::RunOutrunTest(float RealDeltaSeconds)
{
	ADodgeCharacter* Dodger = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	APlayerController* Controller = GetWorld()->GetFirstPlayerController();
	if (!Dodger || !GameMode || !Controller)
	{
		return;
	}
	ShowcaseClock += RealDeltaSeconds;
	const float WorldDelta = GetWorld()->GetDeltaSeconds();
	if (WorldDelta > 0.f && !OutrunTestLast.IsZero())
	{
		OutrunTestVelocity = (Dodger->GetActorLocation() - OutrunTestLast) / WorldDelta;
	}
	OutrunTestLast = Dodger->GetActorLocation();
	for (int32 Index = PendingShots.Num() - 1; Index >= 0; --Index)
	{
		if (ShowcaseClock >= PendingShots[Index])
		{
			TakeShowcaseShot(Controller);
			PendingShots.RemoveAt(Index);
		}
	}
	// He runs across the arena (+Y) from 1.0 s to 2.7 s, then stands still.
	if (ShowcaseClock >= 1.f && ShowcaseClock < 2.7f)
	{
		Dodger->AddMovementInput(FVector(0.f, 1.f, 0.f), 1.f);
	}
	auto Report = [this](bool bOk, const FString& What)
	{
		UE_LOG(LogTemp, Display, TEXT("DodgeOutrunTest: %s: %s"), bOk ? TEXT("ok  ") : TEXT("FAIL"), *What);
		bOutrunTestPassed &= bOk;
	};
	switch (OutrunTestStep)
	{
	case 0:
		if (ShowcaseClock < 0.5f)
		{
			return;
		}
		GameMode->SetTitleShownForShowcase(false);
		Dodger->SetGodMode(false);
		Dodger->SetActorLocation(FVector(0.f, -1050.f, Dodger->GetActorLocation().Z));
		Dodger->SetCameraAngle(-30.f, 90.f);
		Dodger->SetCameraDistance(1100.f, false);
		GameMode->SpawnShowcasePickup(EDodgePower::SuperSpeed, FVector(0.f, -1050.f, DodgeArena::FloorTopZ));
		++OutrunTestStep;
		break;
	case 1:
		if (ShowcaseClock < 1.9f)
		{
			return;
		}
		OutrunTestLives = Dodger->GetLives();
		OutrunTestCount = Dodger->GetOutrunCount();
		Report(GameMode->GetSpeedRemaining() > 0.f, FString::Printf(TEXT("Super Speed on (%.1f s left)"), GameMode->GetSpeedRemaining()));
		Report(Dodger->IsOutrunning(), FString::Printf(TEXT("running at %.0f cm/s counts as outrunning"), Dodger->GetVelocity().Size2D()));
		ThrowOutrunTestWeapon(FVector(1.f, 0.f, 0.f), 520.f);
		QueueShots({ 0.3f, 0.36f, 0.42f, 0.5f, 0.62f });
		if (GameMode->GetLevelNumber() == 2)
		{
			DropOutrunTestIcicle(0.6f); // Level 2: an icicle onto him as he runs (lands after the blade has passed).
			QueueShots({ 0.6f, 0.68f });
		}
		++OutrunTestStep;
		break;
	case 2:
		if (ShowcaseClock < 2.9f)
		{
			return;
		}
		{
			const int32 Want = GameMode->GetLevelNumber() == 2 ? 2 : 1;
			Report(Dodger->GetOutrunCount() == OutrunTestCount + Want, FString::Printf(TEXT("moving: the %s went through the afterimage (%d through)"),
				Want == 2 ? TEXT("blade and the icicle") : TEXT("blade"), Dodger->GetOutrunCount() - OutrunTestCount));
		}
		Report(Dodger->GetLives() == OutrunTestLives && Dodger->GetCurrentMove() != EDodgeMove::Stagger,
			FString::Printf(TEXT("moving: no life lost, no stagger (lives %d -> %d)"), OutrunTestLives, Dodger->GetLives()));
		{
			const FDodgeScoreEvent* Last = nullptr;
			for (const FDodgeScoreEvent& Event : GameMode->GetScoreKeeper()->GetEvents())
			{
				if (Event.Title == TEXT("TOO FAST"))
				{
					Last = &Event;
				}
			}
			Report(Last && Last->Points == UDodgeScoreKeeper::OutrunPoints, FString::Printf(TEXT("moving: scored TOO FAST (+%d)"), Last ? Last->Points : 0));
		}
		++OutrunTestStep;
		break;
	case 3:
		if (ShowcaseClock < 3.9f)
		{
			return;
		}
		OutrunTestLives = Dodger->GetLives();
		OutrunTestCount = Dodger->GetOutrunCount();
		Report(GameMode->GetSpeedRemaining() > 1.f, FString::Printf(TEXT("still sped up (%.1f s left)"), GameMode->GetSpeedRemaining()));
		Report(!Dodger->IsOutrunning() && Dodger->GetVelocity().Size2D() < 60.f,
			FString::Printf(TEXT("standing still (%.0f cm/s): not outrunning"), Dodger->GetVelocity().Size2D()));
		ThrowOutrunTestWeapon(FVector(1.f, 0.f, 0.f), 520.f);
		QueueShots({ 0.32f, 0.4f, 0.55f });
		++OutrunTestStep;
		break;
	case 4:
		if (ShowcaseClock < 4.9f)
		{
			return;
		}
		Report(Dodger->GetOutrunCount() == OutrunTestCount, TEXT("standing: nothing went through an afterimage"));
		Report(Dodger->GetLives() == OutrunTestLives - 1, FString::Printf(TEXT("standing: the blade hit (lives %d -> %d)"), OutrunTestLives, Dodger->GetLives()));
		++OutrunTestStep;
		if (GameMode->GetLevelNumber() != 2)
		{
			OutrunTestStep = 7; // Level 1 has no icicles.
		}
		break;
	case 5:
		// Level 2: once the hit's grace has passed, an icicle onto him standing still. It must hit.
		if (ShowcaseClock < 6.0f)
		{
			return;
		}
		OutrunTestLives = Dodger->GetLives();
		OutrunTestCount = Dodger->GetOutrunCount();
		Report(!Dodger->IsOutrunning() && !Dodger->IsInvulnerable(), TEXT("standing again, no grace left: not outrunning"));
		DropOutrunTestIcicle(0.6f);
		QueueShots({ 0.58f, 0.66f });
		++OutrunTestStep;
		break;
	case 6:
		if (ShowcaseClock < 7.1f)
		{
			return;
		}
		Report(Dodger->GetOutrunCount() == OutrunTestCount, TEXT("standing: the icicle did not go through an afterimage"));
		Report(Dodger->GetLives() == OutrunTestLives - 1, FString::Printf(TEXT("standing: the icicle hit (lives %d -> %d)"), OutrunTestLives, Dodger->GetLives()));
		++OutrunTestStep;
		break;
	case 7:
		UE_LOG(LogTemp, Display, TEXT("DodgeOutrunTest: %s"), bOutrunTestPassed ? TEXT("PASS") : TEXT("FAIL"));
		QuitAt = ShowcaseClock + 0.7f;
		++OutrunTestStep;
		break;
	case 8:
		if (ShowcaseClock >= QuitAt)
		{
			Controller->ConsoleCommand(TEXT("quit"));
			++OutrunTestStep;
		}
		break;
	default:
		break;
	}
}
