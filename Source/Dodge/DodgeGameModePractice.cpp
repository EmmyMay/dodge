// Practice mode (24 Dec 2026): the level's set with the throws the PRACTICE SETUP screen chose, no waves and no end.
// Nothing here is scored: FinishScoring never runs in practice, and the profile refuses rounds while it runs
// (UDodgeProfileSubsystem::SetPracticeActive). The only thing practice saves is the move drills' progress.

#include "DodgeGameMode.h"

#include "DodgeCharacter.h"
#include "DodgeLauncher.h"
#include "DodgePlayerController.h"
#include "DodgeProfile.h"
#include "DodgeScore.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"

namespace
{
	/** Passes wider than this were never aimed at him (a decoy's, a throw at the far side): not shown. */
	constexpr float PracticeWidestPass = 400.f;
}

void ADodgeGameMode::BeginPractice()
{
	if (bGameOver)
	{
		return;
	}
	GetWorldTimerManager().ClearTimer(VolleyTimer);
	FDodgePracticeOptions& Options = DodgePractice::Options();
	Options.Level = LevelNumber;
	bPractice = true;
	bWaitingToStart = false;
	SurvivalTime = 0.f;
	ScoreKeeper->ResetRound();
	bScoringFinished = true; // Belt and braces: practice is never scored.
	Phase = EDodgePhase::Wave;
	PracticeVolleyIn = 1.4f;
	// The first power-up a few seconds in, as in a round (sooner at a faster drop rate).
	PracticeDropIn = FMath::Min(6.f, Options.GetDropInterval(PowerUpInterval).X);
	IcicleCountdown = 2.5f;
	IciclePatternCount = 0;
	PracticePasses.Reset();
	PracticePassCount = 0;
	PracticeHitCount = 0;
	PracticeRefills = 0;
	PracticeBestGap = -1.f;
	LastDrillDone = -1;
	LastDrillRealTime = -100.0;
	ApplyPracticeOptions();
	if (UDodgeProfileSubsystem* Profiles = GetProfiles())
	{
		Profiles->SetPracticeActive(true);
	}
	ShowBanner(TEXT("PRACTICE"), FString::Printf(TEXT("%s  \u00B7  nothing here counts"), *GetLevelName()));
	PlayDodgeSound(this, EDodgeSound::Start, 0.7f, 0.9f);
	MarkEvent(TEXT("PracticeStart"));
	UE_LOG(LogTemp, Display, TEXT("Dodge practice: started on level %d (throwing %d, weapons %d, rate %s, %d ninjas, icicles %d, speed %s, no damage %d, unlimited focus %d, power-ups %s at %s, %d may drop)"),
		LevelNumber, Options.bThrowing ? 1 : 0, Options.CountWeapons(), FDodgePracticeOptions::GetRateName(Options.Rate), Options.GetNinjaCount(),
		Options.bIcicles ? 1 : 0, FDodgePracticeOptions::GetSpeedName(Options.Speed), Options.bNoDamage ? 1 : 0, Options.bUnlimitedFocus ? 1 : 0,
		FDodgePracticeOptions::GetPowerModeName(Options.PowerMode), FDodgePracticeOptions::GetDropRateName(Options.DropRate), Options.CountDrops());
}

void ADodgeGameMode::EndPractice()
{
	if (!bPractice)
	{
		return;
	}
	bPractice = false;
	if (UDodgeProfileSubsystem* Profiles = GetProfiles())
	{
		Profiles->SetPracticeActive(false);
	}
}

void ADodgeGameMode::StartPracticeFromSetup()
{
	const FDodgePracticeOptions& Options = DodgePractice::Options();
	const int32 Level = Options.Level > 0 ? FMath::Clamp(Options.Level, 1, LevelCount) : LevelNumber;
	if (Level == LevelNumber && (bWaitingToStart || bPractice || (bShowcase && !bGameOver)))
	{
		if (bPractice)
		{
			ApplyPracticeOptions();
		}
		else
		{
			BeginPractice();
		}
		return;
	}
	// Another level: load it, straight into practice.
	RequestPracticeOnLoad();
	StartLevel(Level);
}

void ADodgeGameMode::ApplyPracticeOptions()
{
	if (!bPractice)
	{
		return;
	}
	const FDodgePracticeOptions& Options = DodgePractice::Options();
	// The throw rate also picks which wave's icicles and music it feels like (slow: the first wave, frantic: the last).
	const int32 Waves = GetWaveCount();
	WaveIndex = FMath::Clamp(FMath::RoundToInt(Options.Rate / 3.f * (Waves - 1)), 0, Waves - 1);
	// Halfway through that wave, held there: the icicles' timing reads the wave's clock.
	PhaseTime = GetWave().Seconds * 0.5f;
	PracticeVolleyIn = FMath::Min(PracticeVolleyIn, 1.f);
	// A faster drop rate takes hold now, not after the slow wait already running.
	PracticeDropIn = FMath::Min(PracticeDropIn, Options.GetDropInterval(PowerUpInterval).Y);
}

