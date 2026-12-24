// The level-clear celebration's part of James: the camera swinging round to his front, and his celebration.
// Driven by ADodgeVictory (DodgeVictory.cpp). Also the other clips that are not moves (23 Dec 2026): his fighting
// stance when he stands still, the bow to the ninjas as a level starts, and the small flinch. They play in the move
// slot between moves and give way at once to any move or push of the stick. Nothing here changes moves or hits
// (the hits read whatever pose is playing).

#include "DodgeCharacter.h"

#include "DodgeGameMode.h"
#include "DodgeLauncher.h"
#include "EngineUtils.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/CharacterMovementComponent.h"

namespace
{
	/** Where the celebration's camera ends up: low, close, three-quarters round to his front. */
	constexpr float VictoryPitch = -9.f;
	constexpr float VictoryArm = 640.f;
	constexpr float VictoryYawOffset = 180.f + 34.f;
	/** How long the swing takes (real seconds, after a short hold), then a slow drift on round him. */
	constexpr float VictorySwingDelay = 0.15f;
	constexpr float VictorySwingSeconds = 2.8f;
	constexpr float VictoryDriftPerSecond = 3.5f;

	const FName AmbientSlot(TEXT("DefaultSlot"));
	/**
	 * The celebration, in seconds of A_Dodge_Victory ("Victory", from 0.9 s of the Mixamo clip): the fists go up at
	 * once and are held; it cuts (a crossfade between two holds of the same pose) to just before they come down, then
	 * the formal bow. About 4 s in all, so the bow finishes before the results come up (5.6 s after the clear).
	 */
	constexpr float VictoryRate = 1.1f;
	constexpr float VictoryHoldUntil = 1.9f;
	constexpr float VictoryLowerFrom = 4.45f;
	constexpr float VictoryLowerUntil = 5.3f;
	constexpr float VictoryCrossfade = 0.35f;
	/** The bow (A_Dodge_Bow, "Quick Formal Bow" from 0.3 s): how fast, and how fast he turns to the ninja first. */
	constexpr float BowRate = 1.1f;
	constexpr float BowTurnDegreesPerSecond = 540.f;
	/** The bow starts this long after the "LEVEL N" banner comes up, and only with this long still to go before the throws. */
	constexpr float BowDelay = 0.3f;
	constexpr float BowNeedsSeconds = 1.6f;
	/** The flinch (A_Dodge_Flinch, "Standing React Small From Front"): quick, it is only a flinch. */
	constexpr float FlinchRate = 1.25f;
	/** Standing still means slower than this (cm/s), with the stick at rest. */
	constexpr float StillSpeed = 40.f;
}

void ADodgeCharacter::StartVictoryCamera()
{
	bVictoryCamera = true;
	VictoryCamAge = 0.f;
	VictoryFromPitch = CameraPitch;
	VictoryFromYaw = CameraYaw;
	VictoryFromArm = CameraArm;
	// The short way round to his front.
	const float Wanted = GetActorRotation().Yaw + VictoryYawOffset;
	VictoryToYaw = VictoryFromYaw + FRotator::NormalizeAxis(Wanted - VictoryFromYaw);
}

void ADodgeCharacter::UpdateVictoryCamera(float RealDeltaSeconds)
{
	if (!bVictoryCamera)
	{
		return;
	}
	VictoryCamAge += RealDeltaSeconds;
	const float T = FMath::Clamp((VictoryCamAge - VictorySwingDelay) / VictorySwingSeconds, 0.f, 1.f);
	const float Ease = T * T * (3.f - 2.f * T);
	const float Drift = FMath::Max(0.f, VictoryCamAge - VictorySwingDelay - VictorySwingSeconds * 0.6f) * VictoryDriftPerSecond;
	CameraYaw = FMath::Lerp(VictoryFromYaw, VictoryToYaw, Ease) + Drift;
	CameraPitch = FMath::Lerp(VictoryFromPitch, VictoryPitch, Ease);
	CameraArm = FMath::Lerp(VictoryFromArm, VictoryArm, Ease);
}

