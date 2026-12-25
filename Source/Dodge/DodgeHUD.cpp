#include "DodgeHUD.h"
#include "DodgeAutopilot.h"

#include "DodgeCharacter.h"
#include "DodgeGameMode.h"
#include "DodgeLauncher.h"
#include "DodgePickup.h"
#include "DodgePlayerController.h"
#include "DodgePowerFX.h"
#include "DodgeProfile.h"
#include "DodgeProjectile.h"
#include "DodgeScore.h"
#include "DodgeSettings.h"
#include "DodgeUIStyle.h"
#include "DodgeVictory.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/PostProcessComponent.h"
#include "Engine/Canvas.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Kismet/GameplayStatics.h"

using namespace DodgeUI;

namespace
{
	/** Calls Body on each live actor in a game mode list (Registry), or on every actor of the class if there is no list. */
	template <typename T, typename TEntry, typename TBody>
	void ForEachLive(const UWorld* World, const TArray<TEntry>* Registry, TBody&& Body)
	{
		if (Registry)
		{
			for (int32 Index = 0; Index < Registry->Num(); ++Index)
			{
				const T* Actor = (*Registry)[Index].Get();
				if (IsValid(Actor))
				{
					Body(Actor);
				}
			}
			return;
		}
		for (TActorIterator<T> It(World); It; ++It)
		{
			Body(*It);
		}
	}
	// Safe-area margin and the top line, in 1080p units.
	constexpr float Margin = 52.f;
	constexpr float TopLine = 34.f;
	// The game-over panel waits this long after the final hit, so the death fall can be seen.
	constexpr float DeathResultsDelay = 2.0f;
	constexpr float ClearResultsDelay = 0.9f;

	FLinearColor MultiplierColor(int32 Multiplier)
	{
		if (Multiplier <= 1) { return PaperDim; }
		if (Multiplier <= 3) { return Gold; }
		if (Multiplier <= 5) { return Hex(0xF5, 0x8A, 0x2E); }
		return Vermilion;
	}

	/** Which power-up a score event is about, from its title. */
	EDodgePower PowerFromTitle(const FString& Title)
	{
		for (int32 Index = 0; Index < static_cast<int32>(EDodgePower::Count); ++Index)
		{
			const EDodgePower Power = static_cast<EDodgePower>(Index);
			if (Title.Contains(ADodgePickup::GetName(Power)))
			{
				return Power;
			}
		}
		return Title.Contains(TEXT("LIFE")) ? EDodgePower::Life : EDodgePower::Count;
	}

	/**
	 * The perk a power-up has at the player's level, as its value at level 1 and now (for example "12s" and "14s").
	 * False when it has none yet.
	 */
	bool PowerPerk(EDodgePower Power, const FDodgePowerTuning& Now, FString& OutFrom, FString& OutTo)
	{
		const FDodgePowerTuning Base;
		auto Try = [&](EDodgePerkStat Stat)
		{
			if (FMath::IsNearlyEqual(Base.Get(Stat), Now.Get(Stat)))
			{
				return false;
			}
			FDodgePerk Perk;
			Perk.Stat = Stat;
			OutFrom = Perk.FormatValue(Base.Get(Stat));
			OutTo = Perk.FormatValue(Now.Get(Stat));
			return true;
		};
		switch (Power)
		{
		case EDodgePower::Shield: return Try(EDodgePerkStat::ShieldSeconds);
		case EDodgePower::Focus: return Try(EDodgePerkStat::FocusSeconds);
		case EDodgePower::Smoke: return Try(EDodgePerkStat::SmokeSeconds);
		case EDodgePower::Gold: return Try(EDodgePerkStat::GoldSeconds);
		case EDodgePower::KickBack: return Try(EDodgePerkStat::KickBackCharges) || Try(EDodgePerkStat::KickBackSeconds);
		case EDodgePower::ShadowClone: return Try(EDodgePerkStat::CloneSeconds);
		case EDodgePower::SuperSpeed: return Try(EDodgePerkStat::SpeedSeconds);
		case EDodgePower::StillWater: return Try(EDodgePerkStat::StillWaterSeconds);
		case EDodgePower::ThunderClap: return Try(EDodgePerkStat::ThunderCharges) || Try(EDodgePerkStat::ThunderRadius);
		case EDodgePower::CloudStep: return Try(EDodgePerkStat::CloudJumps) || Try(EDodgePerkStat::CloudSeconds);
		case EDodgePower::IceSkates: return Try(EDodgePerkStat::SkatesSeconds);
		default: return false;
		}
	}

	bool IsWhite(const FLinearColor& Color)
	{
		return Color.R > 0.97f && Color.G > 0.97f && Color.B > 0.97f;
	}
}

ADodgeHUD::ADodgeHUD()
{
	static_assert(MaxPowerKinds >= static_cast<int32>(EDodgePower::Count), "ADodgeHUD::MaxPowerKinds is too small");
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
	// HUDs start hidden, and a hidden actor's components don't render: the pause blur needs this one to.
	SetHidden(false);
	AnnouncedPower = EDodgePower::Count;

	PauseBlur = CreateDefaultSubobject<UPostProcessComponent>(TEXT("PauseBlur"));
	RootComponent = PauseBlur;
	PauseBlur->bUnbound = true;
	PauseBlur->Priority = 100.f;
	PauseBlur->BlendWeight = 0.f;
	FPostProcessSettings& Blur = PauseBlur->Settings;
	// Focused right at the lens with a wide sensor and a fast lens: everything in the scene goes soft.
	Blur.bOverride_DepthOfFieldFocalDistance = true;
	Blur.DepthOfFieldFocalDistance = 5.f;
	Blur.bOverride_DepthOfFieldFstop = true;
	Blur.DepthOfFieldFstop = 0.7f;
	Blur.bOverride_DepthOfFieldMinFstop = true;
	Blur.DepthOfFieldMinFstop = 0.7f;
	Blur.bOverride_DepthOfFieldSensorWidth = true;
	Blur.DepthOfFieldSensorWidth = 200.f;
	Blur.bOverride_ColorSaturation = true;
	Blur.ColorSaturation = FVector4(0.55f, 0.55f, 0.55f, 1.f);
	Blur.bOverride_ColorGain = true;
	Blur.ColorGain = FVector4(0.72f, 0.68f, 0.66f, 1.f);
}

void ADodgeHUD::BeginPlay()
{
	Super::BeginPlay();
	SetTickableWhenPaused(true);
}

double ADodgeHUD::UINow() const
{
	return GetWorld() ? GetWorld()->GetRealTimeSeconds() : FPlatformTime::Seconds();
}

ADodgeGameMode* ADodgeHUD::GetDodgeGameMode() const
{
	return GetWorld() ? GetWorld()->GetAuthGameMode<ADodgeGameMode>() : nullptr;
}

ADodgePlayerController* ADodgeHUD::GetDodgeController() const
{
	return Cast<ADodgePlayerController>(GetOwningPlayerController());
}

void ADodgeHUD::DrawHUD()
{
	Super::DrawHUD();
	ADodgeGameMode* GameMode = GetDodgeGameMode();
	if (!Canvas || !GameMode)
	{
		return;
	}

	const double Now = UINow();
	UIDelta = LastDrawTime < 0.0 ? 0.f : FMath::Clamp(static_cast<float>(Now - LastDrawTime), 0.f, 0.1f);
	LastDrawTime = Now;

	ADodgeCharacter* MutablePlayer = Cast<ADodgeCharacter>(GetOwningPawn());
	const ADodgeCharacter* Player = MutablePlayer;
	const ADodgePlayerController* Controller = GetDodgeController();
	const bool bGamepad = UsePadPrompts();

	// The screens that open by themselves: the title before the first round, the results after the last.
	if (GameMode->IsWaitingToStart())
	{
		if (Stack.IsEmpty())
		{
			OpenScreen(EDodgeScreen::Title);
		}
	}
	else
	{
		Stack.Remove(EDodgeScreen::Title);
		// A real round has no practice pages (a showcase may start one with the practice setup still up).
		if (!GameMode->IsPractice())
		{
			const int32 Before = Stack.Num();
			Stack.RemoveAll([](EDodgeScreen Screen)
			{
				return Screen == EDodgeScreen::PracticeSetup || Screen == EDodgeScreen::PracticePause || Screen == EDodgeScreen::PracticePowers
					|| Screen == EDodgeScreen::PracticeDrills || Screen == EDodgeScreen::HeroSelect;
			});
			if (Stack.Num() != Before)
			{
				MenuHighlightY = -1.f;
			}
		}
		if (PlayStartTime < 0.0)
		{
			PlayStartTime = Now;
		}
	}
	if (GameMode->IsGameOver() && !bResultsOpened)
	{
		const float Delay = GameMode->IsLevelCleared() ? ClearResultsDelay : DeathResultsDelay;
		// After a clear, the celebration plays out first (ADodgeVictory); the results follow it.
		if (GameMode->GetSecondsSinceGameOver() > Delay && !GameMode->IsVictoryPlaying())
		{
			bResultsOpened = true;
			ResultsOpenTime = Now;
			ResultsIndex = 0;
			CloseAllScreens();
			OpenScreen(EDodgeScreen::Results);
		}
	}

	// The title's slow camera drift runs behind the title menu and the pages opened from it, but not behind the
	// settings, where the camera shows the chosen style live. Paused, the camera is moved on by hand for that preview.
	const bool bPaused = UGameplayStatics::IsGamePaused(this);
	if (MutablePlayer)
	{
		MutablePlayer->SetTitleCamera(GameMode->IsWaitingToStart() && Stack.Contains(EDodgeScreen::Title) && GetScreen() != EDodgeScreen::Settings);
		// The hero page has a stage of its own now (ADodgeHeroStage); the character no longer turns behind it.
		MutablePlayer->SetPreviewTurn(false);
		if (bPaused)
		{
			MutablePlayer->TickCameraWhilePaused(UIDelta);
		}
	}

	// The hero page's stage: up while the page is open before a round, down (the arena back) after.
	UpdateHeroStage();

	// The real blur behind the pause menu (not behind the settings: the camera preview must be seen).
	const float BlurTarget = bPaused && IsMenuOpen() && GetScreen() != EDodgeScreen::Settings ? 1.f : 0.f;
	PauseBlurWeight = FMath::FInterpConstantTo(PauseBlurWeight, BlurTarget, UIDelta, 5.f);
	if (PauseBlur)
	{
		PauseBlur->BlendWeight = EaseInOut(PauseBlurWeight);
	}

	TrackEvents(GameMode);

	FDodgeCanvas C(Canvas);
	DrawScreenEffects(C, Player, Controller);

	const EDodgeScreen Screen = GetScreen();
	// Full-screen pages replace the play HUD (the pause page shows its own summary of the run).
	const bool bCovered = Screen != EDodgeScreen::None;
	if (!bCovered && GameMode->IsVictoryPlaying())
	{
		DrawVictory(C, GameMode, bGamepad);
	}
	else if (!bCovered)
	{
		DrawPlayHUD(C, GameMode, Player, Controller, bGamepad);
	}
	DrawMenus(C, GameMode, bGamepad);
	DrawFrameRate(C);
	C.Flush();
}

