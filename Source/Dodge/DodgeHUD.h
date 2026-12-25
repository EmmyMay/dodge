#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "DodgeHUD.generated.h"

class FDodgeCanvas;
class ADodgeGameMode;
class ADodgeCharacter;
class ADodgePlayerController;
class UPostProcessComponent;
class ADodgeHeroStage;
struct FDodgeScoreEvent;
enum class EDodgePower : uint8;

/** The full-screen pages the HUD can show over the game. */
enum class EDodgeScreen : uint8
{
	None,
	Title,         // Before the first round: the name, the menu and the profile card.
	Pause,         // The game is paused.
	Controls,      // Every move, in cards.
	Profile,       // Lifetime stats and badges.
	ProfileSelect, // Pick, make or delete a profile.
	NameEntry,     // A letter grid for a profile name.
	Leaderboard,   // The local top 10.
	Results,       // The end of a round: stats, grade, XP, badges, placement.
	Settings,      // Camera style, audio, controls, graphics (DodgeSettings.h); the camera previews live behind it.
	// Practice (24 Dec 2026, DodgeHUDPractice.cpp).
	PracticeSetup,  // The level, the threats and the training aids; START PRACTICE.
	PracticePause,  // Practice's own pause menu.
	PracticePowers, // Any power-up, on demand.
	PracticeDrills, // Every move and combo, ticked off as it is done in practice.
	// Heroes (25 Dec 2026, DodgeHUDHeroes.cpp).
	HeroSelect,     // PLAY opens it: James, Kaede or Tsuki, the hero turning live behind the card.
};

/** One frame of menu input, gathered by the player controller from the keyboard and the gamepad. */
struct FDodgeMenuInput
{
	bool bUp = false;
	bool bDown = false;
	bool bLeft = false;
	bool bRight = false;
	/** Cross, Enter, Space. */
	bool bConfirm = false;
	/** Circle, Esc. */
	bool bBack = false;
	/** Options, touchpad, P: start, resume, retry, done. */
	bool bStart = false;
	/** Triangle, Tab: a screen's second action (switch profile, space in names, device in controls). */
	bool bAlt1 = false;
	/** Square, Backspace, Delete, R: a screen's third action (rename, delete). */
	bool bAlt2 = false;
	/** A letter, digit or space typed on the keyboard (name entry only), or 0. */
	TCHAR Typed = 0;
};

/**
 * Everything on screen: the in-play HUD (lives and Focus top left, wave and clock top centre, score and multiplier
 * top right, power-ups bottom left, banners, callouts and pop-ups), and the menus (title, pause, controls,
 * profile, leaderboard, name entry, results). Drawn on the canvas in the style of DodgeUIStyle.h.
 * The menus live in DodgeHUDMenus.cpp; the player controller feeds them input through HandleMenuInput.
 */
UCLASS()
class DODGE_API ADodgeHUD : public AHUD
{
	GENERATED_BODY()

public:
	ADodgeHUD();

	virtual void DrawHUD() override;
	virtual void BeginPlay() override;

	// ---- Menus ----
	bool IsMenuOpen() const { return Stack.Num() > 0; }
	EDodgeScreen GetScreen() const { return Stack.Num() > 0 ? Stack.Last() : EDodgeScreen::None; }
	/** Name entry is open: letters type instead of moving the cursor. */
	bool WantsTextInput() const { return GetScreen() == EDodgeScreen::NameEntry; }
	void OpenScreen(EDodgeScreen Screen);
	void CloseScreen();
	void CloseAllScreens();
	void HandleMenuInput(const FDodgeMenuInput& Input);
	/** The pointer moved to Pos (viewport pixels): the menu item under it is highlighted. */
	void HandleMouseMove(const FVector2D& Pos);
	/** A left click at Pos: the item under it is picked; on a setting's value its left or right half steps it. */
	void HandleMouseClick(const FVector2D& Pos);
	/** Practice is running (see ADodgeGameMode::IsPractice). */
	bool IsPractising() const;
	/** Back from practice to the title menu. */
	void ReturnToTitleMenu();

	// ---- Showcase helpers (for -DodgeUI screenshots) ----
	void ShowcaseSetName(const FString& Name);
	void ShowcaseSkipResults(float Seconds);
	void ShowcaseHighScore() { bHighScoreShown = true; HighScoreTime = UINow(); }
	/** The title's "press any button" state: shown for screenshots (it is skipped in showcase runs otherwise). */
	void ShowcaseAttract(bool bOn);
	/** Puts the settings page's highlight on a row (by index). */
	void ShowcaseSettingsRow(int32 Row) { SettingsIndex = Row; MenuFocusTime = UINow(); }
	/** On the settings page: hovers and clicks MASTER VOLUME's fifth segment, then CAMERA STYLE's right arrow. Says what happened. */
	FString ShowcaseMouseTest();
	/** On the practice setup page: hovers and clicks THROW RATE's right half, then the FUMA toggle twice. Says what happened. */
	FString ShowcasePracticeMouseTest();
	/** On the hero select page: hovers Kaede's tab (the preview changes to her), then Tsuki's. Says what happened. */
	FString ShowcaseHeroMouseTest();
	/** The button prompts to draw: the player's setting, or the device last touched. */
	bool UsePadPrompts() const;

private:
	// ---- Frame ----
	/** Seconds on a clock that runs while paused and in slow motion (the world's real time). */
	double UINow() const;
	float UIDelta = 0.f;
	double LastDrawTime = -1.0;

