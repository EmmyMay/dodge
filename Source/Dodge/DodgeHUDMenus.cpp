// The HUD's full-screen pages: title, pause, controls, profile, profile select, name entry, leaderboard and the
// end-of-round results. Input comes from ADodgePlayerController through ADodgeHUD::HandleMenuInput.

#include "DodgeHUD.h"
#include "DodgeAutopilot.h"

#include "DodgeCharacter.h"
#include "DodgeGameMode.h"
#include "DodgeHero.h"
#include "DodgePickup.h"
#include "DodgePlayerController.h"
#include "DodgeProfile.h"
#include "DodgeProjectile.h"
#include "DodgeScore.h"
#include "DodgeSettings.h"
#include "DodgeUIStyle.h"
#include "Engine/Canvas.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Kismet/GameplayStatics.h"

using namespace DodgeUI;

namespace
{
	constexpr float Margin = 52.f;
	constexpr float PageLeft = 150.f;

	const TCHAR* const TitleItems[] = { TEXT("PLAY"), TEXT("PRACTICE"), TEXT("PROFILE"), TEXT("LEADERBOARD"), TEXT("CONTROLS"), TEXT("SETTINGS"), TEXT("QUIT GAME") };
	const TCHAR* const TitleHelp[] = {
		TEXT(""), // PLAY: written per level (see DrawTitle).
		TEXT("Any level, the throws you pick, power-ups dropping in or on demand, move drills. Nothing counts."),
		TEXT("Your level, rank, lifetime stats and badges."),
		TEXT("The best runs on this machine."),
		TEXT("Every move, every combo."),
		TEXT("Camera style, sound, vibration, graphics."),
		TEXT("Close Dodge."),
	};
	const TCHAR* const PauseItems[] = { TEXT("RESUME"), TEXT("RESTART"), TEXT("SETTINGS"), TEXT("CONTROLS"), TEXT("PROFILE"), TEXT("LEADERBOARD"),
		TEXT("QUIT TO TITLE"), TEXT("QUIT GAME") };

	/** The first title of a session opens on "press any button"; later ones (back from a round) go straight to the menu. */
	bool GAttractDone = false;

	// ---- The settings page's rows ----
	enum class ESettingRow : uint8 { CameraStyle, Shake, FOV, Master, Music, Sfx, Vibration, Prompts, Display, BulletTime, Graphics, ShowFPS, Reset };
	enum class ESettingKind : uint8 { Choice, Slider, Toggle, Action };
	struct FSettingRowInfo
	{
		ESettingRow Row;
		ESettingKind Kind;
		const TCHAR* Section; // Non-empty: a section heading above this row.
		const TCHAR* Label;
	};
	const FSettingRowInfo SettingRows[] = {
		{ ESettingRow::CameraStyle, ESettingKind::Choice, TEXT("CAMERA"), TEXT("CAMERA STYLE") },
		{ ESettingRow::Shake, ESettingKind::Choice, TEXT(""), TEXT("CAMERA SHAKE") },
		{ ESettingRow::FOV, ESettingKind::Choice, TEXT(""), TEXT("FIELD OF VIEW") },
		{ ESettingRow::Master, ESettingKind::Slider, TEXT("AUDIO"), TEXT("MASTER VOLUME") },
		{ ESettingRow::Music, ESettingKind::Slider, TEXT(""), TEXT("MUSIC") },
		{ ESettingRow::Sfx, ESettingKind::Slider, TEXT(""), TEXT("SOUND EFFECTS") },
		{ ESettingRow::Vibration, ESettingKind::Toggle, TEXT("CONTROLS"), TEXT("VIBRATION") },
		{ ESettingRow::Prompts, ESettingKind::Choice, TEXT(""), TEXT("BUTTON PROMPTS") },
		{ ESettingRow::Display, ESettingKind::Choice, TEXT("GAME & DISPLAY"), TEXT("DISPLAY MODE") },
		{ ESettingRow::BulletTime, ESettingKind::Toggle, TEXT(""), TEXT("BULLET TIME") },
		{ ESettingRow::Graphics, ESettingKind::Choice, TEXT(""), TEXT("GRAPHICS QUALITY") },
		{ ESettingRow::ShowFPS, ESettingKind::Toggle, TEXT(""), TEXT("SHOW FPS") },
		{ ESettingRow::Reset, ESettingKind::Action, TEXT(""), TEXT("RESET TO DEFAULTS") },
	};
	constexpr int32 SettingRowCount = UE_ARRAY_COUNT(SettingRows);
	const TCHAR* const ShakeNames[] = { TEXT("OFF"), TEXT("LOW"), TEXT("NORMAL"), TEXT("HIGH") };
	const TCHAR* const PromptNames[] = { TEXT("AUTO"), TEXT("KEYBOARD"), TEXT("PLAYSTATION") };
	const TCHAR* const GraphicsNames[] = { TEXT("HIGH"), TEXT("BALANCED"), TEXT("PERFORMANCE") };
	const TCHAR* const DisplayNames[] = { TEXT("FULLSCREEN"), TEXT("WINDOWED") };
	const int32 FOVSteps[] = { -10, -5, 0, 5, 10 };

	int32 FOVStepIndex(int32 Offset)
	{
		int32 Best = 2;
		for (int32 Index = 0; Index < 5; ++Index)
		{
			if (FMath::Abs(FOVSteps[Index] - Offset) < FMath::Abs(FOVSteps[Best] - Offset)) { Best = Index; }
		}
		return Best;
	}

	/** A choice row's current option and how many there are. */
	void ChoiceState(const FDodgeSettingsData& Data, ESettingRow Row, int32& OutIndex, int32& OutCount)
	{
		switch (Row)
		{
		case ESettingRow::CameraStyle: OutIndex = static_cast<int32>(Data.GetCameraStyle()); OutCount = static_cast<int32>(EDodgeCameraStyle::Count); break;
		case ESettingRow::Shake: OutIndex = FMath::Min<int32>(Data.CameraShake, 3); OutCount = 4; break;
		case ESettingRow::FOV: OutIndex = FOVStepIndex(Data.FieldOfViewOffset); OutCount = 5; break;
		case ESettingRow::Prompts: OutIndex = static_cast<int32>(Data.GetButtonPrompts()); OutCount = 3; break;
		case ESettingRow::Graphics: OutIndex = static_cast<int32>(Data.GetGraphics()); OutCount = 3; break;
		case ESettingRow::Display: OutIndex = static_cast<int32>(Data.GetDisplayMode()); OutCount = 2; break;
		default: OutIndex = 0; OutCount = 1; break;
		}
	}

	FString SettingValueText(const FDodgeSettingsData& Data, ESettingRow Row)
	{
		switch (Row)
		{
		case ESettingRow::CameraStyle: return UDodgeSettingsSubsystem::GetCameraStyleName(Data.GetCameraStyle());
		case ESettingRow::Shake: return ShakeNames[FMath::Min<int32>(Data.CameraShake, 3)];
		case ESettingRow::FOV:
		{
			const int32 Offset = FOVSteps[FOVStepIndex(Data.FieldOfViewOffset)];
			return Offset == 0 ? FString(TEXT("STANDARD")) : FString::Printf(TEXT("%s%d°"), Offset > 0 ? TEXT("+") : TEXT("−"), FMath::Abs(Offset));
		}
		case ESettingRow::Master: return FString::FromInt(FMath::RoundToInt(Data.MasterVolume * 10.f));
		case ESettingRow::Music: return FString::FromInt(FMath::RoundToInt(Data.MusicVolume * 10.f));
		case ESettingRow::Sfx: return FString::FromInt(FMath::RoundToInt(Data.SfxVolume * 10.f));
		case ESettingRow::Vibration: return Data.bVibration ? TEXT("ON") : TEXT("OFF");
		case ESettingRow::Prompts: return PromptNames[static_cast<int32>(Data.GetButtonPrompts())];
		case ESettingRow::BulletTime: return Data.bBulletTime ? TEXT("ON") : TEXT("OFF");
		case ESettingRow::Graphics: return GraphicsNames[static_cast<int32>(Data.GetGraphics())];
		case ESettingRow::Display: return DisplayNames[static_cast<int32>(Data.GetDisplayMode())];
		case ESettingRow::ShowFPS: return Data.bShowFPS ? TEXT("ON") : TEXT("OFF");
		default: return FString();
		}
	}

	FString SettingDescription(const FDodgeSettingsData& Data, ESettingRow Row)
	{
		switch (Row)
		{
		case ESettingRow::CameraStyle:
			switch (Data.GetCameraStyle())
			{
			case EDodgeCameraStyle::CloseAction: return TEXT("Low and near, just behind James: every move up close. Arrows at the edges warn of throws from off-screen.");
			case EDodgeCameraStyle::Tactical: return TEXT("High and wide: every ninja and every throw on screen at once. The calmest view.");
			case EDodgeCameraStyle::Cinematic: return TEXT("Low, from an angle, on a long lens, with big push-ins on every close dodge.");
			default: return TEXT("The view the game was made with: high, three-quarter, the whole fight in frame.");
			}
		case ESettingRow::Shake: return TEXT("How hard the camera shakes and jolts on hits, landings and kicks.");
		case ESettingRow::FOV: return TEXT("Widen or narrow the view on top of the camera style.");
		case ESettingRow::Master: return TEXT("Everything you hear.");
		case ESettingRow::Music: return TEXT("The soundtrack.");
		case ESettingRow::Sfx: return TEXT("Throws, hits, footsteps, wind and the menus.");
		case ESettingRow::Vibration: return TEXT("Controller rumble on hits, landings and close dodges.");
		case ESettingRow::Prompts: return TEXT("Which buttons the screens show. AUTO follows whatever you touched last.");
		case ESettingRow::BulletTime: return TEXT("The slow-motion moment when a weapon passes close mid-move. OFF keeps the game at full speed.");
		case ESettingRow::Graphics:
			switch (Data.GetGraphics())
			{
			case EDodgeGraphicsQuality::Balanced: return TEXT("Lighter shadows and effects, drawn a little smaller and sharpened back up.");
			case EDodgeGraphicsQuality::Performance: return TEXT("The lightest effects and a lower resolution, for the steadiest frame rate.");
			default: return TEXT("Full quality, as the game was made to look.");
			}
		case ESettingRow::Display:
			return Data.GetDisplayMode() == EDodgeDisplayMode::Windowed ? TEXT("A window you can move and resize. Option+Enter or F11 switches at any time.")
				: TEXT("The whole screen, at its full resolution. Option+Enter or F11 switches at any time.");
		case ESettingRow::ShowFPS: return TEXT("A small frame-rate counter in the top corner.");
		case ESettingRow::Reset: return TEXT("Put every setting back the way the game ships.");
		default: return FString();
		}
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
	const TCHAR* const ResultsItems[] = { TEXT("RETRY"), TEXT("LEADERBOARD"), TEXT("PROFILE"), TEXT("TITLE") };
	const TCHAR* const NextLevelItem = TEXT("NEXT LEVEL");

	/** "LEVEL 2  ·  THE FROZEN PASS". */
	FString LevelLine(int32 Number, const FString& Name)
	{
		return FString::Printf(TEXT("LEVEL %d  \u00B7  %s"), Number, *Name);
	}

	/** A small chevron pointing left (Dir -1) or right (Dir 1), centred at Centre. */
	void Chevron(FDodgeCanvas& C, const FVector2D& Centre, float Size, int32 Dir, const FLinearColor& Color)
	{
		const FVector2D Tip = Centre + FVector2D(Dir * Size * 0.5f, 0.f);
		const FVector2D Back = Centre - FVector2D(Dir * Size * 0.5f, 0.f);
		C.Line(Back + FVector2D(0.f, -Size * 0.7f), Tip, Size * 0.32f, Color);
		C.Line(Tip, Back + FVector2D(0.f, Size * 0.7f), Size * 0.32f, Color);
	}

	// The name-entry keyboard. Row 3 ends with SPACE, DEL and a double-width DONE.
	const TCHAR* const KeyRows[] = { TEXT("ABCDEFGHIJ"), TEXT("KLMNOPQRST"), TEXT("UVWXYZ0123"), TEXT("456789") };
	constexpr int32 KeyRowCount = 4;
	int32 KeyRowLength(int32 Row) { return Row == 3 ? 9 : 10; }
	/** The key at Row, Col: a letter, or SPACE, DEL, DONE. */
	FString KeyAt(int32 Row, int32 Col)
	{
		if (Row == 3 && Col >= 6)
		{
			return Col == 6 ? TEXT("SPACE") : Col == 7 ? TEXT("DEL") : TEXT("DONE");
		}
		return FString::Chr(KeyRows[Row][Col]);
	}

	FLinearColor GradeColor(const FString& Grade)
	{
		if (Grade == TEXT("S")) { return Gold; }
		if (Grade == TEXT("A")) { return Vermilion; }
		if (Grade == TEXT("B")) { return Jade; }
		if (Grade == TEXT("C")) { return FocusBlue; }
		return PaperDim;
	}

	FString ShortDate(const FDateTime& Date)
	{
		static const TCHAR* Months[] = { TEXT("JAN"), TEXT("FEB"), TEXT("MAR"), TEXT("APR"), TEXT("MAY"), TEXT("JUN"), TEXT("JUL"), TEXT("AUG"),
			TEXT("SEP"), TEXT("OCT"), TEXT("NOV"), TEXT("DEC") };
		if (Date.GetTicks() == 0)
		{
			return TEXT("-");
		}
		return FString::Printf(TEXT("%d %s"), Date.GetDay(), Months[FMath::Clamp(Date.GetMonth() - 1, 0, 11)]);
	}

	FString Clock(float Seconds)
	{
		const int32 Whole = FMath::Max(0, FMath::FloorToInt(Seconds));
		return FString::Printf(TEXT("%d:%02d"), Whole / 60, Whole % 60);
	}

	FString PlayTime(double Seconds)
	{
		const int32 Minutes = FMath::FloorToInt(Seconds / 60.0);
		return Minutes >= 60 ? FString::Printf(TEXT("%dh %02dm"), Minutes / 60, Minutes % 60) : FString::Printf(TEXT("%dm"), Minutes);
	}
}

// ---- State -------------------------------------------------------------------------------------

void ADodgeHUD::OpenScreen(EDodgeScreen Screen)
{
	if (Screen == EDodgeScreen::None)
	{
		return;
	}
	Stack.Add(Screen);
	ScreenOpenTime = UINow();
	MenuHighlightY = -1.f;
	MenuFocusRow = -1;
	switch (Screen)
	{
	case EDodgeScreen::Title:
		TitleOpenTime = UINow();
		// The first title of a session waits on "press any button" (not in showcase runs, unless asked for).
		if (!GAttractDone)
		{
			GAttractDone = true;
			const ADodgeGameMode* GameMode = GetDodgeGameMode();
			bAttract = !(GameMode && GameMode->IsShowcase());
		}
		break;
	case EDodgeScreen::Settings: SettingsIndex = 0; ResetArmedTime = -100.0; break;
	case EDodgeScreen::Pause: PauseIndex = 0; break;
	case EDodgeScreen::Profile: BadgeIndex = 0; break;
	case EDodgeScreen::ProfileSelect:
		if (const ADodgeGameMode* GameMode = GetDodgeGameMode())
		{
			const UDodgeProfileSubsystem* Profiles = GameMode->GetProfiles();
			SelectIndex = Profiles ? Profiles->GetActiveProfileIndex() : 0;
		}
		DeleteArmedTime = -100.0;
		break;
	case EDodgeScreen::NameEntry: KeyRow = 0; KeyCol = 0; break;
	case EDodgeScreen::PracticeSetup:
		PracticeIndex = 0;
		PracticeRefuseTime = -100.0;
		// The first time: the level loaded now.
		if (DodgePractice::Options().Level <= 0)
		{
			const ADodgeGameMode* GameMode = GetDodgeGameMode();
			DodgePractice::Options().Level = GameMode ? GameMode->GetLevelNumber() : 1;
		}
		// The hero: the session's (the select page's, the profile's last pick, or -DodgeHero).
		DodgePractice::Options().Hero = static_cast<int32>(DodgeHero::GetSession(this));
		break;
	case EDodgeScreen::HeroSelect:
		HeroSelectOpenHero = static_cast<int32>(DodgeHero::GetSession(this));
		HeroSelectIndex = HeroSelectOpenHero;
		HeroChangeTime = UINow();
		break;
	case EDodgeScreen::PracticePause: PracticePauseIndex = 0; break;
	case EDodgeScreen::PracticePowers: PracticePowerIndex = FMath::Clamp(PracticePowerIndex, 0, static_cast<int32>(EDodgePower::Count) - 1); PracticeRefuseTime = -100.0; break;
	default: break;
	}
}

void ADodgeHUD::CloseScreen()
{
	if (Stack.IsEmpty())
	{
		return;
	}
	const EDodgeScreen Closed = Stack.Pop();
	ScreenOpenTime = UINow() - 0.2;
	MenuHighlightY = -1.f;
	MenuFocusRow = -1;
	if (Closed == EDodgeScreen::Pause || Closed == EDodgeScreen::PracticePause)
	{
		if (ADodgePlayerController* Controller = GetDodgeController())
		{
			Controller->ResumeGame();
		}
	}
}

void ADodgeHUD::CloseAllScreens()
{
	Stack.Reset();
	MenuHighlightY = -1.f;
}

void ADodgeHUD::ReturnToTitleMenu()
{
	CloseAllScreens();
	OpenScreen(EDodgeScreen::Title);
}

void ADodgeHUD::ShowcaseSetName(const FString& Name)
{
	NameBuffer = Name.Left(UDodgeProfileSubsystem::MaxNameLength).ToUpper();
	KeyRow = 1;
	KeyCol = 4;
}

void ADodgeHUD::ShowcaseAttract(bool bOn)
{
	if (bOn)
	{
		bAttract = true;
		TitleOpenTime = UINow();
	}
	else if (bAttract)
	{
		bAttract = false;
		AttractEndTime = UINow();
		ScreenOpenTime = UINow() + 0.2;
		MenuHighlightY = -1.f;
	}
}

void ADodgeHUD::ShowcaseSkipResults(float Seconds)
{
	ResultsOpenTime -= Seconds;
}

void ADodgeHUD::PlayUISound(bool bConfirm)
{
	if (bConfirm)
	{
		ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Style, 0.35f, 1.5f);
	}
	else
	{
		ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::FocusOut, 0.18f, 2.2f);
	}
}

