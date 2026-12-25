#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tasks/Task.h"
#include "DodgeScore.h"
#include "DodgeProfile.generated.h"

enum class EDodgePower : uint8;

/**
 * The checked wrapper round every Dodge save file (a 16-byte header with a magic number, version, size and CRC of
 * the payload), so a cut-short or damaged file is turned away before UE's loader sees its bytes. Used by the
 * profiles and the settings.
 */
namespace DodgeSaveEnvelope
{
	/** Payload wrapped in the header. */
	bool Wrap(const TArray<uint8>& Payload, TArray<uint8>& Out);
	/** False (with a reason) unless In is a whole, unchanged envelope; OutPayload is what was wrapped. */
	bool Unwrap(const TArray<uint8>& In, TArray<uint8>& OutPayload, FString& OutReason);
	/** In starts with the envelope's magic number (a file from before the envelope does not). */
	bool HasEnvelope(const TArray<uint8>& In);
}

/** What a perk improves: one number of one power-up. */
UENUM()
enum class EDodgePerkStat : uint8
{
	PickupSeconds,   // How long a power-up waits on the floor.
	ShieldSeconds,
	FocusSeconds,    // Focus Surge: free slow time.
	SmokeSeconds,
	GoldSeconds,     // Double Style.
	KickBackCharges,
	KickBackSeconds,
	CloneSeconds,    // Shadow Clone.
	// The powers added on 23 Dec 2026.
	SpeedSeconds,      // Super Speed.
	StillWaterSeconds, // Still Water: how long time stands still.
	ThunderRadius,     // Thunder Clap: how far the shockwave reaches (cm).
	ThunderCharges,    // Thunder Clap: charges one pickup stores.
	CloudSeconds,      // Cloud Step.
	CloudJumps,        // Cloud Step: extra jumps per leap.
	SkatesSeconds,     // Ice Skates (level 2's power, 23 Dec 2026).
	Count UMETA(Hidden)
};

/**
 * The power-ups' numbers for one player level. Level 1 is the game's base tuning (these defaults); the perk ladder
 * (UDodgeProfileSubsystem::GetPerkLadder, Docs/Scoring.md) raises one number every few levels up to level 30.
 */
USTRUCT(BlueprintType)
struct FDodgePowerTuning
{
	GENERATED_BODY()

	UPROPERTY() float PickupSeconds = 9.f;
	UPROPERTY() float ShieldSeconds = 12.f;
	UPROPERTY() float FocusSeconds = 6.f;
	UPROPERTY() float SmokeSeconds = 4.f;
	UPROPERTY() float GoldSeconds = 10.f;
	UPROPERTY() int32 KickBackCharges = 3;
	UPROPERTY() float KickBackSeconds = 15.f;
	UPROPERTY() float CloneSeconds = 10.f;
	UPROPERTY() float SpeedSeconds = 8.f;
	UPROPERTY() float StillWaterSeconds = 3.f;
	UPROPERTY() float ThunderRadius = 600.f;
	UPROPERTY() int32 ThunderCharges = 1;
	UPROPERTY() float CloudSeconds = 12.f;
	UPROPERTY() int32 CloudJumps = 1;
	UPROPERTY() float SkatesSeconds = 10.f;

	float Get(EDodgePerkStat Stat) const;
	void Set(EDodgePerkStat Stat, float Value);
};

/** One step of the perk ladder: at Level, Stat goes from From to To. */
USTRUCT(BlueprintType)
struct FDodgePerk
{
	GENERATED_BODY()

	UPROPERTY() int32 Level = 0;
	UPROPERTY() EDodgePerkStat Stat = EDodgePerkStat::ShieldSeconds;
	UPROPERTY() float From = 0.f;
	UPROPERTY() float To = 0.f;

	/** The power-up's name, for example "SHIELD" or "POWER-UPS WAIT". */
	FString GetName() const;
	/** A value of this stat as shown, for example "14s" or "4 KICKS". */
	FString FormatValue(float Value) const;
	/** One line for lists, for example "Shield lasts 14 s". */
	FString GetDescription() const;
	/** The power-up whose icon goes with it (Count for the floor wait, which is every power-up). */
	EDodgePower GetPower() const;
};

/** A badge (achievement). The definitions live in code; a profile saves which ones it has and when. */
USTRUCT(BlueprintType)
struct FDodgeBadge
{
	GENERATED_BODY()

