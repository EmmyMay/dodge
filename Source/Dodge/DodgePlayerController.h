#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "DodgePlayerController.generated.h"

class ADodgeCharacter;
enum class EDodgeCombo : uint8;

/**
 * Reads the keyboard and gamepad each frame and drives the player.
 *
 *   Keyboard                       PS5 / other gamepads
 *   WASD / arrows      move        left stick / D-pad
 *   Space              jump; again in the air to flip (no direction: backflip)   Cross
 *   F                  corkscrew   Triangle
 *   E                  cartwheel   R1
 *   Q / left mouse     dive roll   Circle
 *   C / Ctrl, or double-tap a direction   slide   Square, or flick the stick twice
 *   hold Shift / right mouse       Focus (slow time)   hold R2
 *   hold Left Alt / V  stand: the feet planted, the stick dodges instead (see below)   hold L2
 *
 *   Combos: press two together, or hold one and tap the other. Either order works; the first button's own move
 *   is cut short. Pressed a moment too early (mid-move, just before landing), the combo waits and fires when it can.
 *   Space + Q          hurricane kick         Cross + Circle
 *   Space + C          crescent kick          Cross + Square
 *   Q + C              butterfly kicks        Circle + Square
 *   F + Q              backflip kick          Triangle + Circle
 *   Z + E              jump back              L1 + R1
 *   C + F              backflip uppercut      Square + Triangle
 *   Space + F          bicycle kick           Cross + Triangle
 *   Q + E              spinning back kick     Circle + R1
 *   X (+ direction)    slip (behind: sway back)   L3 (+ left stick)
 *   T                  taunt (SHOWBOAT)       R3
 *   G                  Thunder Clap (a stored power-up)   touchpad
 *
 *   Standing dodges, while the stand button is held (ADodgeCharacter::TryStandDodge):
 *   flick left / right     sway (a boxer's slip)       hold it: moonwalk glide that way, 0.6 to 1.2 m
 *   push back              Matrix lean back            push ahead: bob and weave
 *   Space                  tuck hop on the spot        Cross
 *   press with no push     the dodge that fits the blade coming (hop, lean, duck, sway, low weave, glide)
 *   Enter              start / restart   Options or touchpad
 *   Esc / P            pause             Options (touchpad on the title: back to the menu)
 *   Menus: arrows / WASD, Enter / Space, Esc      D-pad / left stick, Cross, Circle
 *
 * On a gamepad it also rumbles and sets the light bar from the lives left.
 *
 * Also owns Focus: hold it and the world slows down while the player keeps full speed.
 */
