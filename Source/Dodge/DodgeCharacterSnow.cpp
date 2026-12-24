// Snow and ice underfoot (23 Dec 2026): on level 2 the floor changes how James moves, and the Ice Skates power-up puts
// him on blades. The numbers are all in DodgeSurface.h/.cpp (FDodgeFooting); this file gives them to the character
// movement each frame and throws up the snow. Level 1 without the skates returns at the top of UpdateFooting and is
// exactly as it was.

#include "DodgeCharacter.h"

#include "DodgeFX.h"
#include "DodgeGameMode.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"

namespace
{
	/** A skid: slowing from above this speed (cm/s) with the stick let go or pulled back throws up snow... */
	constexpr float SkidMinSpeed = 220.f;
	/** ...and from above this it crunches as it starts. */
	constexpr float SkidSoundSpeed = 520.f;
	constexpr float SkidSprayEvery = 0.05f;
	constexpr double SkidSoundGap = 0.45;
	/** The skates: a hard carve (sideways pull, cm/s^2) at speed sprays chips off the blades and hisses. */
	constexpr float CarveMinPull = 900.f;
	constexpr float CarveMinSpeed = 600.f;
	constexpr double CarveSoundGap = 0.7;
	/** On the skates his running stride plays this much slower: long pushes and glides instead of a sprint. */
	constexpr float SkateStrideRate = 0.62f;
	/** The skates' rhythm: a push of the run stride, then a glide held in his side-on stance, from this speed up. */
	constexpr float GlideMinSpeed = 700.f;
	constexpr float GlidePushSeconds = 0.5f;
	constexpr float GlideHoldSeconds = 0.75f;
	/** Planting (the stand button) from above this speed on the skates or the snow: a hockey stop. */
	constexpr float HockeyStopSpeed = 380.f;
}

void ADodgeCharacter::UpdateFooting(float DeltaSeconds)
{
	const ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	const int32 Level = GameMode ? GameMode->GetLevelNumber() : 1;
	const float SpeedRun = GameMode ? GameMode->GetSpeedRunScale() : 1.f;
	const float SkatesBlend = GameMode ? GameMode->GetSkatesBlend() : 0.f;
	const bool bStand = IsInStandMode() || IsStandDodging();
	bSkating = SkatesBlend > 0.f && !bStand && !bDead;
	UCharacterMovementComponent* Movement = GetCharacterMovement();

	if (Level != 2 && !bSkating && !bFootingApplied)
	{
		// Level 1: the character's own movement. Super Speed's faster run, as before: the moves set their own speeds,
		// and EndMove puts the default back, so it is applied again here each frame it is on.
		IceUnderfoot = 0.f;
		if (!IsPerformingMove() && (SpeedRun > 1.f || bSpeedRunApplied))
		{
			Movement->MaxWalkSpeed = DefaultMaxWalkSpeed * SpeedRun;
			bSpeedRunApplied = SpeedRun > 1.f;
		}
		return;
	}

	const FVector Feet = GetFeetLocation();
	IceUnderfoot = Level == 2 ? DodgeFooting::IceAt(Feet) : 0.f;
	Footing = DodgeFooting::For(Level, Feet, false);
	if (bSkating)
	{
		Footing = FDodgeFooting::Blend(Footing, DodgeFooting::Skates(), SkatesBlend);
	}

	// The floor's footing carries his run, the ground moves and the hard landing (in the air it makes no odds). The
	// moves that place him exactly (slips, stand dodges, staggers, combos, the cartwheel, the floor somersault) and the
	// stand button's planted feet keep the plain footing, so they go just where they always did.
	const bool bFloorMove = !IsPerformingMove() || CurrentMove == EDodgeMove::Roll || CurrentMove == EDodgeMove::Slide
		|| CurrentMove == EDodgeMove::Escape || CurrentMove == EDodgeMove::Landing || Movement->IsFalling();
	const FDodgeFooting& Use = bFloorMove && !bStand ? Footing : DodgeFooting::Wood();
	Movement->GroundFriction = Use.GroundFriction;
	Movement->BrakingDecelerationWalking = Use.BrakingDeceleration;
	Movement->RotationRate = FRotator(0.f, Use.RotationRate, 0.f);
	if (!IsPerformingMove())
	{
		Movement->MaxAcceleration = DefaultMaxAcceleration * Use.AccelerationScale;
		// The skates and Super Speed together are capped (Super Speed alone is as it always was).
		float Run = Use.RunScale * SpeedRun;
		if (Use.RunScale > 1.f)
		{
			Run = FMath::Min(Run, FMath::Max(DodgeFooting::MaxCombinedRunScale, Use.RunScale));
		}
		Movement->MaxWalkSpeed = DefaultMaxWalkSpeed * Run;
		bSpeedRunApplied = Run != 1.f;
	}

	UpdateSkateGlide(DeltaSeconds);
	// The skates' stride: the run cycle slowed, so it reads as long pushes (the glide's held pose plays at its own rate).
	const float StrideRate = bSkating && !IsPerformingMove() && !Movement->IsFalling() && Ambient != EAmbient::Glide
		? FMath::Lerp(1.f, SkateStrideRate, SkatesBlend) : 1.f;
	if (GetMesh()->GlobalAnimRateScale != StrideRate)
	{
		GetMesh()->GlobalAnimRateScale = StrideRate;
	}
	// Off level 2 (the skates ended on level 1): everything is back as it was, and stays untouched from now on.
	bFootingApplied = Level == 2 || bSkating;
	if (!bFootingApplied)
	{
		Footing = DodgeFooting::Wood();
	}
}

