// Game feel for James: the physical hit reaction's blow (FDodgeHitReaction, applied by the visible skin's anim
// instance), the cloth and breath foley that make his moves sound human, and starting the music (ADodgeMusic).
// None of this changes moves, movement or the hit test.

#include "DodgeCharacter.h"

#include "DodgeGameMode.h"
#include "DodgeMusic.h"
#include "DodgeRetargetAnimInstance.h"
#include "EngineUtils.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace
{
	/** Breathing is heard once he has tired this much (about three big moves in a row). */
	constexpr float BreathStart = 0.5f;
	/** Above this the panting is at its fastest and loudest. */
	constexpr float BreathFull = 1.2f;
	constexpr float MaxExertion = 1.6f;
	/** Least time between two breaths of effort, so a string of moves doesn't turn into a string of grunts. */
	constexpr float EffortGap = 1.1f;

	/** -DodgeLogFoley: every foley sound goes to the log, to check the timing without listening. */
	void LogFoley(const ADodgeCharacter* Who, const TCHAR* What, float Volume, float Exertion)
	{
		static const bool bLog = FParse::Param(FCommandLine::Get(), TEXT("DodgeLogFoley"));
		if (bLog && Who && Who->GetWorld())
		{
			UE_LOG(LogTemp, Display, TEXT("Dodge foley %.2f s: %s vol %.2f (exertion %.2f)"), Who->GetWorld()->GetTimeSeconds(),
				What, Volume, Exertion);
		}
	}
}

// ---- The hit reaction's blow ------------------------------------------------------------------

void ADodgeCharacter::SetHitContact(const FVector& WorldPoint)
{
	PendingHitContact = WorldPoint;
	PendingHitContactFrame = GFrameCounter;
}

FVector ADodgeCharacter::TakeHitContact(const FVector& ProjectileVelocity)
{
	if (PendingHitContactFrame == GFrameCounter)
	{
		PendingHitContactFrame = MAX_uint64;
		return PendingHitContact;
	}
	// No contact given (a falling icicle, a test hit): from above it strikes the head and shoulders, else the chest on
	// the side the weapon came from.
	const FVector Direction = ProjectileVelocity.GetSafeNormal();
	const USkeletalMeshComponent* Body = GetMesh();
	if (Direction.Z < -0.6f)
	{
		return Body->GetBoneLocation(TEXT("neck_01")) + FVector(0.f, 0.f, 8.f);
	}
	return Body->GetBoneLocation(TEXT("spine_04")) - Direction.GetSafeNormal2D() * 16.f;
}

void ADodgeCharacter::ReactToBlow(const FVector& Contact, const FVector& Direction, float Strength)
{
	// -DodgeNoHitReact: the clip alone, to compare against in the lab.
	static const bool bOff = FParse::Param(FCommandLine::Get(), TEXT("DodgeNoHitReact"));
	UDodgeRetargetAnimInstance* Animation = Skin && !bOff ? Cast<UDodgeRetargetAnimInstance>(Skin->GetAnimInstance()) : nullptr;
	if (Animation)
	{
		Animation->AddHitImpulse(Contact, Direction, Strength);
	}
	// A blow takes the wind out of him: the next few seconds of breathing are heavier.
	Exertion = FMath::Min(MaxExertion, Exertion + 0.25f * Strength);
	LastVoiceTime = GetWorld()->GetTimeSeconds(); // The hit sound has its own breath knocked out; no breath on top.
	BreathRemaining = FMath::Max(BreathRemaining, 1.2f);
}

// ---- Foley ------------------------------------------------------------------------------------

