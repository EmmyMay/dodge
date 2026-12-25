#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "DodgePickup.h"
#include "DodgePowerFX.generated.h"

class ADodgeCharacter;
class UDodgeTrailComponent;
class UMaterialInstanceDynamic;
class UPoseableMeshComponent;
class USkeletalMeshComponent;
class UStaticMeshComponent;

/**
 * What the player's active power-ups look like on James, the whole time they last. One per game world, made by
 * UDodgePowerFXSubsystem. It reads the powers from the character, controller and game mode every frame (so it needs
 * no hooks in them), and is told about two moments directly: a power-up collected (ADodgePickup) and a weapon kicked
 * back (ADodgeProjectile).
 *
 *   Kick Back     ember fire licking up the legs (a rim overlay on James cut off above the knees), glowing feet that
 *                 leave streaks on fast kicks, embers rising, and one ember orb per kick left circling him. Each kick
 *                 spends an orb: it streaks into the strike.
 *   Shield        (the bubble is the character's) three cyan shards circling the bubble and a ring of light at his feet.
 *                 A blocked hit shatters the shards.
 *   Focus Surge   a violet rim, violet afterimages trailing him as he moves, and slow ripples of time on the floor.
 *   Double Style  a gold shimmer over his body and glints twinkling on him.
 *   Smoke Bomb    thick smoke rolling round every ninja for as long as they're blind, and wisps at James's heels.
 *   Extra Life    a green heart rising out of him, with motes spiralling up.
 *
 * The powers added on 23 Dec 2026 (DodgePowerFXNew.cpp):
 *   Super Speed   a lime rim, lime afterimages streaming off him, wind streaks off his hands and feet, dust kicked
 *                 up as he runs, and a kick of the field of view as it takes hold (the HUD adds speed lines).
 *   Still Water   a ripple of teal light racing across the floor as time stops, every frozen weapon held in a ring
 *                 of frost with ripples spreading from it, frost motes in the air; a burst of shards and ripples as
 *                 time runs again (the HUD tints the edges of the screen).
 *   Thunder Clap  while a charge is held, small sparks crackle at his fists; the clap brings a bolt of lightning
 *                 down on him, arcs to every weapon it breaks, a ring of storm light across the floor and a flash.
 *   Cloud Step    a dawn-pink rim and wisps under his feet in the air; each step in mid-air leaves a puff of cloud.
 *   Ice Skates    (level 2) a glacier-blue rim, a pale scratch on the floor behind each blade fading over 1.5 s, frost
 *                 glinting off his feet; chips of ice fly off hard carves and stops (ADodgeCharacter::UpdateSnowSpray).
 *
 * Every power fades and flickers through its last seconds and pops when it ends.
 *
 * -DodgePowerShowcase: a scripted run (without -DodgeShowcase) that collects each power and saves screenshots.
 */
UCLASS()
class DODGE_API ADodgePowerFX : public AActor
{
	GENERATED_BODY()

public:
	ADodgePowerFX();

	/** The world's power effects, or null (for example in the editor). */
	static ADodgePowerFX* Get(const UObject* WorldContext);

	virtual void Tick(float DeltaSeconds) override;

	/** The player just reached a power-up whose orb was at At (after the power was given). */
	void OnPickupCollected(EDodgePower Power, const FVector& At);
	/** A weapon at Strike was just kicked back, now flying along Direction. */
	void OnKickBack(const FVector& Strike, const FVector& Direction);
	/** Still Water: time just stopped (bFreeze) or ran again, with James at Center. */
	void OnStillWater(bool bFreeze, const FVector& Center);
	/** Thunder Clap: James clapped at Center, reaching Radius; Struck are where the weapons it broke were. */
	void OnThunderClap(const FVector& Center, float Radius, TConstArrayView<FVector> Struck);
	/** Cloud Step: he just jumped off a cloud at Feet, now moving at Velocity. */
	void OnCloudStep(const FVector& Feet, const FVector& Velocity);
	/**
	 * Super Speed (25 Dec 2026): a weapon flying at WeaponVelocity touched him at Where while he was too fast to hit.
	 * One afterimage is left at once, a little longer and brighter than the trail's, so the blade is seen to cut
	 * through a ghost, plus a few lime motes along its line. Kept faint: the weapon must stay the clearest thing.
	 */
	void OnOutrun(const FVector& Where, const FVector& WeaponVelocity);
	/** Real time (FApp::GetCurrentTime) of the last thunder clap, for the HUD's flash. */
	double GetLastThunderRealTime() const { return LastThunderRealTime; }

protected:
	virtual void BeginPlay() override;

private:
	static constexpr int32 MaxOrbs = 3;
	static constexpr int32 GhostCount = 4;
	static constexpr int32 ShardCount = 3;
	static constexpr int32 SpeedGhostCount = 6;
	static constexpr int32 FrostCount = 16;

