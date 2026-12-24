// The four power-ups added on 23 Dec 2026, as the game mode runs them (their looks are in DodgePowerFXNew.cpp):
//
//   Super Speed   for SpeedSeconds James's own time runs SpeedTimeScale faster (ADodgePlayerController folds it into
//                 his CustomTimeDilation) and he runs SpeedRunScale faster again between moves: about 1.7x on the run,
//                 every dodge and flip a quarter quicker.
//   Still Water   for StillWaterSeconds every weapon in the air stops dead, the throwers stop mid-throw, the volleys and
//                 icicles wait. It is all per-actor (ADodgeProjectile / ADodgeLauncher::SetFrozen), never the global
//                 time dilation, so Focus, bullet time, pause and the victory keep working on top of it; it always
//                 ends when the round does (EndNewPowers).
//   Thunder Clap  a stored charge (ThunderCharges): the Thunder button shatters every weapon within ThunderRadius of
//                 James and staggers the two nearest ninjas.
//   Cloud Step    for CloudSeconds he can jump again in mid-air (ADodgeCharacter::JumpOrFlip asks GetCloudJumps).
//   Ice Skates    (level 2 only) for SkatesSeconds he skates: ADodgeCharacter reads GetSkatesBlend and takes the skates'
//                 footing (DodgeSurface.h: 1.6x run, low friction, long carves); the stand button plants him (a hockey
//                 stop) and the skating waits until it is let go. Dodges while skating score ON ICE / CARVE.

#include "DodgeGameMode.h"

#include "DodgeCharacter.h"
#include "DodgeIcicle.h"
#include "DodgeLauncher.h"
#include "DodgePlayerController.h"
#include "DodgePowerFX.h"
#include "DodgeProfile.h"
#include "DodgeProjectile.h"
#include "DodgeScore.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"

namespace
{
	/** Thunder Clap: how long the nearest ninjas reel, and how many of them. */
	constexpr float ThunderStaggerSeconds = 2.f;
	constexpr int32 ThunderStaggered = 2;
	/** Most charges held at once (pickups add up to this). */
	constexpr int32 MaxThunderCharges = 3;
	/** Still Water: the thaw's crack is played this long before time runs again (the recording leads in). */
	constexpr float ThawSoundLead = 0.2f;
	const FLinearColor StormBlue(0.55f, 0.65f, 1.f);
}

float ADodgeGameMode::GetSpeedBlend() const
{
	if (SpeedRemaining <= 0.f || SpeedSeconds <= 0.f)
	{
		return 0.f;
	}
	const float In = FMath::Clamp((SpeedSeconds - SpeedRemaining) / 0.25f, 0.f, 1.f);
	const float Out = FMath::Clamp(SpeedRemaining / 0.5f, 0.f, 1.f);
	return FMath::SmoothStep(0.f, 1.f, FMath::Min(In, Out));
}

float ADodgeGameMode::GetSkatesBlend() const
{
	if (SkatesRemaining <= 0.f || SkatesSeconds <= 0.f)
	{
		return 0.f;
	}
	const float In = FMath::Clamp((SkatesSeconds - SkatesRemaining) / 0.3f, 0.f, 1.f);
	const float Out = FMath::Clamp(SkatesRemaining / 0.5f, 0.f, 1.f);
	return FMath::SmoothStep(0.f, 1.f, FMath::Min(In, Out));
}

void ADodgeGameMode::ShowcaseSkates(float Seconds)
{
	SkatesSeconds = FMath::Max(Seconds, 0.f);
	SkatesRemaining = SkatesSeconds;
}