	/** Stable id saved in the profile, for example "dance_with_blades". */
	UPROPERTY(SaveGame) FString Id;
	/** As shown on screen, for example "DANCE WITH BLADES". Filled from the definitions on load. */
	UPROPERTY() FString Name;
	/** How to earn it, for example "Reach a 10-dodge chain". */
	UPROPERTY() FString Description;
	UPROPERTY(SaveGame) bool bUnlocked = false;
	UPROPERTY(SaveGame) FDateTime UnlockTime;
};

/** One local player: name, level, rank, lifetime stats and badges. */
USTRUCT(BlueprintType)
struct FDodgePlayerProfile
{
	GENERATED_BODY()

	UPROPERTY(SaveGame) FString Name = TEXT("PLAYER");
	/** 1 to UDodgeProfileSubsystem::MaxLevel. Worked out from TotalXP. */
	UPROPERTY(SaveGame) int32 Level = 1;
	/** XP into the current level, and the XP the current level needs in all. */
	UPROPERTY(SaveGame) int32 XP = 0;
	UPROPERTY(SaveGame) int32 XPToNextLevel = 0;
	UPROPERTY(SaveGame) int64 TotalXP = 0;
	/** From the rank ladder, for example "BLADE DANCER". */
	UPROPERTY(SaveGame) FString RankTitle;

	// ---- Lifetime stats ----
	UPROPERTY(SaveGame) int32 RoundsPlayed = 0;
	UPROPERTY(SaveGame) int32 RoundsCleared = 0;
	UPROPERTY(SaveGame) int32 TotalDodges = 0;
	UPROPERTY(SaveGame) int32 TotalPerfectDodges = 0;
	UPROPERTY(SaveGame) int32 TotalAcrobaticDodges = 0;
	UPROPERTY(SaveGame) int32 TotalKickBacks = 0;
	UPROPERTY(SaveGame) int32 TotalPowerUps = 0;
	UPROPERTY(SaveGame) int32 TotalHitsTaken = 0;
	UPROPERTY(SaveGame) int64 TotalScore = 0;
	UPROPERTY(SaveGame) int32 BestScore = 0;
	UPROPERTY(SaveGame) int32 BestChain = 0;
	UPROPERTY(SaveGame) int32 BestMultiplier = 1;
	UPROPERTY(SaveGame) int32 BestStars = 0;
	UPROPERTY(SaveGame) float BestTime = 0.f;
	/** Best grade so far ("S" is best), empty before the first round. */
	UPROPERTY(SaveGame) FString BestGrade;
	UPROPERTY(SaveGame) double PlayTimeSeconds = 0.0;
	/** Bit i: a dodge was done during combo move EDodgeCombo(i), in any round. */
	UPROPERTY(SaveGame) int32 ComboMovesUsedMask = 0;
	/** The highest level number cleared (0 = none). Level N + 1 is open once level N is cleared. */
	UPROPERTY(SaveGame) int32 HighestLevelCleared = 0;
	/**
	 * Practice's move drills done (bit i: DodgePractice::EDrill(i), see DodgePractice.h). Save version 2 (24 Dec 2026);
	 * a version 1 save loads with none done. The only thing practice ever changes in a profile.
	 */
	UPROPERTY(SaveGame) int64 PracticeDrillsMask = 0;
	/**
	 * The hero last confirmed on the select screen (EDodgeHero: 0 James, 1 Kaede, 2 Tsuki). Save version 3 (25 Dec 2026);
	 * an older save loads with James.
	 */
	UPROPERTY(SaveGame) uint8 LastHero = 0;
	UPROPERTY(SaveGame) FDateTime Created;
	UPROPERTY(SaveGame) FDateTime LastPlayed;

	/** Every badge in the game, in display order, unlocked or not. */
	UPROPERTY(SaveGame) TArray<FDodgeBadge> Badges;

	int32 GetUnlockedBadgeCount() const;
	/** 0 to 1 through the current level. */
	float GetLevelProgress() const { return XPToNextLevel > 0 ? FMath::Clamp(float(XP) / float(XPToNextLevel), 0.f, 1.f) : 1.f; }
};

/** A line of the local top 10 (shared by all profiles on this computer). */
USTRUCT(BlueprintType)
struct FDodgeLeaderboardEntry
{
	GENERATED_BODY()

