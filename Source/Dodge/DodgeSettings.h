#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "DodgeSettings.generated.h"

class USoundClass;
class USoundMix;

/**
 * The player's options: camera style, camera shake, field of view, the three volumes, vibration, button prompts,
 * bullet time, graphics quality and the frame-rate counter. Kept in their own save slot ("DodgeSettings"), loaded
 * when the game starts and applied at once; every change is applied and saved straight away.
 *
 * Showcase and lab runs (-DodgeShowcase, -DodgeAnimLab) always use the defaults and never write the save.
 *
 * Reading them from other code:
 *   UDodgeSettingsSubsystem::GetMusicVolume(this)   0..1, the music slider times the master slider is
 *   UDodgeSettingsSubsystem::GetEffectiveMusicVolume(this)   what music should play at.
 *   UDodgeSettingsSubsystem::Get(this)              the whole set (defaults if there is no game instance).
 *   UDodgeSettingsSubsystem::GetRevision(this)      goes up by one on every change: poll it to notice changes,
 *   or bind UDodgeSettingsSubsystem::Find(this)->OnChanged.
 *
 * Volumes: master x sound effects is applied here to the engine's default sound class (and its children) through a
 * sound mix. Music should not play on that class, or the effects slider turns it down too: give the music's audio
 * component GetMusicSoundClass() as its SoundClassOverride, and multiply its volume by GetEffectiveMusicVolume().
 */

/** How the camera frames the arena. */
UENUM()
enum class EDodgeCameraStyle : uint8
{
	Classic,     // The default: high three-quarter view.
	CloseAction, // Lower and nearer, behind the shoulder; bigger push-in on moves.
	Tactical,    // High and wide: every ninja on screen.
	Cinematic,   // Low, angled a little to the side, a long lens; the biggest push on dodge moments.
	Count UMETA(Hidden),
};

/** The numbers behind a camera style (see UDodgeSettingsSubsystem::GetCameraStyle). */
struct FDodgeCameraStyleInfo
{
	/** Degrees down (negative), distance (cm), field of view (degrees), turn round the player (degrees). */
	float Pitch = -40.f;
	float Arm = 1250.f;
	float FOV = 65.f;
	float Yaw = 0.f;
	/** How far moves (0.2 by default) and dodge moments (1 by default) push the camera in. */
	float MovePush = 0.2f;
	float DodgePush = 1.f;
	/** How far the camera leads the way the player runs (1 = the default). */
	float Lead = 1.f;
	/** How high over the feet the camera aims (cm). */
	float AimHeight = 96.f;
	/** Sideways shift of the camera, cm (positive: the camera moves right, the player sits left of centre). */
	float Side = 0.f;
};

UENUM()
enum class EDodgeButtonPrompts : uint8
{
	Auto,        // Whatever was touched last.
	Keyboard,
	PlayStation,
	Count UMETA(Hidden),
};

UENUM()
enum class EDodgeGraphicsQuality : uint8
{
	High,        // As the game ships: nothing is changed.
	Balanced,    // Softer shadows and reflections, slightly lower resolution (upscaled).
	Performance, // Lowest effects, lower resolution: for a steady frame rate.
	Count UMETA(Hidden),
};

/** How the game's window is shown. */
UENUM()
enum class EDodgeDisplayMode : uint8
{
	Fullscreen,  // The default: the whole screen, at the display's own resolution (borderless; on a Mac its own Space).
	Windowed,    // A window three quarters of the screen, that can be moved and resized.
	Count UMETA(Hidden),
};

/** Every option, as saved. Volumes 0..1. */
USTRUCT()
struct FDodgeSettingsData
{
	GENERATED_BODY()

	UPROPERTY() uint8 CameraStyle = 0;
	/** 0 off, 1 low, 2 normal, 3 high. */
	UPROPERTY() uint8 CameraShake = 2;
	/** Added to the style's field of view, degrees (-10..10). */
	UPROPERTY() int32 FieldOfViewOffset = 0;
	UPROPERTY() float MasterVolume = 1.f;
	UPROPERTY() float MusicVolume = 0.8f;
	UPROPERTY() float SfxVolume = 1.f;
	UPROPERTY() bool bVibration = true;
	UPROPERTY() uint8 ButtonPrompts = 0;
	/** The dodge-moment slow motion (off for players who find it disorienting). */
	UPROPERTY() bool bBulletTime = true;
	UPROPERTY() uint8 Graphics = 0;
	UPROPERTY() bool bShowFPS = false;
	/** EDodgeDisplayMode. Saves from before this option load as 0, fullscreen. */
	UPROPERTY() uint8 DisplayMode = 0;

