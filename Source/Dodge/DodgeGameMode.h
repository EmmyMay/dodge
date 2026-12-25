#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "DodgeProjectile.h"
#include "DodgePickup.h"
#include "DodgeScore.h"
#include "DodgeProfile.h"
#include "DodgePractice.h"
#include "DodgeGameMode.generated.h"

class ADodgeLauncher;
class UDodgeProfileSubsystem;
class AStaticMeshActor;
class UMaterialInterface;
class UAudioComponent;
class USoundAttenuation;
class USoundBase;
class UStaticMesh;
struct FRandomStream;

/**
 * The game's sounds, imported as /Game/Dodge/Sounds/S_<Name>_<take> (real recordings, Tools/make_real_sounds.py)
 * or S_<Name> (synthesized, Tools/make_sounds.py; the interface sounds, and a fallback).
 */
UENUM()
enum class EDodgeSound : uint8
{
	Throw, Draw, NearMiss, Jump, Whoosh, Land, Roll, Slide, Hit, Clang, Style, FocusIn, FocusOut, GameOver, Start,
	Footstep, Death, BodyFall,
	Victory, Star, // The level-clear sting, and the chime of each star landing (synthesized, Tools/make_victory_sounds.py).
	// Body foley (Tools/make_real_sounds.py, played from DodgeCharacterFeel.cpp): clothes swishing on a light move and
	// on a big one, a breath of effort, one breath of panting when tired, a sharp breath out on a hard landing.
	ClothLight, ClothHeavy, Effort, Breath, LandGrunt,
	// The powers added on 23 Dec 2026 (Tools/make_power_sounds.py): Super Speed's rush of wind, Still Water freezing
	// and thawing, the Thunder Clap, and Cloud Step's puff of air.
	SpeedRush, Freeze, Thaw, Thunder, CloudStep,
	// Level 2's snow and the Ice Skates (Tools/make_power_sounds.py): the skates going on, a blade carving (and the hockey
	// stop), a skid in the snow.
	SkatesOn, SkateCarve, SnowSkid,
	Count UMETA(Hidden)
};

/** The recorded takes of one sound; one is picked at random each time. */
USTRUCT()
struct FDodgeSoundTakes
{
	GENERATED_BODY()

	UPROPERTY(Transient)
	TArray<TObjectPtr<USoundBase>> Takes;

	int32 LastTake = -1;
};

/** A short message on screen, such as "ACROBATIC DODGE +150". */
struct FDodgeCallout
{
	FString Text;
	FLinearColor Color;
	double RealTime = 0.0;
};

/** One wave of a level: how long it lasts, which weapons come, and how hard it gets from start to end (0 to 1). */
struct FDodgeWave
{
	const TCHAR* Name;
	float Seconds;
	int32 WeaponKinds; // 1 shuriken; 2 + kunai; 3 + skimmer; 4 + fuma.
	float StartDifficulty;
	float EndDifficulty;
};

/** Where a level is: the title, the "get ready" moment, a wave, the breather between waves, or finished. */
enum class EDodgePhase : uint8
{
	Title,
	GetReady,
	Wave,
	Break,
	Cleared,
	Failed
};

/**
 * Runs Level 1 of Dodge: builds the arena and launchers, then three waves of throws that get harder, with a
 * short breather between them. Power-ups appear on the floor during waves. Survive the last wave to clear the
 * level; lose every life first and it is game over.
 */