	// ---- In-play HUD (DodgeHUD.cpp) ----
	void DrawPlayHUD(FDodgeCanvas& C, const ADodgeGameMode* GameMode, const ADodgeCharacter* Player, const ADodgePlayerController* Controller, bool bGamepad);
	void DrawScreenEffects(FDodgeCanvas& C, const ADodgeCharacter* Player, const ADodgePlayerController* Controller);
	void DrawLivesAndFocus(FDodgeCanvas& C, const ADodgeCharacter* Player, const ADodgePlayerController* Controller);
	void DrawWaveClock(FDodgeCanvas& C, const ADodgeGameMode* GameMode);
	void DrawScore(FDodgeCanvas& C, const ADodgeGameMode* GameMode);
	/**
	 * The callout lane: one main line (a move's name, a rating, a power-up) and at most one small line under it (the
	 * points), in a fixed spot under the wave clock, never over the player or the weapons. The newest moment replaces
	 * the one before (a big one holds a moment first); a move and the rating it earns share the line (BACKFLIP KICK,
	 * a middle dot, PERFECT). bPoints false: no points line (practice, trailer frames).
	 */
	void DrawCallouts(FDodgeCanvas& C, TConstArrayView<FDodgeScoreEvent> Events, bool bPoints);
	void DrawPowerCards(FDodgeCanvas& C, const ADodgeGameMode* GameMode, const ADodgeCharacter* Player, const ADodgePlayerController* Controller);
	void DrawWaveBanner(FDodgeCanvas& C, const ADodgeGameMode* GameMode);
	void DrawHighScoreMoment(FDodgeCanvas& C);
	void DrawHints(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad);
	void DrawThreatArrows(FDodgeCanvas& C);
	void DrawPickupLabels(FDodgeCanvas& C);
	/** The level-clear celebration's overlay: letterbox, stamped title, stars landing, the score counting up. */
	void DrawVictory(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad);
	/** Watches the score keeper for new events: power-ups announced, score pops, the high-score moment. */
	void TrackEvents(const ADodgeGameMode* GameMode);

	struct FActivePower
	{
		EDodgePower Power;
		/** Seconds left; negative for a stored power with no timer (Thunder Clap: it waits for its button). */
		float Seconds;
		int32 Charges;
	};
	void GatherActivePowers(const ADodgeGameMode* GameMode, const ADodgeCharacter* Player, const ADodgePlayerController* Controller, TArray<FActivePower>& Out);

	// ---- Menus (DodgeHUDMenus.cpp) ----
	void DrawMenus(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad);
	void DrawBackdrop(FDodgeCanvas& C, float Amount, bool bLeftWeighted);
	void DrawTitle(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad);
	void DrawPause(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad);
	void DrawControls(FDodgeCanvas& C, bool bGamepad);
	void DrawProfile(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad);
	void DrawProfileSelect(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad);
	void DrawNameEntry(FDodgeCanvas& C, bool bGamepad);
	void DrawLeaderboard(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad);
	void DrawResults(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad);
	void DrawSettings(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad);
	/** The DODGE logo: layered letters, a brush-stroke swash, a shine that passes now and then. Returns its size. */
	FVector2D DrawLogo(FDodgeCanvas& C, float X, float Y, float Px, float Age, float Alpha);
	void HandleSettingsInput(const FDodgeMenuInput& Input);
	/** Changes the highlighted setting by Delta steps (wrapping for choices, clamped for sliders). */
	void ChangeSetting(int32 Row, int32 Delta, bool bWrap);
	/** The small frame-rate counter (settings: SHOW FPS). */
	void DrawFrameRate(FDodgeCanvas& C);
	/** A vertical list of menu items at X, Y; returns the bottom. */
	float DrawMenuList(FDodgeCanvas& C, const TArray<FString>& Items, int32 Selected, float X, float Y, float Appear);
	/** Button prompts along the bottom right, for example "{X} SELECT   {O} BACK". */
	void DrawPrompts(FDodgeCanvas& C, const FString& Prompts);
	/** The active profile in a small card: emblem with the level, name, rank and XP bar. */
	void DrawProfileCard(FDodgeCanvas& C, float X, float Y, float CardW, float Appear);
	/** The hexagon emblem with a level number in it. */
	void DrawLevelEmblem(FDodgeCanvas& C, const FVector2D& Centre, float Radius, int32 Level, float Alpha);
	/** A screen's heading: a tracked gold label over a big title, left-aligned at X. */
	void DrawHeading(FDodgeCanvas& C, const FString& Label, const FString& Title, float X, float Y, float Appear);
	void DrawGradeStamp(FDodgeCanvas& C, const FString& Grade, const FVector2D& Centre, float Size, float Age);