bool ADodgeHUD::IsPractising() const
{
	const ADodgeGameMode* GameMode = GetDodgeGameMode();
	return GameMode && GameMode->IsPractice();
}

bool ADodgeHUD::UsePadPrompts() const
{
	switch (UDodgeSettingsSubsystem::Get(this).GetButtonPrompts())
	{
	case EDodgeButtonPrompts::Keyboard: return false;
	case EDodgeButtonPrompts::PlayStation: return true;
	default:
	{
		const ADodgePlayerController* Controller = GetDodgeController();
		return Controller && Controller->IsUsingGamepad();
	}
	}
}

void ADodgeHUD::DrawFrameRate(FDodgeCanvas& C)
{
	const float Delta = FApp::GetDeltaTime();
	if (Delta > 0.f)
	{
		SmoothedFPS = SmoothedFPS <= 0.f ? 1.f / Delta : FMath::Lerp(SmoothedFPS, 1.f / Delta, 0.05f);
	}
	if (!UDodgeSettingsSubsystem::Get(this).bShowFPS)
	{
		return;
	}
	const FLinearColor Color = SmoothedFPS >= 55.f ? Jade : SmoothedFPS >= 30.f ? Gold : Vermilion;
	C.Text(FString::Printf(TEXT("%d FPS"), FMath::RoundToInt(SmoothedFPS)), EFont::Heading, 15.f * C.S, C.W - 14.f * C.S, 8.f * C.S, WithAlpha(Color, 0.9f),
		EAlign::Right, 2.f * C.S);
}

// ---- Events --------------------------------------------------------------------------------------

void ADodgeHUD::TrackEvents(const ADodgeGameMode* GameMode)
{
	const UDodgeScoreKeeper* Score = GameMode->GetScoreKeeper();
	if (!Score)
	{
		return;
	}
	const double Now = UINow();

	// A view of the recent events, not a copy (this runs every frame).
	const TConstArrayView<FDodgeScoreEvent> Events = Score->GetRecentEventsView(4.f);
	for (const FDodgeScoreEvent& Event : Events)
	{
		if (Event.Serial <= LastSerial)
		{
			continue;
		}
		if (Event.Kind == EDodgeScoreEventKind::PowerUp)
		{
			AnnouncedPower = PowerFromTitle(Event.Title);
			AnnounceTitle = AnnouncedPower != EDodgePower::Count && !Event.Title.Contains(TEXT("FULL"))
				? FString(ADodgePickup::GetName(AnnouncedPower)) : Event.Title;
			AnnounceDetail = AnnouncedPower != EDodgePower::Count && Event.Detail.IsEmpty()
				? FString(ADodgePickup::GetDescription(AnnouncedPower)) : Event.Detail;
			AnnounceColor = AnnouncedPower != EDodgePower::Count ? PowerColor(AnnouncedPower) : Gold;
			AnnounceTime = Now;
			AnnouncePerkFrom.Reset();
			AnnouncePerkTo.Reset();
			if (AnnouncedPower != EDodgePower::Count && !Event.Title.Contains(TEXT("FULL")))
			{
				PowerPerk(AnnouncedPower, GameMode->GetPowerTuning(), AnnouncePerkFrom, AnnouncePerkTo);
			}
		}
	}
	if (const FDodgeScoreEvent* Last = Score->GetLastEvent())
	{
		LastSerial = FMath::Max(LastSerial, Last->Serial);
	}

	// The score rolls up toward the real one rather than jumping.
	const int32 Target = Score->GetScore();
	if (Target > LastScore)
	{
		ScorePopTime = Now;
	}
	LastScore = Target;
	const double Gap = Target - DisplayedScore;
	if (Gap < 1.0)
	{
		DisplayedScore = Target;
	}
	else
	{
		DisplayedScore = FMath::Min<double>(Target, DisplayedScore + FMath::Max(Gap * (1.0 - FMath::Exp(-UIDelta * 6.0)), UIDelta * 60.0));
	}

	const int32 Multiplier = Score->GetMultiplier();
	if (Multiplier > LastMultiplier)
	{
		MultiplierPopTime = Now;
	}
	LastMultiplier = Multiplier;

	// The best to beat is the profile's best when the round began (practice has no score to beat it with).
	if (GameMode->IsPractice())
	{
		return;
	}
	if (!GameMode->IsWaitingToStart() && !bRoundBestCaptured)
	{
		bRoundBestCaptured = true;
		const UDodgeProfileSubsystem* Profiles = GameMode->GetProfiles();
		RoundStartBest = Profiles ? Profiles->GetActiveProfile().BestScore : 0;
	}
	if (bRoundBestCaptured && !bHighScoreShown && RoundStartBest > 0 && Target > RoundStartBest && !GameMode->IsGameOver())
	{
		bHighScoreShown = true;
		HighScoreTime = Now;
	}
}

// ---- Screen effects ------------------------------------------------------------------------------

void ADodgeHUD::DrawScreenEffects(FDodgeCanvas& C, const ADodgeCharacter* Player, const ADodgePlayerController* Controller)
{
	const bool bFocusing = Controller && Controller->IsFocusing();
	FocusBlend = FMath::FInterpTo(FocusBlend, bFocusing ? 1.f : 0.f, UIDelta, 9.f);
	const float DodgeCam = Controller ? Controller->GetDodgeCamBlend() : 0.f;
	LetterboxBlend = FMath::FInterpTo(LetterboxBlend, FMath::Max(bFocusing ? 1.f : 0.f, DodgeCam), UIDelta, 10.f);

	// Focus: cool edges and cinema bars while time crawls.
	if (FocusBlend > 0.01f)
	{
		C.Vignette(WithAlpha(FocusBlue, 0.30f * FocusBlend), 340.f * C.S);
	}

	// Super Speed, Still Water, Thunder Clap: speed lines, frosted edges, the lightning's flash.
	if (const ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>())
	{
		const float Moving = Player ? FMath::Clamp((Player->GetVelocity().Size2D() - 300.f) / 600.f, 0.f, 1.f) : 0.f;
		SpeedLineBlend = FMath::FInterpTo(SpeedLineBlend, GameMode->GetSpeedBlend() * FMath::Max(Moving, 0.25f), UIDelta, 6.f);
		if (SpeedLineBlend > 0.01f)
		{
			// Fine pale lines streaming out to the edges of the screen, each on its own beat.
			const FVector2D Centre(C.W * 0.5f, C.H * 0.52f);
			const float Reach = FMath::Sqrt(FMath::Square(C.W * 0.5f) + FMath::Square(C.H * 0.5f));
			const float Time = static_cast<float>(UINow());
			constexpr int32 Lines = 30;
			for (int32 Index = 0; Index < Lines; ++Index)
			{
				const float Seed = FMath::Frac(FMath::Sin(Index * 12.9898f) * 43758.5453f);
				const float Angle = (Index + 0.6f * Seed) * (2.f * PI / Lines);
				const float Beat = FMath::Frac(Time * (1.6f + Seed) + Seed * 7.f);
				const FVector2D Dir(FMath::Cos(Angle), FMath::Sin(Angle));
				const float From = Reach * (0.55f + 0.35f * Beat);
				const float Length = Reach * (0.12f + 0.1f * Seed);
				const float Alpha = SpeedLineBlend * 0.32f * FMath::Sin(PI * Beat);
				C.Line(Centre + Dir * From, Centre + Dir * (From + Length), (1.2f + 1.6f * Seed) * C.S,
					WithAlpha(FLinearColor(0.88f, 1.f, 0.7f), Alpha));
			}
		}
		StillWaterBlend = FMath::FInterpTo(StillWaterBlend, GameMode->IsStillWater() ? 1.f : 0.f, UIDelta, 8.f);
		if (StillWaterBlend > 0.01f)
		{
			C.Vignette(WithAlpha(FLinearColor(0.3f, 0.95f, 0.88f), 0.16f * StillWaterBlend), 320.f * C.S);
		}
		if (const ADodgePowerFX* PowerFX = ADodgePowerFX::Get(this))
		{
			const float SinceThunder = static_cast<float>(FApp::GetCurrentTime() - PowerFX->GetLastThunderRealTime());
			if (SinceThunder >= 0.f && SinceThunder < 0.3f)
			{
				const float Flash = 1.f - EaseOutCubic(SinceThunder / 0.3f);
				C.Rect(0.f, 0.f, C.W, C.H, WithAlpha(FLinearColor(0.8f, 0.86f, 1.f), 0.3f * Flash));
				C.Vignette(WithAlpha(FLinearColor(0.45f, 0.55f, 1.f), 0.4f * Flash), 300.f * C.S);
			}
		}
	}
	if (LetterboxBlend > 0.01f)
	{
		const float Bar = 54.f * C.S * EaseOutCubic(LetterboxBlend);
		C.Rect(0.f, 0.f, C.W, Bar, WithAlpha(Ink, 0.88f));
		C.Rect(0.f, C.H - Bar, C.W, Bar, WithAlpha(Ink, 0.88f));
	}

	if (Player)
	{
		// A hit: red at the edges, fading fast.
		const float SinceHit = static_cast<float>(DodgeAutopilot::RealSeconds() - Player->GetLastHitRealTime());
		if (SinceHit < 0.6f)
		{
			C.Vignette(WithAlpha(Vermilion, 0.55f * (1.f - EaseOutCubic(SinceHit / 0.6f))), 380.f * C.S);
		}
		// The last life: a slow heartbeat at the edges.
		if (Player->GetLives() == 1 && !Player->IsDead())
		{
			const float Beat = 0.5f + 0.5f * FMath::Sin(static_cast<float>(UINow()) * 5.f);
			C.Vignette(WithAlpha(VermilionDeep, 0.10f + 0.12f * Beat), 260.f * C.S);
		}
	}
}

// ---- The in-play HUD ----------------------------------------------------------------------------