UCLASS()
class DODGE_API ADodgePlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	ADodgePlayerController();

	virtual void PlayerTick(float DeltaTime) override;

	// ---- Pause and menus (Options / Esc / P pause; the HUD draws the menus) ----
	/** Freezes the game and opens the pause menu. Focus is let go so time comes back to normal on resume. */
	void PauseGame();
	/** Unfreezes the game and puts time dilation back the way Focus, hit-stop and the dodge moment want it. */
	void ResumeGame();
	void RestartFromMenu();
	/** Restarts the level onto the title screen. */
	void QuitToTitle();
	void QuitGame();

	bool IsFocusing() const { return bFocusing; }
	/** 0 (empty) to 1 (full). */
	float GetFocusMeter() const { return FocusMeter; }
	void AddFocus(float Amount) { FocusMeter = FMath::Clamp(FocusMeter + Amount, 0.f, 1.f); }
	/** Focus surge power-up: for RealSeconds, Focus uses none of the meter. */
	void GiveFreeFocus(float RealSeconds) { FreeFocusRemaining = FMath::Max(FreeFocusRemaining, RealSeconds); FocusMeter = 1.f; }
	float GetFreeFocusRemaining() const { return FreeFocusRemaining; }
	/** Practice's UNLIMITED FOCUS is on: the meter never drains. */
	bool IsFocusUnlimited() const;

	/** Freezes the whole game for a moment (real seconds), so a hit lands with weight. */
	void TriggerHitStop(float RealSeconds) { HitStopRemaining = FMath::Max(HitStopRemaining, RealSeconds); }

	/**
	 * The dodge moment: a weapon is about to pass close while the player is mid-move, so everything (the player too)
	 * drops into slow motion for a moment and the camera pushes in, then eases back. At most once every
	 * DodgeCamCooldown seconds unless bForce.
	 */
	void TriggerDodgeCam(bool bForce = false);
	/** 0 normally, rising to 1 at the height of a dodge moment: how far the camera pushes in. */
	float GetDodgeCamBlend() const;

	/** Shakes the gamepad, fading out over RealSeconds. A stronger rumble replaces a weaker one. */
	void Rumble(float Intensity, float RealSeconds);

	/** True once the player last pressed something on a gamepad rather than the keyboard or mouse. */
	bool IsUsingGamepad() const { return bUsingGamepad; }

	virtual bool InputKey(const FInputKeyEventArgs& Params) override;

	// ---- Victory: the level-clear celebration (see ADodgeVictory) ----
	/**
	 * The moment the last wave ends: everything drops to TimeScale at once and holds there, then eases back to full
	 * speed over the last 45% of RealSeconds. Sound is muffled through the slow part, like a dodge moment.
	 */
	void StartVictorySlowMotion(float RealSeconds, float TimeScale);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** How fast the world runs during Focus (0.3 = 30% speed). */
	UPROPERTY(EditAnywhere, Category = "Dodge|Focus")
	float FocusTimeScale = 0.3f;

	/** How slow the world goes at the height of a dodge moment. */
	UPROPERTY(EditAnywhere, Category = "Dodge|Dodge moment")
	float DodgeCamTimeScale = 0.16f;

	/** How long a dodge moment lasts, in real seconds. */
	UPROPERTY(EditAnywhere, Category = "Dodge|Dodge moment")
	float DodgeCamSeconds = 0.9f;

	/** While a dodge moment runs, sound is muffled to this low-pass cutoff (Hz) and slowed to this pitch. */
	UPROPERTY(EditAnywhere, Category = "Dodge|Dodge moment")
	float DodgeCamLowPassHz = 1000.f;

	UPROPERTY(EditAnywhere, Category = "Dodge|Dodge moment")
	float DodgeCamPitch = 0.78f;

	/** The shortest time between two dodge moments, in real seconds, so they stay special. */
	UPROPERTY(EditAnywhere, Category = "Dodge|Dodge moment")
	float DodgeCamCooldown = 1.6f;

	/** Meter used per real second of Focus. 0.45 gives about 2.2 seconds from full. */
	UPROPERTY(EditAnywhere, Category = "Dodge|Focus")
	float FocusDrainPerSecond = 0.45f;

	/** Meter regained per real second when not focusing. */
	UPROPERTY(EditAnywhere, Category = "Dodge|Focus")
	float FocusRegenPerSecond = 0.15f;

	/** The meter must be at least this full to start Focus. */
	UPROPERTY(EditAnywhere, Category = "Dodge|Focus")
	float FocusMinimumToStart = 0.2f;

	/** Two presses of the same direction key within this many seconds start a slide. */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float DoubleTapSeconds = 0.28f;

	/** Two buttons pressed within this many real seconds of each other count as pressed together: a combo. */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float ComboSeconds = 0.2f;

	/**
	 * A button still held down pairs with a second one pressed up to this many real seconds after it. Kept under
	 * the 0.4 s in which ADodgeCharacter::TryCombo may still cut the first button's move short.
	 */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float HoldComboSeconds = 0.35f;

	/** A combo the character can't start yet (mid-move, landing, cooldown) is retried each frame for this long. */
	UPROPERTY(EditAnywhere, Category = "Dodge|Moves")
	float ComboBufferSeconds = 0.2f;

