#include "DodgeGameMode.h"
#include "DodgeAmbience.h"
#include "DodgeAutopilot.h"

#include "DodgeCharacter.h"
#include "DodgeFX.h"
#include "DodgeHero.h"
#include "DodgeHUD.h"
#include "DodgeLauncher.h"
#include "DodgeProfile.h"
#include "DodgeScore.h"
#include "DodgeShadowClone.h"
#include "DodgeVictory.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/GameInstance.h"
#include "DodgePlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundWave.h"
#include "HAL/PlatformTime.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/LightComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PointLight.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "EngineUtils.h"
#include "Math/RandomStream.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/App.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "ProfilingDebugging/MiscTrace.h"
#include "Sound/SoundBase.h"
#include "Engine/Engine.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	/**
	 * Level 1, the courtyard: three waves, each adding a weapon and getting faster. About 1 minute 40 with breathers.
	 * Difficulty 0 is one slow throw every 1.5 s with plenty of warning; 1 is up to four fast throws every 0.45 s.
	 */
	const FDodgeWave LevelOneWaves[] = {
		{ TEXT("Shuriken and kunai"), 25.f, 2, 0.0f, 0.3f },
		{ TEXT("Skimmers come in low"), 30.f, 3, 0.25f, 0.55f },
		{ TEXT("Final wave: the fuma"), 35.f, 4, 0.5f, 0.8f },
	};
	constexpr int32 LevelOneWaveCount = static_cast<int32>(UE_ARRAY_COUNT(LevelOneWaves));
	/**
	 * Level 2, the frozen pass: four waves, harder from the start, up to difficulty 0.95 (L1 stops at 0.8), plus icicles
	 * falling from the cliffs (their rate per wave is in DodgeIcicle.cpp). About 2 minutes 20 with breathers.
	 */
	const FDodgeWave LevelTwoWaves[] = {
		{ TEXT("Icicles fall from the cliffs: step out of the ring"), 28.f, 2, 0.15f, 0.4f },
		{ TEXT("Skimmers in the snow"), 32.f, 3, 0.4f, 0.62f },
		{ TEXT("The ice is breaking"), 34.f, 3, 0.52f, 0.75f },
		{ TEXT("Final wave: the fuma in the storm"), 42.f, 4, 0.68f, 0.95f },
	};
	constexpr int32 LevelTwoWaveCount = static_cast<int32>(UE_ARRAY_COUNT(LevelTwoWaves));
	/** The title screen shows once a session; restarts go straight into a round. */
	bool GHasStartedARound = false;
	/** The next level load goes straight into practice (the practice setup picked another level). */
	bool GPracticeOnLoad = false;

	const TCHAR* const SoundNames[] = {
		TEXT("Throw"), TEXT("Draw"), TEXT("NearMiss"), TEXT("Jump"), TEXT("Whoosh"), TEXT("Land"), TEXT("Roll"),
		TEXT("Slide"), TEXT("Hit"), TEXT("Clang"), TEXT("Style"), TEXT("FocusIn"), TEXT("FocusOut"),
		TEXT("GameOver"), TEXT("Start"), TEXT("Footstep"), TEXT("Death"), TEXT("BodyFall"),
		TEXT("Victory"), TEXT("Star"),
		TEXT("ClothLight"), TEXT("ClothHeavy"), TEXT("Effort"), TEXT("Breath"), TEXT("LandGrunt"),
		TEXT("SpeedRush"), TEXT("Freeze"), TEXT("Thaw"), TEXT("Thunder"), TEXT("CloudStep"),
		TEXT("SkatesOn"), TEXT("SkateCarve"), TEXT("SnowSkid"),
	};
	static_assert(UE_ARRAY_COUNT(SoundNames) == static_cast<int32>(EDodgeSound::Count), "One name per EDodgeSound");

	constexpr float AcrobaticFocusRefill = 0.25f;
	/** A life power-up when lives are already full turns into these points. */
	constexpr int32 FullLifePoints = 250;
}

ADodgeGameMode::ADodgeGameMode()
{
	PrimaryActorTick.bCanEverTick = true;

	DefaultPawnClass = ADodgeCharacter::StaticClass();
	PlayerControllerClass = ADodgePlayerController::StaticClass();
	HUDClass = ADodgeHUD::StaticClass();

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Material(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(TEXT("/Engine/BasicShapes/Cone.Cone"));
	CubeMesh = Cube.Object;
	ScoreKeeper = CreateDefaultSubobject<UDodgeScoreKeeper>(TEXT("ScoreKeeper"));
	CylinderMeshAsset = Cylinder.Object;
	ConeMeshAsset = Cone.Object;
	ShapeMaterial = Material.Object;
}

void ADodgeGameMode::StartPlay()
{
	LevelNumber = FMath::Clamp(UGameplayStatics::GetIntOption(OptionsString, TEXT("DodgeLevel"), 1), 1, LevelCount);
	// -DodgeLevel=N picks the first level only: once a level load carries its own DodgeLevel option (NEXT LEVEL,
	// RETRY, the title's level picker), that wins, or the command line would pin every load to one level.
	if (!UGameplayStatics::HasOption(OptionsString, TEXT("DodgeLevel")))
	{
		int32 FromCommandLine = 0;
		if (FParse::Value(FCommandLine::Get(), TEXT("DodgeLevel="), FromCommandLine))
		{
			LevelNumber = FMath::Clamp(FromCommandLine, 1, LevelCount);
		}
	}
	MarkEvent(LevelNumber == 2 ? TEXT("LevelStart L2") : TEXT("LevelStart L1"));
	Super::StartPlay();

	BuildArena();
	SpawnLaunchers();
	// Every power-up's model, loaded now: the first of each kind to land used to stall its frame by 15 to 65 ms.
	ADodgePickup::PreloadAssets(PreloadedAssets);

	// Each sound's recorded takes (S_<Name>_0, _1, ...), else its one synthesized version (S_<Name>).
	int32 SoundsFound = 0;
	int32 TakesFound = 0;
	for (const TCHAR* Name : SoundNames)
	{
		FDodgeSoundTakes& Set = Sounds.AddDefaulted_GetRef();
		for (int32 Take = 0; Take < 16; ++Take)
		{
			const FString Path = FString::Printf(TEXT("/Game/Dodge/Sounds/S_%s_%d.S_%s_%d"), Name, Take, Name, Take);
			USoundBase* Sound = LoadObject<USoundBase>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (!Sound)
			{
				break;
			}
			Set.Takes.Add(Sound);
		}
		if (Set.Takes.IsEmpty())
		{
			const FString Path = FString::Printf(TEXT("/Game/Dodge/Sounds/S_%s.S_%s"), Name, Name);
			if (USoundBase* Sound = LoadObject<USoundBase>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet))
			{
				Set.Takes.Add(Sound);
			}
		}
		SoundsFound += Set.Takes.IsEmpty() ? 0 : 1;
		TakesFound += Set.Takes.Num();
	}
	UE_LOG(LogTemp, Display, TEXT("Dodge sounds: %d of %d found, %d takes"), SoundsFound, Sounds.Num(), TakesFound);

	// Level 2: footsteps and landings crunch in the snow (Tools/make_snow_sounds.py).
	if (LevelNumber == 2)
	{
		auto UseTakes = [this](EDodgeSound Sound, const TCHAR* Name)
		{
			TArray<TObjectPtr<USoundBase>> Takes;
			for (int32 Take = 0; Take < 8; ++Take)
			{
				const FString Path = FString::Printf(TEXT("/Game/Dodge/Level2/Sounds/%s_%d.%s_%d"), Name, Take, Name, Take);
				if (USoundBase* Found = LoadObject<USoundBase>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet))
				{
					Takes.Add(Found);
				}
			}
			if (!Takes.IsEmpty() && Sounds.IsValidIndex(static_cast<int32>(Sound)))
			{
				Sounds[static_cast<int32>(Sound)].Takes = Takes;
			}
		};
		UseTakes(EDodgeSound::Footstep, TEXT("S_SnowStep"));
		UseTakes(EDodgeSound::Land, TEXT("S_SnowLand"));
	}

	// World sounds fade with distance from the camera (which hangs about 12 m from the player) and pan to their side.
	WorldAttenuation = NewObject<USoundAttenuation>(this);
	FSoundAttenuationSettings& Attenuation = WorldAttenuation->Attenuation;
	Attenuation.bAttenuate = true;
	Attenuation.bSpatialize = true;
	Attenuation.AttenuationShape = EAttenuationShape::Sphere;
	Attenuation.AttenuationShapeExtents = FVector(1400.f, 0.f, 0.f);
	Attenuation.FalloffDistance = 4500.f;
	Attenuation.dBAttenuationAtMax = -24.f;
	Attenuation.DistanceAlgorithm = EAttenuationDistanceModel::Logarithmic;
	Attenuation.NonSpatializedRadiusStart = 300.f;
	Attenuation.NonSpatializedRadiusEnd = 150.f;

	if (USoundWave* Wind = LoadObject<USoundWave>(nullptr, TEXT("/Game/Dodge/Sounds/S_Wind.S_Wind"), nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		Wind->bLooping = true;
		// Level 2: a deeper, stronger wind over the pass.
		const float Volume = WindVolume * MasterVolume * (LevelNumber == 2 ? 1.6f : 1.f);
		// Not kept across level loads: each level starts its own wind (EndPlay stops this one), so a restart or
		// NEXT LEVEL never leaves the old loop playing under the new one.
		WindAmbience = UGameplayStatics::SpawnSound2D(this, Wind, Volume, LevelNumber == 2 ? 0.8f : 1.f, 0.f, nullptr, false, true);
		if (WindAmbience)
		{
			WindAmbience->FadeIn(2.f, Volume);
		}
	}

	bShowcase = FParse::Param(FCommandLine::Get(), TEXT("DodgeShowcase"));
	if (!bShowcase)
	{
		if (GPracticeOnLoad)
		{
			GPracticeOnLoad = false;
			BeginPractice();
		}
		else if (GHasStartedARound)
		{
			BeginRound();
		}
		else
		{
			bWaitingToStart = true;
		}
	}
}

void ADodgeGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	EndPractice(); // The profile takes rounds again.
	if (WindAmbience)
	{
		WindAmbience->Stop();
		WindAmbience = nullptr;
	}
	if (ActorSpawnedHandle.IsValid())
	{
		if (UWorld* World = GetWorld())
		{
			World->RemoveOnActorSpawnedHandler(ActorSpawnedHandle);
		}
		ActorSpawnedHandle.Reset();
	}
	Projectiles.Reset();
	LivePickups.Reset();
	Super::EndPlay(EndPlayReason);
}

void ADodgeGameMode::MarkEvent(const TCHAR* Name)
{
	TRACE_BOOKMARK(TEXT("Dodge %s"), Name);
	CSV_EVENT_GLOBAL(TEXT("Dodge %s"), Name);
	static const bool bLogFrameTime = FParse::Param(FCommandLine::Get(), TEXT("DodgeLogFrameTime"));
	if (bLogFrameTime)
	{
		UE_LOG(LogTemp, Display, TEXT("Dodge mark: %s at %.3f s"), Name, FPlatformTime::Seconds());
	}
}

void ADodgeGameMode::RegisterProjectile(ADodgeProjectile* Projectile)
{
	if (Projectile)
	{
		Projectiles.AddUnique(Projectile);
	}
}

void ADodgeGameMode::UnregisterProjectile(ADodgeProjectile* Projectile)
{
	Projectiles.RemoveAll([Projectile](const TWeakObjectPtr<ADodgeProjectile>& Entry) { return !Entry.IsValid() || Entry.Get() == Projectile; });
}

void ADodgeGameMode::RegisterPickup(ADodgePickup* Pickup)
{
	if (Pickup)
	{
		LivePickups.AddUnique(Pickup);
	}
}

void ADodgeGameMode::UnregisterPickup(ADodgePickup* Pickup)
{
	LivePickups.RemoveAll([Pickup](const TWeakObjectPtr<ADodgePickup>& Entry) { return !Entry.IsValid() || Entry.Get() == Pickup; });
}

void ADodgeGameMode::BeginRound()
{
	if (bPractice)
	{
		EndPractice(); // A real round from practice starts clean (the menus reload the level for it; this is a safety net).
	}
	if (bGameOver || GetWorldTimerManager().IsTimerActive(VolleyTimer))
	{
		return;
	}
	bWaitingToStart = false;
	GHasStartedARound = true;
	SurvivalTime = 0.f;
	ScoreKeeper->ResetRound();
	bScoringFinished = false;
	Phase = EDodgePhase::GetReady;
	PhaseTime = 0.f;
	WaveIndex = 0;
	if (LevelNumber == 2)
	{
		ShowBanner(TEXT("LEVEL 2: THE FROZEN PASS"), TEXT("Four waves. Watch the snow: icicles fall where the rings glow."));
	}
	else
	{
		ShowBanner(TEXT("LEVEL 1: THE COURTYARD"), TEXT("Survive three waves. Grab the power-ups."));
	}
	PlayDodgeSound(this, EDodgeSound::Start, 0.8f);
}

FString ADodgeGameMode::GetLevelName() const
{
	return LevelNumber == 2 ? TEXT("THE FROZEN PASS") : TEXT("THE COURTYARD");
}

void ADodgeGameMode::StartLevel(int32 Number)
{
	const int32 Level = FMath::Clamp(Number, 1, LevelCount);
	UGameplayStatics::SetGamePaused(this, false);
	UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this, true)), true,
		FString::Printf(TEXT("DodgeLevel=%d"), Level));
}

const FDodgeWave* ADodgeGameMode::GetLevelWaves(int32& OutCount) const
{
	if (LevelNumber == 2)
	{
		OutCount = LevelTwoWaveCount;
		return LevelTwoWaves;
	}
	OutCount = LevelOneWaveCount;
	return LevelOneWaves;
}

int32 ADodgeGameMode::GetWaveCount() const
{
	int32 Count = 0;
	GetLevelWaves(Count);
	return Count;
}

const FDodgeWave& ADodgeGameMode::GetWave() const
{
	int32 Count = 0;
	const FDodgeWave* Waves = GetLevelWaves(Count);
	return Waves[FMath::Clamp(WaveIndex, 0, Count - 1)];
}

float ADodgeGameMode::GetPhaseTimeLeft() const
{
	switch (Phase)
	{
	case EDodgePhase::GetReady: return FMath::Max(0.f, StartDelay - PhaseTime);
	case EDodgePhase::Wave:     return FMath::Max(0.f, GetWave().Seconds - PhaseTime);
	case EDodgePhase::Break:    return FMath::Max(0.f, BreakSeconds - PhaseTime);
	default:                    return 0.f;
	}
}

int32 ADodgeGameMode::GetBestStars() const
{
	const UDodgeProfileSubsystem* Profiles = GetProfiles();
	return Profiles ? Profiles->GetActiveProfile().BestStars : 0;
}

void ADodgeGameMode::ShowBanner(const FString& Text, const FString& Subtext)
{
	BannerText = Text;
	BannerSubtext = Subtext;
	BannerRealTime = GetWorld()->GetRealTimeSeconds();
}

void ADodgeGameMode::StartWave(int32 Index)
{
	WaveIndex = FMath::Clamp(Index, 0, GetWaveCount() - 1);
	Phase = EDodgePhase::Wave;
	PhaseTime = 0.f;
	// Level 2: the first icicle comes early in wave 1, on its own, while the throws are still slow.
	IcicleCountdown = WaveIndex == 0 ? 1.6f : 2.2f;
	const FString Title = WaveIndex == GetWaveCount() - 1 ? FString(TEXT("FINAL WAVE"))
		: FString::Printf(TEXT("WAVE %d"), WaveIndex + 1);
	ShowBanner(Title, GetWave().Name);
	MarkEvent(*FString::Printf(TEXT("WaveStart %d"), WaveIndex + 1));
	ScoreKeeper->RegisterWaveStart(WaveIndex);
	PlayDodgeSound(this, EDodgeSound::Start, 0.7f, 1.f + 0.08f * WaveIndex);
	GetWorldTimerManager().SetTimer(VolleyTimer, this, &ADodgeGameMode::FireVolley, 0.8f, false);
	if (WaveIndex == 0)
	{
		PowerUpCountdown = 6.f;
	}
}

