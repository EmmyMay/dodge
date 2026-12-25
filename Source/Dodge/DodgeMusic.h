#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DodgeMusic.generated.h"

class UAudioComponent;
class USoundWave;

/**
 * The score: layered loops that build as the round gets harder (made by Tools/make_music.py, in /Game/Dodge/Music).
 *
 *   Bed      a low drone with a shakuhachi-like flute now and then: the title, the breathers, under everything.
 *   Pulse    a soft taiko heartbeat: in from the first wave.
 *   Koto     a koto ostinato: in as the waves get harder.
 *   Drums    the full taiko ensemble: in for the hard part.
 *   Tension  shime-daiko sixteenths and a high held tone: the final wave only.
 *   Calm     slow koto and drone: after a game over.
 *
 * Pulse, Koto, Drums and Tension are the same length and start together when a round starts, so they stay in time;
 * each is faded in and out by the intensity (the wave's difficulty, the weapons in the air, the score multiplier).
 * The victory ducks it all; bullet time and Focus muffle it. Big moments (a perfect dodge, a double dodge, a power-up,
 * RETURN TO SENDER, a wave clear) dip it by 2 to 5 dB for a moment, so their sounds stand out: it reads the score
 * keeper's events, so nothing has to call it. With nothing else playing (the title, the results, a game over) the
 * bed and the calm take are lifted (SoloBoost): alone at full level they measured -31 LUFS, 6 to 7 dB under a hard
 * wave. It plays on the settings page's music sound class at the music volume.
 * Level 2 has its own colder takes (_L2) when they exist. Spawned by ADodgeCharacter::StartMusic.
 */
UCLASS()
class DODGE_API ADodgeMusic : public AActor
{
	GENERATED_BODY()

public:
	ADodgeMusic();

	virtual void Tick(float DeltaSeconds) override;

	enum ELayer : uint8 { Bed, Pulse, Koto, Drums, Tension, Calm, LayerCount };

	/** How loud the whole score is before the player's music volume (0 to 1). */
	static constexpr float BaseVolume = 0.62f;
	/** The lift for the bed and the calm take when they play alone (title, results, game over): +6.8 dB, so the title
	 *  sits at about -24 LUFS, level with a hard wave's full mix instead of 6 to 7 dB under it. */
	static constexpr float SoloBoost = 2.2f;

	/** The round's intensity now, 0 (calm) to 1 (the end of the final wave, weapons everywhere). */
	float GetIntensity() const { return Intensity; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAudioComponent>> Players;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USoundWave>> Waves;

	float Volume[LayerCount] = {};
	float Intensity = 0.f;
	/** 0 to 1: how muffled it is (bullet time, Focus). */
	float MuffleBlend = 0.f;
	bool bRhythmStarted = false;
	bool bCalmStarted = false;
	float LogClock = 0.f;
	/** The big-moment dip: the gain it is heading for (1 = none), how long it holds there, and the gain now. */
	float DuckTarget = 1.f;
	float DuckHold = 0.f;
	float DuckGain = 1.f;
	/** The newest score event already looked at (events carry a serial that restarts each round). */
	int32 DuckSerial = -1;
	/** What each layer's audio component was last told (negative: not yet), so unchanged values aren't sent again:
	 *  each setter is a command to the audio thread, and six layers x three setters ran every frame. */
	float AppliedVolume[LayerCount] = { -1.f, -1.f, -1.f, -1.f, -1.f, -1.f };
	float AppliedLowPass[LayerCount] = { -1.f, -1.f, -1.f, -1.f, -1.f, -1.f };
	int8 AppliedFilter[LayerCount] = { -1, -1, -1, -1, -1, -1 };

	void StartRhythm();
	/** Looks at new score events and starts a dip for the big ones; then moves DuckGain along. */
	void UpdateDuck(const class ADodgeGameMode* GameMode, float RealDelta);
	/** Sends a layer's volume and low-pass to its audio component, skipping changes under about 1%. */
	void ApplyLayer(int32 Layer, float NewVolume, bool bFilter, float LowPass);
	/** The player's music volume from the settings page (music x master; 1 without the settings). */
	float GetPlayerMusicVolume() const;
};
