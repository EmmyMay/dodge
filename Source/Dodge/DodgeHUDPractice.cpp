// Practice mode's screens (24 Dec 2026): the PRACTICE SETUP page (the level, the threats, the training aids), the practice
// pause menu, power-ups on demand, the move drills checklist, and what practice shows in play (the PRACTICE pill, the
// close-call meter, the drill just done). Drawn like the settings page; keyboard, pad and mouse all work.
// The options themselves are DodgePractice::Options() (DodgePractice.h); the game mode runs practice.

#include "DodgeHUD.h"

#include "DodgeCharacter.h"
#include "DodgeGameMode.h"
#include "DodgeHero.h"
#include "DodgePickup.h"
#include "DodgePlayerController.h"
#include "DodgePractice.h"
#include "DodgeProfile.h"
#include "DodgeProjectile.h"
#include "DodgeScore.h"
#include "DodgeUIStyle.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"

using namespace DodgeUI;

namespace
{
	constexpr float Margin = 52.f;
	constexpr float PageLeft = 150.f;
	constexpr float TopLine = 34.f;

	// ---- The setup page's rows ----
	enum class EPracticeRow : uint8 { Level, Hero, Throwing, Shuriken, Kunai, Skimmer, Fuma, Rate, Ninjas, Icicles, Powers, DropRate, Speed, NoDamage, Focus, Meter, Start };
	enum class EPracticeKind : uint8 { Choice, Toggle, Action };
	struct FPracticeRowInfo
	{
		EPracticeRow Row;
		EPracticeKind Kind;
		const TCHAR* Section; // Non-empty: a section heading above this row.
		const TCHAR* Label;
	};
	const FPracticeRowInfo PracticeRows[] = {
		{ EPracticeRow::Level, EPracticeKind::Choice, TEXT("LEVEL & HERO"), TEXT("PRACTISE ON") },
		{ EPracticeRow::Hero, EPracticeKind::Choice, TEXT(""), TEXT("PLAY AS") },
		{ EPracticeRow::Throwing, EPracticeKind::Toggle, TEXT("THREATS"), TEXT("THROWING") },
		{ EPracticeRow::Shuriken, EPracticeKind::Toggle, TEXT(""), TEXT("SHURIKEN") },
		{ EPracticeRow::Kunai, EPracticeKind::Toggle, TEXT(""), TEXT("KUNAI") },
		{ EPracticeRow::Skimmer, EPracticeKind::Toggle, TEXT(""), TEXT("SKIMMER") },
		{ EPracticeRow::Fuma, EPracticeKind::Toggle, TEXT(""), TEXT("FUMA") },
		{ EPracticeRow::Rate, EPracticeKind::Choice, TEXT(""), TEXT("THROW RATE") },
		{ EPracticeRow::Ninjas, EPracticeKind::Choice, TEXT(""), TEXT("NINJAS THROWING") },
		{ EPracticeRow::Icicles, EPracticeKind::Toggle, TEXT(""), TEXT("ICICLES") },
		{ EPracticeRow::Powers, EPracticeKind::Choice, TEXT("POWER-UPS"), TEXT("HOW THEY COME") },
		{ EPracticeRow::DropRate, EPracticeKind::Choice, TEXT(""), TEXT("DROP RATE") },
		{ EPracticeRow::Speed, EPracticeKind::Choice, TEXT("TRAINING AIDS"), TEXT("GAME SPEED") },
		{ EPracticeRow::NoDamage, EPracticeKind::Toggle, TEXT(""), TEXT("NO DAMAGE") },
		{ EPracticeRow::Focus, EPracticeKind::Toggle, TEXT(""), TEXT("UNLIMITED FOCUS") },
		{ EPracticeRow::Meter, EPracticeKind::Toggle, TEXT(""), TEXT("CLOSE-CALL METER") },
		{ EPracticeRow::Start, EPracticeKind::Action, TEXT(""), TEXT("START PRACTICE") },
	};
	constexpr int32 PracticeRowCount = UE_ARRAY_COUNT(PracticeRows);

	/** Where a row is in the list (the pause menu's quick power-up items change the same options). */
	int32 PracticeRowIndex(EPracticeRow Row)
	{
		for (int32 Index = 0; Index < PracticeRowCount; ++Index)
		{
			if (PracticeRows[Index].Row == Row)
			{
				return Index;
			}
		}
		return INDEX_NONE;
	}

	/** The weapon a row stands for, or false. */
	bool RowWeapon(EPracticeRow Row, EDodgeProjectileType& Out)
	{
		switch (Row)
		{
		case EPracticeRow::Shuriken: Out = EDodgeProjectileType::Shuriken; return true;
		case EPracticeRow::Kunai: Out = EDodgeProjectileType::Kunai; return true;
		case EPracticeRow::Skimmer: Out = EDodgeProjectileType::Skimmer; return true;
		case EPracticeRow::Fuma: Out = EDodgeProjectileType::Fuma; return true;
		default: return false;
		}
	}

	bool* ToggleValue(FDodgePracticeOptions& Options, EPracticeRow Row)
	{
		switch (Row)
		{
		case EPracticeRow::Throwing: return &Options.bThrowing;
		case EPracticeRow::Shuriken: return &Options.bShuriken;
		case EPracticeRow::Kunai: return &Options.bKunai;
		case EPracticeRow::Skimmer: return &Options.bSkimmer;
		case EPracticeRow::Fuma: return &Options.bFuma;
		case EPracticeRow::Icicles: return &Options.bIcicles;
		case EPracticeRow::NoDamage: return &Options.bNoDamage;
		case EPracticeRow::Focus: return &Options.bUnlimitedFocus;
		case EPracticeRow::Meter: return &Options.bCloseCallMeter;
		default: return nullptr;
		}
	}

	/** Icicles only fall on level 2; the drop rate means nothing while nothing drops. */
	bool RowDisabled(const FDodgePracticeOptions& Options, EPracticeRow Row)
	{
		return (Row == EPracticeRow::Icicles && Options.Level != 2) || (Row == EPracticeRow::DropRate && !Options.DropsOn());
	}

	/** What a disabled row shows instead of its value. */
	const TCHAR* DisabledText(EPracticeRow Row)
	{
		return Row == EPracticeRow::DropRate ? TEXT("NOTHING DROPS") : TEXT("LEVEL 2 ONLY");
	}

	void ChoiceState(const FDodgePracticeOptions& Options, EPracticeRow Row, int32& OutIndex, int32& OutCount)
	{
		switch (Row)
		{
		case EPracticeRow::Level: OutIndex = FMath::Clamp(Options.Level, 1, ADodgeGameMode::LevelCount) - 1; OutCount = ADodgeGameMode::LevelCount; break;
		case EPracticeRow::Hero: OutIndex = FMath::Clamp(Options.Hero, 0, DodgeHero::Count - 1); OutCount = DodgeHero::Count; break;
		case EPracticeRow::Rate: OutIndex = Options.Rate; OutCount = FDodgePracticeOptions::RateCount; break;
		case EPracticeRow::Ninjas: OutIndex = Options.Ninjas; OutCount = FDodgePracticeOptions::NinjaChoiceCount; break;
		case EPracticeRow::Speed: OutIndex = Options.Speed; OutCount = FDodgePracticeOptions::SpeedCount; break;
		case EPracticeRow::Powers: OutIndex = Options.PowerMode; OutCount = FDodgePracticeOptions::PowerModeCount; break;
		case EPracticeRow::DropRate: OutIndex = Options.DropRate; OutCount = FDodgePracticeOptions::DropRateCount; break;
		default: OutIndex = 0; OutCount = 1; break;
		}
	}

	FString ValueText(const FDodgePracticeOptions& Options, EPracticeRow Row)
	{
		switch (Row)
		{
		case EPracticeRow::Level:
		{
			const int32 Level = FMath::Clamp(Options.Level, 1, ADodgeGameMode::LevelCount);
			return FString::Printf(TEXT("%d  \u00B7  %s"), Level, *ADodgeGameMode::GetLevelTitle(Level));
		}
		case EPracticeRow::Hero:
		{
			const FDodgeHeroInfo& Info = DodgeHero::Get(DodgeHero::FromIndex(Options.Hero));
			return FString::Printf(TEXT("%s  \u00B7  %s"), Info.Name, Info.Title);
		}
		case EPracticeRow::Rate: return FDodgePracticeOptions::GetRateName(Options.Rate);
		case EPracticeRow::Ninjas:
			return Options.GetNinjaCount() >= 8 ? FString(TEXT("ALL 8")) : FString::FromInt(Options.GetNinjaCount());
		case EPracticeRow::Speed: return FDodgePracticeOptions::GetSpeedName(Options.Speed);
		case EPracticeRow::Powers: return FDodgePracticeOptions::GetPowerModeName(Options.PowerMode);
		case EPracticeRow::DropRate: return FDodgePracticeOptions::GetDropRateName(Options.DropRate);
		default:
		{
			FDodgePracticeOptions Copy = Options;
			const bool* Value = ToggleValue(Copy, Row);
			return Value ? (*Value ? TEXT("ON") : TEXT("OFF")) : FString();
		}
		}
	}