void ADodgeCharacter::OnMoveStarted(EDodgeMove Move)
{
	// How big each move is (0 a flick of the clothes, 1 the whole body whirling), and how likely a breath of effort.
	float Weight = 0.5f;
	float Effort = 0.f;
	const bool bFlick = MoveAnimationOverride
		&& (MoveAnimationOverride == TwistFlipAnimation || MoveAnimationOverride == AerialBackFlipAnimation
			|| MoveAnimationOverride == AerialEvadeAnimation);
	switch (Move)
	{
	case EDodgeMove::Roll:      Weight = 0.45f; break;
	case EDodgeMove::Slide:     Weight = 0.4f;  break;
	case EDodgeMove::Escape:    Weight = 0.3f;  break;
	case EDodgeMove::Cartwheel: Weight = 0.55f; Effort = 0.15f; break;
	case EDodgeMove::Flip:
	case EDodgeMove::BackFlip:  Weight = 0.7f;  Effort = 0.3f; break;
	case EDodgeMove::Corkscrew: Weight = bFlick ? 0.85f : 0.75f; Effort = bFlick ? 0.7f : 0.45f; break;
	case EDodgeMove::Combo:
		Weight = CurrentCombo == EDodgeCombo::HopBack ? 0.5f : CurrentCombo == EDodgeCombo::Taunt ? 0.3f : 1.f;
		Effort = CurrentCombo == EDodgeCombo::HopBack ? 0.5f : CurrentCombo == EDodgeCombo::Taunt ? 0.f
			: CurrentCombo == EDodgeCombo::SpinBackKick ? 0.6f : 0.85f;
		break;
	// The slips are light (a flick of the clothes); the hard landing has its own breath (OnLandFoley).
	case EDodgeMove::Slip:      Weight = CurrentSlip == EDodgeSlip::Back ? 0.3f : 0.22f; break;
	case EDodgeMove::Landing:   Weight = 0.35f; break;
	// The standing dodges: a flick of the clothes, more for the deep ones (the lean, the low weave, the hop).
	case EDodgeMove::Stand:
		Weight = CurrentStand == EDodgeStand::LeanBack || CurrentStand == EDodgeStand::LowWeave ? 0.35f
			: CurrentStand == EDodgeStand::Hop ? 0.4f : 0.22f;
		Effort = CurrentStand == EDodgeStand::Hop || CurrentStand == EDodgeStand::LowWeave ? 0.15f : 0.f;
		break;
	default:
		return; // The stagger has the hit's own sound.
	}
	PlayMoveFoley(Weight, Effort);
	MoveFoleyWeight = Weight;
	bMovePeakFoleyDone = false;
	LastFoleyVerticalSpeed = GetVelocity().Z;
}

void ADodgeCharacter::PlayMoveFoley(float Weight, float EffortChance)
{
	if (bDead)
	{
		return;
	}
	// The clothes: a light flick for the small moves, a heavy swish and flap for the big ones (pitched down as they grow).
	const bool bHeavy = Weight >= 0.6f;
	const float Volume = bHeavy ? 0.3f + 0.25f * Weight : 0.2f + 0.22f * Weight;
	ADodgeGameMode::PlayDodgeSound(this, bHeavy ? EDodgeSound::ClothHeavy : EDodgeSound::ClothLight, Volume, 1.12f - 0.2f * Weight);
	LogFoley(this, bHeavy ? TEXT("cloth heavy (start)") : TEXT("cloth light (start)"), Volume, Exertion);

	// Sometimes a short breath out with the effort, never twice close together.
	const double Now = GetWorld()->GetTimeSeconds();
	if (EffortChance > 0.f && Now - LastEffortTime > EffortGap && FMath::FRand() < EffortChance)
	{
		if (PlayVoice(EDodgeSound::Effort, 0.32f + 0.14f * Weight, FMath::FRandRange(0.97f, 1.05f), 0.5f))
		{
			LastEffortTime = Now;
		}
	}
	// He tires: big moves count for more; a plain hop hardly at all.
	Exertion = FMath::Min(MaxExertion, Exertion + (Weight < 0.3f ? 0.04f : 0.08f + 0.22f * Weight));
}

bool ADodgeCharacter::PlayVoice(EDodgeSound Sound, float Volume, float Pitch, float MinGap)
{
	const double Now = GetWorld()->GetTimeSeconds();
	if (bDead || Now - LastVoiceTime < MinGap)
	{
		return false;
	}
	LastVoiceTime = Now;
	ADodgeGameMode::PlayDodgeSound(this, Sound, Volume, Pitch);
	LogFoley(this, Sound == EDodgeSound::Effort ? TEXT("effort") : (Sound == EDodgeSound::Breath ? TEXT("breath")
		: TEXT("landing breath")), Volume, Exertion);
	return true;
}