void ADodgeGameMode::TogglePracticeThrowing()
{
	if (!bPractice)
	{
		return;
	}
	FDodgePracticeOptions& Options = DodgePractice::Options();
	Options.bThrowing = !Options.bThrowing;
	PracticeVolleyIn = 0.8f;
	AddCallout(Options.bThrowing ? TEXT("THROWING ON") : TEXT("THROWING OFF"), Options.bThrowing ? FLinearColor(1.f, 0.75f, 0.2f) : FLinearColor(0.75f, 0.8f, 0.9f));
	PlayDodgeSound(this, Options.bThrowing ? EDodgeSound::FocusIn : EDodgeSound::FocusOut, 0.5f, 1.2f);
}

bool ADodgeGameMode::GivePracticePower(EDodgePower Power)
{
	if (!bPractice || Power == EDodgePower::Count || !CanGivePracticePower(Power) || !DodgePractice::Options().OnDemandOn())
	{
		return false;
	}
	CollectPower(Power); // Exactly as if he had run through it (never scored: practice has no end).
	return true;
}

void ADodgeGameMode::StartRealRoundFromPractice()
{
	// The real round goes only where the profile may go: practising a level it has not opened yet starts the highest open one.
	const UDodgeProfileSubsystem* Profiles = GetProfiles();
	const int32 Open = FMath::Clamp((Profiles ? Profiles->GetActiveProfile().HighestLevelCleared : 0) + 1, 1, LevelCount);
	EndPractice();
	RequestRoundOnLoad();
	StartLevel(FMath::Min(LevelNumber, Open));
}

void ADodgeGameMode::QuitPracticeToTitle()
{
	// Back to the title on a level the profile has opened (the title's level picker trusts the level loaded).
	const UDodgeProfileSubsystem* Profiles = GetProfiles();
	const int32 Open = FMath::Clamp((Profiles ? Profiles->GetActiveProfile().HighestLevelCleared : 0) + 1, 1, LevelCount);
	EndPractice();
	RequestTitleScreen();
	StartLevel(FMath::Min(LevelNumber, Open));
}

int64 ADodgeGameMode::GetPracticeDrills() const
{
	const UDodgeProfileSubsystem* Profiles = GetProfiles();
	return Profiles ? Profiles->GetActiveProfile().PracticeDrillsMask : SessionDrills;
}

void ADodgeGameMode::NotePracticePass(float Gap, bool bIcicle)
{
	if (!bPractice || Gap > PracticeWidestPass)
	{
		return;
	}
	FDodgePracticePass Pass;
	Pass.Gap = FMath::Max(Gap, 0.f);
	Pass.bIcicle = bIcicle;
	AddPracticePass(Pass);
}

void ADodgeGameMode::AddPracticePass(const FDodgePracticePass& InPass)
{
	FDodgePracticePass Pass = InPass;
	Pass.RealTime = GetWorld()->GetRealTimeSeconds();
	if (Pass.bHit)
	{
		++PracticeHitCount;
	}
	else
	{
		++PracticePassCount;
		if (!Pass.bOutran) // Through the afterimage: no distance (it would read as a 0 cm "closest").
		{
			PracticeBestGap = PracticeBestGap < 0.f ? Pass.Gap : FMath::Min(PracticeBestGap, Pass.Gap);
		}
	}
	PracticePasses.Add(Pass);
	if (PracticePasses.Num() > PracticePassMemory)
	{
		PracticePasses.RemoveAt(0);
	}
}

void ADodgeGameMode::TickPractice(float DeltaSeconds)
{
	SurvivalTime += DeltaSeconds;
	GoldRemaining = FMath::Max(0.f, GoldRemaining - DeltaSeconds);
	SmokeRemaining = FMath::Max(0.f, SmokeRemaining - DeltaSeconds);
	UpdateShadowClones(DeltaSeconds);
	Pickups.RemoveAll([](const TObjectPtr<ADodgePickup>& Pickup) { return !IsValid(Pickup); });
	// The chain and multiplier still run, so the pop-ups teach what scores; the total is never kept.
	ScoreKeeper->Tick(DeltaSeconds, true);
	SyncCallouts();
	UpdatePracticeDrills();
	UpdatePracticeDrops(DeltaSeconds); // With throwing on or off: the power-ups are there to be tried.

	const FDodgePracticeOptions& Options = DodgePractice::Options();
	if (!Options.bThrowing || IsStillWater())
	{
		return;
	}
	PracticeVolleyIn -= DeltaSeconds;
	if (PracticeVolleyIn <= 0.f)
	{
		FirePracticeVolley();
	}
	if (LevelNumber == 2 && Options.bIcicles)
	{
		PhaseTime = GetWave().Seconds * 0.5f; // Held halfway (see ApplyPracticeOptions).
		UpdateIcicles(DeltaSeconds);
	}
}