	FString RowDescription(const FDodgePracticeOptions& Options, EPracticeRow Row, bool bPractising, int32 LoadedLevel)
	{
		switch (Row)
		{
		case EPracticeRow::Level: return Options.Level == 2
			? TEXT("The frozen pass: snow that slides you further, ice patches, falling icicles, and the Ice Skates. Every level is open in practice.")
			: TEXT("The courtyard: wood underfoot, the four weapons, no icicles. Every level is open in practice.");
		case EPracticeRow::Throwing: return TEXT("Turn it off to try moves in peace. In practice, B (the touchpad on the pad) turns it on and off at any time.");
		case EPracticeRow::Shuriken: return TEXT("Gold stars at chest height: slide under, or sway.");
		case EPracticeRow::Kunai: return TEXT("Red knives at head height, the fastest: roll under, or lean back.");
		case EPracticeRow::Skimmer: return TEXT("Blue stars skimming the floor: jump or tuck hop over them.");
		case EPracticeRow::Fuma: return TEXT("The giant orange star, slow and wide: flip over it, or glide out of its way.");
		case EPracticeRow::Rate:
			switch (Options.Rate)
			{
			case 0: return TEXT("One throw now and then, with lots of warning: like the start of wave 1.");
			case 2: return TEXT("Volleys of two, quick and with less warning: like a late wave.");
			case 3: return TEXT("Up to three at once, fast, barely any warning: harder than the final wave.");
			default: return TEXT("A steady rhythm of one or two throws: like the middle of a level.");
			}
		case EPracticeRow::Ninjas: return TEXT("How many of the eight throw. Fewer means you always know where it comes from.");
		case EPracticeRow::Icicles: return Options.Level == 2 ? TEXT("Icicles break off the cliffs: step out of the glowing ring before they land.")
			: TEXT("Only the frozen pass has icicles: pick level 2 to practise them.");
		case EPracticeRow::Powers:
			switch (Options.PowerMode)
			{
			case 0: return TEXT("No power-ups at all: nothing drops, and the practice menu gives none.");
			case 1: return TEXT("Power-ups drop onto the floor by themselves, as in a real round: run to them. The practice menu gives none.");
			case 2: return TEXT("Nothing drops: pick any power-up from the practice menu (GIVE POWER-UP) whenever you like.");
			default: return TEXT("Power-ups drop onto the floor as in a real round, and the practice menu gives any one on demand. Pick which ones drop on the GIVE POWER-UP page.");
			}
		case EPracticeRow::DropRate:
			if (!Options.DropsOn())
			{
				return TEXT("Set POWER-UPS to DROP IN or BOTH to have them drop.");
			}
			switch (Options.DropRate)
			{
			case 0: return TEXT("A quarter of a real round's rate: one every 32 to 48 seconds.");
			case 1: return TEXT("Half a real round's rate: one every 16 to 24 seconds.");
			case 3: return TEXT("Twice a real round's rate: one every 4 to 6 seconds, up to two on the floor at once.");
			case 4: return TEXT("Four times a real round's rate: one every 2 to 3 seconds, up to three on the floor at once.");
			default: return TEXT("A real round's rate: one every 8 to 12 seconds, one at a time.");
			}
		case EPracticeRow::Speed: return TEXT("Slow the whole game down, James too, to learn the timing. Back to 100% to test it.");
		case EPracticeRow::NoDamage: return TEXT("A hit only makes you flinch: no life lost, no stagger, the move goes on. With damage on, practice still never ends: lose every life and the hearts fill again.");
		case EPracticeRow::Hero: return DodgeHero::Get(DodgeHero::FromIndex(Options.Hero)).Strength;
		case EPracticeRow::Focus: return TEXT("The Focus meter never drains: hold Focus as long as you like.");
		case EPracticeRow::Meter: return TEXT("Top right in play: how near each blade passed, in centimetres, with your last few.");
		case EPracticeRow::Start:
			if (Options.Level != LoadedLevel)
			{
				return FString::Printf(TEXT("Loads %s and starts practice there."), *ADodgeGameMode::GetLevelTitle(Options.Level).ToLower());
			}
			return bPractising ? TEXT("Back into practice with these options.") : TEXT("Into the arena. No score, no XP, no stats: only the drills you tick off are kept.");
		default: return FString();
		}
	}

	/** A small chevron pointing left (Dir -1) or right (Dir 1), centred at Centre. */
	void Chevron(FDodgeCanvas& C, const FVector2D& Centre, float Size, int32 Dir, const FLinearColor& Color)
	{
		const FVector2D Tip = Centre + FVector2D(Dir * Size * 0.5f, 0.f);
		const FVector2D Back = Centre - FVector2D(Dir * Size * 0.5f, 0.f);
		C.Line(Back + FVector2D(0.f, -Size * 0.7f), Tip, Size * 0.32f, Color);
		C.Line(Tip, Back + FVector2D(0.f, Size * 0.7f), Size * 0.32f, Color);
	}

	/** Splits Text into lines no wider than Width. */
	TArray<FString> WrapText(const FDodgeCanvas& C, const FString& Text, EFont Face, float Px, float Width)
	{
		TArray<FString> Words;
		Text.ParseIntoArray(Words, TEXT(" "));
		TArray<FString> Lines;
		FString Line;
		for (const FString& Word : Words)
		{
			const FString Trial = Line.IsEmpty() ? Word : Line + TEXT(" ") + Word;
			if (!Line.IsEmpty() && C.Measure(Trial, Face, Px).X > Width)
			{
				Lines.Add(Line);
				Line = Word;
			}
			else
			{
				Line = Trial;
			}
		}
		if (!Line.IsEmpty())
		{
			Lines.Add(Line);
		}
		return Lines;
	}

	/** A tick in a box: done (jade, ticked) or to do (an empty box). */
	void TickBox(FDodgeCanvas& C, const FVector2D& Centre, float Size, bool bDone, float Alpha)
	{
		const float Half = Size * 0.5f;
		if (bDone)
		{
			C.RoundRect(Centre.X - Half, Centre.Y - Half, Size, Size, Size * 0.2f, WithAlpha(Jade, 0.95f * Alpha));
			C.Line(Centre + FVector2D(-Half * 0.55f, 0.f), Centre + FVector2D(-Half * 0.1f, Half * 0.45f), Size * 0.16f, WithAlpha(Ink, Alpha));
			C.Line(Centre + FVector2D(-Half * 0.1f, Half * 0.45f), Centre + FVector2D(Half * 0.6f, -Half * 0.5f), Size * 0.16f, WithAlpha(Ink, Alpha));
		}
		else
		{
			C.RoundRect(Centre.X - Half, Centre.Y - Half, Size, Size, Size * 0.2f, WithAlpha(PaperDim, 0.35f * Alpha));
			C.RoundRect(Centre.X - Half + 2.f * C.S, Centre.Y - Half + 2.f * C.S, Size - 4.f * C.S, Size - 4.f * C.S, Size * 0.15f, WithAlpha(Ink, 0.85f * Alpha));
		}
	}

	FLinearColor GapColor(float Gap)
	{
		if (Gap < UDodgeScoreKeeper::PerfectGap) { return Gold; }
		if (Gap < UDodgeScoreKeeper::CloseGap) { return Vermilion; }
		if (Gap < ADodgeProjectile::NearMissGap) { return Jade; }
		return PaperDim;
	}

	const TCHAR* GapRating(float Gap)
	{
		if (Gap < UDodgeScoreKeeper::PerfectGap) { return TEXT("PERFECT"); }
		if (Gap < UDodgeScoreKeeper::CloseGap) { return TEXT("CLOSE"); }
		if (Gap < ADodgeProjectile::NearMissGap) { return TEXT("NEAR MISS"); }
		return TEXT("SAFE");
	}

	/** "FUMA · FAST · 8 NINJAS · ICICLES", or THROWING OFF. */
	FString ThreatSummary(const FDodgePracticeOptions& Options, int32 Level)
	{
		if (!Options.bThrowing)
		{
			return TEXT("THROWING OFF");
		}
		TArray<FString> Parts;
		if (Options.CountWeapons() == 4)
		{
			Parts.Add(TEXT("ALL WEAPONS"));
		}
		else
		{
			if (Options.bShuriken) { Parts.Add(TEXT("SHURIKEN")); }
			if (Options.bKunai) { Parts.Add(TEXT("KUNAI")); }
			if (Options.bSkimmer) { Parts.Add(TEXT("SKIMMER")); }
			if (Options.bFuma) { Parts.Add(TEXT("FUMA")); }
		}
		Parts.Add(FDodgePracticeOptions::GetRateName(Options.Rate));
		Parts.Add(Options.GetNinjaCount() == 1 ? FString(TEXT("1 NINJA")) : FString::Printf(TEXT("%d NINJAS"), Options.GetNinjaCount()));
		if (Level == 2 && Options.bIcicles)
		{
			Parts.Add(TEXT("ICICLES"));
		}
		return FString::Join(Parts, TEXT("  \u00B7  "));
	}

	/** The power-ups when not the usual (both, at a real round's rate): "NO POWER-UPS", "DROPS 2X", "POWER-UPS ON DEMAND". */
	FString PowerSummary(const FDodgePracticeOptions& Options)
	{
		switch (Options.PowerMode)
		{
		case 0: return TEXT("NO POWER-UPS");
		case 1: return FString::Printf(TEXT("DROPS ONLY %s"), FDodgePracticeOptions::GetDropRateName(Options.DropRate));
		case 2: return TEXT("POWER-UPS ON DEMAND");
		default: return Options.DropRate == 2 ? FString() : FString::Printf(TEXT("DROPS %s"), FDodgePracticeOptions::GetDropRateName(Options.DropRate));
		}
	}

	/** "50% SPEED · NO DAMAGE · UNLIMITED FOCUS · DROPS 2X" (empty with no aids on). */
	FString AidSummary(const FDodgePracticeOptions& Options)
	{
		TArray<FString> Parts;
		if (const FString Powers = PowerSummary(Options); !Powers.IsEmpty()) { Parts.Add(Powers); }
		if (Options.Speed > 0) { Parts.Add(FString::Printf(TEXT("%s SPEED"), FDodgePracticeOptions::GetSpeedName(Options.Speed))); }
		if (Options.bNoDamage) { Parts.Add(TEXT("NO DAMAGE")); }
		if (Options.bUnlimitedFocus) { Parts.Add(TEXT("UNLIMITED FOCUS")); }
		return FString::Join(Parts, TEXT("  \u00B7  "));
	}

	/** The practice pause menu's items. */
	enum class EPracticePauseItem : uint8 { Resume, Throwing, PowerMode, DropRate, Options, Powers, Drills, Settings, RealRound, Title, Count };

	/** The level a real round from practice would be: the practice level, or the highest the profile has open. */
	int32 RealRoundLevel(const ADodgeGameMode* GameMode)
	{
		if (!GameMode)
		{
			return 1;
		}
		const UDodgeProfileSubsystem* Profiles = GameMode->GetProfiles();
		const int32 Open = FMath::Clamp((Profiles ? Profiles->GetActiveProfile().HighestLevelCleared : 0) + 1, 1, ADodgeGameMode::LevelCount);
		return FMath::Min(GameMode->GetLevelNumber(), Open);
	}
}

// ---- Input ---------------------------------------------------------------------------------------