void ADodgeHUD::DrawPlayHUD(FDodgeCanvas& C, const ADodgeGameMode* GameMode, const ADodgeCharacter* Player,
	const ADodgePlayerController* Controller, bool bGamepad)
{
	const bool bPlaying = !GameMode->IsWaitingToStart() && !GameMode->IsGameOver();
	if (DodgeAutopilot::IsCleanHUD())
	{
		// Trailer frames (-DodgeAutopilot -DodgeTrailerCleanHUD): none of the play HUD; with -DodgeTrailerCallouts the
		// callout lane (move names and the tiered titles), without points.
		if (DodgeAutopilot::ShowCallouts() && !GameMode->IsWaitingToStart())
		{
			TConstArrayView<FDodgeScoreEvent> Events;
			if (const UDodgeScoreKeeper* Score = GameMode->GetScoreKeeper())
			{
				Events = Score->GetRecentEventsView(3.4f);
			}
			WaveBannerAlpha = 0.f;
			HighScoreAlpha = 0.f;
			DrawCallouts(C, Events, false);
		}
		return;
	}
	if (bPlaying)
	{
		DrawThreatArrows(C);
	}
	DrawPickupLabels(C);

	if (!GameMode->IsGameOver())
	{
		DrawLivesAndFocus(C, Player, Controller);
		DrawPowerCards(C, GameMode, Player, Controller);
	}
	if (GameMode->IsPractice())
	{
		// Practice: no clock and no score (nothing counts); the practice pill and the close-call meter instead.
		DrawPracticeHUD(C, GameMode, bGamepad);
		// The feed still names each dodge, but with no points and no multiplier: nothing here adds up.
		TArray<FDodgeScoreEvent> PracticeEvents;
		if (const UDodgeScoreKeeper* Score = GameMode->GetScoreKeeper())
		{
			for (const FDodgeScoreEvent& Event : Score->GetRecentEventsView(3.4f))
			{
				if (Event.Kind == EDodgeScoreEventKind::Multiplier || Event.Kind == EDodgeScoreEventKind::ChainBroken)
				{
					continue;
				}
				FDodgeScoreEvent& Copy = PracticeEvents.Add_GetRef(Event);
				Copy.Points = 0;
				Copy.Multiplier = 1;
			}
		}
		const TConstArrayView<FDodgeScoreEvent> Events(PracticeEvents);
		WaveBannerAlpha = 0.f;
		HighScoreAlpha = 0.f;
		DrawWaveBanner(C, GameMode);
		DrawCallouts(C, Events, false);
	}
	else if (!GameMode->IsWaitingToStart())
	{
		DrawWaveClock(C, GameMode);
		DrawScore(C, GameMode);
		TConstArrayView<FDodgeScoreEvent> Events;
		if (const UDodgeScoreKeeper* Score = GameMode->GetScoreKeeper())
		{
			Events = Score->GetRecentEventsView(3.4f);
		}
		WaveBannerAlpha = 0.f;
		DrawWaveBanner(C, GameMode);
		DrawHighScoreMoment(C);
		DrawCallouts(C, Events, true);
	}
	DrawHints(C, GameMode, bGamepad);
}

void ADodgeHUD::DrawLivesAndFocus(FDodgeCanvas& C, const ADodgeCharacter* Player, const ADodgePlayerController* Controller)
{
	const float S = C.S;
	const double Now = UINow();
	const float Left = Margin * S;

	// A soft ink shade in the corner so the hearts and the bar read over the bright floor.
	C.Glow(FVector2D(Left + 110.f * S, 70.f * S), 260.f * S, 120.f * S, WithAlpha(Ink, 0.42f));

	if (Player)
	{
		const int32 Lives = Player->GetLives();
		if (LastLives >= 0 && Lives < LastLives)
		{
			LivesPopTime = Now;
		}
		LastLives = Lives;
		const float LostAge = static_cast<float>(Now - LivesPopTime);
		const float Size = 38.f * S;
		const float Step = 48.f * S;
		const float CY = TopLine * S + 22.f * S;

		if (Player->HasShield())
		{
			// Shielded: a cyan glow behind the hearts.
			const FLinearColor Cyan = PowerColor(EDodgePower::Shield);
			const float Pulse = 0.75f + 0.25f * FMath::Sin(static_cast<float>(Now) * 4.f);
			C.Glow(FVector2D(Left + Step * (Player->GetMaxLives() - 1) * 0.5f + Size * 0.5f, CY), Step * Player->GetMaxLives() * 0.75f, 40.f * S,
				WithAlpha(Cyan, 0.30f * Pulse));
		}
		for (int32 Index = 0; Index < Player->GetMaxLives(); ++Index)
		{
			const FVector2D Centre(Left + Size * 0.5f + Index * Step, CY);
			const bool bFull = Index < Lives;
			if (bFull)
			{
				// A heartbeat ripples along the full hearts.
				const float Beat = FMath::Max(0.f, FMath::Sin(static_cast<float>(Now) * 2.6f - Index * 0.6f));
				const float Grow = 1.f + 0.05f * Beat * Beat * Beat * Beat;
				C.Heart(Centre + FVector2D(0.f, 2.f * S), Size * Grow, WithAlpha(Ink, 0.5f));
				C.Heart(Centre, Size * Grow, Vermilion);
				C.Disc(Centre + FVector2D(-Size * 0.22f, -Size * 0.2f), Size * 0.09f, WithAlpha(Paper, 0.55f), 12);
			}
			else
			{
				C.Heart(Centre, Size, WithAlpha(PaperDim, 0.35f));
				C.Heart(Centre + FVector2D(0.f, -Size * 0.02f), Size * 0.78f, WithAlpha(Ink, 0.75f));
				// The heart just lost bursts and fades.
				if (Index == Lives && LostAge < 0.7f)
				{
					const float T = LostAge / 0.7f;
					C.Heart(Centre, Size * (1.f + 0.9f * EaseOutCubic(T)), WithAlpha(Vermilion, 0.9f * (1.f - T)));
				}
			}
		}
		if (Player->HasShield())
		{
			const FVector2D ShieldCentre(Left + Size * 0.5f + Player->GetMaxLives() * Step + 4.f * S, CY);
			C.PowerGlyph(EDodgePower::Shield, ShieldCentre, 15.f * S, PowerColor(EDodgePower::Shield));
		}
	}

	// The Focus meter: a slim bar under the hearts.
	if (Controller)
	{
		const float BarY = TopLine * S + 66.f * S;
		const float BarW = 210.f * S;
		const float BarH = 7.f * S;
		const bool bFree = Controller->GetFreeFocusRemaining() > 0.f || Controller->IsFocusUnlimited();
		const bool bFocusing = Controller->IsFocusing();
		const float Meter = Controller->GetFocusMeter();
		const FLinearColor Fill = bFree ? PowerColor(EDodgePower::Focus) : FocusBlue;
		const bool bUnlimited = Controller->IsFocusUnlimited();
		C.Text(bUnlimited ? TEXT("FOCUS  UNLIMITED") : bFree ? TEXT("FOCUS  FREE") : TEXT("FOCUS"), EFont::Heading, 15.f * S, Left, BarY - 22.f * S,
			bFree ? Fill : WithAlpha(PaperDim, 0.9f), EAlign::Left, 3.f * S);
		C.RoundRect(Left, BarY, BarW, BarH, BarH * 0.5f, WithAlpha(Ink, 0.6f));
		if (Meter > 0.f)
		{
			const FLinearColor Bright = Mix(Fill, Paper, 0.45f);
			C.RectH(Left, BarY + 1.f, FMath::Max(BarW * Meter, BarH), BarH - 2.f, Fill, Bright);
			if (bFocusing || bFree)
			{
				C.Glow(FVector2D(Left + BarW * Meter, BarY + BarH * 0.5f), 26.f * S, 14.f * S, WithAlpha(Bright, 0.7f));
			}
		}
		// The least Focus can start with.
		C.Rect(Left + BarW * 0.2f, BarY - 2.f * S, 1.5f * S, BarH + 4.f * S, WithAlpha(Paper, 0.35f));
	}
	// Kaede's and Tsuki's art: its button and whether it is ready.
	if (Player && Player->HasHeroArt())
	{
		DrawHeroArtPrompt(C, Player, Left, TopLine * S + 86.f * S);
	}
}

void ADodgeHUD::DrawWaveClock(FDodgeCanvas& C, const ADodgeGameMode* GameMode)
{
	const float S = C.S;
	const EDodgePhase Phase = GameMode->GetPhase();
	if (Phase == EDodgePhase::Title || Phase == EDodgePhase::Cleared)
	{
		return;
	}
	const float CX = C.W * 0.5f;
	C.Glow(FVector2D(CX, 70.f * S), 250.f * S, 95.f * S, WithAlpha(Ink, 0.45f));

	FString Label;
	const bool bWave = Phase == EDodgePhase::Wave || Phase == EDodgePhase::Failed;
	if (bWave)
	{
		Label = GameMode->GetWaveIndex() == GameMode->GetWaveCount() - 1 ? FString(TEXT("FINAL WAVE"))
			: FString::Printf(TEXT("WAVE %d"), GameMode->GetWaveIndex() + 1);
	}
	else
	{
		Label = Phase == EDodgePhase::Break ? TEXT("NEXT WAVE IN") : TEXT("GET READY");
	}
	C.Text(Label, EFont::Heading, 17.f * S, CX, TopLine * S - 4.f * S, Gold, EAlign::Center, 4.f * S);

	const float Left = GameMode->GetPhaseTimeLeft();
	const int32 Seconds = FMath::CeilToInt(Left);
	const bool bEnding = Phase == EDodgePhase::Wave && Seconds <= 5;
	// The last five seconds tick in red, each one popping.
	const float Tick = bEnding ? 1.f - (Seconds - Left) : 0.f;
	const float Pop = bEnding ? 1.f + 0.16f * EaseInCubic(Tick) : 1.f;
	C.Text(FString::Printf(TEXT("%d:%02d"), Seconds / 60, Seconds % 60), EFont::Display, 50.f * S, CX, TopLine * S + 14.f * S,
		bEnding ? Vermilion : (bWave ? Paper : PaperDim), EAlign::Center, 1.f * S, Pop);

	// The waves as diamonds: done, now, to come. Under them, how far through this one.
	const int32 Count = GameMode->GetWaveCount();
	const float PipY = TopLine * S + 86.f * S;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FVector2D Centre(CX + (Index - (Count - 1) * 0.5f) * 22.f * S, PipY);
		const bool bDone = Index < GameMode->GetWaveIndex() || (Index == GameMode->GetWaveIndex() && Phase == EDodgePhase::Break);
		const bool bNow = Index == GameMode->GetWaveIndex() && bWave;
		if (bDone)
		{
			C.Diamond(Centre, 6.f * S, 6.f * S, Gold);
		}
		else if (bNow)
		{
			C.Diamond(Centre, 6.f * S, 6.f * S, Paper);
			C.DiamondOutline(Centre, 10.f * S, 10.f * S, 1.5f * S, WithAlpha(Gold, 0.8f));
		}
		else
		{
			C.DiamondOutline(Centre, 5.5f * S, 5.5f * S, 1.5f * S, WithAlpha(PaperDim, 0.7f));
		}
	}
	if (Phase == EDodgePhase::Wave)
	{
		const float Total = FMath::Max(GameMode->GetWave().Seconds, 1.f);
		const float Through = Saturate(1.f - Left / Total);
		const float BarW = 150.f * S;
		C.Rect(CX - BarW * 0.5f, PipY + 16.f * S, BarW, 2.f * S, WithAlpha(Ink, 0.55f));
		C.Rect(CX - BarW * 0.5f, PipY + 16.f * S, BarW * Through, 2.f * S, bEnding ? Vermilion : Gold);
	}
}

