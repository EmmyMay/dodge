#include "DodgeMusic.h"

#include "DodgeAutopilot.h"
#include "DodgeGameMode.h"
#include "DodgePlayerController.h"
#include "DodgeProjectile.h"
#include "DodgeScore.h"
#include "EngineUtils.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundWave.h"

#if __has_include("DodgeSettings.h")
#include "DodgeSettings.h"
#define DODGE_MUSIC_HAS_SETTINGS 1
#else
#define DODGE_MUSIC_HAS_SETTINGS 0
#endif

namespace
{
	const TCHAR* const LayerNames[ADodgeMusic::LayerCount] = {
		TEXT("Bed"), TEXT("Pulse"), TEXT("Koto"), TEXT("Drums"), TEXT("Tension"), TEXT("Calm"),
	};

	/** 0 below A, 1 above B, smooth between. */
	float Ramp(float A, float B, float X)
	{
		return FMath::SmoothStep(A, B, X);
	}
}

ADodgeMusic::ADodgeMusic()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true; // So the pause menu can duck it.
	SetCanBeDamaged(false);
}

void ADodgeMusic::BeginPlay()
{
	Super::BeginPlay();
	const ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	const int32 Level = GameMode ? GameMode->GetLevelNumber() : 1;

	Players.SetNum(LayerCount);
	Waves.SetNum(LayerCount);
	int32 Found = 0;
	for (int32 Layer = 0; Layer < LayerCount; ++Layer)
	{
		// The level's own take, else level 1's.
		USoundWave* Wave = nullptr;
		for (int32 Take = Level; Take >= 1 && !Wave; --Take)
		{
			const FString Name = FString::Printf(TEXT("M_%s_L%d"), LayerNames[Layer], Take);
			Wave = LoadObject<USoundWave>(nullptr, *FString::Printf(TEXT("/Game/Dodge/Music/%s.%s"), *Name, *Name), nullptr,
				LOAD_NoWarn | LOAD_Quiet);
		}
		Waves[Layer] = Wave;
		if (!Wave)
		{
			continue;
		}
		++Found;
		Wave->bLooping = true;
		// A layer faded right down must keep playing, or it would come back out of time with the others.
		Wave->VirtualizationMode = EVirtualizationMode::PlayWhenSilent;
		UAudioComponent* Player = UGameplayStatics::CreateSound2D(this, Wave, 0.f, 1.f, 0.f, nullptr, false, false);
		if (Player)
		{
			// Music is not slowed by slow motion (it is muffled with everything else in bullet time) and plays on
			// through the pause menu.
			Player->bIsUISound = true;
			Player->bAllowSpatialization = false;
#if DODGE_MUSIC_HAS_SETTINGS
			// The settings' music class, so the effects slider leaves it alone (the music slider is applied in Tick).
			if (USoundClass* MusicClass = UDodgeSettingsSubsystem::GetMusicSoundClass(this))
			{
				Player->SoundClassOverride = MusicClass;
			}
#endif
		}
		Players[Layer] = Player;
	}
	UE_LOG(LogTemp, Display, TEXT("Dodge music: %d of %d layers found for level %d"), Found, static_cast<int32>(LayerCount), Level);
	DodgeAutopilot::NoteMusicStart(Bed); // Trailer sound log (flag only).
	if (Players[Bed])
	{
		Players[Bed]->SetVolumeMultiplier(0.001f);
		AppliedVolume[Bed] = 0.001f;
		Players[Bed]->Play();
	}
}

void ADodgeMusic::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	for (UAudioComponent* Player : Players)
	{
		if (Player)
		{
			Player->Stop();
		}
	}
	Super::EndPlay(EndPlayReason);
}

void ADodgeMusic::StartRhythm()
{
	// All in the same frame, so the loops (all the same length) run in time with each other.
	bRhythmStarted = true;
	for (const ELayer Layer : { Pulse, Koto, Drums, Tension })
	{
		DodgeAutopilot::NoteMusicStart(Layer); // Trailer sound log (flag only).
		if (Players[Layer])
		{
			Players[Layer]->SetVolumeMultiplier(0.001f);
			AppliedVolume[Layer] = 0.001f;
			Players[Layer]->Play();
		}
	}
}

float ADodgeMusic::GetPlayerMusicVolume() const
{
#if DODGE_MUSIC_HAS_SETTINGS
	return FMath::Clamp(UDodgeSettingsSubsystem::GetEffectiveMusicVolume(this), 0.f, 1.f);
#else
	return 1.f;
#endif
}