bool ADodgeHUD::HandlePracticeInput(const FDodgeMenuInput& Input)
{
	ADodgeGameMode* GameMode = GetDodgeGameMode();
	ADodgePlayerController* Controller = GetDodgeController();
	switch (GetScreen())
	{
	case EDodgeScreen::PracticeSetup:
	{
		if (Input.bUp) { PracticeIndex = (PracticeIndex + PracticeRowCount - 1) % PracticeRowCount; PlayUISound(false); }
		if (Input.bDown) { PracticeIndex = (PracticeIndex + 1) % PracticeRowCount; PlayUISound(false); }
		PracticeIndex = FMath::Clamp(PracticeIndex, 0, PracticeRowCount - 1);
		const FPracticeRowInfo& Info = PracticeRows[PracticeIndex];
		if (Info.Kind != EPracticeKind::Action)
		{
			if (Input.bLeft) { ChangePracticeOption(PracticeIndex, -1, false); }
			if (Input.bRight) { ChangePracticeOption(PracticeIndex, 1, false); }
			if (Input.bConfirm) { ChangePracticeOption(PracticeIndex, 1, true); }
		}
		const bool bGo = Input.bStart || (Input.bConfirm && Info.Kind == EPracticeKind::Action);
		if (bGo && GameMode)
		{
			PlayUISound(true);
			const bool bReload = DodgePractice::Options().Level != GameMode->GetLevelNumber();
			GameMode->StartPracticeFromSetup();
			if (!bReload)
			{
				// Practice runs now: close the pages (and unpause, when the setup came from the practice menu).
				if (UGameplayStatics::IsGamePaused(this) && Controller)
				{
					Controller->ResumeGame();
				}
				else
				{
					CloseAllScreens();
				}
			}
			return true;
		}
		if (Input.bAlt1)
		{
			OpenScreen(EDodgeScreen::PracticeDrills);
			PlayUISound(true);
		}
		else if (Input.bBack)
		{
			CloseScreen();
			PlayUISound(false);
		}
		return true;
	}
	case EDodgeScreen::PracticePause:
	{
		const int32 Count = static_cast<int32>(EPracticePauseItem::Count);
		if (Input.bUp) { PracticePauseIndex = (PracticePauseIndex + Count - 1) % Count; PlayUISound(false); }
		if (Input.bDown) { PracticePauseIndex = (PracticePauseIndex + 1) % Count; PlayUISound(false); }
		// The power-up items step with left and right too, as on the setup page.
		const EPracticePauseItem Item = static_cast<EPracticePauseItem>(PracticePauseIndex);
		if ((Input.bLeft || Input.bRight) && (Item == EPracticePauseItem::PowerMode || Item == EPracticePauseItem::DropRate))
		{
			ChangePracticeOption(PracticeRowIndex(Item == EPracticePauseItem::PowerMode ? EPracticeRow::Powers : EPracticeRow::DropRate), Input.bLeft ? -1 : 1, false);
		}
		if (Input.bStart || Input.bBack) { ActivatePracticePauseItem(0); }
		else if (Input.bConfirm) { ActivatePracticePauseItem(PracticePauseIndex); }
		return true;
	}
	case EDodgeScreen::PracticePowers:
	{
		// A grid of three columns.
		const int32 Count = static_cast<int32>(EDodgePower::Count);
		constexpr int32 Columns = 3;
		if (Input.bLeft) { PracticePowerIndex = (PracticePowerIndex + Count - 1) % Count; PlayUISound(false); }
		if (Input.bRight) { PracticePowerIndex = (PracticePowerIndex + 1) % Count; PlayUISound(false); }
		if (Input.bUp) { PracticePowerIndex = (PracticePowerIndex - Columns + Count) % Count; PlayUISound(false); }
		if (Input.bDown) { PracticePowerIndex = (PracticePowerIndex + Columns) % Count; PlayUISound(false); }
		if (Input.bAlt1) { TogglePracticeDrop(PracticePowerIndex); }
		if (Input.bConfirm) { GivePracticePower(PracticePowerIndex); }
		else if (Input.bBack || Input.bStart) { CloseScreen(); PlayUISound(false); }
		return true;
	}
	case EDodgeScreen::PracticeDrills:
		if (Input.bAlt1 || Input.bLeft || Input.bRight)
		{
			const bool bPadNow = DrillsDevice < 0 ? UsePadPrompts() : DrillsDevice == 1;
			DrillsDevice = bPadNow ? 0 : 1;
			PlayUISound(false);
		}
		if (Input.bBack || Input.bConfirm || Input.bStart) { CloseScreen(); PlayUISound(false); }
		return true;
	default:
		return false;
	}
}

void ADodgeHUD::ChangePracticeOption(int32 RowIndex, int32 Delta, bool bWrap)
{
	if (RowIndex < 0 || RowIndex >= PracticeRowCount)
	{
		return;
	}
	FDodgePracticeOptions& Options = DodgePractice::Options();
	const EPracticeRow Row = PracticeRows[RowIndex].Row;
	auto Step = [Delta, bWrap](int32 Index, int32 Count)
	{
		return bWrap ? (Index + Delta + Count * 4) % Count : FMath::Clamp(Index + Delta, 0, Count - 1);
	};
	auto Refuse = [this]()
	{
		PracticeRefuseTime = UINow();
		PlayUISound(false);
	};
	bool bChanged = false;
	switch (Row)
	{
	case EPracticeRow::Level:
	{
		const int32 Was = Options.Level;
		Options.Level = Step(FMath::Clamp(Options.Level, 1, ADodgeGameMode::LevelCount) - 1, ADodgeGameMode::LevelCount) + 1;
		bChanged = Options.Level != Was;
		break;
	}
	case EPracticeRow::Hero:
	{
		const int32 Was = FMath::Clamp(Options.Hero, 0, DodgeHero::Count - 1);
		Options.Hero = Step(Was, DodgeHero::Count);
		bChanged = Options.Hero != Was;
		if (bChanged)
		{
			// Practice never remembers the pick; the hero changes on the spot.
			const EDodgeHero Hero = DodgeHero::FromIndex(Options.Hero);
			DodgeHero::SetSession(this, Hero, false);
			if (ADodgeCharacter* Player = Cast<ADodgeCharacter>(GetOwningPawn()))
			{
				Player->ApplyHero(Hero);
			}
		}
		break;
	}
	case EPracticeRow::Rate: { const int32 Was = Options.Rate; Options.Rate = Step(Options.Rate, FDodgePracticeOptions::RateCount); bChanged = Was != Options.Rate; break; }
	case EPracticeRow::Ninjas: { const int32 Was = Options.Ninjas; Options.Ninjas = Step(Options.Ninjas, FDodgePracticeOptions::NinjaChoiceCount); bChanged = Was != Options.Ninjas; break; }
	case EPracticeRow::Speed: { const int32 Was = Options.Speed; Options.Speed = Step(Options.Speed, FDodgePracticeOptions::SpeedCount); bChanged = Was != Options.Speed; break; }
	case EPracticeRow::Powers:
	{
		const int32 Was = Options.PowerMode;
		Options.PowerMode = Step(Options.PowerMode, FDodgePracticeOptions::PowerModeCount);
		bChanged = Was != Options.PowerMode;
		break;
	}
	case EPracticeRow::DropRate:
	{
		if (RowDisabled(Options, Row))
		{
			Refuse();
			return;
		}
		const int32 Was = Options.DropRate;
		Options.DropRate = Step(Options.DropRate, FDodgePracticeOptions::DropRateCount);
		bChanged = Was != Options.DropRate;
		break;
	}
	case EPracticeRow::Start: return;
	default:
	{
		bool* Value = ToggleValue(Options, Row);
		if (!Value)
		{
			return;
		}
		if (RowDisabled(Options, Row))
		{
			Refuse();
			return;
		}
		EDodgeProjectileType Weapon;
		if (*Value && RowWeapon(Row, Weapon) && Options.CountWeapons() <= 1)
		{
			Refuse(); // At least one weapon stays on (turn THROWING off for none).
			return;
		}
		*Value = !*Value;
		bChanged = true;
		break;
	}
	}
	if (!bChanged)
	{
		return; // At the end of a list.
	}
	MenuFocusTime = UINow();
	PracticeRefuseTime = -100.0;
	PlayUISound(true);
	if (ADodgeGameMode* GameMode = GetDodgeGameMode())
	{
		GameMode->ApplyPracticeOptions();
	}
}

TArray<FString> ADodgeHUD::GetPracticePauseItems(const ADodgeGameMode* GameMode) const
{
	const bool bThrowing = DodgePractice::Options().bThrowing;
	return {
		TEXT("RESUME"),
		bThrowing ? TEXT("STOP THROWING") : TEXT("START THROWING"),
		FString::Printf(TEXT("POWER-UPS: %s"), FDodgePracticeOptions::GetPowerModeName(DodgePractice::Options().PowerMode)),
		DodgePractice::Options().DropsOn() ? FString::Printf(TEXT("DROP RATE: %s"), FDodgePracticeOptions::GetDropRateName(DodgePractice::Options().DropRate))
			: FString(TEXT("DROP RATE: NOTHING DROPS")),
		TEXT("PRACTICE OPTIONS"),
		TEXT("GIVE POWER-UP"),
		TEXT("MOVE DRILLS"),
		TEXT("SETTINGS"),
		FString::Printf(TEXT("PLAY LEVEL %d FOR REAL"), RealRoundLevel(GameMode)),
		TEXT("QUIT TO TITLE"),
	};
}

void ADodgeHUD::ActivatePracticePauseItem(int32 Index)
{
	ADodgeGameMode* GameMode = GetDodgeGameMode();
	ADodgePlayerController* Controller = GetDodgeController();
	PlayUISound(true);
	switch (static_cast<EPracticePauseItem>(Index))
	{
	case EPracticePauseItem::Resume: if (Controller) { Controller->ResumeGame(); } break;
	case EPracticePauseItem::Throwing: if (GameMode) { GameMode->TogglePracticeThrowing(); } MenuFocusTime = UINow(); break;
	// The quick power-up items cycle on a press or click (left and right step them too).
	case EPracticePauseItem::PowerMode: ChangePracticeOption(PracticeRowIndex(EPracticeRow::Powers), 1, true); break;
	case EPracticePauseItem::DropRate: ChangePracticeOption(PracticeRowIndex(EPracticeRow::DropRate), 1, true); break;
	case EPracticePauseItem::Options: OpenScreen(EDodgeScreen::PracticeSetup); PracticeIndex = PracticeRowCount - 1; break;
	case EPracticePauseItem::Powers: OpenScreen(EDodgeScreen::PracticePowers); break;
	case EPracticePauseItem::Drills: OpenScreen(EDodgeScreen::PracticeDrills); break;
	case EPracticePauseItem::Settings: OpenScreen(EDodgeScreen::Settings); break;
	case EPracticePauseItem::RealRound: if (GameMode) { GameMode->StartRealRoundFromPractice(); } break;
	case EPracticePauseItem::Title: if (GameMode) { GameMode->QuitPracticeToTitle(); } break;
	default: break;
	}
}

void ADodgeHUD::GivePracticePower(int32 Index)
{
	ADodgeGameMode* GameMode = GetDodgeGameMode();
	const EDodgePower Power = static_cast<EDodgePower>(FMath::Clamp(Index, 0, static_cast<int32>(EDodgePower::Count) - 1));
	bPracticeRefusedDrop = false;
	if (!GameMode || !GameMode->CanGivePracticePower(Power) || !DodgePractice::Options().OnDemandOn())
	{
		PracticeRefuseTime = UINow();
		PlayUISound(false);
		return;
	}
	PlayUISound(true);
	// Back into play, then the power-up lands (its announcement plays over the game, not the menu).
	if (ADodgePlayerController* Controller = GetDodgeController())
	{
		Controller->ResumeGame();
	}
	GameMode->GivePracticePower(Power);
}

