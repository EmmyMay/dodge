// The standing dodges (23 Dec 2026): hold L2 (Left Alt or V) and James plants his feet; the stick picks a dodge that
// moves the body out of a blade's way without going anywhere: a boxer's sway, a moonwalk glide, a Matrix lean back,
// a bob and weave, a tuck hop, a low capoeira weave. See EDodgeStand, and the style bonus in DodgeScore.cpp.

#include "DodgeCharacter.h"

#include "DodgeGameMode.h"
#include "DodgeProjectile.h"
#include "Animation/AnimSequenceBase.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogDodgeStand, Log, All);

namespace
{
	/** How fast each stand dodge's clip plays (EDodgeStand order; the hop's is fitted to its leap instead). */
	constexpr float StandRates[] = { 1.6f, 1.6f, 1.6f, 1.6f, 1.7f, 1.3f, 1.f, 1.7f };
	/** How long each is committed (seconds): after this the next stand dodge (or any move) may cut it short. */
	constexpr float StandCommit[] = { 0.22f, 0.22f, 0.f, 0.f, 0.38f, 0.3f, 0.f, 0.4f };
	static_assert(UE_ARRAY_COUNT(StandRates) == static_cast<int32>(EDodgeStand::Count), "One rate per EDodgeStand");
	static_assert(UE_ARRAY_COUNT(StandCommit) == static_cast<int32>(EDodgeStand::Count), "One commit per EDodgeStand");

	/**
	 * The clips' hips drift (import report, cm in mesh space: X the body's left, Y forward): the body is carried this
	 * far so the feet stay planted. The bob and weave steps in and to his right; the low weave settles a little.
	 */
	const FVector2D DuckDrift(-18.f, 32.f);
	const FVector2D WeaveDrift(13.f, 5.f);

	/** The moonwalk glide: speed (cm/s; the clip's backward stride is 93 cm a loop at rate 1), and how far it goes. */
	constexpr float GlideSpeed = 160.f;
	constexpr float GlideStrideAtRate1 = 93.f / 1.03f;
	constexpr float GlideMinTravel = 60.f;
	constexpr float GlideMaxTravel = 120.f;
	/** A full glide (the auto-pick's, against the fuma, whose blade is 1.6 m across) goes a little further. */
	constexpr float GlideFullTravel = 140.f;
	/** Held this long (the stick to one side), a sway becomes a glide. */
	constexpr float StandGlideHoldSeconds = 0.25f;
	/** How fast he turns side-on for the glide, back again after it, and to face a blade (degrees a second). */
	constexpr float StandTurnRate = 900.f;
	constexpr float GlideReturnRate = 540.f;
	/** The tuck hop: its upward speed (gravity 1568: about 70 cm up, 0.6 s in the air). */
	constexpr float HopJumpZ = 470.f;
	/** A stand dodge asked for while the last is committed waits this long for it (game seconds). */
	constexpr double StandBufferSeconds = 0.25;
	/** A stand dodge that ended this long ago still counts as one for a weapon scored now. */
	constexpr double StandRecentSeconds = 0.3;
	/** The auto-pick turns to face a blade if it comes from within this angle of his front; otherwise it reads it as is. */
	constexpr float FaceBladeMaxDegrees = 120.f;

	bool IsGlide(EDodgeStand Kind) { return Kind == EDodgeStand::GlideLeft || Kind == EDodgeStand::GlideRight; }
	bool IsSway(EDodgeStand Kind) { return Kind == EDodgeStand::SwayLeft || Kind == EDodgeStand::SwayRight; }
	FVector YawToForward(float Yaw) { return FRotator(0.f, Yaw, 0.f).Vector(); }
	/** A clip's drift (mesh space: X the body's LEFT, Y forward) as a world offset for a body facing Forward. */
	FVector StandDriftToWorld(const FVector& Forward, const FVector2D& Drift)
	{
		const FVector Ahead = Forward.GetSafeNormal2D();
		const FVector Right = FVector::CrossProduct(FVector::UpVector, Ahead);
		return -Right * Drift.X + Ahead * Drift.Y;
	}
}