void ADodgeGameMode::EndWave()
{
	GetWorldTimerManager().ClearTimer(VolleyTimer);
	ScoreKeeper->RegisterWaveClear(WaveIndex, WaveIndex >= GetWaveCount() - 1);
	SyncCallouts();
	if (WaveIndex >= GetWaveCount() - 1)
	{
		ClearLevel();
		return;
	}
	Phase = EDodgePhase::Break;
	PhaseTime = 0.f;
	ShowBanner(FString::Printf(TEXT("WAVE %d CLEAR"), WaveIndex + 1), TEXT("Catch your breath"));
	PlayDodgeSound(this, EDodgeSound::Style, 0.7f, 1.2f);
}

void ADodgeGameMode::ClearLevel()
{
	ADodgeCharacter* Player = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (Player)
	{
		Player->SetGodMode(true); // Anything still in the air can't spoil it now.
	}
	// The ninjas drop any throw they were readying (a moment's stun: they flinch, then turn to watch him).
	for (ADodgeLauncher* Launcher : Launchers)
	{
		if (Launcher)
		{
			Launcher->Stun(0.05f);
		}
	}
	for (ADodgePickup* Pickup : Pickups)
	{
		if (IsValid(Pickup))
		{
			Pickup->Destroy();
		}
	}
	Pickups.Reset();
	PopAllClones();
	// Still Water lets go first, so the victory's shatter finds the weapons flying again.
	EndNewPowers();

	Phase = EDodgePhase::Cleared;
	bGameOver = true;
	GameOverRealTime = GetWorld()->GetRealTimeSeconds();
	// One star per life left of the three a hero would have: Tsuki's two lives cost her the margin, not a star.
	Stars = Player ? FMath::Clamp(3 - (Player->GetMaxLives() - Player->GetLives()), 1, 3) : 1;
	ShowBanner(FString::Printf(TEXT("LEVEL %d CLEAR"), GetLevelNumber()), GetLevelName());

	FinishScoring(true);

	// ---- Victory: the celebration plays (slow motion, weapons shattering, the camera round James, the title, the
	// stars, fireworks) before the results screen. See ADodgeVictory (DodgeVictory.cpp).
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Victory = GetWorld()->SpawnActor<ADodgeVictory>(ADodgeVictory::StaticClass(), FTransform::Identity, Params);
	if (Victory)
	{
		TArray<AActor*> Throwers;
		for (ADodgeLauncher* Launcher : Launchers)
		{
			Throwers.Add(Launcher);
		}
		Victory->Begin(Player, Throwers);
	}
}

void ADodgeGameMode::AddCallout(const FString& Text, const FLinearColor& Color)
{
	FDodgeCallout Callout;
	Callout.Text = Text;
	Callout.Color = Color;
	Callout.RealTime = DodgeAutopilot::RealSeconds(); // FPlatformTime::Seconds() unless the trailer autopilot runs.
	Callouts.Add(Callout);
	if (Callouts.Num() > 4)
	{
		Callouts.RemoveAt(0);
	}
	// Also an event, so the score keeper's list has everything (SyncCallouts doesn't mirror Info events back).
	ScoreKeeper->RegisterInfo(Text, Color);
}

// ---- Power-ups ------------------------------------------------------------------------------

ADodgePickup* ADodgeGameMode::SpawnPickupAt(EDodgePower Power, const FVector& Location)
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADodgePickup* Pickup = GetWorld()->SpawnActor<ADodgePickup>(ADodgePickup::StaticClass(), Location, FRotator::ZeroRotator, Params);
	if (Pickup)
	{
		Pickup->Setup(Power, GetPowerTuning().PickupSeconds);
		Pickups.Add(Pickup);
		PlayDodgeSoundAt(this, EDodgeSound::Style, Location + FVector(0.f, 0.f, 100.f), 0.45f, 1.5f);
	}
	return Pickup;
}

void ADodgeGameMode::SpawnShowcasePickup(EDodgePower Power, const FVector& Location)
{
	SpawnPickupAt(Power, Location);
}

void ADodgeGameMode::SpawnPickup()
{
	const ADodgeCharacter* Player = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Player)
	{
		return;
	}

	// Which one: a life only when one has been lost, and never the same kind twice running. In practice, only the ones
	// the options let drop (DodgePractice::Options().DropMask); if that leaves only the last one, it may come again.
	TArray<EDodgePower> Choices;
	const FDodgePracticeOptions& PracticeOptions = DodgePractice::Options();
	bool bAllowRepeat = false;
	auto Add = [&Choices, &bAllowRepeat, &PracticeOptions, this](EDodgePower Power, int32 Weight)
	{
		if (bPractice && !PracticeOptions.AllowsDrop(Power))
		{
			return;
		}
		for (int32 Index = 0; Index < (Power == LastPower && !bAllowRepeat ? 0 : Weight); ++Index)
		{
			Choices.Add(Power);
		}
	};
	for (int32 Pass = 0; Pass < 2 && Choices.IsEmpty(); ++Pass)
	{
		bAllowRepeat = Pass == 1 && bPractice;
		Add(EDodgePower::Shield, 3);
		Add(EDodgePower::Focus, 2);
		Add(EDodgePower::Smoke, WaveIndex > 0 ? 2 : 1);
		Add(EDodgePower::Gold, 2);
		Add(EDodgePower::KickBack, WaveIndex > 0 ? 3 : 2);
		Add(EDodgePower::ShadowClone, WaveIndex > 0 ? 2 : 1);
		// 23 Dec 2026. Super Speed and Cloud Step help you get away but need skill to use; Still Water and Thunder Clap are
		// the big saves, so they stay rarer, and the clap only comes again once its charge is spent.
		Add(EDodgePower::SuperSpeed, 2);
		Add(EDodgePower::CloudStep, WaveIndex > 0 ? 2 : 1);
		Add(EDodgePower::StillWater, WaveIndex > 0 ? 2 : 1);
		Add(EDodgePower::ThunderClap, ThunderCharges > 0 ? 0 : (WaveIndex > 0 ? 2 : 1));
		// The frozen pass's own power: Ice Skates, only there (and not while a pair is still on).
		if (LevelNumber == 2)
		{
			Add(EDodgePower::IceSkates, SkatesRemaining > 0.f ? 0 : 3);
		}
		if (Player->GetLives() < Player->GetMaxLives())
		{
			Add(EDodgePower::Life, 3);
		}
	}
	if (Choices.IsEmpty())
	{
		return;
	}
	const EDodgePower Power = Choices[FMath::RandRange(0, Choices.Num() - 1)];

	// Where: on the open floor, a run away from the player (4.5 to 11 m), clear of the walls and throwers.
	const float Limit = ArenaHalfSize - 380.f;
	const FVector From = Player->GetActorLocation();
	FVector Location(0.f, 0.f, DodgeArena::FloorTopZ);
	for (int32 Attempt = 0; Attempt < 30; ++Attempt)
	{
		const FVector Candidate(FMath::FRandRange(-Limit, Limit), FMath::FRandRange(-Limit, Limit), DodgeArena::FloorTopZ);
		const float Distance = FVector::Dist2D(Candidate, From);
		Location = Candidate;
		if (Distance > 450.f && Distance < 1100.f)
		{
			break;
		}
	}
	LastPower = Power;
	SpawnPickupAt(Power, Location);
}

