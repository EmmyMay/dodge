#include "DodgePlayerController.h"

#include "DodgeAutopilot.h"
#include "DodgeCharacter.h"
#include "DodgeGameMode.h"
#include "DodgeHUD.h"
#include "DodgeHero.h"
#include "DodgeProjectile.h"
#include "EngineUtils.h"
#include "DodgeSettings.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PawnMovementComponent.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Engine/Engine.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "UnrealClient.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Sound/SoundMix.h"
#include "Sound/AudioSettings.h"

ADodgePlayerController::ADodgePlayerController()
{
	// Keep ticking while paused, so the pause menu can be driven and closed.
	bShouldPerformFullTickWhenPaused = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
}

void ADodgePlayerController::BeginPlay()
{
	Super::BeginPlay();

	// No cursor in play (the left and right buttons are game buttons); the menus show one (UpdateMouse). The mouse is
	// only held by the window while a button is down, and never locked to it, so it can always leave (Cmd+Tab, the Dock).
	bShowMouseCursor = false;
	if (UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr)
	{
		Viewport->SetMouseCaptureMode(EMouseCaptureMode::CaptureDuringMouseDown);
		Viewport->SetMouseLockMode(EMouseLockMode::DoNotLock);
		Viewport->SetHideCursorDuringCapture(false);
	}
	// Without the capture at launch, make sure the keys still go to the game.
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}

	// -DodgeShowPad starts with the PS5 button names on screen, for screenshots.
	bUsingGamepad = FParse::Param(FCommandLine::Get(), TEXT("DodgeShowPad"));
}

bool ADodgePlayerController::InputKey(const FInputKeyEventArgs& Params)
{
	// Switch the on-screen button names to whatever the player last touched. Small stick drift
	// and mouse movement don't count.
	if (Params.Key.IsGamepadKey())
	{
		if (!Params.Key.IsAnalog() || FMath::Abs(Params.AmountDepressed) > 0.4f)
		{
			bUsingGamepad = true;
			bMouseActive = false; // Playing the menus with the pad: put the pointer away.
		}
	}
	else if (!Params.Key.IsAnalog() && Params.Event == IE_Pressed)
	{
		bUsingGamepad = false;
	}
	return Super::InputKey(Params);
}

void ADodgePlayerController::LogFrameRate(float RealDeltaSeconds)
{
	// Every few seconds, write the frame rate and the size the game draws at to the log, to check smoothness.
	FrameRateFrames += 1;
	FrameRateSeconds += RealDeltaSeconds;
	if (FrameRateSeconds < 5.f)
	{
		return;
	}
	FIntPoint Size(0, 0);
	if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport)
	{
		Size = GEngine->GameViewport->Viewport->GetSizeXY();
	}
	const IConsoleVariable* HighDPI = IConsoleManager::Get().FindConsoleVariable(TEXT("EnableHighDPIAwareness"));
	UE_LOG(LogTemp, Display, TEXT("Dodge fps: %.0f at %dx%d (Retina %d, scale %.1f)"), FrameRateFrames / FrameRateSeconds, Size.X, Size.Y,
		HighDPI ? HighDPI->GetInt() : -1, FPlatformApplicationMisc::GetDPIScaleFactorAtPoint(0.f, 0.f));
	FrameRateFrames = 0;
	FrameRateSeconds = 0.f;
}

void ADodgePlayerController::Rumble(float Intensity, float RealSeconds)
{
	// Settings: vibration can be turned off.
	if (!UDodgeSettingsSubsystem::IsVibrationEnabled(this))
	{
		return;
	}
	// Keep the stronger of the current and the new rumble.
	const float Current = RumbleDuration > 0.f ? RumbleIntensity * (RumbleRemaining / RumbleDuration) : 0.f;
	if (Intensity < Current || RealSeconds <= 0.f)
	{
		return;
	}
	RumbleIntensity = FMath::Clamp(Intensity, 0.f, 1.f);
	RumbleDuration = RealSeconds;
	RumbleRemaining = RealSeconds;
}

void ADodgePlayerController::UpdateRumble(float RealDeltaSeconds)
{
	if (RumbleRemaining <= 0.f)
	{
		return;
	}
	RumbleRemaining -= RealDeltaSeconds;
	if (RumbleRemaining <= 0.f)
	{
		PlayDynamicForceFeedback(0.f, 0.f, true, true, true, true, EDynamicForceFeedbackAction::Stop, RumbleHandle);
		RumbleHandle = 0;
		RumbleRemaining = 0.f;
		RumbleDuration = 0.f;
		return;
	}
	// Restart a short effect every frame at the faded strength. The engine counts its length in
	// slowed game time, so it is kept long and stopped by hand above.
	const float Strength = RumbleIntensity * (RumbleRemaining / RumbleDuration);
	RumbleHandle = PlayDynamicForceFeedback(Strength, 1.f, true, true, true, true, EDynamicForceFeedbackAction::Start, RumbleHandle);
}

void ADodgePlayerController::UpdateLightBar(const ADodgeCharacter* Dodger, bool bGameOver)
{
	FColor Wanted(0, 150, 255);
	if (bGameOver || !Dodger || Dodger->IsDead())
	{
		Wanted = FColor(60, 0, 0);
	}
	else if (bFocusing)
	{
		Wanted = FColor(150, 60, 255);
	}
	else if (Dodger->GetLives() == 2)
	{
		Wanted = FColor(255, 120, 0);
	}
	else if (Dodger->GetLives() <= 1)
	{
		Wanted = FColor(255, 0, 0);
	}
	if (Wanted != LightBarColor)
	{
		LightBarColor = Wanted;
		SetControllerLightColor(Wanted);
	}
}

void ADodgePlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (RumbleHandle)
	{
		PlayDynamicForceFeedback(0.f, 0.f, true, true, true, true, EDynamicForceFeedbackAction::Stop, RumbleHandle);
		RumbleHandle = 0;
	}
	SetFocusActive(false, false);
	HitStopRemaining = 0.f;
	DodgeCamRemaining = 0.f;
	ApplyTimeDilation();
	UpdateBulletTimeAudio(true);
	Super::EndPlay(EndPlayReason);
}

void ADodgePlayerController::PlayerTick(float DeltaTime)
{
	// The base class reads this frame's input first.
	Super::PlayerTick(DeltaTime);

	// Real time, not slowed by Focus, so the meter drains at the same rate either way.
	const float RealDelta = static_cast<float>(FApp::GetDeltaTime());

	ADodgeCharacter* Dodger = Cast<ADodgeCharacter>(GetPawn());
	ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	ADodgeHUD* Menus = Cast<ADodgeHUD>(GetHUD());
	UpdateMouse(Menus, (GameMode && GameMode->IsShowcase()) || DodgeAutopilot::IsEnabled());

	// Paused: only the menu runs (and the showcase script, which takes its own screenshots of it).
	const bool bPaused = UGameplayStatics::IsGamePaused(this);
	UpdateBulletTimeAudio(bPaused);
	if (bPaused)
	{
		if (GameMode && GameMode->IsShowcase())
		{
			RunShowcase(Dodger, RealDelta);
		}
		else
		{
			HandleMenuInput(RealDelta);
		}
		return;
	}

	LogFrameRate(RealDelta);
	UpdateRumble(RealDelta);
	UpdateLightBar(Dodger, GameMode && GameMode->IsGameOver());

	if (HitStopRemaining > 0.f)
	{
		HitStopRemaining -= RealDelta;
		ApplyTimeDilation();
	}
	if (DodgeCamRemaining > 0.f)
	{
		DodgeCamRemaining = FMath::Max(DodgeCamRemaining - RealDelta, 0.f);
		ApplyTimeDilation();
	}
	if (VictorySlowRemaining > 0.f)
	{
		VictorySlowRemaining = FMath::Max(VictorySlowRemaining - RealDelta, 0.f);
		ApplyTimeDilation();
	}
	// Super Speed eases James's own time in and out (this returns at once while nothing has changed).
	ApplyTimeDilation();

	if (GameMode && GameMode->IsShowcase())
	{
		RunShowcase(Dodger, RealDelta);
		return;
	}

	// ---- Trailer autopilot (-DodgeAutopilot only, see DodgeAutopilot.cpp): it plays the round instead of the input,
	// records the frames and logs the sounds. Without the flag IsEnabled() is false and nothing here runs. ----
	if (DodgeAutopilot::IsEnabled())
	{
		// HandleFocus is skipped here, so a Focus Surge's free time would never run out: count it down.
		FreeFocusRemaining = FMath::Max(0.f, FreeFocusRemaining - RealDelta);
		DodgeAutopilot::Tick(this, Dodger, RealDelta);
		return;
	}
	// ---- end trailer autopilot ----

	if (GameMode && GameMode->IsGameOver())
	{
		SetFocusActive(false);
		// The level-clear celebration: any button cuts to the results (once it has run a moment).
		if (GameMode->IsVictoryPlaying())
		{
			if (WasPressed(EKeys::Enter) || WasPressed(EKeys::SpaceBar) || WasPressed(EKeys::R) || WasPressed(EKeys::Escape)
				|| WasPressed(EKeys::Gamepad_FaceButton_Bottom) || WasPressed(EKeys::Gamepad_FaceButton_Right)
				|| WasPressed(EKeys::Gamepad_Special_Right) || WasPressed(EKeys::Gamepad_Special_Left) || WasPressed(EKeys::LeftMouseButton))
			{
				GameMode->SkipVictory();
			}
			return;
		}
		// The results screen is up: its menu has retry (Options, R) and the rest.
		if (Menus && Menus->IsMenuOpen())
		{
			HandleMenuInput(RealDelta);
			return;
		}
		const bool bRestartPressed = WasPressed(EKeys::R) || WasPressed(EKeys::Enter)
			|| WasPressed(EKeys::Gamepad_Special_Right) || WasPressed(EKeys::Gamepad_Special_Left);
		if (bRestartPressed && GameMode->GetSecondsSinceGameOver() > 0.75f)
		{
			RestartLevel();
		}
		return;
	}

	if (!Dodger || Dodger->IsDead())
	{
		SetFocusActive(false);
		return;
	}

	if (GameMode && GameMode->IsWaitingToStart())
	{
		// The title menu is up: it has the input, the player stands still.
		if (Menus && Menus->IsMenuOpen())
		{
			SetFocusActive(false);
			HandleMenuInput(RealDelta);
			return;
		}
		// Practice (menu put away): move and try the moves freely; Enter or Options starts the round, Esc or the
		// touchpad goes back to the menu.
		if (WasPressed(EKeys::Enter) || WasPressed(EKeys::Gamepad_Special_Right))
		{
			GameMode->BeginRound();
			return;
		}
		if (Menus && (WasPressed(EKeys::Escape) || WasPressed(EKeys::P) || WasPressed(EKeys::Gamepad_Special_Left)))
		{
			SetFocusActive(false);
			Menus->ReturnToTitleMenu();
			return;
		}
	}
	else if (WasPausePressed())
	{
		PauseGame();
		return;
	}
	else if (GameMode && (WasPressed(EKeys::Gamepad_Special_Left) || WasPressed(EKeys::G)))
	{
		// Thunder Clap: the touchpad (G on the keyboard) spends a stored charge. Without one it does nothing, except in
		// practice, where the touchpad with no charge stored turns the throwing on or off (B on the keyboard).
		if (GameMode->IsPractice() && WasPressed(EKeys::Gamepad_Special_Left) && GameMode->GetThunderCharges() <= 0)
		{
			GameMode->TogglePracticeThrowing();
		}
		else
		{
			GameMode->UseThunderClap();
		}
	}
	if (GameMode && GameMode->IsPractice() && WasPressed(EKeys::B))
	{
		GameMode->TogglePracticeThrowing();
	}

	// Holding L2 (Left Alt or V) on the floor: stand mode, the feet planted and the stick picking standing dodges.
	bStandActive = IsStandHeld() && !Dodger->GetCharacterMovement()->IsFalling();
	if (bStandActive)
	{
		Dodger->HoldStandMode();
	}
	HandleMovement(Dodger);
	HandleMoves(Dodger);

	// Focus is on R2 alone since 23 Dec 2026 (L2 is the stand button).
	const bool bWantsFocus = IsDown(EKeys::LeftShift) || IsDown(EKeys::RightShift) || IsDown(EKeys::RightMouseButton)
		|| IsDown(EKeys::Gamepad_RightTrigger);
	HandleFocus(bWantsFocus, RealDelta);
}

