#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "DodgeScore.generated.h"

class ADodgeGameMode;
class ADodgeCharacter;

/** What kind of moment a score event is, so the HUD can pick an icon or a style. */
UENUM(BlueprintType)
enum class EDodgeScoreEventKind : uint8
{
	Dodge,       // A weapon passed close and missed.
	MultiDodge,  // Two or more weapons dodged in one breath (DOUBLE DODGE, TRIPLE DODGE).
	KickBack,    // RETURN TO SENDER.
	Multiplier,  // The multiplier went up a tier (no points).
	ChainBroken, // A hit broke the chain (no points).
	PowerUp,     // A power-up was collected.
	Move,        // A combo move's name, when it starts (no points).
	WaveClear,   // WAVE CLEAR, UNTOUCHABLE.
	RoundBonus,  // End of round: LEVEL CLEAR, LIFE BONUS, TIME BONUS, FLAWLESS, CHAIN BONUS.
	Info,        // Anything else worth a line on screen (no points).
	StandStyle,  // A standing dodge's style bonus (UNTOUCHED, SHIMMER): a weapon by a hair while the feet stayed put.
	IceStyle     // On the Ice Skates (level 2): ON ICE for any dodge, CARVE for a slide, roll, duck or glide.
};

/** One scoring moment, as data for the HUD: a gamey title, the points and how big a deal it is. */
USTRUCT(BlueprintType)
struct FDodgeScoreEvent
{
	GENERATED_BODY()

	/** The callout, for example "PERFECT DODGE", "CLOSE CALL", "AERIAL ESCAPE", "RETURN TO SENDER", "WAVE CLEAR". */
	UPROPERTY() FString Title;
	/** A second, smaller line, for example the move ("BACKFLIP") or "x2 GOLD". May be empty. */
	UPROPERTY() FString Detail;
	/** Points added to the score (already multiplied). 0 for events that give none. */
	UPROPERTY() int32 Points = 0;
	/** The chain multiplier applied (1 to 8). 1 for flat bonuses. */
	UPROPERTY() int32 Multiplier = 1;
	/** 0 normal, 1 great, 2 legendary: how loud the HUD should make it. */
	UPROPERTY() int32 Tier = 0;
	/** FPlatformTime::Seconds() when it happened (real time, so it fades the same in slow motion). */
	UPROPERTY() double RealTime = 0.0;
	/** Where it happened in the world, for a pop-up over the spot (if bHasLocation). */
	UPROPERTY() FVector WorldLocation = FVector::ZeroVector;
	UPROPERTY() bool bHasLocation = false;

	// ---- Added beyond the contract ----
	UPROPERTY() EDodgeScoreEventKind Kind = EDodgeScoreEventKind::Info;
	/** True while the Gold power doubled these points. */
	UPROPERTY() bool bGold = false;
	/** The score right after this event. */
	UPROPERTY() int32 ScoreAfter = 0;
	/** Increases with every event in a round: lets the HUD tell new events from ones it has already shown. */
	UPROPERTY() int32 Serial = 0;
	/** A suggested colour (for example the power-up's colour); white if nothing special. */
	UPROPERTY() FLinearColor Color = FLinearColor::White;
};

/** The numbers of one round, for the end screen and the profile. */
USTRUCT(BlueprintType)
struct FDodgeRoundStats
{
	GENERATED_BODY()