const TCHAR* ADodgeCharacter::GetStandName(EDodgeStand Kind)
{
	switch (Kind)
	{
	case EDodgeStand::SwayLeft:
	case EDodgeStand::SwayRight:  return TEXT("SWAY");
	case EDodgeStand::GlideLeft:
	case EDodgeStand::GlideRight: return TEXT("MOONWALK");
	case EDodgeStand::LeanBack:   return TEXT("MATRIX LEAN");
	case EDodgeStand::Duck:       return TEXT("BOB AND WEAVE");
	case EDodgeStand::Hop:        return TEXT("TUCK HOP");
	case EDodgeStand::LowWeave:   return TEXT("LOW WEAVE");
	default:                      return TEXT("STAND DODGE");
	}
}

void ADodgeCharacter::HoldStandMode()
{
	StandModeFrame = GFrameCounter;
}

bool ADodgeCharacter::IsInStandMode() const
{
	// Called by the controller each frame the button is held; a frame's grace for the order things tick in.
	return !bDead && StandModeFrame != 0 && GFrameCounter - StandModeFrame <= 1;
}

float ADodgeCharacter::GetStandTravel() const
{
	return IsStandDodging() ? (GetFeetLocation() - StandStartFeet).Size2D() / StandTravelScale : LastStandTravel;
}

bool ADodgeCharacter::GetRecentStand(EDodgeStand& OutKind, float& OutTravel) const
{
	if (IsStandDodging())
	{
		OutKind = CurrentStand;
		OutTravel = GetStandTravel();
		return true;
	}
	if (GetWorld() && GetWorld()->GetTimeSeconds() - LastStandEndTime <= StandRecentSeconds)
	{
		OutKind = LastStandKind;
		OutTravel = LastStandTravel;
		return true;
	}
	return false;
}

float ADodgeCharacter::GetStandCommitSeconds() const
{
	if (!IsStandDodging())
	{
		return -1.f;
	}
	if (CurrentStand == EDodgeStand::Hop)
	{
		return -1.f; // In the air until it lands (Landed ends it).
	}
	if (IsGlide(CurrentStand))
	{
		return GlideMinTravel / GlideSpeed;
	}
	return StandCommit[static_cast<int32>(CurrentStand)];
}

EDodgeStand ADodgeCharacter::StandDodgeForPush(const FVector& Push, bool bHeld) const
{
	// Against the way he faces (after a glide: the way he faced before it, which he is turning back to).
	const FVector Forward = YawToForward(bGlideReturn ? GlideReturnYaw : GetActorRotation().Yaw);
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
	const FVector Along = Push.GetSafeNormal2D();
	const float Ahead = FVector::DotProduct(Along, Forward);
	const float Side = FVector::DotProduct(Along, Right);
	if (FMath::Abs(Side) >= FMath::Abs(Ahead) * 0.8f)
	{
		return Side > 0.f ? (bHeld ? EDodgeStand::GlideRight : EDodgeStand::SwayRight)
			: (bHeld ? EDodgeStand::GlideLeft : EDodgeStand::SwayLeft);
	}
	return Ahead < 0.f ? EDodgeStand::LeanBack : EDodgeStand::Duck;
}

EDodgeStand ADodgeCharacter::PickStandDodge(const FVector& Body, const FVector& Forward, float FloorZ, const FVector& WeaponLocation,
	const FVector& WeaponVelocity, float WeaponRadius)
{
	const FVector Ahead = Forward.GetSafeNormal2D();
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Ahead);
	// Where its line comes nearest him (they fly flat), how high that is, and to which side of him.
	FVector Passes = WeaponLocation;
	const float Speed2 = WeaponVelocity.SizeSquared2D();
	if (Speed2 > 1.f)
	{
		const float Seconds = FVector::DotProduct(Body - WeaponLocation, WeaponVelocity * FVector(1.f, 1.f, 0.f)) / Speed2;
		Passes = WeaponLocation + WeaponVelocity * FMath::Max(0.f, Seconds);
	}
	const float Height = Passes.Z - FloorZ;
	const float Side = FVector::DotProduct(Passes - Body, Right);
	const bool bFromAhead = FVector::DotProduct(-WeaponVelocity.GetSafeNormal2D(), Ahead) > 0.f;
	if (WeaponRadius >= 60.f)
	{
		// The fuma is too big to slip: glide out of its way, to the side it will not pass.
		return Side > 0.f ? EDodgeStand::GlideLeft : EDodgeStand::GlideRight;
	}
	if (Height < 60.f)
	{
		return EDodgeStand::Hop; // The skimmer, along the floor.
	}
	if (Height >= 135.f)
	{
		// The kunai at head height: lean back under one he faces, duck one from behind.
		return bFromAhead ? EDodgeStand::LeanBack : EDodgeStand::Duck;
	}
	// Chest height: sway to the side it will not pass, or (straight at him) weave right down and out of its way.
	if (Side > 40.f)
	{
		return EDodgeStand::SwayLeft;
	}
	if (Side < -25.f)
	{
		return EDodgeStand::SwayRight;
	}
	return EDodgeStand::LowWeave;
}