bool ADodgePlayerController::WasPausePressed() const
{
	// The touchpad pauses no more in a round (23 Dec 2026): it is the Thunder Clap button. Options still pauses.
	return WasPressed(EKeys::Escape) || WasPressed(EKeys::P) || WasPressed(EKeys::Gamepad_Special_Right);
}

void ADodgePlayerController::PauseGame()
{
	ADodgeHUD* Menus = Cast<ADodgeHUD>(GetHUD());
	if (!Menus || UGameplayStatics::IsGamePaused(this))
	{
		return;
	}
	// Let go of Focus and the rumble; hit-stop and the dodge moment keep their time left and finish after.
	SetFocusActive(false, false);
	if (RumbleHandle)
	{
		PlayDynamicForceFeedback(0.f, 0.f, true, true, true, true, EDynamicForceFeedbackAction::Stop, RumbleHandle);
		RumbleHandle = 0;
	}
	RumbleRemaining = 0.f;
	RumbleDuration = 0.f;
	UGameplayStatics::SetGamePaused(this, true);
	Menus->CloseAllScreens();
	// Practice has its own menu: its options, power-ups on demand, the drills.
	const ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	Menus->OpenScreen(GameMode && GameMode->IsPractice() ? EDodgeScreen::PracticePause : EDodgeScreen::Pause);
	ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::FocusIn, 0.4f, 0.8f);
}

void ADodgePlayerController::ResumeGame()
{
	if (ADodgeHUD* Menus = Cast<ADodgeHUD>(GetHUD()))
	{
		Menus->CloseAllScreens();
	}
	if (!UGameplayStatics::IsGamePaused(this))
	{
		return;
	}
	UGameplayStatics::SetGamePaused(this, false);
	// A Focus button still held from the menu must be let go before Focus starts again.
	bFocusNeedsRelease = true;
	// Put the world's and the player's speed back exactly (Focus is off now; hit-stop or a dodge moment may still run).
	AppliedWorldScale = -1.f;
	ApplyTimeDilation();
	ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::FocusOut, 0.4f, 0.9f);
}

void ADodgePlayerController::RestartFromMenu()
{
	UGameplayStatics::SetGamePaused(this, false);
	SetFocusActive(false, false);
	RestartLevel();
}

void ADodgePlayerController::QuitToTitle()
{
	ADodgeGameMode::RequestTitleScreen();
	RestartFromMenu();
}

void ADodgePlayerController::QuitGame()
{
	ConsoleCommand(TEXT("quit"));
}

void ADodgePlayerController::UpdateMouse(const ADodgeHUD* Menus, bool bScripted)
{
	float MouseX = 0.f, MouseY = 0.f;
	const bool bHasPos = GetMousePosition(MouseX, MouseY);
	const FVector2D Pos(MouseX, MouseY);
	bMouseMoved = bHasPos && LastMousePos.X >= 0.f && FVector2D::DistSquared(Pos, LastMousePos) > 9.f;
	if (bHasPos)
	{
		LastMousePos = Pos;
	}
	if (bMouseMoved || WasPressed(EKeys::LeftMouseButton) || WasPressed(EKeys::RightMouseButton))
	{
		bMouseActive = true;
	}
	const bool bWantCursor = !bScripted && bMouseActive && Menus && Menus->IsMenuOpen();
	if (bWantCursor != bShowMouseCursor)
	{
		bShowMouseCursor = bWantCursor;
		if (FSlateApplication::IsInitialized())
		{
			FSlateApplication::Get().QueryCursor(); // Show or hide it now, not on the next mouse move.
		}
	}
}

void ADodgePlayerController::HandleMenuInput(float RealDeltaSeconds)
{
	ADodgeHUD* Menus = Cast<ADodgeHUD>(GetHUD());
	if (!Menus || !Menus->IsMenuOpen())
	{
		return;
	}
	const bool bText = Menus->WantsTextInput();
	const float StickX = GetInputAnalogKeyState(EKeys::Gamepad_LeftX);
	const float StickY = GetInputAnalogKeyState(EKeys::Gamepad_LeftY);

	// Up, down, left, right: on the press, then repeating while held.
	const bool Held[4] = {
		IsDown(EKeys::Up) || IsDown(EKeys::Gamepad_DPad_Up) || StickY > 0.55f || (!bText && IsDown(EKeys::W)),
		IsDown(EKeys::Down) || IsDown(EKeys::Gamepad_DPad_Down) || StickY < -0.55f || (!bText && IsDown(EKeys::S)),
		IsDown(EKeys::Left) || IsDown(EKeys::Gamepad_DPad_Left) || StickX < -0.55f || (!bText && IsDown(EKeys::A)),
		IsDown(EKeys::Right) || IsDown(EKeys::Gamepad_DPad_Right) || StickX > 0.55f || (!bText && IsDown(EKeys::D)),
	};
	bool Fire[4] = {};
	for (int32 Dir = 0; Dir < 4; ++Dir)
	{
		if (!Held[Dir])
		{
			NavHeldSeconds[Dir] = 0.f;
			continue;
		}
		if (NavHeldSeconds[Dir] == 0.f)
		{
			Fire[Dir] = true;
			NavRepeatAt[Dir] = 0.4f;
		}
		else if (NavHeldSeconds[Dir] >= NavRepeatAt[Dir])
		{
			Fire[Dir] = true;
			NavRepeatAt[Dir] += 0.09f;
		}
		NavHeldSeconds[Dir] += FMath::Max(RealDeltaSeconds, 0.001f);
	}

	FDodgeMenuInput Input;
	Input.bUp = Fire[0];
	Input.bDown = Fire[1];
	Input.bLeft = Fire[2];
	Input.bRight = Fire[3];
	Input.bConfirm = WasPressed(EKeys::Gamepad_FaceButton_Bottom) || (!bText && (WasPressed(EKeys::Enter) || WasPressed(EKeys::SpaceBar)));
	Input.bBack = WasPressed(EKeys::Escape) || WasPressed(EKeys::Gamepad_FaceButton_Right) || WasPressed(EKeys::RightMouseButton);
	// The scroll wheel moves through the list.
	Input.bUp |= WasPressed(EKeys::MouseScrollUp);
	Input.bDown |= WasPressed(EKeys::MouseScrollDown);
	Input.bStart = WasPressed(EKeys::Gamepad_Special_Right) || WasPressed(EKeys::Gamepad_Special_Left)
		|| (!bText && WasPressed(EKeys::P)) || (bText && WasPressed(EKeys::Enter));
	Input.bAlt1 = WasPressed(EKeys::Gamepad_FaceButton_Top) || WasPressed(EKeys::Tab);
	Input.bAlt2 = WasPressed(EKeys::Gamepad_FaceButton_Left) || WasPressed(EKeys::BackSpace) || WasPressed(EKeys::Delete);
	if (!bText && WasPressed(EKeys::R))
	{
		// R is retry on the results screen and rename on the profile.
		(Menus->GetScreen() == EDodgeScreen::Results ? Input.bStart : Input.bAlt2) = true;
	}
	if (bText)
	{
		static const FKey Letters[] = {
			EKeys::A, EKeys::B, EKeys::C, EKeys::D, EKeys::E, EKeys::F, EKeys::G, EKeys::H, EKeys::I, EKeys::J, EKeys::K, EKeys::L, EKeys::M,
			EKeys::N, EKeys::O, EKeys::P, EKeys::Q, EKeys::R, EKeys::S, EKeys::T, EKeys::U, EKeys::V, EKeys::W, EKeys::X, EKeys::Y, EKeys::Z,
		};
		static const FKey Digits[] = {
			EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine,
		};
		for (int32 Index = 0; Index < 26 && Input.Typed == 0; ++Index)
		{
			if (WasPressed(Letters[Index])) { Input.Typed = TEXT('A') + Index; }
		}
		for (int32 Index = 0; Index < 10 && Input.Typed == 0; ++Index)
		{
			if (WasPressed(Digits[Index])) { Input.Typed = TEXT('0') + Index; }
		}
		if (Input.Typed == 0 && WasPressed(EKeys::SpaceBar)) { Input.Typed = TEXT(' '); }
	}
	const EDodgeScreen ScreenBefore = Menus->GetScreen();
	Menus->HandleMenuInput(Input);

	// The mouse: hover highlights, a left click picks (not on a screen the keys just opened or closed).
	if (LastMousePos.X >= 0.f && Menus->IsMenuOpen() && Menus->GetScreen() == ScreenBefore)
	{
		if (bMouseMoved)
		{
			Menus->HandleMouseMove(LastMousePos);
		}
		if (WasPressed(EKeys::LeftMouseButton))
		{
			Menus->HandleMouseClick(LastMousePos);
		}
	}
}