	UPROPERTY(SaveGame) FString Name;
	UPROPERTY(SaveGame) int32 Score = 0;
	UPROPERTY(SaveGame) FString Grade;
	UPROPERTY(SaveGame) FDateTime Date;
	/** The player's level (profile level) when they set it. */
	UPROPERTY(SaveGame) int32 PlayerLevel = 1;
	/** Waves cleared that round, and whether the level was cleared. */
	UPROPERTY(SaveGame) int32 WavesCleared = 0;
	UPROPERTY(SaveGame) bool bCleared = false;
	UPROPERTY(SaveGame) int32 Stars = 0;
	UPROPERTY(SaveGame) int32 BestChain = 0;
	/** Who played it (EDodgeHero). Version 3 (25 Dec 2026); older entries load as James, who was the only one. */
	UPROPERTY(SaveGame) uint8 Hero = 0;
};

/** One line of the XP breakdown on the end screen, for example "Dodges   +120". */
USTRUCT(BlueprintType)
struct FDodgeXPLine
{
	GENERATED_BODY()

	UPROPERTY() FString Label;
	UPROPERTY() int32 XP = 0;
};

/** What the last round earned the active profile. */
USTRUCT(BlueprintType)
struct FDodgeRoundRewards
{
	GENERATED_BODY()

	/** False until a round has ended this session. */
	UPROPERTY() bool bValid = false;
	UPROPERTY() int32 XPGained = 0;
	UPROPERTY() TArray<FDodgeXPLine> Breakdown;
	UPROPERTY() int32 LevelBefore = 1;
	UPROPERTY() int32 LevelAfter = 1;
	UPROPERTY() int32 LevelsGained = 0;
	/** XP into the level and needed for it, before the round (for an animated bar from there to now). */
	UPROPERTY() int32 XPBefore = 0;
	UPROPERTY() int32 XPToNextBefore = 0;
	UPROPERTY() FString RankBefore;
	UPROPERTY() FString NewRank;
	UPROPERTY() bool bRankUp = false;
	UPROPERTY() TArray<FDodgeBadge> BadgesUnlocked;
	/** Perks reached by the levels gained this round (LevelBefore < Perk.Level <= LevelAfter). */
	UPROPERTY() TArray<FDodgePerk> PerksUnlocked;
	/** The level number cleared this round (0 if not cleared), and whether it opened a new level. */
	UPROPERTY() int32 LevelCleared = 0;
	UPROPERTY() bool bNewLevelOpened = false;
	UPROPERTY() bool bNewHighScore = false;
	UPROPERTY() int32 PreviousBest = 0;
	/** 1 to 10, or 0 if the score did not make the top 10. */
	UPROPERTY() int32 LeaderboardRank = 0;
	UPROPERTY() FDodgeRoundStats Stats;
};

/** What is saved on disk (Saved/SaveGames/<slot>.sav). */
UCLASS()
class DODGE_API UDodgeSaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	/** Bumped when the layout changes; older saves are upgraded on load, newer ones are read as far as possible. */
	// 2 (24 Dec 2026): FDodgePlayerProfile::PracticeDrillsMask. 3 (25 Dec 2026): FDodgePlayerProfile::LastHero and
	// FDodgeLeaderboardEntry::Hero (character select).
	static constexpr int32 CurrentVersion = 3;

	UPROPERTY(SaveGame) int32 Version = CurrentVersion;
	UPROPERTY(SaveGame) int32 ActiveProfile = 0;
	UPROPERTY(SaveGame) TArray<FDodgePlayerProfile> Profiles;
	UPROPERTY(SaveGame) TArray<FDodgeLeaderboardEntry> Leaderboard;
	UPROPERTY(SaveGame) FDateTime Saved;
};

/**
 * Owns the local player profiles (up to 3), their XP, levels, ranks and badges, and the local top 10.
 * Loaded when the game starts and saved at the end of each round and whenever a profile changes.
 * Get it with GetGameInstance()->GetSubsystem<UDodgeProfileSubsystem>().
 *
 * Save slots: "DodgeProfile" (plus "DodgeProfile_Backup"); with -DodgeShowcase "DodgeProfile_Showcase" (never
 * the player's); -DodgeProfileSlot=Name picks another (tests). -DodgeProfileSelfTest runs a save round-trip test
 * in slot "DodgeProfile_SelfTest", logs "DodgeProfile: SELFTEST PASS/FAIL" and quits.
 */