	// ---- Mouse: where each menu item was drawn this frame ----
	struct FMouseHit
	{
		FBox2D Box;
		/** The item: its index in the screen's list (name entry: row x 16 + column). */
		int32 Index;
		/** 0 the item itself; -1 or 1 step left or right; MouseSliderPart + n a volume slider's segment n. */
		int32 Part;
	};
	static constexpr int32 MouseSliderPart = 100;
	TArray<FMouseHit> MouseHits;
	EDodgeScreen MouseHitScreen = EDodgeScreen::None;
	void AddMouseHit(float X, float Y, float W, float H, int32 Index, int32 Part = 0);
	const FMouseHit* FindMouseHit(const FVector2D& Pos) const;
	/** Highlights item Index on the open screen; true if that changed the highlight. */
	bool SetMouseIndex(int32 Index);

	// ---- Practice (DodgeHUDPractice.cpp) ----
	void DrawPracticeSetup(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad);
	void DrawPracticePause(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad);
	void DrawPracticePowers(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad);
	void DrawPracticeDrills(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad);
	/** In play: the PRACTICE pill top centre, the close-call meter top right, the drill just done. */
	void DrawPracticeHUD(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad);
	void DrawCloseCallMeter(FDodgeCanvas& C, const ADodgeGameMode* GameMode);
	/** Menu input for the practice pages; true if the open screen was one of them. */
	bool HandlePracticeInput(const FDodgeMenuInput& Input);
	/** Changes setup row Row by Delta (wrapping for choices when bWrap; toggles flip). */
	void ChangePracticeOption(int32 Row, int32 Delta, bool bWrap);
	void ActivatePracticePauseItem(int32 Index);
	TArray<FString> GetPracticePauseItems(const ADodgeGameMode* GameMode) const;
	void GivePracticePower(int32 Index);
	/** The GIVE POWER-UP page's Triangle (Tab) or a card's DROPS tag: whether that power-up drops in (one stays on). */
	void TogglePracticeDrop(int32 Index);
	/** A mouse click on a practice page; true if it was one. */
	bool HandlePracticeClick(const FMouseHit* Hit, const FVector2D& Pos);
	/** The mouse hit on the setup page that opens the drills (its summary card). */
	static constexpr int32 DrillsCardHit = 1000;
	int32 PracticeIndex = 0;
	int32 PracticePauseIndex = 0;
	int32 PracticePowerIndex = 0;
	/** -1 follow the device, 0 keyboard, 1 gamepad: which prompts the drills page shows. */
	int32 DrillsDevice = -1;
	/** A refusal (the last weapon, Ice Skates on level 1) shakes the row: when. */
	double PracticeRefuseTime = -100.0;
	/** The last refusal on the GIVE POWER-UP page was the last DROPS tag (not a power-up that can't be given). */
	bool bPracticeRefusedDrop = false;

	// ---- Heroes (DodgeHUDHeroes.cpp) ----
	void DrawHeroSelect(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad);
	void HandleHeroSelectInput(const FDodgeMenuInput& Input);
	/** Highlights hero Index and shows them live behind the page (not remembered until confirmed). */
	void PreviewHero(int32 Index);
	/** The hero under the cursor is picked (remembered in the profile) and the round starts. */
	void ConfirmHero();
	/** The hero art's prompt and cooldown under the Focus bar, in play. */
	void DrawHeroArtPrompt(FDodgeCanvas& C, const ADodgeCharacter* Player, float X, float Y);
	/** The START button's mouse hit on the hero page (the tabs are 0 to 2). */
	static constexpr int32 HeroConfirmHit = 3;
	int32 HeroSelectIndex = 0;
	/** The session's hero when the page opened: back restores it. */
	int32 HeroSelectOpenHero = 0;
	double HeroChangeTime = -100.0;
	/** The figure under the mouse on the stage (-1 none): its name plate lights; a click picks it. */
	int32 HeroHoverIndex = -1;
	/** Triangle / Tab: the long explanation of the hero's gift, weakness and Kick Back over the cards. */
	bool bHeroDetails = false;
	/** The mouse hits of the stage's figures are 0 to 2, START is HeroConfirmHit; the chevrons: */
	static constexpr int32 HeroPrevHit = 10;
	static constexpr int32 HeroNextHit = 11;
	/** A click on the hero page (figures, chevrons, START). */
	void HandleHeroClick(int32 HitIndex);
	/** Raises the stage while the hero page is up before a round, and takes it down after. */
	void UpdateHeroStage();
	UPROPERTY(Transient)
	TObjectPtr<ADodgeHeroStage> HeroStage;