void ADodgeCharacter::UpdateSkateGlide(float DeltaSeconds)
{
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	const float Speed = GetVelocity().Size2D();
	const bool bCanGlide = bSkating && StanceAnimation && !IsPerformingMove() && !Movement->IsFalling() && !bVictoryCamera
		&& Speed > GlideMinSpeed && (Ambient == EAmbient::None || Ambient == EAmbient::Glide);
	if (!bCanGlide)
	{
		SkateGlideClock = 0.f;
		if (Ambient == EAmbient::Glide)
		{
			StopAmbient(0.2f);
		}
		return;
	}
	// Push, then glide; the clock starts on a push, so from a standstill he strides up to speed first.
	SkateGlideClock = FMath::Fmod(SkateGlideClock + DeltaSeconds, GlidePushSeconds + GlideHoldSeconds);
	const bool bGlide = SkateGlideClock > GlidePushSeconds;
	if (bGlide && Ambient != EAmbient::Glide)
	{
		// The stance clip from its settled middle, slowed nearly to a hold: knees bent, side-on, weight over the blades.
		PlayAmbient(EAmbient::Glide, StanceAnimation, 0.35f, 1.2f, 0.22f, 0.25f, 5000);
	}
	else if (!bGlide && Ambient == EAmbient::Glide)
	{
		StopAmbient(0.25f);
	}
}

float ADodgeCharacter::GetGroundMoveScale(float T, float StartSpeed, float EndSpeed) const
{
	return DodgeFooting::GroundMoveSpeedScale(Footing, MoveTimeScale, T, StartSpeed, EndSpeed);
}

float ADodgeCharacter::GetGroundMoveTimeScale() const
{
	return IsInStandMode() ? 1.f : Footing.GroundMoveTime;
}

void ADodgeCharacter::SnowSpray(const FVector& Where, const FVector& Direction, float Strength)
{
	const float Chips = bSkating ? 0.7f : IceUnderfoot;
	DodgeFX::SnowSpray(this, Where, Direction, Strength * FMath::Max(Footing.Spray, 0.3f), Chips);
}

