#include "DodgeSettings.h"
#include "DodgeProfile.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameUserSettings.h"
#include "Widgets/SWindow.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "AudioDeviceManager.h"
#include "Sound/AudioSettings.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	const FDodgeSettingsData& Defaults()
	{
		static const FDodgeSettingsData Data;
		return Data;
	}

	/** The console variables each graphics level sets ("" = put back what it was before Dodge changed it). */
	struct FGraphicsCVar
	{
		const TCHAR* Name;
		const TCHAR* Balanced;
		const TCHAR* Performance;
	};
	// Anti-aliasing quality is left alone on purpose: changing it would reapply its group and undo the TSR history
	// setting StyleLighting makes for the frame rate. Global illumination stays on (Lumen) so the light looks the same.
	const FGraphicsCVar GraphicsCVars[] = {
		{ TEXT("sg.ShadowQuality"), TEXT("2"), TEXT("1") },
		{ TEXT("sg.ReflectionQuality"), TEXT("2"), TEXT("1") },
		{ TEXT("sg.PostProcessQuality"), TEXT("2"), TEXT("1") },
		{ TEXT("sg.EffectsQuality"), TEXT("2"), TEXT("1") },
		{ TEXT("sg.FoliageQuality"), TEXT("2"), TEXT("1") },
		{ TEXT("sg.ShadingQuality"), TEXT("2"), TEXT("1") },
		{ TEXT("r.ScreenPercentage"), TEXT("83"), TEXT("67") },
	};
}

namespace
{
	/** Every option inside its range (a bad or hand-edited save, or a slider out of bounds). */
	void SanitizeSettings(FDodgeSettingsData& Data)
	{
		const FDodgeSettingsData& Default = Defaults();
		auto Volume = [](float Value, float Fallback) { return FMath::IsFinite(Value) ? FMath::Clamp(Value, 0.f, 1.f) : Fallback; };
		Data.CameraStyle = FMath::Min<uint8>(Data.CameraStyle, uint8(EDodgeCameraStyle::Count) - 1);
		Data.CameraShake = FMath::Min<uint8>(Data.CameraShake, 3);
		Data.FieldOfViewOffset = FMath::Clamp(Data.FieldOfViewOffset, -10, 10);
		Data.MasterVolume = Volume(Data.MasterVolume, Default.MasterVolume);
		Data.MusicVolume = Volume(Data.MusicVolume, Default.MusicVolume);
		Data.SfxVolume = Volume(Data.SfxVolume, Default.SfxVolume);
		Data.ButtonPrompts = FMath::Min<uint8>(Data.ButtonPrompts, uint8(EDodgeButtonPrompts::Count) - 1);
		Data.Graphics = FMath::Min<uint8>(Data.Graphics, uint8(EDodgeGraphicsQuality::Count) - 1);
		Data.DisplayMode = FMath::Min<uint8>(Data.DisplayMode, uint8(EDodgeDisplayMode::Count) - 1);
	}

	/**
	 * The saved settings, if the slot holds a readable save. Files are written in the profile's checked envelope;
	 * one from before the envelope (no magic number) is still read the old way, once, and rewritten on the next save.
	 */
	bool LoadSettingsSlot(const TCHAR* Slot, FDodgeSettingsData& Out)
	{
		TArray<uint8> File;
		if (!UGameplayStatics::LoadDataFromSlot(File, Slot, 0))
		{
			return false;
		}
		TArray<uint8> Payload;
		FString Reason;
		const UDodgeSettingsSave* Saved = nullptr;
		if (DodgeSaveEnvelope::Unwrap(File, Payload, Reason))
		{
			Saved = Cast<UDodgeSettingsSave>(UGameplayStatics::LoadGameFromMemory(Payload));
		}
		else if (!DodgeSaveEnvelope::HasEnvelope(File))
		{
			Saved = Cast<UDodgeSettingsSave>(UGameplayStatics::LoadGameFromMemory(File));
		}
		if (!Saved)
		{
			UE_LOG(LogTemp, Warning, TEXT("Dodge settings: %s is damaged (%s); using the defaults"), Slot,
				Reason.IsEmpty() ? TEXT("not a settings save") : *Reason);
			return false;
		}
		Out = Saved->Data;
		return true;
	}
}