FVector ADodgePlayerController::ToWorld(const ADodgeCharacter* Dodger, const FVector& ScreenDirection)
{
	const float Yaw = Dodger ? Dodger->GetCameraYaw() : 0.f;
	return FMath::IsNearlyZero(Yaw) ? ScreenDirection : ScreenDirection.RotateAngleAxis(Yaw, FVector::UpVector);
}

void ADodgePlayerController::HandleMovement(ADodgeCharacter* Dodger)
{
	auto Axis = [this](const FKey& Positive, const FKey& Negative)
	{
		return (IsDown(Positive) ? 1.f : 0.f) - (IsDown(Negative) ? 1.f : 0.f);
	};

	// The camera looks along +X, so W/up moves along +X and D/right along +Y.
	const FVector2D Stick(GetInputAnalogKeyState(EKeys::Gamepad_LeftY), GetInputAnalogKeyState(EKeys::Gamepad_LeftX));
	FVector2D Input(
		Axis(EKeys::W, EKeys::S) + Axis(EKeys::Up, EKeys::Down) + Axis(EKeys::Gamepad_DPad_Up, EKeys::Gamepad_DPad_Down) + Stick.X,
		Axis(EKeys::D, EKeys::A) + Axis(EKeys::Right, EKeys::Left) + Axis(EKeys::Gamepad_DPad_Right, EKeys::Gamepad_DPad_Left) + Stick.Y);

	// Flicking the stick out twice the same way is the gamepad's double-tap: it slides (not in stand mode, where a
	// flick is a sway).
	const float StickSize = Stick.Size();
	if (StickSize < 0.3f)
	{
		bStickCentred = true;
	}
	else if (bStandActive)
	{
		bStickCentred = false;
	}
	else if (StickSize > 0.85f && bStickCentred)
	{
		bStickCentred = false;
		RegisterDirectionTap(Dodger, ToWorld(Dodger, FVector(Stick.X / StickSize, Stick.Y / StickSize, 0.f)), FPlatformTime::Seconds());
	}
	if (Input.SizeSquared() > 1.f)
	{
		Input.Normalize();
	}
	// Up on the stick is up on screen, whichever way the camera style looks.
	InputDirection = ToWorld(Dodger, FVector(Input.X, Input.Y, 0.f));

	// Stand mode: the stick dodges instead of walking.
	if (bStandActive)
	{
		HandleStandInput(Dodger);
		return;
	}
	bStandPushCentred = true;

	// Rolls, slides and cartwheels steer themselves. A light move (a slip, a hard landing, the taunt) lets the stick
	// walk him out of it once it is past its committed part.
	if (!Dodger->IsSelfPropelled() || (!InputDirection.IsNearlyZero() && Dodger->SteerOutOfMove(InputDirection)))
	{
		Dodger->AddMovementInput(InputDirection, 1.f);
	}
}

bool ADodgePlayerController::IsStandHeld() const
{
	return IsDown(EKeys::Gamepad_LeftTrigger) || IsDown(EKeys::LeftAlt) || IsDown(EKeys::V);
}

void ADodgePlayerController::HandleStandInput(ADodgeCharacter* Dodger)
{
	// The button pressed with the stick in the middle: the dodge that fits the blade on its way (nothing coming: he
	// just plants his feet).
	const float Push = InputDirection.Size();
	const bool bJustPressed = WasPressed(EKeys::Gamepad_LeftTrigger) || WasPressed(EKeys::LeftAlt) || WasPressed(EKeys::V);
	if (bJustPressed && Push < 0.35f)
	{
		Dodger->TryStandDodgeAuto();
	}
	// Each push out from the middle is one dodge: to his side a sway, behind him the lean back, ahead the duck.
	if (Push < 0.35f)
	{
		bStandPushCentred = true;
	}
	else if (Push > 0.6f && bStandPushCentred)
	{
		bStandPushCentred = false;
		StandPushDirection = InputDirection.GetSafeNormal2D();
		const EDodgeStand Kind = Dodger->StandDodgeForPush(InputDirection, false);
		bStandPushSideways = Kind == EDodgeStand::SwayLeft || Kind == EDodgeStand::SwayRight;
		Dodger->TryStandDodge(Kind);
	}
	// A sideways push still held the same way: the sway turns into a glide, and the glide keeps going.
	if (!bStandPushCentred && bStandPushSideways && Push > 0.5f
		&& FVector::DotProduct(InputDirection.GetSafeNormal2D(), StandPushDirection) > 0.7f)
	{
		Dodger->SteerGlide(true);
	}
}

bool ADodgePlayerController::IsComboButton(EComboButton Button, bool bJustPressed) const
{
	auto Test = [this, bJustPressed](const FKey& Key) { return bJustPressed ? WasPressed(Key) : IsDown(Key); };
	switch (Button)
	{
	case Cross: return Test(EKeys::SpaceBar) || Test(EKeys::Gamepad_FaceButton_Bottom);
	case Circle: return Test(EKeys::Q) || Test(EKeys::LeftMouseButton) || Test(EKeys::Gamepad_FaceButton_Right);
	case Square: return Test(EKeys::C) || Test(EKeys::LeftControl) || Test(EKeys::Gamepad_FaceButton_Left);
	case Triangle: return Test(EKeys::F) || Test(EKeys::Gamepad_FaceButton_Top);
	case L1: return Test(EKeys::Z) || Test(EKeys::Gamepad_LeftShoulder);
	case R1: return Test(EKeys::E) || Test(EKeys::Gamepad_RightShoulder);
	default: return false;
	}
}

bool ADodgePlayerController::HandleCombos(ADodgeCharacter* Dodger, const bool (&Pressed)[ButtonCount])
{
	struct FComboPair
	{
		EComboButton A;
		EComboButton B;
		EDodgeCombo Combo;
	};
	static const FComboPair Pairs[] = {
		{ Cross, Circle, EDodgeCombo::Hurricane },
		{ Cross, Square, EDodgeCombo::Crescent },
		{ Circle, Square, EDodgeCombo::Butterfly },
		{ Triangle, Circle, EDodgeCombo::FlipKick },
		{ L1, R1, EDodgeCombo::HopBack },
		{ Square, Triangle, EDodgeCombo::FlipUppercut },
		{ Cross, Triangle, EDodgeCombo::BicycleKick },
		{ Circle, R1, EDodgeCombo::SpinBackKick },
	};
	const double Now = FPlatformTime::Seconds();

	// Stamp this frame's presses first, so a press on a combo frame is known too and same-frame pairs need no special case.
	bool bAnyPressed = false;
	for (int32 Button = 0; Button < ButtonCount; ++Button)
	{
		if (Pressed[Button])
		{
			ButtonPressRealTime[Button] = Now;
			bAnyPressed = true;
		}
	}

	// A partner press counts if it came just before, or if it is still held down from a little longer ago:
	// "hold one, tap the other". A press already spent on a combo is stamped -100, so it never counts twice.
	auto IsFresh = [this, Now](EComboButton Button)
	{
		const double Age = Now - ButtonPressRealTime[Button];
		return Age <= ComboSeconds || (Age <= HoldComboSeconds && IsComboButton(Button, false));
	};

	// Every pair with a button pressed now and both presses fresh, the closest-together first, so when three
	// buttons go down near each other the two the player meant together win.
	TArray<const FComboPair*, TInlineAllocator<UE_ARRAY_COUNT(Pairs)>> Candidates;
	for (const FComboPair& Pair : Pairs)
	{
		if ((Pressed[Pair.A] || Pressed[Pair.B]) && IsFresh(Pair.A) && IsFresh(Pair.B))
		{
			Candidates.Add(&Pair);
		}
	}
	Candidates.Sort([this](const FComboPair& X, const FComboPair& Y)
	{
		return FMath::Abs(ButtonPressRealTime[X.A] - ButtonPressRealTime[X.B]) < FMath::Abs(ButtonPressRealTime[Y.A] - ButtonPressRealTime[Y.B]);
	});

	if (Candidates.Num() > 0)
	{
		for (const FComboPair* Pair : Candidates)
		{
			if (Dodger->TryCombo(Pair->Combo, InputDirection))
			{
				// Every button pressed this frame went into the combo; none may start another one.
				for (int32 Button = 0; Button < ButtonCount; ++Button)
				{
					if (Pressed[Button])
					{
						ButtonPressRealTime[Button] = -100.0;
					}
				}
				ButtonPressRealTime[Pair->A] = ButtonPressRealTime[Pair->B] = -100.0;
				bComboPending = false;
				return true;
			}
		}
		// The character can't start it on this exact frame (the last move still ending, about to land, the short
		// cooldown after a roll): keep asking for a moment instead of dropping the input. The presses are spent.
		const FComboPair* Best = Candidates[0];
		ButtonPressRealTime[Best->A] = ButtonPressRealTime[Best->B] = -100.0;
		bComboPending = true;
		PendingCombo = Best->Combo;
		PendingComboUntil = Now + ComboBufferSeconds;
		return false;
	}

	if (bComboPending)
	{
		// A fresh press that made no combo means the player has moved on to something else.
		if (bAnyPressed || Now > PendingComboUntil)
		{
			bComboPending = false;
		}
		else if (Dodger->TryCombo(PendingCombo, InputDirection))
		{
			bComboPending = false;
			return true;
		}
	}
	return false;
}