private:
	void HandleMovement(ADodgeCharacter* Dodger);
	/** A direction in screen terms (X up the screen, Y right) as a world direction, turned by the camera's yaw. */
	static FVector ToWorld(const ADodgeCharacter* Dodger, const FVector& ScreenDirection);
	void HandleMoves(ADodgeCharacter* Dodger);
	/** Stand mode (L2 / Left Alt / V held, on the floor): the stick's pushes become standing dodges instead of walking. */
	void HandleStandInput(ADodgeCharacter* Dodger);
	bool IsStandHeld() const;
	void HandleFocus(bool bWantsFocus, float RealDeltaSeconds);
	/** A direction key was pressed; the second press of the same one in quick succession slides. */
	void RegisterDirectionTap(ADodgeCharacter* Dodger, const FVector& KeyDirection, double RealNow);
	void SetFocusActive(bool bActive, bool bPlaySound = true);
	/** Sets the world's and the player's time speed from Focus and hit-stop. */
	void ApplyTimeDilation();
	/** Counts the rumble down in real time, so Focus and hit-stop don't stretch it. */
	void UpdateRumble(float RealDeltaSeconds);
	void LogFrameRate(float RealDeltaSeconds);
	/** Light bar colour: blue, amber, red by lives left; violet in Focus. */
	void UpdateLightBar(const ADodgeCharacter* Dodger, bool bGameOver);
	/** Scripted run of every move, with screenshots, for -DodgeShowcase. */
	void RunShowcase(ADodgeCharacter* Dodger, float RealDeltaSeconds);
	/** The scripted run of the menus and HUD states (-DodgeShowcase -DodgeUI). Returns true if it handled this step. */
	bool RunShowcaseUIAction(int32 Action, ADodgeCharacter* Dodger);

	/** Reads this frame's menu buttons (with held-direction repeat) and hands them to the HUD. */
	void HandleMenuInput(float RealDeltaSeconds);
	/** True if any of the pause buttons was pressed this frame. */
	bool WasPausePressed() const;
	/** Held time of up, down, left, right, for repeat while held. */
	float NavHeldSeconds[4] = { 0.f, 0.f, 0.f, 0.f };
	float NavRepeatAt[4] = { 0.f, 0.f, 0.f, 0.f };

	bool IsDown(const FKey& Key) const { return IsInputKeyDown(Key); }
	bool WasPressed(const FKey& Key) const { return WasInputKeyJustPressed(Key); }

	float FocusMeter = 1.f;
	float FreeFocusRemaining = 0.f;
	/** The buttons that make combos, and when each was last pressed (real time; -100 once spent on a combo). */
	enum EComboButton { Cross, Circle, Square, Triangle, L1, R1, ButtonCount };
	double ButtonPressRealTime[ButtonCount] = { -100.0, -100.0, -100.0, -100.0, -100.0, -100.0 };
	/** Whether any key or pad button for Button was pressed this frame (bJustPressed) or is held down. */
	bool IsComboButton(EComboButton Button, bool bJustPressed) const;
	/** Looks for two combo buttons pressed together and does that combo. True if one was done this frame. */
	bool HandleCombos(ADodgeCharacter* Dodger, const bool (&Pressed)[ButtonCount]);
	/** A combo asked for but refused by the character, retried until PendingComboUntil (real time). */
	bool bComboPending = false;
	EDodgeCombo PendingCombo = static_cast<EDodgeCombo>(0);
	double PendingComboUntil = 0.0;
	bool bFocusing = false;
	float HitStopRemaining = 0.f;
	float DodgeCamRemaining = 0.f;

	/** The muffled, slowed sound of a dodge moment, pushed while one runs and popped after (and while paused). */
	UPROPERTY(Transient)
	TObjectPtr<class USoundMix> BulletTimeMix;
	bool bBulletTimeMixPushed = false;
	void UpdateBulletTimeAudio(bool bPaused);
	double LastDodgeCamRealTime = -100.0;
	/** 0 to 1 through the current dodge moment. */
	float GetDodgeCamPhase() const { return DodgeCamRemaining > 0.f ? 1.f - DodgeCamRemaining / DodgeCamSeconds : 1.f; }
	float AppliedWorldScale = 1.f;
	/** The player's time scale last set (Focus's catch-up times Super Speed's). */
	float AppliedPawnScale = 1.f;
	/** The victory's slow motion: real seconds left, its length and how slow it goes. */
	float VictorySlowRemaining = 0.f;
	float VictorySlowSeconds = 1.f;
	float VictorySlowScale = 1.f;
	/** After the meter runs dry, Focus must be released before it can start again. */
	bool bFocusNeedsRelease = false;

	/** The direction the player is pushing, in world space; zero if none. */
	FVector InputDirection = FVector::ZeroVector;

	int32 FrameRateFrames = 0;
	float FrameRateSeconds = 0.f;
	bool bUsingGamepad = false;

	// ---- Mouse ----
	/**
	 * The pointer shows on menus (title, pause, settings, results...) once the mouse is used, and hides again when a
	 * pad button is pressed; in play it is always hidden. It is never locked to the window or held there, so Cmd+Tab
	 * and the Dock work as usual (see BeginPlay).
	 */
	void UpdateMouse(const class ADodgeHUD* Menus, bool bScripted);
	FVector2D LastMousePos = FVector2D(-1.f, -1.f);
	bool bMouseMoved = false;
	bool bMouseActive = true;
	/** The stick went back to the middle since the last flick, so the next push counts as a new tap. */
	bool bStickCentred = true;
	/** The right stick has come back to the middle since its last flick. */
	bool bRightStickCentred = true;
	/** Stand mode this frame (the button held, on the floor), and its push: back in the middle since the last one, which
	 *  way it went, and whether it went to the side (a sway that, held, becomes a glide). */
	bool bStandActive = false;
	bool bStandPushCentred = true;
	bool bStandPushSideways = false;
	FVector StandPushDirection = FVector::ZeroVector;

	float RumbleRemaining = 0.f;
	float RumbleDuration = 0.f;
	float RumbleIntensity = 0.f;
	FDynamicForceFeedbackHandle RumbleHandle = 0;
	FColor LightBarColor = FColor::Transparent;

	double LastTapRealTime = -100.0;
	FVector LastTapDirection = FVector::ZeroVector;

	float ShowcaseClock = 0.f;
	/** Showcase: run toward the middle of the arena until this time (for footsteps). */
	float ShowcaseRunUntil = -1.f;
	/** Showcase (-DodgeHeroes): Kaede holds her stance and draws on the nearest blade until this time. */
	float ShowcaseIaidoUntil = -1.f;
	/** When the showcase's draw was let go (screenshots follow it), and how many have been taken. */
	float ShowcaseCutAt = -1.f;
	int32 ShowcaseCutShots = 0;
	int32 ShowcaseStep = 0;
};