	EDodgeCameraStyle GetCameraStyle() const { return static_cast<EDodgeCameraStyle>(FMath::Min<uint8>(CameraStyle, uint8(EDodgeCameraStyle::Count) - 1)); }
	EDodgeButtonPrompts GetButtonPrompts() const { return static_cast<EDodgeButtonPrompts>(FMath::Min<uint8>(ButtonPrompts, uint8(EDodgeButtonPrompts::Count) - 1)); }
	EDodgeDisplayMode GetDisplayMode() const { return static_cast<EDodgeDisplayMode>(FMath::Min<uint8>(DisplayMode, uint8(EDodgeDisplayMode::Count) - 1)); }
	EDodgeGraphicsQuality GetGraphics() const { return static_cast<EDodgeGraphicsQuality>(FMath::Min<uint8>(Graphics, uint8(EDodgeGraphicsQuality::Count) - 1)); }
	/** Camera shake strength as a multiplier: 0, 0.45, 1, 1.6. */
	float GetShakeScale() const;
};

UCLASS()
class DODGE_API UDodgeSettingsSave : public USaveGame
{
	GENERATED_BODY()

public:
	UPROPERTY() int32 Version = 1;
	UPROPERTY() FDodgeSettingsData Data;
};

DECLARE_MULTICAST_DELEGATE(FOnDodgeSettingsChanged);

UCLASS()
class DODGE_API UDodgeSettingsSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	static constexpr const TCHAR* SlotName = TEXT("DodgeSettings");

	/** The subsystem, or null (no world, no game instance). */
	static UDodgeSettingsSubsystem* Find(const UObject* WorldContext);
	/** The settings in force, or the defaults when there is no subsystem. */
	static const FDodgeSettingsData& Get(const UObject* WorldContext);
	static int32 GetRevision(const UObject* WorldContext);

	// ---- Volumes, 0..1 ----
	static float GetMasterVolume(const UObject* WorldContext);
	static float GetMusicVolume(const UObject* WorldContext);
	static float GetSfxVolume(const UObject* WorldContext);
	/** Music x master: what music should play at. */
	static float GetEffectiveMusicVolume(const UObject* WorldContext) { return GetMusicVolume(WorldContext) * GetMasterVolume(WorldContext); }
	/** A sound class of its own for music, outside the default class the effects slider turns down. */
	static USoundClass* GetMusicSoundClass(const UObject* WorldContext);

	static bool IsVibrationEnabled(const UObject* WorldContext) { return Get(WorldContext).bVibration; }
	static bool IsBulletTimeEnabled(const UObject* WorldContext) { return Get(WorldContext).bBulletTime; }
	static float GetShakeScale(const UObject* WorldContext) { return Get(WorldContext).GetShakeScale(); }

	/** The numbers for a camera style. */
	static FDodgeCameraStyleInfo GetCameraStyle(EDodgeCameraStyle Style);
	static const TCHAR* GetCameraStyleName(EDodgeCameraStyle Style);

	const FDodgeSettingsData& GetData() const { return Data; }
	/** Replaces the settings, applies them and saves (unless this is a showcase run). */
	void SetData(const FDodgeSettingsData& NewData);
	/** Back to the defaults (applied and saved). */
	void ResetToDefaults() { SetData(FDodgeSettingsData()); }
	int32 GetRevisionNumber() const { return Revision; }

	/** Applies the audio and graphics settings to the current world (called on every map load too). */
	void ApplyAll();

	FOnDodgeSettingsChanged OnChanged;

	/** -DodgeShowcase / -DodgeAnimLab: defaults only, never saved. */
	bool IsShowcaseRun() const { return bShowcaseRun; }

private:
	void ApplyAudio();
	void ApplyGraphics();
	/**
	 * Fullscreen or windowed. Applied once when the first map loads and on every change from the settings page; not
	 * at map loads after that, so a switch made with Option+Enter or F11 lasts until the next launch. A launch with
	 * -windowed, -fullscreen or -ResX= (test and capture runs), and showcase or autopilot runs, keep the window they asked for.
	 */
	void ApplyDisplay(bool bUserChange);
	void Save();
	void HandlePostLoadMap(UWorld* World);

	FDodgeSettingsData Data;
	int32 Revision = 1;
	bool bShowcaseRun = false;
	/** The window was set on the command line (see ApplyDisplay). */
	bool bDisplayFromCommandLine = false;
	bool bDisplayApplied = false;
	FDelegateHandle PostLoadMapHandle;

	UPROPERTY(Transient)
	TObjectPtr<USoundMix> VolumeMix;

	UPROPERTY(Transient)
	TObjectPtr<USoundClass> MusicClass;

	/** The graphics values before Dodge changed any (what HIGH puts back). */
	TMap<FString, FString> OriginalGraphics;
	bool bGraphicsTouched = false;
};
