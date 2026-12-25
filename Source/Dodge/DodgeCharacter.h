#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "DodgeSurface.h"
#include "DodgeHero.h"
#include "DodgeCharacter.generated.h"

class UAnimSequenceBase;
class UAnimMontage;
class UCameraComponent;
class USpringArmComponent;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class UDodgeHeadbandTails;
class UIKRetargeter;
class UMaterialInterface;
class ADodgeProjectile;
enum class EDodgeSound : uint8;
enum class EDodgeProjectileType : uint8;
struct FDodgeCameraStyleInfo;

/** The acrobatic moves the player can be in the middle of. */
UENUM(BlueprintType)
enum class EDodgeMove : uint8
{
	None,
	Roll,  // Short, fast dive roll along the ground. Body low: kunai and shuriken pass over.
	Slide, // Longer feet-first slide, leaning back. Body low: kunai and shuriken pass over.
	Flip,      // Mid-air front flip that also jumps again. High enough to clear a fuma shuriken.
	BackFlip,  // The same, backwards: Space in the air with no direction held. Clears a fuma shuriken.
	Corkscrew, // Twisting leap from the ground the way you push. Clears the skimmer and, at its top, a fuma.
	Cartwheel, // Fast sideways cartwheel along the ground: gets you out of a weapon's path.
	Escape,    // Deep capoeira duck on the feet (esquiva). Body low: kunai and shuriken pass over.
	Stagger,   // Knocked back on the feet by a hit, the way the weapon was travelling. No control until it ends.
	Combo,     // A move done by pressing two buttons together (see EDodgeCombo).
	Slip,      // A light boxer's slip on the spot: the head goes off-line to one side, or the body sways back (Retreat).
	Landing,   // A hard landing from a big aerial: a heavy crouch on the floor; any move (or, soon after, the stick) gets out.
	Stand,     // A standing dodge (hold L2): the feet stay planted while the body slips, leans, ducks or glides (EDodgeStand).
	Iaido      // Kaede's art (hold R3 / R): rooted in her stance, then the draw that cuts the steel in front of her.
};

/**
 * The standing dodges (23 Dec 2026): hold L2 (Left Alt or V) and James plants his feet; the stick then picks a dodge
 * instead of walking him. Each goes the way pushed against his facing, so the body moves the way the stick does.
 */
enum class EDodgeStand : uint8
{
	SwayLeft,   // A flick to his left: a boxer's slip, the head off the line, the feet planted.
	SwayRight,
	GlideLeft,  // Held to his left: a moonwalk glide that way (turned side-on, gliding backwards), 0.6 to 1.2 m.
	GlideRight,
	LeanBack,   // Pushed behind him: a deep Matrix lean back, the chest and head under a high blade.
	Duck,       // Pushed ahead: a boxer's bob and weave under a high throw.
	Hop,        // Cross (Space) while standing: a tuck hop on the spot over a low throw.
	LowWeave,   // Picked for a chest-high blade: a low capoeira escape out to his right (esquiva), back up on the spot.
	Count
};

/** Which way a slip goes (see ADodgeCharacter::TrySlip). */
enum class EDodgeSlip : uint8
{
	Right, // The head slips to the body's right.
	Left,
	Back   // The body sways back and down, a short step away: the light counterpart of the jump back.
};

/**
 * Moves done by pressing two buttons at once (within ADodgePlayerController::ComboSeconds of each other).
 * Each goes the way the player pushes, or the way the body faces.
 */
UENUM(BlueprintType)
enum class EDodgeCombo : uint8
{
	Hurricane, // CROSS + CIRCLE: a flying hurricane kick, spinning twice high in the air. Clears everything at its top.
	Crescent,  // CROSS + SQUARE: a leaping 360 crescent kick.
	Butterfly, // CIRCLE + SQUARE: two butterfly kicks along the ground, the body flat: kunai and shuriken pass over.
	FlipKick,  // TRIANGLE + CIRCLE: a high backflip kick, away from the way pushed.
	HopBack,   // L1 + R1: a quick jump back out of a weapon's path.
	// Added 23 Dec 2026.
	FlipUppercut, // SQUARE + TRIANGLE: a backflip away from the way pushed, landing into a rising uppercut.
	BicycleKick,  // CROSS + TRIANGLE: a flying bicycle kick, legs scissoring at hip height through the air.
	SpinBackKick, // CIRCLE + R1: a spinning back kick on the spot, the heel whipping round at head height.
	/**
	 * Not a pair: R3 alone (T on the keyboard). The boxer's taunt, standing still and wide open; a weapon passing
	 * close while he does it scores as a SHOWBOAT (combo points). Kept here so the score names it like a combo.
	 */
	Taunt,
	Count UMETA(Hidden)
};

/**
 * The player: Unreal's UE5 mannequin, animated by the template's unarmed animation blueprint
 * (idle, walk, run, jump, fall, land), plus acrobatic moves. The moves are procedural: the code
 * rotates and tucks the body, so they work without acrobatic animation files. When real flip,
 * roll and slide animations are added, they can be played in the same places.
 *
 * Hits are checked against the capsule. Rolling and sliding shrink it to 90 cm tall (crouching),
 * and jumping and flipping lift it, so the move you choose decides what you can get under or over.
 */