void ADodgePlayerController::HandleMoves(ADodgeCharacter* Dodger)
{
	bool Pressed[ButtonCount];
	for (int32 Button = 0; Button < ButtonCount; ++Button)
	{
		Pressed[Button] = IsComboButton(static_cast<EComboButton>(Button), true);
	}
	// Two buttons together make a combo, which replaces what either would do alone. When the combo has to wait a
	// frame or two, the singles still run: Cross jumping out of a roll is what lets an air combo start next frame.
	const bool bCombo = HandleCombos(Dodger, Pressed);

	if (!bCombo && Pressed[Cross])
	{
		// Standing (L2 held on the floor): a tuck hop on the spot instead of a jump.
		if (bStandActive)
		{
			Dodger->TryStandDodge(EDodgeStand::Hop);
		}
		else
		{
			Dodger->JumpOrFlip(InputDirection);
		}
	}
	if (!IsDown(EKeys::SpaceBar) && !IsDown(EKeys::Gamepad_FaceButton_Bottom))
	{
		Dodger->StopJumping();
	}

	// Moves go the way you are pushing, or the way you face if you are not pushing.
	const FVector Direction = InputDirection.IsNearlyZero() ? Dodger->GetActorForwardVector() : InputDirection;

	if (!bCombo && Pressed[Circle])
	{
		Dodger->TryRoll(Direction);
	}
	if (!bCombo && Pressed[Square])
	{
		Dodger->TrySlide(Direction);
	}
	if (!bCombo && Pressed[Triangle])
	{
		Dodger->TryCorkscrew(InputDirection); // No direction held: the butterfly twist on the spot.
	}
	if (!bCombo && Pressed[R1])
	{
		// With no direction pushed, cartwheel to the side rather than straight ahead.
		Dodger->TryCartwheel(InputDirection.IsNearlyZero() ? Dodger->GetActorRightVector() : InputDirection);
	}

	// Right stick: flick it a way for a big aerial move that way (see TryFlick). I/J/K/L do the same on the keyboard.
	const FVector2D RightStick(GetInputAnalogKeyState(EKeys::Gamepad_RightY), GetInputAnalogKeyState(EKeys::Gamepad_RightX));
	const float RightStickSize = RightStick.Size();
	if (RightStickSize < 0.3f)
	{
		bRightStickCentred = true;
	}
	else if (RightStickSize > 0.8f && bRightStickCentred)
	{
		bRightStickCentred = false;
		Dodger->TryFlick(ToWorld(Dodger, FVector(RightStick.X / RightStickSize, RightStick.Y / RightStickSize, 0.f)));
	}
	if (WasPressed(EKeys::I)) { Dodger->TryFlick(ToWorld(Dodger, FVector::ForwardVector)); }
	if (WasPressed(EKeys::K)) { Dodger->TryFlick(ToWorld(Dodger, -FVector::ForwardVector)); }
	if (WasPressed(EKeys::L)) { Dodger->TryFlick(ToWorld(Dodger, FVector::RightVector)); }
	if (WasPressed(EKeys::J)) { Dodger->TryFlick(ToWorld(Dodger, -FVector::RightVector)); }

	// L1 / Z: the capoeira duck, dropping low on the feet.
	if (!bCombo && Pressed[L1])
	{
		Dodger->TryEscape();
	}
	// L3 / X: a boxer's slip, the way pushed (behind: the sway back). R3 / T: the taunt.
	if (WasPressed(EKeys::Gamepad_LeftThumbstick) || WasPressed(EKeys::X))
	{
		Dodger->TrySlip(InputDirection);
	}
	// Character select (25 Dec 2026): Kaede's and Tsuki's art is on R3 (R on the keyboard): held for Kaede's stance,
	// pressed for Tsuki's rewind step. T is the taunt for every hero; R3 is James's taunt, as it always was.
	if (Dodger->HasHeroArt())
	{
		if (WasPressed(EKeys::Gamepad_RightThumbstick) || WasPressed(EKeys::R))
		{
			Dodger->PressHeroArt();
		}
		if (IsDown(EKeys::Gamepad_RightThumbstick) || IsDown(EKeys::R))
		{
			Dodger->HoldHeroArt();
		}
		else if (Dodger->IsIaidoReady())
		{
			Dodger->ReleaseIaido(); // Let go: the draw this frame, not when the hold lapses a frame later.
		}
		if (WasPressed(EKeys::T))
		{
			Dodger->TryTaunt();
		}
	}
	else if (WasPressed(EKeys::Gamepad_RightThumbstick) || WasPressed(EKeys::T))
	{
		Dodger->TryTaunt();
	}

	// Double-tap a direction key to slide that way.
	struct FTapKey
	{
		FKey Key;
		FVector Direction;
	};
	const FTapKey TapKeys[] = {
		{ EKeys::W, FVector::ForwardVector }, { EKeys::Up, FVector::ForwardVector },
		{ EKeys::S, -FVector::ForwardVector }, { EKeys::Down, -FVector::ForwardVector },
		{ EKeys::D, FVector::RightVector }, { EKeys::Right, FVector::RightVector },
		{ EKeys::A, -FVector::RightVector }, { EKeys::Left, -FVector::RightVector },
		{ EKeys::Gamepad_DPad_Up, FVector::ForwardVector }, { EKeys::Gamepad_DPad_Down, -FVector::ForwardVector },
		{ EKeys::Gamepad_DPad_Right, FVector::RightVector }, { EKeys::Gamepad_DPad_Left, -FVector::RightVector },
	};
	for (const FTapKey& Tap : TapKeys)
	{
		if (WasPressed(Tap.Key) && !bStandActive) // Standing, a tap is a sway, never half of a slide.
		{
			RegisterDirectionTap(Dodger, ToWorld(Dodger, Tap.Direction), FPlatformTime::Seconds());
		}
	}
}

void ADodgePlayerController::RegisterDirectionTap(ADodgeCharacter* Dodger, const FVector& KeyDirection, double RealNow)
{
	const bool bSecondTap = RealNow - LastTapRealTime <= DoubleTapSeconds
		&& FVector::DotProduct(KeyDirection, LastTapDirection) > 0.9f;
	if (bSecondTap)
	{
		// Slide the way you are pushing, so holding W and double-tapping D slides diagonally.
		Dodger->TrySlide(InputDirection.IsNearlyZero() ? KeyDirection : InputDirection);
		LastTapRealTime = -100.0; // A third tap starts a new pair.
	}
	else
	{
		LastTapRealTime = RealNow;
		LastTapDirection = KeyDirection;
	}
}

void ADodgePlayerController::HandleFocus(bool bWantsFocus, float RealDeltaSeconds)
{
	if (!bWantsFocus)
	{
		bFocusNeedsRelease = false;
	}

	FreeFocusRemaining = FMath::Max(0.f, FreeFocusRemaining - RealDeltaSeconds);
	// Practice's UNLIMITED FOCUS: the meter stays full.
	if (IsFocusUnlimited())
	{
		FocusMeter = 1.f;
	}
	if (bFocusing)
	{
		// A focus surge keeps the meter full while it lasts.
		FocusMeter -= FreeFocusRemaining > 0.f || IsFocusUnlimited() ? 0.f : FocusDrainPerSecond * RealDeltaSeconds;
		if (FocusMeter <= 0.f)
		{
			FocusMeter = 0.f;
			bFocusNeedsRelease = true;
			SetFocusActive(false);
		}
		else if (!bWantsFocus)
		{
			SetFocusActive(false);
		}
	}
	else
	{
		FocusMeter = FMath::Min(1.f, FocusMeter + FocusRegenPerSecond * RealDeltaSeconds);
		if (bWantsFocus && !bFocusNeedsRelease && FocusMeter >= FocusMinimumToStart)
		{
			SetFocusActive(true);
		}
	}
}

void ADodgePlayerController::SetFocusActive(bool bActive, bool bPlaySound)
{
	if (bFocusing == bActive)
	{
		return;
	}
	bFocusing = bActive;
	if (bPlaySound)
	{
		ADodgeGameMode::PlayDodgeSound(this, bActive ? EDodgeSound::FocusIn : EDodgeSound::FocusOut, 0.6f);
	}
	ApplyTimeDilation();
}

void ADodgePlayerController::TriggerDodgeCam(bool bForce)
{
	const double Now = DodgeAutopilot::RealSeconds(); // FPlatformTime::Seconds() unless the trailer autopilot runs.
	if (!bForce && (DodgeCamRemaining > 0.f || Now - LastDodgeCamRealTime < DodgeCamCooldown))
	{
		return;
	}
	// Settings: bullet time can be turned off (the showcase's forced ones still run).
	if (!bForce && !UDodgeSettingsSubsystem::IsBulletTimeEnabled(this))
	{
		return;
	}
	LastDodgeCamRealTime = Now;
	DodgeCamRemaining = DodgeCamSeconds;
	ADodgeGameMode::MarkEvent(TEXT("BulletTime In"));
	UE_LOG(LogTemp, Display, TEXT("Dodge: bullet time%s"), bForce ? TEXT(" (forced)") : TEXT(""));
	ADodgeGameMode::PlayDodgeSound(this, EDodgeSound::Whoosh, 0.9f, 0.55f);
	Rumble(0.3f, 0.18f);
	ApplyTimeDilation();
	UpdateBulletTimeAudio(UGameplayStatics::IsGamePaused(this));
}

void ADodgePlayerController::StartVictorySlowMotion(float RealSeconds, float TimeScale)
{
	SetFocusActive(false, false);
	DodgeCamRemaining = 0.f;
	VictorySlowSeconds = FMath::Max(RealSeconds, 0.05f);
	VictorySlowRemaining = VictorySlowSeconds;
	VictorySlowScale = FMath::Clamp(TimeScale, 0.02f, 1.f);
	ApplyTimeDilation();
	UpdateBulletTimeAudio(UGameplayStatics::IsGamePaused(this));
	Rumble(0.45f, 0.35f);
}