void ADodgeHUD::HandleMenuInput(const FDodgeMenuInput& Input)
{
	ADodgeGameMode* GameMode = GetDodgeGameMode();
	ADodgePlayerController* Controller = GetDodgeController();
	UDodgeProfileSubsystem* Profiles = GameMode ? GameMode->GetProfiles() : nullptr;
	auto Step = [this](int32& Index, int32 Count, int32 Delta)
	{
		Index = (Index + Delta + Count) % Count;
		PlayUISound(false);
	};
	// The practice pages (DodgeHUDPractice.cpp).
	if (HandlePracticeInput(Input))
	{
		return;
	}

	switch (GetScreen())
	{
	case EDodgeScreen::Title:
	{
		if (bAttract)
		{
			// Press any button: the logo glides up and the menu comes in.
			if (Input.bConfirm || Input.bStart || Input.bBack || Input.bAlt1 || Input.bAlt2 || Input.bUp || Input.bDown || Input.bLeft || Input.bRight)
			{
				ShowcaseAttract(false);
				PlayUISound(true);
			}
			break;
		}
		const int32 Count = UE_ARRAY_COUNT(TitleItems);
		if (Input.bUp) { Step(TitleIndex, Count, -1); }
		if (Input.bDown) { Step(TitleIndex, Count, 1); }
		// On PLAY, left and right pick the level (up to one past the highest cleared).
		if (GameMode && TitleIndex == 0 && (Input.bLeft || Input.bRight))
		{
			const int32 Highest = GameMode->GetHighestPlayableLevel();
			if (TitleLevel <= 0)
			{
				TitleLevel = GameMode->GetLevelNumber();
			}
			if (Highest > 1)
			{
				TitleLevel = FMath::Clamp(TitleLevel + (Input.bRight ? 1 : -1), 1, Highest);
				PlayUISound(false);
			}
		}
		if (Input.bStart) { ActivateTitleItem(0); }
		else if (Input.bConfirm) { ActivateTitleItem(TitleIndex); }
		break;
	}
	case EDodgeScreen::HeroSelect: HandleHeroSelectInput(Input); break;
	case EDodgeScreen::Pause:
	{
		const int32 Count = UE_ARRAY_COUNT(PauseItems);
		if (Input.bUp) { Step(PauseIndex, Count, -1); }
		if (Input.bDown) { Step(PauseIndex, Count, 1); }
		if (Input.bStart || Input.bBack) { ActivatePauseItem(0); }
		else if (Input.bConfirm) { ActivatePauseItem(PauseIndex); }
		break;
	}
	case EDodgeScreen::Controls:
		if (Input.bAlt1 || Input.bLeft || Input.bRight)
		{
			const bool bPadNow = ControlsDevice < 0 ? UsePadPrompts() : ControlsDevice == 1;
			ControlsDevice = bPadNow ? 0 : 1;
			PlayUISound(false);
		}
		if (Input.bBack || Input.bConfirm || Input.bStart) { CloseScreen(); PlayUISound(false); }
		break;
	case EDodgeScreen::Leaderboard:
		if (Input.bBack || Input.bConfirm || Input.bStart) { CloseScreen(); PlayUISound(false); }
		break;
	case EDodgeScreen::Profile:
	{
		const int32 Count = Profiles ? Profiles->GetActiveProfile().Badges.Num() : 0;
		constexpr int32 Columns = 6;
		if (Count > 0)
		{
			if (Input.bLeft) { BadgeIndex = FMath::Max(0, BadgeIndex - 1); PlayUISound(false); }
			if (Input.bRight) { BadgeIndex = FMath::Min(Count - 1, BadgeIndex + 1); PlayUISound(false); }
			if (Input.bUp && BadgeIndex >= Columns) { BadgeIndex -= Columns; PlayUISound(false); }
			if (Input.bDown && BadgeIndex + Columns < Count) { BadgeIndex += Columns; PlayUISound(false); }
		}
		if (Input.bAlt1) { OpenScreen(EDodgeScreen::ProfileSelect); PlayUISound(true); }
		else if (Input.bAlt2 && Profiles)
		{
			bNameIsRename = true;
			NameBuffer = Profiles->GetActiveProfile().Name;
			OpenScreen(EDodgeScreen::NameEntry);
			PlayUISound(true);
		}
		else if (Input.bBack || Input.bStart) { CloseScreen(); PlayUISound(false); }
		break;
	}
	case EDodgeScreen::ProfileSelect:
	{
		if (!Profiles)
		{
			if (Input.bBack) { CloseScreen(); }
			break;
		}
		const int32 ProfileCount = Profiles->GetProfiles().Num();
		const int32 Slots = ProfileCount + (ProfileCount < UDodgeProfileSubsystem::MaxProfiles ? 1 : 0);
		if (Input.bLeft || Input.bUp) { Step(SelectIndex, Slots, -1); DeleteArmedTime = -100.0; }
		if (Input.bRight || Input.bDown) { Step(SelectIndex, Slots, 1); DeleteArmedTime = -100.0; }
		if (Input.bConfirm)
		{
			if (SelectIndex >= ProfileCount)
			{
				bNameIsRename = false;
				NameBuffer.Reset();
				OpenScreen(EDodgeScreen::NameEntry);
			}
			else
			{
				Profiles->SelectProfile(SelectIndex);
				CloseScreen();
			}
			PlayUISound(true);
		}
		else if (Input.bAlt2 && SelectIndex < ProfileCount)
		{
			// Deleting takes a second press, so it can't happen by accident.
			if (UINow() - DeleteArmedTime < 2.5)
			{
				Profiles->DeleteProfile(SelectIndex);
				SelectIndex = FMath::Clamp(SelectIndex, 0, Profiles->GetProfiles().Num() - 1);
				DeleteArmedTime = -100.0;
				PlayUISound(true);
			}
			else
			{
				DeleteArmedTime = UINow();
				PlayUISound(false);
			}
		}
		else if (Input.bBack) { CloseScreen(); PlayUISound(false); }
		break;
	}
	case EDodgeScreen::NameEntry:
		HandleNameEntry(Input);
		break;
	case EDodgeScreen::Settings:
		HandleSettingsInput(Input);
		break;
	case EDodgeScreen::Results:
	{
		const int32 Count = GetResultsItems(GameMode).Num();
		const bool bAnimating = UINow() - ResultsOpenTime < 6.2;
		if (Input.bLeft || Input.bUp) { Step(ResultsIndex, Count, -1); }
		if (Input.bRight || Input.bDown) { Step(ResultsIndex, Count, 1); }
		if (Input.bStart) { ActivateResultsItem(GetResultsItems(GameMode).IndexOfByKey(FString(TEXT("RETRY")))); }
		else if (Input.bConfirm)
		{
			if (bAnimating && ResultsIndex == 0 && UINow() - ResultsOpenTime > 0.4)
			{
				ResultsOpenTime = UINow() - 10.0; // First press shows everything at once.
				PlayUISound(false);
			}
			else
			{
				ActivateResultsItem(ResultsIndex);
			}
		}
		break;
	}
	default:
		break;
	}
}

void ADodgeHUD::StartFromTitle()
{
	ADodgeGameMode* GameMode = GetDodgeGameMode();
	CloseAllScreens();
	if (GameMode)
	{
		// Another level than the one loaded: load it, straight into the round.
		const int32 Level = TitleLevel > 0 ? FMath::Clamp(TitleLevel, 1, GameMode->GetHighestPlayableLevel()) : GameMode->GetLevelNumber();
		if (Level != GameMode->GetLevelNumber())
		{
			ADodgeGameMode::RequestRoundOnLoad();
			GameMode->StartLevel(Level);
		}
		else
		{
			GameMode->BeginRound();
		}
	}
}

void ADodgeHUD::ActivateTitleItem(int32 Index)
{
	ADodgeGameMode* GameMode = GetDodgeGameMode();
	ADodgePlayerController* Controller = GetDodgeController();
	PlayUISound(true);
	switch (Index)
	{
	case 0: OpenScreen(EDodgeScreen::HeroSelect); break; // PLAY: pick the hero first (25 Dec 2026), then StartFromTitle.
	case 1: OpenScreen(EDodgeScreen::PracticeSetup); break; // Practice: pick the level, the threats and the aids first.
	case 2: OpenScreen(EDodgeScreen::Profile); break;
	case 3: OpenScreen(EDodgeScreen::Leaderboard); break;
	case 4: OpenScreen(EDodgeScreen::Controls); break;
	case 5: OpenScreen(EDodgeScreen::Settings); break;
	case 6: if (Controller) { Controller->QuitGame(); } break;
	default: break;
	}
}

void ADodgeHUD::ActivatePauseItem(int32 Index)
{
	ADodgePlayerController* Controller = GetDodgeController();
	PlayUISound(true);
	switch (Index)
	{
	case 0: CloseAllScreens(); if (Controller) { Controller->ResumeGame(); } break;
	case 1: if (Controller) { Controller->RestartFromMenu(); } break;
	case 2: OpenScreen(EDodgeScreen::Settings); break;
	case 3: OpenScreen(EDodgeScreen::Controls); break;
	case 4: OpenScreen(EDodgeScreen::Profile); break;
	case 5: OpenScreen(EDodgeScreen::Leaderboard); break;
	case 6: if (Controller) { Controller->QuitToTitle(); } break;
	case 7: if (Controller) { Controller->QuitGame(); } break;
	default: break;
	}
}

TArray<FString> ADodgeHUD::GetResultsItems(const ADodgeGameMode* GameMode) const
{
	TArray<FString> Items;
	if (GameMode && GameMode->IsLevelCleared() && GameMode->HasNextLevel())
	{
		Items.Add(NextLevelItem);
	}
	for (const TCHAR* Item : ResultsItems)
	{
		Items.Add(Item);
	}
	return Items;
}

void ADodgeHUD::ActivateResultsItem(int32 Index)
{
	ADodgeGameMode* GameMode = GetDodgeGameMode();
	ADodgePlayerController* Controller = GetDodgeController();
	const TArray<FString> Items = GetResultsItems(GameMode);
	if (!Items.IsValidIndex(Index))
	{
		return;
	}
	PlayUISound(true);
	const FString& Item = Items[Index];
	if (Item == NextLevelItem)
	{
		// Straight into the next level's first round.
		if (GameMode)
		{
			ADodgeGameMode::RequestRoundOnLoad();
			GameMode->StartLevel(GameMode->GetLevelNumber() + 1);
		}
	}
	else if (Item == TEXT("RETRY")) { if (Controller) { Controller->RestartFromMenu(); } }
	else if (Item == TEXT("LEADERBOARD")) { OpenScreen(EDodgeScreen::Leaderboard); }
	else if (Item == TEXT("PROFILE")) { OpenScreen(EDodgeScreen::Profile); }
	else if (Item == TEXT("TITLE")) { if (Controller) { Controller->QuitToTitle(); } }
}

void ADodgeHUD::HandleNameEntry(const FDodgeMenuInput& Input)
{
	const int32 MaxLength = UDodgeProfileSubsystem::MaxNameLength;
	if (Input.bUp) { KeyRow = (KeyRow + KeyRowCount - 1) % KeyRowCount; KeyCol = FMath::Min(KeyCol, KeyRowLength(KeyRow) - 1); PlayUISound(false); }
	if (Input.bDown) { KeyRow = (KeyRow + 1) % KeyRowCount; KeyCol = FMath::Min(KeyCol, KeyRowLength(KeyRow) - 1); PlayUISound(false); }
	if (Input.bLeft) { KeyCol = (KeyCol + KeyRowLength(KeyRow) - 1) % KeyRowLength(KeyRow); PlayUISound(false); }
	if (Input.bRight) { KeyCol = (KeyCol + 1) % KeyRowLength(KeyRow); PlayUISound(false); }

	auto Type = [this, MaxLength](TCHAR Char)
	{
		if (NameBuffer.Len() < MaxLength && !(Char == TEXT(' ') && (NameBuffer.IsEmpty() || NameBuffer.EndsWith(TEXT(" ")))))
		{
			NameBuffer.AppendChar(FChar::ToUpper(Char));
		}
	};
	if (Input.Typed != 0) { Type(Input.Typed); }
	if (Input.bAlt2 && NameBuffer.Len() > 0) { NameBuffer.LeftChopInline(1); PlayUISound(false); }
	if (Input.bAlt1) { Type(TEXT(' ')); }
	if (Input.bConfirm)
	{
		const FString Key = KeyAt(KeyRow, KeyCol);
		if (Key == TEXT("DONE")) { ConfirmName(); return; }
		if (Key == TEXT("DEL")) { if (NameBuffer.Len() > 0) { NameBuffer.LeftChopInline(1); } }
		else if (Key == TEXT("SPACE")) { Type(TEXT(' ')); }
		else { Type(Key[0]); }
		PlayUISound(false);
	}
	if (Input.bStart) { ConfirmName(); return; }
	if (Input.bBack) { CloseScreen(); PlayUISound(false); }
}

void ADodgeHUD::ConfirmName()
{
	ADodgeGameMode* GameMode = GetDodgeGameMode();
	UDodgeProfileSubsystem* Profiles = GameMode ? GameMode->GetProfiles() : nullptr;
	FString Name = NameBuffer.TrimStartAndEnd();
	if (Name.IsEmpty())
	{
		Name = TEXT("PLAYER");
	}
	PlayUISound(true);
	if (Profiles)
	{
		if (bNameIsRename)
		{
			Profiles->RenameProfile(Name);
		}
		else
		{
			Profiles->CreateProfile(Name);
		}
	}
	CloseScreen();
	// A new profile is chosen at once: leave the profile list too.
	if (!bNameIsRename && GetScreen() == EDodgeScreen::ProfileSelect)
	{
		CloseScreen();
	}
}

// ---- Shared pieces -------------------------------------------------------------------------------

void ADodgeHUD::DrawBackdrop(FDodgeCanvas& C, float Amount, bool bLeftWeighted)
{
	// The scene behind stays visible but quiet: a dark wash, deeper at the edges, deepest behind the text.
	C.Rect(0.f, 0.f, C.W, C.H, WithAlpha(Ink, 0.4f * Amount));
	C.Vignette(WithAlpha(Ink, 0.6f * Amount), 420.f * C.S);
	if (bLeftWeighted)
	{
		C.RectH(0.f, 0.f, C.W * 0.7f, C.H, WithAlpha(Ink, 0.82f * Amount), WithAlpha(Ink, 0.f));
	}
	else
	{
		C.Rect(0.f, 0.f, C.W, C.H, WithAlpha(Ink, 0.3f * Amount));
	}
	// A warm glow low in the frame, like lantern light, keeps it from going flat grey.
	C.Glow(FVector2D(C.W * 0.3f, C.H * 1.05f), C.W * 0.6f, C.H * 0.45f, WithAlpha(InkWarm, 0.5f * Amount));
}

void ADodgeHUD::DrawHeading(FDodgeCanvas& C, const FString& Label, const FString& Title, float X, float Y, float Appear)
{
	const float S = C.S;
	const float Slide = (1.f - Appear) * -40.f * S;
	C.Opacity = Appear;
	C.Text(Label, EFont::Heading, 20.f * S, X + Slide, Y, Gold, EAlign::Left, 6.f * S);
	const FVector2D Size = C.Text(Title, EFont::Display, 80.f * S, X + Slide - 4.f * S, Y + 22.f * S, Paper, EAlign::Left, 3.f * S);
	// A vermilion brush stroke under the title.
	const float StrokeW = FMath::Min(Size.X + 60.f * S, 700.f * S) * EaseOutCubic(Appear);
	C.Slant(X - 18.f * S, Y + 22.f * S + Size.Y * 0.84f, StrokeW, 9.f * S, 7.f * S, Vermilion, WithAlpha(Vermilion, 0.f));
	C.Opacity = 1.f;
}

float ADodgeHUD::DrawMenuList(FDodgeCanvas& C, const TArray<FString>& Items, int32 Selected, float X, float Y, float Appear)
{
	const float S = C.S;
	const float RowH = 62.f * S;
	const float Px = 38.f * S;
	const float Age = static_cast<float>(UINow() - ScreenOpenTime);
	if (MenuFocusRow != Selected)
	{
		MenuFocusRow = Selected;
		MenuFocusTime = UINow();
	}
	const float FocusAge = static_cast<float>(UINow() - MenuFocusTime);
	const float Flash = 1.f - EaseOutCubic(FocusAge / 0.35f);

	// The highlight glides to the selected row; it flashes warm as it arrives, and the selected item steps right.
	const float TargetY = Y + Selected * RowH;
	MenuHighlightY = MenuHighlightY < 0.f ? TargetY : FMath::FInterpTo(MenuHighlightY, TargetY, UIDelta, 18.f);
	const float Pulse = 0.88f + 0.12f * FMath::Sin(static_cast<float>(UINow()) * 3.f);
	const float SelectedW = Items.IsValidIndex(Selected) ? C.Measure(Items[Selected], EFont::Heading, Px, 3.f * S).X : 300.f * S;
	const float BarW = FMath::Max(SelectedW + 200.f * S, 420.f * S);
	C.Opacity = Appear;
	C.Slant(X - 36.f * S, MenuHighlightY + 6.f * S, BarW, RowH - 12.f * S, 12.f * S, WithAlpha(Mix(Vermilion, Gold, 0.4f * Flash), 0.9f * Pulse),
		WithAlpha(Vermilion, 0.f));
	C.Rect(X - 36.f * S, MenuHighlightY + 6.f * S, 3.f * S, RowH - 12.f * S, Gold);
	// A thin gold line under the selected item, drawn in from the left.
	C.RectH(X, MenuHighlightY + RowH - 9.f * S, (SelectedW + 30.f * S) * EaseOutCubic(FocusAge / 0.3f), 2.f * S, WithAlpha(Gold, 0.9f), WithAlpha(Gold, 0.f));
	const float DiamondPop = 1.f + 0.5f * Flash;
	C.Diamond(FVector2D(X - 58.f * S, MenuHighlightY + RowH * 0.5f), 7.f * S * DiamondPop, 9.f * S * DiamondPop, Gold);
	C.Opacity = 1.f;

	for (int32 Index = 0; Index < Items.Num(); ++Index)
	{
		AddMouseHit(X - 70.f * S, Y + Index * RowH, FMath::Max(C.Measure(Items[Index], EFont::Heading, Px, 3.f * S).X + 200.f * S, 420.f * S), RowH, Index);
		const float In = EaseOutCubic((Age - 0.05f - Index * 0.045f) / 0.3f) * Appear;
		const bool bSelected = Index == Selected;
		const float RowY = Y + Index * RowH + (RowH - Px * 1.2f) * 0.5f;
		const float Step = bSelected ? 12.f * S * EaseOutBack(FocusAge / 0.28f, 2.2f) : 0.f;
		C.Text(Items[Index], EFont::Heading, Px, X + (1.f - In) * -30.f * S + Step, RowY,
			WithAlpha(bSelected ? Paper : PaperDim, (bSelected ? 1.f : 0.7f) * In), EAlign::Left, 3.f * S, 1.f, bSelected ? 1.f : 0.6f);
	}
	return Y + Items.Num() * RowH;
}

void ADodgeHUD::DrawPrompts(FDodgeCanvas& C, const FString& Prompts)
{
	const float S = C.S;
	const float Y = C.H - Margin * S - 26.f * S;
	C.RectH(C.W * 0.45f, Y - 14.f * S, C.W * 0.55f, 1.f * S, WithAlpha(Gold, 0.f), WithAlpha(Gold, 0.5f));
	C.Text(Prompts, EFont::Heading, 20.f * S, C.W - Margin * S, Y, WithAlpha(Paper, 0.9f), EAlign::Right, 2.f * S);
}

void ADodgeHUD::DrawLevelEmblem(FDodgeCanvas& C, const FVector2D& Centre, float Radius, int32 Level, float Alpha)
{
	C.Glow(Centre, Radius * 1.8f, Radius * 1.8f, WithAlpha(Gold, 0.18f * Alpha));
	C.Hexagon(Centre, Radius, WithAlpha(InkWarm, 0.95f * Alpha));
	C.HexagonOutline(Centre, Radius, FMath::Max(2.f, Radius * 0.07f), WithAlpha(Gold, Alpha));
	C.HexagonOutline(Centre, Radius * 0.82f, 1.f * C.S, WithAlpha(Gold, 0.35f * Alpha));
	const float Px = Radius * (Level >= 10 ? 0.78f : 0.95f);
	C.Text(TEXT("LV"), EFont::Heading, Radius * 0.26f, Centre.X, Centre.Y - Radius * 0.62f, WithAlpha(Gold, Alpha), EAlign::Center, 1.f * C.S, 1.f, 0.f);
	C.Text(FString::FromInt(Level), EFont::Display, Px, Centre.X, Centre.Y - Px * 0.55f, WithAlpha(Paper, Alpha), EAlign::Center);
}

void ADodgeHUD::DrawProfileCard(FDodgeCanvas& C, float X, float Y, float CardW, float Appear)
{
	const ADodgeGameMode* GameMode = GetDodgeGameMode();
	const UDodgeProfileSubsystem* Profiles = GameMode ? GameMode->GetProfiles() : nullptr;
	if (!Profiles)
	{
		return;
	}
	const FDodgePlayerProfile& Profile = Profiles->GetActiveProfile();
	const float S = C.S;
	const float CardH = 136.f * S;
	C.Opacity = Appear;
	X += (1.f - Appear) * 40.f * S;
	C.SoftRect(X, Y, CardW, CardH, WithAlpha(Ink, 0.62f), 22.f * S);
	C.RectH(X, Y, CardW, 1.f * S, WithAlpha(Gold, 0.f), WithAlpha(Gold, 0.35f));
	C.RectH(X, Y + CardH - 2.f * S, CardW, 2.f * S, WithAlpha(Gold, 0.85f), WithAlpha(Gold, 0.15f));
	DrawLevelEmblem(C, FVector2D(X + 62.f * S, Y + CardH * 0.5f), 44.f * S, Profile.Level, 1.f);
	const float TX = X + 126.f * S;
	C.Text(Profile.Name, EFont::Heading, 32.f * S, TX, Y + 12.f * S, Paper, EAlign::Left, 2.f * S);
	C.Text(Profile.RankTitle, EFont::Heading, 17.f * S, TX, Y + 54.f * S, Gold, EAlign::Left, 4.f * S);
	const float BarW = CardW - (TX - X) - 24.f * S;
	const float Fill = FMath::Max(BarW * Profile.GetLevelProgress(), 7.f * S);
	C.RoundRect(TX, Y + 86.f * S, BarW, 7.f * S, 3.5f * S, WithAlpha(Paper, 0.15f));
	C.RoundRect(TX, Y + 86.f * S, Fill, 7.f * S, 3.5f * S, GoldDeep);
	C.RectH(TX + 3.f * S, Y + 86.f * S, FMath::Max(Fill - 6.f * S, 0.f), 4.f * S, WithAlpha(Gold, 0.6f), Gold);
	// A slow glint travelling along the filled part.
	const float Glint = FMath::Fmod(static_cast<float>(UINow()) * 0.35f, 1.f);
	C.Glow(FVector2D(TX + Fill * Glint, Y + 89.5f * S), 22.f * S, 6.f * S, WithAlpha(Paper, 0.35f * FMath::Sin(Glint * PI)));
	C.Text(Profile.XPToNextLevel > 0 ? FString::Printf(TEXT("%s / %s XP"), *Thousands(Profile.XP), *Thousands(Profile.XPToNextLevel)) : FString(TEXT("MAX LEVEL")),
		EFont::Medium, 15.f * S, TX, Y + 100.f * S, WithAlpha(PaperDim, 0.95f));
	if (Profile.BestScore > 0)
	{
		C.Text(FString::Printf(TEXT("BEST  %s"), *Thousands(Profile.BestScore)), EFont::Heading, 15.f * S, X + CardW - 22.f * S, Y + 100.f * S,
			WithAlpha(Paper, 0.85f), EAlign::Right, 2.f * S);
	}
	C.Opacity = 1.f;
}