UCLASS()
class DODGE_API ADodgeGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ADodgeGameMode();

	virtual void StartPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void RestartPlayer(AController* NewPlayer) override;

	void NotifyPlayerHit();
	void NotifyPlayerDied();

	/**
	 * Plays one of the game's sounds. World sounds drop in pitch while time is slowed (Focus, hit-stop);
	 * sounds that fire in bursts (throws, clangs, near misses) are thinned out so a big volley stays clear.
	 */
	static void PlayDodgeSound(const UObject* WorldContext, EDodgeSound Sound, float Volume = 1.f, float Pitch = 1.f,
		bool bNoThrottle = false);

	/** The same, heard from Location in the arena: louder near the camera, panned to its side. bNoThrottle: a scripted
	 *  sound (the victory's clangs, the fireworks) that must play even if the same sound just played. */
	static void PlayDodgeSoundAt(const UObject* WorldContext, EDodgeSound Sound, const FVector& Location,
		float Volume = 1.f, float Pitch = 1.f, bool bNoThrottle = false);

	/**
	 * Marks a moment for profiling: a TRACE_BOOKMARK in Unreal Insights and a CSV_EVENT in -csvprofile captures
	 * ("Dodge <Name>"), and with -DodgeLogFrameTime a log line, so frame-time spikes can be lined up with what
	 * happened (wave start, bullet time, clone spawn, icicle line, victory, level start).
	 */
	static void MarkEvent(const TCHAR* Name);

	// ---- Registries (cheaper than walking every actor of a class each frame) ----
	/** Weapons in the world now (each registers in BeginPlay and leaves in EndPlay), oldest first. May hold nulls. */
	const TArray<TWeakObjectPtr<ADodgeProjectile>>& GetProjectiles() const { return Projectiles; }
	int32 GetProjectileCount() const { return Projectiles.Num(); }
	void RegisterProjectile(ADodgeProjectile* Projectile);
	void UnregisterProjectile(ADodgeProjectile* Projectile);
	/** Power-ups in the world now (registered the same way). May hold nulls. */
	const TArray<TWeakObjectPtr<ADodgePickup>>& GetLivePickups() const { return LivePickups; }
	void RegisterPickup(ADodgePickup* Pickup);
	void UnregisterPickup(ADodgePickup* Pickup);
	/** The throwers round the arena. */
	const TArray<TObjectPtr<ADodgeLauncher>>& GetLaunchers() const { return Launchers; }

	/** The title screen: shown before the first round of a session. You can move and try moves on it. */
	bool IsWaitingToStart() const { return bWaitingToStart; }
	/** Leaves the title screen and starts throwing. */
	void BeginRound();

	/**
	 * A projectile passed close to the player without hitting. If the player was mid-move or in the air,
	 * it is an acrobatic dodge: more points, a combo, and some Focus back.
	 */
	/** MeasuredGap: the closest the weapon came to the body (cm), as the weapon measured it; negative to work it out here. */
	void RegisterDodge(bool bAcrobatic, float MeasuredGap = -1.f);
	/**
	 * Super Speed (25 Dec 2026): a weapon (or an icicle) touched James at Where while he was too fast to hit
	 * (ADodgeCharacter::TryOutrunHit): TOO FAST, a dodge of its own kind (UDodgeScoreKeeper::EDodgeKind::Outrun).
	 */
	void RegisterOutrun(const FVector& Where, bool bIcicle);

	// ---- Score (see UDodgeScoreKeeper and Docs/Scoring.md) ----
	/** The round's score, multiplier, events and stats. Never null after construction. */
	const UDodgeScoreKeeper* GetScoreKeeper() const { return ScoreKeeper; }
	/** The local profiles, XP, badges and leaderboard (null only without a game instance). */
	UDodgeProfileSubsystem* GetProfiles() const;

	float GetSurvivalTime() const { return SurvivalTime; }
	/** The active profile's best (saved). */
	float GetBestTime() const;
	/** The round's score (same as GetScoreKeeper()->GetScore()). */
	int32 GetStyleScore() const;
	/** The active profile's best score (saved). */
	int32 GetBestStyleScore() const;
	/** The current dodge chain. */
	int32 GetCombo() const;
	const TArray<FDodgeCallout>& GetCallouts() const { return Callouts; }
	bool IsGameOver() const { return bGameOver; }
	bool IsNewBest() const { return bNewBest; }
	/** Real (not slowed-down) time since the round ended. */
	float GetSecondsSinceGameOver() const;

	/** Showcase mode (-DodgeShowcase on the command line): no random volleys, used to record the moves. */
	bool IsShowcase() const { return bShowcase; }
	// ---- Level ----
	/** How many levels there are. Level 1 is the courtyard, level 2 the frozen pass. */
	static constexpr int32 LevelCount = 2;
	/** Which level is being played, 1 to LevelCount. Read from the map URL option DodgeLevel=N (default 1). */
	int32 GetLevelNumber() const { return LevelNumber; }
	/** The level's name, in capitals, for example "THE COURTYARD". */
	FString GetLevelName() const;
	bool HasNextLevel() const { return LevelNumber < LevelCount; }
	/** Level 2's own sounds (DodgeIcicle.cpp): Sound at Location, through the same distance fade and slow-motion
	 *  pitch as PlayDodgeSoundAt. */
	static void PlayArenaSoundAt(const UObject* WorldContext, USoundBase* Sound, const FVector& Location, float Volume = 1.f,
		float Pitch = 1.f);
	/** Reloads the map as level Number (keeps the URL option, so a restart stays on that level). */
	void StartLevel(int32 Number);
	EDodgePhase GetPhase() const { return Phase; }
	int32 GetWaveIndex() const { return WaveIndex; }
	int32 GetWaveCount() const;
	const FDodgeWave& GetWave() const;
	/** Seconds left in the current wave or breather (game time). */
	float GetPhaseTimeLeft() const;
	bool IsLevelCleared() const { return Phase == EDodgePhase::Cleared; }
	/** 1 to 3 stars at the end: one per life left. */
	int32 GetStars() const { return Stars; }
	int32 GetBestStars() const;
	/** The big message in the middle of the screen ("WAVE 2"), what it says under it, and when it was shown. */
	const FString& GetBannerText() const { return BannerText; }
	const FString& GetBannerSubtext() const { return BannerSubtext; }
	double GetBannerRealTime() const { return BannerRealTime; }

	// ---- Power-ups ----
	/** The player reached a power-up. */
	void CollectPower(EDodgePower Power);
	/** Seconds left of double style points and of the smoke bomb (game time). */
	float GetGoldRemaining() const { return GoldRemaining; }
	float GetSmokeRemaining() const { return SmokeRemaining; }
	int32 GetPowerUpsCollected() const { return PowerUpsCollected; }
	/** For the showcase recording: puts a power-up on the floor. */
	void SpawnShowcasePickup(EDodgePower Power, const FVector& Location);
	/** For the showcase recording: runs the level itself from here on, and ends it as cleared. */
	void StartShowcaseLevel() { bShowcaseLevel = true; BeginRound(); }
	void ShowcaseClearLevel() { ClearLevel(); }
	/** Kick-back: how long a ninja struck by its own weapon stays stunned. */
	float GetKickBackStunSeconds() const { return KickBackStunSeconds; }
	/**
	 * A kicked-back weapon struck its thrower at At: style points and a callout, the hero's own (Style: EDodgeHero who
	 * sent it; -1 the hero being played).
	 */
	void RegisterReturnToSender(const FVector& At, int32 Style = -1);
	/** Kaede's iaido cut Blades weapons at At (STEEL CUT, or PERFECT DRAW): see UDodgeScoreKeeper::RegisterSteelCut. */
	void RegisterSteelCut(const FVector& At, int32 Blades, bool bPerfect);
	/** Tsuki took a rewind step (the round's stats). */
	void NoteRewind() { if (ScoreKeeper) { ScoreKeeper->NoteRewind(); } }
	/**
	 * For the showcase recording: gives the player kick-back, then has the ninja the camera looks at most squarely
	 * throw a shuriken at them (it is kicked back about 1.2 s later and lands about 0.5 s after that).
	 * Returns false if no ninja was free to throw.
	 */
	bool ShowcaseKickBack();

	/** A line in the callout list under the score, for example a combo's name. */
	void AddCallout(const FString& Text, const FLinearColor& Color);
	/** A combo move was done: shows its name. */
	void AnnounceMove(const TCHAR* Name);

	// ---- Perks, the victory and Shadow Clone (blocks marked "Perks", "Victory" and "Shadow Clone" in DodgeGameMode.cpp) ----
	/** The power-up numbers for the active profile's level (the perk ladder; the base tuning without a profile). */
	FDodgePowerTuning GetPowerTuning() const;
	/** The celebration after the last wave (ADodgeVictory) is still playing: the results wait for it. */
	bool IsVictoryPlaying() const;
	class ADodgeVictory* GetVictory() const { return Victory; }
	/** A button was pressed during the celebration: cut to the results, if it has run long enough. True if it did. */
	bool SkipVictory();
	/** The next level load starts a round at once instead of opening on the title (picking a level on the title). */
	static void RequestRoundOnLoad();
	/** Any level's name, for the title's level picker (the same names GetLevelName gives; keep the two in step). */
	static FString GetLevelTitle(int32 Number);
	/** The highest level the active profile may start: one past the highest it has cleared, at most LevelCount. */
	int32 GetHighestPlayableLevel() const;
	/** Shadow Clone: seconds left (game time), and the decoys standing now. */
	float GetCloneRemaining() const { return CloneRemaining; }
	int32 GetCloneCount() const { return Clones.Num(); }
	/**
	 * Shadow Clone: about half the time while a decoy stands, sets OutTarget to one (the newest is likeliest) and
	 * returns true; the thrower aims there instead of at James.
	 */
	bool PickDecoyTarget(FVector& OutTarget);
	/** For the showcase recordings: leaves a decoy where James is now (as if he had just started a move). */
	void ShowcaseShadowClone() { SpawnShadowClone(); }

	// ---- Super Speed, Still Water, Thunder Clap, Cloud Step (23 Dec 2026; DodgeGameModePowers.cpp) ----
	/** Super Speed: seconds left (game time), and how long it was given for. */
	float GetSpeedRemaining() const { return SpeedRemaining; }
	float GetSpeedSeconds() const { return SpeedSeconds; }
	/** 0 to 1: how much of Super Speed is on now (eased in at the start, out over its last half second). */
	float GetSpeedBlend() const;
	/** James's own time scale from Super Speed (1 without it): everything he does runs this much faster. */
	float GetSpeedTimeScale() const { return 1.f + (SpeedTimeScale - 1.f) * GetSpeedBlend(); }
	/** And on top of that, how much faster he runs between moves. */
	float GetSpeedRunScale() const { return 1.f + (SpeedRunScale - 1.f) * GetSpeedBlend(); }
	/** Still Water: seconds left (game time; 0 when time is running), and how long it was given for. */
	float GetStillWaterRemaining() const { return StillWaterRemaining; }
	float GetStillWaterSeconds() const { return StillWaterSeconds; }
	bool IsStillWater() const { return StillWaterRemaining > 0.f; }
	/** Thunder Clap: charges held (the HUD's slot), and the most one pickup gives. */
	int32 GetThunderCharges() const { return ThunderCharges; }
	/** The Thunder button: spends a charge on a shockwave round James. True if it went off. */
	bool UseThunderClap();
	/** Cloud Step: seconds left (game time), how long it was given for, and the extra jumps it gives each leap. */
	float GetCloudRemaining() const { return CloudRemaining; }
	float GetCloudSeconds() const { return CloudSeconds; }
	int32 GetCloudJumps() const { return CloudRemaining > 0.f ? CloudJumpsPerLeap : 0; }
	/** For the showcase recordings: gives a charge and claps at once. */
	void ShowcaseThunderClap();
	// ---- Ice Skates (level 2 only; DodgeGameModePowers.cpp; the skating itself is ADodgeCharacter's, DodgeCharacterSnow.cpp) ----
	/** Seconds left (game time), and how long they were given for. */
	float GetSkatesRemaining() const { return SkatesRemaining; }
	float GetSkatesSeconds() const { return SkatesSeconds; }
	/** 0 to 1: how much he is on the skates now (eased in as they go on, out over their last half second). */
	float GetSkatesBlend() const;
	/** For the lab and showcase: the skates on for Seconds at once (0 takes them off), without the pickup. */
	void ShowcaseSkates(float Seconds);

	// ---- Practice (24 Dec 2026; DodgeGameModePractice.cpp, options in DodgePractice.h) ----
	/**
	 * Practice is running: the level's set, the throws the setup chose (DodgePractice::Options()), no waves, no end.
	 * Nothing counts: the round is never scored, the profile refuses rounds meanwhile (only drill progress is saved).
	 */
	bool IsPractice() const { return bPractice; }
	const FDodgePracticeOptions& GetPracticeOptions() const { return DodgePractice::Options(); }
	/** Starts practice on the level loaded now (from the title, or straight after a level load asked for it). */
	void BeginPractice();
	/** The next level load starts practice instead of the title or a round (the setup picked another level). */
	static void RequestPracticeOnLoad();
	/** The setup's START PRACTICE: here at once when the level is the one loaded, else the level is loaded into practice. */
	void StartPracticeFromSetup();
	/** The options changed (from the setup or a quick toggle): applies them to the practice running now. */
	void ApplyPracticeOptions();
	/** B / the touchpad in practice: throwing on or off. */
	void TogglePracticeThrowing();
	/** Gives a power-up at once, as if collected. False if it can't be had here (Ice Skates need level 2's snow). */
	bool GivePracticePower(EDodgePower Power);
	/** Whether a power-up can be given on this level. */
	bool CanGivePracticePower(EDodgePower Power) const { return Power != EDodgePower::IceSkates || LevelNumber == 2; }
	/** Leaves practice for a real round of the practice level (or the highest level open to the profile, if lower). */
	void StartRealRoundFromPractice();
	/** The practice menu's QUIT TO TITLE: the title on the practice level, or the highest level the profile has open if lower. */
	void QuitPracticeToTitle();
	/** The world's speed in practice (1, 0.75 or 0.5); 1 outside practice. */
	float GetPracticeTimeScale() const { return bPractice ? DodgePractice::Options().GetTimeScale() : 1.f; }
	/** A blade (or icicle) went past in practice: Gap cm at its closest (the close-call meter). */
	void NotePracticePass(float Gap, bool bIcicle);
	/** Practice's power-up drops (DodgePractice::Options().PowerMode / DropRate): seconds to the next one, and how many lie
	 *  on the floor now. */
	float GetPracticeDropIn() const { return PracticeDropIn; }
	int32 GetPickupsOnFloor() const;
	/** The last life went in practice and the hearts filled again. */
	void NotePracticeRefill() { ++PracticeRefills; }
	/** The close-call meter's last passes, oldest first (at most PracticePassMemory), and its totals. */
	const TArray<FDodgePracticePass>& GetPracticePasses() const { return PracticePasses; }
	int32 GetPracticePassCount() const { return PracticePassCount; }
	int32 GetPracticeHitCount() const { return PracticeHitCount; }
	int32 GetPracticeRefills() const { return PracticeRefills; }
	/** The closest pass this practice (cm), or a negative number before the first. */
	float GetPracticeBestGap() const { return PracticeBestGap; }
	/** The active profile's drill progress (bits of DodgePractice::EDrill). */
	int64 GetPracticeDrills() const;
	/** The last drill ticked off this practice, and when (world real seconds; negative: none yet). */
	int32 GetLastDrillDone() const { return LastDrillDone; }
	double GetLastDrillRealTime() const { return LastDrillRealTime; }
	static constexpr int32 PracticePassMemory = 6;

	/** Throws one of each weapon at once, from the first four throwers. */
	void FireShowcaseVolley();
	/** For the showcase recording: shows or hides the title screen without starting a round. */
	void SetTitleShownForShowcase(bool bShown) { bWaitingToStart = bShown; }
	/** The next restart of the level opens on the title screen (the pause menu's "quit to title"). */
	static void RequestTitleScreen();