UCLASS()
class DODGE_API ADodgeCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	ADodgeCharacter();

	virtual void Tick(float DeltaSeconds) override;
	virtual void Landed(const FHitResult& Hit) override;

	/**
	 * Jump on the ground; in the air, a flip that jumps again (once per jump): a front flip while you push
	 * a direction (InputDirection), a backflip when you don't.
	 */
	void JumpOrFlip(const FVector& InputDirection = FVector::ZeroVector);
	/** Cloud Step (the power-up): one more jump in mid-air off a puff of cloud, once the flip is spent. True if he jumped. */
	bool TryCloudStep(const FVector& InputDirection);
	/** Cloud Step: extra mid-air jumps used since he left the floor. */
	int32 GetCloudStepsUsed() const { return CloudStepsUsed; }
	/**
	 * Triangle. With no direction: a butterfly twist on the spot. With a direction: a somersault that way, picked by
	 * where the body faces: a front somersault forward, a back somersault behind, a side somersault to either side.
	 * The body keeps facing the way it was. Ground only.
	 */
	bool TryCorkscrew(const FVector& Direction);
	/**
	 * Right-stick flick: a big aerial move the way flicked, chosen by that way against the body's facing, which it
	 * keeps: a twisting front flip forward, a high aerial backflip behind, a spinning aerial evade to either side.
	 * On the ground or once in the air (it uses up the jump's air move).
	 */
	bool TryFlick(const FVector& Direction);
	/** L1: the capoeira duck, dropping low on the feet so weapons fly over. Ground only. */
	bool TryEscape();
	/** Cartwheel in this direction (the body turns side-on to it). Ground only. */
	bool TryCartwheel(const FVector& Direction);
	/**
	 * A two-button combo move (see EDodgeCombo). It may cut short the move the first of the two buttons started,
	 * if that began only a moment ago, so pressing both together always gives the combo.
	 */
	bool TryCombo(EDodgeCombo Combo, const FVector& Direction);
	/** The combo's name as shown on screen, for example "HURRICANE KICK". */
	static const TCHAR* GetComboName(EDodgeCombo Combo);

	/** Dive roll in this direction. Ground only. */
	bool TryRoll(const FVector& Direction);
	/** Slide in this direction. Ground only. */
	bool TrySlide(const FVector& Direction);
	/**
	 * L3 (X on the keyboard): a light boxer's slip on the spot, picked by the way pushed against the body's facing: to
	 * either side, the head slips that way; behind, he sways back and steps away (the light jump back). Ahead or no
	 * direction: he slips away from the side the nearest incoming weapon is on. Short, and any other move can follow
	 * it once the head is off-line. Ground only.
	 */
	bool TrySlip(const FVector& Direction);
	/** R3 (T on the keyboard): the boxer's taunt (see EDodgeCombo::Taunt). Ground only. */
	bool TryTaunt();
	bool IsTaunting() const { return CurrentMove == EDodgeMove::Combo && CurrentCombo == EDodgeCombo::Taunt; }
	/**
	 * The stick is pushed while a light move plays (a slip, a hard landing, the taunt): once it is past its committed
	 * part, the move is let go so he walks off. True if the player has control again.
	 */
	bool SteerOutOfMove(const FVector& Input);

	// ---- Standing dodges (23 Dec 2026, see EDodgeStand) ----
	/** The player holds the stand button this frame (it lapses unless called again next frame). Plants the feet. */
	void HoldStandMode();
	bool IsInStandMode() const;
	/**
	 * A standing dodge. Ground only. A stand dodge (or a slip) past its committed part is cut short by the next one;
	 * asked for before then, it waits a moment and follows (chains: lean, sway, duck...). bFullGlide: a glide runs to its
	 * full length without the stick holding it (the auto-pick, the autopilot).
	 */
	bool TryStandDodge(EDodgeStand Kind, bool bFullGlide = false);
	/** The stand button pressed with the stick centred: the dodge that fits the nearest incoming weapon (see PickStandDodge). */
	bool TryStandDodgeAuto();
	/** While a glide plays: the stick still holds it (bHeld) or has let go; it stops at the limit or soon after letting go. */
	void SteerGlide(bool bHeld);
	/** The stick's push (world, screen-turned) as a stand dodge: to his side a sway (or bHeld: a glide), behind a lean, ahead a duck. */
	EDodgeStand StandDodgeForPush(const FVector& Push, bool bHeld) const;
	bool IsStandDodging() const { return CurrentMove == EDodgeMove::Stand; }
	EDodgeStand GetCurrentStand() const { return CurrentStand; }
	bool IsGliding() const { return IsStandDodging() && (CurrentStand == EDodgeStand::GlideLeft || CurrentStand == EDodgeStand::GlideRight); }
	/** How far (cm) his feet have travelled since this stand dodge began (the style reward wants under a metre). */
	float GetStandTravel() const;

	// ---- Snow and ice (23 Dec 2026, DodgeCharacterSnow.cpp; all the tuning is in DodgeSurface.h/.cpp) ----
	/** The footing under him this frame: level 2's snow, its ice patches, the Ice Skates; level 1's plain floor. */
	const FDodgeFooting& GetFooting() const { return Footing; }
	/** How far onto level 2's ice he stands (0..1). */
	float GetIceUnderfoot() const { return IceUnderfoot; }
	/** On the Ice Skates power-up and skating (not while the stand button plants him). */
	bool IsSkating() const { return bSkating; }
	/** The name shown when a weapon passes during it, for example "MATRIX LEAN". */
	static const TCHAR* GetStandName(EDodgeStand Kind);
	/**
	 * The stand dodge playing now, or one that ended a moment ago (a weapon is scored a few frames after it passes):
	 * which, and how far the feet had travelled. False if none.
	 */
	bool GetRecentStand(EDodgeStand& OutKind, float& OutTravel) const;
	/**
	 * Which stand dodge fits a weapon at WeaponLocation moving at WeaponVelocity (radius WeaponRadius) for a body at
	 * Body (feet at FloorZ) facing Forward: where its line crosses him and at what height. Low: the hop; a big one
	 * (the fuma): a glide out of its way; head height: the lean back (coming from ahead) or the duck; chest height: a
	 * sway to the side it will not pass, or the low weave if it comes straight at him. Static, so it can be tested.
	 */
	static EDodgeStand PickStandDodge(const FVector& Body, const FVector& Forward, float FloorZ, const FVector& WeaponLocation,
		const FVector& WeaponVelocity, float WeaponRadius);
	/** Checks PickStandDodge on the four weapons from several sides; logs "DodgeStand: selftest ..." lines. True if all pass. */
	static bool RunStandSelfTest();

	/** One part of the body the hits are tested on: a capsule along two of the mannequin's bones. */
	struct FBodyPartBones
	{
		FName From;
		FName To;
		float Radius;
		/** How far the capsule carries on past To (the hand, the toes, the top of the head). */
		float Extend;
	};
	/** The parts GetGapToSphere and SweepHitsBody test, for tools that need the same body (the trailer autopilot). */
	static TConstArrayView<FBodyPartBones> GetBodyPartBones();

	EDodgeMove GetCurrentMove() const { return CurrentMove; }
	/** Which way the slip goes; only meaningful while GetCurrentMove() is EDodgeMove::Slip. */
	EDodgeSlip GetCurrentSlip() const { return CurrentSlip; }
	/** The combo being done; only meaningful while GetCurrentMove() is EDodgeMove::Combo. */
	EDodgeCombo GetCurrentCombo() const { return CurrentCombo; }
	bool IsPerformingMove() const { return CurrentMove != EDodgeMove::None; }
	/** In a roll or slide, which move the character along by themselves. */
	bool IsInGroundMove() const
	{
		return CurrentMove == EDodgeMove::Roll || CurrentMove == EDodgeMove::Slide || CurrentMove == EDodgeMove::Escape
			|| (CurrentMove == EDodgeMove::Combo && bComboLow);
	}
	/** In a move that carries the character along by itself, so the player's steering is ignored. */
	bool IsSelfPropelled() const
	{
		return IsInGroundMove() || CurrentMove == EDodgeMove::Cartwheel || CurrentMove == EDodgeMove::Stagger
			|| CurrentMove == EDodgeMove::Combo || CurrentMove == EDodgeMove::Slip || CurrentMove == EDodgeMove::Landing
			|| CurrentMove == EDodgeMove::Stand || CurrentMove == EDodgeMove::Iaido;
	}
	/** Mid-move or in the air: a close call now counts as an acrobatic dodge. */
	bool IsDodging() const;

	/**
	 * Distance from the player's body to a sphere, surface to surface; negative if they overlap. The body is his
	 * real pose: head, torso and each limb as a capsule following the bones, so a blade under a flip misses.
	 */
	float GetGapToSphere(const FVector& Center, float Radius) const;

	/** Whether a ball of this radius moving from A to B touches his body (or the shield bubble, while it is up). */
	bool SweepHitsBody(const FVector& A, const FVector& B, float Radius, FVector* OutPoint = nullptr) const;

	/** Called by a projectile that touches the player. Returns false if the hit did not count. */
	bool TryTakeHit(const FVector& ProjectileVelocity);

	// ---- Super Speed's defence (25 Dec 2026): speed is the dodge ----
	/**
	 * Under Super Speed and really moving (running at OutrunRunFraction of his boosted run or more, or in any dodge
	 * move but a stand dodge, the taunt, a stagger or a hard landing) James is too fast to hit: a weapon or icicle that
	 * touches him goes through a speed afterimage instead. Standing still, in stand mode or barely moving, he is hit.
	 */
	bool IsOutrunning() const;
	/**
	 * Asked before TryTakeHit by everything that hits (weapons, icicles). If he is outrunning it, the blow at Where (the
	 * weapon flying at WeaponVelocity) misses: the afterimage flickers there, and it scores TOO FAST
	 * (ADodgeGameMode::RegisterOutrun). True if it missed; the caller lets the weapon fly on and never tests it again.
	 */
	bool TryOutrunHit(const FVector& Where, const FVector& WeaponVelocity, bool bIcicle = false);
	/** The rule itself, pure so the self-test can check it. SpeedBlend: ADodgeGameMode::GetSpeedBlend. */
	static bool OutrunsHit(float SpeedBlend, EDodgeMove Move, bool bTaunting, bool bStandMode, float Speed2D, float BoostedRunSpeed);
	/** Checks OutrunsHit; logs "DodgeOutrun: selftest ..." lines. True if all pass. */
	static bool RunOutrunSelfTest();
	/** Below this share of his Super Speed run (750 x 1.36 cm/s), running alone does not outrun a weapon. */
	static constexpr float OutrunRunFraction = 0.55f;
	/** Weapons that have gone through his afterimage so far (the -DodgeOutrunTest run reads it). */
	int32 GetOutrunCount() const { return OutrunCount; }
	/**
	 * Where on the body the blow about to be passed to TryTakeHit (this frame) landed, for the hit reaction: the struck
	 * part snaps away from it. Without one, the reaction guesses from the weapon's direction.
	 */
	void SetHitContact(const FVector& WorldPoint);

	int32 GetLives() const { return Lives; }
	/** Floor level under the player, for dust. */
	FVector GetFeetLocation() const;
	int32 GetMaxLives() const { return MaxLives; }

	// ---- Power-ups ----
	/** A bubble that stops the next hit, for Seconds or until it does. */
	void GiveShield(float Seconds);
	bool HasShield() const { return ShieldRemaining > 0.f; }
	float GetShieldRemaining() const { return ShieldRemaining; }
	/** One more life, up to the most you can have. Returns false if already full. */
	bool AddLife();
	/** Kick-back: Charges kicks to use within Seconds. A weapon about to hit is kicked back at the ninja who threw it. */
	void GiveKickBack(int32 Charges, float Seconds);
	bool HasKickBack() const { return !bDead && KickBackCharges > 0 && KickBackRemaining > 0.f; }
	int32 GetKickBackCharges() const { return HasKickBack() ? KickBackCharges : 0; }
	float GetKickBackRemaining() const { return HasKickBack() ? KickBackRemaining : 0.f; }
	/** How close (cm, weapon surface to body) an incoming weapon gets before it is kicked back. */
	float GetKickBackReach() const { return KickBackReach; }
	/**
	 * Spends one kick on a weapon at WeaponLocation. Free to move, James turns and throws a quick crescent kick at it;
	 * mid-move (a flip, a roll) the move carries on and the weapon is struck anyway. False if no kicks are left.
	 */
	bool UseKickBack(const FVector& WeaponLocation);
	bool IsDead() const { return bDead; }
	bool IsInvulnerable() const { return InvulnerableRemaining > 0.f; }
	double GetLastHitRealTime() const { return LastHitRealTime; }

	/** For the showcase recording: ignore hits. */
	void SetGodMode(bool bEnabled) { bGodMode = bEnabled; }
	/**
	 * Practice (24 Dec 2026, DodgePractice.h): the move drills the move playing now counts for, as bits of
	 * DodgePractice::EDrill (0 when standing or running). Defined in DodgePractice.cpp.
	 */
	int64 GetPracticeDrillMask() const;
	/** For the showcase recording: take one hit now from a weapon moving at Velocity (the last life if bFatal). */
	void ShowcaseHit(const FVector& Velocity, bool bFatal)
	{
		const bool bWasGod = bGodMode;
		bGodMode = false;
		InvulnerableRemaining = 0.f;
		if (bFatal)
		{
			Lives = 1;
		}
		TryTakeHit(Velocity);
		bGodMode = bWasGod;
	}
	void SetCameraDistance(float Distance, bool bUseLag);

	/** Turns the camera (its pitch and its yaw around the player), for example to watch moves side-on. */
	void SetCameraAngle(float Pitch, float Yaw);

	/**
	 * Camera shake: adds trauma (0 to 1, it adds up and dies away in about half a second). The shake grows with the
	 * square of the trauma, so small amounts stay subtle. Counted in real time, so it still shakes in slow motion.
	 */
	void AddCameraTrauma(float Amount);
	/** A springy camera jolt: Centimetres along WorldDirection, plus FOVDegrees of zoom (+ wider), settling in ~0.3 s. */
	void AddCameraKick(const FVector& WorldDirection, float Centimetres, float FOVDegrees = 0.f);

	// ---- Camera style and title drift (settings + menus work; see DodgeSettings.h) ----
	/**
	 * Takes a camera style's resting numbers (pitch, distance, FOV, turn, push-in amounts). The player's chosen style
	 * is applied by itself when the settings change; SetCameraAngle / SetCameraDistance (showcase, lab) take the
	 * camera over by hand and the style is left alone after that, until this is called again.
	 */
	void ApplyCameraStyle(const FDodgeCameraStyleInfo& Style);
	/** The title screen's slow cinematic drift round the arena, with the player off to the right; eases in and out. */
	void SetTitleCamera(bool bOn) { bTitleCamera = bOn; }
	/** The camera's turn round the player (degrees): input is turned by it, so up on the stick is up on screen. */
	float GetCameraYaw() const { return CameraYaw; }
	/** While the game is paused (the pause menu's settings preview the camera live): moves the camera on by hand. */
	void TickCameraWhilePaused(float RealDeltaSeconds);

	// ---- Victory (DodgeCharacterVictory.cpp): the level-clear celebration. Nothing here changes moves or hits. ----
	/** The visible character (James), whose pose the Shadow Clone decoys copy. */
	USkeletalMeshComponent* GetSkin() const { return Skin; }
	/** The celebration's camera: from wherever it is, it swings round to a low three-quarter view of his front. */
	void StartVictoryCamera();
	/** Moves the celebration's camera on (real seconds), and turns him to face it a little. */
	void UpdateVictoryCamera(float RealDeltaSeconds);
	/**
	 * His celebration when the level is won: both fists raised and held, then lowered, then a formal bow to the
	 * ninjas before the results. False if he is mid-move, in the air or still moving (the victory tries again).
	 */
	bool PlayVictoryPose();
	/** The bow to the ninjas (at the level's start, under the "LEVEL N" banner): he turns to one and bows. */
	bool PlayBow();

	// ---- Heroes (character select, 25 Dec 2026; DodgeCharacterHero.cpp, DodgeHero.h) ----
	EDodgeHero GetHero() const { return Hero; }
	/**
	 * Becomes this hero: her mesh and retargeter (James's mesh tinted in her colour while hers is not imported yet), her
	 * lives, her run, her props. Done by itself from the session's pick while waiting to start or in practice.
	 */
	void ApplyHero(EDodgeHero NewHero);
	/** The retargeter for the hero's mesh (UDodgeRetargetAnimInstance asks), or null before ApplyHero. */
	UIKRetargeter* GetHeroRetargeter() const;
	/** The stand-in's tint (an overlay on James's mesh), or null when the hero wears her own mesh. */
	UMaterialInterface* GetHeroOverlay() const;
	/** Her own mesh is missing: James's is shown, tinted. */
	bool IsHeroStandIn() const { return bHeroStandIn; }
	/** The select screen: he turns slowly on the spot so the hero can be seen from every side (and back when it ends). */
	void SetPreviewTurn(bool bOn);
	/** Kaede and Tsuki have an art on R3 (R on the keyboard); James has none (R3 is his taunt). */
	bool HasHeroArt() const { return Hero != EDodgeHero::James; }
	/** The art button is held this frame (Kaede: her stance, released to cut). Lapses unless called again next frame. */
	void HoldHeroArt();
	/** The art button was pressed this frame (Tsuki: the rewind step). */
	void PressHeroArt();
	/** The stick while the art roots her (Kaede turns in place to face it). */
	void SteerHeroArt(const FVector& Input);
	/** 0 when the art can be used, 1 just after: for the HUD's prompt. */
	float GetHeroArtCooldown01() const;
	/** In Kaede's stance, ready to draw (the HUD's prompt says release). */
	bool IsIaidoReady() const;
	/** Kaede's draw has cut and she is resheathing: rooted and open. */
	bool IsIaidoRecovering() const;
	/** Kaede: into the stance (false if she cannot: in the air, mid-move, dead). Release with ReleaseIaido. */
	bool TryIaidoReady();
	/** Kaede: the draw. Cuts what is in the arc now, and what enters it in the next DodgeHero::IaidoEdgeSeconds. */
	void ReleaseIaido();
	/** Tsuki: snaps back to where she was DodgeHero::RewindSeconds ago. False on cooldown, staggered or dead. */
	bool TryRewind();
	/** Where the rewind step would put her feet now (bValid false if there is no such point yet). For the autopilot. */
	FVector GetRewindTarget(bool& bValid) const;
	/** Game seconds since her last rewind step (a large number if none). */
	float GetSecondsSinceRewind() const;
	/** The name of the acrobatic that is standing in for the current move's usual clip (RUNNING FLIP...), or null. */
	const TCHAR* GetMoveVariantName() const { return CurrentMove != EDodgeMove::None ? MoveVariantName : nullptr; }
	/**
	 * Kaede's rule, pure so the self-test can check it: whether a weapon at Weapon (radius Radius, of Type, still
	 * incoming) is in the arc of a draw by a body at Body facing Forward. Fuma shuriken are too big to cut.
	 */
	static bool IaidoCanCut(const FVector& Body, const FVector& Forward, const FVector& Weapon, float Radius, EDodgeProjectileType Type);
	/** Seconds until a weapon at Weapon moving at Velocity reaches a body at Body (a large number if it is not closing). */
	static float SecondsToBody(const FVector& Body, const FVector& Weapon, const FVector& Velocity, float Radius);
	/** Checks the heroes' rules; logs "DodgeHero: selftest ..." lines. True if all pass. */
	static bool RunHeroSelfTest();

