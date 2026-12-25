#pragma once

// Character select (25 Dec 2026): the three heroes, what each one is, and the session's pick. The pick is kept for the
// session (DodgeHero::GetSession) and the last confirmed one in the active profile (FDodgePlayerProfile::LastHero). The
// character does what each hero does (DodgeCharacterHero.cpp); the HUD draws the select screen (DodgeHUDHeroes.cpp).
//
// The roster is three ways to play the same game, not three power levels: every hero dodges, every hero scores from
// close calls, and each one's gift comes with a weakness that costs as much (see Docs/Scoring.md, "Heroes").

#include "CoreMinimal.h"

class UObject;

enum class EDodgeHero : uint8
{
	James, // "The Outsider": flow. His chain fades slower, varied moves build it faster. No trick.
	Kaede, // "The Still Blade": iaido. Stands still, then cuts the steel in front of her. Never strikes a person.
	Tsuki, // "The Fox of the Pass": rewind step. Snaps back to where she was a second ago. Two lives.
	Count
};

/** One hero, as the select screen, the HUD and the character need it. */
struct FDodgeHeroInfo
{
	const TCHAR* Name;     // "KAEDE"
	const TCHAR* Title;    // "THE STILL BLADE"
	const TCHAR* Story;    // One line.
	const TCHAR* Strength; // Her gift.
	const TCHAR* Weakness; // What it costs.
	const TCHAR* KickBack; // What the Kick Back power-up becomes for her.
	/** The hero's art (the R3 / R button), or null: James has none. */
	const TCHAR* ArtName;
	/** The art in a few words for the HUD prompt, for example "HOLD: IAIDO". */
	const TCHAR* ArtPrompt;
	/** The visible mesh and the retargeter from the mannequin to it (the assets fork makes them). */
	const TCHAR* MeshPath;
	const TCHAR* RetargeterPath;
	/** Her colour: the select screen, the leaderboard tag, her art's light. */
	FLinearColor Color;
	int32 MaxLives;
	/** Her run against James's (750 cm/s). */
	float RunScale;
	/** The callout when her kicked-back weapon lands. */
	const TCHAR* ReturnTitle;
	/** The select screen's short forms: the story in one line, and each card's tag (2 to 4 words) and one line. */
	const TCHAR* Tagline;
	const TCHAR* StrengthTag;
	const TCHAR* StrengthLine;
	const TCHAR* WeaknessTag;
	const TCHAR* WeaknessLine;
	const TCHAR* KickBackTag;
	const TCHAR* KickBackLine;
};

namespace DodgeHero
{
	constexpr int32 Count = static_cast<int32>(EDodgeHero::Count);
	const FDodgeHeroInfo& Get(EDodgeHero Hero);
	/** Clamped: anything out of range is James. */
	EDodgeHero FromIndex(int32 Index);
	/** "James", "kaede", "TSUKI" (case ignored) or "0".."2". */
	bool Parse(const FString& Text, EDodgeHero& Out);
	/** -DodgeHero=James|Kaede|Tsuki on the command line. */
	bool GetCommandLineHero(EDodgeHero& Out);

	/**
	 * The hero being played this session: -DodgeHero, else what was picked on the select screen (or in practice), else
	 * the active profile's last confirmed pick, else James.
	 */
	EDodgeHero GetSession(const UObject* WorldContext);
	/** Picks the session's hero. bRemember: also the profile's last pick (saved); practice and previews never remember. */
	void SetSession(const UObject* WorldContext, EDodgeHero Hero, bool bRemember);
	/** Another profile was selected: its own last pick is the session's again (unless -DodgeHero says otherwise). */
	void ForgetSession();

	// ---- Kaede's iaido (tuning; DodgeCharacterHero.cpp) ----
	/** How far in front of her the draw reaches (cm, body centre to the blade's centre, less its radius). */
	constexpr float IaidoReach = 220.f;
	/** Half the arc it sweeps (degrees either side of where she faces): 110 degrees in all. */
	constexpr float IaidoHalfArc = 55.f;
	/** A release with a blade this close (seconds from her body) is a PERFECT DRAW. */
	constexpr float IaidoPerfectSeconds = 0.15f;
	/** After the release, the edge keeps cutting blades that enter the arc this long. */
	constexpr float IaidoEdgeSeconds = 0.12f;
	/** How long the cut itself plays, then the resheathe: rooted and open. */
	constexpr float IaidoCutSeconds = 0.32f;
	constexpr float IaidoSheatheSeconds = 0.6f;
	/** How fast she turns in place while ready (degrees a second). */
	constexpr float IaidoTurnRate = 420.f;
	/** Kaede's air flips, flicks and leaping somersaults share a cooldown: she flips less. */
	constexpr float KaedeFlipCooldown = 1.5f;

	// ---- Tsuki's rewind step ----
	/** How far back in time the step goes (game seconds), and how long until she can do it again. */
	constexpr float RewindSeconds = 1.f;
	constexpr float RewindCooldown = 6.f;
	/** A weapon passing this long after a rewind is a FOX STEP (an acrobatic dodge). */
	constexpr float FoxStepSeconds = 0.4f;

	// ---- Kaede's props (/Game/Dodge/HeroProps). Easy to change once the bone names are known (assets fork). ----
	/**
	 * Where the props hang. A socket of these names on her mesh wins; otherwise the mannequin's bones (hidden, but the
	 * pose her mesh copies), with the offsets below.
	 */
	extern const FName KatanaSocket;   // "KatanaHand" on her mesh (RightHand)
	extern const FName SayaSocket;     // "SayaHip" on her mesh (Hips)
	extern const FName KatanaHandBone; // "hand_r" on the mannequin
	extern const FName SayaHipBone;    // "pelvis" on the mannequin
	/** The katana in her right hand (relative to KatanaHandBone), and the saya at her left hip (to SayaHipBone). */
	FTransform KatanaInHand();
	FTransform SayaAtHip();
	/** The katana sheathed: relative to the saya. */
	FTransform KatanaInSaya();
}