bool ADodgeCharacter::PlayVictoryPose()
{
	if (bDead || IsPerformingMove() || GetCharacterMovement()->IsFalling() || GetVelocity().Size2D() > 60.f)
	{
		return false;
	}
	if (VictoryAnimation)
	{
		// Both fists up and held, the arms coming down, and a bow to the ninjas (UpdateAmbient runs the steps).
		PlayAmbient(EAmbient::Victory, VictoryAnimation, VictoryRate, 0.f, 0.3f, VictoryCrossfade);
		return true;
	}
	static TWeakObjectPtr<UAnimSequenceBase> Cache;
	UAnimSequenceBase* Clip = Cache.Get();
	if (!Clip)
	{
		Clip = LoadObject<UAnimSequenceBase>(nullptr, TEXT("/Game/Dodge/Animations/A_Dodge_Armada.A_Dodge_Armada"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		Cache = Clip;
	}
	UAnimInstance* Animation = GetMesh()->GetAnimInstance();
	if (!Clip || !Animation)
	{
		return true; // Nothing to play: he stands and breathes, which is fine too.
	}
	// Without the victory clip: a spinning capoeira kick on the spot, a touch slow so it reads as a flourish.
	Animation->PlaySlotAnimationAsDynamicMontage(Clip, AmbientSlot, 0.25f, 0.5f, 0.85f, 1);
	return true;
}

bool ADodgeCharacter::PlayBow()
{
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	if (bDead || !BowAnimation || IsPerformingMove() || Movement->IsFalling() || GetVelocity().Size2D() > 60.f
		|| !Movement->GetCurrentAcceleration().IsNearlyZero())
	{
		return false;
	}
	// He turns to the ninja that puts him side-on to the camera (a little up the screen, to its right), so the bow
	// reads in profile, and bows to him.
	FVector Wanted = FVector::ForwardVector;
	if (Camera)
	{
		Wanted = (Camera->GetRightVector().GetSafeNormal2D() + Camera->GetForwardVector().GetSafeNormal2D() * 0.35f).GetSafeNormal2D();
	}
	FVector Face = Wanted;
	float Best = -2.f;
	for (TActorIterator<ADodgeLauncher> It(GetWorld()); It; ++It)
	{
		const FVector To = (It->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
		const float Score = FVector::DotProduct(To, Wanted);
		if (!To.IsNearlyZero() && Score > Best)
		{
			Best = Score;
			Face = To;
		}
	}
	AmbientTurnYaw = Face.Rotation().Yaw;
	bAmbientTurn = true;
	Ambient = EAmbient::Bow;
	AmbientMontage = nullptr;
	GetCharacterMovement()->bOrientRotationToMovement = false;
	return true;
}

void ADodgeCharacter::PlayFlinch(const FVector& From)
{
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	if (bDead || !FlinchAnimation || IsPerformingMove() || Movement->IsFalling() || GetVelocity().Size2D() > 200.f)
	{
		return;
	}
	// The clip flinches back from a blow in front; from behind or the side it would read wrong, so only then.
	const FVector Toward = (From - GetActorLocation()).GetSafeNormal2D();
	if (FVector::DotProduct(Toward, GetActorForwardVector()) < 0.3f)
	{
		return;
	}
	PlayAmbient(EAmbient::Flinch, FlinchAnimation, FlinchRate, 0.f, 0.05f, 0.2f);
}

UAnimMontage* ADodgeCharacter::PlayAmbient(EAmbient Kind, UAnimSequenceBase* Clip, float Rate, float StartAt, float BlendIn,
	float BlendOut, int32 Loops)
{
	UAnimInstance* Animation = GetMesh()->GetAnimInstance();
	UAnimMontage* Montage = Animation && Clip
		? Animation->PlaySlotAnimationAsDynamicMontage(Clip, AmbientSlot, BlendIn, BlendOut, Rate, FMath::Max(1, Loops), -1.f, StartAt)
		: nullptr;
	Ambient = Montage ? Kind : EAmbient::None;
	AmbientMontage = Montage;
	return Montage;
}

void ADodgeCharacter::StopAmbient(float BlendOut)
{
	UAnimInstance* Animation = GetMesh()->GetAnimInstance();
	if (Animation && AmbientMontage.IsValid())
	{
		Animation->Montage_Stop(BlendOut, AmbientMontage.Get());
	}
	const bool bWasBow = Ambient == EAmbient::Bow;
	Ambient = EAmbient::None;
	AmbientMontage = nullptr;
	bAmbientTurn = false;
	AmbientStillSeconds = 0.f;
	if (bWasBow && !IsPerformingMove())
	{
		GetCharacterMovement()->bOrientRotationToMovement = true;
	}
}

void ADodgeCharacter::UpdateAmbient(float DeltaSeconds)
{
	UAnimInstance* Animation = GetMesh()->GetAnimInstance();
	if (!Animation || bDead)
	{
		Ambient = EAmbient::None;
		AmbientMontage = nullptr;
		return;
	}
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	const float Speed = GetVelocity().Size2D();
	const bool bSteering = !Movement->GetCurrentAcceleration().IsNearlyZero();

	// The level starts ("LEVEL N" comes up): a moment later he turns to a ninja and bows, if there is time for it.
	if (const ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>())
	{
		const EDodgePhase Phase = GameMode->GetPhase();
		if (static_cast<uint8>(Phase) != LastPhase && Phase == EDodgePhase::GetReady)
		{
			BowPendingSeconds = BowDelay;
		}
		LastPhase = static_cast<uint8>(Phase);
		if (BowPendingSeconds > 0.f)
		{
			BowPendingSeconds -= DeltaSeconds;
			if (BowPendingSeconds <= 0.f && Phase == EDodgePhase::GetReady && GameMode->GetPhaseTimeLeft() > BowNeedsSeconds
				&& !PlayBow())
			{
				BowPendingSeconds = 0.1f; // Busy (still moving, mid-move): try again in a moment.
			}
		}
	}

	// Taken over (a move, kick-back's quick kick) or played out: the layer is empty again.
	const bool bWaitingToTurn = Ambient == EAmbient::Bow && bAmbientTurn;
	if (Ambient != EAmbient::None && !bWaitingToTurn
		&& (!AmbientMontage.IsValid() || !Animation->Montage_IsActive(AmbientMontage.Get())))
	{
		const bool bWasBow = Ambient == EAmbient::Bow || Ambient == EAmbient::VictoryBow;
		Ambient = EAmbient::None;
		AmbientMontage = nullptr;
		if (bWasBow && !IsPerformingMove())
		{
			Movement->bOrientRotationToMovement = true;
		}
	}

	const float Position = AmbientMontage.IsValid() ? Animation->Montage_GetPosition(AmbientMontage.Get()) : 0.f;
	switch (Ambient)
	{
	case EAmbient::Glide:
		// The skates' glide (DodgeCharacterSnow.cpp ends it): a move or a fall takes over at once.
		if (Movement->IsFalling() || IsPerformingMove())
		{
			StopAmbient(0.12f);
		}
		break;
	case EAmbient::Stance:
		// Any push of the stick, a move or a fall: back to the template's run at once.
		if (bSteering || Speed > 60.f || Movement->IsFalling() || IsPerformingMove())
		{
			StopAmbient(0.18f);
		}
		break;
	case EAmbient::Bow:
		if (bSteering)
		{
			StopAmbient(0.2f);
			break;
		}
		if (bAmbientTurn)
		{
			// A quick turn on the spot to face the ninja, then the bow.
			const FRotator Next = FMath::RInterpConstantTo(GetActorRotation(), FRotator(0.f, AmbientTurnYaw, 0.f), DeltaSeconds,
				BowTurnDegreesPerSecond);
			SetActorRotation(FRotator(0.f, Next.Yaw, 0.f));
			if (FMath::Abs(FRotator::NormalizeAxis(Next.Yaw - AmbientTurnYaw)) < 1.f)
			{
				bAmbientTurn = false;
				if (!PlayAmbient(EAmbient::Bow, BowAnimation, BowRate, 0.f, 0.25f, 0.35f))
				{
					Movement->bOrientRotationToMovement = true;
				}
			}
		}
		break;
	case EAmbient::Victory:
		if (Position >= VictoryHoldUntil)
		{
			PlayAmbient(EAmbient::VictoryLower, VictoryAnimation, VictoryRate, VictoryLowerFrom, VictoryCrossfade, 0.3f);
		}
		break;
	case EAmbient::VictoryLower:
		if (Position >= VictoryLowerUntil)
		{
			Movement->bOrientRotationToMovement = false;
			PlayAmbient(EAmbient::VictoryBow, BowAnimation, BowRate, 0.f, 0.3f, 0.4f);
		}
		break;
	case EAmbient::Flinch:
		if (Speed > 250.f || IsPerformingMove())
		{
			StopAmbient(0.15f);
		}
		break;
	default:
		break;
	}

	// Standing still a moment, with nothing else playing: his fighting stance, looped until he moves.
	const bool bStill = !IsPerformingMove() && !Movement->IsFalling() && Speed < StillSpeed && !bSteering
		&& !Animation->IsAnyMontagePlaying();
	AmbientStillSeconds = Ambient == EAmbient::None && bStill ? AmbientStillSeconds + DeltaSeconds : 0.f;
	// Holding the stand button (standing dodges), he squares up at once.
	if (Ambient == EAmbient::None && StanceAnimation && AmbientStillSeconds >= (IsInStandMode() ? 0.1f : StanceDelay))
	{
		// Looped for good (a 5 s loop, about seven hours of it); any move or step takes over.
		PlayAmbient(EAmbient::Stance, StanceAnimation, 1.f, 0.f, 0.4f, 0.25f, 5000);
	}
}