void ADodgeHUD::DrawGradeStamp(FDodgeCanvas& C, const FString& Grade, const FVector2D& Centre, float Size, float Age)
{
	if (Age < 0.f || Grade.IsEmpty())
	{
		return;
	}
	const float S = C.S;
	// It slams down from big, shakes on impact and leaves a ring.
	const float Fall = Saturate(Age / 0.24f);
	const float Scale = FMath::Lerp(2.6f, 1.f, EaseInCubic(Fall));
	const float Impact = Age - 0.24f;
	const float Shake = Impact > 0.f ? 9.f * S * FMath::Exp(-Impact * 14.f) * FMath::Sin(Impact * 70.f) : 0.f;
	const FVector2D At = Centre + FVector2D(Shake, -Shake * 0.5f);
	const bool bS = Grade == TEXT("S");
	const FLinearColor Ink2 = bS ? Gold : Vermilion;
	const float Half = Size * 0.5f * Scale;
	const float Alpha = Fall;

	if (Impact > 0.f && Impact < 0.7f)
	{
		const float T = Impact / 0.7f;
		C.Arc(Centre, Size * (0.65f + 0.8f * EaseOutCubic(T)), 6.f * S * (1.f - T) + 0.5f, WithAlpha(Ink2, 0.8f * (1.f - T)));
	}
	C.Glow(At, Size * 1.3f, Size * 1.3f, WithAlpha(Ink2, (bS ? 0.45f : 0.3f) * Alpha));
	// A hanko seal, turned a few degrees: solid colour, a paper border inset, the letter.
	const float Turn = FMath::DegreesToRadians(-6.f);
	auto Corner = [&](float CX, float CY, float R) { return At + FVector2D(CX * FMath::Cos(Turn) - CY * FMath::Sin(Turn), CX * FMath::Sin(Turn) + CY * FMath::Cos(Turn)) * R; };
	const FLinearColor Face = WithAlpha(Ink2, 0.95f * Alpha);
	C.Quad(Corner(-1.f, -1.f, Half), Corner(1.f, -1.f, Half), Corner(1.f, 1.f, Half), Corner(-1.f, 1.f, Half), Face, Face, Face, Face);
	const FLinearColor Border = WithAlpha(bS ? Ink : Paper, 0.85f * Alpha);
	const float In = Half * 0.86f;
	C.Line(Corner(-1.f, -1.f, In), Corner(1.f, -1.f, In), 4.f * S * Scale, Border);
	C.Line(Corner(1.f, -1.f, In), Corner(1.f, 1.f, In), 4.f * S * Scale, Border);
	C.Line(Corner(1.f, 1.f, In), Corner(-1.f, 1.f, In), 4.f * S * Scale, Border);
	C.Line(Corner(-1.f, 1.f, In), Corner(-1.f, -1.f, In), 4.f * S * Scale, Border);
	const float Px = Size * 0.78f;
	C.Text(Grade, EFont::Display, Px, At.X, At.Y - Px * 0.6f * Scale, WithAlpha(bS ? Ink : Paper, Alpha), EAlign::Center, 0.f, Scale, 0.f);
}

// ---- Dispatch ------------------------------------------------------------------------------------

void ADodgeHUD::DrawMenus(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad)
{
	// The draw functions below add where their items are, for the mouse (see HandleMouseMove).
	MouseHits.Reset();
	MouseHitScreen = GetScreen();
	switch (GetScreen())
	{
	case EDodgeScreen::Title: DrawTitle(C, GameMode, bGamepad); break;
	case EDodgeScreen::Pause: DrawPause(C, GameMode, bGamepad); break;
	case EDodgeScreen::Controls: DrawControls(C, ControlsDevice < 0 ? bGamepad : ControlsDevice == 1); break;
	case EDodgeScreen::Profile: DrawProfile(C, GameMode, bGamepad); break;
	case EDodgeScreen::ProfileSelect: DrawProfileSelect(C, GameMode, bGamepad); break;
	case EDodgeScreen::NameEntry: DrawNameEntry(C, bGamepad); break;
	case EDodgeScreen::Leaderboard: DrawLeaderboard(C, GameMode, bGamepad); break;
	case EDodgeScreen::Results: DrawResults(C, GameMode, bGamepad); break;
	case EDodgeScreen::Settings: DrawSettings(C, GameMode, bGamepad); break;
	case EDodgeScreen::PracticeSetup: DrawPracticeSetup(C, GameMode, bGamepad); break;
	case EDodgeScreen::PracticePause: DrawPracticePause(C, GameMode, bGamepad); break;
	case EDodgeScreen::PracticePowers: DrawPracticePowers(C, GameMode, bGamepad); break;
	case EDodgeScreen::PracticeDrills: DrawPracticeDrills(C, GameMode, DrillsDevice < 0 ? bGamepad : DrillsDevice == 1); break;
	case EDodgeScreen::HeroSelect: DrawHeroSelect(C, GameMode, bGamepad); break;
	default: break;
	}
}

// ---- Title -------------------------------------------------------------------------------------

FVector2D ADodgeHUD::DrawLogo(FDodgeCanvas& C, float X, float Y, float Px, float Age, float Alpha)
{
	const float S = C.S;
	const float K = Px / 196.f; // Everything scales with the letters.
	const FString Word(TEXT("DODGE"));
	const float Tracking = 12.f * S * K;
	const FVector2D Size = C.Measure(Word, EFont::Display, Px, Tracking);
	const float Now = static_cast<float>(UINow());
	C.Opacity = Alpha;

	// A warm haze behind the word.
	C.Glow(FVector2D(X + Size.X * 0.5f, Y + Size.Y * 0.55f), Size.X * 0.75f, Size.Y * 0.8f, WithAlpha(Gold, 0.10f));

	// The brush swash through the letters' feet: one heavy stroke drawn in from the left, dry-brush streaks along
	// it, a few flecks of ink thrown off its end, and a gold hairline under it all.
	{
		const float Draw = EaseOutCubic((Age - 0.12f) / 0.55f);
		const float SX = X - 34.f * S * K;
		const float SY = Y + Size.Y * 0.64f;
		const float Full = Size.X + 96.f * S * K;
		C.Slant(SX, SY, Full * Draw, 36.f * S * K, 20.f * S * K, WithAlpha(Vermilion, 0.96f), WithAlpha(VermilionDeep, 0.f));
		struct FStreak { float DY, Height, Start, Length, Alpha; };
		const FStreak Streaks[] = {
			{ -7.f, 3.f, 0.02f, 0.92f, 0.75f }, { 35.f, 4.f, 0.05f, 0.70f, 0.6f }, { 41.f, 2.f, 0.12f, 0.48f, 0.5f },
			{ -12.f, 2.f, 0.3f, 0.55f, 0.45f }, { 30.f, 2.5f, 0.0f, 1.04f, 0.55f },
		};
		for (const FStreak& Streak : Streaks)
		{
			const float Len = Full * Streak.Length * Draw;
			C.Slant(SX + Full * Streak.Start + Streak.DY * 0.4f * S * K, SY + Streak.DY * S * K, Len, Streak.Height * S * K, 2.f * S * K,
				WithAlpha(Vermilion, Streak.Alpha), WithAlpha(Vermilion, 0.f));
		}
		if (Draw > 0.95f)
		{
			const float Fleck = EaseOutCubic((Age - 0.55f) / 0.3f);
			const FVector2D End(SX + Full * 0.93f, SY + 10.f * S * K);
			const FVector2D Flecks[] = { { 40.f, -14.f }, { 62.f, 6.f }, { 86.f, -4.f }, { 104.f, 14.f } };
			const float Radii[] = { 5.f, 3.5f, 2.5f, 1.8f };
			for (int32 Index = 0; Index < 4; ++Index)
			{
				C.Disc(End + Flecks[Index] * S * K * Fleck, Radii[Index] * S * K, WithAlpha(Vermilion, 0.85f * Fleck), 12);
			}
		}
		C.RectH(SX + 30.f * S * K, SY + 46.f * S * K, (Full - 30.f * S * K) * Draw, 1.5f * S, WithAlpha(Gold, 0.75f), WithAlpha(Gold, 0.f));
	}

	// The letters: dropped in one after another, each in three layers (a deep shadow, a lacquer-red edge, the
	// paper face). Every few seconds a gold glint runs across them.
	const float ShinePeriod = 6.5f;
	const float ShineT = FMath::Fmod(FMath::Max(Age - 1.1f, 0.f), ShinePeriod) / 0.85f;
	float LX = X;
	for (int32 Index = 0; Index < Word.Len(); ++Index)
	{
		const FString Letter = Word.Mid(Index, 1);
		const float LetterW = C.Measure(Letter, EFont::Display, Px).X;
		const float Drop = EaseOutBack((Age - 0.04f - Index * 0.06f) / 0.42f, 1.6f);
		const float LetterAlpha = Saturate((Age - 0.04f - Index * 0.06f) / 0.2f);
		const float DY = (1.f - Drop) * -38.f * S * K;
		const float Centre = (LX - X + LetterW * 0.5f) / FMath::Max(Size.X, 1.f);
		const float Shine = Age > 1.1f && ShineT <= 1.f ? Saturate(1.f - FMath::Abs(ShineT * 1.5f - 0.25f - Centre) / 0.16f) : 0.f;
		C.Opacity = Alpha * LetterAlpha;
		C.Text(Letter, EFont::Display, Px, LX + 7.f * S * K, Y + DY + 10.f * S * K, WithAlpha(Ink, 0.55f), EAlign::Left, 0.f, 1.f, 0.f);
		C.Text(Letter, EFont::Display, Px, LX + 3.5f * S * K, Y + DY + 4.5f * S * K, VermilionDeep, EAlign::Left, 0.f, 1.f, 0.f);
		C.Text(Letter, EFont::Display, Px, LX, Y + DY, Mix(Paper, Hex(0xFF, 0xD7, 0x7A), 0.85f * Shine), EAlign::Left, 0.f, 1.f, 0.f);
		if (Shine > 0.05f)
		{
			// A four-point sparkle riding the glint, at the letter's top right.
			const FVector2D Spark(LX + LetterW * 0.82f, Y + DY + Size.Y * 0.26f);
			const float R = 20.f * S * K * Shine;
			C.Glow(Spark, R * 2.2f, R * 2.2f, WithAlpha(Hex(0xFF, 0xE2, 0x9A), 0.45f * Shine));
			C.Diamond(Spark, R * 0.16f, R, WithAlpha(Paper, Shine));
			C.Diamond(Spark, R, R * 0.16f, WithAlpha(Paper, Shine));
		}
		LX += LetterW + Tracking;
	}
	C.Opacity = 1.f;
	return Size;
}

void ADodgeHUD::DrawTitle(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad)
{
	if (DodgeAutopilot::HideTitle())
	{
		return; // The trailer's beauty shot (-DodgeAutopilot -DodgeTrailerCard -DodgeTrailerBeauty): the scene alone.
	}
	const bool bLogoOnly = DodgeAutopilot::IsLogoOnly();
	const float S = C.S;
	const double Now = UINow();
	const float Age = static_cast<float>(Now - ScreenOpenTime);
	const float LogoAge = static_cast<float>(Now - TitleOpenTime);
	// 0 while "press any button" is up, gliding to 1 as the menu takes over.
	const float MenuT = bAttract ? 0.f : (AttractEndTime < TitleOpenTime ? 1.f : EaseInOut(static_cast<float>(Now - AttractEndTime) / 0.6f));
	const float Appear = EaseOutCubic(Age / 0.5f) * MenuT;
	const float SceneIn = EaseOutCubic(LogoAge / 0.6f);

	// The scene behind: a soft frame all round while waiting, the left side darkened under the menu.
	C.Vignette(WithAlpha(Ink, 0.55f * SceneIn), 380.f * S);
	C.RectV(0.f, C.H * 0.62f, C.W, C.H * 0.38f, WithAlpha(Ink, 0.f), WithAlpha(Ink, 0.55f * SceneIn * (1.f - MenuT)));
	DrawBackdrop(C, 0.75f * Appear, true);

	const int32 Highest = GameMode ? GameMode->GetHighestPlayableLevel() : 1;
	const int32 LoadedLevel = GameMode ? GameMode->GetLevelNumber() : 1;
	const int32 Picked = FMath::Clamp(TitleLevel > 0 ? TitleLevel : LoadedLevel, 1, FMath::Max(Highest, 1));

	// The logo: big and centred while waiting, at the top left over the menu after.
	const float BigPx = 236.f * S;
	const float SmallPx = 184.f * S;
	const float LogoPx = FMath::Lerp(BigPx, SmallPx, MenuT);
	const FVector2D LogoSize = C.Measure(TEXT("DODGE"), EFont::Display, LogoPx, 12.f * S * LogoPx / (196.f * S));
	const float SealW = 60.f * S * LogoPx / (196.f * S);
	const float CentredX = (C.W - LogoSize.X - SealW - 40.f * S) * 0.5f;
	const float LogoX = FMath::Lerp(CentredX, PageLeft * S, MenuT);
	const float LogoY = FMath::Lerp(250.f * S, 128.f * S, MenuT);
	const FString Level = LevelLine(Picked, ADodgeGameMode::GetLevelTitle(Picked));
	C.Opacity = bLogoOnly ? 0.f : Saturate((LogoAge - 0.5f) / 0.4f);
	C.Text(Level, EFont::Heading, 21.f * S, LogoX + 4.f * S, LogoY - 14.f * S, Gold, EAlign::Left, 7.f * S);
	C.Opacity = 1.f;
	const FVector2D Logo = DrawLogo(C, LogoX, LogoY, LogoPx, LogoAge, 1.f);

	// A seal beside it: kaihi, "evasion". Stamped in after the letters land.
	{
		const float K = LogoPx / (196.f * S);
		const float Stamp = EaseOutBack((LogoAge - 0.5f) / 0.3f, 2.5f);
		if (Stamp > 0.f)
		{
			const FVector2D Seal(LogoX + Logo.X + 44.f * S * K, LogoY + 58.f * S * K);
			const float SK = K * (1.f + 0.6f * (1.f - Stamp));
			C.Opacity = Saturate(Stamp);
			C.RoundRect(Seal.X - 30.f * S * SK, Seal.Y - 8.f * S * SK, 60.f * S * SK, 118.f * S * SK, 6.f * S * SK, Vermilion);
			C.Text(TEXT("\u56DE"), EFont::Bold, 40.f * S * SK, Seal.X, Seal.Y - 2.f * S * SK, Paper, EAlign::Center, 0.f, 1.f, 0.f);
			C.Text(TEXT("\u907F"), EFont::Bold, 40.f * S * SK, Seal.X, Seal.Y + 50.f * S * SK, Paper, EAlign::Center, 0.f, 1.f, 0.f);
			C.Opacity = 1.f;
		}
	}

	if (bLogoOnly)
	{
		return; // The trailer's title card: the edit adds its own lines.
	}

	// The tagline, under the logo.
	const float TagIn = Saturate((LogoAge - 0.7f) / 0.5f);
	const float TagPx = FMath::Lerp(32.f, 28.f, MenuT) * S;
	const FString Tagline(TEXT("Ninjas are throwing. Don't be there."));
	const float TagX = FMath::Lerp(LogoX + (Logo.X - C.Measure(Tagline, EFont::Light, TagPx).X) * 0.5f, LogoX, MenuT);
	C.Text(Tagline, EFont::Light, TagPx, TagX, LogoY + Logo.Y + 8.f * S, WithAlpha(PaperDim, TagIn));

	// Waiting: PRESS ANY BUTTON, breathing, low in the frame.
	if (MenuT < 1.f)
	{
		const float Wait = (1.f - MenuT) * Saturate((LogoAge - 1.0f) / 0.5f);
		// The trailer's end card (-DodgeAutopilot -DodgeTrailerCard) says this instead, held steady.
		const bool bEndCard = DodgeAutopilot::IsEndCard();
		const float Breathe = bEndCard ? 1.f : 0.6f + 0.4f * FMath::Sin(static_cast<float>(Now) * 3.2f);
		const float PY = C.H * 0.80f;
		const FString Press = bEndCard ? TEXT("WORK IN PROGRESS  \u00B7  FEEDBACK WELCOME") : TEXT("PRESS ANY BUTTON");
		const FVector2D Size = C.Measure(Press, EFont::Heading, 30.f * S, 9.f * S);
		C.Opacity = Wait;
		C.Band(C.W * 0.5f, PY - 14.f * S, Size.X * 0.9f + 160.f * S, Size.Y + 28.f * S, WithAlpha(Ink, 0.55f), 0.55f);
		C.Text(Press, EFont::Heading, 30.f * S, C.W * 0.5f, PY, WithAlpha(Paper, Breathe), EAlign::Center, 9.f * S);
		C.Diamond(FVector2D(C.W * 0.5f - Size.X * 0.5f - 34.f * S, PY + Size.Y * 0.5f), 5.f * S, 7.f * S, WithAlpha(Gold, Breathe));
		C.Diamond(FVector2D(C.W * 0.5f + Size.X * 0.5f + 34.f * S, PY + Size.Y * 0.5f), 5.f * S, 7.f * S, WithAlpha(Gold, Breathe));
		C.Opacity = 1.f;
	}

	if (Appear > 0.f)
	{
		TArray<FString> Items;
		for (const TCHAR* Item : TitleItems)
		{
			Items.Add(Item);
		}
		const float MenuTop = LogoY + Logo.Y + 70.f * S;
		const float Bottom = DrawMenuList(C, Items, TitleIndex, PageLeft * S, MenuTop, Appear);
		FString Help = TitleHelp[TitleIndex];
		if (TitleIndex == 0)
		{
			Help = FString::Printf(TEXT("Survive every wave in %s."), *ADodgeGameMode::GetLevelTitle(Picked).ToLower());
		}
		C.Text(Help, EFont::Medium, 20.f * S, PageLeft * S, Bottom + 12.f * S, WithAlpha(PaperDim, Appear));

		// The level picker, on the PLAY row once a second level is open: < LEVEL 2 · THE FROZEN PASS >.
		if (Highest > 1)
		{
			const float X = PageLeft * S;
			const float RowH = 62.f * S;
			const float PlayW = C.Measure(Items[0], EFont::Heading, 38.f * S, 3.f * S).X;
			const float PX = X + PlayW + 64.f * S;
			const float PY = MenuTop + RowH * 0.5f;
			const bool bOnPlay = TitleIndex == 0;
			const FVector2D LabelSize = C.Measure(Level, EFont::Heading, 22.f * S, 4.f * S);
			const float Alpha = Appear * (bOnPlay ? 1.f : 0.5f);
			C.Opacity = Appear;
			C.SoftRect(PX - 18.f * S, PY - LabelSize.Y * 0.5f - 8.f * S, LabelSize.X + 96.f * S, LabelSize.Y + 16.f * S, WithAlpha(Ink, 0.55f), 10.f * S);
			C.Opacity = 1.f;
			AddMouseHit(PX - 18.f * S, PY - 30.f * S, 48.f * S, 60.f * S, 0, -1);
			AddMouseHit(PX + 30.f * S + LabelSize.X, PY - 30.f * S, 48.f * S, 60.f * S, 0, 1);
			Chevron(C, FVector2D(PX + 6.f * S, PY), 12.f * S, -1, WithAlpha(Picked > 1 ? Gold : PaperDim, Alpha * (Picked > 1 ? 1.f : 0.3f)));
			C.Text(Level, EFont::Heading, 22.f * S, PX + 30.f * S, PY - LabelSize.Y * 0.5f, WithAlpha(Paper, Alpha), EAlign::Left, 4.f * S);
			Chevron(C, FVector2D(PX + 54.f * S + LabelSize.X, PY), 12.f * S, 1,
				WithAlpha(Picked < Highest ? Gold : PaperDim, Alpha * (Picked < Highest ? 1.f : 0.3f)));
		}

		DrawProfileCard(C, C.W - Margin * S - 450.f * S, Margin * S, 450.f * S, EaseOutCubic((Age - 0.2f) / 0.5f) * MenuT);
		DrawPrompts(C, bGamepad ? TEXT("{X} SELECT") : TEXT("{K:ENTER} SELECT"));
	}

	// The credits the licences ask for, small and centred at the bottom.
	const FLinearColor Credit = WithAlpha(Paper, 0.42f * SceneIn);
	if (DodgeAutopilot::IsEndCard())
	{
		// The trailer's end card: one line, a little larger so it reads in a phone's feed (no cherry tree in level 2).
		const FString Line = GameMode && GameMode->GetLevelNumber() == 2
			? FString(TEXT("Quixel Megascans via Fab  \u00B7  Sounds: Sonniss GDC 2026 bundle, Kenney (CC0)"))
			: FString(TEXT("Cherry tree by Flynn's Garage (CC BY 4.0)  \u00B7  Quixel Megascans via Fab  \u00B7  Sounds: Sonniss GDC 2026 bundle, Kenney (CC0)"));
		C.Text(Line, EFont::Medium, 19.f * S, C.W * 0.5f, C.H - 58.f * S, WithAlpha(Paper, 0.72f * SceneIn), EAlign::Center);
		return;
	}
	C.Text(TEXT("Cherry tree by Flynn's Garage (CC BY 4.0) - Quixel Megascans via Fab"), EFont::Medium, 14.f * S, C.W * 0.5f, C.H - 54.f * S, Credit, EAlign::Center);
	C.Text(TEXT("Sounds: Sonniss GDC 2026 Game Audio Bundle - Kenney (CC0)"), EFont::Medium, 14.f * S, C.W * 0.5f, C.H - 34.f * S, Credit, EAlign::Center);
}