void ADodgeMusic::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float RealDelta = FMath::Min(static_cast<float>(FApp::GetDeltaTime()), 0.1f);
	const ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	if (!GameMode || Players.Num() != LayerCount)
	{
		return;
	}
	const EDodgePhase Phase = GameMode->GetPhase();
	const bool bWaiting = GameMode->IsWaitingToStart();
	const bool bInRound = !bWaiting && (Phase == EDodgePhase::GetReady || Phase == EDodgePhase::Wave || Phase == EDodgePhase::Break);
	const bool bLost = GameMode->IsGameOver() && !GameMode->IsLevelCleared();
	const bool bVictory = GameMode->IsVictoryPlaying();
	const bool bWon = GameMode->IsLevelCleared();
	const bool bFinalWave = Phase == EDodgePhase::Wave && GameMode->GetWaveIndex() >= GameMode->GetWaveCount() - 1;

	if (bInRound && !bRhythmStarted)
	{
		StartRhythm();
	}

	// How hard it is right now: the wave's own difficulty, plus what is happening (weapons in the air, the multiplier).
	float WaveProgress = 0.f;
	float Wanted = 0.f;
	if (Phase == EDodgePhase::Wave && !bWaiting)
	{
		const FDodgeWave& Wave = GameMode->GetWave();
		WaveProgress = Wave.Seconds > 0.f ? FMath::Clamp(1.f - GameMode->GetPhaseTimeLeft() / Wave.Seconds, 0.f, 1.f) : 0.f;
		const float Difficulty = FMath::Lerp(Wave.StartDifficulty, Wave.EndDifficulty, WaveProgress);
		const int32 InAir = GameMode->GetProjectileCount(); // The game mode's list of weapons, not a walk over every actor.
		const int32 Multiplier = GameMode->GetScoreKeeper() ? GameMode->GetScoreKeeper()->GetMultiplier() : 1;
		Wanted = 0.1f + 0.85f * Difficulty + FMath::Min(0.12f, 0.03f * InAir) + FMath::Min(0.1f, 0.025f * (Multiplier - 1));
	}
	else if (bInRound)
	{
		Wanted = 0.12f; // Get ready, and the breathers: just the heartbeat.
	}
	Wanted = FMath::Clamp(Wanted, 0.f, 1.f);
	const float IntensityTime = Wanted > Intensity ? 1.2f : 2.f;
	Intensity += (Wanted - Intensity) * (1.f - FMath::Exp(-RealDelta / IntensityTime));

	// Each layer's level.
	float Target[LayerCount] = {};
	// Alone (the title, a game over, the results) the bed and the calm take are lifted (see SoloBoost).
	if (bWaiting || Phase == EDodgePhase::Title)
	{
		Target[Bed] = SoloBoost;
	}
	else if (bLost)
	{
		Target[Calm] = SoloBoost;
	}
	else if (bWon && !bVictory)
	{
		Target[Bed] = 0.75f * SoloBoost; // The results: back to the quiet bed.
	}
	else
	{
		Target[Bed] = FMath::Lerp(0.85f, 0.5f, Intensity);
		Target[Pulse] = bInRound ? FMath::Max(0.3f, Ramp(0.05f, 0.25f, Intensity)) : 0.f;
		Target[Koto] = bInRound ? Ramp(0.28f, 0.5f, Intensity) : 0.f;
		Target[Drums] = bInRound ? Ramp(0.48f, 0.72f, Intensity) : 0.f;
		Target[Tension] = bFinalWave ? Ramp(0.f, 0.2f, WaveProgress) * (0.6f + 0.4f * Intensity) : 0.f;
	}
	if (bVictory)
	{
		// The celebration has its own sting and fireworks: the score drops right back under it and the drums stop.
		for (float& Level : Target)
		{
			Level *= 0.18f;
		}
		Target[Pulse] = Target[Koto] = Target[Drums] = Target[Tension] = 0.f;
		Target[Bed] = 0.25f;
	}
	if (Target[Calm] > 0.f && !bCalmStarted && Players[Calm])
	{
		bCalmStarted = true;
		DodgeAutopilot::NoteMusicStart(Calm); // Trailer sound log (flag only).
		Players[Calm]->SetVolumeMultiplier(0.001f);
		AppliedVolume[Calm] = 0.001f;
		Players[Calm]->Play();
	}
	// Bullet time (a dodge moment) and Focus: the score goes dull and drops back, like the rest of the world.
	float Muffle = 0.f;
	if (const ADodgePlayerController* Controller = Cast<ADodgePlayerController>(UGameplayStatics::GetPlayerController(this, 0)))
	{
		Muffle = FMath::Max(Controller->GetDodgeCamBlend(), Controller->IsFocusing() ? 0.6f : 0.f);
	}
	// Paused mid bullet time, the dodge cam's blend is frozen high: the pause menu gets clear music (the effects' mix
	// is popped while paused too).
	if (UGameplayStatics::IsGamePaused(this))
	{
		Muffle = 0.f;
	}
	MuffleBlend += (Muffle - MuffleBlend) * (1.f - FMath::Exp(-RealDelta / (Muffle > MuffleBlend ? 0.05f : 0.25f)));
	UpdateDuck(GameMode, UGameplayStatics::IsGamePaused(this) ? 0.f : RealDelta);
	// The big-moment dip and the muffle don't stack: a perfect dodge in bullet time dips as far as the deeper of the two.
	const float Master = BaseVolume * GetPlayerMusicVolume() * (UGameplayStatics::IsGamePaused(this) ? 0.45f : 1.f)
		* FMath::Min(FMath::Lerp(1.f, 0.6f, MuffleBlend), DuckGain);
	const float LowPass = FMath::Lerp(20000.f, 700.f, FMath::Pow(MuffleBlend, 0.7f));
	for (int32 Layer = 0; Layer < LayerCount; ++Layer)
	{
		// In over about a second and a half, out a little faster; a lost round cuts the drums quickly.
		const bool bRising = Target[Layer] > Volume[Layer];
		const float Time = bRising ? (Layer == Calm ? 2.5f : 1.4f) : (bLost || bVictory ? 0.5f : 1.1f);
		Volume[Layer] += (Target[Layer] - Volume[Layer]) * (1.f - FMath::Exp(-RealDelta / Time));
		ApplyLayer(Layer, FMath::Max(0.0005f, Volume[Layer] * Master), MuffleBlend > 0.01f, LowPass);
	}

	DodgeAutopilot::LogMusic(Volume, LayerCount, Master, MuffleBlend, LowPass); // Trailer sound log (flag only).
	LogClock += RealDelta;
	if (LogClock > 5.f)
	{
		LogClock = 0.f;
		UE_LOG(LogTemp, Display, TEXT("Dodge music: intensity %.2f  bed %.2f pulse %.2f koto %.2f drums %.2f tension %.2f calm %.2f  x%.2f"),
			Intensity, Volume[Bed], Volume[Pulse], Volume[Koto], Volume[Drums], Volume[Tension], Volume[Calm], Master);
	}
}