bool ADodgeCharacter::RunStandSelfTest()
{
	bool bAllPassed = true;
	auto Check = [&bAllPassed](bool bOk, const TCHAR* What)
	{
		UE_LOG(LogDodgeStand, Display, TEXT("DodgeStand: selftest %s: %s"), bOk ? TEXT("ok  ") : TEXT("FAIL"), What);
		bAllPassed &= bOk;
	};
	// He stands at the origin facing +X, feet on the floor at 0; each weapon starts 10 m off and flies at 2,000 cm/s.
	const FVector Body(0.f, 0.f, 96.f);
	const FVector Forward(1.f, 0.f, 0.f);
	auto Pick = [&](const FVector& From, float Height, float Offset, float Radius)
	{
		const FVector Start = From * 1000.f + FVector(0.f, 0.f, Height);
		const FVector Side = FVector(0.f, Offset, 0.f); // + passes on his right.
		const FVector Velocity = (FVector(0.f, 0.f, Height) + Side - Start).GetSafeNormal2D() * 2000.f;
		return PickStandDodge(Body, Forward, 0.f, Start, Velocity, Radius);
	};
	const FVector Ahead(1.f, 0.f, 0.f);
	const FVector Behind(-1.f, 0.f, 0.f);
	Check(Pick(Ahead, 30.f, 0.f, 26.f) == EDodgeStand::Hop, TEXT("skimmer along the floor: tuck hop"));
	Check(Pick(Ahead, 150.f, 0.f, 16.f) == EDodgeStand::LeanBack, TEXT("kunai at the head from ahead: lean back"));
	Check(Pick(Behind, 150.f, 0.f, 16.f) == EDodgeStand::Duck, TEXT("kunai at the head from behind: duck"));
	Check(Pick(Ahead, 120.f, 0.f, 22.f) == EDodgeStand::LowWeave, TEXT("shuriken straight at the chest: low weave"));
	Check(Pick(Ahead, 120.f, 60.f, 22.f) == EDodgeStand::SwayLeft, TEXT("shuriken passing on his right: sway left"));
	Check(Pick(Ahead, 120.f, -50.f, 22.f) == EDodgeStand::SwayRight, TEXT("shuriken passing on his left: sway right"));
	Check(Pick(Ahead, 95.f, -10.f, 80.f) == EDodgeStand::GlideRight, TEXT("fuma a little to his left: glide right"));
	Check(Pick(Ahead, 95.f, 10.f, 80.f) == EDodgeStand::GlideLeft, TEXT("fuma a little to his right: glide left"));
	return bAllPassed;
}