void ADodgeHUD::TogglePracticeDrop(int32 Index)
{
	bPracticeRefusedDrop = true;
	FDodgePracticeOptions& Options = DodgePractice::Options();
	const EDodgePower Power = static_cast<EDodgePower>(FMath::Clamp(Index, 0, static_cast<int32>(EDodgePower::Count) - 1));
	const bool bNow = !Options.AllowsDrop(Power);
	if (!bNow && Options.CountDrops() <= 1)
	{
		PracticeRefuseTime = UINow(); // One stays on (set POWER-UPS to ON DEMAND or NONE for no drops).
		PlayUISound(false);
		return;
	}
	Options.SetDrop(Power, bNow);
	PracticeRefuseTime = -100.0;
	MenuFocusTime = UINow();
	PlayUISound(true);
}

bool ADodgeHUD::HandlePracticeClick(const FMouseHit* Hit, const FVector2D& Pos)
{
	const EDodgeScreen Screen = GetScreen();
	if (Screen != EDodgeScreen::PracticeSetup && Screen != EDodgeScreen::PracticePause && Screen != EDodgeScreen::PracticePowers
		&& Screen != EDodgeScreen::PracticeDrills)
	{
		return false;
	}
	FDodgeMenuInput Input;
	if (!Hit)
	{
		// The drills list has nothing to pick: a click closes it, as Enter does.
		if (Screen == EDodgeScreen::PracticeDrills)
		{
			Input.bConfirm = true;
			HandlePracticeInput(Input);
		}
		return true;
	}
	if (Screen == EDodgeScreen::PracticeSetup && Hit->Index == DrillsCardHit)
	{
		OpenScreen(EDodgeScreen::PracticeDrills);
		PlayUISound(true);
		return true;
	}
	const int32 HitIndex = Hit->Index;
	const int32 Part = Hit->Part;
	SetMouseIndex(HitIndex);
	if (Screen == EDodgeScreen::PracticeSetup && Part != 0)
	{
		ChangePracticeOption(HitIndex, Part, true);
		return true;
	}
	if (Screen == EDodgeScreen::PracticePowers && Part != 0)
	{
		TogglePracticeDrop(HitIndex); // The card's DROPS tag.
		return true;
	}
	Input.bConfirm = true;
	HandlePracticeInput(Input);
	return true;
}

FString ADodgeHUD::ShowcasePracticeMouseTest()
{
	FString Report;
	auto Click = [this, &Report](int32 Index, int32 Part)
	{
		for (const FMouseHit& Hit : MouseHits)
		{
			if (Hit.Index == Index && Hit.Part == Part)
			{
				const FVector2D Pos = Hit.Box.GetCenter();
				HandleMouseMove(Pos);
				const int32 Hovered = PracticeIndex;
				HandleMouseClick(Pos);
				Report += FString::Printf(TEXT("[row %d part %d at %.0f,%.0f: hovered %d] "), Index, Part, Pos.X, Pos.Y, Hovered);
				return;
			}
		}
		Report += FString::Printf(TEXT("[row %d part %d: no hit] "), Index, Part);
	};
	// A rate chevron each way (FAST -> FRANTIC -> FAST), then the KUNAI row twice (off -> on -> off).
	Click(static_cast<int32>(EPracticeRow::Rate), 1);
	const FString RateUp = FDodgePracticeOptions::GetRateName(DodgePractice::Options().Rate);
	Click(static_cast<int32>(EPracticeRow::Rate), -1);
	const bool bKunaiBefore = DodgePractice::Options().bKunai;
	Click(static_cast<int32>(EPracticeRow::Kunai), 0);
	const bool bKunaiMid = DodgePractice::Options().bKunai;
	Click(static_cast<int32>(EPracticeRow::Kunai), 0);
	// The drop rate's chevrons (25 Dec 2026): one step down, then back up.
	const FString DropBefore = FDodgePracticeOptions::GetDropRateName(DodgePractice::Options().DropRate);
	Click(static_cast<int32>(EPracticeRow::DropRate), -1);
	const FString DropDown = FDodgePracticeOptions::GetDropRateName(DodgePractice::Options().DropRate);
	Click(static_cast<int32>(EPracticeRow::DropRate), 1);
	const FDodgePracticeOptions& Options = DodgePractice::Options();
	Report += FString::Printf(TEXT("rate %s -> %s, kunai %d -> %d -> %d, drop rate %s -> %s -> %s, %d hits on screen %d"), *RateUp, FDodgePracticeOptions::GetRateName(Options.Rate),
		bKunaiBefore ? 1 : 0, bKunaiMid ? 1 : 0, Options.bKunai ? 1 : 0, *DropBefore, *DropDown, FDodgePracticeOptions::GetDropRateName(Options.DropRate),
		MouseHits.Num(), static_cast<int32>(MouseHitScreen));
	return Report;
}

// ---- The setup page --------------------------------------------------------------------------------