void ADodgePlayerController::UpdateBulletTimeAudio(bool bPaused)
{
	const bool bWant = (DodgeCamRemaining > 0.f || VictorySlowRemaining > 0.4f * VictorySlowSeconds) && !bPaused;
	if (bWant == bBulletTimeMixPushed)
	{
		return;
	}
	if (!BulletTimeMix)
	{
		// Built at run time: every sound (the default class and its children) goes dull and a little lower,
		// like hearing the world from underwater for a heartbeat.
		BulletTimeMix = NewObject<USoundMix>(this, TEXT("BulletTimeMix"));
		FSoundClassAdjuster Adjuster;
		Adjuster.SoundClassObject = GetDefault<UAudioSettings>()->GetDefaultSoundClass();
		Adjuster.VolumeAdjuster = 0.85f;
		Adjuster.PitchAdjuster = DodgeCamPitch;
		Adjuster.LowPassFilterFrequency = DodgeCamLowPassHz;
		Adjuster.bApplyToChildren = true;
		BulletTimeMix->SoundClassEffects.Add(Adjuster);
		BulletTimeMix->FadeInTime = 0.06f;
		BulletTimeMix->FadeOutTime = 0.3f;
		BulletTimeMix->Duration = -1.f;
	}
	if (!BulletTimeMix->SoundClassEffects.IsEmpty() && !BulletTimeMix->SoundClassEffects[0].SoundClassObject)
	{
		// No default sound class: nothing to adjust.
		bBulletTimeMixPushed = bWant;
		return;
	}
	if (bWant)
	{
		UGameplayStatics::PushSoundMixModifier(this, BulletTimeMix);
	}
	else
	{
		UGameplayStatics::PopSoundMixModifier(this, BulletTimeMix);
	}
	bBulletTimeMixPushed = bWant;
}

float ADodgePlayerController::GetDodgeCamBlend() const
{
	if (DodgeCamRemaining <= 0.f)
	{
		return 0.f;
	}
	const float Phase = GetDodgeCamPhase();
	return FMath::SmoothStep(0.f, 0.12f, Phase) * (1.f - FMath::SmoothStep(0.55f, 1.f, Phase));
}

void ADodgePlayerController::ApplyTimeDilation()
{
	// Hit-stop freezes everything, the player included. Focus slows the world, then speeds the player back
	// up by the same amount, so the player moves normally while everything else crawls.
	// A dodge moment slows everything, the player included: the whole scene goes into slow motion.
	// Super Speed runs the player's own time faster on top (not in hit-stop, a dodge moment or the victory).
	const bool bHitStop = HitStopRemaining > 0.f;
	const bool bDodgeCam = DodgeCamRemaining > 0.f && !bHitStop;
	const ADodgeGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<ADodgeGameMode>() : nullptr;
	const float SpeedScale = GameMode ? GameMode->GetSpeedTimeScale() : 1.f;
	float WorldScale = bHitStop ? 0.04f : (bFocusing ? FocusTimeScale : 1.f);
	float PawnScale = bHitStop ? 1.f : SpeedScale / WorldScale;
	if (bDodgeCam)
	{
		// Straight into slow motion, held while the weapon goes past, then eased back to full speed over the last 40%.
		const float Back = FMath::SmoothStep(0.6f, 1.f, GetDodgeCamPhase());
		WorldScale = FMath::Min(WorldScale, FMath::Lerp(DodgeCamTimeScale, 1.f, Back));
		PawnScale = 1.f;
	}
	const bool bVictorySlow = VictorySlowRemaining > 0.f && !bHitStop;
	if (bVictorySlow)
	{
		// The victory's slow motion: held, then eased back over the last 45%.
		const float Phase = 1.f - VictorySlowRemaining / FMath::Max(VictorySlowSeconds, 0.01f);
		WorldScale = FMath::Min(WorldScale, FMath::Lerp(VictorySlowScale, 1.f, FMath::SmoothStep(0.55f, 1.f, Phase)));
		PawnScale = 1.f;
	}
	// Practice's slow motion (75% or 50%) slows everything, James too: on top of all the above (his scale is relative).
	WorldScale *= GameMode ? GameMode->GetPracticeTimeScale() : 1.f;
	if (FMath::IsNearlyEqual(WorldScale, AppliedWorldScale) && FMath::IsNearlyEqual(PawnScale, AppliedPawnScale) && !bHitStop
		&& !bDodgeCam && !bVictorySlow)
	{
		return;
	}
	AppliedWorldScale = WorldScale;
	AppliedPawnScale = PawnScale;
	UGameplayStatics::SetGlobalTimeDilation(this, WorldScale);
	if (APawn* ControlledPawn = GetPawn())
	{
		ControlledPawn->CustomTimeDilation = PawnScale;
	}
}