	/** Finds the player, their visible mesh and posed skeleton (and builds what needs them). False if there is no player. */
	bool FindPlayer();
	FVector Bone(FName Name, const FVector& Fallback) const;
	/** 0 to 1: dims and flickers through a power's last Window seconds. */
	static float EndingFlicker(float Remaining, float Window, float Time);

	void UpdateKickBack(float DeltaSeconds, float Time);
	void UpdateShield(float DeltaSeconds, float Time);
	void UpdateFocus(float DeltaSeconds, float RealDeltaSeconds, float Time);
	void UpdateGold(float DeltaSeconds, float Time);
	void UpdateSmoke(float DeltaSeconds, float Time);
	void UpdateAura(float DeltaSeconds, float Time);
	// The powers added on 23 Dec 2026 (DodgePowerFXNew.cpp).
	void BuildSpeedGhosts(USkeletalMeshComponent* Visible);
	void SetupNewPowerFX();
	void UpdateSpeed(float DeltaSeconds, float RealDeltaSeconds, float Time);
	void UpdateStillWater(float DeltaSeconds, float RealDeltaSeconds, float Time);
	void UpdateThunder(float DeltaSeconds, float Time);
	void UpdateCloud(float DeltaSeconds, float Time);
	void UpdateSkates(float DeltaSeconds, float Time);
	/** A jagged bolt of light from From to To in Segments pieces, each kink up to Jag cm off the line. */
	void Bolt(const FVector& From, const FVector& To, int32 Segments, float Jag, float Width, float Life, const FLinearColor& Color);
	/** A flash of the aura in Color, for Seconds (collecting, a kick). */
	void PulseAura(const FLinearColor& Color, float Seconds, float Strength = 1.f, float Coverage = 1.f);
	void SpendOrb(int32 Index, const FVector& Toward);
	void BurstOrb(int32 Index);

	// The showcase run (-DodgePowerShowcase).
	void RunShowcase(float RealDeltaSeconds);
	/**
	 * -DodgeOutrunTest (25 Dec 2026): Super Speed's defence in the real game. James gets Super Speed and runs; a
	 * shuriken is thrown to meet him (it must go through: TOO FAST, no life lost); then he stands still and one more is
	 * thrown at him (it must hit). With -DodgeLevel=2 an icicle does the same each way. Logs "DodgeOutrunTest: ..."
	 * lines and PASS or FAIL, saves shots (-DodgeShotPrefix), and quits.
	 */
	void RunOutrunTest(float RealDeltaSeconds);
	bool bOutrunTest = false;
	int32 OutrunTestStep = 0;
	int32 OutrunTestLives = 0;
	int32 OutrunTestCount = 0;
	bool bOutrunTestPassed = true;
	FVector OutrunTestLast = FVector::ZeroVector;
	FVector OutrunTestVelocity = FVector::ZeroVector;
	/** Throws a shuriken at chest height from Distance cm off his Side, aimed at where he will be when it arrives. */
	void ThrowOutrunTestWeapon(const FVector& Side, float Distance);
	/** Level 2: an icicle that lands LandIn seconds from now where he will be then. */
	void DropOutrunTestIcicle(float LandIn);
	float QuitAt = 0.f;

	UPROPERTY()
	TObjectPtr<USceneComponent> Root;

	// ---- Kick Back ----
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> OrbCores;
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> OrbHalos;
	UPROPERTY()
	TArray<TObjectPtr<UDodgeTrailComponent>> OrbTrails;
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> OrbCoreMaterials;
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> OrbHaloMaterials;
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> FootGlows;
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> FootGlowMaterials;
	UPROPERTY()
	TArray<TObjectPtr<UDodgeTrailComponent>> FootTrails;

	// ---- Shield ----
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> Shards;
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> ShardMaterials;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> ShieldRing;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> ShieldRingMaterial;

	// ---- Focus ----
	UPROPERTY()
	TArray<TObjectPtr<UPoseableMeshComponent>> Ghosts;
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> GhostMaterials;

	// ---- Super Speed ----
	UPROPERTY()
	TArray<TObjectPtr<UPoseableMeshComponent>> SpeedGhosts;
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> SpeedGhostMaterials;
	/** Wind streaks off the hands and feet. */
	UPROPERTY()
	TArray<TObjectPtr<UDodgeTrailComponent>> WindTrails;
	// ---- Ice Skates: a scratch on the floor behind each blade ----
	UPROPERTY()
	TArray<TObjectPtr<UDodgeTrailComponent>> SkateTrails;
	/** The blades under his soles while he wears the skates (steel, catching the light). */
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> SkateBlades;

	// ---- Still Water: a frost ring and a soft bubble of light round each frozen weapon ----
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> FrostRings;
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> FrostRingMaterials;
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> FrostGlows;
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> FrostGlowMaterials;

	// ---- The rim overlay on James ----
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> AuraMaterial;