void ADodgeGameMode::CollectPower(EDodgePower Power)
{
	ADodgeCharacter* Player = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	ADodgePlayerController* Controller = Cast<ADodgePlayerController>(UGameplayStatics::GetPlayerController(this, 0));
	++PowerUpsCollected;
	// How long it lasts grows with the player's level (the perk ladder).
	const FDodgePowerTuning Tuning = GetPowerTuning();
	FString Text = ADodgePickup::GetName(Power);
	int32 BonusPoints = 0;
	switch (Power)
	{
	case EDodgePower::Shield:
		if (Player)
		{
			Player->GiveShield(Tuning.ShieldSeconds);
		}
		break;
	case EDodgePower::Life:
		if (!Player || !Player->AddLife())
		{
			BonusPoints = FullLifePoints; // Already full: points instead.
			Text = TEXT("FULL LIFE");
		}
		break;
	case EDodgePower::Focus:
		if (Controller)
		{
			Controller->GiveFreeFocus(Tuning.FocusSeconds);
		}
		break;
	case EDodgePower::Smoke:
		SmokeRemaining = Tuning.SmokeSeconds;
		for (ADodgeLauncher* Launcher : Launchers)
		{
			if (Launcher)
			{
				Launcher->Stun(Tuning.SmokeSeconds);
				DodgeFX::Dust(this, Launcher->GetActorLocation(), 14, 260.f, 2.2f);
				DodgeFX::Flash(this, Launcher->GetActorLocation() + FVector(0.f, 0.f, 150.f), FLinearColor(0.3f, 0.3f, 0.33f), 80.f, 0.25f);
			}
		}
		PlayDodgeSound(this, EDodgeSound::Whoosh, 0.9f, 0.6f);
		break;
	case EDodgePower::Gold:
		GoldRemaining = Tuning.GoldSeconds;
		break;
	case EDodgePower::KickBack:
		if (Player)
		{
			Player->GiveKickBack(Tuning.KickBackCharges, Tuning.KickBackSeconds);
		}
		break;
	case EDodgePower::ShadowClone:
		CloneRemaining = Tuning.CloneSeconds;
		CloneSnapshotIn = -1.f;
		// The first double peels off him at once.
		SpawnShadowClone();
		break;
	case EDodgePower::SuperSpeed:
	case EDodgePower::StillWater:
	case EDodgePower::ThunderClap:
	case EDodgePower::CloudStep:
	case EDodgePower::IceSkates:
		StartNewPower(Power, Tuning);
		break;
	default:
		break;
	}
	ScoreKeeper->RegisterPowerUp(Text, ADodgePickup::GetDescription(Power), BonusPoints, GoldRemaining > 0.f && Power != EDodgePower::Gold,
		ADodgePickup::GetColor(Power));
	SyncCallouts();
	PlayDodgeSound(this, EDodgeSound::Style, 0.8f, 1.35f);
	PlayDodgeSound(this, EDodgeSound::FocusIn, 0.35f, 1.4f);
	if (Controller)
	{
		Controller->Rumble(0.35f, 0.15f);
	}
}

void ADodgeGameMode::RegisterReturnToSender(const FVector& At, int32 Style)
{
	if (bGameOver)
	{
		return;
	}
	if (Style < 0)
	{
		const ADodgeCharacter* Player = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
		Style = static_cast<int32>(Player ? Player->GetHero() : EDodgeHero::James);
	}
	ScoreKeeper->RegisterReturnToSender(At, ReturnToSenderPoints, GoldRemaining > 0.f, DodgeHero::Get(DodgeHero::FromIndex(Style)).ReturnTitle);
	SyncCallouts();
	PlayDodgeSound(this, EDodgeSound::Style, 0.6f, 1.15f);
	if (ADodgePlayerController* Controller = Cast<ADodgePlayerController>(UGameplayStatics::GetPlayerController(this, 0)))
	{
		Controller->Rumble(0.3f, 0.1f);
	}
}

void ADodgeGameMode::RegisterSteelCut(const FVector& At, int32 Blades, bool bPerfect)
{
	if (bGameOver || Blades <= 0)
	{
		return;
	}
	if (bPractice)
	{
		// The close-call meter: each blade cut as a pass at 0 cm (a perfect draw), or at the edge of a close call.
		for (int32 Index = 0; Index < Blades; ++Index)
		{
			FDodgePracticePass Pass;
			Pass.Gap = bPerfect ? 0.f : UDodgeScoreKeeper::PerfectGap + 1.f;
			AddPracticePass(Pass);
		}
	}
	ScoreKeeper->RegisterSteelCut(At, Blades, bPerfect, GoldRemaining > 0.f);
	SyncCallouts();
	PlayDodgeSound(this, EDodgeSound::Style, bPerfect ? 0.7f : 0.5f, bPerfect ? 1.35f : 1.15f);
	if (ADodgePlayerController* Controller = Cast<ADodgePlayerController>(UGameplayStatics::GetPlayerController(this, 0)))
	{
		Controller->AddFocus(AcrobaticFocusRefill * FMath::Min(Blades, 2));
		Controller->Rumble(bPerfect ? 0.5f : 0.3f, 0.1f);
	}
	UE_LOG(LogTemp, Display, TEXT("Dodge: %s: %d blade(s) cut"), bPerfect ? TEXT("PERFECT DRAW") : TEXT("STEEL CUT"), Blades);
}

bool ADodgeGameMode::ShowcaseKickBack()
{
	ADodgeCharacter* Player = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Player)
	{
		return false;
	}
	Player->GiveKickBack(GetPowerTuning().KickBackCharges, GetPowerTuning().KickBackSeconds);

	// The free ninja most squarely ahead of the camera, so the weapon flies home into the shot.
	FVector ViewForward = FVector::ForwardVector;
	if (const APlayerCameraManager* Camera = UGameplayStatics::GetPlayerCameraManager(this, 0))
	{
		ViewForward = Camera->GetCameraRotation().Vector();
	}
	ADodgeLauncher* Best = nullptr;
	float BestDot = -2.f;
	for (ADodgeLauncher* Launcher : Launchers)
	{
		if (!Launcher || Launcher->IsCharging() || Launcher->IsStunned())
		{
			continue;
		}
		const float Dot = FVector::DotProduct((Launcher->GetActorLocation() - Player->GetActorLocation()).GetSafeNormal2D(),
			ViewForward.GetSafeNormal2D());
		if (Dot > BestDot)
		{
			BestDot = Dot;
			Best = Launcher;
		}
	}
	if (!Best)
	{
		return false;
	}
	Best->ChargeShot(EDodgeProjectileType::Shuriken, 1.f, 0.6f);
	return true;
}

USoundBase* ADodgeGameMode::PickSound(const UObject* WorldContext, EDodgeSound Sound, float& InOutPitch, ADodgeGameMode*& OutGameMode,
	bool bNoThrottle)
{
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	ADodgeGameMode* GameMode = World ? World->GetAuthGameMode<ADodgeGameMode>() : nullptr;
	OutGameMode = GameMode;
	const int32 Index = static_cast<int32>(Sound);
	if (!GameMode || !GameMode->Sounds.IsValidIndex(Index) || GameMode->Sounds[Index].Takes.IsEmpty())
	{
		return nullptr;
	}
	float& Pitch = InOutPitch;

	// Thin out sounds that come in bursts.
	const double Now = DodgeAutopilot::RealSeconds(); // FPlatformTime::Seconds() unless the trailer autopilot runs.
	const bool bBursty = Sound == EDodgeSound::Throw || Sound == EDodgeSound::Draw || Sound == EDodgeSound::Clang
		|| Sound == EDodgeSound::NearMiss;
	if (bBursty && !bNoThrottle && Now - GameMode->SoundLastPlayedRealTime[Index] < 0.06)
	{
		return nullptr;
	}
	GameMode->SoundLastPlayedRealTime[Index] = Now;

	// World sounds slow down with time; interface sounds do not.
	const bool bInterface = Sound == EDodgeSound::Start || Sound == EDodgeSound::FocusIn || Sound == EDodgeSound::FocusOut
		|| Sound == EDodgeSound::GameOver || Sound == EDodgeSound::Style || Sound == EDodgeSound::Victory || Sound == EDodgeSound::Star;
	if (!bInterface)
	{
		Pitch *= FMath::Clamp(FMath::Sqrt(UGameplayStatics::GetGlobalTimeDilation(World)), 0.5f, 1.f);
		Pitch *= FMath::FRandRange(0.95f, 1.05f); // A little variety on top of the takes.
	}

	// A different take from last time.
	FDodgeSoundTakes& Set = GameMode->Sounds[Index];
	int32 Take = FMath::RandRange(0, Set.Takes.Num() - 1);
	if (Set.Takes.Num() > 1 && Take == Set.LastTake)
	{
		Take = (Take + 1 + FMath::RandRange(0, Set.Takes.Num() - 2)) % Set.Takes.Num();
	}
	Set.LastTake = Take;
	return Set.Takes[Take];
}