bool ADodgeCharacter::TryStandDodgeAuto()
{
	if (bDead || GetCharacterMovement()->IsFalling())
	{
		return false;
	}
	// The weapon that will reach him first, of those coming at him and near enough his line to matter.
	const FVector Body = GetActorLocation();
	const AActor* Threat = nullptr;
	float Soonest = 2.f;
	for (const FWatchedWeapon& Watched : WatchedWeapons)
	{
		const ADodgeProjectile* Weapon = Cast<ADodgeProjectile>(Watched.Weapon.Get());
		if (!Weapon || Watched.bDone)
		{
			continue;
		}
		const FVector Velocity = Weapon->GetVelocity();
		const FVector ToMe = Body - Weapon->GetActorLocation();
		const float Speed2 = Velocity.SizeSquared2D();
		const float Along = FVector::DotProduct(ToMe * FVector(1.f, 1.f, 0.f), Velocity * FVector(1.f, 1.f, 0.f));
		if (Speed2 < 100.f || Along <= 0.f)
		{
			continue;
		}
		const float Seconds = Along / Speed2;
		const FVector Passes = Weapon->GetActorLocation() + Velocity * Seconds;
		const float Miss = (Passes - Body).Size2D();
		if (Seconds < Soonest && Miss < ADodgeProjectile::GetRadius(Weapon->GetType()) + 70.f)
		{
			Soonest = Seconds;
			Threat = Weapon;
		}
	}
	if (!Threat)
	{
		return false; // Nothing coming: he just plants his feet.
	}
	const ADodgeProjectile* Weapon = Cast<ADodgeProjectile>(Threat);
	const FVector Velocity = Weapon->GetVelocity();
	// Read it facing the blade when it comes from in front or the side (he turns to it as he dodges); from behind,
	// read it as he stands.
	const float FaceYaw = (-Velocity).GetSafeNormal2D().Rotation().Yaw;
	const float Turn = FMath::Abs(FMath::FindDeltaAngleDegrees(GetActorRotation().Yaw, FaceYaw));
	const bool bFace = Turn <= FaceBladeMaxDegrees;
	const float FrameYaw = bFace ? FaceYaw : GetActorRotation().Yaw;
	const float FloorZ = Body.Z - GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const EDodgeStand Kind = PickStandDodge(Body, YawToForward(FrameYaw), FloorZ, Weapon->GetActorLocation(), Velocity,
		ADodgeProjectile::GetRadius(Weapon->GetType()));
	UE_LOG(LogDodgeStand, Display, TEXT("Dodge: stand auto-pick %s for a weapon %.2f s out, %.0f cm up"), GetStandName(Kind),
		Soonest, Weapon->GetActorLocation().Z - FloorZ);
	if (Kind != EDodgeStand::Hop && bFace && ReleaseLightMove() && !IsPerformingMove())
	{
		StandTurnYaw = FrameYaw;
		bStandTurn = true;
		bGlideReturn = false;
	}
	const bool bStarted = TryStandDodge(Kind, true);
	bLastStandAuto = bStarted; // Practice's READ THE BLADE drill.
	return bStarted;
}

bool ADodgeCharacter::TryStandDodge(EDodgeStand Kind, bool bFullGlide)
{
	if (bDead || static_cast<int32>(Kind) >= static_cast<int32>(EDodgeStand::Count))
	{
		return false;
	}
	bGlideFull = bFullGlide;
	bLastStandAuto = false; // TryStandDodgeAuto sets it again after this, when it was the auto-pick.
	if (StartStand(Kind))
	{
		bPendingStand = false;
		return true;
	}
	// Still committed to a light move on the floor: it follows as soon as it may.
	const bool bLight = CurrentMove == EDodgeMove::Stand || CurrentMove == EDodgeMove::Slip || CurrentMove == EDodgeMove::Landing;
	if (bLight && !GetCharacterMovement()->IsFalling())
	{
		PendingStand = Kind;
		bPendingStand = true;
		bPendingFullGlide = bFullGlide;
		PendingStandTime = GetWorld()->GetTimeSeconds();
	}
	return false;
}

void ADodgeCharacter::SteerGlide(bool bHeld)
{
	bGlideHeld = bHeld;
}