void ADodgeHUD::DrawPracticeSetup(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad)
{
	const float S = C.S;
	const float Now = static_cast<float>(UINow());
	const float Age = static_cast<float>(UINow() - ScreenOpenTime);
	const float Appear = EaseOutCubic(Age / 0.3f);
	const FDodgePracticeOptions& Options = DodgePractice::Options();
	const bool bPractising = GameMode && GameMode->IsPractice();
	const int32 LoadedLevel = GameMode ? GameMode->GetLevelNumber() : 1;
	PracticeIndex = FMath::Clamp(PracticeIndex, 0, PracticeRowCount - 1);
	const EPracticeRow Focus = PracticeRows[PracticeIndex].Row;
	const bool bRefused = UINow() - PracticeRefuseTime < 1.6;

	// The list on a dark panel on the left; the arena stays in view on the right.
	C.Rect(0.f, 0.f, C.W, C.H, WithAlpha(Ink, 0.3f * Appear));
	C.RectH(0.f, 0.f, C.W * 0.58f, C.H, WithAlpha(Ink, 0.88f * Appear), WithAlpha(Ink, 0.f));
	C.Vignette(WithAlpha(Ink, 0.45f * Appear), 360.f * S);

	const float X = PageLeft * S;
	DrawHeading(C, TEXT("NOTHING HERE COUNTS"), TEXT("PRACTICE"), X, 70.f * S, Appear);

	const float ListW = 800.f * S;
	// 17 rows in four sections (the power-ups' and the hero's added on 25 Dec 2026): a little tighter than the settings
	// page, so START stays clear of the prompts at the foot.
	const float RowH = 35.f * S;
	const float SectionH = 29.f * S;
	const float ValueRight = X + ListW - 20.f * S;
	const float ValueMid = X + ListW - 190.f * S;
	const float ChevronOffset = 158.f * S;
	float Y = 222.f * S;
	float RowYs[PracticeRowCount];
	for (int32 Index = 0; Index < PracticeRowCount; ++Index)
	{
		if (PracticeRows[Index].Section[0] != 0)
		{
			Y += SectionH;
		}
		if (PracticeRows[Index].Kind == EPracticeKind::Action)
		{
			Y += 18.f * S;
		}
		RowYs[Index] = Y;
		Y += RowH;
	}

	// The highlight glides to the row.
	if (MenuFocusRow != PracticeIndex)
	{
		MenuFocusRow = PracticeIndex;
		MenuFocusTime = UINow();
	}
	const float TargetY = RowYs[PracticeIndex];
	MenuHighlightY = MenuHighlightY < 0.f ? TargetY : FMath::FInterpTo(MenuHighlightY, TargetY, UIDelta, 20.f);
	const float FocusAge = static_cast<float>(UINow() - MenuFocusTime);
	const float Flash = 1.f - EaseOutCubic(FocusAge / 0.35f);
	C.Opacity = Appear;
	C.Slant(X - 30.f * S, MenuHighlightY + 4.f * S, ListW + 40.f * S, RowH - 8.f * S, 10.f * S, WithAlpha(Mix(Vermilion, Gold, 0.35f * Flash), 0.85f),
		WithAlpha(Vermilion, 0.12f));
	C.Rect(X - 30.f * S, MenuHighlightY + 4.f * S, 3.f * S, RowH - 8.f * S, Gold);
	C.Diamond(FVector2D(X - 50.f * S, MenuHighlightY + RowH * 0.5f), 6.f * S * (1.f + 0.4f * Flash), 8.f * S * (1.f + 0.4f * Flash), Gold);
	C.Opacity = 1.f;

	for (int32 Index = 0; Index < PracticeRowCount; ++Index)
	{
		const FPracticeRowInfo& Info = PracticeRows[Index];
		const float In = EaseOutCubic((Age - 0.04f - Index * 0.022f) / 0.3f) * Appear;
		const float Slide = (1.f - In) * -24.f * S;
		const bool bSelected = Index == PracticeIndex;
		const bool bDisabled = RowDisabled(Options, Info.Row);
		const float RY = RowYs[Index];
		const float Mid = RY + RowH * 0.5f;
		C.Opacity = In;
		if (Info.Section[0] != 0)
		{
			const float SY = RY - SectionH + 9.f * S;
			const FVector2D Size = C.Text(Info.Section, EFont::Heading, 16.f * S, X + Slide, SY, Gold, EAlign::Left, 5.f * S, 1.f, 0.5f);
			C.RectH(X + Slide + Size.X + 16.f * S, SY + Size.Y * 0.5f, ListW - Size.X - 16.f * S, 1.f * S, WithAlpha(Gold, 0.45f), WithAlpha(Gold, 0.f));
		}
		// The mouse: the row picks it (a toggle flips, START starts); a choice's left and right halves step it.
		AddMouseHit(X - 40.f * S, RY, ListW + 50.f * S, RowH, Index);
		if (Info.Kind == EPracticeKind::Choice)
		{
			AddMouseHit(ValueMid - ChevronOffset - 20.f * S, RY, ChevronOffset + 20.f * S, RowH, Index, -1);
			AddMouseHit(ValueMid, RY, ChevronOffset + 20.f * S, RowH, Index, 1);
		}

		const float Nudge = bSelected ? 10.f * S * EaseOutBack(FocusAge / 0.25f, 2.f) : 0.f;
		float LabelX = X + Slide + Nudge;
		EDodgeProjectileType Weapon;
		const bool bWeapon = RowWeapon(Info.Row, Weapon);
		if (bWeapon)
		{
			// The weapon rows sit under THROWING, each with its colour.
			const bool bOn = Options.AllowsWeapon(Weapon) && Options.bThrowing;
			C.Diamond(FVector2D(LabelX + 30.f * S, Mid), 6.f * S, 8.f * S, WithAlpha(WeaponColor(Weapon), bOn ? 1.f : 0.35f));
			LabelX += 50.f * S;
		}
		const bool bAction = Info.Kind == EPracticeKind::Action;
		FString Label = Info.Label;
		if (bAction)
		{
			Label = Options.Level != LoadedLevel ? FString::Printf(TEXT("LOAD LEVEL %d AND PRACTISE"), Options.Level)
				: bPractising ? FString(TEXT("BACK TO PRACTICE")) : FString(TEXT("START PRACTICE"));
		}
		const float LabelPx = (bAction ? 30.f : 26.f) * S;
		const FLinearColor LabelColor = bDisabled ? WithAlpha(PaperDim, 0.4f) : bAction ? (bSelected ? Paper : Gold) : bSelected ? Paper : WithAlpha(PaperDim, 0.85f);
		C.Text(Label, EFont::Heading, LabelPx, LabelX, RY + (RowH - LabelPx * 1.2f) * 0.5f, LabelColor, EAlign::Left, 2.5f * S, 1.f, bSelected ? 1.f : 0.6f);

		const FLinearColor ValueColor = bSelected ? Paper : WithAlpha(Paper, 0.78f);
		const float Shake = bSelected && bRefused ? 6.f * S * FMath::Sin(Now * 60.f) * (1.f - Saturate(static_cast<float>(UINow() - PracticeRefuseTime) / 0.4f)) : 0.f;
		switch (Info.Kind)
		{
		case EPracticeKind::Choice:
		{
			if (bDisabled)
			{
				C.Text(DisabledText(Info.Row), EFont::Heading, 18.f * S, ValueMid + Shake, Mid - 12.f * S, WithAlpha(PaperDim, 0.55f), EAlign::Center, 3.f * S);
				break;
			}
			int32 Current = 0, Count = 1;
			ChoiceState(Options, Info.Row, Current, Count);
			const FString Value = ValueText(Options, Info.Row);
			// Long values (the level's name) shrink to fit between the chevrons.
			float Px = 23.f * S;
			const float Room = (ChevronOffset - 22.f * S) * 2.f;
			const float Wide = C.Measure(Value, EFont::Heading, Px, 2.f * S).X;
			if (Wide > Room)
			{
				Px *= Room / Wide;
			}
			const float Pop = bSelected ? 1.f + 0.12f * (1.f - EaseOutBack(FocusAge / 0.25f, 2.f)) : 1.f;
			C.Text(Value, EFont::Heading, Px, ValueMid, Mid - Px * 0.68f, ValueColor, EAlign::Center, 2.f * S, Pop, bSelected ? 1.f : 0.5f);
			const float PipGap = 14.f * S;
			const float PipLeft = ValueMid - (Count - 1) * PipGap * 0.5f;
			for (int32 Pip = 0; Pip < Count; ++Pip)
			{
				const bool bOn = Pip == Current;
				C.Rect(PipLeft + Pip * PipGap - (bOn ? 5.f : 3.f) * S, Mid + 13.f * S, (bOn ? 10.f : 6.f) * S, 2.f * S,
					bOn ? (bSelected ? Gold : WithAlpha(Gold, 0.7f)) : WithAlpha(PaperDim, 0.35f));
			}
			if (bSelected)
			{
				const float Breathe = 3.f * S * FMath::Sin(Now * 5.f);
				Chevron(C, FVector2D(ValueMid - ChevronOffset - FMath::Abs(Breathe), Mid), 11.f * S, -1, Gold);
				Chevron(C, FVector2D(ValueMid + ChevronOffset + FMath::Abs(Breathe), Mid), 11.f * S, 1, Gold);
			}
			break;
		}
		case EPracticeKind::Toggle:
		{
			if (bDisabled)
			{
				C.Text(DisabledText(Info.Row), EFont::Heading, 18.f * S, ValueMid + Shake, Mid - 12.f * S, WithAlpha(PaperDim, 0.55f), EAlign::Center, 3.f * S);
				break;
			}
			const bool bOn = ValueText(Options, Info.Row) == TEXT("ON");
			const float PillW = 150.f * S;
			const float PillH = 28.f * S;
			const float PillX = ValueMid - PillW * 0.5f + Shake;
			C.RoundRect(PillX, Mid - PillH * 0.5f, PillW, PillH, PillH * 0.5f, WithAlpha(Ink, 0.75f));
			const float KnobX = bOn ? PillX + PillW * 0.5f : PillX;
			C.RoundRect(KnobX + 2.f * S, Mid - PillH * 0.5f + 2.f * S, PillW * 0.5f - 4.f * S, PillH - 4.f * S, PillH * 0.5f - 2.f * S,
				bOn ? WithAlpha(Jade, bSelected ? 0.95f : 0.7f) : WithAlpha(PaperDim, bSelected ? 0.55f : 0.35f));
			C.Text(TEXT("OFF"), EFont::Heading, 15.f * S, PillX + PillW * 0.25f, Mid - 9.5f * S, bOn ? WithAlpha(PaperDim, 0.6f) : Ink, EAlign::Center, 2.f * S, 1.f, 0.f);
			C.Text(TEXT("ON"), EFont::Heading, 15.f * S, PillX + PillW * 0.75f, Mid - 9.5f * S, bOn ? Ink : WithAlpha(PaperDim, 0.6f), EAlign::Center, 2.f * S, 1.f, 0.f);
			break;
		}
		case EPracticeKind::Action:
			C.Text(bGamepad ? TEXT("{X}  or  {OPT}") : TEXT("{K:ENTER}"), EFont::Heading, 20.f * S, ValueRight, Mid - 13.f * S,
				WithAlpha(Paper, bSelected ? 0.95f : 0.55f), EAlign::Right, 2.f * S);
			break;
		}
		C.Opacity = 1.f;
	}

	// Right: what this practice will be (top), the drills (clickable), and the highlighted row explained (bottom).
	const float CardW = 600.f * S;
	const float CardX = C.W - Margin * S - CardW + (1.f - Appear) * 40.f * S;
	{
		const float In = EaseOutCubic((Age - 0.06f) / 0.3f);
		const float CardY = 222.f * S;
		const int32 Level = FMath::Clamp(Options.Level, 1, ADodgeGameMode::LevelCount);
		const FString Aids = AidSummary(Options);
		const TArray<FString> Threats = WrapText(C, ThreatSummary(Options, Level), EFont::Heading, 22.f * S, CardW - 56.f * S);
		const float CardH = 104.f * S + Threats.Num() * 30.f * S + (Aids.IsEmpty() ? 0.f : 30.f * S);
		C.Opacity = In;
		C.SoftRect(CardX, CardY, CardW, CardH, WithAlpha(Ink, 0.66f), 18.f * S);
		C.Rect(CardX, CardY, 3.f * S, CardH, Gold);
		C.Text(FString::Printf(TEXT("LEVEL %d"), Level), EFont::Heading, 16.f * S, CardX + 28.f * S, CardY + 20.f * S, Gold, EAlign::Left, 5.f * S);
		C.Text(ADodgeGameMode::GetLevelTitle(Level), EFont::DisplayItalic, 32.f * S, CardX + 26.f * S, CardY + 42.f * S, Paper, EAlign::Left, 2.f * S);
		float LineY = CardY + 92.f * S;
		for (const FString& Line : Threats)
		{
			C.Text(Line, EFont::Heading, 22.f * S, CardX + 28.f * S, LineY, Options.bThrowing ? WithAlpha(Paper, 0.92f) : Vermilion, EAlign::Left, 2.f * S);
			LineY += 30.f * S;
		}
		if (!Aids.IsEmpty())
		{
			C.Text(Aids, EFont::Heading, 19.f * S, CardX + 28.f * S, LineY + 2.f * S, Jade, EAlign::Left, 2.f * S);
		}

		// The drills: how many are ticked off, a bar, and the way in.
		const int64 Drills = GameMode ? GameMode->GetPracticeDrills() : 0;
		const int32 Done = DodgePractice::CountDone(Drills);
		const float DY = CardY + CardH + 22.f * S;
		const float DH = 96.f * S;
		AddMouseHit(CardX, DY, CardW, DH, DrillsCardHit);
		C.SoftRect(CardX, DY, CardW, DH, WithAlpha(Ink, 0.66f), 18.f * S);
		C.Rect(CardX, DY, 3.f * S, DH, Jade);
		C.Text(TEXT("MOVE DRILLS"), EFont::Heading, 16.f * S, CardX + 28.f * S, DY + 18.f * S, Jade, EAlign::Left, 5.f * S);
		C.Text(FString::Printf(TEXT("%d / %d"), Done, DodgePractice::DrillCount), EFont::Display, 30.f * S, CardX + CardW - 28.f * S, DY + 12.f * S, Paper, EAlign::Right);
		const float BarW = CardW - 56.f * S;
		C.RoundRect(CardX + 28.f * S, DY + 56.f * S, BarW, 6.f * S, 3.f * S, WithAlpha(Paper, 0.15f));
		C.RoundRect(CardX + 28.f * S, DY + 56.f * S, FMath::Max(BarW * Done / float(DodgePractice::DrillCount), 6.f * S), 6.f * S, 3.f * S, Jade);
		C.Text(bGamepad ? TEXT("{T} SEE THE LIST  \u00B7  done in practice, kept on your profile") : TEXT("{K:TAB} SEE THE LIST  \u00B7  done in practice, kept on your profile"),
			EFont::Medium, 16.f * S, CardX + 28.f * S, DY + 68.f * S, WithAlpha(PaperDim, 0.9f));
		C.Opacity = 1.f;
	}
	{
		const FString Desc = RowDescription(Options, Focus, bPractising, LoadedLevel);
		const TArray<FString> Lines = WrapText(C, Desc, EFont::Medium, 21.f * S, CardW - 56.f * S);
		FString Warning;
		if (bRefused)
		{
			Warning = Focus == EPracticeRow::Icicles ? TEXT("PICK LEVEL 2 FOR ICICLES")
				: Focus == EPracticeRow::DropRate ? TEXT("SET POWER-UPS TO DROP IN OR BOTH")
				: TEXT("ONE WEAPON STAYS ON  \u00B7  TURN THROWING OFF FOR NONE");
		}
		const float CardH = 92.f * S + Lines.Num() * 28.f * S + (Warning.IsEmpty() ? 0.f : 34.f * S);
		const float CardY = C.H - Margin * S - 70.f * S - CardH;
		const float In = EaseOutCubic((Age - 0.1f) / 0.3f);
		C.Opacity = In;
		C.SoftRect(CardX, CardY, CardW, CardH, WithAlpha(Ink, 0.72f), 18.f * S);
		C.Rect(CardX, CardY, 3.f * S, CardH, Vermilion);
		const FPracticeRowInfo& Info = PracticeRows[PracticeIndex];
		const FString CardLabel = Info.Kind != EPracticeKind::Action ? FString(Info.Label)
			: Options.Level != LoadedLevel ? FString::Printf(TEXT("LOAD LEVEL %d AND PRACTISE"), Options.Level)
			: bPractising ? FString(TEXT("BACK TO PRACTICE")) : FString(TEXT("START PRACTICE"));
		C.Text(CardLabel, EFont::Heading, 16.f * S, CardX + 28.f * S, CardY + 20.f * S, Gold, EAlign::Left, 5.f * S);
		const FString Value = Info.Kind == EPracticeKind::Action ? FString(TEXT("READY")) : RowDisabled(Options, Focus) ? FString(DisabledText(Focus)) : ValueText(Options, Focus);
		const float ValueIn = EaseOutCubic(FocusAge / 0.25f);
		C.Text(Value, EFont::DisplayItalic, 32.f * S, CardX + 26.f * S + (1.f - ValueIn) * 14.f * S, CardY + 42.f * S, WithAlpha(Paper, ValueIn), EAlign::Left, 2.f * S);
		for (int32 Line = 0; Line < Lines.Num(); ++Line)
		{
			C.Text(Lines[Line], EFont::Medium, 21.f * S, CardX + 28.f * S, CardY + 88.f * S + Line * 28.f * S, WithAlpha(PaperDim, 0.95f));
		}
		if (!Warning.IsEmpty())
		{
			C.Text(Warning, EFont::Heading, 17.f * S, CardX + 28.f * S, CardY + 92.f * S + Lines.Num() * 28.f * S, Vermilion, EAlign::Left, 3.f * S);
		}
		C.Opacity = 1.f;
	}

	DrawPrompts(C, bGamepad ? TEXT("{DPAD} CHANGE     {X} SELECT     {T} DRILLS     {O} BACK")
		: TEXT("{K:\u2190}{K:\u2192} CHANGE     {K:ENTER} SELECT     {K:TAB} DRILLS     {K:ESC} BACK"));
}