void ADodgeHUD::DrawScore(FDodgeCanvas& C, const ADodgeGameMode* GameMode)
{
	const UDodgeScoreKeeper* Score = GameMode->GetScoreKeeper();
	if (!Score)
	{
		return;
	}
	const float S = C.S;
	const double Now = UINow();
	const float Right = C.W - Margin * S;
	C.Glow(FVector2D(Right - 150.f * S, 78.f * S), 330.f * S, 130.f * S, WithAlpha(Ink, 0.45f));

	const bool bBest = bHighScoreShown;
	C.Text(bBest ? TEXT("NEW BEST") : TEXT("SCORE"), EFont::Heading, 16.f * S, Right, TopLine * S - 4.f * S, bBest ? Gold : WithAlpha(PaperDim, 0.9f),
		EAlign::Right, 4.f * S);

	// The number rolls up and pops when points land.
	const float PopAge = static_cast<float>(Now - ScorePopTime);
	const float Pop = 1.f + 0.10f * (1.f - EaseOutCubic(PopAge / 0.28f));
	const FString Number = Thousands(FMath::RoundToInt64(DisplayedScore));
	const FLinearColor NumberColor = bBest ? Gold : Mix(Gold, Paper, EaseOutCubic(PopAge / 0.4f));
	const FVector2D NumberSize = C.Text(Number, EFont::Display, 60.f * S, Right, TopLine * S + 10.f * S, NumberColor, EAlign::Right, 0.f, Pop);

	const int32 Best = FMath::Max(RoundStartBest, GameMode->GetBestStyleScore());
	if (Best > 0 && !bBest)
	{
		C.Text(FString::Printf(TEXT("BEST  %s"), *Thousands(Best)), EFont::Heading, 16.f * S, Right, TopLine * S + 84.f * S,
			WithAlpha(PaperDim, 0.8f), EAlign::Right, 2.f * S);
	}

	// The multiplier badge left of the number: a hexagon with x3, the chain timer as a ring draining around it,
	// and how close the next tier is as a bar under it.
	const int32 Multiplier = Score->GetMultiplier();
	const float ChainLeft = Score->GetChainTimeLeft01();
	const FVector2D Badge(Right - NumberSize.X - 62.f * S, TopLine * S + 46.f * S);
	const FLinearColor Tier = MultiplierColor(Multiplier);
	const float MultAge = static_cast<float>(Now - MultiplierPopTime);
	const float BadgePop = 1.f + 0.35f * (1.f - EaseOutBack(MultAge / 0.35f, 3.f));
	const float Radius = 30.f * S * BadgePop;
	if (Multiplier > 1)
	{
		const float Throb = Multiplier >= 6 ? 0.5f + 0.5f * FMath::Sin(static_cast<float>(Now) * 8.f) : 0.f;
		C.Glow(Badge, Radius * 2.2f, Radius * 2.2f, WithAlpha(Tier, 0.25f + 0.2f * Throb));
	}
	C.Hexagon(Badge + FVector2D(0.f, 3.f * S), Radius, WithAlpha(Ink, 0.55f));
	C.Hexagon(Badge, Radius, Multiplier > 1 ? Tier : WithAlpha(Ink, 0.7f));
	C.HexagonOutline(Badge, Radius, 2.f * S, Multiplier > 1 ? Mix(Tier, Paper, 0.5f) : WithAlpha(PaperDim, 0.6f));
	C.Text(FString::Printf(TEXT("x%d"), Multiplier), EFont::DisplayItalic, 27.f * S * BadgePop, Badge.X, Badge.Y - 17.f * S * BadgePop,
		Multiplier > 1 ? Ink : PaperDim, EAlign::Center, 0.f, 1.f, Multiplier > 1 ? 0.f : 1.f);
	if (ChainLeft > 0.f)
	{
		const float Ring = 40.f * S;
		C.Arc(Badge, Ring, 3.5f * S, WithAlpha(Ink, 0.5f));
		C.Arc(Badge, Ring, 3.5f * S, ChainLeft < 0.25f ? Vermilion : Mix(Tier, Paper, 0.3f), ChainLeft);
	}
	if (Multiplier < UDodgeScoreKeeper::MaxMultiplier)
	{
		const float BarW = 64.f * S;
		const float Progress = Score->GetMultiplierProgress();
		C.Rect(Badge.X - BarW * 0.5f, Badge.Y + 50.f * S, BarW, 3.f * S, WithAlpha(Ink, 0.55f));
		C.Rect(Badge.X - BarW * 0.5f, Badge.Y + 50.f * S, BarW * Progress, 3.f * S, Multiplier > 1 ? Tier : Paper);
	}
	if (Score->GetChain() > 1)
	{
		C.Text(FString::Printf(TEXT("%d CHAIN"), Score->GetChain()), EFont::Heading, 14.f * S, Badge.X, Badge.Y + 58.f * S,
			WithAlpha(Paper, 0.85f), EAlign::Center, 2.f * S);
	}
}

// ---- The callout lane --------------------------------------------------------------------------

namespace
{
	/** Scores points for a dodge (as opposed to a move's name, a power-up or a wave line). */
	bool IsScoring(const FDodgeScoreEvent& Event)
	{
		switch (Event.Kind)
		{
		case EDodgeScoreEventKind::Dodge:
		case EDodgeScoreEventKind::MultiDodge:
		case EDodgeScoreEventKind::KickBack:
		case EDodgeScoreEventKind::StandStyle:
		case EDodgeScoreEventKind::IceStyle:
			return true;
		default:
			return false;
		}
	}

	/** Earns the main line: a big moment, a move's name, a power-up. A plain close call only shows on the points line. */
	bool IsHeadline(const FDodgeScoreEvent& Event)
	{
		if (Event.Title.IsEmpty())
		{
			return false;
		}
		switch (Event.Kind)
		{
		case EDodgeScoreEventKind::Move:
		case EDodgeScoreEventKind::PowerUp:
		case EDodgeScoreEventKind::MultiDodge:
		case EDodgeScoreEventKind::KickBack:
		case EDodgeScoreEventKind::WaveClear:
		case EDodgeScoreEventKind::RoundBonus:
		case EDodgeScoreEventKind::Multiplier:
		case EDodgeScoreEventKind::ChainBroken:
		case EDodgeScoreEventKind::Info:
			return true;
		default:
			return Event.Tier >= 1;
		}
	}

	/** Big enough that a newer, smaller moment waits MajorHold before it takes the line over. */
	bool IsMajor(const FDodgeScoreEvent& Event)
	{
		return Event.Kind == EDodgeScoreEventKind::PowerUp || Event.Kind == EDodgeScoreEventKind::WaveClear
			|| Event.Kind == EDodgeScoreEventKind::RoundBonus || Event.Kind == EDodgeScoreEventKind::ChainBroken || Event.Tier >= 2;
	}

	/** How long a callout stays up (short: the lane is for the moment that just happened). */
	float CalloutLife(const FDodgeScoreEvent& Event)
	{
		switch (Event.Kind)
		{
		case EDodgeScoreEventKind::PowerUp: return 1.9f;
		case EDodgeScoreEventKind::Move: return 0.95f;
		case EDodgeScoreEventKind::WaveClear:
		case EDodgeScoreEventKind::RoundBonus: return 2.f;
		case EDodgeScoreEventKind::Multiplier:
		case EDodgeScoreEventKind::ChainBroken: return 1.1f;
		default: return Event.Tier >= 2 ? 1.5f : 1.15f;
		}
	}

	constexpr float MajorHold = 0.8f;
	/** Events this close together are one moment (a dodge, its stand bonus, the double dodge it completed). */
	constexpr double MomentSeconds = 0.12;
	/** A move begun this long before a rating is named with it on the same line. */
	constexpr double MoveLeadSeconds = 1.3;
	/** How long the points line stays up, and how long it takes to fade. */
	constexpr float PointsLife = 1.1f;
	constexpr float CalloutFadeOut = 0.25f;
}