void ADodgeGameMode::PlayDodgeSound(const UObject* WorldContext, EDodgeSound Sound, float Volume, float Pitch, bool bNoThrottle)
{
	ADodgeGameMode* GameMode = nullptr;
	if (USoundBase* Picked = PickSound(WorldContext, Sound, Pitch, GameMode, bNoThrottle))
	{
		DodgeAutopilot::LogSound(GameMode, Picked, Volume * GameMode->MasterVolume, Pitch, nullptr); // Trailer sound log (flag only).
		UGameplayStatics::PlaySound2D(GameMode, Picked, Volume * GameMode->MasterVolume, Pitch);
	}
}

void ADodgeGameMode::PlayDodgeSoundAt(const UObject* WorldContext, EDodgeSound Sound, const FVector& Location, float Volume, float Pitch,
	bool bNoThrottle)
{
	ADodgeGameMode* GameMode = nullptr;
	if (USoundBase* Picked = PickSound(WorldContext, Sound, Pitch, GameMode, bNoThrottle))
	{
		DodgeAutopilot::LogSound(GameMode, Picked, Volume * GameMode->MasterVolume, Pitch, &Location); // Trailer sound log (flag only).
		UGameplayStatics::PlaySoundAtLocation(GameMode, Picked, Location, Volume * GameMode->MasterVolume, Pitch, 0.f,
			GameMode->WorldAttenuation);
	}
}

void ADodgeGameMode::FireShowcaseVolley()
{
	const EDodgeProjectileType Types[] = { EDodgeProjectileType::Shuriken, EDodgeProjectileType::Kunai, EDodgeProjectileType::Skimmer, EDodgeProjectileType::Fuma };
	for (int32 Index = 0; Index < static_cast<int32>(UE_ARRAY_COUNT(Types)) && Index < Launchers.Num(); ++Index)
	{
		if (Launchers[Index])
		{
			Launchers[Index]->ChargeShot(Types[Index], 1.f, 0.6f);
		}
	}
}

void ADodgeGameMode::NotifyPlayerHit()
{
	if (bPractice)
	{
		// The close-call meter shows the hit too.
		FDodgePracticePass Pass;
		Pass.Gap = -1.f;
		Pass.bHit = true;
		AddPracticePass(Pass);
	}
	const APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
	ScoreKeeper->RegisterHit(Player ? Player->GetActorLocation() : FVector::ZeroVector, Player != nullptr);
	SyncCallouts();
}

// ---- Score ----------------------------------------------------------------------------------
// The rules live in UDodgeScoreKeeper (DodgeScore.cpp); here the game says what happened.

void ADodgeGameMode::RegisterDodge(bool bAcrobatic, float MeasuredGap)
{
	if (bGameOver)
	{
		return;
	}

	ADodgeCharacter* Player = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	using FDodgeInfo = UDodgeScoreKeeper::FDodgeInfo;
	using EDodgeKind = UDodgeScoreKeeper::EDodgeKind;
	FDodgeInfo Info;
	Info.bGold = GoldRemaining > 0.f;
	Info.bSkating = SkatesRemaining > 0.f; // On the Ice Skates (level 2): ON ICE / CARVE on top.
	if (Player)
	{
		// What the player is doing as the weapon goes past.
		const EDodgeMove Move = Player->GetCurrentMove();
		const bool bFalling = Player->GetCharacterMovement() && Player->GetCharacterMovement()->IsFalling();
		auto Set = [&Info](EDodgeKind Kind, const TCHAR* Name) { Info.Kind = Kind; Info.MoveName = Name; };
		if (!bAcrobatic || Move == EDodgeMove::Stagger)
		{
			Set(EDodgeKind::Sidestep, Move == EDodgeMove::Stagger ? TEXT("LUCKY ESCAPE") : TEXT("SIDESTEP"));
		}
		else if (Move == EDodgeMove::None && Player->GetSecondsSinceRewind() <= DodgeHero::FoxStepSeconds + 0.3f)
		{
			// Tsuki stepped back out of its path a moment ago (the weapon is scored a few frames after it passes).
			Set(EDodgeKind::Acrobatic, TEXT("FOX STEP"));
			Info.bFoxStep = true;
		}
		else
		{
			switch (Move)
			{
			case EDodgeMove::Roll:      Set(EDodgeKind::Ground, TEXT("DIVE ROLL")); break;
			case EDodgeMove::Slide:     Set(EDodgeKind::Ground, TEXT("SLIDE UNDER")); break;
			case EDodgeMove::Escape:    Set(EDodgeKind::Ground, TEXT("LOW ESCAPE")); break;
			case EDodgeMove::Flip:      Set(EDodgeKind::Acrobatic, TEXT("FRONT FLIP")); break;
			case EDodgeMove::BackFlip:  Set(EDodgeKind::Acrobatic, TEXT("BACKFLIP")); break;
			case EDodgeMove::Corkscrew: Set(EDodgeKind::Acrobatic, TEXT("AERIAL ESCAPE")); break;
			case EDodgeMove::Cartwheel: Set(EDodgeKind::Acrobatic, TEXT("CARTWHEEL")); break;
			// The light moves: a boxer's slip off the line (or the sway back), and a weapon over him as he lands hard.
			case EDodgeMove::Slip:
				Set(EDodgeKind::Ground, Player->GetCurrentSlip() == EDodgeSlip::Back ? TEXT("STEP BACK") : TEXT("SLIP"));
				break;
			case EDodgeMove::Landing:   Set(EDodgeKind::Ground, TEXT("HARD LANDING")); break;
			// The standing dodges (hold L2): how far the feet moved decides the style bonus (DodgeScore.cpp).
			case EDodgeMove::Stand:
				Set(EDodgeKind::Stand, ADodgeCharacter::GetStandName(Player->GetCurrentStand()));
				Info.StandTravel = Player->GetStandTravel();
				Info.bStandGlide = Player->IsGliding();
				break;
			case EDodgeMove::Combo:
			{
				if (Player->IsTaunting())
				{
					// The taunt is no combo: its own kind and points, and its own bit in the combo mask.
					Info.Kind = EDodgeKind::Showboat;
					Info.MoveName = ADodgeCharacter::GetComboName(EDodgeCombo::Taunt);
					Info.ComboIndex = static_cast<int32>(EDodgeCombo::Taunt);
					break;
				}
				Info.Kind = EDodgeKind::ComboMove;
				Info.MoveName = LastAnnouncedMove.IsEmpty() ? FString(TEXT("COMBO MOVE")) : LastAnnouncedMove;
				for (int32 Index = 0; Index < static_cast<int32>(EDodgeCombo::Count); ++Index)
				{
					if (Info.MoveName == ADodgeCharacter::GetComboName(static_cast<EDodgeCombo>(Index)))
					{
						Info.ComboIndex = Index;
					}
				}
				break;
			}
			default:
			{
				// Dodging but between moves: in the air from a jump, or a move that has just ended (a standing dodge
				// that ended a moment ago still counts as one: the weapon is scored a few frames after it passed).
				EDodgeStand Recent = EDodgeStand::SwayLeft;
				float RecentTravel = 0.f;
				if (!bFalling && Player->GetRecentStand(Recent, RecentTravel))
				{
					Set(EDodgeKind::Stand, ADodgeCharacter::GetStandName(Recent));
					Info.StandTravel = RecentTravel;
					Info.bStandGlide = Recent == EDodgeStand::GlideLeft || Recent == EDodgeStand::GlideRight;
					break;
				}
				Set(bFalling ? EDodgeKind::Air : EDodgeKind::Ground, bFalling ? TEXT("AIR DODGE") : TEXT("QUICK DODGE"));
				break;
			}
			}
		}

		// The acrobatics added on 25 Dec 2026 play in place of a move's usual clip: their own names.
		if (const TCHAR* Variant = Player->GetMoveVariantName(); Variant && (Info.Kind == EDodgeKind::Acrobatic || Info.Kind == EDodgeKind::Ground))
		{
			Info.MoveName = Variant;
		}

		// How close it was: the weapon that has just gone past, measured where its line came nearest the body.
		const FVector Body = Player->GetActorLocation();
		float BestGap = -1.f;
		for (const TWeakObjectPtr<ADodgeProjectile>& Entry : Projectiles)
		{
			const ADodgeProjectile* Weapon = Entry.Get();
			if (!Weapon)
			{
				continue;
			}
			const FVector Velocity = Weapon->GetVelocity();
			if (Weapon->IsIncoming() || Velocity.SizeSquared() < 1.f)
			{
				continue;
			}
			const float SecondsSinceClosest = -FVector::DotProduct(Body - Weapon->GetActorLocation(), Velocity) / Velocity.SizeSquared();
			if (SecondsSinceClosest < 0.f || SecondsSinceClosest > 0.25f)
			{
				continue;
			}
			const FVector Closest = Weapon->GetActorLocation() - Velocity * SecondsSinceClosest;
			const float Gap = FMath::Max(0.f, Player->GetGapToSphere(Closest, ADodgeProjectile::GetRadius(Weapon->GetType())));
			if (Gap < ADodgeProjectile::NearMissGap + 40.f && (BestGap < 0.f || Gap < BestGap))
			{
				BestGap = Gap;
				Info.Location = Closest;
				Info.bHasLocation = true;
			}
		}
		Info.Gap = MeasuredGap >= 0.f ? MeasuredGap : BestGap;
		if (!Info.bHasLocation)
		{
			Info.Location = Body + FVector(0.f, 0.f, 90.f);
			Info.bHasLocation = true;
		}
	}

	ScoreKeeper->RegisterDodge(Info);
	SyncCallouts();

	const int32 Multiplier = ScoreKeeper->GetMultiplier();
	const bool bPerfect = Info.Gap >= 0.f && Info.Gap < UDodgeScoreKeeper::PerfectGap;
	if (bAcrobatic && Info.Kind != EDodgeKind::Sidestep)
	{
		PlayDodgeSound(this, EDodgeSound::Style, 0.55f, FMath::Min(1.f + 0.07f * (Multiplier - 1), 1.6f));
		// Gold sparkles burst off the player, more the higher the multiplier.
		if (Player)
		{
			DodgeFX::Sparks(this, Player->GetActorLocation(), FVector::UpVector, FLinearColor(1.f, 0.75f, 0.2f),
				FMath::Min(8 + 2 * Multiplier + (bPerfect ? 6 : 0), 26), 650.f, 0.8f);
		}
		if (ADodgePlayerController* Controller = Cast<ADodgePlayerController>(UGameplayStatics::GetPlayerController(this, 0)))
		{
			Controller->AddFocus(AcrobaticFocusRefill);
		}
	}
	else if (bPerfect)
	{
		PlayDodgeSound(this, EDodgeSound::Style, 0.4f, 1.25f);
	}
}