// ---- The practice pause menu -------------------------------------------------------------------------

void ADodgeHUD::DrawPracticePause(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad)
{
	const float S = C.S;
	const float Age = static_cast<float>(UINow() - ScreenOpenTime);
	const float Appear = EaseOutCubic(Age / 0.3f);
	DrawBackdrop(C, Appear, true);
	const float X = PageLeft * S;
	const int32 Level = GameMode ? GameMode->GetLevelNumber() : 1;
	DrawHeading(C, FString::Printf(TEXT("PRACTICE  \u00B7  LEVEL %d  \u00B7  %s"), Level, *ADodgeGameMode::GetLevelTitle(Level)), TEXT("PAUSED"), X, 150.f * S, Appear);

	const TArray<FString> Items = GetPracticePauseItems(GameMode);
	PracticePauseIndex = FMath::Clamp(PracticePauseIndex, 0, Items.Num() - 1);
	const float Bottom = DrawMenuList(C, Items, PracticePauseIndex, X, 330.f * S, Appear);
	static const TCHAR* const Help[] = {
		TEXT("Back into practice."),
		TEXT("Pause the ninjas and try moves in peace, or bring them back. B or the touchpad does it in play too."),
		TEXT("Power-ups dropping in as in a round, on demand from this menu, both, or none. Left and right change it."),
		TEXT("How often they drop: 0.25x to 4x a real round's rate. Left and right change it."),
		TEXT("The level, the weapons, the rate, the power-ups, slow motion, no damage, unlimited Focus."),
		TEXT("Any power-up, right now, and which ones drop in."),
		TEXT("Every move and combo, and which you have done."),
		TEXT("Camera, sound, controls, graphics."),
		TEXT("A real round: scored, with XP. Practice ends."),
		TEXT("Practice ends; nothing from it is kept but the drills."),
	};
	FString HelpText = Help[FMath::Clamp(PracticePauseIndex, 0, static_cast<int32>(UE_ARRAY_COUNT(Help)) - 1)];
	if (PracticePauseIndex == static_cast<int32>(EPracticePauseItem::RealRound) && RealRoundLevel(GameMode) < Level)
	{
		HelpText = FString::Printf(TEXT("Level %d is not open yet: a real round of level %d, scored, with XP. Practice ends."), Level, RealRoundLevel(GameMode));
	}
	C.Text(HelpText, EFont::Medium, 20.f * S, X, Bottom + 12.f * S, WithAlpha(PaperDim, Appear));

	// This practice, on the right.
	if (GameMode)
	{
		const FDodgePracticeOptions& Options = DodgePractice::Options();
		const float CardW = 470.f * S;
		const float CX = C.W - Margin * S - CardW + (1.f - Appear) * 50.f * S;
		const float CY = 330.f * S;
		const float CardH = 470.f * S;
		C.Opacity = EaseOutCubic((Age - 0.1f) / 0.35f);
		C.SoftRect(CX, CY, CardW, CardH, WithAlpha(Ink, 0.58f), 24.f * S);
		C.Text(TEXT("THIS PRACTICE"), EFont::Heading, 18.f * S, CX + 30.f * S, CY + 24.f * S, Gold, EAlign::Left, 6.f * S);
		C.Text(TEXT("NOT SCORED"), EFont::Heading, 15.f * S, CX + CardW - 30.f * S, CY + 27.f * S, WithAlpha(PaperDim, 0.8f), EAlign::Right, 3.f * S);
		C.Rect(CX + 30.f * S, CY + 54.f * S, CardW - 60.f * S, 1.f * S, WithAlpha(Gold, 0.4f));
		const TArray<FString> Threats = WrapText(C, ThreatSummary(Options, Level), EFont::Heading, 20.f * S, CardW - 60.f * S);
		float RowY = CY + 70.f * S;
		for (const FString& Line : Threats)
		{
			C.Text(Line, EFont::Heading, 20.f * S, CX + 30.f * S, RowY, Options.bThrowing ? Paper : Vermilion, EAlign::Left, 2.f * S);
			RowY += 28.f * S;
		}
		const FString Aids = AidSummary(Options);
		if (!Aids.IsEmpty())
		{
			C.Text(Aids, EFont::Heading, 17.f * S, CX + 30.f * S, RowY, Jade, EAlign::Left, 2.f * S);
			RowY += 28.f * S;
		}
		RowY += 12.f * S;
		const float Best = GameMode->GetPracticeBestGap();
		const int32 Minutes = FMath::FloorToInt(GameMode->GetSurvivalTime() / 60.f);
		const int32 Seconds = FMath::FloorToInt(GameMode->GetSurvivalTime()) % 60;
		const TPair<FString, FString> Rows[] = {
			{ TEXT("TIME PRACTISING"), FString::Printf(TEXT("%d:%02d"), Minutes, Seconds) },
			{ TEXT("BLADES PASSED"), FString::FromInt(GameMode->GetPracticePassCount()) },
			{ TEXT("CLOSEST"), Best < 0.f ? FString(TEXT("-")) : FString::Printf(TEXT("%d CM"), FMath::RoundToInt(Best)) },
			{ TEXT("HITS TAKEN"), FString::FromInt(GameMode->GetPracticeHitCount()) },
			{ TEXT("HEARTS REFILLED"), FString::FromInt(GameMode->GetPracticeRefills()) },
		};
		for (const TPair<FString, FString>& Row : Rows)
		{
			C.Text(Row.Key, EFont::Heading, 18.f * S, CX + 30.f * S, RowY, PaperDim, EAlign::Left, 3.f * S);
			C.Text(Row.Value, EFont::Display, 24.f * S, CX + CardW - 30.f * S, RowY - 5.f * S, Paper, EAlign::Right);
			RowY += 38.f * S;
		}
		const int32 Done = DodgePractice::CountDone(GameMode->GetPracticeDrills());
		const float BarY = CY + CardH - 46.f * S;
		C.Text(TEXT("MOVE DRILLS"), EFont::Heading, 16.f * S, CX + 30.f * S, BarY - 26.f * S, Jade, EAlign::Left, 4.f * S);
		C.Text(FString::Printf(TEXT("%d / %d"), Done, DodgePractice::DrillCount), EFont::Display, 22.f * S, CX + CardW - 30.f * S, BarY - 30.f * S, Paper, EAlign::Right);
		const float BarW = CardW - 60.f * S;
		C.RoundRect(CX + 30.f * S, BarY + 4.f * S, BarW, 6.f * S, 3.f * S, WithAlpha(Paper, 0.15f));
		C.RoundRect(CX + 30.f * S, BarY + 4.f * S, FMath::Max(BarW * Done / float(DodgePractice::DrillCount), 6.f * S), 6.f * S, 3.f * S, Jade);
		C.Opacity = 1.f;
	}
	// The power-up items step with left and right as well.
	const EPracticePauseItem Item = static_cast<EPracticePauseItem>(PracticePauseIndex);
	const bool bStepper = Item == EPracticePauseItem::PowerMode || Item == EPracticePauseItem::DropRate;
	DrawPrompts(C, bGamepad ? (bStepper ? TEXT("{DPAD} CHANGE     {X} NEXT     {O} RESUME") : TEXT("{X} SELECT     {O} RESUME"))
		: (bStepper ? TEXT("{K:\u2190}{K:\u2192} CHANGE     {K:ENTER} NEXT     {K:ESC} RESUME") : TEXT("{K:ENTER} SELECT     {K:ESC} RESUME")));
}

// ---- Power-ups on demand -------------------------------------------------------------------------