// ---- Pause -------------------------------------------------------------------------------------

void ADodgeHUD::DrawPause(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad)
{
	const float S = C.S;
	const float Age = static_cast<float>(UINow() - ScreenOpenTime);
	const float Appear = EaseOutCubic(Age / 0.3f);
	DrawBackdrop(C, Appear, true);
	// Fine horizontal streaks over the blur: frosted glass.
	for (int32 Line = 0; Line < 18; ++Line)
	{
		const float Y = C.H * (Line + 0.5f) / 18.f;
		C.Band(C.W * 0.5f, Y, C.W * 0.6f, 1.f * S, WithAlpha(Paper, 0.025f * Appear), 0.5f);
	}

	const float X = PageLeft * S;
	FString Where = GameMode ? LevelLine(GameMode->GetLevelNumber(), GameMode->GetLevelName()) : FString();
	if (GameMode && GameMode->GetPhase() == EDodgePhase::Wave)
	{
		Where = FString::Printf(TEXT("LEVEL %d  \u00B7  WAVE %d OF %d"), GameMode->GetLevelNumber(), GameMode->GetWaveIndex() + 1, GameMode->GetWaveCount());
	}
	DrawHeading(C, Where, TEXT("PAUSED"), X, 150.f * S, Appear);

	TArray<FString> Items;
	for (const TCHAR* Item : PauseItems)
	{
		Items.Add(Item);
	}
	DrawMenuList(C, Items, PauseIndex, X, 330.f * S, Appear);

	// This run, on the right: score, multiplier, time, lives.
	if (GameMode)
	{
		const UDodgeScoreKeeper* Score = GameMode->GetScoreKeeper();
		const ADodgeCharacter* Player = Cast<ADodgeCharacter>(GetOwningPawn());
		const float CardW = 440.f * S;
		const float CX = C.W - Margin * S - CardW + (1.f - Appear) * 50.f * S;
		const float CY = 330.f * S;
		C.Opacity = EaseOutCubic((Age - 0.1f) / 0.35f);
		C.SoftRect(CX, CY, CardW, 370.f * S, WithAlpha(Ink, 0.55f), 24.f * S);
		C.Text(TEXT("THIS RUN"), EFont::Heading, 18.f * S, CX + 30.f * S, CY + 24.f * S, Gold, EAlign::Left, 6.f * S);
		C.Rect(CX + 30.f * S, CY + 54.f * S, CardW - 60.f * S, 1.f * S, WithAlpha(Gold, 0.4f));
		C.Text(TEXT("SCORE"), EFont::Heading, 16.f * S, CX + 30.f * S, CY + 72.f * S, PaperDim, EAlign::Left, 3.f * S);
		C.Text(Thousands(Score ? Score->GetScore() : 0), EFont::Display, 64.f * S, CX + 26.f * S, CY + 90.f * S, Paper);
		const TPair<FString, FString> Rows[] = {
			{ TEXT("MULTIPLIER"), FString::Printf(TEXT("x%d"), Score ? Score->GetMultiplier() : 1) },
			{ TEXT("CHAIN"), FString::FromInt(Score ? Score->GetChain() : 0) },
			{ TEXT("TIME"), Clock(GameMode->GetSurvivalTime()) },
			{ TEXT("GRADE SO FAR"), Score ? Score->GetGrade() : FString(TEXT("-")) },
		};
		float RowY = CY + 186.f * S;
		for (const TPair<FString, FString>& Row : Rows)
		{
			C.Text(Row.Key, EFont::Heading, 18.f * S, CX + 30.f * S, RowY, PaperDim, EAlign::Left, 3.f * S);
			C.Text(Row.Value, EFont::Display, 26.f * S, CX + CardW - 30.f * S, RowY - 6.f * S, Paper, EAlign::Right);
			RowY += 42.f * S;
		}
		if (Player)
		{
			for (int32 Index = 0; Index < Player->GetMaxLives(); ++Index)
			{
				C.Heart(FVector2D(CX + CardW - 40.f * S - Index * 34.f * S, CY + 36.f * S), 24.f * S,
					(Player->GetMaxLives() - 1 - Index) < Player->GetLives() ? Vermilion : WithAlpha(PaperDim, 0.3f));
			}
		}
		C.Opacity = 1.f;
		DrawProfileCard(C, CX, CY + 400.f * S, CardW, EaseOutCubic((Age - 0.18f) / 0.35f));
	}
	DrawPrompts(C, bGamepad ? TEXT("{X} SELECT     {O} RESUME") : TEXT("{K:ENTER} SELECT     {K:ESC} RESUME"));
}

// ---- Controls ----------------------------------------------------------------------------------

void ADodgeHUD::DrawControls(FDodgeCanvas& C, bool bGamepad)
{
	const float S = C.S;
	const float Age = static_cast<float>(UINow() - ScreenOpenTime);
	const float Appear = EaseOutCubic(Age / 0.3f);
	DrawBackdrop(C, 1.f, false);
	const float X = PageLeft * S;
	DrawHeading(C, TEXT("EVERY MOVE"), TEXT("CONTROLS"), X, 70.f * S, Appear);

	// Which device: two tabs, top right.
	{
		const float TabY = 116.f * S;
		const float Right = C.W - PageLeft * S;
		const FVector2D Pad = C.Measure(TEXT("DUALSENSE"), EFont::Heading, 24.f * S, 4.f * S);
		C.Text(TEXT("DUALSENSE"), EFont::Heading, 24.f * S, Right, TabY, bGamepad ? Paper : WithAlpha(PaperDim, 0.6f), EAlign::Right, 4.f * S);
		const float KeyRight = Right - Pad.X - 40.f * S;
		const FVector2D Key = C.Measure(TEXT("KEYBOARD"), EFont::Heading, 24.f * S, 4.f * S);
		C.Text(TEXT("KEYBOARD"), EFont::Heading, 24.f * S, KeyRight, TabY, !bGamepad ? Paper : WithAlpha(PaperDim, 0.6f), EAlign::Right, 4.f * S);
		const float UnderX = bGamepad ? Right - Pad.X : KeyRight - Key.X;
		C.Rect(UnderX, TabY + Pad.Y + 4.f * S, bGamepad ? Pad.X : Key.X, 3.f * S, Vermilion);
		C.Text(bGamepad ? TEXT("{T} SWITCH") : TEXT("{K:TAB} SWITCH"), EFont::Heading, 15.f * S, Right, TabY + Pad.Y + 16.f * S, WithAlpha(PaperDim, 0.8f),
			EAlign::Right, 2.f * S);
	}

	// Two columns of cards on the left; the combos (eight of them since 23 Dec 2026) and the time and style buttons
	// fill the tall card on the right.
	struct FRow { const TCHAR* Pad; const TCHAR* Key; const TCHAR* Action; };
	struct FCard
	{
		const TCHAR* Title;
		TArray<FRow> Rows;
		int32 Column;
		int32 Row;
		int32 RowSpan;
		/** A second heading lower in the same card, with its own rows. */
		const TCHAR* SubTitle;
		TArray<FRow> SubRows;
	};
	static const TArray<FCard> Cards = {
		// Moving, jumping and the aerials share a card since 23 Dec 2026, to make room for the standing dodges.
		{ TEXT("MOVE & AERIALS"), {
			{ TEXT("{LS}  {DPAD}"), TEXT("{K:W}{K:A}{K:S}{K:D}"), TEXT("Move") },
			{ TEXT("{X}  (air: again)"), TEXT("{K:SPACE}  (air: again)"), TEXT("Jump; flip over the fuma") },
			{ TEXT("{T}  + direction"), TEXT("{K:F}  + direction"), TEXT("Somersault that way") },
			{ TEXT("{T}  alone"), TEXT("{K:F}  alone"), TEXT("Butterfly twist") },
			{ TEXT("flick {RS}"), TEXT("{K:I}{K:J}{K:K}{K:L}"), TEXT("Twist, backflip, aerial") } }, 0, 0, 1, nullptr, {} },
		{ TEXT("EVADE"), {
			{ TEXT("{O}"), TEXT("{K:Q}"), TEXT("Roll under blades") },
			{ TEXT("{S}  flick {LS} twice"), TEXT("{K:C}  or double-tap"), TEXT("Slide that way") },
			{ TEXT("{L1}"), TEXT("{K:Z}"), TEXT("Capoeira duck") },
			{ TEXT("{R1}"), TEXT("{K:E}"), TEXT("Cartwheel sideways") },
			{ TEXT("{L3}  + way"), TEXT("{K:X}  + direction"), TEXT("Slip; back: sway away") } }, 1, 0, 1, nullptr, {} },
		{ TEXT("COMBOS  -  PRESS TOGETHER"), {
			{ TEXT("{X}+{O}"), TEXT("{K:SPACE}+{K:Q}"), TEXT("Hurricane kick") },
			{ TEXT("{X}+{S}"), TEXT("{K:SPACE}+{K:C}"), TEXT("Crescent kick") },
			{ TEXT("{O}+{S}"), TEXT("{K:Q}+{K:C}"), TEXT("Butterfly kicks") },
			{ TEXT("{T}+{O}"), TEXT("{K:F}+{K:Q}"), TEXT("Backflip kick") },
			{ TEXT("{L1}+{R1}"), TEXT("{K:Z}+{K:E}"), TEXT("Jump back") },
			{ TEXT("{S}+{T}"), TEXT("{K:C}+{K:F}"), TEXT("Backflip uppercut") },
			{ TEXT("{X}+{T}"), TEXT("{K:SPACE}+{K:F}"), TEXT("Bicycle kick") },
			{ TEXT("{O}+{R1}"), TEXT("{K:Q}+{K:E}"), TEXT("Spinning back kick") } }, 2, 0, 2,
			TEXT("TIME & STYLE"), {
			{ TEXT("hold {R2}"), TEXT("hold {K:SHIFT}"), TEXT("Focus: slow the world") },
			{ TEXT("{R3}"), TEXT("{K:R}  {K:T}"), TEXT("Hero art; T: taunt") },
			{ TEXT("{PAD}"), TEXT("{K:G}"), TEXT("Thunder Clap (when held)") },
			{ TEXT("{OPT}"), TEXT("{K:ESC}  {K:P}"), TEXT("Pause") } } },
		// Hold L2 and the feet stay put: the stick dodges instead of walking (ADodgeCharacter::TryStandDodge).
		{ TEXT("STAND DODGE  -  FEET STILL"), {
			{ TEXT("hold {L2}"), TEXT("hold {K:ALT}  {K:V}"), TEXT("Plant: reads the blade") },
			{ TEXT("{L2} + {LS} side"), TEXT("{K:V} + {K:A}  {K:D}"), TEXT("Sway; hold: moonwalk") },
			{ TEXT("{L2} + {LS} back"), TEXT("{K:V} + {K:S}"), TEXT("Matrix lean back") },
			{ TEXT("{L2} + {LS} ahead"), TEXT("{K:V} + {K:W}"), TEXT("Bob and weave") },
			{ TEXT("{L2} + {X}"), TEXT("{K:V} + {K:SPACE}"), TEXT("Tuck hop the skimmer") } }, 0, 1, 1, nullptr, {} },
		{ TEXT("READ THE THROWS"), {}, 1, 1, 1, nullptr, {} },
	};

	const float GridLeft = PageLeft * S;
	const float Gap = 28.f * S;
	const float CardW = (C.W - 2.f * GridLeft - 2.f * Gap) / 3.f;
	const float CardH = 336.f * S;
	const float Top = 262.f * S;
	const float RowH = 52.f * S;
	for (int32 Index = 0; Index < Cards.Num(); ++Index)
	{
		const FCard& Card = Cards[Index];
		const float In = EaseOutCubic((Age - 0.06f * Index) / 0.35f);
		const float CX = GridLeft + Card.Column * (CardW + Gap);
		const float CY = Top + Card.Row * (CardH + Gap) + (1.f - In) * 30.f * S;
		const float Height = Card.RowSpan * CardH + (Card.RowSpan - 1) * Gap;
		C.Opacity = In;
		C.SoftRect(CX, CY, CardW, Height, WithAlpha(Ink, 0.62f), 14.f * S);
		C.Rect(CX, CY, 3.f * S, Height, WithAlpha(Vermilion, 0.9f));
		C.Text(Card.Title, EFont::Heading, 22.f * S, CX + 26.f * S, CY + 20.f * S, Gold, EAlign::Left, 4.f * S);
		C.Rect(CX + 26.f * S, CY + 52.f * S, CardW - 52.f * S, 1.f * S, WithAlpha(Gold, 0.35f));

		if (Card.Rows.IsEmpty())
		{
			// What each weapon wants from you, with its colour.
			struct FThreat { EDodgeProjectileType Type; const TCHAR* Name; const TCHAR* Answer; };
			const FThreat Threats[] = {
				{ EDodgeProjectileType::Shuriken, TEXT("Gold shuriken"), TEXT("slide under, or sway") },
				{ EDodgeProjectileType::Kunai, TEXT("Red kunai"), TEXT("roll under, or lean back") },
				{ EDodgeProjectileType::Skimmer, TEXT("Blue skimmer"), TEXT("jump or hop it") },
				{ EDodgeProjectileType::Fuma, TEXT("Orange fuma"), TEXT("flip over, or glide away") },
			};
			float RY = CY + 70.f * S;
			for (const FThreat& Threat : Threats)
			{
				C.Diamond(FVector2D(CX + 36.f * S, RY + 12.f * S), 7.f * S, 9.f * S, WeaponColor(Threat.Type));
				const FVector2D Name = C.Text(Threat.Name, EFont::Heading, 24.f * S, CX + 56.f * S, RY, Paper, EAlign::Left, 1.f * S);
				C.Text(Threat.Answer, EFont::Medium, 21.f * S, CX + 68.f * S + Name.X, RY + 2.f * S, PaperDim);
				RY += RowH;
			}
			C.Text(TEXT("Dodge close, mid-move, to build the multiplier."), EFont::Medium, 20.f * S, CX + 26.f * S, RY + 6.f * S, Gold);
			C.Opacity = 1.f;
			continue;
		}
		// The tall card packs its rows a little closer, to fit its second heading.
		const float LineH = Card.RowSpan > 1 ? 46.f * S : RowH;
		float RY = CY + 70.f * S;
		auto DrawRows = [&](const TArray<FRow>& Rows)
		{
			for (const FRow& Line : Rows)
			{
				C.Text(bGamepad ? Line.Pad : Line.Key, EFont::Heading, 24.f * S, CX + 26.f * S, RY, Paper, EAlign::Left, 0.f);
				C.Text(Line.Action, EFont::Medium, 22.f * S, CX + CardW * 0.46f, RY + 2.f * S, WithAlpha(Paper, 0.92f));
				RY += LineH;
			}
		};
		DrawRows(Card.Rows);
		if (Card.SubTitle)
		{
			RY += 10.f * S;
			C.Text(Card.SubTitle, EFont::Heading, 22.f * S, CX + 26.f * S, RY, Gold, EAlign::Left, 4.f * S);
			C.Rect(CX + 26.f * S, RY + 32.f * S, CardW - 52.f * S, 1.f * S, WithAlpha(Gold, 0.35f));
			RY += 50.f * S;
			DrawRows(Card.SubRows);
		}
		C.Opacity = 1.f;
	}
	DrawPrompts(C, bGamepad ? TEXT("{O} BACK") : TEXT("{K:ESC} BACK"));
}

// ---- Leaderboard -------------------------------------------------------------------------------