void ADodgeGameMode::RegisterOutrun(const FVector& Where, bool bIcicle)
{
	if (bGameOver)
	{
		return;
	}
	if (bPractice)
	{
		// The close-call meter shows it as its own kind of pass (lime TOO FAST), not as a 0 cm perfect.
		FDodgePracticePass Pass;
		Pass.Gap = 0.f;
		Pass.bOutran = true;
		Pass.bIcicle = bIcicle;
		AddPracticePass(Pass);
	}
	const ADodgeCharacter* Player = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	using FDodgeInfo = UDodgeScoreKeeper::FDodgeInfo;
	FDodgeInfo Info;
	Info.Kind = UDodgeScoreKeeper::EDodgeKind::Outrun;
	Info.Gap = 0.f;
	Info.bGold = GoldRemaining > 0.f;
	Info.Location = Where;
	Info.bHasLocation = true;
	const EDodgeMove Move = Player ? Player->GetCurrentMove() : EDodgeMove::None;
	Info.MoveName = bIcicle ? TEXT("ICICLE") : TEXT("AFTERIMAGE");
	ScoreKeeper->RegisterDodge(Info);
	SyncCallouts();
	UE_LOG(LogTemp, Display, TEXT("Dodge: TOO FAST: %s passed through the afterimage (move %d, speed %.0f)"), bIcicle ? TEXT("icicle") : TEXT("weapon"),
		static_cast<int32>(Move), Player ? Player->GetVelocity().Size2D() : 0.f);
}

int32 ADodgeGameMode::GetStyleScore() const
{
	return ScoreKeeper ? ScoreKeeper->GetScore() : 0;
}

int32 ADodgeGameMode::GetCombo() const
{
	return ScoreKeeper ? ScoreKeeper->GetChain() : 0;
}

int32 ADodgeGameMode::GetBestStyleScore() const
{
	const UDodgeProfileSubsystem* Profiles = GetProfiles();
	return Profiles ? Profiles->GetActiveProfile().BestScore : 0;
}

UDodgeProfileSubsystem* ADodgeGameMode::GetProfiles() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	return GameInstance ? GameInstance->GetSubsystem<UDodgeProfileSubsystem>() : nullptr;
}

void ADodgeGameMode::AnnounceMove(const TCHAR* Name)
{
	LastAnnouncedMove = Name;
	ScoreKeeper->RegisterMove(Name);
	SyncCallouts();
}

void ADodgeGameMode::SyncCallouts()
{
	// The old callout list under the score, made from the score keeper's events (the events are what counts).
	// Read in place (this runs every frame): only the events newer than the last one mirrored, from the last 30 s.
	const TArray<FDodgeScoreEvent>& Events = ScoreKeeper->GetEvents();
	int32 First = Events.Num();
	while (First > 0 && Events[First - 1].Serial > LastCalloutSerial)
	{
		--First;
	}
	const double Now = DodgeAutopilot::RealSeconds(); // FPlatformTime::Seconds() unless the trailer autopilot runs.
	for (int32 Index = First; Index < Events.Num(); ++Index)
	{
		const FDodgeScoreEvent& Event = Events[Index];
		if (Event.Serial <= LastCalloutSerial || Now - Event.RealTime > 30.f)
		{
			continue;
		}
		LastCalloutSerial = Event.Serial;
		if (Event.Kind == EDodgeScoreEventKind::Info)
		{
			continue; // Came from AddCallout, which has listed it already.
		}
		if (Event.Kind == EDodgeScoreEventKind::Multiplier && Event.Detail != TEXT("CHAIN FADING"))
		{
			PlayDodgeSound(this, EDodgeSound::Style, 0.5f, FMath::Min(1.1f + 0.06f * Event.Multiplier, 1.7f));
		}
		FDodgeCallout Callout;
		Callout.Text = UDodgeScoreKeeper::FormatCallout(Event);
		Callout.Color = Event.Color;
		Callout.RealTime = Event.RealTime;
		Callouts.Add(Callout);
		if (Callouts.Num() > 4)
		{
			Callouts.RemoveAt(0);
		}
	}
}

void ADodgeGameMode::FinishScoring(bool bCleared)
{
	if (bScoringFinished || bPractice)
	{
		return; // Practice is never scored (and never reaches here: it has no end).
	}
	bScoringFinished = true;
	const ADodgeCharacter* Player = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	ScoreKeeper->FinishRound(bCleared, Player ? Player->GetLives() : 0, Player ? Player->GetMaxLives() : 3, SurvivalTime,
		bCleared ? Stars : 0, LifeBonusPoints, GetLevelName());
	// The profile learns which level it was (clearing level N opens level N + 1).
	FDodgeRoundStats RoundStats = ScoreKeeper->GetRoundStats();
	RoundStats.LevelNumber = GetLevelNumber();
	RoundStats.Hero = static_cast<int32>(Player ? Player->GetHero() : EDodgeHero::James);

	UDodgeProfileSubsystem* Profiles = GetProfiles();
	const float PreviousBestTime = Profiles ? Profiles->GetActiveProfile().BestTime : 0.f;
	const int32 PreviousBestStars = Profiles ? Profiles->GetActiveProfile().BestStars : 0;
	if (Profiles)
	{
		const FDodgeRoundRewards& Rewards = Profiles->ApplyRound(RoundStats);
		ScoreKeeper->SetRoundPlacement(Rewards.bNewHighScore, Rewards.LeaderboardRank);
		bNewBest = Rewards.bNewHighScore || (bCleared ? Stars > PreviousBestStars : SurvivalTime > PreviousBestTime);
	}
	SyncCallouts();
}

void ADodgeGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	// The score's hero rules (James's flow) follow the hero being played; picked on the select screen before the round.
	if (const ADodgeCharacter* Hero = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0)))
	{
		if (ScoreKeeper->GetHero() != static_cast<int32>(Hero->GetHero()))
		{
			ScoreKeeper->SetHero(static_cast<int32>(Hero->GetHero()));
		}
	}

	// Profiling mark for bullet time (a dodge moment) ending; its start is marked where it is triggered
	// (ADodgePlayerController::TriggerDodgeCam), on the exact frame.
	if (const ADodgePlayerController* Controller = Cast<ADodgePlayerController>(UGameplayStatics::GetPlayerController(this, 0)))
	{
		const bool bBulletTime = Controller->GetDodgeCamBlend() > 0.f;
		if (bBulletTime != bWasBulletTime)
		{
			bWasBulletTime = bBulletTime;
			if (!bBulletTime)
			{
				MarkEvent(TEXT("BulletTime Out"));
			}
		}
	}

	// Level 2: the braziers flicker, the icicles fall (only during a wave), and the -DodgeArenaTour camera tour.
	if (LevelNumber == 2)
	{
		UpdateSnowArena(DeltaSeconds);
	}
	UpdateArenaTour(static_cast<float>(FApp::GetDeltaTime()));

	// Super Speed, Still Water, Thunder Clap, Cloud Step: before the early outs, so a freeze always runs out (and the
	// power showcase, outside a round, still times them).
	UpdateNewPowers(DeltaSeconds);

	// Practice: its own throws, no waves and no end (DodgeGameModePractice.cpp). Before the showcase's early out, so the
	// practice showcase plays it too.
	if (bPractice)
	{
		TickPractice(DeltaSeconds);
		return;
	}

	// Game time, so it runs slower while the player is using Focus.
	if (bGameOver || bWaitingToStart || (bShowcase && !bShowcaseLevel))
	{
		// Shadow Clone: the showcase recordings leave decoys by hand outside a round; weapons still burst them.
		if (bShowcase && !bGameOver && !Clones.IsEmpty())
		{
			UpdateShadowClones(DeltaSeconds);
		}
		return;
	}
	SurvivalTime += DeltaSeconds;
	PhaseTime += DeltaSeconds;
	GoldRemaining = FMath::Max(0.f, GoldRemaining - DeltaSeconds);
	SmokeRemaining = FMath::Max(0.f, SmokeRemaining - DeltaSeconds);
	UpdateShadowClones(DeltaSeconds);
	Pickups.RemoveAll([](const TObjectPtr<ADodgePickup>& Pickup) { return !IsValid(Pickup); });
	ScoreKeeper->Tick(DeltaSeconds, Phase == EDodgePhase::Wave);
	SyncCallouts();

	switch (Phase)
	{
	case EDodgePhase::GetReady:
		if (PhaseTime >= StartDelay)
		{
			StartWave(0);
		}
		break;
	case EDodgePhase::Wave:
		// A power-up every so often, one at a time.
		PowerUpCountdown -= DeltaSeconds;
		if (PowerUpCountdown <= 0.f && Pickups.IsEmpty() && GetPhaseTimeLeft() > 4.f)
		{
			SpawnPickup();
			PowerUpCountdown = FMath::FRandRange(PowerUpInterval.X, PowerUpInterval.Y);
		}
		if (LevelNumber == 2 && !IsStillWater())
		{
			UpdateIcicles(DeltaSeconds);
		}
		if (PhaseTime >= GetWave().Seconds)
		{
			EndWave();
		}
		break;
	case EDodgePhase::Break:
		if (PhaseTime >= BreakSeconds)
		{
			StartWave(WaveIndex + 1);
		}
		break;
	default:
		break;
	}
}

void ADodgeGameMode::RestartPlayer(AController* NewPlayer)
{
	if (!NewPlayer)
	{
		return;
	}
	// Always start in the middle of the arena, whatever the level contains.
	RestartPlayerAtTransform(NewPlayer, FTransform(FRotator::ZeroRotator, FVector(0.f, 0.f, DodgeArena::FloorTopZ + 100.f)));
}

void ADodgeGameMode::NotifyPlayerDied()
{
	if (bGameOver || bPractice)
	{
		return; // Practice has no game over (the last life refills, see ADodgeCharacter::TryTakeHit).
	}

	bGameOver = true;
	Phase = EDodgePhase::Failed;
	GameOverRealTime = GetWorld()->GetRealTimeSeconds();
	PlayDodgeSound(this, EDodgeSound::GameOver);
	GetWorldTimerManager().ClearTimer(VolleyTimer);
	EndNewPowers();
	FinishScoring(false);
}

float ADodgeGameMode::GetBestTime() const
{
	const UDodgeProfileSubsystem* Profiles = GetProfiles();
	return Profiles ? Profiles->GetActiveProfile().BestTime : 0.f;
}

float ADodgeGameMode::GetSecondsSinceGameOver() const
{
	return bGameOver ? static_cast<float>(GetWorld()->GetRealTimeSeconds() - GameOverRealTime) : 0.f;
}

void ADodgeGameMode::SpawnLaunchers()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// A ring of launchers just inside the walls, all facing the middle.
	const float Radius = ArenaHalfSize - 150.f;
	const float AngleStep = 360.f / FMath::Max(1, LauncherCount);
	for (int32 Index = 0; Index < LauncherCount; ++Index)
	{
		const float Angle = FMath::DegreesToRadians(AngleStep * Index + AngleStep * 0.5f);
		const FVector Location(Radius * FMath::Cos(Angle), Radius * FMath::Sin(Angle), DodgeArena::FloorTopZ);
		const FRotator Facing(0.f, (-Location).Rotation().Yaw, 0.f);

		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (ADodgeLauncher* Launcher = World->SpawnActor<ADodgeLauncher>(ADodgeLauncher::StaticClass(), Location, Facing, Params))
		{
			Launchers.Add(Launcher);
		}
	}
}

float ADodgeGameMode::GetDifficulty() const
{
	const FDodgeWave& Wave = GetWave();
	const float Through = Phase == EDodgePhase::Wave ? FMath::Clamp(PhaseTime / FMath::Max(Wave.Seconds, 1.f), 0.f, 1.f) : 0.f;
	return FMath::Lerp(Wave.StartDifficulty, Wave.EndDifficulty, Through);
}

void ADodgeGameMode::ScheduleNextVolley()
{
	const float Difficulty = GetDifficulty();
	const float Interval = FMath::Lerp(1.5f, 0.45f, Difficulty) * FMath::FRandRange(0.8f, 1.2f);
	GetWorldTimerManager().SetTimer(VolleyTimer, this, &ADodgeGameMode::FireVolley, Interval, false);
}