void ADodgePlayerController::RunShowcase(ADodgeCharacter* Dodger, float RealDeltaSeconds)
{
	if (!Dodger)
	{
		return;
	}
	if (ShowcaseClock == 0.f)
	{
		UE_LOG(LogTemp, Display, TEXT("DodgeShowcase: started"));
	}
	ShowcaseClock += RealDeltaSeconds;

	ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	const FVector Right = FVector::RightVector;

	// Each step runs once, when the clock passes its time. "HighResShot" saves a screenshot.
	struct FStep { float Time; int32 Action; };
	static const FStep Steps[] = {
		{ 0.6f, 15 }, // Title screen on...
		{ 1.0f, 2 },  // ...screenshot...
		{ 1.3f, 16 }, // ...and off
		{ 1.5f, 0 },  // God mode, normal camera
		{ 2.5f, 1 },  // One of each weapon
		{ 3.5f, 2 },  // Screenshot: weapons in flight
		{ 3.6f, 8 },  // Medium camera
		{ 3.85f, 2 }, // Screenshot: weapons arriving, closer
		{ 3.9f, 6 },  // Jump...
		{ 4.0f, 17 }, // ...into a dodge moment
		{ 4.15f, 2 }, // Screenshot: slow motion, camera pushed in
		{ 4.6f, 3 },  // Close camera
		{ 4.7f, 11 }, // Watch from the side: the moves below all go along the arena's Y axis
		{ 5.2f, 4 },  // Slide (0.9 s)
		{ 5.35f, 2 }, // Screenshots through the slide
		{ 5.6f, 2 },
		{ 5.9f, 2 },
		{ 6.6f, 5 },  // Roll (0.9 s)
		{ 6.8f, 2 },  // Screenshots through the roll
		{ 7.0f, 2 },
		{ 7.2f, 2 },
		{ 7.4f, 2 },
		{ 8.0f, 6 },  // Jump
		{ 8.3f, 6 },  // Flip (0.8 s)
		{ 8.45f, 2 }, // Screenshots through the flip
		{ 8.65f, 2 },
		{ 8.85f, 2 },
		{ 9.0f, 2 },
		{ 9.6f, 6 },  // Jump...
		{ 9.9f, 12 }, // ...and backflip (no direction held) (0.8 s)
		{ 10.05f, 2 }, // Screenshots through the backflip
		{ 10.25f, 2 },
		{ 10.45f, 2 },
		{ 11.4f, 13 },// Corkscrew leap along +Y (0.9 s)
		{ 11.6f, 2 }, // Screenshots through the corkscrew
		{ 11.85f, 2 },
		{ 12.1f, 2 },
		{ 12.6f, 14 },// Cartwheel along -Y (0.8 s)
		{ 12.75f, 2 },// Screenshots through the cartwheel
		{ 12.95f, 2 },
		{ 13.15f, 2 },
		{ 14.0f, 10 }, // Tap right...
		{ 14.15f, 10 },// ...and tap right again: should slide (logged as move 2 at the next step)
		{ 14.3f, 2 }, // Screenshot: double-tap slide
		{ 15.7f, 21 }, // Right-stick flick forward: twisting front flip
		{ 15.95f, 2 },
		{ 16.2f, 2 },
		{ 16.45f, 2 },
		{ 17.3f, 22 }, // Flick back: high aerial backflip
		{ 17.55f, 2 },
		{ 17.8f, 2 },
		{ 18.05f, 2 },
		{ 18.9f, 23 }, // Flick to the side: aerial evade
		{ 19.15f, 2 },
		{ 19.4f, 2 },
		{ 19.65f, 2 },
		{ 20.5f, 24 }, // L1: capoeira escape
		{ 20.6f, 2 },
		{ 20.72f, 2 },
		{ 20.84f, 2 },
		{ 20.96f, 2 },
		{ 21.08f, 2 },
		{ 21.2f, 2 },
		{ 21.32f, 2 },
		{ 21.44f, 2 },
		{ 21.8f, 25 }, // Run for 1.6 s (footsteps)
		{ 22.6f, 2 },
		{ 23.6f, 26 }, // A hit from the side
		{ 23.67f, 2 },
		{ 23.8f, 2 },
		{ 23.95f, 2 },
		{ 24.15f, 2 },
		{ 24.4f, 2 },
		{ 24.8f, 2 },
		{ 25.6f, 27 }, // The last hit: death
		{ 25.7f, 2 },
		{ 25.9f, 2 },
		{ 26.2f, 2 },
		{ 26.6f, 2 },
		{ 27.0f, 2 },
		{ 27.3f, 2 },
		{ 27.7f, 2 },
		{ 28.3f, 2 },
		{ 29.0f, 7 }, // Quit
	};

	// -DodgeCombos: a shorter run of the combo moves, the power-ups and the level screens instead.
	static const FStep ComboSteps[] = {
		{ 0.5f, 0 }, { 0.6f, 11 },
		{ 1.0f, 30 }, { 1.2f, 2 }, { 1.45f, 2 }, { 1.7f, 2 }, { 1.95f, 2 },  // Hurricane kick
		{ 3.0f, 31 }, { 3.2f, 2 }, { 3.4f, 2 }, { 3.6f, 2 },                   // Crescent kick
		{ 4.8f, 32 }, { 5.0f, 2 }, { 5.3f, 2 }, { 5.6f, 2 }, { 5.9f, 2 }, { 6.2f, 2 }, // Butterfly kicks
		{ 7.2f, 33 }, { 7.4f, 2 }, { 7.65f, 2 }, { 7.9f, 2 }, { 8.1f, 2 },     // Backflip kick
		{ 9.2f, 34 }, { 9.35f, 2 }, { 9.55f, 2 }, { 9.75f, 2 }, { 9.95f, 2 },  // Jump back
		{ 11.0f, 35 }, { 11.1f, 36 }, { 11.8f, 2 },                             // Normal camera, a row of power-ups
		{ 12.0f, 37 }, { 12.4f, 2 }, { 12.6f, 26 }, { 12.65f, 2 }, { 12.85f, 2 }, // Shield, then a hit it blocks
		{ 13.2f, 40 }, { 14.4f, 2 }, { 14.65f, 2 }, { 14.95f, 2 }, { 15.7f, 2 }, // Kick back: the kick, the return, the stunned ninja
		{ 16.8f, 38 }, { 17.3f, 2 }, { 19.9f, 2 }, { 26.8f, 2 },               // The level: get ready, wave 1
		{ 28.3f, 39 }, { 30.1f, 2 },                                            // Level clear
		{ 30.8f, 7 },
	};
	// -DodgeUI: the menus and the HUD's states (actions 50 and up, see RunShowcaseUIAction).
	static const FStep UISteps[] = {
		{ 0.3f, 0 }, { 0.4f, 50 }, { 1.2f, 2 },                                  // Title screen
		{ 1.3f, 52 }, { 1.9f, 2 }, { 2.0f, 65 }, { 2.5f, 2 }, { 2.6f, 53 },        // Controls, keyboard then pad
		{ 2.7f, 54 }, { 3.3f, 2 }, { 3.4f, 53 },                                  // Leaderboard
		{ 3.5f, 55 }, { 4.2f, 2 }, { 4.3f, 56 }, { 4.9f, 2 },                     // Profile, profile select
		{ 5.0f, 57 }, { 5.6f, 2 }, { 5.7f, 53 }, { 5.75f, 53 }, { 5.8f, 53 },     // Name entry, back to the title
		{ 5.9f, 67 }, { 6.4f, 2 },                                                // Practice
		{ 6.6f, 38 }, { 7.0f, 2 }, { 9.3f, 2 },                                   // Get ready, wave 1
		{ 9.4f, 71 }, { 9.6f, 61 }, { 9.75f, 61 }, { 9.9f, 61 }, { 10.05f, 61 }, { 10.15f, 2 }, // Dodges: feed and multiplier
		{ 10.6f, 62 }, { 10.95f, 2 },                                             // Kick back collected
		{ 11.2f, 40 }, { 12.45f, 2 }, { 12.9f, 2 },                               // Return to sender
		{ 13.3f, 63 }, { 13.65f, 2 },                                             // Double style
		{ 13.75f, 69 }, { 13.97f, 2 },                                            // Focus look
		{ 14.05f, 59 }, { 14.6f, 2 }, { 14.7f, 51 }, { 14.8f, 51 }, { 15.0f, 2 },  // Pause
		{ 15.1f, 60 }, { 15.4f, 2 },                                              // Resume
		{ 15.6f, 68 }, { 17.2f, 2 }, { 19.0f, 2 }, { 20.6f, 2 }, { 22.6f, 2 },    // The end, results
		{ 22.8f, 66 }, { 23.1f, 2 }, { 23.3f, 54 }, { 23.8f, 2 },
		{ 24.2f, 7 },
	};
	// -DodgeVictory: Shadow Clone decoys in a wave, then the level-clear celebration and the results and profile pages.
	static const FStep VictorySteps[] = {
		{ 0.3f, 0 }, { 0.4f, 38 },                                                // God mode; the level starts
		{ 3.4f, 72 }, { 3.9f, 2 },                                                // Shadow Clone collected
		{ 4.2f, 4 }, { 4.55f, 2 }, { 5.3f, 5 }, { 5.65f, 2 }, { 6.4f, 14 }, { 6.75f, 2 }, // Moves leave decoys
		{ 6.9f, 1 }, { 7.6f, 2 }, { 7.9f, 2 }, { 8.2f, 2 },                       // Throws at James and the decoys
		{ 9.0f, 1 }, { 9.55f, 39 },                                               // A volley in the air... the last wave ends
		{ 9.65f, 2 }, { 9.9f, 2 }, { 10.2f, 2 }, { 10.5f, 2 }, { 10.8f, 2 }, { 11.1f, 2 }, { 11.4f, 2 }, { 11.7f, 2 },
		{ 12.0f, 2 }, { 12.3f, 2 }, { 12.6f, 2 }, { 12.9f, 2 }, { 13.2f, 2 }, { 13.5f, 2 }, { 13.8f, 2 }, { 14.1f, 2 },
		{ 14.4f, 2 }, { 14.7f, 2 }, { 15.0f, 2 }, { 15.3f, 2 },
		{ 16.0f, 2 }, { 17.0f, 2 }, { 18.5f, 2 }, { 20.0f, 2 }, { 21.5f, 2 },     // The results counting in
		{ 21.7f, 66 }, { 22.0f, 2 }, { 22.2f, 55 }, { 22.9f, 2 },                 // All of it at once; the profile
		{ 23.2f, 7 },
	};
	// -DodgeSettingsShowcase (settings + menus work): the title's attract and menu, the settings page and its live
	// camera preview, then each camera style in play with throws and a dodge moment, and the settings from the pause menu.
	static const FStep SettingsSteps[] = {
		{ 0.3f, 0 }, { 0.4f, 50 }, { 0.5f, 80 }, { 1.0f, 2 }, { 2.3f, 2 },        // Press any button: landing, then settled
		{ 2.6f, 81 }, { 3.6f, 2 },                                                // The menu glides in
		{ 3.8f, 51 }, { 4.0f, 51 }, { 4.3f, 2 },                                  // Focus moved down
		{ 4.4f, 82 }, { 6.2f, 2 },                                                // Settings from the title: classic
		{ 6.3f, 88 }, { 7.9f, 2 }, { 8.0f, 88 }, { 9.6f, 2 }, { 9.7f, 88 }, { 11.3f, 2 }, // Close action, tactical, cinematic
		{ 11.4f, 83 }, { 11.5f, 87 }, { 11.6f, 87 }, { 11.7f, 87 }, { 11.9f, 92 }, { 12.0f, 92 }, { 12.1f, 92 }, { 12.3f, 2 }, // Master volume 7
		{ 12.4f, 87 }, { 12.5f, 87 }, { 12.6f, 87 }, { 12.8f, 90 }, { 13.0f, 2 },  // Vibration off
		{ 13.1f, 87 }, { 13.2f, 87 }, { 13.3f, 87 }, { 13.35f, 87 }, { 13.4f, 88 }, { 14.2f, 2 }, { 14.3f, 92 }, // Graphics: balanced, back to high
		{ 14.4f, 87 }, { 14.5f, 87 }, { 14.6f, 90 }, { 14.8f, 2 }, { 14.9f, 90 }, // Reset: armed, done
		{ 14.93f, 93 }, { 14.97f, 2 },                                            // The mouse: a volume segment, a camera arrow
		{ 15.0f, 53 }, { 15.2f, 38 },                                             // Back; the level starts
		{ 16.0f, 83 }, { 16.5f, 1 }, { 17.1f, 2 }, { 17.3f, 6 }, { 17.4f, 17 }, { 17.6f, 2 }, // Classic in play
		{ 18.6f, 84 }, { 19.0f, 1 }, { 19.6f, 2 }, { 19.8f, 6 }, { 19.9f, 17 }, { 20.1f, 2 }, // Close action
		{ 21.1f, 85 }, { 21.5f, 1 }, { 22.1f, 2 }, { 22.3f, 6 }, { 22.4f, 17 }, { 22.6f, 2 }, // Tactical
		{ 23.6f, 86 }, { 24.0f, 1 }, { 24.6f, 2 }, { 24.8f, 6 }, { 24.9f, 17 }, { 25.1f, 2 }, // Cinematic
		{ 26.0f, 83 }, { 26.1f, 89 }, { 26.5f, 59 }, { 27.2f, 2 },                // FPS on; pause
		{ 27.3f, 51 }, { 27.4f, 51 }, { 27.7f, 2 }, { 27.8f, 90 }, { 28.0f, 88 }, { 29.6f, 2 }, // Settings from the pause menu, live
		{ 29.7f, 53 }, { 29.8f, 83 }, { 30.0f, 60 }, { 30.6f, 2 },                // Back, resume
		{ 31.0f, 7 },
	};
	// -DodgePracticeShowcase (practice mode, run with -DodgeLevel=2): the setup page from the title, set to fuma only at
	// FAST with icicles, 50% speed and no damage, the mouse on it, then practice itself: moves that tick drills off, the
	// practice menu, Ice Skates on demand, the drills list, the setup from the menu, and throwing turned off.
	static const FStep PracticeSteps[] = {
		{ 0.3f, 50 }, { 0.5f, 51 }, { 1.1f, 2 },                                  // The title, PRACTICE focused
		{ 1.2f, 90 }, { 2.0f, 2 },                                                // The setup page: the defaults
		{ 2.05f, 87 },                                                            // Past PLAY AS (25 Dec 2026)
		{ 2.1f, 87 }, { 2.2f, 87 }, { 2.3f, 90 }, { 2.4f, 87 }, { 2.5f, 90 }, { 2.6f, 87 }, { 2.7f, 90 }, // Shuriken, kunai, skimmer off
		{ 2.8f, 87 }, { 2.9f, 90 }, { 3.1f, 2 },                                  // Fuma off: refused, the last weapon
		{ 3.3f, 87 }, { 3.4f, 88 }, { 3.5f, 87 }, { 3.6f, 87 },                   // Rate FAST; ninjas; icicles (on)
		{ 3.7f, 87 }, { 3.75f, 87 }, { 3.8f, 88 }, { 3.85f, 88 },                // Power-ups BOTH; drop rate 4X (25 Dec 2026)
		{ 3.9f, 87 }, { 3.95f, 88 }, { 4.0f, 88 }, { 4.05f, 87 }, { 4.1f, 90 }, { 4.4f, 2 }, // 50% speed; no damage on
		{ 4.5f, 100 }, { 4.8f, 2 },                                               // The mouse
		{ 5.0f, 101 },                                                            // START (OPTIONS)
		{ 6.2f, 2 }, { 7.0f, 4 }, { 7.6f, 2 }, { 9.8f, 5 }, { 10.4f, 2 },         // Practice at 50%: slide, roll (moves take twice as long)
		{ 11.4f, 6 }, { 12.0f, 2 }, { 13.6f, 30 }, { 14.2f, 2 },                  // Jump, hurricane kick
		{ 15.8f, 21 }, { 16.4f, 2 }, { 18.0f, 14 }, { 18.6f, 2 }, { 20.2f, 12 }, { 20.7f, 12 }, { 21.2f, 2 }, // Flick, cartwheel, jump + backflip
		{ 22.0f, 59 }, { 22.6f, 2 },                                              // The practice menu
		{ 22.7f, 87 }, { 22.75f, 87 }, { 22.8f, 87 }, { 22.85f, 87 }, { 22.9f, 87 }, { 23.0f, 90 }, // GIVE POWER-UP
		{ 23.6f, 92 }, { 23.7f, 92 }, { 23.8f, 65 }, { 23.9f, 88 }, { 24.0f, 2 }, // Cloud Step's DROPS off; Ice Skates
		{ 24.1f, 90 }, { 25.6f, 2 }, { 26.4f, 2 },                                // On the ice with skates
		{ 27.2f, 59 }, { 27.3f, 87 }, { 27.35f, 87 }, { 27.4f, 87 }, { 27.45f, 87 }, { 27.5f, 87 }, { 27.6f, 87 }, { 27.7f, 90 }, { 28.4f, 2 }, // MOVE DRILLS
		{ 28.5f, 65 }, { 29.0f, 2 }, { 29.1f, 53 },                               // The other device's buttons; back
		{ 29.2f, 102 }, { 29.3f, 102 }, { 29.4f, 90 }, { 30.0f, 2 }, { 30.1f, 53 }, // PRACTICE OPTIONS from the menu
		{ 30.2f, 102 }, { 30.25f, 102 }, { 30.3f, 102 }, { 30.5f, 90 }, { 31.6f, 2 }, // STOP THROWING (the menu stays open)
		{ 31.7f, 60 }, { 32.6f, 2 },                                              // Resume: THROWING OFF in the pill
		{ 33.0f, 104 }, { 34.2f, 2 },                                             // Throwing back on (the B key's toggle)
		{ 34.6f, 7 },
	};
	// -DodgeHeroes (25 Dec 2026): the hero select page from PLAY, the mouse over a tab then the pad, then Kaede's draw on a
	// volley and Tsuki's rewind step, with screenshots.
	static const FStep HeroSteps[] = {
		{ 0.3f, 0 }, { 0.4f, 50 }, { 0.6f, 112 }, { 1.4f, 90 },                  // The title; PLAY opens the hero page
		{ 2.4f, 111 }, { 3.4f, 2 },                                               // The mouse over Tsuki, then Kaede
		{ 5.0f, 113 }, { 5.1f, 88 }, { 6.4f, 2 },                                 // Pad prompts; right: Tsuki
		{ 8.0f, 114 }, { 8.05f, 38 },                                             // Kaede, close; the level starts
		{ 15.0f, 115 }, { 15.05f, 1 },                                            // Her stance, a volley (the draw's shots follow it)
		{ 15.6f, 2 },                                                             // Ready, the blades coming
		{ 19.0f, 116 }, { 19.3f, 25 }, { 20.6f, 117 },                            // Tsuki runs in, then steps back
		{ 20.63f, 2 }, { 20.75f, 2 }, { 20.95f, 2 },
		{ 22.0f, 7 },
	};
	// -DodgeHeroSelect: the staged select page alone: each hero in front after their signature, Kaede mid-draw, Tsuki's
	// foxfire, the pad prompts, the mouse over a figure and a click on the chevron.
	static const FStep SelectSteps[] = {
		// A screenshot stalls the clock about two seconds: every step after one waits three.
		{ 0.3f, 0 }, { 0.4f, 50 }, { 0.6f, 112 }, { 1.4f, 90 },                  // The title; PLAY opens the hero page
		{ 4.0f, 2 },                                                              // James, after his kick
		{ 7.0f, 88 }, { 8.35f, 2 }, { 12.0f, 2 },                                 // Kaede: mid-draw, then settled
		{ 15.0f, 88 }, { 15.75f, 2 }, { 19.5f, 2 },                               // Tsuki: the foxfire, then settled
		{ 22.5f, 113 }, { 23.0f, 2 },                                             // Pad prompts
		{ 26.0f, 65 }, { 26.6f, 2 }, { 29.6f, 65 },                               // Details over the cards
		{ 30.0f, 111 }, { 30.8f, 2 },                                             // The mouse over a figure; the chevron
		{ 34.0f, 90 }, { 36.0f, 2 },                                              // PLAY: the stage goes, the arena is back
		{ 40.0f, 7 },
	};

	static const bool bSelectShow = FParse::Param(FCommandLine::Get(), TEXT("DodgeHeroSelect"));
	static const bool bHeroShow = FParse::Param(FCommandLine::Get(), TEXT("DodgeHeroes"));
	static const bool bPracticeShow = FParse::Param(FCommandLine::Get(), TEXT("DodgePracticeShowcase"));
	static const bool bSettingsShow = FParse::Param(FCommandLine::Get(), TEXT("DodgeSettingsShowcase"));
	static const bool bVictory = FParse::Param(FCommandLine::Get(), TEXT("DodgeVictory"));
	static const bool bCombos = FParse::Param(FCommandLine::Get(), TEXT("DodgeCombos"));
	static const bool bUI = FParse::Param(FCommandLine::Get(), TEXT("DodgeUI"));
	const FStep* const Script = bSelectShow ? SelectSteps : bHeroShow ? HeroSteps : bPracticeShow ? PracticeSteps : bSettingsShow ? SettingsSteps : bVictory ? VictorySteps : bUI ? UISteps : bCombos ? ComboSteps : Steps;
	const int32 ScriptLength = bSelectShow ? static_cast<int32>(UE_ARRAY_COUNT(SelectSteps)) : bHeroShow ? static_cast<int32>(UE_ARRAY_COUNT(HeroSteps)) : bPracticeShow ? static_cast<int32>(UE_ARRAY_COUNT(PracticeSteps)) : bSettingsShow ? static_cast<int32>(UE_ARRAY_COUNT(SettingsSteps)) : bVictory ? static_cast<int32>(UE_ARRAY_COUNT(VictorySteps))
		: bUI ? static_cast<int32>(UE_ARRAY_COUNT(UISteps)) : bCombos ? static_cast<int32>(UE_ARRAY_COUNT(ComboSteps)) : static_cast<int32>(UE_ARRAY_COUNT(Steps));

	if (ShowcaseClock < ShowcaseRunUntil)
	{
		Dodger->AddMovementInput((-Dodger->GetActorLocation()).GetSafeNormal2D(), 1.f);
	}
	// The draw's screenshots, timed from the release (the other shots' hitches make fixed times drift).
	if (ShowcaseCutAt >= 0.f)
	{
		static const float ShotDelays[] = { 0.03f, 0.1f, 0.2f, 0.4f };
		if (ShowcaseCutShots < static_cast<int32>(UE_ARRAY_COUNT(ShotDelays)) && ShowcaseClock >= ShowcaseCutAt + ShotDelays[ShowcaseCutShots])
		{
			ConsoleCommand(TEXT("HighResShot 1"));
			UE_LOG(LogTemp, Display, TEXT("DodgeShowcase: draw screenshot %d at %.2fs"), ShowcaseCutShots, ShowcaseClock - ShowcaseCutAt);
			++ShowcaseCutShots;
		}
	}
	// Kaede's draw for the hero showcase: into the stance, face the nearest blade she could cut, let go as it arrives.
	if (ShowcaseClock < ShowcaseIaidoUntil && Dodger->GetHero() == EDodgeHero::Kaede)
	{
		const FVector Body = Dodger->GetActorLocation();
		const ADodgeProjectile* Nearest = nullptr;
		float NearestSeconds = 1.e6f;
		for (TActorIterator<ADodgeProjectile> It(GetWorld()); It; ++It)
		{
			if (It->GetType() == EDodgeProjectileType::Fuma)
			{
				continue;
			}
			const float Seconds = ADodgeCharacter::SecondsToBody(Body, It->GetActorLocation(), It->GetVelocity(), ADodgeProjectile::GetRadius(It->GetType()));
			if (Seconds < NearestSeconds)
			{
				NearestSeconds = Seconds;
				Nearest = *It;
			}
		}
		if (Dodger->IsIaidoReady())
		{
			bool bRelease = false;
			if (Nearest && NearestSeconds < 5.f)
			{
				Dodger->SteerHeroArt((Nearest->GetActorLocation() - Body).GetSafeNormal2D());
				// The camera in front of her, a little to one side, so the draw is seen face on.
				Dodger->SetCameraAngle(-12.f, Dodger->GetActorRotation().Yaw + 150.f);
				bRelease = NearestSeconds <= 0.12f && ADodgeCharacter::IaidoCanCut(Body, Dodger->GetActorForwardVector(), Nearest->GetActorLocation(),
					ADodgeProjectile::GetRadius(Nearest->GetType()), Nearest->GetType());
			}
			if (bRelease)
			{
				UE_LOG(LogTemp, Display, TEXT("DodgeShowcase: iaido release at %.2fs, blade %.2fs out"), ShowcaseClock, NearestSeconds);
				ShowcaseIaidoUntil = -1.f;
				Dodger->ReleaseIaido();
				ShowcaseCutAt = ShowcaseClock;
				ShowcaseCutShots = 0;
			}
			else
			{
				Dodger->HoldHeroArt();
			}
		}
		else if (Dodger->GetCurrentMove() != EDodgeMove::Iaido)
		{
			Dodger->HoldHeroArt();
		}
	}

	while (ShowcaseStep < ScriptLength && ShowcaseClock >= Script[ShowcaseStep].Time)
	{
		UE_LOG(LogTemp, Display, TEXT("DodgeShowcase: step %d (action %d) at %.2fs, move %d, falling %d"),
			ShowcaseStep, Script[ShowcaseStep].Action, ShowcaseClock, static_cast<int32>(Dodger->GetCurrentMove()),
			Dodger->GetMovementComponent() && Dodger->GetMovementComponent()->IsFalling() ? 1 : 0);
		switch (Script[ShowcaseStep].Action)
		{
		case 0: Dodger->SetGodMode(true); break;
		case 1: if (GameMode) { GameMode->FireShowcaseVolley(); } break;
		case 2: ConsoleCommand(TEXT("HighResShot 1")); break;
		case 3: Dodger->SetCameraDistance(800.f, false); break;
		case 4: Dodger->TrySlide(Right); break;
		case 5: Dodger->TryRoll(-Right); break;
		case 6: Dodger->JumpOrFlip(Right); break;
		case 7: ConsoleCommand(TEXT("quit")); break;
		case 8: Dodger->SetCameraDistance(1100.f, false); break;
		case 9: if (GameMode) { GameMode->NotifyPlayerDied(); } break;
		case 10: RegisterDirectionTap(Dodger, Right, FPlatformTime::Seconds()); break;
		case 11: Dodger->SetCameraAngle(-8.f, 0.f); Dodger->SetCameraDistance(650.f, false); break;
		case 12: Dodger->JumpOrFlip(FVector::ZeroVector); break;
		case 13: Dodger->TryCorkscrew(Right); break;
		case 14: Dodger->TryCartwheel(-Right); break;
		case 15: if (GameMode) { GameMode->SetTitleShownForShowcase(true); } break;
		case 16: if (GameMode) { GameMode->SetTitleShownForShowcase(false); } break;
		case 17: TriggerDodgeCam(true); break;
		case 18: Dodger->TryCorkscrew(-Dodger->GetActorForwardVector()); break; // Back somersault
		case 19: Dodger->TryCorkscrew(Dodger->GetActorRightVector()); break;    // Side somersault to the right
		case 20: Dodger->TryCorkscrew(Dodger->GetActorForwardVector()); break;  // Front somersault
		case 21: Dodger->TryFlick(Dodger->GetActorForwardVector()); break;
		case 22: Dodger->TryFlick(-Dodger->GetActorForwardVector()); break;
		case 23: Dodger->TryFlick(Dodger->GetActorRightVector()); break;
		case 24: Dodger->TryEscape(); break;
		case 25: ShowcaseRunUntil = ShowcaseClock + 1.6f; break;
		case 26: Dodger->ShowcaseHit(Right * 1800.f, false); break;
		case 27: Dodger->ShowcaseHit(-Right * 1800.f, true); break;
		case 30: Dodger->TryCombo(EDodgeCombo::Hurricane, Right); break;
		case 31: Dodger->TryCombo(EDodgeCombo::Crescent, Right); break;
		case 32: Dodger->TryCombo(EDodgeCombo::Butterfly, -Right); break;
		case 33: Dodger->TryCombo(EDodgeCombo::FlipKick, -Right); break;
		case 34: Dodger->TryCombo(EDodgeCombo::HopBack, Right); break;
		case 35: Dodger->SetCameraAngle(-40.f, 0.f); Dodger->SetCameraDistance(1250.f, true); break;
		case 36:
			if (GameMode)
			{
				for (int32 Power = 0; Power < static_cast<int32>(EDodgePower::Count); ++Power)
				{
					GameMode->SpawnShowcasePickup(static_cast<EDodgePower>(Power),
						Dodger->GetActorLocation() + FVector(450.f, (Power - (static_cast<int32>(EDodgePower::Count) - 1) * 0.5f) * 240.f,
							-Dodger->GetActorLocation().Z + DodgeArena::FloorTopZ));
				}
			}
			break;
		case 37: if (GameMode) { GameMode->SpawnShowcasePickup(EDodgePower::Shield, Dodger->GetActorLocation() - FVector(0.f, 0.f, 90.f)); } break;
		case 38: if (GameMode) { GameMode->StartShowcaseLevel(); } break;
		case 39: if (GameMode) { GameMode->ShowcaseClearLevel(); } break;
		case 40: if (GameMode) { GameMode->ShowcaseKickBack(); } break;
		default: RunShowcaseUIAction(Script[ShowcaseStep].Action, Dodger); break;
		}
		++ShowcaseStep;
	}
}