void ADodgeHUD::DrawLeaderboard(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad)
{
	const float S = C.S;
	const float Age = static_cast<float>(UINow() - ScreenOpenTime);
	const float Appear = EaseOutCubic(Age / 0.3f);
	DrawBackdrop(C, 1.f, false);
	DrawHeading(C, TEXT("LOCAL TOP 10"), TEXT("LEADERBOARD"), PageLeft * S, 70.f * S, Appear);

	const UDodgeProfileSubsystem* Profiles = GameMode ? GameMode->GetProfiles() : nullptr;
	const TArray<FDodgeLeaderboardEntry> Board = Profiles ? Profiles->GetLeaderboard() : TArray<FDodgeLeaderboardEntry>();
	const int32 Highlight = Profiles && Profiles->GetLastRoundRewards().bValid ? Profiles->GetLastRoundRewards().LeaderboardRank : 0;

	const float TableW = 1240.f * S;
	const float Left = (C.W - TableW) * 0.5f;
	const float Top = 300.f * S;
	// Column positions (left edges, except score which is right-aligned).
	const float ColRank = Left + 30.f * S;
	const float ColName = Left + 130.f * S;
	const float ColGrade = Left + 560.f * S;
	const float ColScore = Left + 900.f * S;
	const float ColLevel = Left + 960.f * S;
	const float ColDate = Left + TableW - 30.f * S;
	const FLinearColor Head = WithAlpha(PaperDim, 0.9f * Appear);
	C.Text(TEXT("RANK"), EFont::Heading, 16.f * S, ColRank, Top, Head, EAlign::Left, 4.f * S);
	C.Text(TEXT("PLAYER"), EFont::Heading, 16.f * S, ColName, Top, Head, EAlign::Left, 4.f * S);
	C.Text(TEXT("GRADE"), EFont::Heading, 16.f * S, ColGrade, Top, Head, EAlign::Left, 4.f * S);
	C.Text(TEXT("SCORE"), EFont::Heading, 16.f * S, ColScore, Top, Head, EAlign::Right, 4.f * S);
	C.Text(TEXT("LEVEL"), EFont::Heading, 16.f * S, ColLevel, Top, Head, EAlign::Left, 4.f * S);
	C.Text(TEXT("DATE"), EFont::Heading, 16.f * S, ColDate, Top, Head, EAlign::Right, 4.f * S);
	C.Rect(Left, Top + 30.f * S, TableW, 1.f * S, WithAlpha(Gold, 0.5f * Appear));

	if (Board.IsEmpty())
	{
		C.Text(TEXT("NO SCORES YET"), EFont::DisplayItalic, 48.f * S, C.W * 0.5f, Top + 150.f * S, WithAlpha(Paper, Appear), EAlign::Center, 3.f * S);
		C.Text(TEXT("Finish a run to carve your name here."), EFont::Light, 24.f * S, C.W * 0.5f, Top + 220.f * S, WithAlpha(PaperDim, Appear), EAlign::Center);
	}
	const float RowH = 56.f * S;
	const FLinearColor Medals[] = { Gold, FLinearColor(0.82f, 0.84f, 0.88f), FLinearColor(0.82f, 0.52f, 0.3f) };
	for (int32 Index = 0; Index < Board.Num() && Index < UDodgeProfileSubsystem::LeaderboardSize; ++Index)
	{
		const FDodgeLeaderboardEntry& Entry = Board[Index];
		const float In = EaseOutCubic((Age - 0.1f - Index * 0.05f) / 0.3f);
		const float Y = Top + 44.f * S + Index * RowH;
		const float Slide = (1.f - In) * 40.f * S;
		C.Opacity = In;
		const bool bMine = Index + 1 == Highlight;
		if (bMine)
		{
			C.Slant(Left - 20.f * S, Y, TableW + 40.f * S, RowH - 6.f * S, 10.f * S, WithAlpha(Vermilion, 0.75f), WithAlpha(Vermilion, 0.15f));
		}
		else
		{
			C.Rect(Left, Y, TableW, RowH - 6.f * S, WithAlpha(Ink, Index % 2 == 0 ? 0.45f : 0.28f));
		}
		const float TY = Y + 8.f * S;
		if (Index < 3)
		{
			C.Diamond(FVector2D(ColRank + 18.f * S + Slide, Y + (RowH - 6.f * S) * 0.5f), 16.f * S, 19.f * S, Medals[Index]);
			C.Text(FString::FromInt(Index + 1), EFont::Display, 22.f * S, ColRank + 18.f * S + Slide, TY + 2.f * S, Ink, EAlign::Center, 0.f, 1.f, 0.f);
		}
		else
		{
			C.Text(FString::FromInt(Index + 1), EFont::Display, 26.f * S, ColRank + 18.f * S + Slide, TY, PaperDim, EAlign::Center);
		}
		// Who played it: the hero's initial on a diamond of her colour (one board for all three).
		const FDodgeHeroInfo& EntryHero = DodgeHero::Get(DodgeHero::FromIndex(Entry.Hero));
		const FVector2D Tag(ColName + 14.f * S + Slide, Y + (RowH - 6.f * S) * 0.5f);
		C.Diamond(Tag, 14.f * S, 17.f * S, EntryHero.Color);
		C.Text(FString(EntryHero.Name).Left(1), EFont::Heading, 17.f * S, Tag.X, Tag.Y - 11.f * S, Ink, EAlign::Center);
		const float NameX = ColName + 40.f * S;
		C.Text(Entry.Name, EFont::Heading, 28.f * S, NameX + Slide, TY, Paper, EAlign::Left, 2.f * S);
		const float NameW = C.Measure(Entry.Name, EFont::Heading, 28.f * S, 2.f * S).X;
		C.Text(EntryHero.Name, EFont::Heading, 13.f * S, NameX + NameW + 14.f * S + Slide, TY + 12.f * S, WithAlpha(EntryHero.Color, 0.9f),
			EAlign::Left, 3.f * S);
		if (bMine)
		{
			const float HeroW = C.Measure(EntryHero.Name, EFont::Heading, 13.f * S, 3.f * S).X;
			C.Text(TEXT("NEW"), EFont::Heading, 15.f * S, NameX + NameW + HeroW + 30.f * S + Slide, TY + 9.f * S, Gold, EAlign::Left, 3.f * S);
		}
		C.Text(Entry.Grade.IsEmpty() ? FString(TEXT("-")) : Entry.Grade, EFont::DisplayItalic, 30.f * S, ColGrade + 20.f * S + Slide, TY - 2.f * S,
			GradeColor(Entry.Grade), EAlign::Center);
		if (Entry.Stars > 0)
		{
			for (int32 Star = 0; Star < 3; ++Star)
			{
				C.Star(FVector2D(ColGrade + 70.f * S + Star * 24.f * S + Slide, Y + (RowH - 6.f * S) * 0.5f), 10.f * S,
					Star < Entry.Stars ? Gold : WithAlpha(PaperDim, 0.25f));
			}
		}
		C.Text(Thousands(Entry.Score), EFont::Display, 30.f * S, ColScore + Slide, TY - 2.f * S, bMine ? Paper : Gold, EAlign::Right);
		C.Text(FString::Printf(TEXT("LV %d"), Entry.PlayerLevel), EFont::Heading, 20.f * S, ColLevel + Slide, TY + 4.f * S, PaperDim, EAlign::Left, 2.f * S);
		C.Text(ShortDate(Entry.Date), EFont::Heading, 20.f * S, ColDate + Slide, TY + 4.f * S, PaperDim, EAlign::Right, 2.f * S);
		C.Opacity = 1.f;
	}
	DrawPrompts(C, bGamepad ? TEXT("{O} BACK") : TEXT("{K:ESC} BACK"));
}

// ---- Profile -----------------------------------------------------------------------------------

void ADodgeHUD::DrawProfile(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad)
{
	const float S = C.S;
	const float Age = static_cast<float>(UINow() - ScreenOpenTime);
	const float Appear = EaseOutCubic(Age / 0.3f);
	DrawBackdrop(C, 1.f, false);
	const UDodgeProfileSubsystem* Profiles = GameMode ? GameMode->GetProfiles() : nullptr;
	if (!Profiles)
	{
		return;
	}
	const FDodgePlayerProfile& Profile = Profiles->GetActiveProfile();
	const float X = PageLeft * S;
	DrawHeading(C, TEXT("PLAYER PROFILE"), Profile.Name, X, 70.f * S, Appear);

	// Level, rank and XP.
	C.Opacity = Appear;
	const float BandY = 262.f * S;
	DrawLevelEmblem(C, FVector2D(X + 58.f * S, BandY + 52.f * S), 56.f * S, Profile.Level, 1.f);
	C.Text(Profile.RankTitle, EFont::DisplayItalic, 40.f * S, X + 140.f * S, BandY, Gold, EAlign::Left, 3.f * S);
	const float BarW = 520.f * S;
	C.RoundRect(X + 140.f * S, BandY + 60.f * S, BarW, 10.f * S, 5.f * S, WithAlpha(Paper, 0.14f));
	C.RoundRect(X + 140.f * S, BandY + 60.f * S, FMath::Max(BarW * Profile.GetLevelProgress(), 10.f * S), 10.f * S, 5.f * S, Gold);
	C.Text(Profile.XPToNextLevel > 0 ? FString::Printf(TEXT("%s / %s XP TO LEVEL %d"), *Thousands(Profile.XP), *Thousands(Profile.XPToNextLevel), Profile.Level + 1)
		: FString(TEXT("MAX LEVEL")), EFont::Heading, 16.f * S, X + 140.f * S, BandY + 78.f * S, PaperDim, EAlign::Left, 2.f * S);
	C.Opacity = 1.f;

	// Lifetime stats: two columns of label over number.
	const TPair<FString, FString> Stats[] = {
		{ TEXT("BEST SCORE"), Thousands(Profile.BestScore) },
		{ TEXT("BEST GRADE"), Profile.BestGrade.IsEmpty() ? FString(TEXT("-")) : Profile.BestGrade },
		{ TEXT("RUNS"), FString::FromInt(Profile.RoundsPlayed) },
		{ TEXT("LEVELS CLEARED"), FString::FromInt(Profile.RoundsCleared) },
		{ TEXT("DODGES"), Thousands(Profile.TotalDodges) },
		{ TEXT("PERFECT DODGES"), Thousands(Profile.TotalPerfectDodges) },
		{ TEXT("BEST CHAIN"), FString::FromInt(Profile.BestChain) },
		{ TEXT("BEST MULTIPLIER"), FString::Printf(TEXT("x%d"), Profile.BestMultiplier) },
		{ TEXT("RETURN TO SENDER"), Thousands(Profile.TotalKickBacks) },
		{ TEXT("POWER-UPS"), Thousands(Profile.TotalPowerUps) },
		{ TEXT("TOTAL SCORE"), Thousands(Profile.TotalScore) },
		{ TEXT("TIME PLAYED"), PlayTime(Profile.PlayTimeSeconds) },
	};
	// Three columns of four, leaving room under them for the perks.
	const float StatTop = 400.f * S;
	const float ColW = 300.f * S;
	for (int32 Index = 0; Index < static_cast<int32>(UE_ARRAY_COUNT(Stats)); ++Index)
	{
		const float In = EaseOutCubic((Age - 0.1f - Index * 0.03f) / 0.3f);
		const float SX = X + (Index % 3) * ColW;
		const float SY = StatTop + (Index / 3) * 80.f * S;
		C.Opacity = In;
		C.Rect(SX, SY + 4.f * S, 2.f * S, 60.f * S, WithAlpha(Gold, 0.5f));
		C.Text(Stats[Index].Key, EFont::Heading, 16.f * S, SX + 16.f * S, SY, PaperDim, EAlign::Left, 3.f * S);
		C.Text(Stats[Index].Value, EFont::Display, 34.f * S, SX + 14.f * S, SY + 20.f * S, Paper);
	}
	C.Opacity = 1.f;

	DrawPerks(C, Profile.Level, X, 742.f * S, 880.f * S, EaseOutCubic((Age - 0.2f) / 0.35f));

	// Badges: a grid of medallions, the locked ones dark.
	const TArray<FDodgeBadge>& Badges = Profile.Badges;
	constexpr int32 Columns = 6;
	const float Tile = 112.f * S;
	const float GridLeft = C.W - PageLeft * S - Columns * Tile;
	const float GridTop = 300.f * S;
	C.Text(FString::Printf(TEXT("BADGES   %d / %d"), Profile.GetUnlockedBadgeCount(), Badges.Num()), EFont::Heading, 20.f * S, GridLeft, GridTop - 44.f * S,
		WithAlpha(Gold, Appear), EAlign::Left, 5.f * S);
	BadgeIndex = FMath::Clamp(BadgeIndex, 0, FMath::Max(0, Badges.Num() - 1));
	for (int32 Index = 0; Index < Badges.Num(); ++Index)
	{
		const FDodgeBadge& Badge = Badges[Index];
		const float In = EaseOutBack((Age - 0.15f - Index * 0.025f) / 0.3f, 2.f);
		const FVector2D Centre(GridLeft + (Index % Columns + 0.5f) * Tile, GridTop + (Index / Columns + 0.5f) * Tile);
		const float R = 44.f * S * FMath::Max(In, 0.f);
		const bool bSelected = Index == BadgeIndex;
		C.Opacity = Saturate(In);
		if (bSelected)
		{
			C.Glow(Centre, R * 1.7f, R * 1.7f, WithAlpha(Gold, 0.35f));
		}
		if (Badge.bUnlocked)
		{
			C.Hexagon(Centre, R, VermilionDeep);
			C.Hexagon(Centre, R * 0.86f, WithAlpha(InkWarm, 0.9f));
			C.HexagonOutline(Centre, R, 2.5f * S, Gold);
			C.BadgeGlyph(Index, Centre, R * 0.48f, Gold);
		}
		else
		{
			C.Hexagon(Centre, R, WithAlpha(Ink, 0.7f));
			C.HexagonOutline(Centre, R, 1.5f * S, WithAlpha(PaperDim, 0.3f));
			C.BadgeGlyph(Index, Centre, R * 0.42f, WithAlpha(PaperDim, 0.16f));
		}
		if (bSelected)
		{
			C.HexagonOutline(Centre, R + 7.f * S, 2.5f * S, Paper);
		}
	}
	C.Opacity = 1.f;
	if (Badges.IsValidIndex(BadgeIndex))
	{
		const FDodgeBadge& Badge = Badges[BadgeIndex];
		const float DY = GridTop + ((Badges.Num() + Columns - 1) / Columns) * Tile + 20.f * S;
		C.Text(Badge.Name, EFont::DisplayItalic, 34.f * S, GridLeft, DY, Badge.bUnlocked ? Gold : Paper, EAlign::Left, 2.f * S);
		C.Text(Badge.Description, EFont::Medium, 21.f * S, GridLeft, DY + 46.f * S, PaperDim);
		C.Text(Badge.bUnlocked ? FString::Printf(TEXT("EARNED %s"), *ShortDate(Badge.UnlockTime)) : FString(TEXT("LOCKED")), EFont::Heading, 16.f * S,
			GridLeft, DY + 80.f * S, Badge.bUnlocked ? Jade : WithAlpha(PaperDim, 0.6f), EAlign::Left, 4.f * S);
	}
	DrawPrompts(C, bGamepad ? TEXT("{T} SWITCH PROFILE     {S} RENAME     {O} BACK") : TEXT("{K:TAB} SWITCH PROFILE     {K:R} RENAME     {K:ESC} BACK"));
}

void ADodgeHUD::DrawPerks(FDodgeCanvas& C, int32 Level, float X, float Y, float W, float Appear)
{
	const float S = C.S;
	const TArray<FDodgePerk>& Ladder = UDodgeProfileSubsystem::GetPerkLadder();
	if (Ladder.IsEmpty() || Appear <= 0.f)
	{
		return;
	}
	C.Opacity = Appear;
	const int32 Unlocked = UDodgeProfileSubsystem::GetUnlockedPerkCount(Level);
	C.Text(FString::Printf(TEXT("PERKS   %d / %d"), Unlocked, Ladder.Num()), EFont::Heading, 20.f * S, X, Y, Gold, EAlign::Left, 5.f * S);
	C.Text(TEXT("POWER-UPS GROW STRONGER AS YOU LEVEL UP"), EFont::Heading, 14.f * S, X + W, Y + 5.f * S, WithAlpha(PaperDim, 0.8f), EAlign::Right, 3.f * S);

	// The ladder as a track from level 1 to the last perk: a diamond per perk, gold once unlocked; you are the marker.
	const int32 LastLevel = Ladder.Last().Level;
	const float TrackY = Y + 76.f * S;
	const float TrackX = X + 10.f * S;
	const float TrackW = W - 20.f * S;
	auto At = [&](float L) { return TrackX + TrackW * Saturate((L - 1.f) / FMath::Max(1.f, float(LastLevel - 1))); };
	C.Rect(TrackX, TrackY - 1.f * S, TrackW, 2.f * S, WithAlpha(Paper, 0.18f));
	C.Rect(TrackX, TrackY - 1.5f * S, At(static_cast<float>(Level)) - TrackX, 3.f * S, Gold);
	for (const FDodgePerk& Perk : Ladder)
	{
		const FVector2D Centre(At(static_cast<float>(Perk.Level)), TrackY);
		if (Perk.Level <= Level)
		{
			C.Diamond(Centre, 7.f * S, 9.f * S, Gold);
		}
		else
		{
			C.Diamond(Centre, 6.f * S, 8.f * S, WithAlpha(Ink, 0.9f));
			C.DiamondOutline(Centre, 6.f * S, 8.f * S, 1.5f * S, WithAlpha(PaperDim, 0.5f));
		}
	}
	const float MarkX = At(static_cast<float>(FMath::Min(Level, LastLevel)));
	C.Tri(FVector2D(MarkX, TrackY - 13.f * S), FVector2D(MarkX - 7.f * S, TrackY - 23.f * S), FVector2D(MarkX + 7.f * S, TrackY - 23.f * S), Paper);
	C.Text(FString::Printf(TEXT("LV %d"), Level), EFont::Heading, 14.f * S, FMath::Clamp(MarkX, X + 30.f * S, X + W - 30.f * S), TrackY - 44.f * S, Paper,
		EAlign::Center, 2.f * S);

	// Next up, or done.
	const float NextY = TrackY + 22.f * S;
	if (const FDodgePerk* Next = UDodgeProfileSubsystem::GetNextPerk(Level))
	{
		const FLinearColor Color = Next->GetPower() == EDodgePower::Count ? Gold : PowerColor(Next->GetPower());
		float TX = X;
		TX += C.Text(FString::Printf(TEXT("NEXT AT LV %d"), Next->Level), EFont::Heading, 18.f * S, TX, NextY, PaperDim, EAlign::Left, 3.f * S).X + 22.f * S;
		TX += C.Text(Next->GetName(), EFont::Heading, 20.f * S, TX, NextY, Color, EAlign::Left, 2.f * S).X + 18.f * S;
		TX += C.Text(Next->FormatValue(Next->From), EFont::Heading, 20.f * S, TX, NextY, PaperDim, EAlign::Left, 1.f * S).X + 12.f * S;
		const float Mid = NextY + C.LineHeight(EFont::Heading, 20.f * S) * 0.5f;
		C.Arrow(TX, Mid, 28.f * S, 3.f * S, Gold);
		TX += 40.f * S;
		C.Text(Next->FormatValue(Next->To), EFont::Display, 24.f * S, TX, NextY - 4.f * S, Paper, EAlign::Left, 1.f * S);
	}
	else
	{
		C.Text(TEXT("EVERY PERK UNLOCKED"), EFont::Heading, 18.f * S, X, NextY, Jade, EAlign::Left, 3.f * S);
	}

	// Each power-up as it is now, in a row of chips.
	const FDodgePowerTuning Now = UDodgeProfileSubsystem::GetPowerTuning(Level);
	FDodgePerk Format;
	auto Value = [&Format](EDodgePerkStat Stat, float V) { Format.Stat = Stat; return Format.FormatValue(V); };
	struct FChip { EDodgePower Power; FString Text; };
	const FChip Chips[] = {
		{ EDodgePower::Shield, Value(EDodgePerkStat::ShieldSeconds, Now.ShieldSeconds) },
		{ EDodgePower::Focus, Value(EDodgePerkStat::FocusSeconds, Now.FocusSeconds) },
		{ EDodgePower::Smoke, Value(EDodgePerkStat::SmokeSeconds, Now.SmokeSeconds) },
		{ EDodgePower::Gold, Value(EDodgePerkStat::GoldSeconds, Now.GoldSeconds) },
		{ EDodgePower::KickBack, FString::Printf(TEXT("%dx %s"), Now.KickBackCharges, *Value(EDodgePerkStat::KickBackSeconds, Now.KickBackSeconds)) },
		{ EDodgePower::ShadowClone, Value(EDodgePerkStat::CloneSeconds, Now.CloneSeconds) },
		{ EDodgePower::SuperSpeed, Value(EDodgePerkStat::SpeedSeconds, Now.SpeedSeconds) },
		{ EDodgePower::StillWater, Value(EDodgePerkStat::StillWaterSeconds, Now.StillWaterSeconds) },
		{ EDodgePower::ThunderClap, FString::Printf(TEXT("%dx %s"), Now.ThunderCharges, *Value(EDodgePerkStat::ThunderRadius, Now.ThunderRadius)) },
		{ EDodgePower::CloudStep, FString::Printf(TEXT("%dx %s"), Now.CloudJumps, *Value(EDodgePerkStat::CloudSeconds, Now.CloudSeconds)) },
		{ EDodgePower::IceSkates, Value(EDodgePerkStat::SkatesSeconds, Now.SkatesSeconds) },
		{ EDodgePower::Count, Value(EDodgePerkStat::PickupSeconds, Now.PickupSeconds) },
	};
	// Two rows of six: the original powers on top, the newer ones (level 2's Ice Skates last) and the pickup time below.
	constexpr int32 PerRow = 6;
	const float ChipY0 = NextY + 48.f * S;
	const float ChipW = W / PerRow;
	for (int32 Index = 0; Index < static_cast<int32>(UE_ARRAY_COUNT(Chips)); ++Index)
	{
		const FChip& Chip = Chips[Index];
		const FLinearColor Color = Chip.Power == EDodgePower::Count ? Gold : PowerColor(Chip.Power);
		const float CX = X + (Index % PerRow) * ChipW;
		const float ChipY = ChipY0 + (Index / PerRow) * 48.f * S;
		C.SoftRect(CX, ChipY, ChipW - 10.f * S, 40.f * S, WithAlpha(Ink, 0.5f), 8.f * S);
		const FVector2D Icon(CX + 20.f * S, ChipY + 20.f * S);
		C.Disc(Icon, 13.f * S, WithAlpha(Ink, 0.9f), 24);
		C.Arc(Icon, 13.f * S, 1.5f * S, WithAlpha(Color, 0.9f), 1.f, 0.f, 24);
		C.PowerGlyph(Chip.Power, Icon, 7.5f * S, Color);
		C.Text(Chip.Text, EFont::Heading, 18.f * S, CX + 40.f * S, ChipY + 8.f * S, Paper, EAlign::Left, 1.f * S);
	}
	C.Opacity = 1.f;
}