void ADodgeHUD::DrawCallouts(FDodgeCanvas& C, TConstArrayView<FDodgeScoreEvent> Events, bool bPoints)
{
	const float S = C.S;
	const double Now = DodgeAutopilot::RealSeconds(); // FPlatformTime::Seconds() unless the trailer autopilot runs.
	auto AgeOf = [Now](const FDodgeScoreEvent& Event) { return static_cast<float>(Now - Event.RealTime); };

	// The main line: the newest headline still up, unless a major one younger than MajorHold is showing.
	const FDodgeScoreEvent* Newest = nullptr;
	const FDodgeScoreEvent* Major = nullptr;
	for (int32 Index = Events.Num() - 1; Index >= 0 && !(Newest && Major); --Index)
	{
		const FDodgeScoreEvent& Event = Events[Index];
		const float Age = AgeOf(Event);
		if (Age < 0.f || Age > CalloutLife(Event) || !IsHeadline(Event))
		{
			continue;
		}
		Newest = Newest ? Newest : &Event;
		if (!Major && IsMajor(Event) && Age < MajorHold)
		{
			Major = &Event;
		}
	}
	const FDodgeScoreEvent* Head = Major && Newest && !IsMajor(*Newest) ? Major : Newest;

	FString Main;
	FLinearColor MainColor = Paper;
	float MainPx = 34.f * S;
	float MainAge = 0.f;
	float MainLife = 1.f;
	bool bContinued = false; // A move's name gaining its rating: the line stays, it does not blink in again.
	bool bPower = false;
	FString Sub;
	FLinearColor SubColor = Gold;
	float SubAge = 0.f;
	float SubLife = PointsLife;
	double MomentEnd = -1.0;
	if (Head)
	{
		MainAge = AgeOf(*Head);
		MainLife = CalloutLife(*Head);
		MomentEnd = Head->RealTime + MomentSeconds;
		switch (Head->Kind)
		{
		case EDodgeScoreEventKind::PowerUp:
			bPower = AnnouncedPower != EDodgePower::Count;
			Main = AnnounceTitle.IsEmpty() ? Head->Title : AnnounceTitle;
			MainColor = AnnounceColor;
			MainPx = 40.f * S;
			Sub = (AnnounceTitle.IsEmpty() ? Head->Detail : AnnounceDetail).ToUpper();
			if (!AnnouncePerkTo.IsEmpty())
			{
				Sub += FString::Printf(TEXT("   \u00B7   PERK %s  >  %s"), *AnnouncePerkFrom, *AnnouncePerkTo);
			}
			SubColor = Paper;
			SubAge = MainAge;
			SubLife = MainLife;
			break;
		case EDodgeScoreEventKind::Move:
			Main = Head->Title;
			MainColor = Hex(0x8C, 0xD8, 0xFF);
			break;
		case EDodgeScoreEventKind::Multiplier:
			Main = FString::Printf(TEXT("MULTIPLIER  x%d"), Head->Multiplier);
			MainColor = MultiplierColor(Head->Multiplier);
			break;
		case EDodgeScoreEventKind::ChainBroken:
			Main = Head->Title;
			MainColor = Vermilion;
			break;
		default:
		{
			// The moment: everything scored with it, and the move it came out of.
			TArray<const FDodgeScoreEvent*, TInlineAllocator<6>> Moment;
			const FDodgeScoreEvent* Move = nullptr;
			for (const FDodgeScoreEvent& Event : Events)
			{
				const double Gap = Event.RealTime - Head->RealTime;
				if (Event.Kind == EDodgeScoreEventKind::Move && Gap <= 0.0 && Gap >= -MoveLeadSeconds)
				{
					Move = &Event; // The latest one before it.
				}
				else if ((&Event == Head || IsScoring(Event)) && FMath::Abs(Gap) <= MomentSeconds)
				{
					Moment.Add(&Event);
				}
			}
			// At most two parts: the move (if any), then the biggest ratings.
			TArray<FString, TInlineAllocator<2>> Parts;
			auto AddPart = [&Parts](const FString& Part)
			{
				if (!Part.IsEmpty() && Parts.Num() < 2 && !Parts.Contains(Part))
				{
					Parts.Add(Part);
				}
			};
			if (Move)
			{
				AddPart(Move->Title);
			}
			const FDodgeScoreEvent* Best = Head;
			int32 Points = 0;
			bool bGold = false;
			for (int32 Tier = 2; Tier >= 0; --Tier)
			{
				for (const FDodgeScoreEvent* Event : Moment)
				{
					if (Event->Tier != Tier)
					{
						continue;
					}
					Best = Best->Tier >= Event->Tier ? Best : Event;
					FString Part = Event->Title;
					if (Move && Part == Move->Title)
					{
						Part = Event->Detail; // The move's own dodge: its rating (CLOSE CALL), not its name again.
					}
					if (Move && Part == TEXT("PERFECT DODGE"))
					{
						Part = TEXT("PERFECT");
					}
					AddPart(Part);
				}
			}
			for (const FDodgeScoreEvent* Event : Moment)
			{
				Points += Event->Points;
				bGold |= Event->bGold;
			}
			if (!Move && Head->Kind != EDodgeScoreEventKind::MultiDodge)
			{
				AddPart(Head->Detail); // PERFECT DODGE, then the move that did it.
			}
			Main = FString::Join(Parts, TEXT("  \u00B7  "));
			MainPx = (Best->Tier >= 2 ? 40.f : 34.f) * S;
			MainColor = Best->Tier >= 2 ? Gold : Mix(Gold, Paper, 0.45f);
			if (!IsWhite(Best->Color))
			{
				MainColor = Vivid(Best->Color);
			}
			bContinued = Move && Head->RealTime - Move->RealTime < CalloutLife(*Move);
			if (bPoints && Points > 0)
			{
				Sub = FString::Printf(TEXT("+%s"), *Thousands(Points));
				if (Head->Multiplier > 1)
				{
					Sub += FString::Printf(TEXT("   x%d"), Head->Multiplier);
				}
				if (bGold)
				{
					Sub += TEXT("   GOLD x2");
				}
				SubAge = MainAge;
			}
			break;
		}
		}
	}

	// The points line: the newest scoring moment, if it came after the main line's (a close call that earned no
	// callout of its own replaces the points under an older one, newest first).
	if (bPoints)
	{
		for (int32 Index = Events.Num() - 1; Index >= 0; --Index)
		{
			const FDodgeScoreEvent& Event = Events[Index];
			const float Age = AgeOf(Event);
			if (Age < 0.f || Age > PointsLife || Event.Points <= 0 || !IsScoring(Event))
			{
				continue;
			}
			if (Event.RealTime > MomentEnd)
			{
				Sub = FString::Printf(TEXT("%s   +%s"), *Event.Title, *Thousands(Event.Points));
				if (Event.Multiplier > 1)
				{
					Sub += FString::Printf(TEXT("   x%d"), Event.Multiplier);
				}
				SubColor = Mix(Gold, Paper, 0.35f);
				SubAge = Age;
				SubLife = PointsLife;
			}
			break;
		}
	}

	// The lane sits under the wave clock, centred, well above the player; the wave banner and NEW HIGH SCORE win it.
	const float Hidden = 1.f - FMath::Max(WaveBannerAlpha, HighScoreAlpha);
	if (Hidden <= 0.01f || (Main.IsEmpty() && Sub.IsEmpty()))
	{
		return;
	}
	const float CX = C.W * 0.5f;
	const float LaneY = TopLine * S + 114.f * S;
	const float SubPx = 19.f * S;
	const float MainAlpha = Main.IsEmpty() ? 0.f
		: (bContinued ? 1.f : EaseOutCubic(MainAge / 0.08f)) * (1.f - EaseInCubic((MainAge - (MainLife - CalloutFadeOut)) / CalloutFadeOut)) * Hidden;
	const float SubAlpha = Sub.IsEmpty() ? 0.f
		: EaseOutCubic(SubAge / 0.1f) * (1.f - EaseInCubic((SubAge - (SubLife - CalloutFadeOut)) / CalloutFadeOut)) * Hidden;
	const float MainH = Main.IsEmpty() ? 0.f : C.LineHeight(EFont::DisplayItalic, MainPx);
	const FVector2D MainSize = Main.IsEmpty() ? FVector2D::ZeroVector : C.Measure(Main, EFont::DisplayItalic, MainPx, 1.5f * S);
	const FVector2D SubSize = Sub.IsEmpty() ? FVector2D::ZeroVector : C.Measure(Sub, EFont::Heading, SubPx, 2.5f * S);
	const float IconR = bPower ? MainH * 0.42f : 0.f;
	const float IconGap = bPower ? 14.f * S : 0.f;

	// A soft ink band behind both lines, so they read over the snow, the sky and the lanterns alike.
	const float PlateAlpha = 0.4f * FMath::Max(MainAlpha, SubAlpha);
	const float PlateHalf = FMath::Max(MainSize.X + IconR * 2.f + IconGap, SubSize.X) * 0.5f + 80.f * S;
	const float PlateTop = (Main.IsEmpty() ? LaneY + MainH : LaneY) - 6.f * S;
	const float PlateBottom = LaneY + MainH + (Sub.IsEmpty() ? 0.f : SubSize.Y + 4.f * S) + 6.f * S;
	C.Band(CX, PlateTop, PlateHalf, PlateBottom - PlateTop, WithAlpha(Ink, PlateAlpha), 0.55f);

	if (MainAlpha > 0.f)
	{
		const float Pop = bContinued ? 1.f : 1.f + 0.1f * (1.f - EaseOutBack(MainAge / 0.22f, 2.f));
		const float GroupW = MainSize.X + IconR * 2.f + IconGap;
		const float TextCX = CX + (IconR * 2.f + IconGap) * 0.5f;
		if (bPower)
		{
			const FVector2D Icon(CX - GroupW * 0.5f + IconR, LaneY + MainH * 0.5f);
			C.Disc(Icon, IconR, WithAlpha(Ink, 0.85f * MainAlpha), 32);
			C.Arc(Icon, IconR, 2.5f * S, WithAlpha(MainColor, MainAlpha), 1.f, 0.f, 32);
			C.PowerGlyph(AnnouncedPower, Icon, IconR * 0.55f, WithAlpha(MainColor, MainAlpha));
		}
		C.Text(Main, EFont::DisplayItalic, MainPx, TextCX, LaneY, WithAlpha(MainColor, MainAlpha), EAlign::Center, 1.5f * S, Pop);
	}
	if (SubAlpha > 0.f)
	{
		C.Text(Sub, EFont::Heading, SubPx, CX, LaneY + MainH + 2.f * S, WithAlpha(SubColor, SubAlpha), EAlign::Center, 2.5f * S);
	}
}

void ADodgeHUD::GatherActivePowers(const ADodgeGameMode* GameMode, const ADodgeCharacter* Player, const ADodgePlayerController* Controller,
	TArray<FActivePower>& Out)
{
	if (Player && Player->HasShield())
	{
		Out.Add({ EDodgePower::Shield, Player->GetShieldRemaining(), 0 });
	}
	if (Controller && Controller->GetFreeFocusRemaining() > 0.f)
	{
		Out.Add({ EDodgePower::Focus, Controller->GetFreeFocusRemaining(), 0 });
	}
	if (GameMode->GetSmokeRemaining() > 0.f)
	{
		Out.Add({ EDodgePower::Smoke, GameMode->GetSmokeRemaining(), 0 });
	}
	if (GameMode->GetGoldRemaining() > 0.f)
	{
		Out.Add({ EDodgePower::Gold, GameMode->GetGoldRemaining(), 0 });
	}
	if (Player && Player->HasKickBack())
	{
		Out.Add({ EDodgePower::KickBack, Player->GetKickBackRemaining(), Player->GetKickBackCharges() });
	}
	if (GameMode->GetCloneRemaining() > 0.f)
	{
		Out.Add({ EDodgePower::ShadowClone, GameMode->GetCloneRemaining(), 0 });
	}
	if (GameMode->GetSpeedRemaining() > 0.f)
	{
		Out.Add({ EDodgePower::SuperSpeed, GameMode->GetSpeedRemaining(), 0 });
	}
	if (GameMode->IsStillWater())
	{
		Out.Add({ EDodgePower::StillWater, GameMode->GetStillWaterRemaining(), 0 });
	}
	if (GameMode->GetCloudRemaining() > 0.f)
	{
		Out.Add({ EDodgePower::CloudStep, GameMode->GetCloudRemaining(), 0 });
	}
	if (GameMode->GetSkatesRemaining() > 0.f)
	{
		Out.Add({ EDodgePower::IceSkates, GameMode->GetSkatesRemaining(), 0 });
	}
	// The Thunder Clap waits in its slot, with its button, until it is used.
	if (GameMode->GetThunderCharges() > 0)
	{
		Out.Add({ EDodgePower::ThunderClap, -1.f, GameMode->GetThunderCharges() });
	}
}