UCLASS()
class DODGE_API UDodgeProfileSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	static constexpr int32 MaxProfiles = 3;
	static constexpr int32 MaxLevel = 50;
	static constexpr int32 LeaderboardSize = 10;
	static constexpr int32 MaxNameLength = 12;

	// ---- Profiles ----
	const FDodgePlayerProfile& GetActiveProfile() const;
	int32 GetActiveProfileIndex() const;
	const TArray<FDodgePlayerProfile>& GetProfiles() const;
	/** Adds a profile (name cleaned up: letters, digits, spaces, up to 12, upper case) and selects it. False if 3 exist. */
	bool CreateProfile(const FString& Name);
	bool SelectProfile(int32 Index);
	/** Renames the active profile. */
	bool RenameProfile(const FString& Name);
	/** Deletes a profile; the last one can't be deleted (it is reset to a fresh "PLAYER" instead). */
	bool DeleteProfile(int32 Index);

	// ---- Leaderboard and rewards ----
	TArray<FDodgeLeaderboardEntry> GetLeaderboard() const;
	const FDodgeRoundRewards& GetLastRoundRewards() const { return LastRewards; }
	/**
	 * A round ended: gives the active profile its XP, stats and badges, places the score on the leaderboard,
	 * saves, and returns the rewards. Stats.bNewHighScore and LeaderboardRank are worked out here.
	 */
	const FDodgeRoundRewards& ApplyRound(const FDodgeRoundStats& Stats);

	// ---- Practice (24 Dec 2026, DodgePractice.h) ----
	/**
	 * While practice runs, ApplyRound refuses every round (nothing is given, placed or saved), so practice can never
	 * award XP, stats, badges or a leaderboard place, whatever happens in the game.
	 */
	void SetPracticeActive(bool bActive) { bPracticeActive = bActive; }
	bool IsPracticeActive() const { return bPracticeActive; }
	/** Ticks off practice drills (bits of DodgePractice::EDrill) for the active profile and saves. True if any was new. */
	bool MarkPracticeDrills(int64 Bits);

	// ---- Heroes (25 Dec 2026, DodgeHero.h) ----
	/** The active profile's last confirmed hero (EDodgeHero) changes, and is saved. */
	void SetLastHero(int32 Hero);

	// ---- Ladders ----
	/** Total XP needed to go from Level to Level + 1. */
	static int32 GetXPForLevel(int32 Level);
	/** The rank title for a level, for example "SHADOW". */
	static FString GetRankTitle(int32 Level);
	/** The level each rank starts at, and its title, in order. */
	static void GetRankLadder(TArray<TPair<int32, FString>>& Out);
	/** Every badge, locked, in display order. */
	static const TArray<FDodgeBadge>& GetBadgeDefinitions();

	// ---- Perks: power-ups that grow with the player's level ----
	/** Every perk, in level order, with its From and To values filled in. */
	static const TArray<FDodgePerk>& GetPerkLadder();
	/** The power-up numbers at Level (level 1: the base tuning). */
	static FDodgePowerTuning GetPowerTuning(int32 Level);
	/** The active profile's power-up numbers. */
	FDodgePowerTuning GetActivePowerTuning() const { return GetPowerTuning(GetActiveProfile().Level); }
	/** The first perk above Level, or null if every perk is unlocked. */
	static const FDodgePerk* GetNextPerk(int32 Level);
	/** How many perks Level has unlocked. */
	static int32 GetUnlockedPerkCount(int32 Level);

	const FString& GetSlotName() const { return SlotName; }
	/**
	 * Writes the slot, then its backup. bAsync (the end of a round, where the victory starts the same frame): the save
	 * is made in memory now and the two files are written on a worker thread, in order, after any save before it.
	 * False when saving is off (never for the real slot).
	 */
	bool Save(bool bAsync = false);
	/** Waits for any save still being written (before reading or replacing the files, and on shutdown). */
	void FlushPendingSaves();
	/** Reloads from the slot (or starts fresh if it is missing or broken). */
	void Load();

private:
	static FString CleanName(const FString& Name);
	static void RecomputeLevel(FDodgePlayerProfile& Profile);
	static void MergeBadges(FDodgePlayerProfile& Profile);
	static FDodgePlayerProfile MakeProfile(const FString& Name);
	static int32 GradeValue(const FString& Grade);
	/** Makes a loaded save safe to use: at least one profile, sane numbers, every badge present. */
	void Sanitize(UDodgeSaveGame* Save) const;
	UDodgeSaveGame* TryLoadSlot(const FString& Slot, bool& bOutFileExisted) const;
	FDodgePlayerProfile& GetActiveProfileMutable();
	bool RunSelfTest();

	UPROPERTY(Transient)
	TObjectPtr<UDodgeSaveGame> Data;

	FString SlotName;
	FDodgeRoundRewards LastRewards;
	bool bPracticeActive = false;
	/** The last save being written on a worker thread (each waits for the one before). */
	UE::Tasks::FTask PendingSave;
};