protected:
	virtual void BeginPlay() override;

	/** The resting camera: its pitch (degrees), distance (cm) and field of view. Moves and dodge moments push in from here. */
	UPROPERTY(EditAnywhere, Category = "Dodge|Camera")
	float CameraPitch = -40.f;

	UPROPERTY(EditAnywhere, Category = "Dodge|Camera")
	float CameraArm = 1250.f;

	UPROPERTY(EditAnywhere, Category = "Dodge|Camera")
	float CameraFOV = 65.f;

	float CameraYaw = 0.f;
	/** Eased 0 to 1 while a move is playing, for a slight push-in. */
	float MoveCameraPush = 0.f;
	// Camera style (ApplyCameraStyle): push-in amounts, lead, aim height and sideways shift; the settings revision seen.
	float StyleMovePush = 0.2f;
	float StyleDodgePush = 1.f;
	float StyleLead = 1.f;
	float StyleAimHeight = 96.f;
	float StyleSide = 0.f;
	int32 AppliedSettingsRevision = -1;
	/** SetCameraAngle / SetCameraDistance were called: the showcase or lab owns the camera, not the style. */
	bool bCameraManual = false;
	/** The title drift: wanted, eased 0..1, and its clock (real seconds). */
	bool bTitleCamera = false;
	float TitleCamBlend = 0.f;
	float TitleCamClock = 0.f;
	void UpdateCamera(float RealDeltaSeconds);

	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UCameraComponent> Camera;


	/** What the player sees: a Mixamo character that copies the hidden mannequin's pose (see UDodgeRetargetAnimInstance). */
	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<USkeletalMeshComponent> Skin;

	/** The long tails of James's headband, simulated (the rest of his gi is in the Skin's mesh; see DodgePlayerOutfit.h). */
	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UDodgeHeadbandTails> HeadbandTails;

	/** Body pose held during rolls and slides, instead of the running legs. */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	TObjectPtr<UAnimSequenceBase> GroundMovePose;

	/**
	 * Real animations for the moves (in place, no root motion, on the UE5 mannequin skeleton). Each is stretched
	 * to fit its move. If left empty, they are loaded from /Game/Dodge/Animations/A_Dodge_Flip, A_Dodge_Roll and
	 * A_Dodge_Slide when those exist; a move with no animation is done by code instead.
	 */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	TObjectPtr<UAnimSequenceBase> FlipAnimation;

	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	TObjectPtr<UAnimSequenceBase> RollAnimation;

	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	TObjectPtr<UAnimSequenceBase> SlideAnimation;

	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	TObjectPtr<UAnimSequenceBase> BackFlipAnimation;

	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	TObjectPtr<UAnimSequenceBase> CorkscrewAnimation;

	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	TObjectPtr<UAnimSequenceBase> CartwheelAnimation;

	/** Side somersaults (capoeira macaco): B goes to the body's right, A to its left (mesh +X is the body's left). */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	TObjectPtr<UAnimSequenceBase> SideFlipRightAnimation;

	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	TObjectPtr<UAnimSequenceBase> SideFlipLeftAnimation;

	/** Right-stick flicks: the twisting front flip, the high aerial backflip, the aerial evade, and the capoeira escape. */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	TObjectPtr<UAnimSequenceBase> TwistFlipAnimation;

	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	TObjectPtr<UAnimSequenceBase> AerialBackFlipAnimation;

	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	TObjectPtr<UAnimSequenceBase> AerialEvadeAnimation;

	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	TObjectPtr<UAnimSequenceBase> EscapeAnimation;

	// ---- Added 23 Dec 2026 (Mixamo): slips, the hard landing, and the clips that are not moves ----
	/** The slips: the head off-line to the right and to the left (the same clip mirrored), and the sway back. */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	TObjectPtr<UAnimSequenceBase> SlipRightAnimation;

	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	TObjectPtr<UAnimSequenceBase> SlipLeftAnimation;

	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	TObjectPtr<UAnimSequenceBase> RetreatAnimation;

	/** Landing from a big aerial (a fall faster than HardLandingSpeed): a deep crouch that takes the weight. */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	TObjectPtr<UAnimSequenceBase> HardLandingAnimation;

	/** His fighting stance, looped once he has stood still a moment (instead of the template's plain idle). */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	TObjectPtr<UAnimSequenceBase> StanceAnimation;

	/** A small flinch: the shield takes a blow, or a blade grazes him. */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	TObjectPtr<UAnimSequenceBase> FlinchAnimation;

	/** The formal bow (level start, end of the victory) and the victory's raised fists. */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	TObjectPtr<UAnimSequenceBase> BowAnimation;

	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	TObjectPtr<UAnimSequenceBase> VictoryAnimation;

	/** How much faster than recorded the slips play: quick enough to dodge with, slow enough to read. */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float SlipPlayRate = 1.45f;

	/** A landing at least this fast (cm/s down; a plain jump lands at about 650, a jump and a flip under 1000). */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float HardLandingSpeed = 1050.f;

	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float HardLandingPlayRate = 1.25f;

	/** Seconds of standing still before the fighting stance blends in. */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float StanceDelay = 0.5f;

	/** The taunt's first part, which can't be cut short: that is the risk. */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float TauntCommitSeconds = 0.6f;

	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float FlickSpeed = 700.f;

	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float FlickJumpZ = 820.f;

	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float EscapeDuration = 1.05f;

	/**
	 * How far (cm) the escape carries the body, in the mannequin's mesh axes (X to the body's LEFT, Y forward): the
	 * hips' drift in the clip (see the import report), so the feet stay put. -17 is 17 cm to his right.
	 */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	FVector2D EscapeTravel = FVector2D(-17.f, 25.f);

	/** Triangle with a direction: how fast the somersault carries the body that way, and how high it goes. */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float SomersaultSpeed = 650.f;

	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float SomersaultJumpZ = 700.f;

	/** The side somersault stays lower: a hand goes down to the floor. */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float SideSomersaultJumpZ = 480.f;

	UPROPERTY(EditAnywhere, Category = "Dodge")
	int32 MaxLives = 3;

	/** Seconds of safety after a hit, while the player staggers and recovers. */
	UPROPERTY(EditAnywhere, Category = "Dodge")
	float InvulnerableSeconds = 1.2f;

	/** How much faster than recorded the hit reactions and the death fall play. */
	UPROPERTY(EditAnywhere, Category = "Dodge")
	float HitReactionPlayRate = 1.2f;

	UPROPERTY(EditAnywhere, Category = "Dodge")
	float DeathPlayRate = 1.1f;

	/** Hit reactions and death falls: front, back, left, right (see the import report for their drifts). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAnimSequenceBase>> HitAnimations;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UAnimSequenceBase>> DeathAnimations;

	/** The combo moves' clips, in EDodgeCombo order (A_Dodge_Hurricane, ...). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAnimSequenceBase>> ComboAnimations;

	/** The shield power-up: a glowing bubble around the body. */
	UPROPERTY(VisibleAnywhere, Category = "Dodge")
	TObjectPtr<UStaticMeshComponent> ShieldBubble;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ShieldMaterial;

	/** Kick-back's reach (see GetKickBackReach) and how long the quick kick plays (the crescent kick clip, sped up). */
	UPROPERTY(EditAnywhere, Category = "Dodge|Power-ups")
	float KickBackReach = 170.f;

	UPROPERTY(EditAnywhere, Category = "Dodge|Power-ups")
	float KickAnimationSeconds = 0.5f;

	// Move lengths fit the Mixamo clips (1.73 s roll, 1.2 s slide, 1.07 s flip) played about 1.3x to 1.9x faster:
	// quick enough to dodge with, slow enough that the motion still looks human.
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float RollDuration = 0.9f;

	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float RollSpeed = 850.f;

	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float SlideDuration = 0.9f;

	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float SlideStartSpeed = 1300.f;

	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float SlideEndSpeed = 550.f;

	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float FlipDuration = 0.8f;

	/** Upward speed the flip gives, like a second jump. */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float FlipJumpZ = 720.f;

	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float BackFlipDuration = 0.8f;

	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float CorkscrewDuration = 0.92f;

	/** Upward speed of the corkscrew leap (a normal jump is 650). */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float CorkscrewJumpZ = 720.f;

	/** Sideways speed of the corkscrew leap. */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float CorkscrewSpeed = 550.f;

	/** Seconds from the press until he's back on his feet (the clip from CartwheelClipStart to CartwheelClipEnd). */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float CartwheelDuration = 0.95f;

	/** The part of A_Dodge_Cartwheel the move plays (seconds of the clip); the stand-up after it blends away. */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float CartwheelClipStart = 0.1f;

	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float CartwheelClipEnd = 1.4f;

	/** Travel against the clip's natural speed (1 = hands and feet stay exactly planted; about 2.4 m in all). */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float CartwheelTravelScale = 1.05f;

	float CartwheelClipRate = 1.f;

	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float CartwheelSpeed = 1000.f;

	/**
	 * Which way the cartwheel clip travels for the body: +1 if it goes to the body's right, -1 to its left.
	 * The body is turned side-on so the clip's travel matches the direction asked for.
	 */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float CartwheelClipSide = 1.f;

	/** Pause after a roll or slide before the next one. */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float GroundMoveCooldown = 0.2f;

	/** Half the capsule height while rolling or sliding (the body is 2x this tall). */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float LowHalfHeight = 45.f;