void ADodgeGameMode::FireVolley()
{
	if (bGameOver || Phase != EDodgePhase::Wave)
	{
		return;
	}

	const float Difficulty = GetDifficulty();
	const int32 MaxShots = 1 + FMath::FloorToInt(Difficulty * 3.f);        // 1 at the start, up to 4.
	const int32 Shots = FMath::RandRange(FMath::Max(1, MaxShots - 1), MaxShots);
	const float WindUp = FMath::Lerp(0.8f, 0.4f, Difficulty);                // Less warning as it gets harder.
	const float SpeedMultiplier = FMath::Lerp(1.f, 1.7f, Difficulty);

	TArray<ADodgeLauncher*> Ready;
	for (ADodgeLauncher* Launcher : Launchers)
	{
		if (Launcher && !Launcher->IsCharging())
		{
			Ready.Add(Launcher);
		}
	}

	// Shuffle, then let the first few fire, slightly staggered.
	for (int32 Index = Ready.Num() - 1; Index > 0; --Index)
	{
		Ready.Swap(Index, FMath::RandRange(0, Index));
	}
	for (int32 Index = 0; Index < Shots && Index < Ready.Num(); ++Index)
	{
		Ready[Index]->ChargeShot(PickProjectileType(), SpeedMultiplier, WindUp + Index * 0.15f);
	}

	ScheduleNextVolley();
}

EDodgeProjectileType ADodgeGameMode::PickProjectileType() const
{
	// Each wave adds a weapon: wave 1 shuriken and kunai, wave 2 skimmers, wave 3 the fuma.
	const int32 Kinds = GetWave().WeaponKinds;
	const float Roll = FMath::FRand();
	if (Kinds >= 4 && Roll < 0.15f)
	{
		return EDodgeProjectileType::Fuma;
	}
	if (Kinds >= 3 && Roll < 0.42f)
	{
		return EDodgeProjectileType::Skimmer;
	}
	if (Kinds >= 2 && Roll < 0.7f)
	{
		return EDodgeProjectileType::Kunai;
	}
	return EDodgeProjectileType::Shuriken;
}

// ---- For the HUD's menus ----------------------------------------------------------------------

void ADodgeGameMode::RequestTitleScreen()
{
	GHasStartedARound = false;
	GPracticeOnLoad = false;
}

void ADodgeGameMode::RequestRoundOnLoad()
{
	GHasStartedARound = true;
	GPracticeOnLoad = false;
}

void ADodgeGameMode::RequestPracticeOnLoad()
{
	GPracticeOnLoad = true;
}

FString ADodgeGameMode::GetLevelTitle(int32 Number)
{
	return Number == 2 ? TEXT("THE FROZEN PASS") : TEXT("THE COURTYARD");
}

int32 ADodgeGameMode::GetHighestPlayableLevel() const
{
	const UDodgeProfileSubsystem* Profiles = GetProfiles();
	const int32 Cleared = Profiles ? Profiles->GetActiveProfile().HighestLevelCleared : 0;
	return FMath::Clamp(FMath::Max(Cleared + 1, LevelNumber), 1, LevelCount);
}

// ---- Perks ------------------------------------------------------------------------------------

FDodgePowerTuning ADodgeGameMode::GetPowerTuning() const
{
	const UDodgeProfileSubsystem* Profiles = GetProfiles();
	return Profiles ? Profiles->GetActivePowerTuning() : FDodgePowerTuning();
}

// ---- Victory ----------------------------------------------------------------------------------

bool ADodgeGameMode::IsVictoryPlaying() const
{
	return IsValid(Victory) && Victory->IsPlaying();
}

bool ADodgeGameMode::SkipVictory()
{
	return IsValid(Victory) && Victory->Skip();
}

// ---- Shadow Clone -----------------------------------------------------------------------------

void ADodgeGameMode::SpawnShadowClone()
{
	ADodgeCharacter* Player = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Player || !Player->GetSkin())
	{
		return;
	}
	// Three at most: the oldest goes first.
	Clones.RemoveAll([](const TObjectPtr<ADodgeShadowClone>& Clone) { return !IsValid(Clone) || Clone->IsPopped(); });
	while (Clones.Num() >= 3)
	{
		Clones[0]->Pop(false);
		Clones.RemoveAt(0);
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	MarkEvent(TEXT("CloneSpawn"));
	if (ADodgeShadowClone* Clone = GetWorld()->SpawnActor<ADodgeShadowClone>(ADodgeShadowClone::StaticClass(), Player->GetActorTransform(), Params))
	{
		// Aimed at like James: the middle of the body, where it stood (a leap's height counts).
		Clone->Setup(Player->GetSkin(), Player->GetActorLocation(), 3.f);
		Clones.Add(Clone);
		if (LevelNumber == 2)
		{
			JoinCharacterLights(Clone); // Its body is made in Setup, after the spawn handler has run.
		}
	}
}

void ADodgeGameMode::PopAllClones()
{
	for (ADodgeShadowClone* Clone : Clones)
	{
		if (IsValid(Clone))
		{
			Clone->Pop(false);
		}
	}
	Clones.Reset();
	CloneRemaining = 0.f;
}

bool ADodgeGameMode::PickDecoyTarget(FVector& OutTarget)
{
	Clones.RemoveAll([](const TObjectPtr<ADodgeShadowClone>& Clone) { return !IsValid(Clone) || Clone->IsPopped(); });
	if (Clones.IsEmpty() || bGameOver || FMath::FRand() >= 0.5f)
	{
		return false;
	}
	// The newest double is the likeliest (it is where James just was).
	int32 Pick = Clones.Num() - 1;
	if (Clones.Num() > 1 && FMath::FRand() < 0.35f)
	{
		Pick = FMath::RandRange(0, Clones.Num() - 2);
	}
	OutTarget = Clones[Pick]->GetAimPoint();
	return true;
}

void ADodgeGameMode::UpdateShadowClones(float DeltaSeconds)
{
	Clones.RemoveAll([](const TObjectPtr<ADodgeShadowClone>& Clone) { return !IsValid(Clone) || Clone->IsPopped(); });
	ADodgeCharacter* Player = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	const float PlayerDelta = DeltaSeconds * (Player ? Player->CustomTimeDilation : 1.f);
	CloneRemaining = FMath::Max(0.f, CloneRemaining - DeltaSeconds);

	// Every new move (not a plain jump, not a stagger) leaves a double, posed a moment into it.
	const uint8 Move = Player ? static_cast<uint8>(Player->GetCurrentMove()) : 0;
	const bool bDodgeMove = Move != static_cast<uint8>(EDodgeMove::None) && Move != static_cast<uint8>(EDodgeMove::Stagger);
	if (CloneRemaining > 0.f && bDodgeMove && Move != CloneLastMove)
	{
		CloneSnapshotIn = 0.12f;
	}
	CloneLastMove = Move;
	if (CloneSnapshotIn >= 0.f)
	{
		CloneSnapshotIn -= PlayerDelta;
		if (CloneSnapshotIn < 0.f && CloneRemaining > 0.f)
		{
			SpawnShadowClone();
		}
	}

	// A weapon going through a double bursts it: a decoy.
	if (Clones.IsEmpty())
	{
		return;
	}
	for (int32 WeaponIndex = 0; WeaponIndex < Projectiles.Num(); ++WeaponIndex)
	{
		const ADodgeProjectile* Weapon = Projectiles[WeaponIndex].Get();
		if (!IsValid(Weapon))
		{
			continue;
		}
		const FVector Velocity = Weapon->GetVelocity();
		if (Velocity.SizeSquared() < 100.f * 100.f)
		{
			continue;
		}
		const FVector To = Weapon->GetActorLocation();
		const FVector From = To - Velocity * DeltaSeconds;
		const float Reach = 45.f + ADodgeProjectile::GetRadius(Weapon->GetType());
		for (int32 Index = Clones.Num() - 1; Index >= 0; --Index)
		{
			ADodgeShadowClone* Clone = Clones[Index];
			FVector Bottom, Top;
			Clone->GetBodyLine(Bottom, Top);
			FVector OnPath, OnBody;
			FMath::SegmentDistToSegmentSafe(From, To, Bottom, Top, OnPath, OnBody);
			if (FVector::DistSquared(OnPath, OnBody) < Reach * Reach && Clone->GetAge() > 0.1f)
			{
				Clone->Pop(true);
				Clones.RemoveAt(Index);
				if (!bGameOver)
				{
					ScoreKeeper->RegisterDecoy(OnBody, GoldRemaining > 0.f);
					SyncCallouts();
					PlayDodgeSound(this, EDodgeSound::Style, 0.45f, 0.9f);
				}
			}
		}
	}
}
