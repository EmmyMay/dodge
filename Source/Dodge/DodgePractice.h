#pragma once

// Practice mode (24 Dec 2026): the options chosen on the PRACTICE SETUP screen, kept for the session, and the move
// drills (a checklist of every move and combo, ticked off as they are done in practice and saved per profile).
// The game mode runs practice (DodgeGameModePractice.cpp), the HUD draws its screens (DodgeHUDPractice.cpp).
// Nothing done in practice counts: no score, XP, stats, badges or leaderboard (see Docs/Scoring.md).

#include "CoreMinimal.h"

enum class EDodgeProjectileType : uint8;
enum class EDodgePower : uint8;

/** What practice throws at you and how it helps. One copy for the whole session (DodgePractice::Options()). */
struct FDodgePracticeOptions
{
	/** 1 to ADodgeGameMode::LevelCount; 0 until the setup screen first opens (then: the level loaded). */
	int32 Level = 0;
	/** The hero to practise as (EDodgeHero); -1 until the setup screen opens (then: the session's). Never remembered. */
	int32 Hero = -1;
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
	/**
	 * Power-ups (25 Dec 2026): 0 NONE, 1 DROP IN (they appear on the floor as in a real round), 2 ON DEMAND (only from
	 * the practice menu's GIVE POWER-UP), 3 BOTH.
	 */
	int32 PowerMode = 3;
	/** Index into the drop rates: 0.25x, 0.5x, 1x (a real round's: one every 8 to 12 s), 2x, 4x. */
	int32 DropRate = 2;
	/** Bit i set: EDodgePower(i) may drop in (all of them to start with; the skates still drop only on level 2). */
	uint32 DropMask = ~0u;

	static constexpr int32 RateCount = 4;
	static constexpr int32 NinjaChoiceCount = 4;
	static constexpr int32 SpeedCount = 3;
	static constexpr int32 PowerModeCount = 4;
	static constexpr int32 DropRateCount = 5;

	/** Power-ups drop onto the floor by themselves (DROP IN or BOTH). */
	bool DropsOn() const { return PowerMode == 1 || PowerMode == 3; }
	/** The practice menu's GIVE POWER-UP works (ON DEMAND or BOTH). */
	bool OnDemandOn() const { return PowerMode == 2 || PowerMode == 3; }
	/** 0.25, 0.5, 1, 2 or 4: how many times a real round's drop rate. */
	float GetDropRate() const;
	/** A real round's gap between drops (seconds, min and max) at this rate. */
	FVector2D GetDropInterval(const FVector2D& RealRoundInterval) const;
	/** How many may lie on the floor at once: 1, 2 at 2x, 3 at 4x (one at a time, as in a round, up to 1x). */
	int32 GetMaxDropsAtOnce() const;
	/** Whether this power-up may drop in (DropMask). */
	bool AllowsDrop(EDodgePower Power) const;
	void SetDrop(EDodgePower Power, bool bAllowed);
	/** How many power-ups are in DropMask (of EDodgePower::Count). */
	int32 CountDrops() const;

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
	/** NONE, DROP IN, ON DEMAND, BOTH. */
	static const TCHAR* GetPowerModeName(int32 Mode);
	/** 0.25X ... 4X. */
	static const TCHAR* GetDropRateName(int32 Rate);
};

/** One close pass seen by the close-call meter. */
struct FDodgePracticePass
{
	/** cm from the blade to the body at its closest; < 0 when it hit. */
	float Gap = 0.f;
	bool bHit = false;
	bool bIcicle = false;
	/** Super Speed: it went through his afterimage (TOO FAST), so the gap means nothing. */
	bool bOutran = false;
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