void ADodgeCharacter::UpdateFoley(float DeltaSeconds)
{
	if (bDead)
	{
		return;
	}
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	const bool bFalling = Movement->IsFalling();

	// The second swish, at the move's peak: the top of a leap (rising turns to falling), or halfway along the floor.
	if (IsPerformingMove() && CurrentMove != EDodgeMove::Stagger && !bMovePeakFoleyDone)
	{
		const float VerticalSpeed = GetVelocity().Z;
		const bool bApex = bFalling && LastFoleyVerticalSpeed > 0.f && VerticalSpeed <= 0.f;
		const bool bHalfway = !bFalling && MoveElapsed >= 0.45f * MoveDuration;
		LastFoleyVerticalSpeed = VerticalSpeed;
		if (bApex || bHalfway)
		{
			bMovePeakFoleyDone = true;
			const bool bHeavy = MoveFoleyWeight >= 0.6f;
			const float Volume = (bHeavy ? 0.3f + 0.25f * MoveFoleyWeight : 0.2f + 0.22f * MoveFoleyWeight) * (bHeavy ? 0.65f : 0.5f);
			ADodgeGameMode::PlayDodgeSound(this, bHeavy ? EDodgeSound::ClothHeavy : EDodgeSound::ClothLight, Volume,
				1.05f - 0.15f * MoveFoleyWeight);
			LogFoley(this, bApex ? TEXT("cloth (apex)") : TEXT("cloth (halfway)"), Volume, Exertion);
		}
	}
	else if (!IsPerformingMove())
	{
		bMovePeakFoleyDone = true;
	}

	// Rest: standing still he gets his breath back quickly, jogging slowly, mid-move not at all.
	const bool bBusy = IsPerformingMove() || bFalling;
	const float Speed = GetVelocity().Size2D();
	StillSeconds = bBusy || Speed > 120.f ? 0.f : StillSeconds + DeltaSeconds;
	const float Recovery = bBusy ? 0.f : (Speed > 200.f ? 0.05f : (StillSeconds > 2.f ? 0.22f : 0.14f));
	Exertion = FMath::Max(0.f, Exertion - Recovery * DeltaSeconds);

	// Panting, faster and louder the more tired he is, one breath (out and in) at a time.
	BreathRemaining -= DeltaSeconds;
	if (Exertion > BreathStart && BreathRemaining <= 0.f)
	{
		const float Tired = FMath::Clamp((Exertion - BreathStart) / (BreathFull - BreathStart), 0.f, 1.f);
		if (PlayVoice(EDodgeSound::Breath, FMath::Lerp(0.1f, 0.3f, Tired), FMath::FRandRange(0.96f, 1.04f), 0.45f))
		{
			BreathRemaining = FMath::Lerp(1.55f, 0.95f, Tired) + FMath::FRandRange(-0.1f, 0.1f);
		}
		else
		{
			BreathRemaining = 0.25f; // An effort or a grunt is playing: breathe just after it.
		}
	}
}

void ADodgeCharacter::OnLandFoley(float FallSpeed)
{
	// A hard landing knocks a sharp breath out of him (always out of a big drop, about half the time out of a flip).
	if (FallSpeed < 1000.f || (FallSpeed < 1250.f && FMath::FRand() < 0.5f))
	{
		return;
	}
	const float Volume = FMath::GetMappedRangeValueClamped(FVector2D(1000.f, 1600.f), FVector2D(0.28f, 0.45f), FallSpeed);
	PlayVoice(EDodgeSound::LandGrunt, Volume, FMath::FRandRange(0.95f, 1.03f), 0.6f);
}

// ---- Music ------------------------------------------------------------------------------------

void ADodgeCharacter::StartMusic()
{
	// Not in the animation lab (it runs without sound); one per world.
	if (!GetWorld() || !GetWorld()->IsGameWorld() || FParse::Param(FCommandLine::Get(), TEXT("DodgeAnimLab")))
	{
		return;
	}
	if (TActorIterator<ADodgeMusic>(GetWorld()))
	{
		return;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	GetWorld()->SpawnActor<ADodgeMusic>(ADodgeMusic::StaticClass(), FTransform::Identity, Params);
}