bool ADodgeCharacter::StartStand(EDodgeStand Kind)
{
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	if (bDead || Movement->IsFalling() || !ReleaseLightMove() || IsPerformingMove())
	{
		return false;
	}
	const int32 Index = static_cast<int32>(Kind);
	UAnimSequenceBase* Clip = StandAnimations.IsValidIndex(Index) ? StandAnimations[Index].Get() : nullptr;
	if (!Clip || Clip->GetPlayLength() <= 0.f)
	{
		return false;
	}

	// The frame it is done in: the way he faced before a glide he is turning back from, a blade the auto-pick turned
	// him to, or simply the way he faces.
	float FrameYaw = GetActorRotation().Yaw;
	if (bGlideReturn)
	{
		FrameYaw = GlideReturnYaw;
	}
	else if (bStandTurn)
	{
		FrameYaw = StandTurnYaw;
	}
	bGlideReturn = false;
	const FVector Forward = YawToForward(FrameYaw);
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
	bStandTurn = FMath::Abs(FMath::FindDeltaAngleDegrees(GetActorRotation().Yaw, FrameYaw)) > 1.f;
	StandTurnYaw = FrameYaw;

	CurrentStand = Kind;
	MoveAnimationOverride = nullptr;
	StandStartFeet = GetFeetLocation();
	// On level 2's ice (and snow) the glide carries a little farther; its score counts the plain distance.
	StandTravelScale = IsGlide(Kind) ? FMath::Max(GetFooting().GlideTravel, 1.f) : 1.f;
	StandClipRate = StandRates[Index];
	StandClipLoops = 1;
	float Duration = Clip->GetPlayLength() / StandClipRate;
	FVector Travel = FVector::ZeroVector;
	float WhooshVolume = 0.4f;
	float WhooshPitch = 1.3f;
	Movement->Velocity *= FVector(0.1f, 0.1f, 1.f);

	switch (Kind)
	{
	case EDodgeStand::GlideLeft:
	case EDodgeStand::GlideRight:
	{
		// Side-on and gliding backwards, the way asked; he turns back to the frame once it ends.
		GlideDirection = Kind == EDodgeStand::GlideLeft ? -Right : Right;
		GlideReturnYaw = FrameYaw;
		StandTurnYaw = (-GlideDirection).Rotation().Yaw;
		bStandTurn = true;
		GlideTravelled = 0.f;
		GlideScuffAt = 0.f;
		bGlideHeld = true;
		StandClipRate = GlideSpeed / GlideStrideAtRate1;
		StandClipLoops = 4;
		Duration = GlideFullTravel / GlideSpeed + 0.15f;
		WhooshVolume = 0.25f;
		WhooshPitch = 0.85f;
		break;
	}
	case EDodgeStand::LeanBack:
		WhooshVolume = 0.5f;
		WhooshPitch = 0.9f;
		break;
	case EDodgeStand::Duck:
		Travel = StandDriftToWorld(Forward, DuckDrift);
		WhooshPitch = 1.1f;
		break;
	case EDodgeStand::LowWeave:
		Travel = StandDriftToWorld(Forward, WeaveDrift);
		WhooshVolume = 0.5f;
		WhooshPitch = 1.f;
		break;
	case EDodgeStand::Hop:
		// Straight up off the spot (StartMove fits the clip to the leap; Landed ends it).
		bAirFlipUsed = false;
		LaunchCharacter(FVector(0.f, 0.f, HopJumpZ), true, true);
		WhooshVolume = 0.35f;
		WhooshPitch = 1.2f;
		break;
	default:
		break;
	}
	StartMove(EDodgeMove::Stand, Duration, Forward);
	LightMoveTravel = Travel;
	ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Whoosh, WhooshVolume, WhooshPitch);
	if (Kind == EDodgeStand::Hop)
	{
		ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Jump, 0.3f, 1.15f);
	}
	return true;
}

void ADodgeCharacter::UpdateStand(float DeltaSeconds)
{
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	if (Movement->IsFalling())
	{
		return; // The hop: the leap carries it, and the clip keeps in step with it (UpdateMove).
	}
	if (IsGlide(CurrentStand))
	{
		// A steady glide (the clip's stride matches it, so the feet slide as a moonwalk's should, and no more).
		const float Speed = GlideSpeed * FMath::Min(1.f, MoveElapsed / 0.08f);
		Movement->MaxWalkSpeed = GlideSpeed;
		Movement->Velocity = GlideDirection * Speed + FVector(0.f, 0.f, Movement->Velocity.Z);
		AddMovementInput(GlideDirection, 1.f);
		GlideTravelled = (GetFeetLocation() - StandStartFeet).Size2D();
		if (GlideTravelled >= GlideScuffAt)
		{
			// A soft scuff of the soles each half stride.
			ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Slide, 0.12f, 1.6f);
			GlideScuffAt += 46.f;
		}
		const bool bLetGo = !bGlideFull && (!bGlideHeld || !IsInStandMode());
		const bool bBlocked = MoveElapsed > 0.25f && GetVelocity().Size2D() < GlideSpeed * 0.3f;
		if (GlideTravelled >= (bGlideFull ? GlideFullTravel : GlideMaxTravel) * StandTravelScale || (GlideTravelled >= GlideMinTravel && bLetGo)
			|| bBlocked)
		{
			EndMove(0.2f);
		}
		return;
	}
	// The sway held to one side: it turns into the glide that way.
	if (IsSway(CurrentStand) && bGlideHeld && IsInStandMode() && MoveElapsed >= StandGlideHoldSeconds && !bPendingStand)
	{
		PendingStand = CurrentStand == EDodgeStand::SwayLeft ? EDodgeStand::GlideLeft : EDodgeStand::GlideRight;
		bPendingStand = true;
		bPendingFullGlide = false;
		PendingStandTime = GetWorld()->GetTimeSeconds();
	}
	// On the spot, carried as the clip's hips drift so the feet stay planted.
	Movement->MaxWalkSpeed = LightMoveTravel.Size2D() / FMath::Max(MoveDuration, 0.05f);
	if (!LightMoveTravel.IsNearlyZero())
	{
		AddMovementInput(LightMoveTravel.GetSafeNormal2D(), 1.f);
	}
}