void ADodgeHUD::DrawPowerCards(FDodgeCanvas& C, const ADodgeGameMode* GameMode, const ADodgeCharacter* Player, const ADodgePlayerController* Controller)
{
	TArray<FActivePower> Active;
	GatherActivePowers(GameMode, Player, Controller, Active);
	const double Now = UINow();

	// Remember each power's full length (the most it has had left) and when it came on, for the timers and slide-ins.
	bool bOn[static_cast<int32>(EDodgePower::Count)] = {};
	for (const FActivePower& Power : Active)
	{
		const int32 Index = static_cast<int32>(Power.Power);
		bOn[Index] = true;
		if (PowerFullSeconds[Index] <= 0.f || Power.Seconds > PowerFullSeconds[Index] + 0.05f)
		{
			if (PowerFullSeconds[Index] <= 0.f)
			{
				PowerSince[Index] = Now;
			}
			// A stored power (Seconds < 0, the Thunder Clap) has no timer: any positive value marks it as seen.
			PowerFullSeconds[Index] = Power.Seconds < 0.f ? 1.f : Power.Seconds;
		}
	}
	for (int32 Index = 0; Index < static_cast<int32>(EDodgePower::Count); ++Index)
	{
		if (!bOn[Index])
		{
			PowerFullSeconds[Index] = 0.f;
		}
	}

	const float S = C.S;

	// The same powers as small badges over the player's head, where the eyes are during play.
	if (Player && !Active.IsEmpty())
	{
		FVector2D Head;
		if (APlayerController* PC = GetOwningPlayerController();
			PC && PC->ProjectWorldLocationToScreen(Player->GetActorLocation() + FVector(0.f, 0.f, 135.f), Head, true))
		{
			const float Step = 34.f * S;
			for (int32 Slot = 0; Slot < Active.Num(); ++Slot)
			{
				const FActivePower& Power = Active[Slot];
				const int32 Index = static_cast<int32>(Power.Power);
				const FLinearColor Color = PowerColor(Power.Power);
				const float In = EaseOutBack(static_cast<float>(Now - PowerSince[Index]) / 0.3f, 2.5f);
				const bool bEnding = Power.Seconds >= 0.f && Power.Seconds < 3.f;
				const float Blink = bEnding ? 0.5f + 0.5f * FMath::Abs(FMath::Cos(static_cast<float>(Now) * 7.f)) : 1.f;
				const FVector2D At(Head.X + (Slot - (Active.Num() - 1) * 0.5f) * Step, Head.Y - 26.f * S);
				const float R = 13.f * S * FMath::Max(In, 0.f);
				const float Fraction = PowerFullSeconds[Index] > 0.f && Power.Seconds >= 0.f ? Saturate(Power.Seconds / PowerFullSeconds[Index]) : 1.f;
				C.Glow(At, R * 1.8f, R * 1.8f, WithAlpha(Color, 0.14f * Blink));
				C.Disc(At, R, WithAlpha(Ink, 0.85f), 24);
				C.Arc(At, R + 2.f * S, 2.5f * S, WithAlpha(Ink, 0.5f), 1.f, 0.f, 24);
				C.Arc(At, R + 2.f * S, 2.5f * S, WithAlpha(bEnding ? Vermilion : Color, Blink), Fraction, 0.f, 24);
				C.PowerGlyph(Power.Power, At, R * 0.55f, WithAlpha(Color, Blink));
				for (int32 Pip = 0; Pip < Power.Charges; ++Pip)
				{
					C.Diamond(At + FVector2D((Pip - (Power.Charges - 1) * 0.5f) * 8.f * S, R + 9.f * S), 3.f * S, 3.5f * S, Color);
				}
			}
		}
	}

	const float CardH = 74.f * S;
	const float Left = Margin * S;
	float Bottom = C.H - Margin * S;
	for (int32 Slot = Active.Num() - 1; Slot >= 0; --Slot)
	{
		const FActivePower& Power = Active[Slot];
		const int32 Index = static_cast<int32>(Power.Power);
		const FLinearColor Color = PowerColor(Power.Power);
		const float Age = static_cast<float>(Now - PowerSince[Index]);
		const float In = EaseOutCubic(Age / 0.3f);
		const bool bStored = Power.Seconds < 0.f;
		const bool bEnding = !bStored && Power.Seconds < 3.f;
		const float Blink = bEnding ? 0.55f + 0.45f * FMath::Abs(FMath::Cos(static_cast<float>(Now) * 7.f)) : 1.f;
		const float X = Left - (1.f - In) * 80.f * S;
		const float Y = Bottom - CardH;
		C.Opacity = In;

		// Wide enough that the seconds never sit on the name or the description.
		const float NameW = C.Measure(ADodgePickup::GetName(Power.Power), EFont::Heading, 25.f * S, 2.f * S).X + (Power.Charges > 0 ? 70.f * S : 0.f);
		const float DescW = C.Measure(ADodgePickup::GetDescription(Power.Power), EFont::Medium, 16.f * S).X;
		const float CardW = FMath::Max(360.f * S, 82.f * S + FMath::Max(NameW, DescW) + 84.f * S);

		// The plate: ink fading to the right, the power's colour down the left edge, a glow behind the icon.
		C.RectH(X - Margin * S * 0.5f, Y, CardW + Margin * S * 0.5f, CardH, WithAlpha(Ink, 0.72f), WithAlpha(Ink, 0.f));
		C.Rect(X - Margin * S * 0.5f, Y, 4.f * S, CardH, WithAlpha(Color, Blink));
		const FVector2D Icon(X + 38.f * S, Y + CardH * 0.5f);
		const float Fraction = PowerFullSeconds[Index] > 0.f && !bStored ? Saturate(Power.Seconds / PowerFullSeconds[Index]) : 1.f;
		C.Glow(Icon, 54.f * S, 54.f * S, WithAlpha(Color, 0.28f * Blink));
		C.Disc(Icon, 27.f * S, WithAlpha(Ink, 0.9f), 32);
		C.Arc(Icon, 30.f * S, 4.f * S, WithAlpha(Ink, 0.6f));
		C.Arc(Icon, 30.f * S, 4.f * S, WithAlpha(bEnding ? Vermilion : Color, Blink), Fraction);
		C.PowerGlyph(Power.Power, Icon, 15.f * S, WithAlpha(Color, Blink));

		const float TextX = X + 82.f * S;
		const FVector2D Name = C.Text(ADodgePickup::GetName(Power.Power), EFont::Heading, 25.f * S, TextX, Y + 9.f * S, Color, EAlign::Left, 2.f * S);
		if (Power.Charges > 0)
		{
			// Kick-back's kicks left (or the thunder claps held), as pips after the name (as many as the perks give).
			const FDodgePowerTuning Tuning = GameMode->GetPowerTuning();
			const int32 Pips = FMath::Max(Power.Charges, Power.Power == EDodgePower::ThunderClap ? Tuning.ThunderCharges : Tuning.KickBackCharges);
			for (int32 Pip = 0; Pip < Pips; ++Pip)
			{
				const FVector2D PipCentre(TextX + Name.X + 18.f * S + Pip * 17.f * S, Y + 9.f * S + Name.Y * 0.5f);
				if (Pip < Power.Charges)
				{
					C.Diamond(PipCentre, 6.f * S, 7.f * S, Color);
				}
				else
				{
					C.DiamondOutline(PipCentre, 5.f * S, 6.f * S, 1.5f * S, WithAlpha(PaperDim, 0.6f));
				}
			}
		}
		if (bStored)
		{
			// A stored power: its button where the seconds would be, breathing gently so it is noticed.
			const bool bPad = UsePadPrompts();
			C.Text(bPad ? TEXT("PRESS {PAD}") : TEXT("PRESS {K:G}"), EFont::Heading, 16.f * S, TextX, Y + 42.f * S,
				WithAlpha(Paper, 0.75f + 0.25f * FMath::Sin(static_cast<float>(Now) * 4.f)));
		}
		else
		{
			C.Text(ADodgePickup::GetDescription(Power.Power), EFont::Medium, 16.f * S, TextX, Y + 42.f * S, WithAlpha(PaperDim, 0.95f));
			C.Text(FString::Printf(TEXT("%d"), FMath::CeilToInt(Power.Seconds)), EFont::Display, 30.f * S, X + CardW - 22.f * S, Y + 14.f * S,
				bEnding ? WithAlpha(Vermilion, Blink) : Paper, EAlign::Right);
			C.Text(TEXT("S"), EFont::Heading, 14.f * S, X + CardW - 8.f * S, Y + 30.f * S, WithAlpha(PaperDim, 0.8f), EAlign::Right);
		}
		C.Opacity = 1.f;
		Bottom -= CardH + 10.f * S;
	}
}

void ADodgeHUD::DrawWaveBanner(FDodgeCanvas& C, const ADodgeGameMode* GameMode)
{
	if (GameMode->IsLevelCleared() || GameMode->GetBannerText().IsEmpty())
	{
		return;
	}
	const float Age = static_cast<float>(UINow() - GameMode->GetBannerRealTime());
	constexpr float Life = 2.5f;
	if (Age < 0.f || Age > Life)
	{
		return;
	}
	const float S = C.S;
	const float CX = C.W * 0.5f;
	const float CY = C.H * 0.27f;
	const float Open = EaseOutCubic(Age / 0.3f);
	const float Close = EaseInCubic((Age - (Life - 0.4f)) / 0.4f);
	const float Alpha = Open * (1.f - Close);
	WaveBannerAlpha = Alpha;

	// An ink band wipes open from the middle, gold hairlines above and below.
	const float BandH = 150.f * S;
	C.Band(CX, CY - BandH * 0.5f, C.W * 0.42f * Open, BandH, WithAlpha(Ink, 0.62f * Alpha), 0.35f);
	C.Rule(CX, CY - BandH * 0.5f, C.W * 0.30f * Open, 2.f * S, WithAlpha(Gold, 0.9f * Alpha));
	C.Rule(CX, CY + BandH * 0.5f, C.W * 0.30f * Open, 2.f * S, WithAlpha(Gold, 0.9f * Alpha));

	// The title slides in a little and settles; on the way out it drifts on.
	const float Slide = (1.f - Open) * -50.f * S + Close * 50.f * S;
	const float Scale = 1.f + 0.12f * (1.f - EaseOutCubic(Age / 0.45f));
	C.GlowText(GameMode->GetBannerText(), EFont::DisplayItalic, 92.f * S, CX + Slide, CY - 70.f * S, WithAlpha(Paper, Alpha),
		WithAlpha(Gold, Alpha), 4.f * S, EAlign::Center, 6.f * S, Scale);
	if (!GameMode->GetBannerSubtext().IsEmpty())
	{
		const float SubAlpha = Alpha * EaseOutCubic((Age - 0.15f) / 0.3f);
		C.Text(GameMode->GetBannerSubtext().ToUpper(), EFont::Heading, 22.f * S, CX - Slide * 0.5f, CY + 32.f * S, WithAlpha(Gold, SubAlpha),
			EAlign::Center, 5.f * S);
	}
}

void ADodgeHUD::DrawHighScoreMoment(FDodgeCanvas& C)
{
	HighScoreAlpha = 0.f;
	float Age = static_cast<float>(UINow() - HighScoreTime);
	constexpr float Life = 2.2f;
	if (Age >= 0.f && Age < 0.25f && WaveBannerAlpha > 0.02f)
	{
		// Wait for the wave banner to clear, so the two never stack.
		HighScoreTime = UINow();
		return;
	}
	if (Age < 0.f || Age > Life)
	{
		return;
	}
	const float S = C.S;
	const float CX = C.W * 0.5f;
	// In the callout lane (which gives way to it while it shows).
	const float Y = TopLine * S + 118.f * S;
	const float Alpha = InHoldOut(Age, 0.2f, Life - 0.6f, 0.4f);
	HighScoreAlpha = Alpha;
	C.Band(CX, Y - 8.f * S, 360.f * S, 62.f * S, WithAlpha(Ink, 0.5f * Alpha), 0.3f);
	// A shine sweeps across the words.
	const FVector2D Size = C.Measure(TEXT("NEW HIGH SCORE"), EFont::DisplayItalic, 40.f * S, 8.f * S);
	C.GlowText(TEXT("NEW HIGH SCORE"), EFont::DisplayItalic, 40.f * S, CX, Y, WithAlpha(Gold, Alpha), WithAlpha(Gold, Alpha), 3.f * S,
		EAlign::Center, 8.f * S, 1.f + 0.25f * (1.f - EaseOutBack(Age / 0.35f, 2.f)));
	const float Sweep = Saturate((Age - 0.2f) / 0.8f);
	if (Sweep > 0.f && Sweep < 1.f)
	{
		const float SX = CX - Size.X * 0.6f + Size.X * 1.2f * Sweep;
		C.Slant(SX - 20.f * S, Y - 4.f * S, 26.f * S, Size.Y + 8.f * S, 16.f * S, WithAlpha(Paper, 0.f), WithAlpha(Paper, 0.45f * Alpha));
	}
}