void ADodgeHUD::DrawProfileSelect(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad)
{
	const float S = C.S;
	const float Age = static_cast<float>(UINow() - ScreenOpenTime);
	const float Appear = EaseOutCubic(Age / 0.3f);
	DrawBackdrop(C, 1.f, false);
	DrawHeading(C, TEXT("WHO IS PLAYING?"), TEXT("PROFILES"), PageLeft * S, 70.f * S, Appear);
	const UDodgeProfileSubsystem* Profiles = GameMode ? GameMode->GetProfiles() : nullptr;
	if (!Profiles)
	{
		return;
	}
	const TArray<FDodgePlayerProfile>& List = Profiles->GetProfiles();
	const int32 Slots = List.Num() + (List.Num() < UDodgeProfileSubsystem::MaxProfiles ? 1 : 0);
	SelectIndex = FMath::Clamp(SelectIndex, 0, Slots - 1);
	const float CardW = 420.f * S;
	const float CardH = 330.f * S;
	const float Gap = 44.f * S;
	const float Left = (C.W - (Slots * CardW + (Slots - 1) * Gap)) * 0.5f;
	const float Top = 380.f * S;
	const bool bArmed = UINow() - DeleteArmedTime < 2.5;
	for (int32 Index = 0; Index < Slots; ++Index)
	{
		const float In = EaseOutCubic((Age - 0.08f * Index) / 0.35f);
		const bool bSelected = Index == SelectIndex;
		const float X = Left + Index * (CardW + Gap);
		const float Y = Top + (1.f - In) * 40.f * S - (bSelected ? 14.f * S : 0.f);
		AddMouseHit(X, Top - 14.f * S, CardW, CardH + 14.f * S, Index);
		C.Opacity = In;
		if (bSelected)
		{
			C.Glow(FVector2D(X + CardW * 0.5f, Y + CardH * 0.5f), CardW * 0.85f, CardH * 0.85f, WithAlpha(Gold, 0.16f));
		}
		C.SoftRect(X, Y, CardW, CardH, WithAlpha(Ink, bSelected ? 0.75f : 0.55f), 16.f * S);
		C.Rect(X, Y + CardH - 3.f * S, CardW, 3.f * S, bSelected ? Gold : WithAlpha(PaperDim, 0.3f));
		const float CX = X + CardW * 0.5f;
		if (Index >= List.Num())
		{
			C.Line(FVector2D(CX - 26.f * S, Y + 120.f * S), FVector2D(CX + 26.f * S, Y + 120.f * S), 6.f * S, bSelected ? Gold : PaperDim);
			C.Line(FVector2D(CX, Y + 94.f * S), FVector2D(CX, Y + 146.f * S), 6.f * S, bSelected ? Gold : PaperDim);
			C.Text(TEXT("NEW PROFILE"), EFont::Heading, 30.f * S, CX, Y + 196.f * S, bSelected ? Paper : PaperDim, EAlign::Center, 4.f * S);
			C.Opacity = 1.f;
			continue;
		}
		const FDodgePlayerProfile& Profile = List[Index];
		DrawLevelEmblem(C, FVector2D(CX, Y + 92.f * S), 50.f * S, Profile.Level, 1.f);
		C.Text(Profile.Name, EFont::Display, 40.f * S, CX, Y + 158.f * S, Paper, EAlign::Center, 2.f * S);
		C.Text(Profile.RankTitle, EFont::Heading, 19.f * S, CX, Y + 212.f * S, Gold, EAlign::Center, 4.f * S);
		C.Text(FString::Printf(TEXT("BEST %s   \u00B7   %d RUNS"), *Thousands(Profile.BestScore), Profile.RoundsPlayed), EFont::Heading, 16.f * S, CX,
			Y + 248.f * S, PaperDim, EAlign::Center, 2.f * S);
		if (Index == Profiles->GetActiveProfileIndex())
		{
			const FVector2D Tag = C.Measure(TEXT("ACTIVE"), EFont::Heading, 14.f * S, 3.f * S);
			C.Rect(X + CardW - Tag.X - 34.f * S, Y + 16.f * S, Tag.X + 18.f * S, Tag.Y + 2.f * S, Vermilion);
			C.Text(TEXT("ACTIVE"), EFont::Heading, 14.f * S, X + CardW - 25.f * S, Y + 17.f * S, Paper, EAlign::Right, 3.f * S, 1.f, 0.f);
		}
		if (bSelected && bArmed)
		{
			C.Rect(X, Y + CardH - 52.f * S, CardW, 49.f * S, WithAlpha(VermilionDeep, 0.9f));
			C.Text(bGamepad ? TEXT("PRESS {S} AGAIN TO DELETE") : TEXT("PRESS {K:DEL} AGAIN TO DELETE"), EFont::Heading, 18.f * S, CX, Y + CardH - 42.f * S,
				Paper, EAlign::Center, 2.f * S);
		}
	}
	C.Opacity = 1.f;
	DrawPrompts(C, bGamepad ? TEXT("{X} SELECT     {S} DELETE     {O} BACK") : TEXT("{K:ENTER} SELECT     {K:DEL} DELETE     {K:ESC} BACK"));
}

void ADodgeHUD::DrawNameEntry(FDodgeCanvas& C, bool bGamepad)
{
	const float S = C.S;
	const float Age = static_cast<float>(UINow() - ScreenOpenTime);
	const float Appear = EaseOutCubic(Age / 0.3f);
	DrawBackdrop(C, 1.f, false);
	DrawHeading(C, bNameIsRename ? TEXT("RENAME PROFILE") : TEXT("NEW PROFILE"), TEXT("YOUR NAME"), PageLeft * S, 70.f * S, Appear);

	// The name in slots, with a blinking caret.
	const int32 MaxLength = UDodgeProfileSubsystem::MaxNameLength;
	const float SlotW = 62.f * S;
	const float FieldLeft = (C.W - MaxLength * SlotW) * 0.5f;
	const float FieldY = 290.f * S;
	const bool bCaret = FMath::Fmod(static_cast<float>(UINow()), 1.f) < 0.55f;
	C.Opacity = Appear;
	for (int32 Index = 0; Index < MaxLength; ++Index)
	{
		const float SX = FieldLeft + Index * SlotW;
		const bool bFilled = Index < NameBuffer.Len();
		C.Rect(SX + 6.f * S, FieldY + 88.f * S, SlotW - 12.f * S, 4.f * S, bFilled ? Gold : WithAlpha(PaperDim, 0.35f));
		if (bFilled)
		{
			C.Text(NameBuffer.Mid(Index, 1), EFont::Display, 64.f * S, SX + SlotW * 0.5f, FieldY + 2.f * S, Paper, EAlign::Center);
		}
		else if (Index == NameBuffer.Len() && bCaret)
		{
			C.Rect(SX + SlotW * 0.5f - 2.f * S, FieldY + 14.f * S, 4.f * S, 66.f * S, Vermilion);
		}
	}
	C.Opacity = 1.f;

	// The letter grid, usable with the D-pad.
	const float Cell = 80.f * S;
	const float CellGap = 10.f * S;
	const float GridW = 10.f * Cell + 9.f * CellGap;
	const float GridLeft = (C.W - GridW) * 0.5f;
	const float GridTop = 450.f * S;
	for (int32 Row = 0; Row < KeyRowCount; ++Row)
	{
		for (int32 Col = 0; Col < KeyRowLength(Row); ++Col)
		{
			const FString Key = KeyAt(Row, Col);
			const bool bWide = Key == TEXT("DONE");
			const float KX = GridLeft + Col * (Cell + CellGap);
			const float KY = GridTop + Row * (Cell + CellGap);
			const float KW = bWide ? Cell * 2.f + CellGap : Cell;
			const bool bSelected = Row == KeyRow && Col == KeyCol;
			AddMouseHit(KX, KY, KW, Cell, Row * 16 + Col);
			const float In = EaseOutCubic((Age - 0.04f * Row - 0.01f * Col) / 0.3f);
			C.Opacity = In;
			if (bSelected)
			{
				C.Glow(FVector2D(KX + KW * 0.5f, KY + Cell * 0.5f), KW, Cell, WithAlpha(Vermilion, 0.45f));
				C.RoundRect(KX - 3.f * S, KY - 3.f * S, KW + 6.f * S, Cell + 6.f * S, 10.f * S, Gold);
				C.RoundRect(KX, KY, KW, Cell, 8.f * S, Vermilion);
			}
			else
			{
				C.RoundRect(KX, KY, KW, Cell, 8.f * S, WithAlpha(bWide ? VermilionDeep : Ink, bWide ? 0.85f : 0.6f));
			}
			const bool bWord = Key.Len() > 1;
			const float Px = (bWord ? 20.f : 36.f) * S;
			C.Text(Key, bWord ? EFont::Heading : EFont::Display, Px, KX + KW * 0.5f, KY + (Cell - Px * 1.2f) * 0.5f, bSelected ? Paper : WithAlpha(Paper, 0.85f),
				EAlign::Center, bWord ? 3.f * S : 0.f);
		}
	}
	C.Opacity = 1.f;
	DrawPrompts(C, bGamepad ? TEXT("{X} TYPE     {S} DELETE     {T} SPACE     {OPT} DONE     {O} CANCEL")
		: TEXT("TYPE YOUR NAME     {K:ENTER} DONE     {K:ESC} CANCEL"));
}

// ---- Results -----------------------------------------------------------------------------------