	UPROPERTY() float TimeSurvived = 0.f;
	/** Every scored dodge (a weapon passing within 1.2 m without hitting). */
	UPROPERTY() int32 Dodges = 0;
	/** Dodges done mid-move or in the air (rolls, slides, flips, combos...). */
	UPROPERTY() int32 AcrobaticDodges = 0;
	/** Dodges by a hair (the weapon passed within PerfectGap cm of the body). */
	UPROPERTY() int32 PerfectDodges = 0;
	/** Close dodges (within CloseGap cm), not counting perfect ones. */
	UPROPERTY() int32 CloseDodges = 0;
	/** Dodges done during a two-button combo move (not the taunt's showboats, which count in Showboats). */
	UPROPERTY() int32 ComboMoveDodges = 0;
	/** Weapons past him while he taunted. */
	UPROPERTY() int32 Showboats = 0;
	/** Weapons shattered by thunder claps. */
	UPROPERTY() int32 ThunderShattered = 0;
	/** Dodges done with a standing dodge (hold L2), and the style bonuses (UNTOUCHED, SHIMMER) among them. */
	UPROPERTY() int32 StandDodges = 0;
	UPROPERTY() int32 StandBonuses = 0;
	/** Most style bonuses in a row ("STILL x3"). */
	UPROPERTY() int32 BestStandStreak = 0;
	/** Dodges done on the Ice Skates (ON ICE), and the carves among them (CARVE). */
	UPROPERTY() int32 SkateDodges = 0;
	UPROPERTY() int32 SkateCarves = 0;
	/** Weapons that passed through a Super Speed afterimage while he ran (TOO FAST). Counted in Dodges too. */
	UPROPERTY() int32 SpeedDodges = 0;
	UPROPERTY() int32 BestChain = 0;
	UPROPERTY() int32 MaxMultiplier = 1;
	UPROPERTY() int32 KickBacks = 0;
	UPROPERTY() int32 HitsTaken = 0;
	UPROPERTY() int32 PowerUpsCollected = 0;
	/** Weapons that burst a shadow clone instead of James. */
	UPROPERTY() int32 Decoys = 0;
	UPROPERTY() int32 WavesCleared = 0;
	UPROPERTY() int32 FinalScore = 0;
	/** Higher than the active profile's best score before this round. */
	UPROPERTY() bool bNewHighScore = false;
	/** 1 to 10 on the local leaderboard, or 0 if not placed. */
	UPROPERTY() int32 LeaderboardRank = 0;

	// ---- Added beyond the contract ----
	UPROPERTY() bool bFinished = false;
	UPROPERTY() bool bCleared = false;
	UPROPERTY() int32 LivesLeft = 0;
	UPROPERTY() int32 MaxLives = 3;
	UPROPERTY() int32 Stars = 0;
	/** Most weapons dodged in one breath (2 = a double dodge). */
	UPROPERTY() int32 BestMultiDodge = 0;
	/** Bit i set: a dodge was done during combo move EDodgeCombo(i) (bit EDodgeCombo::Taunt: a showboat). */
	UPROPERTY() int32 ComboMovesUsedMask = 0;
	/** Points earned while the Gold power was on (the doubled amount). */
	UPROPERTY() int32 GoldPoints = 0;
	/** "S" to "D", set when the round ends. */
	UPROPERTY() FString Grade;
	/** Which level was played (ADodgeGameMode::GetLevelNumber), set by the game mode before the profile sees the round. */
	UPROPERTY() int32 LevelNumber = 1;
	/** Who played it (EDodgeHero), set by the game mode like LevelNumber: the leaderboard tags the entry with it. */
	UPROPERTY() int32 Hero = 0;
	/** Kaede (25 Dec 2026): blades cut by her iaido (STEEL CUT), and the perfect draws among them (PERFECT DRAW). */
	UPROPERTY() int32 SteelCuts = 0;
	UPROPERTY() int32 PerfectDraws = 0;
	/** Tsuki: rewind steps taken, and weapons that passed just after one (FOX STEP, counted in AcrobaticDodges too). */
	UPROPERTY() int32 Rewinds = 0;
	UPROPERTY() int32 FoxSteps = 0;
	/** James: dodges whose move was unlike the two before it (FLOW, an extra link of chain). */
	UPROPERTY() int32 FlowLinks = 0;
};

/**
 * Keeps the score of one round: what each dodge is worth, the chain multiplier (x1 to x8) that builds as you
 * keep dodging and fades when you go quiet, the bonuses, and the round's stats. Owned by ADodgeGameMode, which
 * feeds it what happens; the HUD reads it through ADodgeGameMode::GetScoreKeeper(). See Docs/Scoring.md.
 */