float FDodgeSettingsData::GetShakeScale() const
{
	static const float Scales[] = { 0.f, 0.45f, 1.f, 1.6f };
	return Scales[FMath::Min<int32>(CameraShake, 3)];
}

// ---- Access ----------------------------------------------------------------------------------------

UDodgeSettingsSubsystem* UDodgeSettingsSubsystem::Find(const UObject* WorldContext)
{
	const UWorld* World = GEngine && WorldContext ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	const UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
	return GameInstance ? GameInstance->GetSubsystem<UDodgeSettingsSubsystem>() : nullptr;
}

const FDodgeSettingsData& UDodgeSettingsSubsystem::Get(const UObject* WorldContext)
{
	const UDodgeSettingsSubsystem* Settings = Find(WorldContext);
	return Settings ? Settings->Data : Defaults();
}

int32 UDodgeSettingsSubsystem::GetRevision(const UObject* WorldContext)
{
	const UDodgeSettingsSubsystem* Settings = Find(WorldContext);
	return Settings ? Settings->Revision : 0;
}

float UDodgeSettingsSubsystem::GetMasterVolume(const UObject* WorldContext) { return FMath::Clamp(Get(WorldContext).MasterVolume, 0.f, 1.f); }
float UDodgeSettingsSubsystem::GetMusicVolume(const UObject* WorldContext) { return FMath::Clamp(Get(WorldContext).MusicVolume, 0.f, 1.f); }
float UDodgeSettingsSubsystem::GetSfxVolume(const UObject* WorldContext) { return FMath::Clamp(Get(WorldContext).SfxVolume, 0.f, 1.f); }

USoundClass* UDodgeSettingsSubsystem::GetMusicSoundClass(const UObject* WorldContext)
{
	UDodgeSettingsSubsystem* Settings = Find(WorldContext);
	return Settings ? Settings->MusicClass.Get() : nullptr;
}

FDodgeCameraStyleInfo UDodgeSettingsSubsystem::GetCameraStyle(EDodgeCameraStyle Style)
{
	FDodgeCameraStyleInfo Info; // Classic: pitch -40, arm 1250, FOV 65.
	switch (Style)
	{
	case EDodgeCameraStyle::CloseAction:
		Info.Pitch = -24.f;
		Info.Arm = 860.f;
		Info.FOV = 70.f;
		Info.MovePush = 0.3f;
		Info.DodgePush = 0.5f;
		Info.Lead = 1.5f;
		Info.AimHeight = 120.f;
		break;
	case EDodgeCameraStyle::Tactical:
		Info.Pitch = -60.f;
		Info.Arm = 2300.f;
		Info.FOV = 60.f;
		Info.MovePush = 0.06f;
		Info.DodgePush = 0.45f;
		Info.Lead = 0.5f;
		Info.AimHeight = 60.f;
		break;
	case EDodgeCameraStyle::Cinematic:
		Info.Pitch = -17.f;
		Info.Arm = 1250.f;
		Info.FOV = 52.f;
		Info.Yaw = 16.f;
		Info.MovePush = 0.28f;
		Info.DodgePush = 0.85f;
		Info.Lead = 1.2f;
		Info.AimHeight = 110.f;
		break;
	default:
		break;
	}
	return Info;
}

const TCHAR* UDodgeSettingsSubsystem::GetCameraStyleName(EDodgeCameraStyle Style)
{
	switch (Style)
	{
	case EDodgeCameraStyle::CloseAction: return TEXT("CLOSE ACTION");
	case EDodgeCameraStyle::Tactical: return TEXT("TACTICAL");
	case EDodgeCameraStyle::Cinematic: return TEXT("CINEMATIC");
	default: return TEXT("CLASSIC");
	}
}

// ---- Life ------------------------------------------------------------------------------------------

void UDodgeSettingsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	const TCHAR* CommandLine = FCommandLine::Get();
	bShowcaseRun = FParse::Param(CommandLine, TEXT("DodgeShowcase")) || FCString::Stristr(CommandLine, TEXT("-DodgeAnimLab")) != nullptr
		|| FParse::Param(CommandLine, TEXT("DodgeAutopilot")); // The trailer autopilot: defaults, never saved.
	int32 ResX = 0;
	bDisplayFromCommandLine = FParse::Param(CommandLine, TEXT("windowed")) || FParse::Param(CommandLine, TEXT("fullscreen"))
		|| FParse::Value(CommandLine, TEXT("ResX="), ResX);

	if (!bShowcaseRun && UGameplayStatics::DoesSaveGameExist(SlotName, 0))
	{
		FDodgeSettingsData Loaded;
		if (LoadSettingsSlot(SlotName, Loaded))
		{
			Data = Loaded;
			SanitizeSettings(Data); // The same limits as a change on the settings page.
		}
	}
	UE_LOG(LogTemp, Display, TEXT("Dodge settings: camera %s, shake %d, fov %+d, volumes %.2f/%.2f/%.2f, graphics %d%s"),
		GetCameraStyleName(Data.GetCameraStyle()), Data.CameraShake, Data.FieldOfViewOffset, Data.MasterVolume, Data.MusicVolume, Data.SfxVolume,
		Data.Graphics, bShowcaseRun ? TEXT(" (showcase: defaults, not saved)") : TEXT(""));

	// Music's own class, so the effects slider does not touch it (see the header). A sound class made at run time
	// must be registered with the audio devices by hand: only loaded classes register themselves (in PostLoad), and
	// the devices already exist by now. Unregistered, every music voice logged "Unable to find sound class properties
	// for sound class DodgeMusicClass" on every audio frame (millions of log lines in a long session) and was mixed
	// without its class's properties.
	MusicClass = NewObject<USoundClass>(this, TEXT("DodgeMusicClass"));
	MusicClass->Properties.bIsMusic = true;
	if (FAudioDeviceManager* AudioDevices = GEngine ? GEngine->GetAudioDeviceManager() : nullptr)
	{
		AudioDevices->RegisterSoundClass(MusicClass);
	}

	PostLoadMapHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &UDodgeSettingsSubsystem::HandlePostLoadMap);
	ApplyGraphics();
}

void UDodgeSettingsSubsystem::Deinitialize()
{
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadMapHandle);
	Super::Deinitialize();
}

void UDodgeSettingsSubsystem::HandlePostLoadMap(UWorld* World)
{
	if (World && World->GetGameInstance() == GetGameInstance())
	{
		ApplyAll();
		if (!bDisplayApplied)
		{
			ApplyDisplay(false);
		}
	}
}

void UDodgeSettingsSubsystem::SetData(const FDodgeSettingsData& NewData)
{
	const bool bGraphicsChanged = NewData.Graphics != Data.Graphics;
	const bool bDisplayChanged = NewData.DisplayMode != Data.DisplayMode;
	Data = NewData;
	SanitizeSettings(Data);
	++Revision;
	ApplyAudio();
	if (bGraphicsChanged)
	{
		ApplyGraphics();
	}
	if (bDisplayChanged)
	{
		ApplyDisplay(true);
	}
	Save();
	OnChanged.Broadcast();
}

void UDodgeSettingsSubsystem::Save()
{
	if (bShowcaseRun)
	{
		return;
	}
	UDodgeSettingsSave* Saved = Cast<UDodgeSettingsSave>(UGameplayStatics::CreateSaveGameObject(UDodgeSettingsSave::StaticClass()));
	if (Saved)
	{
		// In the same checked envelope as the profile, so a damaged file is turned away rather than parsed.
		Saved->Data = Data;
		TArray<uint8> Payload;
		TArray<uint8> File;
		if (!UGameplayStatics::SaveGameToMemory(Saved, Payload) || !DodgeSaveEnvelope::Wrap(Payload, File)
			|| !UGameplayStatics::SaveDataToSlot(File, SlotName, 0))
		{
			UE_LOG(LogTemp, Warning, TEXT("Dodge settings: could not save %s"), SlotName);
		}
	}
}

// ---- Applying ---------------------------------------------------------------------------------------

void UDodgeSettingsSubsystem::ApplyAll()
{
	ApplyAudio();
	ApplyGraphics();
}