void ADodgeMusic::UpdateDuck(const ADodgeGameMode* GameMode, float RealDelta)
{
	const UDodgeScoreKeeper* Score = GameMode ? GameMode->GetScoreKeeper() : nullptr;
	if (Score)
	{
		const TArray<FDodgeScoreEvent>& Events = Score->GetEvents();
		const int32 Newest = Events.IsEmpty() ? 0 : Events.Last().Serial;
		if (DuckSerial < 0 || Newest < DuckSerial)
		{
			DuckSerial = Newest < DuckSerial ? 0 : Newest; // First look: nothing to dip for. A new round: serials restart.
		}
		for (int32 Index = Events.Num() - 1; Index >= 0 && Events[Index].Serial > DuckSerial; --Index)
		{
			const FDodgeScoreEvent& Event = Events[Index];
			// How far down (gain) and for how long it holds there (seconds) before it comes back.
			float Depth = 1.f;
			float Hold = 0.f;
			switch (Event.Kind)
			{
			case EDodgeScoreEventKind::Dodge:
				if (Event.Title.StartsWith(TEXT("PERFECT")))
				{
					Depth = Event.Tier >= 2 ? 0.63f : 0.72f; // -4 dB / -3 dB
					Hold = 0.35f;
				}
				break;
			case EDodgeScoreEventKind::MultiDodge:
				Depth = 0.72f;
				Hold = 0.35f;
				break;
			case EDodgeScoreEventKind::KickBack:
				Depth = 0.72f;
				Hold = 0.4f;
				break;
			case EDodgeScoreEventKind::PowerUp:
				Depth = 0.6f; // -4.4 dB: the pick-up sting and the power's own sound
				Hold = 0.7f;
				break;
			case EDodgeScoreEventKind::WaveClear:
				Depth = 0.56f; // -5 dB
				Hold = 1.f;
				break;
			default:
				break;
			}
			if (Depth < 1.f)
			{
				DuckTarget = FMath::Min(DuckTarget, Depth);
				DuckHold = FMath::Max(DuckHold, Hold);
			}
		}
		DuckSerial = Newest;
	}
	// Down fast (40 ms), hold, then back over about half a second.
	if (DuckHold > 0.f)
	{
		DuckHold -= RealDelta;
	}
	else
	{
		DuckTarget = 1.f;
	}
	const float Time = DuckTarget < DuckGain ? 0.04f : 0.5f;
	DuckGain += (DuckTarget - DuckGain) * (1.f - FMath::Exp(-RealDelta / Time));
}

void ADodgeMusic::ApplyLayer(int32 Layer, float NewVolume, bool bFilter, float LowPass)
{
	UAudioComponent* Player = Players.IsValidIndex(Layer) ? Players[Layer].Get() : nullptr;
	if (!Player)
	{
		return;
	}
	auto Changed = [](float Applied, float Value)
	{
		return Applied < 0.f || FMath::Abs(Value - Applied) > 0.01f * FMath::Max(Applied, Value);
	};
	if (Changed(AppliedVolume[Layer], NewVolume))
	{
		Player->SetVolumeMultiplier(NewVolume);
		AppliedVolume[Layer] = NewVolume;
	}
	if (AppliedFilter[Layer] != (bFilter ? 1 : 0))
	{
		Player->SetLowPassFilterEnabled(bFilter);
		AppliedFilter[Layer] = bFilter ? 1 : 0;
		AppliedLowPass[Layer] = -1.f; // Send the frequency again with the filter.
	}
	if (bFilter && Changed(AppliedLowPass[Layer], LowPass))
	{
		Player->SetLowPassFilterFrequency(LowPass);
		AppliedLowPass[Layer] = LowPass;
	}
}