int32 ADodgeGameMode::GetPickupsOnFloor() const
{
	int32 Count = 0;
	for (const TObjectPtr<ADodgePickup>& Pickup : Pickups)
	{
		Count += IsValid(Pickup) ? 1 : 0;
	}
	return Count;
}

void ADodgeGameMode::UpdatePracticeDrops(float DeltaSeconds)
{
	const FDodgePracticeOptions& Options = DodgePractice::Options();
	if (!Options.DropsOn() || Options.CountDrops() == 0)
	{
		return;
	}
	// As a round's wave does (one every 8 to 12 s, one at a time), at the chosen rate; the faster rates let a few lie
	// on the floor at once, or a missed one would hold the next back.
	PracticeDropIn -= DeltaSeconds;
	if (PracticeDropIn > 0.f || GetPickupsOnFloor() >= Options.GetMaxDropsAtOnce())
	{
		return;
	}
	const FVector2D Interval = Options.GetDropInterval(PowerUpInterval);
	PracticeDropIn = FMath::FRandRange(Interval.X, Interval.Y);
	const int32 Before = GetPickupsOnFloor();
	SpawnPickup();
	if (GetPickupsOnFloor() > Before)
	{
		UE_LOG(LogTemp, Display, TEXT("Dodge practice: a power-up dropped in: %s (%s, next in %.1f s, %d on the floor)"), ADodgePickup::GetName(LastPower),
			FDodgePracticeOptions::GetDropRateName(Options.DropRate), PracticeDropIn, GetPickupsOnFloor());
	}
}

void ADodgeGameMode::FirePracticeVolley()
{
	const FDodgePracticeOptions& Options = DodgePractice::Options();
	const float Difficulty = Options.GetDifficulty();
	PracticeVolleyIn = FMath::Lerp(1.5f, 0.45f, Difficulty) * FMath::FRandRange(0.8f, 1.2f);
	if (Options.CountWeapons() == 0 || Launchers.IsEmpty())
	{
		return;
	}

	// The throwers in use: evenly spread round the arena (1, 2, 4 or all 8); the rest stand and watch.
	const int32 Count = FMath::Clamp(Options.GetNinjaCount(), 1, Launchers.Num());
	TArray<ADodgeLauncher*> Ready;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		ADodgeLauncher* Launcher = Launchers[Index * Launchers.Num() / Count];
		if (Launcher && !Launcher->IsCharging())
		{
			Ready.Add(Launcher);
		}
	}
	// The same numbers as a real wave at this difficulty (FireVolley).
	const int32 MaxShots = 1 + FMath::FloorToInt(Difficulty * 3.f);
	const int32 Shots = FMath::RandRange(FMath::Max(1, MaxShots - 1), MaxShots);
	const float WindUp = FMath::Lerp(0.8f, 0.4f, Difficulty);
	const float SpeedMultiplier = FMath::Lerp(1.f, 1.7f, Difficulty);
	for (int32 Index = Ready.Num() - 1; Index > 0; --Index)
	{
		Ready.Swap(Index, FMath::RandRange(0, Index));
	}
	for (int32 Index = 0; Index < Shots && Index < Ready.Num(); ++Index)
	{
		Ready[Index]->ChargeShot(Options.PickWeapon(FMath::FRand()), SpeedMultiplier, WindUp + Index * 0.15f);
	}
}

void ADodgeGameMode::UpdatePracticeDrills()
{
	const ADodgeCharacter* Player = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Player)
	{
		return;
	}
	int64 Doing = Player->GetPracticeDrillMask();
	if (const ADodgePlayerController* Controller = Cast<ADodgePlayerController>(UGameplayStatics::GetPlayerController(this, 0)))
	{
		if (Controller->IsFocusing())
		{
			Doing |= DodgePractice::DrillBit(DodgePractice::EDrill::Focus);
		}
	}
	const int64 New = Doing & ~GetPracticeDrills() & DodgePractice::AllDrillsMask;
	if (New == 0)
	{
		return;
	}
	if (UDodgeProfileSubsystem* Profiles = GetProfiles())
	{
		Profiles->MarkPracticeDrills(New); // The one thing practice saves.
	}
	else
	{
		SessionDrills |= New;
	}
	for (int32 Index = 0; Index < DodgePractice::DrillCount; ++Index)
	{
		if (New & (int64(1) << Index))
		{
			LastDrillDone = Index;
			UE_LOG(LogTemp, Display, TEXT("Dodge practice: drill %s done (%d of %d)"), DodgePractice::GetDrill(Index).Name,
				DodgePractice::CountDone(GetPracticeDrills()), DodgePractice::DrillCount);
		}
	}
	LastDrillRealTime = GetWorld()->GetRealTimeSeconds();
	PlayDodgeSound(this, EDodgeSound::Star, 0.45f, 1.3f);
}
