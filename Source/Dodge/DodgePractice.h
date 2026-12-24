#pragma once

// Practice mode (24 Dec 2026): the options chosen on the PRACTICE SETUP screen, kept for the session, and the move
// drills (a checklist of every move and combo, ticked off as they are done in practice and saved per profile).
// The game mode runs practice (DodgeGameModePractice.cpp), the HUD draws its screens (DodgeHUDPractice.cpp).
// Nothing done in practice counts: no score, XP, stats, badges or leaderboard (see Docs/Scoring.md).

#include "CoreMinimal.h"

enum class EDodgeProjectileType : uint8;

/** What practice throws at you and how it helps. One copy for the whole session (DodgePractice::Options()). */
struct FDodgePracticeOptions
{
	/** 1 to ADodgeGameMode::LevelCount; 0 until the setup screen first opens (then: the level loaded). */
	int32 Level = 0;
	/** The ninjas throw at all (B / the touchpad toggles it in practice). */
	bool bThrowing = true;
	/** Which weapons come. At least one stays on. */
	bool bShuriken = true;
	bool bKunai = true;
	bool bSkimmer = true;
	bool bFuma = true;
	/** 0 slow, 1 normal, 2 fast, 3 frantic (see GetDifficulty). */
	int32 Rate = 1;
	/** Index into GetNinjaChoices(): 1, 2, 4 or all 8 throwers. */
	int32 Ninjas = 3;
	/** Level 2's falling icicles. */
	bool bIcicles = true;
	/** 0 full speed, 1 75%, 2 50%: the whole game, James too. */
	int32 Speed = 0;
	/** Hits still land (the stagger, the sparks) but take no life. */
	bool bNoDamage = false;
	/** The Focus meter never drains. */
	bool bUnlimitedFocus = false;
	/** The close-call meter top right: how near each blade passed, in cm. */
	bool bCloseCallMeter = true;

	static constexpr int32 RateCount = 4;
	static constexpr int32 NinjaChoiceCount = 4;
	static constexpr int32 SpeedCount = 3;

	/** The wave difficulty the throws use (the real waves run 0 to 0.95): slow 0.05, normal 0.35, fast 0.65, frantic 0.95. */
	float GetDifficulty() const;
	/** 1, 2, 4 or 8 throwers. */
	int32 GetNinjaCount() const;
	static int32 GetNinjaChoice(int32 Index);
	/** 1, 0.75 or 0.5. */
	float GetTimeScale() const;
	bool AllowsWeapon(EDodgeProjectileType Type) const;
	int32 CountWeapons() const;
	/** One of the allowed weapons, at random (Roll in 0..1), weighted like the real waves (fuma rarer). */
	EDodgeProjectileType PickWeapon(float Roll) const;

	static const TCHAR* GetRateName(int32 Rate);
	static const TCHAR* GetSpeedName(int32 Speed);
};

/** One close pass seen by the close-call meter. */
struct FDodgePracticePass
{
	/** cm from the blade to the body at its closest; < 0 when it hit. */
	float Gap = 0.f;
	bool bHit = false;
	bool bIcicle = false;
	/** World real seconds, for the HUD's animation. */
	double RealTime = 0.0;
};

namespace DodgePractice
{
	/** The session's practice options (not saved: they last until the game is closed). */
	FDodgePracticeOptions& Options();

	// ---- Move drills ----
	/** Every move and combo, in checklist order. The order is saved (bit i of the profile's PracticeDrillsMask): only add at the end. */
	enum class EDrill : uint8
	{
		Jump, FrontFlip, BackFlip, ButterflyTwist, FrontSomersault, BackSomersault, SideSomersault, TwistFlip, StylishFlip, AerialEvade, Focus,
		Roll, Slide, Duck, Cartwheel, Slip, SwayBack, Taunt,
		StandSway, Moonwalk, MatrixLean, BobWeave, TuckHop, ReadTheBlade,
		Hurricane, Crescent, Butterfly, FlipKick, JumpBack, FlipUppercut, BicycleKick, SpinBackKick,
		Count
	};
	constexpr int32 DrillCount = static_cast<int32>(EDrill::Count);
	static_assert(DrillCount <= 63, "Drills are bits of an int64");
	/** The bits a profile may have set. */
	constexpr int64 AllDrillsMask = (int64(1) << DrillCount) - 1;

	/** A drill as listed: its group (the card it is on), name, and the button prompt for the pad and the keyboard. */
	struct FDrillInfo
	{
		EDrill Drill;
		const TCHAR* Group;
		const TCHAR* Name;
		const TCHAR* Pad;
		const TCHAR* Key;
	};
	const FDrillInfo& GetDrill(int32 Index);
	int64 DrillBit(EDrill Drill);
	/** How many bits of Mask are drills. */
	int32 CountDone(int64 Mask);

	/** Checks the options' helpers and the drill table; logs "DodgePractice: selftest ..." lines. True if all pass. */
	bool RunSelfTest();
}