void ADodgeGameMode::StartNewPower(EDodgePower Power, const FDodgePowerTuning& Tuning)
{
	switch (Power)
	{
	case EDodgePower::SuperSpeed:
		// A fresh pickup while it runs starts it again, without easing back in.
		SpeedSeconds = SpeedRemaining > 0.f ? FMath::Max(Tuning.SpeedSeconds, SpeedSeconds) : Tuning.SpeedSeconds;
		SpeedRemaining = SpeedRemaining > 0.f ? SpeedSeconds - 0.25f : SpeedSeconds;
		PlayDodgeSound(this, EDodgeSound::SpeedRush, 0.9f);
		MarkEvent(TEXT("SuperSpeed"));
		break;
	case EDodgePower::StillWater:
		StillWaterSeconds = FMath::Max(Tuning.StillWaterSeconds, StillWaterRemaining);
		StillWaterRemaining = StillWaterSeconds;
		bThawSoundPlayed = false;
		SetWorldFrozen(true);
		PlayDodgeSound(this, EDodgeSound::Freeze, 0.9f);
		MarkEvent(TEXT("StillWater In"));
		break;
	case EDodgePower::ThunderClap:
		ThunderCharges = FMath::Min(ThunderCharges + FMath::Max(Tuning.ThunderCharges, 1), MaxThunderCharges);
		ThunderRadius = Tuning.ThunderRadius;
		break;
	case EDodgePower::CloudStep:
		CloudSeconds = Tuning.CloudSeconds;
		CloudRemaining = CloudSeconds;
		CloudJumpsPerLeap = FMath::Max(Tuning.CloudJumps, 1);
		break;
	case EDodgePower::IceSkates:
		// A fresh pair while they are on tops the time up without easing in again.
		SkatesSeconds = SkatesRemaining > 0.f ? FMath::Max(Tuning.SkatesSeconds, SkatesSeconds) : Tuning.SkatesSeconds;
		SkatesRemaining = SkatesRemaining > 0.f ? SkatesSeconds - 0.3f : SkatesSeconds;
		PlayDodgeSound(this, EDodgeSound::SkatesOn, 0.9f);
		MarkEvent(TEXT("IceSkates"));
		UE_LOG(LogTemp, Display, TEXT("Dodge: ice skates on for %.1f s"), SkatesSeconds);
		break;
	default:
		break;
	}
}

void ADodgeGameMode::UpdateNewPowers(float DeltaSeconds)
{
	if (bGameOver)
	{
		// The round is over (ClearLevel and NotifyPlayerDied end them too): nothing stays frozen or fast.
		if (StillWaterRemaining > 0.f || SpeedRemaining > 0.f || CloudRemaining > 0.f || SkatesRemaining > 0.f)
		{
			EndNewPowers();
		}
		return;
	}
	SpeedRemaining = FMath::Max(0.f, SpeedRemaining - DeltaSeconds);
	CloudRemaining = FMath::Max(0.f, CloudRemaining - DeltaSeconds);
	if (SkatesRemaining > 0.f)
	{
		SkatesRemaining = FMath::Max(0.f, SkatesRemaining - DeltaSeconds);
		if (SkatesRemaining <= 0.f)
		{
			MarkEvent(TEXT("IceSkates Off"));
		}
	}
	if (StillWaterRemaining > 0.f)
	{
		StillWaterRemaining = FMath::Max(0.f, StillWaterRemaining - DeltaSeconds);
		// A wave starting meanwhile sets a fresh volley timer: it waits too.
		FTimerManager& Timers = GetWorldTimerManager();
		if (Timers.IsTimerActive(VolleyTimer))
		{
			Timers.PauseTimer(VolleyTimer);
		}
		if (!bThawSoundPlayed && StillWaterRemaining <= ThawSoundLead)
		{
			bThawSoundPlayed = true;
			PlayDodgeSound(this, EDodgeSound::Thaw, 0.85f);
		}
		if (StillWaterRemaining <= 0.f)
		{
			SetWorldFrozen(false);
			MarkEvent(TEXT("StillWater Out"));
		}
	}
}

void ADodgeGameMode::SetWorldFrozen(bool bFreeze)
{
	for (const TWeakObjectPtr<ADodgeProjectile>& Entry : Projectiles)
	{
		if (ADodgeProjectile* Weapon = Entry.Get())
		{
			Weapon->SetFrozen(bFreeze);
		}
	}
	for (ADodgeLauncher* Launcher : Launchers)
	{
		if (IsValid(Launcher))
		{
			Launcher->SetFrozen(bFreeze);
		}
	}
	FTimerManager& Timers = GetWorldTimerManager();
	if (bFreeze)
	{
		Timers.PauseTimer(VolleyTimer);
	}
	else
	{
		Timers.UnPauseTimer(VolleyTimer);
	}
	// Level 2's icicles hang where they are (once at each end of the freeze, so a walk over the actors is fine here).
	if (LevelNumber == 2)
	{
		for (TActorIterator<ADodgeIcicle> It(GetWorld()); It; ++It)
		{
			It->CustomTimeDilation = bFreeze ? 0.02f : 1.f;
		}
	}
	if (ADodgePowerFX* PowerFX = ADodgePowerFX::Get(this))
	{
		ADodgeCharacter* Player = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
		PowerFX->OnStillWater(bFreeze, Player ? Player->GetActorLocation() : FVector::ZeroVector);
	}
}