void UDodgeSettingsSubsystem::ApplyAudio()
{
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}
	USoundClass* Default = GetDefault<UAudioSettings>()->GetDefaultSoundClass();
	if (!Default)
	{
		return;
	}
	if (!VolumeMix)
	{
		VolumeMix = NewObject<USoundMix>(this, TEXT("DodgeVolumeMix"));
		FSoundClassAdjuster Adjuster;
		Adjuster.SoundClassObject = Default;
		Adjuster.VolumeAdjuster = 1.f;
		Adjuster.bApplyToChildren = true;
		VolumeMix->SoundClassEffects.Add(Adjuster);
		VolumeMix->FadeInTime = 0.f;
		VolumeMix->FadeOutTime = 0.f;
		VolumeMix->Duration = -1.f;
	}
	const float Volume = GetMasterVolume(this) * GetSfxVolume(this);
	VolumeMix->SoundClassEffects[0].VolumeAdjuster = Volume;
	// Pushed once per audio device (a map load keeps the device, so pop first to hold the count at one).
	UGameplayStatics::SetSoundMixClassOverride(World, VolumeMix, Default, Volume, 1.f, 0.05f, true);
	UGameplayStatics::PopSoundMixModifier(World, VolumeMix);
	UGameplayStatics::PushSoundMixModifier(World, VolumeMix);
}

void UDodgeSettingsSubsystem::ApplyDisplay(bool bUserChange)
{
	bDisplayApplied = true;
	if (!bUserChange && (bShowcaseRun || bDisplayFromCommandLine))
	{
		return;
	}
	UGameUserSettings* WindowSettings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	UGameViewportClient* Viewport = GEngine ? GEngine->GameViewport : nullptr;
	const TSharedPtr<SWindow> Window = Viewport ? Viewport->GetWindow() : nullptr;
	if (!WindowSettings || !Window.IsValid() || !FSlateApplication::IsInitialized())
	{
		return;
	}
	const bool bFullscreen = Data.GetDisplayMode() == EDodgeDisplayMode::Fullscreen;
	const EWindowMode::Type Want = bFullscreen ? EWindowMode::WindowedFullscreen : EWindowMode::Windowed;
	if (Window->GetWindowMode() == Want)
	{
		return; // Already so: a window the player sized stays that size.
	}
	const FIntPoint Desktop = WindowSettings->GetDesktopResolution();
	const FIntPoint Size = bFullscreen ? Desktop : FIntPoint(FMath::RoundToInt(Desktop.X * 0.75f), FMath::RoundToInt(Desktop.Y * 0.75f));
	WindowSettings->SetFullscreenMode(Want);
	WindowSettings->SetScreenResolution(Size);
	WindowSettings->ApplyResolutionSettings(false);
	UE_LOG(LogTemp, Display, TEXT("Dodge settings: display %s %dx%d"), bFullscreen ? TEXT("fullscreen") : TEXT("windowed"), Size.X, Size.Y);
}

void UDodgeSettingsSubsystem::ApplyGraphics()
{
	const EDodgeGraphicsQuality Quality = Data.GetGraphics();
	if (Quality == EDodgeGraphicsQuality::High && !bGraphicsTouched)
	{
		return; // As shipped: nothing to change or put back.
	}
	IConsoleManager& Console = IConsoleManager::Get();
	for (const FGraphicsCVar& Entry : GraphicsCVars)
	{
		IConsoleVariable* Variable = Console.FindConsoleVariable(Entry.Name);
		if (!Variable)
		{
			continue;
		}
		if (!OriginalGraphics.Contains(Entry.Name))
		{
			OriginalGraphics.Add(Entry.Name, Variable->GetString());
		}
		const FString Value = Quality == EDodgeGraphicsQuality::High ? OriginalGraphics[Entry.Name]
			: FString(Quality == EDodgeGraphicsQuality::Balanced ? Entry.Balanced : Entry.Performance);
		if (Variable->GetString() != Value)
		{
			Variable->Set(*Value, ECVF_SetByGameSetting);
		}
	}
	bGraphicsTouched = true;
	UE_LOG(LogTemp, Display, TEXT("Dodge settings: graphics %d applied"), static_cast<int32>(Quality));
}