UCLASS()
class DODGE_API UDodgeScoreKeeper : public UObject
{
	GENERATED_BODY()

public:
	// ---- Read by the HUD ----
	int32 GetScore() const { return Score; }
	/** x1 to x8. */
	int32 GetMultiplier() const { return Multiplier; }
	/** 0 to 1 toward the next tier (1 at x8). */
	float GetMultiplierProgress() const;
	/** 1 just after a dodge, falling to 0 when the multiplier drops a tier. 0 with no chain. */
	float GetChainTimeLeft01() const;
	/** Dodges in a row without a hit or a long pause. */
	int32 GetChain() const { return Chain; }
	/** Events from the last MaxAgeSeconds (real time), oldest first. */
	void GetRecentEvents(TArray<FDodgeScoreEvent>& Out, float MaxAgeSeconds) const;
	/** The same events without copying them: a view of the newest ones (the list is in time order). Valid until the
	 *  next event is added. */
	TConstArrayView<FDodgeScoreEvent> GetRecentEventsView(float MaxAgeSeconds) const;
	/** Every event this round, oldest first (at most the last 48). */
	const TArray<FDodgeScoreEvent>& GetEvents() const { return Events; }
	/** The newest event, or null if none yet this round. */
	const FDodgeScoreEvent* GetLastEvent() const { return Events.IsEmpty() ? nullptr : &Events.Last(); }
	FDodgeRoundStats GetRoundStats() const { return Stats; }
	const FDodgeRoundStats& GetRoundStatsRef() const { return Stats; }
	/** "S", "A", "B", "C" or "D" from the score and the lives left (the round so far, if it hasn't ended). */
	FString GetGrade() const;
	/** The chain needed for each multiplier: Index 0 is x1 (0), index 7 is x8. */
	static int32 GetChainForMultiplier(int32 InMultiplier);
	/** Score needed for each grade ("S".."C"), for the end screen. */
	static int32 GetGradeScore(const TCHAR* Grade);

	// ---- Fed by the game mode ----
	void ResetRound();
	/** Game time; the chain timer only runs while bChainTimerRuns (during waves, not breathers). */
	void Tick(float DeltaSeconds, bool bChainTimerRuns);