void ADodgeCharacter::OnStandEnded()
{
	LastStandKind = CurrentStand;
	LastStandTravel = (GetFeetLocation() - StandStartFeet).Size2D() / StandTravelScale;
	LastStandEndTime = GetWorld()->GetTimeSeconds();
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->MaxAcceleration = DefaultMaxAcceleration;
	Movement->MaxWalkSpeed = DefaultMaxWalkSpeed;
	if (IsGlide(CurrentStand))
	{
		// Stop dead (the glide's own push this frame too, or he would swing round to face it), then turn back to the
		// way he faced (TickStand).
		ConsumeMovementInputVector();
		Movement->Velocity *= FVector(0.f, 0.f, 1.f);
		bGlideReturn = true;
		GlideReturnStartTime = GetWorld()->GetTimeSeconds();
	}
	bStandTurn = false;
}

void ADodgeCharacter::TickStand(float DeltaSeconds)
{
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	const bool bStand = IsInStandMode();
	if (bStand && !bWasInStandMode && !Movement->IsFalling() && !IsSelfPropelled())
	{
		// Planting: the run stops dead (a stride's worth of slide, no more).
		Movement->Velocity *= FVector(0.2f, 0.2f, 1.f);
	}
	bWasInStandMode = bStand;

	// Turning: side-on into the glide, or to face the blade the auto-pick read.
	if (IsStandDodging() && bStandTurn)
	{
		const float Yaw = FMath::FixedTurn(GetActorRotation().Yaw, StandTurnYaw, StandTurnRate * DeltaSeconds);
		SetActorRotation(FRotator(0.f, Yaw, 0.f));
		bStandTurn = FMath::Abs(FMath::FindDeltaAngleDegrees(Yaw, StandTurnYaw)) > 0.5f;
	}
	// After the glide: back to the way he faced, unless he moves off or starts something else.
	if (bGlideReturn && !IsPerformingMove())
	{
		const bool bSteered = !Movement->GetCurrentAcceleration().IsNearlyZero() && !bStand
			&& GetWorld()->GetTimeSeconds() - GlideReturnStartTime > 0.1;
		if (Movement->IsFalling() || GetVelocity().Size2D() > 150.f || bSteered)
		{
			bGlideReturn = false;
		}
		else
		{
			const float Yaw = FMath::FixedTurn(GetActorRotation().Yaw, GlideReturnYaw, GlideReturnRate * DeltaSeconds);
			SetActorRotation(FRotator(0.f, Yaw, 0.f));
			bGlideReturn = FMath::Abs(FMath::FindDeltaAngleDegrees(Yaw, GlideReturnYaw)) > 0.5f;
		}
		// The turn is his own, not the way he is moving.
		Movement->bOrientRotationToMovement = !bGlideReturn;
	}

	// The dodge asked for while the last was committed.
	if (bPendingStand)
	{
		if (GetWorld()->GetTimeSeconds() - PendingStandTime > StandBufferSeconds || bDead)
		{
			bPendingStand = false;
		}
		else
		{
			const bool bFull = bPendingFullGlide;
			const EDodgeStand Kind = PendingStand;
			bGlideFull = bFull;
			if (StartStand(Kind))
			{
				bPendingStand = false;
			}
		}
	}
	// The controller says each frame whether the stick still holds the glide (or the sway that may become one).
	bGlideHeld = false;
}