void ADodgeHUD::DrawPracticePowers(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad)
{
	const float S = C.S;
	const float Now = static_cast<float>(UINow());
	const float Age = static_cast<float>(UINow() - ScreenOpenTime);
	const float Appear = EaseOutCubic(Age / 0.3f);
	DrawBackdrop(C, 1.f, false);
	const float X = PageLeft * S;
	const FDodgePracticeOptions& Options = DodgePractice::Options();
	DrawHeading(C, TEXT("PRACTICE  \u00B7  ON DEMAND AND DROPS"), TEXT("POWER-UPS"), X, 70.f * S, Appear);
	// How they come now, top right: on demand or not, dropping or not and how often, how many may drop.
	{
		const float Right = C.W - PageLeft * S;
		C.Opacity = Appear;
		C.Text(FString::Printf(TEXT("POWER-UPS: %s"), FDodgePracticeOptions::GetPowerModeName(Options.PowerMode)), EFont::Heading, 22.f * S, Right, 120.f * S,
			Options.PowerMode == 0 ? Vermilion : Paper, EAlign::Right, 3.f * S);
		const FString Drops = Options.DropsOn()
			? FString::Printf(TEXT("DROP RATE %s  \u00B7  %d OF %d CAN DROP"), FDodgePracticeOptions::GetDropRateName(Options.DropRate), Options.CountDrops(),
				static_cast<int32>(EDodgePower::Count))
			: FString(TEXT("NOTHING DROPS IN"));
		C.Text(Drops, EFont::Heading, 17.f * S, Right, 156.f * S, WithAlpha(Options.DropsOn() ? Jade : PaperDim, 0.95f), EAlign::Right, 3.f * S);
		C.Text(TEXT("CHANGE IT IN PRACTICE OPTIONS OR THE PRACTICE MENU"), EFont::Heading, 13.f * S, Right, 184.f * S, WithAlpha(PaperDim, 0.75f), EAlign::Right, 2.f * S);
		C.Opacity = 1.f;
	}

	const int32 Count = static_cast<int32>(EDodgePower::Count);
	PracticePowerIndex = FMath::Clamp(PracticePowerIndex, 0, Count - 1);
	constexpr int32 Columns = 3;
	const float Gap = 24.f * S;
	const float CardW = (C.W - 2.f * X - (Columns - 1) * Gap) / Columns;
	const float CardH = 146.f * S;
	const float Top = 252.f * S;
	const bool bRefused = UINow() - PracticeRefuseTime < 1.6;
	const FDodgePowerTuning Tuning = GameMode ? GameMode->GetPowerTuning() : FDodgePowerTuning();
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const EDodgePower Power = static_cast<EDodgePower>(Index);
		const bool bSelected = Index == PracticePowerIndex;
		const bool bAllowed = !GameMode || GameMode->CanGivePracticePower(Power);
		const float In = EaseOutCubic((Age - 0.03f * Index) / 0.3f);
		const float CX = X + (Index % Columns) * (CardW + Gap);
		const float CY = Top + (Index / Columns) * (CardH + Gap) + (1.f - In) * 24.f * S;
		const FLinearColor Color = PowerColor(Power);
		AddMouseHit(CX, CY, CardW, CardH, Index);
		C.Opacity = In;
		if (bSelected)
		{
			C.Glow(FVector2D(CX + CardW * 0.5f, CY + CardH * 0.5f), CardW * 0.6f, CardH * 0.8f, WithAlpha(Color, 0.18f));
		}
		C.SoftRect(CX, CY, CardW, CardH, WithAlpha(Ink, bSelected ? 0.78f : 0.6f), 14.f * S);
		C.Rect(CX, CY, 3.f * S, CardH, WithAlpha(Color, bAllowed ? 0.95f : 0.3f));
		if (bSelected)
		{
			C.Rect(CX, CY + CardH - 3.f * S, CardW, 3.f * S, Gold);
		}
		const FVector2D Glyph(CX + 62.f * S, CY + CardH * 0.5f);
		C.Glow(Glyph, 52.f * S, 52.f * S, WithAlpha(Color, bAllowed ? 0.22f : 0.06f));
		C.PowerGlyph(Power, Glyph, 26.f * S, WithAlpha(Color, bAllowed ? 1.f : 0.35f));
		const float TX = CX + 118.f * S;
		C.Text(ADodgePickup::GetName(Power), EFont::Heading, 24.f * S, TX, CY + 18.f * S, bAllowed ? (bSelected ? Paper : WithAlpha(Paper, 0.85f)) : WithAlpha(PaperDim, 0.45f),
			EAlign::Left, 2.f * S);
		const TArray<FString> Lines = WrapText(C, bAllowed ? FString(ADodgePickup::GetDescription(Power)) : FString(TEXT("Needs the snow and ice: practise level 2 for the skates.")),
			EFont::Medium, 17.f * S, CardW - 140.f * S);
		for (int32 Line = 0; Line < FMath::Min(Lines.Num(), 3); ++Line)
		{
			C.Text(Lines[Line], EFont::Medium, 17.f * S, TX, CY + 54.f * S + Line * 23.f * S, WithAlpha(PaperDim, bAllowed ? 0.95f : 0.5f));
		}
		const float Shake = bSelected && bRefused ? 5.f * S * FMath::Sin(Now * 60.f) * (1.f - Saturate(static_cast<float>(UINow() - PracticeRefuseTime) / 0.4f)) : 0.f;
		if (!bAllowed)
		{
			C.Text(TEXT("LEVEL 2 ONLY"), EFont::Heading, 15.f * S, CX + CardW - 18.f * S + Shake, CY + 20.f * S, Vermilion, EAlign::Right, 3.f * S);
		}
		else
		{
			// The DROPS tag, top right: whether this one drops in by itself (Triangle / Tab, or a click on it, toggles).
			const bool bDrops = Options.AllowsDrop(Power);
			const float Dim = Options.DropsOn() ? 1.f : 0.4f;
			const float TagW = 108.f * S;
			const float TagH = 26.f * S;
			const float TagX = CX + CardW - 16.f * S - TagW + Shake;
			const float TagY = CY + 15.f * S;
			AddMouseHit(TagX - 6.f * S, TagY - 6.f * S, TagW + 12.f * S, TagH + 12.f * S, Index, 1);
			C.RoundRect(TagX, TagY, TagW, TagH, TagH * 0.5f, bDrops ? WithAlpha(Jade, 0.85f * Dim) : WithAlpha(Ink, 0.85f));
			if (!bDrops)
			{
				C.RoundRect(TagX + 1.5f * S, TagY + 1.5f * S, TagW - 3.f * S, TagH - 3.f * S, TagH * 0.5f - 1.5f * S, WithAlpha(PaperDim, 0.18f * Dim));
			}
			C.Text(bDrops ? TEXT("DROPS") : TEXT("NO DROP"), EFont::Heading, 14.f * S, TagX + TagW * 0.5f, TagY + 4.f * S,
				bDrops ? WithAlpha(Ink, Dim) : WithAlpha(PaperDim, 0.8f * Dim), EAlign::Center, 2.f * S, 1.f, 0.f);
		}
		C.Opacity = 1.f;
	}
	// The perk ladder's numbers apply here too (the profile's level), so it lasts as long as a real one would.
	const float FootY = Top + 4.f * (CardH + Gap) + 4.f * S;
	if (bRefused && bPracticeRefusedDrop)
	{
		C.Text(TEXT("ONE STAYS ON  \u00B7  SET POWER-UPS TO ON DEMAND OR NONE FOR NO DROPS"), EFont::Heading, 18.f * S, X, FootY, Vermilion, EAlign::Left, 3.f * S);
	}
	else if (bRefused && !Options.OnDemandOn())
	{
		C.Text(TEXT("ON DEMAND IS OFF  \u00B7  SET POWER-UPS TO ON DEMAND OR BOTH"), EFont::Heading, 18.f * S, X, FootY, Vermilion, EAlign::Left, 3.f * S);
	}
	else
	{
		C.Text(FString::Printf(TEXT("Lasts as long as on the floor at your level: shield %.0f s, Focus Surge %.0f s, Super Speed %.0f s."), Tuning.ShieldSeconds,
			Tuning.FocusSeconds, Tuning.SpeedSeconds), EFont::Medium, 18.f * S, X, FootY, WithAlpha(PaperDim, 0.85f * Appear));
	}
	const TCHAR* const Give = Options.OnDemandOn() ? TEXT("GIVE IT TO ME") : TEXT("(ON DEMAND IS OFF)");
	DrawPrompts(C, bGamepad ? FString::Printf(TEXT("{DPAD} CHOOSE     {X} %s     {T} DROPS ON/OFF     {O} BACK"), Give)
		: FString::Printf(TEXT("{K:\u2190}{K:\u2192}{K:\u2191}{K:\u2193} CHOOSE     {K:ENTER} %s     {K:TAB} DROPS ON/OFF     {K:ESC} BACK"), Give));
}

// ---- Move drills ---------------------------------------------------------------------------------

void ADodgeHUD::DrawPracticeDrills(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad)
{
	const float S = C.S;
	const float Age = static_cast<float>(UINow() - ScreenOpenTime);
	const float Appear = EaseOutCubic(Age / 0.3f);
	DrawBackdrop(C, 1.f, false);
	const float X = PageLeft * S;
	DrawHeading(C, TEXT("DONE IN PRACTICE, KEPT ON YOUR PROFILE"), TEXT("MOVE DRILLS"), X, 70.f * S, Appear);
	const int64 Done = GameMode ? GameMode->GetPracticeDrills() : 0;
	const int32 DoneCount = DodgePractice::CountDone(Done);

	// Top right: the count, a bar, and which buttons are shown.
	{
		const float Right = C.W - PageLeft * S;
		C.Opacity = Appear;
		C.Text(FString::Printf(TEXT("%d / %d"), DoneCount, DodgePractice::DrillCount), EFont::Display, 54.f * S, Right, 84.f * S,
			DoneCount == DodgePractice::DrillCount ? Gold : Paper, EAlign::Right);
		const float BarW = 330.f * S;
		C.RoundRect(Right - BarW, 156.f * S, BarW, 7.f * S, 3.5f * S, WithAlpha(Paper, 0.15f));
		C.RoundRect(Right - BarW, 156.f * S, FMath::Max(BarW * DoneCount / float(DodgePractice::DrillCount), 7.f * S), 7.f * S, 3.5f * S, Jade);
		C.Text(bGamepad ? TEXT("DUALSENSE  \u00B7  {T} SWITCH") : TEXT("KEYBOARD  \u00B7  {K:TAB} SWITCH"), EFont::Heading, 16.f * S, Right, 176.f * S,
			WithAlpha(PaperDim, 0.85f), EAlign::Right, 2.f * S);
		C.Opacity = 1.f;
	}

	// Three columns: the aerials; the evades and the standing dodges; the combos.
	struct FColumnGroup { const TCHAR* Group; int32 Column; };
	const FColumnGroup Groups[] = {
		{ TEXT("MOVE & AERIALS"), 0 }, { TEXT("EVADE"), 1 }, { TEXT("STAND DODGE"), 1 }, { TEXT("COMBOS"), 2 },
	};
	const float Gap = 28.f * S;
	const float CardW = (C.W - 2.f * X - 2.f * Gap) / 3.f;
	const float Top = 236.f * S;
	const float RowH = 38.f * S;
	const float HeadH = 58.f * S;
	float ColumnY[3] = { Top, Top, Top };
	const double Now = UINow();
	const int32 JustDone = GameMode ? GameMode->GetLastDrillDone() : -1;
	const bool bJustDone = GameMode && Now - GameMode->GetLastDrillRealTime() < 3.0;
	for (int32 GroupIndex = 0; GroupIndex < static_cast<int32>(UE_ARRAY_COUNT(Groups)); ++GroupIndex)
	{
		const FColumnGroup& Group = Groups[GroupIndex];
		TArray<int32> Members;
		int32 GroupDone = 0;
		for (int32 Index = 0; Index < DodgePractice::DrillCount; ++Index)
		{
			if (FCString::Strcmp(DodgePractice::GetDrill(Index).Group, Group.Group) == 0)
			{
				Members.Add(Index);
				GroupDone += (Done & (int64(1) << Index)) ? 1 : 0;
			}
		}
		const float In = EaseOutCubic((Age - 0.06f * GroupIndex) / 0.35f);
		const float CX = X + Group.Column * (CardW + Gap);
		const float CY = ColumnY[Group.Column] + (1.f - In) * 30.f * S;
		const float CardH = HeadH + Members.Num() * RowH + 10.f * S;
		ColumnY[Group.Column] += CardH + 18.f * S;
		C.Opacity = In;
		C.SoftRect(CX, CY, CardW, CardH, WithAlpha(Ink, 0.62f), 14.f * S);
		C.Rect(CX, CY, 3.f * S, CardH, WithAlpha(GroupDone == Members.Num() ? Jade : Vermilion, 0.9f));
		C.Text(Group.Group, EFont::Heading, 21.f * S, CX + 24.f * S, CY + 18.f * S, Gold, EAlign::Left, 4.f * S);
		C.Text(FString::Printf(TEXT("%d / %d"), GroupDone, Members.Num()), EFont::Heading, 18.f * S, CX + CardW - 22.f * S, CY + 21.f * S,
			GroupDone == Members.Num() ? Jade : WithAlpha(PaperDim, 0.85f), EAlign::Right, 2.f * S);
		C.Rect(CX + 24.f * S, CY + 50.f * S, CardW - 48.f * S, 1.f * S, WithAlpha(Gold, 0.35f));
		float RY = CY + HeadH;
		for (const int32 Index : Members)
		{
			const DodgePractice::FDrillInfo& Drill = DodgePractice::GetDrill(Index);
			const bool bDone = (Done & (int64(1) << Index)) != 0;
			const float Mid = RY + RowH * 0.5f;
			if (bJustDone && Index == JustDone)
			{
				C.RectH(CX + 6.f * S, RY + 2.f * S, CardW - 12.f * S, RowH - 4.f * S, WithAlpha(Jade, 0.28f), WithAlpha(Jade, 0.f));
			}
			TickBox(C, FVector2D(CX + 38.f * S, Mid), 20.f * S, bDone, 1.f);
			C.Text(Drill.Name, EFont::Heading, 20.f * S, CX + 60.f * S, Mid - 12.f * S, bDone ? Paper : WithAlpha(PaperDim, 0.8f), EAlign::Left, 1.f * S);
			C.Text(bGamepad ? Drill.Pad : Drill.Key, EFont::Heading, 18.f * S, CX + CardW - 22.f * S, Mid - 11.f * S, WithAlpha(Paper, bDone ? 0.65f : 0.9f), EAlign::Right, 0.f);
			RY += RowH;
		}
		C.Opacity = 1.f;
	}
	// Under the combos: how a drill counts.
	{
		const float CX = X + 2.f * (CardW + Gap);
		const float CY = ColumnY[2];
		C.Opacity = EaseOutCubic((Age - 0.3f) / 0.35f);
		const TArray<FString> Lines = WrapText(C, TEXT("Do a move once in practice and it is ticked off for good. Combos: press the two buttons together. Stand dodges: hold the stand button, then push."),
			EFont::Medium, 19.f * S, CardW - 30.f * S);
		for (int32 Line = 0; Line < Lines.Num(); ++Line)
		{
			C.Text(Lines[Line], EFont::Medium, 19.f * S, CX + 8.f * S, CY + 6.f * S + Line * 26.f * S, WithAlpha(PaperDim, 0.9f));
		}
		C.Opacity = 1.f;
	}
	DrawPrompts(C, bGamepad ? TEXT("{T} SWITCH     {O} BACK") : TEXT("{K:TAB} SWITCH     {K:ESC} BACK"));
}