bool ADodgePlayerController::RunShowcaseUIAction(int32 Action, ADodgeCharacter* Dodger)
{
	ADodgeGameMode* GameMode = GetWorld()->GetAuthGameMode<ADodgeGameMode>();
	ADodgeHUD* Menus = Cast<ADodgeHUD>(GetHUD());
	if (!GameMode || !Menus || !Dodger)
	{
		return false;
	}
	auto Press = [Menus](auto Setter)
	{
		FDodgeMenuInput Input;
		Setter(Input);
		Menus->HandleMenuInput(Input);
	};
	switch (Action)
	{
	case 50: GameMode->SetTitleShownForShowcase(true); return true;
	case 51: Press([](FDodgeMenuInput& Input) { Input.bDown = true; }); return true;
	case 52: Menus->OpenScreen(EDodgeScreen::Controls); return true;
	case 53: Menus->CloseScreen(); return true;
	case 54: Menus->OpenScreen(EDodgeScreen::Leaderboard); return true;
	case 55: Menus->OpenScreen(EDodgeScreen::Profile); return true;
	case 56: Menus->OpenScreen(EDodgeScreen::ProfileSelect); return true;
	case 57: Menus->OpenScreen(EDodgeScreen::NameEntry); Menus->ShowcaseSetName(TEXT("KAGE")); return true;
	case 59: PauseGame(); return true;
	case 60: ResumeGame(); return true;
	case 61: GameMode->RegisterDodge(true); return true;
	case 62: GameMode->SpawnShowcasePickup(EDodgePower::KickBack, Dodger->GetActorLocation() - FVector(0.f, 0.f, 90.f)); return true;
	case 63: GameMode->SpawnShowcasePickup(EDodgePower::Gold, Dodger->GetActorLocation() - FVector(0.f, 0.f, 90.f)); return true;
	case 65: Press([](FDodgeMenuInput& Input) { Input.bAlt1 = true; }); return true;
	case 66: Menus->ShowcaseSkipResults(10.f); return true;
	case 69: SetFocusActive(true, false); return true;
	case 71: Menus->ShowcaseHighScore(); return true;
	case 72: GameMode->SpawnShowcasePickup(EDodgePower::ShadowClone, Dodger->GetActorLocation() - FVector(0.f, 0.f, 90.f)); return true;
	case 67: Press([](FDodgeMenuInput& Input) { Input.bDown = true; }); Press([](FDodgeMenuInput& Input) { Input.bConfirm = true; }); return true;
	// Settings showcase (80 and up).
	case 80: Menus->ShowcaseAttract(true); return true;
	case 81: Menus->ShowcaseAttract(false); return true;
	case 82: Menus->OpenScreen(EDodgeScreen::Settings); return true;
	case 93: UE_LOG(LogTemp, Display, TEXT("Dodge mouse test: %s"), *Menus->ShowcaseMouseTest()); return true;
	// Practice showcase (100 and up).
	case 100: UE_LOG(LogTemp, Display, TEXT("Dodge practice mouse test: %s"), *Menus->ShowcasePracticeMouseTest()); return true;
	case 101: Press([](FDodgeMenuInput& Input) { Input.bStart = true; }); return true;
	case 102: Press([](FDodgeMenuInput& Input) { Input.bUp = true; }); return true;
	case 104: GameMode->TogglePracticeThrowing(); return true;
	// Hero showcase (110 and up).
	case 111: UE_LOG(LogTemp, Display, TEXT("Dodge hero mouse test: %s"), *Menus->ShowcaseHeroMouseTest()); return true;
	case 112: case 113:
		if (UDodgeSettingsSubsystem* Settings = UDodgeSettingsSubsystem::Find(this))
		{
			FDodgeSettingsData Data = Settings->GetData();
			Data.ButtonPrompts = static_cast<uint8>(Action == 112 ? EDodgeButtonPrompts::Keyboard : EDodgeButtonPrompts::PlayStation);
			Settings->SetData(Data); // A showcase run: applied, never saved.
		}
		return true;
	case 114: case 116:
	{
		const EDodgeHero Hero = Action == 114 ? EDodgeHero::Kaede : EDodgeHero::Tsuki;
		DodgeHero::SetSession(this, Hero, false);
		Dodger->ApplyHero(Hero);
		if (Action == 114)
		{
			// In front of her, a little to one side: the blades come past the camera into her draw.
			Dodger->SetCameraAngle(-14.f, 150.f);
			Dodger->SetCameraDistance(720.f, false);
		}
		else
		{
			// Tsuki: seven metres out, to run back in; the rewind then has a long way to go.
			Dodger->SetCameraAngle(-24.f, 0.f);
			Dodger->SetCameraDistance(1050.f, false);
			const FVector At = Dodger->GetActorLocation();
			Dodger->TeleportTo(FVector(At.X, At.Y + 700.f, At.Z), Dodger->GetActorRotation());
		}
		return true;
	}
	case 115: ShowcaseIaidoUntil = ShowcaseClock + 2.5f; return true;
	case 117: UE_LOG(LogTemp, Display, TEXT("DodgeShowcase: rewind %s"), Dodger->TryRewind() ? TEXT("done") : TEXT("refused")); return true;
	case 83: case 84: case 85: case 86:
		if (UDodgeSettingsSubsystem* Settings = UDodgeSettingsSubsystem::Find(this))
		{
			FDodgeSettingsData Data = Settings->GetData();
			Data.CameraStyle = static_cast<uint8>(Action - 83);
			Settings->SetData(Data); // A showcase run: applied, never saved.
		}
		return true;
	case 87: Press([](FDodgeMenuInput& Input) { Input.bDown = true; }); return true;
	case 88: Press([](FDodgeMenuInput& Input) { Input.bRight = true; }); return true;
	case 89:
		if (UDodgeSettingsSubsystem* Settings = UDodgeSettingsSubsystem::Find(this))
		{
			FDodgeSettingsData Data = Settings->GetData();
			Data.bShowFPS = true;
			Settings->SetData(Data);
		}
		return true;
	case 90: Press([](FDodgeMenuInput& Input) { Input.bConfirm = true; }); return true;
	case 92: Press([](FDodgeMenuInput& Input) { Input.bLeft = true; }); return true;
	case 68:
		// -DodgeUIClear ends with the level cleared, otherwise with the last hit.
		if (FParse::Param(FCommandLine::Get(), TEXT("DodgeUIClear")))
		{
			GameMode->ShowcaseClearLevel();
		}
		else
		{
			Dodger->ShowcaseHit(-FVector::RightVector * 1800.f, true);
		}
		return true;
	default: return false;
	}
}

bool ADodgePlayerController::IsFocusUnlimited() const
{
	const ADodgeGameMode* GameMode = GetWorld() ? GetWorld()->GetAuthGameMode<ADodgeGameMode>() : nullptr;
	return GameMode && GameMode->IsPractice() && GameMode->GetPracticeOptions().bUnlimitedFocus;
}