void ADodgeHUD::DrawResults(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad)
{
	if (!GameMode || !GameMode->GetScoreKeeper())
	{
		return;
	}
	const float S = C.S;
	const float Age = static_cast<float>(UINow() - ResultsOpenTime);
	const float Appear = EaseOutCubic(Age / 0.5f);
	const FDodgeRoundStats& Stats = GameMode->GetScoreKeeper()->GetRoundStatsRef();
	const UDodgeProfileSubsystem* Profiles = GameMode->GetProfiles();
	const FDodgeRoundRewards* Rewards = Profiles && Profiles->GetLastRoundRewards().bValid ? &Profiles->GetLastRoundRewards() : nullptr;
	// -DodgeResultsStress (screenshots only): the fullest results screen there can be, to check the layout holds.
	static const bool bStress = FParse::Param(FCommandLine::Get(), TEXT("DodgeResultsStress"));
	static FDodgeRoundRewards Stress;
	if (bStress && Rewards)
	{
		Stress = *Rewards;
		Stress.LevelsGained = FMath::Max(Stress.LevelsGained, 3);
		Stress.bRankUp = true;
		Stress.NewRank = TEXT("BLADE DANCER");
		for (const FDodgeBadge& Badge : UDodgeProfileSubsystem::GetBadgeDefinitions())
		{
			if (Stress.BadgesUnlocked.Num() < 9 && !Stress.BadgesUnlocked.ContainsByPredicate([&Badge](const FDodgeBadge& B) { return B.Id == Badge.Id; }))
			{
				Stress.BadgesUnlocked.Add(Badge);
			}
		}
		const TArray<FDodgePerk>& Ladder = UDodgeProfileSubsystem::GetPerkLadder();
		Stress.PerksUnlocked.Reset();
		for (int32 Index = 0; Index < 4 && Index < Ladder.Num(); ++Index)
		{
			Stress.PerksUnlocked.Add(Ladder[Index]);
		}
		Rewards = &Stress;
	}
	const bool bCleared = GameMode->IsLevelCleared();
	DrawBackdrop(C, Appear, true);

	// Header: LEVEL CLEAR in gold or DEFEATED in red, with the stars for a clear.
	const float X = PageLeft * S;
	const float Slide = (1.f - Appear) * -50.f * S;
	C.Opacity = Appear;
	C.Text(FString::Printf(TEXT("%s  \u00B7  %s"), *LevelLine(GameMode->GetLevelNumber(), GameMode->GetLevelName()),
		bCleared ? TEXT("ALL WAVES SURVIVED") : *FString::Printf(TEXT("FELL IN WAVE %d OF %d"), GameMode->GetWaveIndex() + 1, GameMode->GetWaveCount())),
		EFont::Heading, 20.f * S, X + Slide, 64.f * S, Gold, EAlign::Left, 6.f * S);
	const FLinearColor HeadColor = bCleared ? Gold : Vermilion;
	const FVector2D Head = C.GlowText(bCleared ? TEXT("LEVEL CLEAR") : TEXT("DEFEATED"), EFont::DisplayItalic, 104.f * S, X + Slide - 6.f * S, 84.f * S,
		HeadColor, WithAlpha(HeadColor, 0.7f), 4.f * S, EAlign::Left, 4.f * S, 1.f + 0.08f * (1.f - EaseOutCubic(Age / 0.5f)));
	C.Opacity = 1.f;
	if (bCleared)
	{
		for (int32 Index = 0; Index < 3; ++Index)
		{
			const float Pop = EaseOutBack((Age - 0.4f - 0.2f * Index) / 0.3f, 3.f);
			const bool bEarned = Index < Stats.Stars;
			const FVector2D Centre(X + Head.X + 70.f * S + Index * 78.f * S, 84.f * S + Head.Y * 0.52f);
			if (Pop > 0.f)
			{
				if (bEarned)
				{
					C.Glow(Centre, 60.f * S * Pop, 60.f * S * Pop, WithAlpha(Gold, 0.35f));
				}
				C.Star(Centre, 32.f * S * Pop, bEarned ? Gold : WithAlpha(PaperDim, 0.3f));
			}
		}
	}

	// The stats, one by one, each number counting up.
	struct FStatRow { const TCHAR* Label; float Value; int32 Kind; }; // Kind: 0 number, 1 clock, 2 multiplier, 3 of-waves.
	const FStatRow Rows[] = {
		{ TEXT("TIME SURVIVED"), Stats.TimeSurvived, 1 },
		{ TEXT("WAVES CLEARED"), static_cast<float>(Stats.WavesCleared), 3 },
		{ TEXT("DODGES"), static_cast<float>(Stats.Dodges), 0 },
		{ TEXT("PERFECT DODGES"), static_cast<float>(Stats.PerfectDodges), 0 },
		{ TEXT("ACROBATIC DODGES"), static_cast<float>(Stats.AcrobaticDodges), 0 },
		{ TEXT("BEST CHAIN"), static_cast<float>(Stats.BestChain), 0 },
		{ TEXT("MAX MULTIPLIER"), static_cast<float>(Stats.MaxMultiplier), 2 },
		{ TEXT("RETURN TO SENDER"), static_cast<float>(Stats.KickBacks), 0 },
		{ TEXT("POWER-UPS"), static_cast<float>(Stats.PowerUpsCollected), 0 },
		{ TEXT("HITS TAKEN"), static_cast<float>(Stats.HitsTaken), 0 },
	};
	const float ColRight = 820.f * S;
	const float RowTop = 262.f * S;
	const float RowH = 46.f * S;
	constexpr float RowStart = 0.5f;
	constexpr float RowStep = 0.12f;
	for (int32 Index = 0; Index < static_cast<int32>(UE_ARRAY_COUNT(Rows)); ++Index)
	{
		const float RowAge = Age - RowStart - Index * RowStep;
		if (RowAge < 0.f)
		{
			break;
		}
		const float In = EaseOutCubic(RowAge / 0.25f);
		const float Count = EaseOutCubic(RowAge / 0.45f);
		const float Y = RowTop + Index * RowH;
		const FStatRow& Row = Rows[Index];
		FString Value;
		switch (Row.Kind)
		{
		case 1: Value = Clock(Row.Value * Count); break;
		case 2: Value = FString::Printf(TEXT("x%d"), FMath::Max(1, FMath::RoundToInt(Row.Value * Count))); break;
		case 3: Value = FString::Printf(TEXT("%d / %d"), FMath::RoundToInt(Row.Value * Count), GameMode->GetWaveCount()); break;
		default: Value = Thousands(FMath::RoundToInt(Row.Value * Count)); break;
		}
		C.Opacity = In;
		C.RectH(X - 20.f * S, Y, ColRight - X + 40.f * S, RowH - 6.f * S, WithAlpha(Ink, Index % 2 == 0 ? 0.35f : 0.18f), WithAlpha(Ink, 0.f));
		C.Text(Row.Label, EFont::Heading, 21.f * S, X + (1.f - In) * -30.f * S, Y + 7.f * S, PaperDim, EAlign::Left, 4.f * S);
		const bool bHits = Index == UE_ARRAY_COUNT(Rows) - 1;
		C.Text(Value, EFont::Display, 28.f * S, ColRight, Y + 2.f * S, bHits && Row.Value == 0.f ? Jade : Paper, EAlign::Right, 0.f, 1.f + 0.2f * (1.f - Count));
	}
	C.Opacity = 1.f;

	// The final score counts up big.
	const float ScoreStart = RowStart + UE_ARRAY_COUNT(Rows) * RowStep + 0.2f;
	const float ScoreAge = Age - ScoreStart;
	const float ScoreY = RowTop + UE_ARRAY_COUNT(Rows) * RowH + 24.f * S;
	if (ScoreAge > 0.f)
	{
		const float In = EaseOutCubic(ScoreAge / 0.3f);
		const float Count = EaseOutCubic(ScoreAge / 0.8f);
		C.Opacity = In;
		C.Rect(X, ScoreY, ColRight - X, 2.f * S, Gold);
		C.Text(TEXT("FINAL SCORE"), EFont::Heading, 24.f * S, X, ScoreY + 34.f * S, Gold, EAlign::Left, 6.f * S);
		C.GlowText(Thousands(FMath::RoundToInt(Stats.FinalScore * Count)), EFont::Display, 84.f * S, ColRight, ScoreY + 10.f * S, Paper,
			WithAlpha(Gold, 0.5f * (1.f - Count) + 0.15f), 3.f * S, EAlign::Right, 1.f * S);
		C.Opacity = 1.f;
	}

	// The grade stamp, then the placement.
	const float GradeAge = Age - (ScoreStart + 0.85f);
	const FVector2D Stamp(C.W - 520.f * S, 300.f * S);
	const FString Grade = Stats.Grade.IsEmpty() ? GameMode->GetScoreKeeper()->GetGrade() : Stats.Grade;
	if (GradeAge > 0.f)
	{
		C.Text(TEXT("GRADE"), EFont::Heading, 20.f * S, Stamp.X, Stamp.Y - 150.f * S, WithAlpha(PaperDim, Saturate(GradeAge / 0.3f)), EAlign::Center, 8.f * S);
	}
	DrawGradeStamp(C, Grade, Stamp, 190.f * S, GradeAge);
	const bool bHigh = Rewards ? Rewards->bNewHighScore : Stats.bNewHighScore;
	const int32 Rank = Rewards ? Rewards->LeaderboardRank : Stats.LeaderboardRank;
	const float PlaceAge = GradeAge - 0.5f;
	if (PlaceAge > 0.f)
	{
		const float In = EaseOutCubic(PlaceAge / 0.3f);
		float PY = Stamp.Y + 150.f * S;
		if (bHigh)
		{
			const float Pop = 1.f + 0.3f * (1.f - EaseOutBack(PlaceAge / 0.35f, 2.f));
			C.Opacity = In;
			C.Slant(Stamp.X - 230.f * S, PY - 6.f * S, 460.f * S, 58.f * S, 14.f * S, WithAlpha(Gold, 0.95f), WithAlpha(GoldDeep, 0.95f));
			C.Text(TEXT("NEW HIGH SCORE"), EFont::DisplayItalic, 34.f * S, Stamp.X + 7.f * S, PY, Ink, EAlign::Center, 4.f * S, Pop, 0.f);
			C.Opacity = 1.f;
			PY += 74.f * S;
		}
		if (Rank > 0)
		{
			C.Text(FString::Printf(TEXT("#%d ON THE LEADERBOARD"), Rank), EFont::Heading, 26.f * S, Stamp.X, PY, WithAlpha(Paper, In), EAlign::Center, 4.f * S);
		}
		else if (Rewards)
		{
			C.Text(FString::Printf(TEXT("BEST  %s"), *Thousands(Rewards->PreviousBest)), EFont::Heading, 22.f * S, Stamp.X, PY, WithAlpha(PaperDim, In), EAlign::Center, 4.f * S);
		}
	}

	// XP: the bar fills from where it was, levelling up on the way; then any rank, badges and perks.
	// The panel sits just under the placement (whatever it shows) and is measured so nothing in it overlaps or
	// runs out of it; when there is too much, badges and perks fold into "+N MORE".
	const float PanelX = C.W - 900.f * S;
	if (Rewards && Profiles)
	{
		const FDodgePlayerProfile& Profile = Profiles->GetActiveProfile();
		const float XPAge = GradeAge - 0.8f;
		const float PanelW = 760.f * S;
		const float PanelY = Stamp.Y + 150.f * S + (bHigh ? 74.f * S : 0.f) + (Rank > 0 || Rewards ? 54.f * S : 14.f * S);
		const float MaxBottom = C.H - 96.f * S;
		if (XPAge > 0.f)
		{
			const float In = EaseOutCubic(XPAge / 0.3f);
			const float Fill = EaseInOut((XPAge - 0.3f) / 1.4f);
			const float Before = Rewards->XPToNextBefore > 0 ? float(Rewards->XPBefore) / float(Rewards->XPToNextBefore) : 0.f;
			const float After = Profile.GetLevelProgress();
			const float Travel = Rewards->LevelsGained + After - Before;
			const float Position = Before + Travel * Fill;
			const int32 LevelNow = Rewards->LevelBefore + FMath::FloorToInt(Position + 0.0001f);
			const float Frac = Rewards->LevelsGained > 0 && Fill >= 1.f ? After : Position - FMath::FloorToFloat(Position + 0.0001f);
			const bool bLevelled = LevelNow > Rewards->LevelBefore;

			const float BarX = PanelX + 132.f * S;
			const float BarW = PanelW - 162.f * S;
			const float RightEdge = PanelX + PanelW - 30.f * S;

			// Where the XP came from: wrapped over as many lines as it needs.
			TArray<FString> AllBreakdown;
			{
				const FString Gap(TEXT("   \u00B7   "));
				FString Line;
				for (int32 Index = 0; Index < Rewards->Breakdown.Num(); ++Index)
				{
					const FString Item = FString::Printf(TEXT("%s +%s"), *Rewards->Breakdown[Index].Label.ToUpper(), *Thousands(Rewards->Breakdown[Index].XP));
					const FString Trial = Line.IsEmpty() ? Item : Line + Gap + Item;
					if (!Line.IsEmpty() && C.Measure(Trial, EFont::Heading, 15.f * S, 1.f * S).X > BarW)
					{
						AllBreakdown.Add(Line);
						Line = Item;
					}
					else
					{
						Line = Trial;
					}
				}
				if (!Line.IsEmpty())
				{
					AllBreakdown.Add(Line);
				}
			}

			const FString LevelText = FString::Printf(TEXT("LEVEL UP!   LV %d"), LevelNow);
			const FString RankText = FString::Printf(TEXT("RANK UP: %s"), *Rewards->NewRank);
			const bool bShowLevel = Rewards->LevelsGained > 0;
			const bool bShowRank = Rewards->bRankUp;
			const TArray<FDodgeBadge>& Defs = UDodgeProfileSubsystem::GetBadgeDefinitions();
			const TArray<FDodgePerk>& Perks = Rewards->PerksUnlocked;
			constexpr float PerkRowH = 36.f;

			// The layout, tried roomy first and tighter until it fits above the bottom row.
			struct FLayout
			{
				int32 BreakdownLines = 0;
				float LevelY = 0.f, RankY = 0.f, TextScale = 1.f;
				float BadgesY = 0.f;
				TArray<FVector2D> BadgeSpots;
				int32 BadgesHidden = 0;
				FVector2D MoreSpot = FVector2D::ZeroVector;
				float PerksY = 0.f;
				int32 PerkRows = 0;
				float Bottom = 0.f;
			};
			auto Lay = [&](int32 MaxBreakdown, int32 MaxBadgeRows, int32 MaxPerkRows)
			{
				FLayout L;
				L.BreakdownLines = FMath::Min(AllBreakdown.Num(), MaxBreakdown);
				float Y = PanelY + 106.f * S + L.BreakdownLines * 20.f * S + 10.f * S;
				// Level up on the left, rank up on the right: on one line if they fit (shrunk a little if need be),
				// otherwise one over the other.
				L.LevelY = Y;
				L.RankY = Y;
				if (bShowLevel || bShowRank)
				{
					const float LevelW = bShowLevel ? C.Measure(LevelText, EFont::DisplayItalic, 30.f * S, 2.f * S).X : 0.f;
					const float RankW = bShowRank ? C.Measure(RankText, EFont::DisplayItalic, 34.f * S, 2.f * S).X : 0.f;
					const float Room = RightEdge - BarX - 60.f * S;
					if (bShowLevel && bShowRank && LevelW + RankW > Room)
					{
						L.TextScale = FMath::Max(Room / (LevelW + RankW), 0.f);
						if (L.TextScale < 0.8f)
						{
							L.TextScale = FMath::Min(1.f, (RightEdge - BarX) / FMath::Max(RankW, 1.f));
							L.RankY = Y + 40.f * S;
							Y += 40.f * S;
						}
					}
					else if (!bShowLevel && RankW > RightEdge - BarX)
					{
						L.TextScale = (RightEdge - BarX) / RankW;
					}
					Y += 46.f * S;
				}
				// Badges: a heading, then rows of badges, the last row ending "+N MORE" if they do not all fit.
				L.BadgesY = Y;
				const int32 BadgeCount = Rewards->BadgesUnlocked.Num();
				if (BadgeCount > 0)
				{
					float BX = BarX;
					float BY = Y + 28.f * S;
					int32 Row = 0;
					for (int32 Index = 0; Index < BadgeCount; ++Index)
					{
						const float ItemW = 46.f * S + C.Measure(Rewards->BadgesUnlocked[Index].Name, EFont::Heading, 18.f * S, 2.f * S).X;
						const int32 Left = BadgeCount - Index - 1;
						const float MoreW = Left > 0 ? 34.f * S + C.Measure(FString::Printf(TEXT("+%d MORE"), Left + 1), EFont::Heading, 16.f * S, 2.f * S).X : 0.f;
						const bool bLastRow = Row == MaxBadgeRows - 1;
						if (BX > BarX && BX + ItemW + (bLastRow ? MoreW : 0.f) > RightEdge)
						{
							if (bLastRow)
							{
								L.BadgesHidden = BadgeCount - Index;
								break;
							}
							BX = BarX;
							BY += 42.f * S;
							++Row;
						}
						L.BadgeSpots.Add(FVector2D(BX, BY));
						BX += ItemW + 34.f * S;
					}
					L.MoreSpot = FVector2D(BX, BY + 2.f * S);
					Y = BY + 40.f * S;
				}
				// Perks: a heading, then a row for each (up to MaxPerkRows; the rest counted in the heading).
				L.PerksY = Y;
				if (Perks.Num() > 0)
				{
					L.PerkRows = FMath::Min(Perks.Num(), MaxPerkRows);
					Y += 28.f * S + L.PerkRows * PerkRowH * S + 4.f * S;
				}
				L.Bottom = FMath::Max(Y + 14.f * S, PanelY + 250.f * S);
				return L;
			};
			const FIntVector Tries[] = { FIntVector(3, 2, 3), FIntVector(3, 1, 2), FIntVector(2, 1, 1), FIntVector(1, 1, 1) };
			FLayout L;
			for (const FIntVector& Try : Tries)
			{
				L = Lay(Try.X, Try.Y, Try.Z);
				if (L.Bottom <= MaxBottom)
				{
					break;
				}
			}
			const float PanelH = L.Bottom - PanelY;
			// Still too tall (only with a very full round): it rides up a little over the placement's margin.
			const float Shift = FMath::Clamp(MaxBottom - L.Bottom, -40.f * S, 0.f);
			const float DrawY = PanelY + Shift;

			C.Opacity = In;
			C.SoftRect(PanelX, DrawY, PanelW, PanelH, WithAlpha(Ink, 0.55f), 20.f * S);
			DrawLevelEmblem(C, FVector2D(PanelX + 64.f * S, DrawY + 70.f * S), 46.f * S, FMath::Min(LevelNow, Rewards->LevelAfter), 1.f);
			C.Text(FString::Printf(TEXT("+%s XP"), *Thousands(FMath::RoundToInt(Rewards->XPGained * Fill))), EFont::DisplayItalic, 40.f * S,
				PanelX + 132.f * S, DrawY + 22.f * S, Gold, EAlign::Left, 2.f * S);
			C.Text(bLevelled ? Rewards->NewRank : Rewards->RankBefore, EFont::Heading, 18.f * S, RightEdge, DrawY + 36.f * S, PaperDim,
				EAlign::Right, 4.f * S);
			C.RoundRect(BarX, DrawY + 84.f * S, BarW, 12.f * S, 6.f * S, WithAlpha(Paper, 0.14f));
			C.RoundRect(BarX, DrawY + 84.f * S, FMath::Max(BarW * Frac, 12.f * S), 12.f * S, 6.f * S, Gold);
			C.Glow(FVector2D(BarX + BarW * Frac, DrawY + 90.f * S), 30.f * S, 16.f * S, WithAlpha(Paper, 0.6f * (Fill < 1.f ? 1.f : 0.f)));

			for (int32 Line = 0; Line < L.BreakdownLines; ++Line)
			{
				FString Text = AllBreakdown[Line];
				if (Line == L.BreakdownLines - 1 && AllBreakdown.Num() > L.BreakdownLines)
				{
					Text += TEXT("   \u00B7   ...");
				}
				C.Text(Text, EFont::Heading, 15.f * S, BarX, DrawY + 106.f * S + Line * 20.f * S, WithAlpha(PaperDim, 0.95f), EAlign::Left, 1.f * S);
			}

			if (bLevelled)
			{
				const float Pop = EaseOutBack(Saturate(Fill * 3.f), 3.f);
				C.Text(LevelText, EFont::DisplayItalic, 30.f * S * Pop * L.TextScale, BarX, L.LevelY + Shift, Paper, EAlign::Left, 2.f * S);
			}
			if (bShowRank && Fill >= 1.f)
			{
				const float RankAge = XPAge - 1.7f;
				const float Pop = 1.f + 0.15f * (1.f - EaseOutBack(RankAge / 0.35f, 2.f));
				C.GlowText(RankText, EFont::DisplayItalic, 34.f * S * L.TextScale, RightEdge, L.RankY + Shift, Vermilion, WithAlpha(Vermilion, 0.6f), 3.f * S,
					EAlign::Right, 2.f * S, Pop);
			}

			// Badges earned this round, popping in one after another.
			const float BadgeAge = XPAge - 1.9f;
			const int32 BadgesShown = L.BadgeSpots.Num();
			if (BadgesShown > 0 && BadgeAge > 0.f)
			{
				C.Text(TEXT("BADGES EARNED"), EFont::Heading, 16.f * S, BarX, L.BadgesY + Shift, Gold, EAlign::Left, 4.f * S);
				for (int32 Index = 0; Index < BadgesShown; ++Index)
				{
					const FDodgeBadge& Badge = Rewards->BadgesUnlocked[Index];
					const float Pop = EaseOutBack((BadgeAge - 0.2f * Index) / 0.3f, 3.f);
					if (Pop <= 0.f)
					{
						break;
					}
					const int32 Glyph = Defs.IndexOfByPredicate([&Badge](const FDodgeBadge& D) { return D.Id == Badge.Id; });
					const FVector2D Centre(L.BadgeSpots[Index].X + 18.f * S, L.BadgeSpots[Index].Y + Shift + 12.f * S);
					C.Hexagon(Centre, 20.f * S * Pop, VermilionDeep);
					C.HexagonOutline(Centre, 20.f * S * Pop, 2.f * S, Gold);
					C.BadgeGlyph(FMath::Max(Glyph, 0), Centre, 10.f * S * Pop, Gold);
					C.Text(Badge.Name, EFont::Heading, 18.f * S, L.BadgeSpots[Index].X + 46.f * S, L.BadgeSpots[Index].Y + Shift, Paper, EAlign::Left, 2.f * S);
				}
				if (L.BadgesHidden > 0 && BadgeAge > 0.2f * BadgesShown)
				{
					C.Text(FString::Printf(TEXT("+%d MORE"), L.BadgesHidden), EFont::Heading, 16.f * S, L.MoreSpot.X, L.MoreSpot.Y + Shift, Gold, EAlign::Left, 2.f * S);
				}
			}

			// Perks unlocked by the levels gained: the power-up, its old value, an arrow, the new one.
			const float PerkAge = XPAge - 1.9f - (BadgesShown > 0 ? 0.2f * BadgesShown + 0.2f : 0.f);
			if (L.PerkRows > 0 && PerkAge > 0.f)
			{
				const float HeadIn = EaseOutCubic(PerkAge / 0.25f);
				const FString PerkHead = Perks.Num() > L.PerkRows ? FString::Printf(TEXT("PERKS UNLOCKED   +%d MORE ON YOUR PROFILE"), Perks.Num() - L.PerkRows)
					: FString(Perks.Num() > 1 ? TEXT("PERKS UNLOCKED") : TEXT("PERK UNLOCKED"));
				C.Text(PerkHead, EFont::Heading, 16.f * S, BarX, L.PerksY + Shift, WithAlpha(Gold, HeadIn), EAlign::Left, 4.f * S);
				for (int32 Index = 0; Index < L.PerkRows; ++Index)
				{
					const FDodgePerk& Perk = Perks[Index];
					const float RowIn = EaseOutBack((PerkAge - 0.12f - 0.25f * Index) / 0.3f, 2.f);
					if (RowIn <= 0.f)
					{
						break;
					}
					const float RY = L.PerksY + Shift + 28.f * S + Index * PerkRowH * S;
					const float Mid = RY + 13.f * S;
					const FLinearColor Color = Perk.GetPower() == EDodgePower::Count ? Gold : PowerColor(Perk.GetPower());
					const float Alpha = Saturate(RowIn);
					const FVector2D Icon(BarX + 14.f * S, Mid);
					C.Disc(Icon, 15.f * S * RowIn, WithAlpha(Ink, 0.9f * Alpha), 24);
					C.Arc(Icon, 15.f * S * RowIn, 2.f * S, WithAlpha(Color, Alpha), 1.f, 0.f, 24);
					C.PowerGlyph(Perk.GetPower(), Icon, 8.f * S * RowIn, WithAlpha(Color, Alpha));
					float TX = BarX + 42.f * S;
					const FVector2D Name = C.Text(Perk.GetName(), EFont::Heading, 20.f * S, TX, RY, WithAlpha(Paper, Alpha), EAlign::Left, 2.f * S);
					TX += Name.X + 20.f * S;
					const FVector2D From = C.Text(Perk.FormatValue(Perk.From), EFont::Heading, 20.f * S, TX, RY, WithAlpha(PaperDim, Alpha), EAlign::Left, 1.f * S);
					TX += From.X + 12.f * S;
					C.Arrow(TX, Mid, 30.f * S, 3.f * S, WithAlpha(Gold, Alpha));
					TX += 42.f * S;
					C.Text(Perk.FormatValue(Perk.To), EFont::Display, 26.f * S, TX, RY - 5.f * S, WithAlpha(Color, Alpha), EAlign::Left, 1.f * S, 1.f + 0.25f * (1.f - Alpha));
					C.Text(FString::Printf(TEXT("LV %d"), Perk.Level), EFont::Heading, 15.f * S, RightEdge, RY + 4.f * S, WithAlpha(PaperDim, 0.8f * Alpha),
						EAlign::Right, 3.f * S);
				}
			}
			C.Opacity = 1.f;
		}
	}

	// What next: a row of choices along the bottom, kept clear of the XP panel (smaller if it has to be).
	{
		const TArray<FString> Items = GetResultsItems(GameMode);
		const float In = EaseOutCubic((Age - 0.8f) / 0.4f);
		const float Y = C.H - Margin * S - 112.f * S;
		float Px = 32.f * S;
		float Gap = 70.f * S;
		const float Room = PanelX - 40.f * S - X;
		float Total = 0.f;
		for (const FString& Item : Items)
		{
			Total += C.Measure(Item, EFont::Heading, Px, 3.f * S).X;
		}
		Total += Gap * (Items.Num() - 1);
		if (Total > Room)
		{
			const float Scale = FMath::Max(Room / Total, 0.7f);
			Px *= Scale;
			Gap *= Scale;
		}
		float ItemX = X;
		C.Opacity = In;
		ResultsIndex = FMath::Clamp(ResultsIndex, 0, Items.Num() - 1);
		for (int32 Index = 0; Index < Items.Num(); ++Index)
		{
			const bool bSelected = Index == ResultsIndex;
			const FVector2D Size = C.Measure(Items[Index], EFont::Heading, Px, 3.f * S);
			AddMouseHit(ItemX - 24.f * S, Y - 10.f * S, Size.X + 48.f * S, Size.Y + 20.f * S, Index);
			if (bSelected)
			{
				C.Slant(ItemX - 20.f * S, Y - 4.f * S, Size.X + 40.f * S, Size.Y + 6.f * S, 10.f * S, WithAlpha(Vermilion, 0.9f), WithAlpha(Vermilion, 0.55f));
				C.Rect(ItemX - 20.f * S, Y + Size.Y + 4.f * S, Size.X + 34.f * S, 3.f * S, Gold);
			}
			const bool bNext = Items[Index] == NextLevelItem;
			C.Text(Items[Index], EFont::Heading, Px, ItemX, Y, bSelected ? Paper : WithAlpha(bNext ? Gold : PaperDim, bNext ? 0.95f : 0.75f), EAlign::Left, 3.f * S);
			ItemX += Size.X + Gap;
		}
		C.Opacity = 1.f;
	}
	DrawPrompts(C, bGamepad ? TEXT("{OPT} RETRY     {X} SELECT") : TEXT("{K:R} RETRY     {K:ENTER} SELECT"));
}

// ---- Mouse -------------------------------------------------------------------------------------

void ADodgeHUD::AddMouseHit(float X, float Y, float W, float H, int32 Index, int32 Part)
{
	MouseHits.Add({ FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + H)), Index, Part });
}

const ADodgeHUD::FMouseHit* ADodgeHUD::FindMouseHit(const FVector2D& Pos) const
{
	if (MouseHitScreen != GetScreen())
	{
		return nullptr; // The hits are from a screen that has just closed.
	}
	// The last added wins: arrows and slider segments are added over their rows.
	for (int32 Index = MouseHits.Num() - 1; Index >= 0; --Index)
	{
		if (MouseHits[Index].Box.IsInsideOrOn(Pos))
		{
			return &MouseHits[Index];
		}
	}
	return nullptr;
}

bool ADodgeHUD::SetMouseIndex(int32 Index)
{
	auto Set = [this](int32& Target, int32 Value)
	{
		if (Target == Value)
		{
			return false;
		}
		Target = Value;
		return true;
	};
	switch (GetScreen())
	{
	case EDodgeScreen::Title: return !bAttract && Set(TitleIndex, Index);
	case EDodgeScreen::Pause: return Set(PauseIndex, Index);
	case EDodgeScreen::Results: return Set(ResultsIndex, Index);
	case EDodgeScreen::Settings:
		if (Set(SettingsIndex, Index)) { ResetArmedTime = -100.0; return true; }
		return false;
	case EDodgeScreen::ProfileSelect:
		if (Set(SelectIndex, Index)) { DeleteArmedTime = -100.0; return true; }
		return false;
	case EDodgeScreen::NameEntry:
	{
		const bool bRow = Set(KeyRow, Index / 16);
		const bool bCol = Set(KeyCol, Index % 16);
		return bRow || bCol;
	}
	case EDodgeScreen::PracticeSetup: return Index != DrillsCardHit && Set(PracticeIndex, Index);
	case EDodgeScreen::PracticePause: return Set(PracticePauseIndex, Index);
	case EDodgeScreen::PracticePowers: return Set(PracticePowerIndex, Index);
	case EDodgeScreen::HeroSelect:
		// Hovering only lights a plate or a chevron: the figures move when the dais turns, so a click turns it.
		return Set(HeroHoverIndex, Index);
	default: return false;
	}
}

FString ADodgeHUD::ShowcaseMouseTest()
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
				const int32 Hovered = SettingsIndex;
				HandleMouseClick(Pos);
				Report += FString::Printf(TEXT("[row %d part %d at %.0f,%.0f: hovered %d] "), Index, Part, Pos.X, Pos.Y, Hovered);
				return;
			}
		}
		Report += FString::Printf(TEXT("[row %d part %d: no hit] "), Index, Part);
	};
	Click(3, MouseSliderPart + 4);
	Click(0, 1);
	const FDodgeSettingsData& Data = UDodgeSettingsSubsystem::Get(this);
	Report += FString::Printf(TEXT("master %.1f, camera %d, %d hits on screen %d"), Data.MasterVolume, Data.CameraStyle, MouseHits.Num(), static_cast<int32>(MouseHitScreen));
	return Report;
}