private:
	/** One piece of the body for hits: a capsule from A to B. Rebuilt from the bones once a frame. */
	struct FBodyPart
	{
		FVector A;
		FVector B;
		float Radius;
	};
	mutable TArray<FBodyPart> BodyParts;
	/** The frame the parts were built in; they are built again in a new frame, or once the bones have moved (posed). */
	mutable uint64 BodyPartsFrame = MAX_uint64;
	mutable bool bBodyPoseChanged = true;
	/** GetBodyPartBones' bones as indices into the mannequin's skeleton (two per part), found once per mesh. */
	mutable TArray<int32> BodyBoneIndices;
	mutable TWeakObjectPtr<const USkeletalMesh> BodyBonesMesh;
	FDelegateHandle BoneFinalizedHandle;
	FDelegateHandle ActorSpawnedHandle;
	const TArray<FBodyPart>& GetBodyParts() const;
	/** A weapon (or anything else that tests hits on him) ticks after his pose this frame, never on the last one's. */
	void TickAfterPose(AActor* Other);
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	// ---- Light moves and the clips that are not moves (23 Dec 2026) ----
	/** If a light move (slip, hard landing, taunt) is past its committed part, ends it. True if no move is left. */
	bool ReleaseLightMove();
	EDodgeSlip CurrentSlip = EDodgeSlip::Right;
	/** Where a slip or hard landing carries the capsule over its length (world space: the clip's hip drift). */
	FVector LightMoveTravel = FVector::ZeroVector;
	void StartHardLanding();
	/** Combo-specific: the backflip uppercut's punch, played on the floor after the landing. */
	bool bComboLanded = false;
	/** Airborne clips with no landing of their own (the bicycle kick): blending back out before the feet touch down. */
	bool bAirClipBlendingOut = false;

	// ---- Standing dodges (23 Dec 2026) ----
	/** The clips, in EDodgeStand order (the sways reuse the slips' clips). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAnimSequenceBase>> StandAnimations;
	/** The last frame HoldStandMode was called, and whether stand mode was on the frame before (to plant on entering). */
	uint64 StandModeFrame = 0;
	bool bWasInStandMode = false;
	/** Where his feet were as this stand dodge began. */
	FVector StandStartFeet = FVector::ZeroVector;
	/** The yaw the body turns to over the dodge's first moments (the glide turns side-on; the lean faces the blade). */
	float StandTurnYaw = 0.f;
	bool bStandTurn = false;
	/** The glide: his facing before it (turned back to at the end), its direction, how far it has gone, and the stick. */
	float GlideReturnYaw = 0.f;
	bool bGlideReturn = false;
	double GlideReturnStartTime = -100.0;
	FVector GlideDirection = FVector::ZeroVector;
	bool bGlideHeld = true;
	float GlideTravelled = 0.f;
	/** Played the moonwalk's floor scuff this far into the glide (cm), so it scuffs once each stride. */
	float GlideScuffAt = 0.f;
	/** How fast the current stand dodge's clip plays, and how many times it may loop (the glide's stride). */
	float StandClipRate = 1.f;
	int32 StandClipLoops = 1;
	/** The last stand dodge to end, for a weapon scored just after it (GetRecentStand). */
	EDodgeStand LastStandKind = EDodgeStand::SwayLeft;
	float LastStandTravel = 0.f;
	double LastStandEndTime = -100.0;
	bool bGlideFull = false;
	/** A stand dodge asked for while the last was still committed: started once it may be (within StandBufferSeconds). */
	EDodgeStand PendingStand = EDodgeStand::SwayLeft;
	bool bPendingStand = false;
	/** The stand dodge playing now was the auto-pick's (the stand button with the stick centred): practice's READ THE BLADE drill. */
	bool bLastStandAuto = false;
	bool bPendingFullGlide = false;
	double PendingStandTime = -100.0;
	bool StartStand(EDodgeStand Kind);
	void UpdateStand(float DeltaSeconds);
	/** Each frame: planting on entering stand mode, the turns (side-on for the glide and back), the buffered dodge. */
	void TickStand(float DeltaSeconds);
	/** EndMove of a stand dodge: remembers it for the score, puts the movement back, and turns back after a glide. */
	void OnStandEnded();
	/** How long the current stand dodge is committed (seconds), or -1 if it cannot be cut short (the hop in the air). */
	float GetStandCommitSeconds() const;

	/** Clips played in the move slot outside moves: the stance, the bow, the victory and the flinch. */
	enum class EAmbient : uint8 { None, Stance, Bow, Victory, VictoryLower, VictoryBow, Flinch, Glide };
	EAmbient Ambient = EAmbient::None;
	TWeakObjectPtr<UAnimMontage> AmbientMontage;
	float AmbientStillSeconds = 0.f;
	/** The bow turns him to face a ninja first: the yaw wanted, while bAmbientTurn. */
	float AmbientTurnYaw = 0.f;
	bool bAmbientTurn = false;
	/** The level's phase last frame (EDodgePhase), so the bow plays once as the level starts. */
	uint8 LastPhase = 0;
	float BowPendingSeconds = 0.f;
	void UpdateAmbient(float DeltaSeconds);
	UAnimMontage* PlayAmbient(EAmbient Kind, UAnimSequenceBase* Clip, float Rate, float StartAt, float BlendIn, float BlendOut,
		int32 Loops = 1);
	void StopAmbient(float BlendOut);
	/** A small flinch from a blow coming from From (world), if he stands about still and it comes from in front. */
	void PlayFlinch(const FVector& From);

	void StartMove(EDodgeMove Move, float Duration, const FVector& Direction);
	/** Plays instead of the move's usual animation, for the current move only (directional somersaults). */
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> MoveAnimationOverride;
	UAnimSequenceBase* GetMoveAnimation(EDodgeMove Move) const;
	/** Ends the move; its animation blends back to running over BlendOutSeconds (and keeps playing while it does). */
	void EndMove(float BlendOutSeconds = 0.18f);
	/** Plays a move's clip in the move slot from StartAt seconds in. */
	UAnimMontage* PlayMoveClip(UAnimSequenceBase* Clip, float Rate, float StartAt, float BlendIn, float BlendOut, int32 Loops = 1);
	/**
	 * Seconds until the body lands, from its height above the floor below and its upward speed (a launch still
	 * waiting for the next movement update counts).
	 */
	float PredictSecondsToLand() const;
	/** Airborne clips run in step with the flight: TouchDown (clip seconds) lines up with the real landing. */
	TWeakObjectPtr<UAnimMontage> MoveMontage;
	float AirClipTouchDown = -1.f;
	float AirClipRate = 1.f;
	/** The side somersault is done on the floor (a hand goes down), not in the air. */
	bool bGroundSomersault = false;
	float GroundSomersaultSpeed = 0.f;

	/** Leaning into turns: the body tips about the feet toward the inside of the turn. */
	float LeanRoll = 0.f;
	FVector LastVelocity = FVector::ZeroVector;
	/** On the skates: how far (degrees) he tucks forward over the blades. */
	float SkateTuck = 0.f;
	/** Leaning back against a skid on the snow (degrees). */
	float SkidLean = 0.f;
	void UpdateLean(float DeltaSeconds);

	/** Weapons being watched for a perfect dodge (one passing very close while mid-move). */
	struct FWatchedWeapon
	{
		TWeakObjectPtr<AActor> Weapon;
		FVector LastLocation = FVector::ZeroVector;
		float BestGap = 1.e6f;
		/** Where the weapon was at its closest. */
		FVector BestLocation = FVector::ZeroVector;
		bool bMoveAtBest = false;
		bool bDone = false;
	};
	TArray<FWatchedWeapon> WatchedWeapons;
	void UpdateWeaponWatch();
	void PerfectDodge(const AActor* Weapon, const FVector& Velocity);
	/** The perfect dodge's tiny hit-stop: the body alone freezes for a moment (real seconds). */
	float FreezeRemaining = 0.f;
	float FrozenDilation = 1.f;
	float DilationBeforeFreeze = 1.f;
	double LastPerfectDodgeRealTime = -100.0;
	void UpdateMove(float DeltaSeconds);
	/** Rotates the body about the hips, moves it by Offset and scales it, all relative to the capsule. */
	void ApplyBodyPose(const FQuat& Rotation, const FVector& Offset, float Scale);
	void ResetBodyPose();
	void Die(const FVector& HitDirection);

	EDodgeMove CurrentMove = EDodgeMove::None;
	float MoveElapsed = 0.f;
	float MoveDuration = 0.f;
	FVector MoveDirection = FVector::ForwardVector;
	/** Where a stagger carries the capsule over its length, in world space (the clip's hip drift). */
	FVector StaggerTravel = FVector::ZeroVector;
	/** Picks the clip whose drift (mesh axes: X to the body's left, Y forward) best matches the way the hit pushes. */
	int32 PickReaction(const FVector& PushDirection, const FVector2D* Drifts, const TArray<TObjectPtr<UAnimSequenceBase>>& Clips) const;
	float GroundMoveCooldownRemaining = 0.f;
	/** The combo being done, while CurrentMove is Combo: low ones crouch the capsule, grounded ones run along the floor. */
	EDodgeCombo CurrentCombo = EDodgeCombo::Hurricane;
	/** The stand dodge being done, while CurrentMove is Stand. */
	EDodgeStand CurrentStand = EDodgeStand::SwayLeft;
	bool bComboLow = false;
	bool bComboGrounded = false;
	float ComboGroundSpeed = 0.f;
	/** Real time the player last left the ground by jumping, so a combo pressed just after the jump still counts. */
	double LastJumpWorldTime = -100.0;
	/** The last jump in mid-air (a flip or a cloud step), and the cloud steps used this leap. */
	double LastAirJumpWorldTime = -100.0;
	int32 CloudStepsUsed = 0;
	/** How hard a cloud step pushes him up (cm/s), a little less than a flip's jump. */
	float CloudStepJumpZ = 660.f;
	/** Super Speed's run speed was applied last frame (so it is put back once it ends). */
	bool bSpeedRunApplied = false;
	float ShieldRemaining = 0.f;
	int32 KickBackCharges = 0;
	float KickBackRemaining = 0.f;
	/** While the quick kick plays, the body keeps facing the weapon instead of turning to its run. */
	float KickFacingRemaining = 0.f;
	/** Time to the next ember drifting off the feet while kick-back is ready. */
	float KickEmberRemaining = 0.f;
	bool bAirFlipUsed = false;
	/** True while the current move plays a real animation rather than being posed by code. */
	bool bMoveUsesAnimation = false;

	float DefaultMaxAcceleration = 0.f;
	float DefaultMaxWalkSpeed = 0.f;
	float DefaultMaxWalkSpeedCrouched = 0.f;

	/** Camera juice (see AddCameraTrauma, AddCameraKick): shake, spring jolts, the follow point and its lead. */
	float CameraTrauma = 0.f;
	/** Eases to 1 after death: the camera drifts slowly down and in on the fallen body. */
	float DeathCamBlend = 0.f;
	float ShakeClock = 0.f;
	FVector KickOffset = FVector::ZeroVector;
	FVector KickVelocity = FVector::ZeroVector;
	float FOVKick = 0.f;
	float FOVKickVelocity = 0.f;
	float FringeKick = 0.f;
	float CameraGroundZ = 0.f;
	bool bCameraGroundValid = false;
	FVector CameraLead = FVector::ZeroVector;
	/** Time to the next puff of dust behind a slide or roll. */
	float SlideDustRemaining = 0.f;

	// ---- Snow and ice (DodgeCharacterSnow.cpp) ----
	FDodgeFooting Footing;
	float IceUnderfoot = 0.f;
	bool bSkating = false;
	/** The footing was changed from the character's own (so it is put back once he leaves level 2 or the skates). */
	bool bFootingApplied = false;
	/** The ground move's length scale it started with (its length is fixed then). */
	float MoveTimeScale = 1.f;
	/** A glide's distance scale on the footing it started on (its score counts the plain distance). */
	float StandTravelScale = 1.f;
	/** Skids: spray every so often while he slows with the stick let go or reversed, a crunch as one starts. */
	float SkidSprayRemaining = 0.f;
	bool bSkidding = false;
	double LastSkidSoundTime = -100.0;
	/** The stand button was down last frame (its press at speed is a hockey stop). */
	bool bStandStopSprayed = false;
	/** The skates: the stride's play rate, the carve's hiss and the trail of chips behind the blades. */
	float SkateCarveRemaining = 0.f;
	double LastCarveSoundTime = -100.0;
	/** Picks this frame's footing and gives it to the character movement (level 1 without skates: untouched). */
	void UpdateFooting(float DeltaSeconds);
	/** Spray behind slides, rolls and skids; the skates' carve. */
	void UpdateSnowSpray(float DeltaSeconds);
	/** On the skates at speed: push (his run stride), then glide side-on (his stance, held), and again. */
	void UpdateSkateGlide(float DeltaSeconds);
	float SkateGlideClock = 0.f;
	/** A ground move's speed multiplier at T (0..1), from the footing (1 on level 1). */
	float GetGroundMoveScale(float T, float StartSpeed, float EndSpeed) const;
	/** A ground move's length multiplier for one starting now (fixed for the move). */
	float GetGroundMoveTimeScale() const;
	/** Landing on snow or ice: a spray and (for the hard landing) a skid along his momentum. */
	void OnSnowLanding(float FallSpeed, const FVector& LandVelocity);
	/** Snow (or ice chips) thrown up at Where, along Direction, Strength 0..1.5. */
	void SnowSpray(const FVector& Where, const FVector& Direction, float Strength);
	/** Footsteps: whether each foot (left, right) is lifted, so a step sounds when it comes down. */
	bool bFootLifted[2] = { false, false };
	void UpdateFootsteps();

	// ---- Feel (DodgeCharacterFeel.cpp): the hit reaction's blow, cloth and breath foley, the music ----
	/** The blow on the visible body (FDodgeHitReaction): Contact and Direction in world space, Strength 1 = a hit. */
	void ReactToBlow(const FVector& Contact, const FVector& Direction, float Strength);
	/** The hit's contact point: the one set this frame by SetHitContact, else a guess from the weapon's direction. */
	FVector TakeHitContact(const FVector& ProjectileVelocity);
	FVector PendingHitContact = FVector::ZeroVector;
	uint64 PendingHitContactFrame = MAX_uint64;
	/** A move began: a swish of clothes sized to it, sometimes a breath of effort, and he tires a little. */
	void OnMoveStarted(EDodgeMove Move);
	/** For things that are not moves (the plain jump, kick-back's quick kick): Weight 0 (a flick) to 1 (a combo). */
	void PlayMoveFoley(float Weight, float EffortChance);
	/** Each frame: the second swish at the move's peak, and breathing that builds as he tires and fades as he rests. */
	void UpdateFoley(float DeltaSeconds);
	/** A hard landing: a sharp breath out. */
	void OnLandFoley(float FallSpeed);
	/** Plays a voice sound (effort, breath, grunt) unless another started less than MinGap seconds ago. */
	bool PlayVoice(EDodgeSound Sound, float Volume, float Pitch, float MinGap);
	float MoveFoleyWeight = 0.f;
	bool bMovePeakFoleyDone = true;
	float LastFoleyVerticalSpeed = 0.f;
	/** 0 fresh, about 1 after four or five big moves in a row; breathing is heard above BreathStart. */
	float Exertion = 0.f;
	float BreathRemaining = 0.f;
	float StillSeconds = 0.f;
	double LastVoiceTime = -100.0;
	double LastEffortTime = -100.0;
	/** Starts the score (ADodgeMusic) once, unless this is a lab run. */
	void StartMusic();

	// ---- Animation lab (-DodgeAnimLab, see DodgeCharacterLab.cpp): every move scripted, with dense screenshots ----
	void UpdateAnimLab(float RealDeltaSeconds);
	TSharedPtr<struct FDodgeAnimLab> AnimLab;

	// Victory camera (DodgeCharacterVictory.cpp).
	bool bVictoryCamera = false;
	float VictoryCamAge = 0.f;
	float VictoryFromPitch = 0.f;
	float VictoryFromYaw = 0.f;
	float VictoryFromArm = 0.f;
	float VictoryToYaw = 0.f;

	// ---- Heroes (DodgeCharacterHero.cpp) ----
	EDodgeHero Hero = EDodgeHero::James;
	bool bHeroApplied = false;
	bool bHeroStandIn = false;
	UPROPERTY(Transient)
	TObjectPtr<UIKRetargeter> HeroRetargeter;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> HeroTint;
	/** Kaede's katana and its saya (/Game/Dodge/HeroProps), made when she is first played; hidden for the others. */
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Katana;
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Saya;
	bool bKatanaInHand = false;
	void UpdateProps();
	void SetKatanaInHand(bool bInHand);
	/** Each frame: the session's pick (re)applied when it changed, the select screen's turn, the arts, the rewind trail. */
	void TickHero(float DeltaSeconds);
	bool bPreviewTurn = false;
	/** Eased 0..1: the title camera's move in to the hero on the select page. */
	float PreviewCamBlend = 0.f;
	float PreviewBaseYaw = 0.f;

	// The acrobatics added on 25 Dec 2026 (Mixamo, on the mannequin): variants of the moves, and James's kicks.
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> CorkscrewEvadeAnimation;
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> RunFlipAnimation;
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> FrontFlipKickAnimation;
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> StandBackflipAnimation;
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> BackslideAnimation;
	/** Kick-back's kicks after the crescent, in turn: martelo, chapa, queshada. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAnimSequenceBase>> KickAnimations;
	/** Kaede's sword: the hand to the hilt (the stance), the draw, the cut out (iaido), the cut in (her kick-back). */
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> KaedeDrawAnimation;
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> KaedeSheatheAnimation;
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> KaedeCutOutAnimation;
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> KaedeCutInAnimation;
	void LoadHeroClips();
	/** Every other time, for James and Tsuki, a move plays its new variant instead (Slot: which move). */
	bool PickVariant(int32 Slot, UAnimSequenceBase* Clip);
	uint32 VariantToggles = 0;
	int32 KickTurn = 0;
	const TCHAR* MoveVariantName = nullptr;
	/** A window of the move's clip to play instead of all of it (clip seconds; Start < 0: the whole clip). */
	float MoveClipStart = -1.f;
	float MoveClipEnd = -1.f;
	/** Kick-back's quick kick plays only its kick (a window of a longer clip): it is stopped when the kick is done. */
	bool bKickClipWindowed = false;
	/** Airborne clips that are not in the hand-made table: their take-off and touchdown measured from the feet. */
	static bool GetMeasuredFlight(const UAnimSequenceBase* Clip, float& OutTakeOff, float& OutTouchDown);
	/** A longer take's kick (the highest foot up), and its low part (the hips down: a slide), in clip seconds. */
	static bool GetMeasuredKick(const UAnimSequenceBase* Clip, float& OutStart, float& OutEnd);
	static bool GetMeasuredLow(const UAnimSequenceBase* Clip, float& OutStart, float& OutEnd);
	/** Kick-back for Kaede and Tsuki (James keeps his kicks in UseKickBack). */
	void UseHeroKickBack(const FVector& WeaponLocation);

	// Kaede's iaido.
	enum class EIaido : uint8 { Ready, Cut, Sheathe };
	EIaido IaidoPhase = EIaido::Ready;
	float IaidoPhaseTime = 0.f;
	uint64 HeroArtHeldFrame = 0;
	uint64 HeroSteerFrame = 0;
	FVector HeroSteer = FVector::ZeroVector;
	float KaedeFlipCooldownRemaining = 0.f;
	/** The blades this draw has cut and how many were perfect (scored together at the end of the edge). */
	int32 IaidoBlades = 0;
	int32 IaidoPerfectBlades = 0;
	FVector IaidoCutAt = FVector::ZeroVector;
	bool bIaidoScored = false;
	void UpdateIaido(float DeltaSeconds);
	/** Cuts every blade in the arc now; TimeSinceRelease says how late it is for the perfect draw. */
	void IaidoSweep(float TimeSinceRelease);
	/** Kaede's air flips, flicks and leaping somersaults share a cooldown. True if she may flip now (and starts it). */
	bool UseKaedeFlip();

	// Tsuki's rewind step.
	struct FRewindSample
	{
		double Time = 0.0;
		FVector Feet = FVector::ZeroVector;
		float Yaw = 0.f;
	};
	TArray<FRewindSample> RewindTrail;
	double LastRewindTime = -100.0;
	float RewindCooldownRemaining = 0.f;
	/** The oldest sample at most RewindSeconds old, from Trail at Now: its index, or INDEX_NONE. Pure, for the self-test. */
	static int32 PickRewindSample(const TArray<FRewindSample>& Trail, double Now);

	int32 Lives = 3;
	bool bDead = false;
	bool bGodMode = false;
	float InvulnerableRemaining = 0.f;
	/** Weapons through his Super Speed afterimage (GetOutrunCount). */
	int32 OutrunCount = 0;
	double LastHitRealTime = -100.0;
};