void ADodgeHUD::DrawHints(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad)
{
	const float S = C.S;
	const float Right = C.W - Margin * S;
	const float Bottom = C.H - Margin * S;

	// Practice: its two buttons, small in the corner (the throwing toggle, the practice menu).
	if (GameMode->IsPractice())
	{
		const bool bThrowing = GameMode->GetPracticeOptions().bThrowing;
		const FString Toggle = FString::Printf(TEXT("%s %s"), bGamepad ? TEXT("{PAD}") : TEXT("{K:B}"), bThrowing ? TEXT("STOP THROWING") : TEXT("START THROWING"));
		C.Glow(FVector2D(Right - 240.f * S, Bottom - 12.f * S), 330.f * S, 46.f * S, WithAlpha(Ink, 0.4f));
		C.Text(FString::Printf(TEXT("%s     %s PRACTICE MENU"), *Toggle, bGamepad ? TEXT("{OPT}") : TEXT("{K:ESC}")), EFont::Heading, 17.f * S, Right,
			Bottom - 22.f * S, WithAlpha(Paper, 0.75f), EAlign::Right, 2.f * S);
		return;
	}
	if (GameMode->IsWaitingToStart())
	{
		return; // The title is up.
	}
	if (GameMode->IsGameOver())
	{
		return;
	}

	// The pause button, small and quiet in the corner.
	C.Text(bGamepad ? TEXT("{OPT} PAUSE") : TEXT("{K:ESC} PAUSE"), EFont::Heading, 17.f * S, Right, Bottom - 22.f * S, WithAlpha(Paper, 0.55f),
		EAlign::Right, 2.f * S);

	// One tip at the start of the round, then nothing.
	if (PlayStartTime >= 0.0)
	{
		const float Age = static_cast<float>(UINow() - PlayStartTime);
		const float Alpha = InHoldOut(Age - 3.f, 0.4f, 5.f, 0.6f);
		if (Alpha > 0.f)
		{
			C.Glow(FVector2D(C.W * 0.5f, Bottom - 16.f * S), 470.f * S, 46.f * S, WithAlpha(Ink, 0.55f * Alpha));
			C.Text(TEXT("DODGE CLOSE, MID-MOVE, TO BUILD YOUR MULTIPLIER"), EFont::Heading, 19.f * S, C.W * 0.5f, Bottom - 30.f * S,
				WithAlpha(Paper, 0.9f * Alpha), EAlign::Center, 3.f * S);
		}
	}
}

void ADodgeHUD::DrawThreatArrows(FDodgeCanvas& C)
{
	APlayerController* Controller = GetOwningPlayerController();
	if (!Controller || !Controller->PlayerCameraManager)
	{
		return;
	}
	const FVector ViewLocation = Controller->PlayerCameraManager->GetCameraLocation();
	const FRotationMatrix View(Controller->PlayerCameraManager->GetCameraRotation());
	const float W = C.W;
	const float H = C.H;
	const float S = C.S;
	const float EdgeMargin = 70.f * S;
	const float Pulse = 0.6f + 0.4f * FMath::Sin(static_cast<float>(UINow()) * 14.f);

	auto Arrow = [&](const FVector& Target, const FLinearColor& Color, float Size)
	{
		FVector2D Screen;
		if (Controller->ProjectWorldLocationToScreen(Target, Screen, true)
			&& Screen.X > EdgeMargin && Screen.X < W - EdgeMargin && Screen.Y > EdgeMargin && Screen.Y < H - EdgeMargin)
		{
			return; // On screen: the thing itself is the warning.
		}
		const FVector Offset = Target - ViewLocation;
		FVector2D Direction(FVector::DotProduct(Offset, View.GetUnitAxis(EAxis::Y)), -FVector::DotProduct(Offset, View.GetUnitAxis(EAxis::Z)));
		if (!Direction.Normalize())
		{
			return;
		}
		const FVector2D Centre(W * 0.5f, H * 0.5f);
		const float ScaleX = Direction.X != 0.f ? (W * 0.5f - EdgeMargin) / FMath::Abs(Direction.X) : BIG_NUMBER;
		const float ScaleY = Direction.Y != 0.f ? (H * 0.5f - EdgeMargin) / FMath::Abs(Direction.Y) : BIG_NUMBER;
		const FVector2D Tip = Centre + Direction * FMath::Min(ScaleX, ScaleY);
		const FVector2D Side(-Direction.Y, Direction.X);
		const float Length = Size * S;
		// A chevron with a dark edge, and a glow in its colour.
		C.Glow(Tip - Direction * Length * 0.5f, Length * 1.4f, Length * 1.4f, WithAlpha(Color, 0.3f * Color.A));
		const FVector2D Back = Tip - Direction * Length;
		const FVector2D Notch = Tip - Direction * Length * 0.62f;
		C.Tri(Tip + Direction * 2.f * S, Back + Side * Length * 0.72f, Notch, WithAlpha(Ink, 0.6f * Color.A));
		C.Tri(Tip + Direction * 2.f * S, Notch, Back - Side * Length * 0.72f, WithAlpha(Ink, 0.6f * Color.A));
		C.Tri(Tip, Back + Side * Length * 0.6f, Notch, Color);
		C.Tri(Tip, Notch, Back - Side * Length * 0.6f, Color);
	};

	// The game mode's lists of throwers, power-ups and weapons, not three walks over every actor each frame.
	const ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	ForEachLive<ADodgeLauncher>(GetWorld(), GameMode ? &GameMode->GetLaunchers() : nullptr, [&](const ADodgeLauncher* Launcher)
	{
		if (Launcher->IsCharging())
		{
			Arrow(Launcher->GetActorLocation() + FVector(0.f, 0.f, 150.f), WithAlpha(WeaponColor(Launcher->GetPendingType()), Pulse), 34.f);
		}
	});
	ForEachLive<ADodgePickup>(GetWorld(), GameMode ? &GameMode->GetLivePickups() : nullptr, [&](const ADodgePickup* Pickup)
	{
		Arrow(Pickup->GetActorLocation() + FVector(0.f, 0.f, 100.f), WithAlpha(PowerColor(Pickup->GetPower()), 0.85f), 28.f);
	});
	ForEachLive<ADodgeProjectile>(GetWorld(), GameMode ? &GameMode->GetProjectiles() : nullptr, [&](const ADodgeProjectile* Weapon)
	{
		if (Weapon->IsIncoming())
		{
			Arrow(Weapon->GetActorLocation(), WithAlpha(WeaponColor(Weapon->GetType()), 0.9f), 22.f);
		}
	});
}

void ADodgeHUD::DrawPickupLabels(FDodgeCanvas& C)
{
	APlayerController* Controller = GetOwningPlayerController();
	if (!Controller)
	{
		return;
	}
	const float S = C.S;
	const ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	ForEachLive<ADodgePickup>(GetWorld(), GameMode ? &GameMode->GetLivePickups() : nullptr, [&](const ADodgePickup* Pickup)
	{
		if (Pickup->IsHidden())
		{
			return;
		}
		FVector2D Screen;
		if (!Controller->ProjectWorldLocationToScreen(Pickup->GetActorLocation() + FVector(0.f, 0.f, 230.f), Screen, true))
		{
			return;
		}
		const FLinearColor Color = PowerColor(Pickup->GetPower());
		const FString Name = ADodgePickup::GetName(Pickup->GetPower());
		const FVector2D Size = C.Measure(Name, EFont::Heading, 19.f * S, 2.f * S);
		C.SoftRect(Screen.X - Size.X * 0.5f - 6.f * S, Screen.Y + 2.f * S, Size.X + 12.f * S, Size.Y - 4.f * S, WithAlpha(Ink, 0.55f), 10.f * S);
		C.Text(Name, EFont::Heading, 19.f * S, Screen.X, Screen.Y, Color, EAlign::Center, 2.f * S);
		const float BarW = 70.f * S;
		const float Left = Pickup->GetTimeLeftFraction();
		C.RoundRect(Screen.X - BarW * 0.5f, Screen.Y + Size.Y + 4.f * S, BarW, 4.f * S, 2.f * S, WithAlpha(Ink, 0.6f));
		C.RoundRect(Screen.X - BarW * 0.5f, Screen.Y + Size.Y + 4.f * S, FMath::Max(BarW * Left, 4.f * S), 4.f * S, 2.f * S,
			Left < 0.3f ? Vermilion : Color);
	});
}

// ---- Victory ------------------------------------------------------------------------------------