protected:
	/** Half the width of the square play area, in Unreal units (1 unit = 1 cm). */
	UPROPERTY(EditDefaultsOnly, Category = "Dodge|Arena")
	float ArenaHalfSize = 1400.f;

	UPROPERTY(EditDefaultsOnly, Category = "Dodge|Arena")
	int32 LauncherCount = 8;

	/** Seconds of "get ready" before the first wave. */
	UPROPERTY(EditDefaultsOnly, Category = "Dodge|Level")
	float StartDelay = 2.5f;

	/** The breather between waves, in seconds: nothing is thrown. */
	UPROPERTY(EditDefaultsOnly, Category = "Dodge|Level")
	float BreakSeconds = 4.f;

	/** Seconds between power-ups during a wave (a random time in this range), and how long each one waits. */
	UPROPERTY(EditDefaultsOnly, Category = "Dodge|Power-ups")
	FVector2D PowerUpInterval = FVector2D(8.f, 12.f);

	// How long each power-up lasts (and waits on the floor, and kick-back's kicks) comes from the player's level:
	// FDodgePowerTuning (level 1: 9 s wait, shield 12 s, Focus Surge 6 s, smoke 4 s, Double Style 10 s, 3 kicks for
	// 15 s, Shadow Clone 10 s) raised by the perk ladder in DodgeProfile.cpp. See GetPowerTuning.

	/** Kick-back: how long a struck ninja is stunned, and the points for it. */
	UPROPERTY(EditDefaultsOnly, Category = "Dodge|Power-ups")
	float KickBackStunSeconds = 6.f;

	UPROPERTY(EditDefaultsOnly, Category = "Dodge|Power-ups")
	int32 ReturnToSenderPoints = 400;

	/** Points for each life left when the level is cleared (see UDodgeScoreKeeper for the other bonuses). */
	UPROPERTY(EditDefaultsOnly, Category = "Dodge|Level")
	int32 LifeBonusPoints = 1250;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> CubeMesh;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> ShapeMaterial;

	UPROPERTY()
	TObjectPtr<UStaticMesh> CylinderMeshAsset;

	UPROPERTY()
	TObjectPtr<UStaticMesh> ConeMeshAsset;

	/** How the torii model is turned to stand upright and face the arena (the OBJ comes in lying down). */
	UPROPERTY(EditAnywhere, Category = "Dodge|Arena")
	FRotator ToriiRotation = FRotator(0.f, 90.f, 90.f);

	/** Brightness of each lantern's light. */
	UPROPERTY(EditAnywhere, Category = "Dodge|Arena")
	float LanternCandelas = 400.f;

	UPROPERTY(Transient)
	TArray<TObjectPtr<ADodgeLauncher>> Launchers;

	UPROPERTY(Transient)
	TArray<FDodgeSoundTakes> Sounds;

	/** How world sounds fade and pan with distance from the camera. */
	UPROPERTY(Transient)
	TObjectPtr<USoundAttenuation> WorldAttenuation;

	/** Wind over the walls, looping quietly under everything. */
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> WindAmbience;

	UPROPERTY(EditDefaultsOnly, Category = "Dodge|Sound")
	float WindVolume = 0.22f;

	/** Loudness of every sound, 0 to 1. */
	UPROPERTY(EditDefaultsOnly, Category = "Dodge|Sound")
	float MasterVolume = 0.8f;