	/** The title's PLAY, after the hero is picked: the chosen level, straight into the round. */
	void StartFromTitle();
	void ActivateTitleItem(int32 Index);
	void ActivatePauseItem(int32 Index);
	void ActivateResultsItem(int32 Index);
	/** The results screen's choices: NEXT LEVEL first after a clear with a level after this one, then the rest. */
	TArray<FString> GetResultsItems(const ADodgeGameMode* GameMode) const;
	/** The perks section of the profile page, in the box at X, Y. */
	void DrawPerks(FDodgeCanvas& C, int32 Level, float X, float Y, float W, float Appear);
	void HandleNameEntry(const FDodgeMenuInput& Input);
	void ConfirmName();
	void PlayUISound(bool bConfirm);

	ADodgeGameMode* GetDodgeGameMode() const;
	ADodgePlayerController* GetDodgeController() const;

	TArray<EDodgeScreen> Stack;
	double ScreenOpenTime = 0.0;
	bool bResultsOpened = false;
	double ResultsOpenTime = 0.0;
	int32 TitleIndex = 0;
	/** The level the title's PLAY starts (0: not chosen yet, which means the level loaded now). */
	int32 TitleLevel = 0;
	int32 PauseIndex = 0;
	int32 ResultsIndex = 0;
	int32 BadgeIndex = 0;
	int32 SelectIndex = 0;
	double DeleteArmedTime = -100.0;
	int32 KeyRow = 0;
	int32 KeyCol = 0;
	FString NameBuffer;
	bool bNameIsRename = false;
	/** -1 follow the device, 0 keyboard, 1 gamepad: which controls the controls page shows. */
	int32 ControlsDevice = -1;
	/** Where the selection highlight is drawn (eases toward the selected row). */
	float MenuHighlightY = -1.f;
	/** When the highlighted row last changed (the focused item's little slide and flash). */
	double MenuFocusTime = -100.0;
	int32 MenuFocusRow = -1;
	// ---- Settings page and title attract (settings + menus work) ----
	int32 SettingsIndex = 0;
	double ResetArmedTime = -100.0;
	/** The title's "press any button" state is up (the first title of a session), and when it was put away. */
	bool bAttract = false;
	double AttractEndTime = -100.0;
	/** When the title was first opened (the logo's entrance). */
	double TitleOpenTime = -100.0;
	float SmoothedFPS = 0.f;

	// ---- Play state for animation ----
	double DisplayedScore = 0.0;
	int32 LastScore = 0;
	double ScorePopTime = -100.0;
	int32 LastMultiplier = 1;
	double MultiplierPopTime = -100.0;
	int32 LastSerial = 0;
	EDodgePower AnnouncedPower;
	FString AnnounceTitle;
	FString AnnounceDetail;
	FLinearColor AnnounceColor = FLinearColor::White;
	double AnnounceTime = -100.0;
	/** The perk the announced power-up has at the player's level, as "12s" -> "14s" (empty: none yet). */
	FString AnnouncePerkFrom;
	FString AnnouncePerkTo;
	bool bRoundBestCaptured = false;
	int32 RoundStartBest = 0;
	bool bHighScoreShown = false;
	double HighScoreTime = -100.0;
	double LivesPopTime = -100.0;
	int32 LastLives = -1;
	/** The longest time each power-up has had left (its full length), and when each was first seen active. */
	static constexpr int32 MaxPowerKinds = 16; // At least EDodgePower::Count (checked in DodgeHUD.cpp).
	float PowerFullSeconds[MaxPowerKinds] = {};
	double PowerSince[MaxPowerKinds] = {};
	double PlayStartTime = -1.0;
	/** Eased 0..1: how far into the Focus look (blue edges, letterbox) the screen is. */
	float FocusBlend = 0.f;
	float LetterboxBlend = 0.f;
	/** Super Speed's speed lines and Still Water's frosted edges, eased in and out. */
	float SpeedLineBlend = 0.f;
	float StillWaterBlend = 0.f;
	float WaveBannerAlpha = 0.f;
	/** How much of the NEW HIGH SCORE moment shows this frame (it shares the callout lane, and wins it). */
	float HighScoreAlpha = 0.f;

	/** A real blur behind the pause menu: depth of field focused right at the lens, faded in while paused. */
	UPROPERTY(Transient)
	TObjectPtr<UPostProcessComponent> PauseBlur;
	float PauseBlurWeight = 0.f;
};