void ADodgeGameMode::EndNewPowers()
{
	SpeedRemaining = 0.f;
	CloudRemaining = 0.f;
	SkatesRemaining = 0.f;
	if (StillWaterRemaining > 0.f)
	{
		StillWaterRemaining = 0.f;
		SetWorldFrozen(false);
	}
}

bool ADodgeGameMode::UseThunderClap()
{
	ADodgeCharacter* Player = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (ThunderCharges <= 0 || !Player || Player->IsDead() || bGameOver)
	{
		return false;
	}
	--ThunderCharges;
	MarkEvent(TEXT("ThunderClap"));
	const FVector Center = Player->GetActorLocation();

	// Every weapon within reach (flat distance, and not far above or below) bursts. Shattering takes it out of the
	// registry, so the ones to break are picked first.
	TArray<ADodgeProjectile*, TInlineAllocator<16>> InReach;
	for (const TWeakObjectPtr<ADodgeProjectile>& Entry : Projectiles)
	{
		ADodgeProjectile* Weapon = Entry.Get();
		if (!Weapon || Weapon->IsReturned())
		{
			continue;
		}
		const FVector At = Weapon->GetActorLocation();
		if (FVector::DistSquared2D(At, Center) <= FMath::Square(ThunderRadius) && FMath::Abs(At.Z - Center.Z) < 320.f)
		{
			InReach.Add(Weapon);
		}
	}
	TArray<FVector, TInlineAllocator<16>> Struck;
	for (ADodgeProjectile* Weapon : InReach)
	{
		Struck.Add(Weapon->GetActorLocation());
		Weapon->Shatter(StormBlue);
	}

	// The nearest ninjas reel back from the blast.
	TArray<TPair<float, ADodgeLauncher*>, TInlineAllocator<16>> ByDistance;
	for (ADodgeLauncher* Launcher : Launchers)
	{
		if (IsValid(Launcher))
		{
			ByDistance.Emplace(FVector::DistSquared2D(Launcher->GetActorLocation(), Center), Launcher);
		}
	}
	ByDistance.Sort([](const TPair<float, ADodgeLauncher*>& A, const TPair<float, ADodgeLauncher*>& B) { return A.Key < B.Key; });
	for (int32 Index = 0; Index < ByDistance.Num() && Index < ThunderStaggered; ++Index)
	{
		ByDistance[Index].Value->Stagger(ThunderStaggerSeconds, Center);
	}

	ScoreKeeper->RegisterThunderClap(Center, InReach.Num(), GoldRemaining > 0.f);
	SyncCallouts();
	PlayDodgeSound(this, EDodgeSound::Thunder, 1.f);
	if (ADodgePowerFX* PowerFX = ADodgePowerFX::Get(this))
	{
		PowerFX->OnThunderClap(Center, ThunderRadius, Struck);
	}
	// A short hard shake and a heavy rumble (both follow the player's shake and vibration settings).
	Player->AddCameraTrauma(0.42f);
	Player->AddCameraKick(-FVector::UpVector, 7.f, 3.f);
	if (ADodgePlayerController* Controller = Cast<ADodgePlayerController>(Player->GetController()))
	{
		Controller->Rumble(0.9f, 0.35f);
	}
	UE_LOG(LogTemp, Display, TEXT("Dodge: thunder clap shattered %d weapons (%d charges left)"), InReach.Num(), ThunderCharges);
	return true;
}

void ADodgeGameMode::ShowcaseThunderClap()
{
	ThunderCharges = FMath::Max(ThunderCharges, 1);
	UseThunderClap();
}