private:
	/** Picks a take of Sound (never the same one twice running), or null. Thins out bursts. */
	static USoundBase* PickSound(const UObject* WorldContext, EDodgeSound Sound, float& InOutPitch, ADodgeGameMode*& OutGameMode,
		bool bNoThrottle = false);
	TArray<TWeakObjectPtr<ADodgeProjectile>> Projectiles;
	TArray<TWeakObjectPtr<ADodgePickup>> LivePickups;
	/** Bullet time was on last frame (for the profiling marks on its start and end). */
	bool bWasBulletTime = false;
	void BuildArena();
	int32 LevelNumber = 1;
	AStaticMeshActor* SpawnBlock(const FVector& Center, const FVector& Size, const FLinearColor& Color);
	/** Any engine shape, sized in cm, with the lit surface material. */
	AStaticMeshActor* SpawnShape(UStaticMesh* Mesh, const FVector& Center, const FVector& Size, const FRotator& Rotation,
		const FLinearColor& Color, float Roughness, float Metallic = 0.f, float Glow = 0.f, bool bCollide = true);
	/** A lantern model Height tall standing on Base, with a flame glow and a warm light at LightHeight (a fraction of its height). */
	void SpawnLantern(const FVector& Base, float Height, const TCHAR* MeshPath, float LightHeight, float Yaw, float Brightness = 1.f);
	/** A mesh with its own materials, scaled per axis, the middle of its footprint's bottom on Base. */
	AStaticMeshActor* SpawnMesh(UStaticMesh* Mesh, const FVector& Base, const FRotator& Rotation, const FVector& Scale, bool bCollide);
	/** A model from one or more meshes that share an origin, turned, scaled to Height and standing on Base, without collision. */
	TArray<AStaticMeshActor*> SpawnProp(const TArray<FString>& MeshPaths, const FVector& Base, const FRotator& Rotation, float Height);
	/** Wood grain or stone mottling on a shape made by SpawnShape: Amount darkens, Stretch sets the pattern's size per axis. */
	void SetGrain(AStaticMeshActor* Shape, float Amount, const FLinearColor& Stretch);
	/** Evening light: low warm sun, haze, a light colour grade. */
	void StyleLighting();
	void SpawnLaunchers();
	void ScheduleNextVolley();
	void StartWave(int32 Index);
	void EndWave();
	void ClearLevel();
	void ShowBanner(const FString& Text, const FString& Subtext);
	void SpawnPickup();
	ADodgePickup* SpawnPickupAt(EDodgePower Power, const FVector& Location);
	void FireVolley();
	/** How hard the current wave is right now: its start difficulty, rising to its end difficulty. */
	float GetDifficulty() const;
	EDodgeProjectileType PickProjectileType() const;

	FTimerHandle VolleyTimer;
	float SurvivalTime = 0.f;
	bool bGameOver = false;
	bool bNewBest = false;
	bool bShowcase = false;
	bool bShowcaseLevel = false;
	bool bWaitingToStart = false;
	double GameOverRealTime = 0.0;
	double SoundLastPlayedRealTime[static_cast<int32>(EDodgeSound::Count)] = {};

	UPROPERTY(Transient)
	TObjectPtr<UDodgeScoreKeeper> ScoreKeeper;
	/** Mirrors the score keeper's events into the old callout list (up to this serial). */
	void SyncCallouts();
	int32 LastCalloutSerial = 0;
	/** The last combo move announced, so a dodge during it can be named. */
	FString LastAnnouncedMove;
	/** The round has gone to the score keeper's end and the profile. */
	void FinishScoring(bool bCleared);
	bool bScoringFinished = false;
	TArray<FDodgeCallout> Callouts;

	EDodgePhase Phase = EDodgePhase::Title;
	int32 WaveIndex = 0;
	/** Game seconds since the current phase began. */
	float PhaseTime = 0.f;
	int32 Stars = 0;
	FString BannerText;
	FString BannerSubtext;
	double BannerRealTime = -100.0;
	float PowerUpCountdown = 0.f;
	float GoldRemaining = 0.f;
	float SmokeRemaining = 0.f;
	int32 PowerUpsCollected = 0;
	EDodgePower LastPower = EDodgePower::Count;

	UPROPERTY(Transient)
	TArray<TObjectPtr<ADodgePickup>> Pickups;

	// ---- Victory and Shadow Clone state ----
	UPROPERTY(Transient)
	TObjectPtr<class ADodgeVictory> Victory;
	UPROPERTY(Transient)
	TArray<TObjectPtr<class ADodgeShadowClone>> Clones;
	float CloneRemaining = 0.f;
	/** The player's move last frame (EDodgeMove), and game seconds until the new move's pose is taken (negative: none). */
	uint8 CloneLastMove = 0;
	float CloneSnapshotIn = -1.f;
	/** Each frame: decoys left behind as moves start, weapons passing through them, the oldest going first. */
	void UpdateShadowClones(float DeltaSeconds);
	void SpawnShadowClone();
	void PopAllClones();

	// ---- Super Speed, Still Water, Thunder Clap, Cloud Step (DodgeGameModePowers.cpp) ----
	float SpeedRemaining = 0.f;
	float SpeedSeconds = 0.f;
	/** Super Speed: James's time runs this much faster, and he runs this much faster again between moves. */
	float SpeedTimeScale = 1.25f;
	float SpeedRunScale = 1.36f;
	float StillWaterRemaining = 0.f;
	float StillWaterSeconds = 0.f;
	bool bThawSoundPlayed = false;
	int32 ThunderCharges = 0;
	float ThunderRadius = 600.f;
	float CloudRemaining = 0.f;
	float CloudSeconds = 0.f;
	int32 CloudJumpsPerLeap = 1;
	float SkatesRemaining = 0.f;
	float SkatesSeconds = 0.f;
	/** Each frame (before the round's early outs, so a freeze always ends): the new powers' timers. */
	void UpdateNewPowers(float DeltaSeconds);
	/** The power was just collected (from CollectPower). */
	void StartNewPower(EDodgePower Power, const struct FDodgePowerTuning& Tuning);
	/** Still Water: holds or releases every weapon in the air, the throwers, the volleys and the icicles. */
	void SetWorldFrozen(bool bFreeze);
	/** Ends every timed new power at once (the round ended, or the level is going): nothing is left frozen or fast. */
	void EndNewPowers();

	// ---- Level 2: the frozen pass (DodgeArenaSnow.cpp builds it, DodgeIcicle.cpp runs the falling icicles) ----
	/** The current level's waves, and how many there are. */
	const FDodgeWave* GetLevelWaves(int32& OutCount) const;
	/** Level 2's ice patches on the snow (DodgeFooting's table): glossy ice with frosted cracks. */
	void BuildIcePatches(class UMaterialInterface* IceMaterial);
	/** The snowy mountain pass at night: the set, the snow, the moon and the lamps. */
	void BuildSnowArena();
	void StyleSnowLighting();
	/** Each frame on level 2: the braziers' flames flicker. */
	void UpdateSnowArena(float DeltaSeconds);
	/** During a level 2 wave: icicles break off the cliffs and fall (single, scattered, or in a line). */
	void UpdateIcicles(float DeltaSeconds);
	/** One icicle that lands at Where (on the floor) WarnSeconds from now, its ring on the snow showing where. */
	void SpawnIcicle(const FVector& Where, float WarnSeconds);
	/** -DodgeArenaTour: a camera tour of the arena with screenshots (development only). */
	void UpdateArenaTour(float RealDeltaSeconds);
	float IcicleCountdown = 0.f;
	int32 IciclePatternCount = 0;
	float ArenaTourClock = -1.f;
	int32 ArenaTourStep = 0;
	UPROPERTY(Transient)
	TArray<TObjectPtr<class UPointLightComponent>> FlickerLights;
	TArray<float> FlickerCandelas;
	UPROPERTY(Transient)
	TArray<TObjectPtr<class UStaticMeshComponent>> FlickerFlames;
	TArray<FVector> FlickerFlameScales;
	float EmberCountdown = 0.f;
	/** Characters (James, the throwers) join lighting channel 1, lit by the soft character lights: every actor once,
	 *  each actor spawned from then on, and the known characters (player, throwers, decoys) twice a second. */
	float CharacterLightCountdown = 0.f;
	bool bCharacterLightScanned = false;
	FDelegateHandle ActorSpawnedHandle;
	void JoinCharacterLights(AActor* Actor) const;
	/** Level 2's icicle assets (and anything else loaded up front), held so they stay loaded for the whole level. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UObject>> PreloadedAssets;
	// ---- end of level 2 ----

	// ---- Practice (DodgeGameModePractice.cpp) ----
	bool bPractice = false;
	/** Game seconds to the next practice volley (counted in the practice tick, so pauses and slow motion hold it). */
	float PracticeVolleyIn = 0.f;
	/** Practice: seconds to the next power-up drop (when the options let them drop). */
	float PracticeDropIn = 0.f;
	/** Practice: drops each power-up in, as a round's wave does, at the options' rate. */
	void UpdatePracticeDrops(float DeltaSeconds);
	TArray<FDodgePracticePass> PracticePasses;
	int32 PracticePassCount = 0;
	int32 PracticeHitCount = 0;
	int32 PracticeRefills = 0;
	float PracticeBestGap = -1.f;
	int32 LastDrillDone = -1;
	double LastDrillRealTime = -100.0;
	/** Drills done this practice when there is no profile to keep them. */
	int64 SessionDrills = 0;
	/** Everything practice does each frame instead of the waves: throws, icicles, power-up timers, drills. */
	void TickPractice(float DeltaSeconds);
	void FirePracticeVolley();
	/** Ticks off the drills James is doing now. */
	void UpdatePracticeDrills();
	void AddPracticePass(const FDodgePracticePass& Pass);
	/** Leaves practice (EndPlay, or a round started from it): the profile takes rounds again. */
	void EndPractice();
};