	TWeakObjectPtr<ADodgeCharacter> Player;
	TWeakObjectPtr<USkeletalMeshComponent> Skin;     // What you see (James).
	TWeakObjectPtr<USkeletalMeshComponent> Skeleton; // The hidden mannequin that is posed; its bones have known names.

	// Kick Back state.
	int32 OrbsShown = 0;
	float OrbScale[MaxOrbs] = {};
	float OrbSpin = 0.f;
	float KickIntensity = 0.f;
	float KickBackLastRemaining = 0.f;
	float EmberCountdown = 0.f;
	FVector LastStrike = FVector::ZeroVector;
	float LastStrikeTime = -100.f;

	// Shield state.
	float ShieldIntensity = 0.f;
	float LastShieldRemaining = 0.f;

	// Focus state.
	float FocusIntensity = 0.f;
	float LastFreeFocus = 0.f;
	float GhostCountdown = 0.f;
	float RippleCountdown = 0.f;
	int32 NextGhost = 0;
	float GhostAge[GhostCount] = {};

	// Gold state.
	float GoldIntensity = 0.f;
	float LastGold = 0.f;
	float GlintCountdown = 0.f;

	// Smoke state.
	float LastSmoke = 0.f;
	float WispCountdown = 0.f;

	// Super Speed, Still Water, Thunder Clap and Cloud Step state.
	float SpeedIntensity = 0.f;
	float LastSpeed = 0.f;
	float SpeedGhostCountdown = 0.f;
	float SpeedDustCountdown = 0.f;
	int32 NextSpeedGhost = 0;
	float SpeedGhostAge[SpeedGhostCount] = {};
	/** Each afterimage's life and brightness: the trail's (0.19 s, 0.36), or an outrun's (OnOutrun: longer, brighter). */
	float SpeedGhostLife[SpeedGhostCount] = {};
	float SpeedGhostPeak[SpeedGhostCount] = {};
	float StillIntensity = 0.f;
	float StillClock = 0.f;
	float StillRippleCountdown = 0.f;
	float StillMoteCountdown = 0.f;
	float CrackleCountdown = 0.f;
	int32 LastThunderCharges = 0;
	double LastThunderRealTime = -100.0;
	float CloudIntensity = 0.f;
	float LastCloud = 0.f;
	float CloudWispCountdown = 0.f;
	float SkatesIntensity = 0.f;
	float LastSkates = 0.f;
	float SkateGlintCountdown = 0.f;

	/** 1 normally, down to about 0.35 while a weapon is about to pass him (DodgeFX::ThreatNearPlayer), eased: everything
	 *  worn on James dims so the blade is the brightest thing near him. */
	float ThreatCalm = 1.f;

	// Aura blend: the colour and strength it is heading for, and a short flash on top.
	FLinearColor AuraColor = FLinearColor::Black;
	float AuraStrength = 0.f;
	float AuraMaskTop = 100000.f;
	FLinearColor PulseColor = FLinearColor::White;
	float PulseRemaining = 0.f;
	float PulseSeconds = 0.f;
	float PulseStrength = 0.f;
	float PulseCoverage = 1.f;
	bool bOverlaySet = false;

	// Showcase.
	bool bShowcase = false;
	bool bShowcaseShots = true;
	/** -DodgeShotPrefix=Name: shots go to Saved/Screenshots/Showcase/Name_NNN.png (so parallel runs never mix). */
	FString ShotPrefix;
	int32 ShotCount = 0;
	void TakeShowcaseShot(class APlayerController* Controller);
	float ShowcaseClock = 0.f;
	/** -DodgePowerShowcase: the orbit's speed against real time, logged each second (checks the effects keep pace in Focus). */
	float SpinLogClock = 0.f;
	float SpinLogFrom = 0.f;
	/** What the old double-dilated delta would have turned the orbit by over the same second, for comparison. */
	float SpinLogOld = 0.f;
	/** -DodgePowerShowcaseFocusTime: the Focus Surge part of the showcase runs in real Focus time (world 0.3, James 3.33). */
	bool bShowcaseFocusTime = false;
	bool bShowcaseFocusApplied = false;
	int32 ShowcaseStep = 0;
	float RunUntil = 0.f;
	/** Where the showcase sends James to collect a power-up, and from when. */
	FVector RunTarget = FVector::ZeroVector;
	float RunTargetFrom = -1.f;
	float CollectSide = 1.f;
	/** Showcase clock times at which to save a screenshot, queued by events (a collect, a kick). */
	TArray<float> PendingShots;
	void QueueShots(std::initializer_list<float> Delays);
};

/** Makes the world's ADodgePowerFX when play begins. */
UCLASS()
class DODGE_API UDodgePowerFXSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	ADodgePowerFX* GetPowerFX() const { return PowerFX.Get(); }

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	TWeakObjectPtr<ADodgePowerFX> PowerFX;
};