// ---- In play -------------------------------------------------------------------------------------

void ADodgeHUD::DrawPracticeHUD(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad)
{
	const float S = C.S;
	const double Now = UINow();
	const FDodgePracticeOptions& Options = DodgePractice::Options();
	const int32 Level = GameMode->GetLevelNumber();

	// The pill, top centre: PRACTICE, what is coming, the aids on, and the drills.
	{
		const float CX = C.W * 0.5f;
		const FString Threats = ThreatSummary(Options, Level);
		const FString Aids = AidSummary(Options);
		const int32 Done = DodgePractice::CountDone(GameMode->GetPracticeDrills());
		const FString Under = Aids.IsEmpty() ? FString::Printf(TEXT("DRILLS %d / %d"), Done, DodgePractice::DrillCount)
			: FString::Printf(TEXT("%s     DRILLS %d / %d"), *Aids, Done, DodgePractice::DrillCount);
		// A dark backing sized to the text, so it reads on bright snow as well as dark wood.
		const float PillW = FMath::Max(C.Measure(Threats, EFont::Heading, 24.f * S, 2.f * S).X, C.Measure(Under, EFont::Heading, 15.f * S, 3.f * S).X) + 90.f * S;
		C.SoftRect(CX - PillW * 0.5f, TopLine * S - 14.f * S, PillW, 94.f * S, WithAlpha(Ink, 0.55f), 26.f * S);
		C.Text(FString::Printf(TEXT("PRACTICE  \u00B7  LEVEL %d"), Level), EFont::Heading, 17.f * S, CX, TopLine * S - 4.f * S, Gold, EAlign::Center, 4.f * S);
		C.Text(Threats, EFont::Heading, 24.f * S, CX, TopLine * S + 18.f * S, Options.bThrowing ? Paper : Vermilion, EAlign::Center, 2.f * S);
		C.Text(Under, EFont::Heading, 15.f * S, CX, TopLine * S + 52.f * S, WithAlpha(Jade, 0.95f), EAlign::Center, 3.f * S);
	}

	// A drill just ticked off: a strip under the pill.
	const float DrillAge = static_cast<float>(Now - GameMode->GetLastDrillRealTime());
	const int32 Drill = GameMode->GetLastDrillDone();
	if (Drill >= 0 && DrillAge >= 0.f && DrillAge < 2.8f)
	{
		const float Alpha = InHoldOut(DrillAge, 0.18f, 2.1f, 0.5f);
		const float Pop = 1.f + 0.2f * (1.f - EaseOutBack(DrillAge / 0.3f, 2.5f));
		const float Y = TopLine * S + 158.f * S; // Under the move's own callout.
		const FString Text = FString::Printf(TEXT("DRILL DONE  \u00B7  %s"), DodgePractice::GetDrill(Drill).Name);
		const FVector2D Size = C.Measure(Text, EFont::Heading, 24.f * S, 3.f * S);
		C.Opacity = Alpha;
		C.Band(C.W * 0.5f, Y - 8.f * S, Size.X * 0.7f + 90.f * S, Size.Y + 16.f * S, WithAlpha(Ink, 0.7f), 0.6f);
		TickBox(C, FVector2D(C.W * 0.5f - Size.X * 0.5f - 26.f * S, Y + Size.Y * 0.5f), 22.f * S * Pop, true, 1.f);
		C.Text(Text, EFont::Heading, 24.f * S, C.W * 0.5f + 8.f * S, Y, Paper, EAlign::Center, 3.f * S, Pop);
		C.Opacity = 1.f;
	}

	if (Options.bCloseCallMeter)
	{
		DrawCloseCallMeter(C, GameMode);
	}
}

void ADodgeHUD::DrawCloseCallMeter(FDodgeCanvas& C, const ADodgeGameMode* GameMode)
{
	const float S = C.S;
	const double Now = UINow();
	const float Right = C.W - Margin * S;
	const float Top = TopLine * S;
	const TArray<FDodgePracticePass>& Passes = GameMode->GetPracticePasses();
	C.SoftRect(Right - 330.f * S, Top - 16.f * S, 330.f * S + Margin * S * 0.6f, 206.f * S, WithAlpha(Ink, 0.5f), 30.f * S);
	C.Text(TEXT("CLOSE CALL"), EFont::Heading, 16.f * S, Right, Top - 4.f * S, WithAlpha(Gold, 0.95f), EAlign::Right, 4.f * S);
	if (Passes.IsEmpty())
	{
		C.Text(TEXT("- CM"), EFont::Display, 56.f * S, Right, Top + 12.f * S, WithAlpha(PaperDim, 0.6f), EAlign::Right);
		C.Text(TEXT("HOW NEAR EACH BLADE PASSES"), EFont::Heading, 14.f * S, Right, Top + 84.f * S, WithAlpha(PaperDim, 0.9f), EAlign::Right, 2.f * S);
		return;
	}
	// The newest pass, big, in its colour; it pops in. Its rating under it.
	const FDodgePracticePass& Last = Passes.Last();
	const float Age = static_cast<float>(Now - Last.RealTime);
	const float Pop = 1.f + 0.16f * (1.f - EaseOutBack(Age / 0.3f, 2.5f));
	// Super Speed's TOO FAST: through his afterimage, so no distance to show.
	const FLinearColor SpeedLime = ADodgePickup::GetColor(EDodgePower::SuperSpeed);
	const FString Big = Last.bHit ? FString(TEXT("HIT")) : Last.bOutran ? FString(TEXT("TOO FAST")) : FString::Printf(TEXT("%d CM"), FMath::RoundToInt(Last.Gap));
	const FLinearColor BigColor = Last.bHit ? Vermilion : Last.bOutran ? SpeedLime : GapColor(Last.Gap);
	C.Text(Big, EFont::Display, Last.bOutran ? 44.f * S : 56.f * S, Right, Top + (Last.bOutran ? 20.f : 12.f) * S, BigColor, EAlign::Right, 0.f, Pop);
	const FString Rating = Last.bHit ? FString(TEXT("TAKEN")) : Last.bOutran ? FString(TEXT("THROUGH THE AFTERIMAGE")) : FString(GapRating(Last.Gap));
	C.Text(Last.bIcicle ? FString::Printf(TEXT("%s  \u00B7  ICICLE"), *Rating) : Rating, EFont::Heading, 16.f * S, Right, Top + 80.f * S,
		WithAlpha(BigColor, 0.95f), EAlign::Right, 3.f * S);

	// The ones before it, newest first, right to left.
	float ChipRight = Right;
	const float ChipY = Top + 108.f * S;
	for (int32 Index = Passes.Num() - 2; Index >= 0; --Index)
	{
		const FDodgePracticePass& Pass = Passes[Index];
		const FString Chip = Pass.bHit ? FString(TEXT("HIT")) : Pass.bOutran ? FString(TEXT("FAST")) : FString::FromInt(FMath::RoundToInt(Pass.Gap));
		const FLinearColor Color = Pass.bHit ? Vermilion : Pass.bOutran ? SpeedLime : GapColor(Pass.Gap);
		const FVector2D Size = C.Measure(Chip, EFont::Heading, 18.f * S, 1.f * S);
		C.RoundRect(ChipRight - Size.X - 14.f * S, ChipY - 2.f * S, Size.X + 14.f * S, Size.Y + 4.f * S, 6.f * S, WithAlpha(Ink, 0.7f));
		C.Text(Chip, EFont::Heading, 18.f * S, ChipRight - 7.f * S, ChipY, WithAlpha(Color, 0.95f), EAlign::Right, 1.f * S);
		ChipRight -= Size.X + 22.f * S;
	}
	const float Best = GameMode->GetPracticeBestGap();
	C.Text(FString::Printf(TEXT("CLOSEST %s   \u00B7   HITS %d"), Best < 0.f ? TEXT("-") : *FString::Printf(TEXT("%d CM"), FMath::RoundToInt(Best)),
		GameMode->GetPracticeHitCount()), EFont::Heading, 14.f * S, Right, ChipY + 36.f * S, WithAlpha(PaperDim, 0.9f), EAlign::Right, 2.f * S);
}