	/** What kind of dodge it was, worked out from the player at the moment the weapon passed. */
	/** Showboat: a weapon passing close during the taunt (its own kind since 23 Dec 2026: combo points, but not a combo). */
	/** Stand: a standing dodge (hold L2; 23 Dec 2026), which may earn a style bonus on top (see StandTravel). */
	/**
	 * Outrun (25 Dec 2026): under Super Speed and moving fast, a weapon that touched him passed through an afterimage
	 * ("TOO FAST"). Flat OutrunPoints (no closeness bonus: it touched, so the gap means nothing), one link of chain, no
	 * multi-dodge or skate bonus, so running into blades never pays better than dodging them.
	 */
	enum class EDodgeKind : uint8 { Sidestep, Ground, Air, Acrobatic, ComboMove, Showboat, Stand, Outrun };
	struct FDodgeInfo
	{
		EDodgeKind Kind = EDodgeKind::Sidestep;
		/** The move's name for the Detail line, for example "DIVE ROLL" or "HURRICANE KICK". */
		FString MoveName;
		/** Combo move index (EDodgeCombo) when Kind is ComboMove or Showboat (the taunt's index), else -1. */
		int32 ComboIndex = -1;
		/** Weapon surface to body, cm; negative if unknown. */
		float Gap = -1.f;
		FVector Location = FVector::ZeroVector;
		bool bHasLocation = false;
		bool bGold = false;
		/** Game time of the dodge, for multi-dodges; negative to use the world's clock (tests set it). */
		double GameTime = -1.0;
		/** Kind Stand: how far the feet had moved (cm) during the standing dodge, and whether it was the moonwalk glide. */
		float StandTravel = 0.f;
		bool bStandGlide = false;
		/** The Ice Skates were on (level 2): a bonus on top, ON ICE, or CARVE for a ground move or the glide. */
		bool bSkating = false;
		/** Tsuki: it passed just after a rewind step (FOX STEP, MoveName says so); counted in Stats.FoxSteps. */
		bool bFoxStep = false;
	};
	void RegisterDodge(const FDodgeInfo& Info);
	/** Title: the hero's own callout ("RETURN TO SENDER" for James, "RETURN CUT", "FOXFIRE"). */
	void RegisterReturnToSender(const FVector& At, int32 BasePoints, bool bGold, const TCHAR* Title = TEXT("RETURN TO SENDER"));
	/**
	 * Kaede's iaido cut Blades weapons at At (STEEL CUT; PERFECT DRAW when released in the last moment). Each blade is a
	 * dodge (one link, two when perfect) worth SteelCutPoints, doubled when perfect, times the multiplier and Gold.
	 */
	void RegisterSteelCut(const FVector& At, int32 Blades, bool bPerfect, bool bGold);
	/** The hero being played (EDodgeHero): James's flow rules (a slower fade, varied moves) apply only to him. */
	void SetHero(int32 InHero) { Hero = InHero; Stats.Hero = InHero; }
	int32 GetHero() const { return Hero; }
	/** Tsuki took a rewind step (counted in the stats; it scores nothing by itself). */
	void NoteRewind() { if (!Stats.bFinished) { ++Stats.Rewinds; } }
	/** Shadow Clone: a weapon burst one of James's smoky doubles at At ("DECOY", DecoyPoints; loud the first time in a round). */
	void RegisterDecoy(const FVector& At, bool bGold);
	/** Thunder Clap: the shockwave shattered Shattered weapons round At ("THUNDER CLAP", ThunderPointsPerWeapon each). */
	void RegisterThunderClap(const FVector& At, int32 Shattered, bool bGold);
	void RegisterHit(const FVector& At, bool bHasLocation);
	/** bBonusPoints: a power-up that turns into points (a life when full). */
	void RegisterPowerUp(const FString& Name, const FString& Description, int32 BonusPoints, bool bGold, const FLinearColor& Color);
	void RegisterMove(const FString& Name);
	/** A plain line of text (for example "SHIELD BLOCKED IT"), no points. */
	void RegisterInfo(const FString& Text, const FLinearColor& Color);
	void RegisterWaveStart(int32 WaveIndex);
	/** bFinalWave: the last wave, cleared with the level. */
	void RegisterWaveClear(int32 WaveIndex, bool bFinalWave);
	/** The round is over: adds the end bonuses, sets the grade and the final stats. Safe to call once only. */
	void FinishRound(bool bCleared, int32 LivesLeft, int32 MaxLives, float TimeSurvived, int32 Stars, int32 LifeBonusPerLife,
		const FString& LevelName = TEXT("THE COURTYARD"));
	/** Called once the profile has seen the round. */
	void SetRoundPlacement(bool bNewHighScore, int32 LeaderboardRank);
	bool IsRoundFinished() const { return Stats.bFinished; }

	/** A short text for the old callout list, for example "PERFECT DODGE  x3  +1,200". */
	static FString FormatCallout(const FDodgeScoreEvent& Event);
	static FString FormatPoints(int32 Points);
	/** Checks the rules on a test keeper and logs "DodgeScore: selftest ..." lines. True if all pass. */
	static bool RunSelfTest();