void ADodgeHUD::DrawVictory(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad)
{
	const ADodgeVictory* Victory = GameMode->GetVictory();
	if (!Victory)
	{
		return;
	}
	const float S = C.S;
	const float Age = Victory->GetAge();
	const float CX = C.W * 0.5f;
	// Everything fades out over the last moment, as the results come in.
	const float Out = 1.f - EaseInOut((Age - (ADodgeVictory::Length - 0.4f)) / 0.4f);

	// Cinema bars close in, and the edges darken.
	const float Bars = EaseInOut(Age / 0.6f) * Out;
	const float BarH = 92.f * S * Bars;
	C.Rect(0.f, 0.f, C.W, BarH, WithAlpha(Ink, 0.96f));
	C.Rect(0.f, C.H - BarH, C.W, BarH, WithAlpha(Ink, 0.96f));
	C.Vignette(WithAlpha(Ink, 0.45f * Bars), 380.f * S);

	// Fireworks in the sky either side of the title: a rocket's thin trail climbing, then a round burst of streaks
	// that spread, droop and fade, with an inner ring in a second colour. Each one's pattern is fixed by its seed.
	for (int32 Index = 0; Index < ADodgeVictory::FireworkCount; ++Index)
	{
		const ADodgeVictory::FFirework Firework = ADodgeVictory::GetFirework(Index);
		const float T = Age - Firework.LaunchAt;
		if (T < 0.f)
		{
			continue;
		}
		const FVector2D Centre(Firework.Screen.X * C.W, Firework.Screen.Y * C.H);
		if (T < ADodgeVictory::FireworkRise)
		{
			const FVector2D From = Centre + FVector2D(0.f, 230.f * S);
			const FVector2D Head = FMath::Lerp(From, Centre, EaseOutCubic(T / ADodgeVictory::FireworkRise));
			const FVector2D Tail = FMath::Lerp(From, Centre, EaseOutCubic(FMath::Max(0.f, T - 0.14f) / ADodgeVictory::FireworkRise));
			C.Line(Tail, Head, 2.5f * S, WithAlpha(FLinearColor(1.f, 0.85f, 0.55f), 0.75f * Out));
			C.Glow(Head, 9.f * S, 9.f * S, WithAlpha(FLinearColor(1.f, 0.9f, 0.7f), 0.9f * Out));
			continue;
		}
		const float B = T - ADodgeVictory::FireworkRise;
		if (B > ADodgeVictory::FireworkLife)
		{
			continue;
		}
		const float Life = B / ADodgeVictory::FireworkLife;
		const float Fade = (1.f - FMath::SmoothStep(0.5f, 1.f, Life)) * Out;
		if (B < 0.3f)
		{
			const float Flash = 1.f - B / 0.3f;
			C.Glow(Centre, 110.f * S * (0.6f + B * 2.f), 110.f * S * (0.6f + B * 2.f), WithAlpha(FMath::Lerp(Firework.Color, FLinearColor::White, 0.5f), 0.55f * Flash * Out));
		}
		FRandomStream Random(Firework.Seed);
		const float Radius = Random.FRandRange(120.f, 165.f) * S;
		auto Spark = [&](float Angle, float Reach, float Thick, const FLinearColor& Color, bool bGlow)
		{
			const FVector2D Dir(FMath::Cos(Angle), FMath::Sin(Angle));
			auto At = [&](float Time) { return Centre + Dir * Reach * (1.f - FMath::Exp(-4.2f * Time)) + FVector2D(0.f, 55.f * S * Time * Time); };
			const FVector2D Head = At(B);
			const FVector2D Tail = At(FMath::Max(0.f, B - 0.24f));
			// Late on, the stars twinkle as they go.
			const float Twinkle = Life > 0.55f ? 0.6f + 0.4f * FMath::Sin(B * 40.f + Angle * 13.f) : 1.f;
			C.Line(Tail, Head, Thick * (1.f - 0.45f * Life), WithAlpha(Color, 0.9f * Fade * Twinkle));
			C.Disc(Head, Thick * 0.85f, WithAlpha(FMath::Lerp(Color, FLinearColor::White, 0.3f), Fade * Twinkle), 8);
			C.Glow(Head, Thick * (bGlow ? 4.5f : 3.f), Thick * (bGlow ? 4.5f : 3.f), WithAlpha(Color, (bGlow ? 0.45f : 0.25f) * Fade * Twinkle), DodgeUI::Clear, 12);
		};
		constexpr int32 Rays = 34;
		for (int32 Ray = 0; Ray < Rays; ++Ray)
		{
			const float Angle = UE_TWO_PI * Ray / Rays + Random.FRandRange(-0.07f, 0.07f);
			Spark(Angle, Radius * Random.FRandRange(0.8f, 1.f), 4.4f * S, Firework.Color, Ray % 2 == 0);
		}
		for (int32 Ray = 0; Ray < 14; ++Ray)
		{
			const float Angle = UE_TWO_PI * Ray / 14 + Random.FRandRange(-0.1f, 0.1f);
			Spark(Angle, Radius * 0.48f * Random.FRandRange(0.85f, 1.f), 3.4f * S, Firework.Inner, false);
		}
	}

	// The burst: a gold flash over the whole screen as the title lands.
	const float FlashAge = Age - ADodgeVictory::TitleAt;
	if (FlashAge > 0.f && FlashAge < 0.6f)
	{
		const float Flash = 1.f - EaseOutCubic(FlashAge / 0.6f);
		C.Rect(0.f, 0.f, C.W, C.H, WithAlpha(FLinearColor(1.f, 0.82f, 0.45f), 0.32f * Flash));
		C.Glow(FVector2D(CX, C.H * 0.5f), C.W * 0.5f, C.H * 0.6f, WithAlpha(FLinearColor(1.f, 0.9f, 0.7f), 0.35f * Flash));
	}

	// The title: LEVEL N CLEAR slams down from big, shakes on impact, and a brush stroke sweeps under it.
	const float TitleAge = Age - ADodgeVictory::TitleAt;
	const float TitleY = 136.f * S;
	if (TitleAge > 0.f)
	{
		const float Fall = Saturate(TitleAge / 0.22f);
		const float Scale = FMath::Lerp(2.4f, 1.f, EaseInCubic(Fall));
		const float Impact = TitleAge - 0.22f;
		const float Shake = Impact > 0.f ? 10.f * S * FMath::Exp(-Impact * 12.f) * FMath::Sin(Impact * 65.f) : 0.f;
		const FString Title = FString::Printf(TEXT("LEVEL %d CLEAR"), GameMode->GetLevelNumber());
		const float Px = 128.f * S;
		const FVector2D Size = C.Measure(Title, EFont::DisplayItalic, Px, 6.f * S);
		if (Impact > 0.f)
		{
			const float Stroke = EaseOutCubic(Impact / 0.35f);
			const float StrokeW = (Size.X + 220.f * S) * Stroke;
			C.Slant(CX - (Size.X + 220.f * S) * 0.5f, TitleY + Size.Y * 0.48f, StrokeW, 46.f * S, 22.f * S,
				WithAlpha(Vermilion, 0.92f * Out), WithAlpha(VermilionDeep, 0.f));
			// A ring of light bursting off it.
			const float Ring = Saturate(Impact / 0.6f);
			C.Glow(FVector2D(CX, TitleY + Size.Y * 0.5f), Size.X * (0.5f + 0.4f * Ring), 140.f * S * (0.6f + Ring),
				WithAlpha(Gold, 0.4f * (1.f - Ring) * Out));
		}
		C.GlowText(Title, EFont::DisplayItalic, Px, CX + Shake, TitleY - Shake * 0.4f, WithAlpha(Paper, Fall * Out), WithAlpha(Gold, 0.85f * Fall * Out),
			5.f * S, EAlign::Center, 6.f * S, Scale);

		// The level's name, tracked wide between two gold rules.
		const float NameIn = EaseOutCubic((TitleAge - 0.35f) / 0.4f) * Out;
		if (NameIn > 0.f)
		{
			const FString Name = GameMode->GetLevelName();
			const float NameY = TitleY + Size.Y + 6.f * S;
			const FVector2D NameSize = C.Measure(Name, EFont::Heading, 28.f * S, 12.f * S);
			C.Text(Name, EFont::Heading, 28.f * S, CX, NameY, WithAlpha(Gold, NameIn), EAlign::Center, 12.f * S);
			const float RuleW = 180.f * S * NameIn;
			C.RectH(CX - NameSize.X * 0.5f - 30.f * S - RuleW, NameY + NameSize.Y * 0.5f, RuleW, 2.f * S, WithAlpha(Gold, 0.f), WithAlpha(Gold, NameIn));
			C.RectH(CX + NameSize.X * 0.5f + 30.f * S, NameY + NameSize.Y * 0.5f, RuleW, 2.f * S, WithAlpha(Gold, NameIn), WithAlpha(Gold, 0.f));
		}
	}

	// The stars, low in the frame: three slots, each earned one landing with a ring and a glow.
	const int32 Stars = GameMode->GetStars();
	const float StarY = C.H - 252.f * S;
	const float StarStep = 104.f * S;
	for (int32 Index = 0; Index < 3; ++Index)
	{
		const FVector2D Centre(CX + (Index - 1) * StarStep, StarY + (Index == 1 ? -14.f * S : 0.f));
		const float SlotIn = EaseOutCubic((Age - ADodgeVictory::StarsAt + 0.3f) / 0.3f) * Out;
		if (SlotIn <= 0.f)
		{
			continue;
		}
		const float Radius = (Index == 1 ? 42.f : 35.f) * S;
		C.Star(Centre, Radius, WithAlpha(Ink, 0.55f * SlotIn));
		C.Star(Centre, Radius * 0.9f, WithAlpha(PaperDim, 0.18f * SlotIn));
		const float LandAge = Age - ADodgeVictory::StarAt(Index);
		if (Index >= Stars || LandAge < 0.f)
		{
			continue;
		}
		const float Fall = Saturate(LandAge / 0.18f);
		const float Scale = FMath::Lerp(2.6f, 1.f, EaseInCubic(Fall));
		const float Impact = LandAge - 0.18f;
		if (Impact > 0.f && Impact < 0.55f)
		{
			const float T = Impact / 0.55f;
			C.Arc(Centre, Radius * (1.f + 1.3f * EaseOutCubic(T)), 5.f * S * (1.f - T) + 0.5f, WithAlpha(Gold, 0.85f * (1.f - T) * Out));
		}
		C.Glow(Centre, Radius * 2.2f, Radius * 2.2f, WithAlpha(Gold, 0.4f * Fall * Out));
		C.Star(Centre, Radius * Scale, WithAlpha(Gold, Fall * Out));
		C.Star(Centre, Radius * Scale * 0.55f, WithAlpha(FLinearColor(1.f, 0.93f, 0.7f), 0.5f * Fall * Out));
	}

	if (DodgeAutopilot::IsCleanHUD())
	{
		return; // Trailer frames: the title, the fireworks and the stars only (no counting score, NEW BEST or CONTINUE).
	}

	// The score counts up under the stars.
	const float ScoreAge = Age - ADodgeVictory::ScoreAt;
	const int32 Final = GameMode->GetScoreKeeper() ? GameMode->GetScoreKeeper()->GetRoundStatsRef().FinalScore : 0;
	const float ScoreY = C.H - 200.f * S;
	if (ScoreAge > 0.f)
	{
		const float In = EaseOutCubic(ScoreAge / 0.3f) * Out;
		const float Count = EaseOutCubic(ScoreAge / ADodgeVictory::ScoreSeconds);
		C.Text(TEXT("SCORE"), EFont::Heading, 18.f * S, CX, ScoreY, WithAlpha(PaperDim, In), EAlign::Center, 8.f * S);
		C.GlowText(Thousands(FMath::RoundToInt(Final * Count)), EFont::Display, 56.f * S, CX, ScoreY + 18.f * S, WithAlpha(Paper, In),
			WithAlpha(Gold, (0.15f + 0.5f * (1.f - Count)) * In), 3.f * S, EAlign::Center, 2.f * S);
	}

	// NEW BEST, stamped on beside the score.
	const float BestAge = Age - ADodgeVictory::BestAt;
	if (GameMode->IsNewBest() && BestAge > 0.f)
	{
		const float In = EaseOutCubic(BestAge / 0.2f) * Out;
		const float Pop = 1.f + 0.35f * (1.f - EaseOutBack(BestAge / 0.35f, 2.5f));
		const float BX = CX + 250.f * S;
		const float BY = ScoreY + 22.f * S;
		C.Glow(FVector2D(BX + 110.f * S, BY + 26.f * S), 200.f * S, 70.f * S, WithAlpha(Gold, 0.35f * In));
		C.Slant(BX, BY, 230.f * S, 54.f * S, 14.f * S, WithAlpha(Gold, 0.95f * In), WithAlpha(GoldDeep, 0.95f * In));
		C.Text(TEXT("NEW BEST"), EFont::DisplayItalic, 32.f * S, BX + 122.f * S, BY + 4.f * S, WithAlpha(Ink, In), EAlign::Center, 4.f * S, Pop, 0.f);
	}

	// Once it can be skipped, say how, small, in the lower bar.
	if (Age > ADodgeVictory::SkipAfter)
	{
		const float In = EaseOutCubic((Age - ADodgeVictory::SkipAfter) / 0.4f) * Out;
		C.Text(bGamepad ? TEXT("{X} CONTINUE") : TEXT("{K:ENTER} CONTINUE"), EFont::Heading, 19.f * S, C.W - Margin * S, C.H - 66.f * S,
			WithAlpha(Paper, 0.75f * In), EAlign::Right, 3.f * S);
	}
}