void ADodgeCharacter::UpdateSnowSpray(float DeltaSeconds)
{
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	const FVector Velocity = GetVelocity() * FVector(1.f, 1.f, 0.f);
	const float Speed = Velocity.Size();
	const float LastSpeed = LastVelocity.Size2D();
	const bool bStand = IsInStandMode();
	if (Footing.Spray <= 0.f || bDead || Movement->IsFalling())
	{
		bSkidding = false;
		bStandStopSprayed = bStand;
		return;
	}
	const FVector Feet = GetFeetLocation();
	const UWorld* World = GetWorld();
	const double Now = World->GetTimeSeconds();

	// The stand button at speed: a hockey stop, a wall of snow (ice chips on the skates) thrown ahead.
	if (bStand && !bStandStopSprayed && LastSpeed > HockeyStopSpeed)
	{
		const FVector Ahead = LastVelocity.GetSafeNormal2D();
		SnowSpray(Feet + Ahead * 25.f, Ahead + GetActorRightVector() * 0.4f, FMath::Clamp(LastSpeed / 700.f, 0.6f, 1.5f));
		const ADodgeGameMode* GameMode = World->GetAuthGameMode<ADodgeGameMode>();
		const bool bOnSkates = GameMode && GameMode->GetSkatesBlend() > 0.f;
		ADodgeGameMode::PlayDodgeSound(this, bOnSkates || IceUnderfoot > 0.5f ? EDodgeSound::SkateCarve : EDodgeSound::SnowSkid, 0.55f,
			FMath::FRandRange(0.95f, 1.08f));
		LastSkidSoundTime = Now;
	}
	bStandStopSprayed = bStand;

	// Slides and rolls plough a spray up ahead of them.
	if (CurrentMove == EDodgeMove::Slide || CurrentMove == EDodgeMove::Roll)
	{
		SkidSprayRemaining -= DeltaSeconds;
		if (SkidSprayRemaining <= 0.f && Speed > 200.f)
		{
			SkidSprayRemaining = CurrentMove == EDodgeMove::Slide ? 0.07f : 0.1f;
			SnowSpray(Feet + MoveDirection * (CurrentMove == EDodgeMove::Slide ? 45.f : 20.f), MoveDirection,
				FMath::Clamp(Speed / 1200.f, 0.35f, 1.f) * (CurrentMove == EDodgeMove::Slide ? 1.f : 0.6f));
		}
		bSkidding = false;
		return;
	}
	if (IsPerformingMove() && CurrentMove != EDodgeMove::Landing && CurrentMove != EDodgeMove::Escape)
	{
		bSkidding = false;
		return;
	}

	// A skid: slowing hard from a run with the stick let go or pulled back.
	const FVector Input = Movement->GetCurrentAcceleration() * FVector(1.f, 1.f, 0.f);
	const bool bBraking = Input.IsNearlyZero() || FVector::DotProduct(Input.GetSafeNormal(), Velocity.GetSafeNormal()) < -0.3f;
	const bool bSkidNow = bBraking && Speed > SkidMinSpeed && Speed < LastSpeed - 1.f && !bStand;
	if (bSkidNow)
	{
		const FVector Ahead = Velocity.GetSafeNormal();
		if (!bSkidding && LastSpeed > SkidSoundSpeed && Now - LastSkidSoundTime > SkidSoundGap)
		{
			LastSkidSoundTime = Now;
			ADodgeGameMode::PlayDodgeSound(this, bSkating ? EDodgeSound::SkateCarve : EDodgeSound::SnowSkid,
				FMath::GetMappedRangeValueClamped(FVector2D(SkidSoundSpeed, 1100.f), FVector2D(0.3f, 0.55f), LastSpeed),
				FMath::FRandRange(0.95f, 1.1f));
			SnowSpray(Feet + Ahead * 25.f, Ahead, FMath::Clamp(Speed / 600.f, 0.7f, 1.5f));
			SkidSprayRemaining = SkidSprayEvery;
		}
		SkidSprayRemaining -= DeltaSeconds;
		if (SkidSprayRemaining <= 0.f)
		{
			SkidSprayRemaining = SkidSprayEvery;
			SnowSpray(Feet + Ahead * 20.f, Ahead, FMath::Clamp(Speed / 700.f, 0.35f, 1.f));
		}
	}
	bSkidding = bSkidNow;

	// The skates: a hard carve at speed throws chips off the outside of the blades, with a hiss.
	if (bSkating && !bSkidNow && Speed > CarveMinSpeed && DeltaSeconds > 0.f)
	{
		const FVector Pull = (Velocity - LastVelocity * FVector(1.f, 1.f, 0.f)) / DeltaSeconds;
		const FVector Across = FVector::CrossProduct(FVector::UpVector, Velocity.GetSafeNormal());
		const float Sideways = FVector::DotProduct(Pull, Across);
		if (FMath::Abs(Sideways) > CarveMinPull)
		{
			SkateCarveRemaining -= DeltaSeconds;
			if (SkateCarveRemaining <= 0.f)
			{
				SkateCarveRemaining = 0.08f;
				// The spray flies to the outside of the turn.
				const FVector Out = -Across * FMath::Sign(Sideways);
				SnowSpray(Feet + Out * 12.f, Out * 0.8f + Velocity.GetSafeNormal() * 0.4f, FMath::Clamp(FMath::Abs(Sideways) / 3000.f, 0.3f, 0.8f));
			}
			if (Now - LastCarveSoundTime > CarveSoundGap)
			{
				LastCarveSoundTime = Now;
				ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::SkateCarve, 0.22f, FMath::FRandRange(1.05f, 1.2f));
			}
		}
	}
}

void ADodgeCharacter::OnSnowLanding(float FallSpeed, const FVector& LandVelocity)
{
	if (Footing.Spray <= 0.f || bDead)
	{
		return; // Level 1.
	}
	const FVector Flat = LandVelocity * FVector(1.f, 1.f, 0.f);
	const float Along = Flat.Size();
	const FVector Ahead = Along > 1.f ? Flat / Along : GetActorForwardVector();
	if (FallSpeed > 300.f || Along > 250.f)
	{
		SnowSpray(GetFeetLocation() + Ahead * 20.f, Ahead, FMath::Clamp(FallSpeed / 1000.f + Along / 1500.f, 0.3f, 1.4f));
	}
	// The hard landing takes the weight but slides a few cm on along his momentum first: the speed that brakes to a
	// stop in that distance on this footing (the landing's own speed limit is 0, so the movement only brakes).
	if (CurrentMove == EDodgeMove::Landing && Footing.LandingSkid > 0.f && Along > 100.f)
	{
		const float Skid = FMath::Min(Along / 1000.f * Footing.LandingSkid, 45.f);
		float Low = 0.f;
		float High = 2000.f;
		for (int32 Step = 0; Step < 18; ++Step)
		{
			const float Mid = 0.5f * (Low + High);
			(DodgeFooting::StopDistance(Footing, Mid) < Skid ? Low : High) = Mid;
		}
		UCharacterMovementComponent* Movement = GetCharacterMovement();
		Movement->Velocity = Ahead * Low + FVector(0.f, 0.f, Movement->Velocity.Z);
	}
}