	// ---- Tuning (see Docs/Scoring.md) ----
	/** Base points per dodge, before closeness, multiplier and Gold. */
	static constexpr int32 SidestepPoints = 25;
	static constexpr int32 GroundPoints = 50;   // Roll, slide, low escape.
	static constexpr int32 AirPoints = 60;      // A plain jump.
	static constexpr int32 AcrobaticPoints = 75; // Flips, somersaults, cartwheel, aerials.
	static constexpr int32 ComboPoints = 125;    // Two-button combo moves.
	static constexpr int32 ShowboatPoints = 150; // A weapon past him while he taunts: standing wide open earns a little more.
	static constexpr int32 StandPoints = 60;     // A standing dodge (sway, lean back, duck, hop, glide).
	/** TOO FAST: a weapon through a Super Speed afterimage. Less than any perfect dodge (the least is a sidestep's 50). */
	static constexpr int32 OutrunPoints = 30;
	/**
	 * The standing dodge's style bonus: a weapon within CloseGap while the feet moved under StandStillTravel cm (the
	 * glide: StandGlideTravel) is "UNTOUCHED" ("SHIMMER" for the glide), worth StandBonusPoints plus up to
	 * StandBonusClosePoints more the closer it came, times the streak (+25% a bonus in a row, at most x2), the
	 * multiplier and Gold.
	 */
	static constexpr int32 StandBonusPoints = 40;
	static constexpr int32 StandBonusClosePoints = 100;
	static constexpr float StandStillTravel = 100.f;
	static constexpr float StandGlideTravel = 150.f;
	static constexpr float StandStreakStep = 0.25f;
	static constexpr float StandStreakMax = 2.f;
	/**
	 * The Ice Skates' bonus on top of a dodge's own points: "ON ICE" (SkatePoints) for any dodge while they are on,
	 * "CARVE" (SkateCarvePoints) for one in a ground move (slide, roll, duck) or the moonwalk glide, both times the
	 * closeness, the multiplier and Gold.
	 */
	static constexpr int32 SkatePoints = 30;
	static constexpr int32 SkateCarvePoints = 60;
	/** Closeness: within PerfectGap cm is a perfect dodge (x2 points), within CloseGap a close call (x1.5). */
	static constexpr float PerfectGap = 45.f;
	static constexpr float CloseGap = 80.f;
	/** Dodges this close together (game seconds) are one multi-dodge. */
	static constexpr double MultiDodgeSeconds = 0.35;
	static constexpr int32 MaxMultiplier = 8;
	/** A weapon that bursts a shadow clone (not multiplied by the chain). */
	static constexpr int32 DecoyPoints = 50;
	/** Each weapon a thunder clap shatters (with the chain multiplier). */
	static constexpr int32 ThunderPointsPerWeapon = 60;
	// ---- Heroes (25 Dec 2026, Docs/Scoring.md "Heroes") ----
	/** Kaede: each blade her draw cuts (x2 for a perfect draw), with the multiplier. No multi-dodge bonus on top. */
	static constexpr int32 SteelCutPoints = 80;
	/** James: his chain window is this much longer, and a dodge in a move unlike his last two adds FlowLinks more. */
	static constexpr float FlowWindowScale = 1.3f;
	static constexpr int32 FlowExtraLinks = 1;

private:
	FDodgeScoreEvent& AddEvent(EDodgeScoreEventKind Kind, const FString& Title, const FString& Detail, int32 Points,
		int32 InMultiplier, int32 Tier, bool bGold = false, const FVector* Location = nullptr,
		const FLinearColor& Color = FLinearColor::White);
	/** Adds Links to the chain, refills the chain timer and raises the multiplier if a tier is reached. */
	void AdvanceChain(int32 Links, const FVector* Location);
	float GetChainWindow() const;

	int32 Score = 0;
	int32 Chain = 0;
	int32 Multiplier = 1;
	float ChainTimeLeft = 0.f;
	int32 HitsThisWave = 0;
	int32 Serial = 0;
	double LastDodgeGameTime = -100.0;
	int32 DodgesInBurst = 0;
	/** Style bonuses in a row (any other dodge, a miss of the bonus, a hit or a lapsed chain ends it). */
	int32 StandStreak = 0;
	/** EDodgeHero; and James's last two scored moves (FLOW wants one unlike both). */
	int32 Hero = 0;
	FString RecentMoves[2];
	FVector LastDodgeLocation = FVector::ZeroVector;
	FDodgeRoundStats Stats;
	TArray<FDodgeScoreEvent> Events;
};