void ADodgeHUD::HandleMouseMove(const FVector2D& Pos)
{
	if (const FMouseHit* Hit = FindMouseHit(Pos))
	{
		if (SetMouseIndex(Hit->Index))
		{
			PlayUISound(false);
		}
	}
}

void ADodgeHUD::HandleMouseClick(const FVector2D& Pos)
{
	const EDodgeScreen Screen = GetScreen();
	FDodgeMenuInput Input;
	const FMouseHit* Hit = FindMouseHit(Pos);
	if (HandlePracticeClick(Hit, Pos))
	{
		return;
	}
	if (!Hit)
	{
		// Pages with nothing to pick close on a click (as Enter closes them); the title's "press any button" goes away.
		if ((Screen == EDodgeScreen::Title && bAttract) || Screen == EDodgeScreen::Controls || Screen == EDodgeScreen::Leaderboard)
		{
			Input.bConfirm = true;
			HandleMenuInput(Input);
		}
		return;
	}
	const int32 HitIndex = Hit->Index;
	const int32 Part = Hit->Part;
	SetMouseIndex(HitIndex);
	if (Screen == EDodgeScreen::HeroSelect)
	{
		HandleHeroClick(HitIndex);
		return;
	}
	if (Screen == EDodgeScreen::Settings && Part != 0)
	{
		if (Part >= MouseSliderPart)
		{
			// A slider segment: set the volume to it (the lit top segment again turns it down one, so 1 can go to mute).
			const FDodgeSettingsData& Data = UDodgeSettingsSubsystem::Get(this);
			const ESettingRow Row = SettingRows[FMath::Clamp(HitIndex, 0, SettingRowCount - 1)].Row;
			const float Value = Row == ESettingRow::Master ? Data.MasterVolume : Row == ESettingRow::Music ? Data.MusicVolume : Data.SfxVolume;
			const int32 Now = FMath::RoundToInt(Value * 10.f);
			int32 Target = Part - MouseSliderPart + 1;
			if (Target == Now)
			{
				Target -= 1;
			}
			ChangeSetting(HitIndex, Target - Now, false);
		}
		else
		{
			ChangeSetting(HitIndex, Part, true);
		}
		return;
	}
	if (Screen == EDodgeScreen::Title && Part != 0)
	{
		(Part < 0 ? Input.bLeft : Input.bRight) = true;
	}
	else
	{
		Input.bConfirm = true;
	}
	HandleMenuInput(Input);
}

// ---- Settings (settings + menus work) ----------------------------------------------------------------

void ADodgeHUD::HandleSettingsInput(const FDodgeMenuInput& Input)
{
	if (Input.bUp) { SettingsIndex = (SettingsIndex + SettingRowCount - 1) % SettingRowCount; ResetArmedTime = -100.0; PlayUISound(false); }
	if (Input.bDown) { SettingsIndex = (SettingsIndex + 1) % SettingRowCount; ResetArmedTime = -100.0; PlayUISound(false); }
	SettingsIndex = FMath::Clamp(SettingsIndex, 0, SettingRowCount - 1);
	const FSettingRowInfo& Info = SettingRows[SettingsIndex];
	if (Info.Kind != ESettingKind::Action)
	{
		if (Input.bLeft) { ChangeSetting(SettingsIndex, -1, false); }
		if (Input.bRight) { ChangeSetting(SettingsIndex, 1, false); }
		if (Input.bConfirm) { ChangeSetting(SettingsIndex, 1, true); }
	}
	else if (Input.bConfirm)
	{
		// Reset takes a second press.
		if (UINow() - ResetArmedTime < 2.5)
		{
			if (UDodgeSettingsSubsystem* Settings = UDodgeSettingsSubsystem::Find(this))
			{
				Settings->ResetToDefaults();
			}
			ResetArmedTime = -100.0;
			MenuFocusTime = UINow();
			PlayUISound(true);
		}
		else
		{
			ResetArmedTime = UINow();
			PlayUISound(false);
		}
	}
	if (Input.bBack || Input.bStart)
	{
		CloseScreen();
		PlayUISound(false);
	}
}

void ADodgeHUD::ChangeSetting(int32 RowIndex, int32 Delta, bool bWrap)
{
	UDodgeSettingsSubsystem* Settings = UDodgeSettingsSubsystem::Find(this);
	if (!Settings || RowIndex < 0 || RowIndex >= SettingRowCount)
	{
		return;
	}
	const FSettingRowInfo& Info = SettingRows[RowIndex];
	FDodgeSettingsData Data = Settings->GetData();
	const FDodgeSettingsData Before = Data;
	auto Step = [Delta, bWrap](int32 Index, int32 Count)
	{
		return bWrap ? (Index + Delta + Count) % Count : FMath::Clamp(Index + Delta, 0, Count - 1);
	};
	auto Volume = [Delta](float& Value) { Value = FMath::Clamp(FMath::RoundToFloat(Value * 10.f + Delta) / 10.f, 0.f, 1.f); };
	switch (Info.Row)
	{
	case ESettingRow::CameraStyle: Data.CameraStyle = static_cast<uint8>(Step(Data.CameraStyle, static_cast<int32>(EDodgeCameraStyle::Count))); break;
	case ESettingRow::Shake: Data.CameraShake = static_cast<uint8>(Step(Data.CameraShake, 4)); break;
	case ESettingRow::FOV: Data.FieldOfViewOffset = FOVSteps[Step(FOVStepIndex(Data.FieldOfViewOffset), 5)]; break;
	case ESettingRow::Master: Volume(Data.MasterVolume); break;
	case ESettingRow::Music: Volume(Data.MusicVolume); break;
	case ESettingRow::Sfx: Volume(Data.SfxVolume); break;
	case ESettingRow::Vibration: Data.bVibration = !Data.bVibration; break;
	case ESettingRow::Prompts: Data.ButtonPrompts = static_cast<uint8>(Step(Data.ButtonPrompts, 3)); break;
	case ESettingRow::BulletTime: Data.bBulletTime = !Data.bBulletTime; break;
	case ESettingRow::Graphics: Data.Graphics = static_cast<uint8>(Step(Data.Graphics, 3)); break;
	case ESettingRow::Display: Data.DisplayMode = static_cast<uint8>(Step(Data.DisplayMode, 2)); break;
	case ESettingRow::ShowFPS: Data.bShowFPS = !Data.bShowFPS; break;
	default: return;
	}
	const bool bSame = Data.CameraStyle == Before.CameraStyle && Data.CameraShake == Before.CameraShake && Data.FieldOfViewOffset == Before.FieldOfViewOffset
		&& Data.MasterVolume == Before.MasterVolume && Data.MusicVolume == Before.MusicVolume && Data.SfxVolume == Before.SfxVolume
		&& Data.bVibration == Before.bVibration && Data.ButtonPrompts == Before.ButtonPrompts && Data.bBulletTime == Before.bBulletTime
		&& Data.Graphics == Before.Graphics && Data.bShowFPS == Before.bShowFPS && Data.DisplayMode == Before.DisplayMode;
	if (bSame)
	{
		return; // At the end of a slider or a list: nothing changed.
	}
	Settings->SetData(Data);
	MenuFocusTime = UINow();
	// Sound after the change, so a volume change is heard at the new level; vibration turned on says so.
	PlayUISound(true);
	if (Info.Row == ESettingRow::Vibration && Data.bVibration)
	{
		if (ADodgePlayerController* Controller = GetDodgeController())
		{
			Controller->Rumble(0.5f, 0.25f);
		}
	}
}

void ADodgeHUD::DrawSettings(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad)
{
	const float S = C.S;
	const float Now = static_cast<float>(UINow());
	const float Age = static_cast<float>(UINow() - ScreenOpenTime);
	const float Appear = EaseOutCubic(Age / 0.3f);
	const FDodgeSettingsData& Data = UDodgeSettingsSubsystem::Get(this);
	SettingsIndex = FMath::Clamp(SettingsIndex, 0, SettingRowCount - 1);
	const ESettingRow Focus = SettingRows[SettingsIndex].Row;
	const bool bCameraRow = Focus == ESettingRow::CameraStyle || Focus == ESettingRow::FOV || Focus == ESettingRow::Shake;

	// The list sits on a dark panel on the left; the rest of the screen stays clear, so the camera behind shows
	// the chosen style as it changes.
	C.Rect(0.f, 0.f, C.W, C.H, WithAlpha(Ink, 0.22f * Appear));
	C.RectH(0.f, 0.f, C.W * 0.56f, C.H, WithAlpha(Ink, 0.86f * Appear), WithAlpha(Ink, 0.f));
	C.Vignette(WithAlpha(Ink, 0.45f * Appear), 360.f * S);

	const float X = PageLeft * S;
	DrawHeading(C, TEXT("OPTIONS"), TEXT("SETTINGS"), X, 70.f * S, Appear);

	const float ListW = 760.f * S;
	const float RowH = 44.f * S;
	const float SectionH = 36.f * S;
	const float ValueRight = X + ListW - 20.f * S;
	const float ValueMid = X + ListW - 170.f * S;
	float Y = 228.f * S;

	// Where each row sits (sections take a little room above their first row).
	float RowYs[SettingRowCount];
	for (int32 Index = 0; Index < SettingRowCount; ++Index)
	{
		if (SettingRows[Index].Section[0] != 0)
		{
			Y += SectionH;
		}
		if (SettingRows[Index].Row == ESettingRow::Reset)
		{
			Y += 14.f * S;
		}
		RowYs[Index] = Y;
		Y += RowH;
	}

	// The highlight glides to the row.
	if (MenuFocusRow != SettingsIndex)
	{
		MenuFocusRow = SettingsIndex;
		MenuFocusTime = UINow();
	}
	const float TargetY = RowYs[SettingsIndex];
	MenuHighlightY = MenuHighlightY < 0.f ? TargetY : FMath::FInterpTo(MenuHighlightY, TargetY, UIDelta, 20.f);
	const float FocusAge = static_cast<float>(UINow() - MenuFocusTime);
	const float Flash = 1.f - EaseOutCubic(FocusAge / 0.35f);
	C.Opacity = Appear;
	C.Slant(X - 30.f * S, MenuHighlightY + 4.f * S, ListW + 40.f * S, RowH - 8.f * S, 10.f * S, WithAlpha(Mix(Vermilion, Gold, 0.35f * Flash), 0.85f),
		WithAlpha(Vermilion, 0.12f));
	C.Rect(X - 30.f * S, MenuHighlightY + 4.f * S, 3.f * S, RowH - 8.f * S, Gold);
	C.Diamond(FVector2D(X - 50.f * S, MenuHighlightY + RowH * 0.5f), 6.f * S * (1.f + 0.4f * Flash), 8.f * S * (1.f + 0.4f * Flash), Gold);
	C.Opacity = 1.f;

	for (int32 Index = 0; Index < SettingRowCount; ++Index)
	{
		const FSettingRowInfo& Info = SettingRows[Index];
		const float In = EaseOutCubic((Age - 0.04f - Index * 0.025f) / 0.3f) * Appear;
		const float Slide = (1.f - In) * -24.f * S;
		const bool bSelected = Index == SettingsIndex;
		const float RY = RowYs[Index];
		C.Opacity = In;
		if (Info.Section[0] != 0)
		{
			const float SY = RY - SectionH + 10.f * S;
			const FVector2D Size = C.Text(Info.Section, EFont::Heading, 16.f * S, X + Slide, SY, Gold, EAlign::Left, 5.f * S, 1.f, 0.5f);
			C.RectH(X + Slide + Size.X + 16.f * S, SY + Size.Y * 0.5f, ListW - Size.X - 16.f * S, 1.f * S, WithAlpha(Gold, 0.45f), WithAlpha(Gold, 0.f));
		}
		// The mouse: the whole row picks it; a choice's left and right halves step it; a slider's segments set it.
		AddMouseHit(X - 40.f * S, RY, ListW + 50.f * S, RowH, Index);
		if (Info.Kind == ESettingKind::Choice)
		{
			AddMouseHit(ValueMid - 160.f * S, RY, 160.f * S, RowH, Index, -1);
			AddMouseHit(ValueMid, RY, 160.f * S, RowH, Index, 1);
		}
		const float TextY = RY + (RowH - 28.f * S * 1.2f) * 0.5f;
		const float Nudge = bSelected ? 10.f * S * EaseOutBack(FocusAge / 0.25f, 2.f) : 0.f;
		const FLinearColor LabelColor = bSelected ? Paper : WithAlpha(PaperDim, 0.85f);
		C.Text(Info.Label, EFont::Heading, 28.f * S, X + Slide + Nudge, TextY, LabelColor, EAlign::Left, 2.5f * S, 1.f, bSelected ? 1.f : 0.6f);

		const float Mid = RY + RowH * 0.5f;
		const FLinearColor ValueColor = bSelected ? Paper : WithAlpha(Paper, 0.78f);
		switch (Info.Kind)
		{
		case ESettingKind::Choice:
		{
			int32 Current = 0, Count = 1;
			ChoiceState(Data, Info.Row, Current, Count);
			const FString Value = SettingValueText(Data, Info.Row);
			const float Pop = bSelected ? 1.f + 0.12f * (1.f - EaseOutBack(FocusAge / 0.25f, 2.f)) : 1.f;
			C.Text(Value, EFont::Heading, 25.f * S, ValueMid, Mid - 17.f * S, ValueColor, EAlign::Center, 2.f * S, Pop, bSelected ? 1.f : 0.5f);
			// Pips under the value: one per option, the current one lit.
			const float PipGap = 14.f * S;
			const float PipLeft = ValueMid - (Count - 1) * PipGap * 0.5f;
			for (int32 Pip = 0; Pip < Count; ++Pip)
			{
				const bool bOn = Pip == Current;
				C.Rect(PipLeft + Pip * PipGap - (bOn ? 5.f : 3.f) * S, Mid + 14.f * S, (bOn ? 10.f : 6.f) * S, 2.f * S,
					bOn ? (bSelected ? Gold : WithAlpha(Gold, 0.7f)) : WithAlpha(PaperDim, 0.35f));
			}
			if (bSelected)
			{
				const float Breathe = 3.f * S * FMath::Sin(Now * 5.f);
				Chevron(C, FVector2D(ValueMid - 135.f * S - FMath::Abs(Breathe), Mid), 11.f * S, -1, Gold);
				Chevron(C, FVector2D(ValueMid + 135.f * S + FMath::Abs(Breathe), Mid), 11.f * S, 1, Gold);
			}
			break;
		}
		case ESettingKind::Slider:
		{
			const float Value = Info.Row == ESettingRow::Master ? Data.MasterVolume : Info.Row == ESettingRow::Music ? Data.MusicVolume : Data.SfxVolume;
			const int32 Lit = FMath::RoundToInt(Value * 10.f);
			const float SegW = 19.f * S;
			const float SegGap = 4.f * S;
			const float BarLeft = ValueMid - (10.f * SegW + 9.f * SegGap) * 0.5f - 10.f * S;
			for (int32 Seg = 0; Seg < 10; ++Seg)
			{
				AddMouseHit(BarLeft + Seg * (SegW + SegGap) - SegGap * 0.5f, RY, SegW + SegGap, RowH, Index, MouseSliderPart + Seg);
				const bool bOn = Seg < Lit;
				const float SegH = (8.f + Seg * 1.6f) * S;
				const FLinearColor On = Mix(GoldDeep, Gold, Seg / 9.f);
				C.Rect(BarLeft + Seg * (SegW + SegGap), Mid + 9.f * S - SegH, SegW, SegH,
					bOn ? WithAlpha(On, bSelected ? 1.f : 0.75f) : WithAlpha(PaperDim, 0.18f));
			}
			C.Text(Value <= 0.f ? FString(TEXT("MUTE")) : SettingValueText(Data, Info.Row), EFont::Display, 24.f * S, ValueRight, Mid - 16.f * S,
				Value <= 0.f ? WithAlpha(Vermilion, 0.9f) : ValueColor, EAlign::Right);
			break;
		}
		case ESettingKind::Toggle:
		{
			const bool bOn = SettingValueText(Data, Info.Row) == TEXT("ON");
			const float PillW = 150.f * S;
			const float PillH = 30.f * S;
			const float PillX = ValueMid - PillW * 0.5f;
			C.RoundRect(PillX, Mid - PillH * 0.5f, PillW, PillH, PillH * 0.5f, WithAlpha(Ink, 0.75f));
			const float KnobX = bOn ? PillX + PillW * 0.5f : PillX;
			C.RoundRect(KnobX + 2.f * S, Mid - PillH * 0.5f + 2.f * S, PillW * 0.5f - 4.f * S, PillH - 4.f * S, PillH * 0.5f - 2.f * S,
				bOn ? WithAlpha(Jade, bSelected ? 0.95f : 0.7f) : WithAlpha(PaperDim, bSelected ? 0.55f : 0.35f));
			C.Text(TEXT("OFF"), EFont::Heading, 16.f * S, PillX + PillW * 0.25f, Mid - 10.f * S, bOn ? WithAlpha(PaperDim, 0.6f) : Ink, EAlign::Center, 2.f * S, 1.f, 0.f);
			C.Text(TEXT("ON"), EFont::Heading, 16.f * S, PillX + PillW * 0.75f, Mid - 10.f * S, bOn ? Ink : WithAlpha(PaperDim, 0.6f), EAlign::Center, 2.f * S, 1.f, 0.f);
			break;
		}
		case ESettingKind::Action:
		{
			const bool bArmed = bSelected && UINow() - ResetArmedTime < 2.5;
			if (bArmed)
			{
				C.Text(bGamepad ? TEXT("PRESS {X} AGAIN") : TEXT("PRESS {K:ENTER} AGAIN"), EFont::Heading, 20.f * S, ValueRight, Mid - 12.f * S, Gold, EAlign::Right, 2.f * S);
			}
			break;
		}
		}
		C.Opacity = 1.f;
	}

	// The highlighted setting, explained, in a card at the bottom right; over it, a tag while the camera previews.
	{
		const float CardW = 600.f * S;
		const float CardX = C.W - Margin * S - CardW + (1.f - Appear) * 40.f * S;
		const FString Desc = SettingDescription(Data, Focus);
		const TArray<FString> Lines = WrapText(C, Desc, EFont::Medium, 21.f * S, CardW - 56.f * S);
		const float CardH = 92.f * S + Lines.Num() * 28.f * S;
		const float CardY = C.H - Margin * S - 70.f * S - CardH;
		const float In = EaseOutCubic((Age - 0.1f) / 0.3f);
		C.Opacity = In;
		C.SoftRect(CardX, CardY, CardW, CardH, WithAlpha(Ink, 0.72f), 18.f * S);
		C.Rect(CardX, CardY, 3.f * S, CardH, Vermilion);
		C.Text(SettingRows[SettingsIndex].Label, EFont::Heading, 16.f * S, CardX + 28.f * S, CardY + 20.f * S, Gold, EAlign::Left, 5.f * S);
		const FString Value = Focus == ESettingRow::Reset ? FString(TEXT("DEFAULTS")) : SettingValueText(Data, Focus);
		const float ValueIn = EaseOutCubic(FocusAge / 0.25f);
		C.Text(Value, EFont::DisplayItalic, 32.f * S, CardX + 26.f * S + (1.f - ValueIn) * 14.f * S, CardY + 42.f * S, WithAlpha(Paper, ValueIn), EAlign::Left, 2.f * S);
		for (int32 Line = 0; Line < Lines.Num(); ++Line)
		{
			C.Text(Lines[Line], EFont::Medium, 21.f * S, CardX + 28.f * S, CardY + 88.f * S + Line * 28.f * S, WithAlpha(PaperDim, 0.95f));
		}
		if (bCameraRow)
		{
			const float Blink = 0.55f + 0.45f * FMath::Sin(Now * 4.f);
			const FVector2D Tag = C.Measure(TEXT("LIVE PREVIEW"), EFont::Heading, 16.f * S, 4.f * S);
			const float TagX = CardX + CardW - Tag.X - 10.f * S;
			C.Disc(FVector2D(TagX - 16.f * S, CardY - 22.f * S), 5.f * S, WithAlpha(Vermilion, Blink), 16);
			C.Text(TEXT("LIVE PREVIEW"), EFont::Heading, 16.f * S, TagX, CardY - 33.f * S, WithAlpha(Paper, 0.9f), EAlign::Left, 4.f * S);
		}
		C.Opacity = 1.f;
	}

	DrawPrompts(C, bGamepad ? TEXT("{DPAD} CHANGE     {X} SELECT     {O} BACK") : TEXT("{K:\u2190}{K:\u2192} CHANGE     {K:ENTER} SELECT     {K:ESC} BACK"));
}
