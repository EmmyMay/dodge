#pragma once

#include "CoreMinimal.h"

class ADodgePlayerController;
class ADodgeCharacter;
class USoundBase;

/**
 * Trailer recordings (development only). Nothing in here does anything unless -DodgeAutopilot is on the command line,
 * and every hook into the game is a single call that returns at once without it.
 *
 * The autopilot plays a round by itself: each frame it reads the weapons in the air and the icicles' rings, and picks
 * a dodge from the real poses of every move (recorded once by -DodgeAutopilotCalibrate: the bones of the body, frame
 * by frame), so it knows where his head, hands and feet will be when each weapon goes by. It grabs power-ups, saves
 * every frame as a PNG, and logs every sound and the music's layers so the soundtrack can be mixed offline (the
 * recordings run with -nosound).
 *
 *   -DodgeAutopilot                 play by itself (god mode, so a mistimed dodge never ends the take)
 *   -DodgeAutopilotCalibrate        with -DodgeAutopilot: record every move's pose into the table file, then quit
 *   -DodgeAutopilotTable=path       the pose table (written by calibrate, read when playing)
 *   -DodgeLogDir=path               where the logs go (sounds.csv, frames.csv, autopilot.csv) and, if recording, frames
 *   -DodgeRecordAt=seconds          start saving frames at this round time (game seconds since the round began)
 *   -DodgeRecordFrames=N            stop after N frames (default: about a second after the level-clear celebration)
 *   -DodgeTrailerDirect             directed extras: a Shadow Clone and a Kick Back power-up dropped near him in wave 2
 *   -DodgeTrailerCard               no round: the title's attract screen with the clips' end-card text, recorded
 *   -DodgeAutopilotSkates           level 2: Ice Skates dropped in front of him 4 s into each wave
 *   -DodgeTrailerIce                level 2: skates 1.5 s into each wave; on them he carves a slalom between dodges,
 *                                   favours the moves that score CARVE and plants for a hockey stop as they run out;
 *                                   he leaves the other power-ups alone, and off them likes the slides and rolls
 *   -DodgeTrailerStand              favours the standing dodges and leaves the power-ups alone
 *   -DodgeTrailerCamera=N           the take's camera style (0 classic, 1 close action, 2 tactical, 3 cinematic)
 *   -DodgeWarmup=seconds            real seconds to wait before the round (shaders, streaming); default 6
 *
 * The trailer (24 Dec 2026):
 *   -DodgeTrailerCleanHUD           clean frames: none of the play HUD (score, lives, clock, power cards, feed, arrows,
 *                                   labels, banners, hints); the level-clear celebration without its score, NEW BEST
 *                                   or CONTINUE. The cinema bars and the screen effects stay
 *   -DodgeTrailerCallouts           with the clean HUD: the move names and the tiered titles (PERFECT DODGE) still
 *                                   pop up over him, without their points
 *   -DodgeTrailerPowers=list        power-ups dropped in front of him on cue: wave:seconds:power, comma separated
 *                                   (wave counted from 1; power clone, kick, speed, thunder, cloud, still, shield,
 *                                   skates). With it he also uses Cloud Step: a second jump at the top of a leap
 *   -DodgeTrailerBeauty=N           with -DodgeTrailerCard: the first N recorded frames show the title camera's drift
 *                                   with no title at all (a beauty shot), then the logo drops in
 *   -DodgeTrailerCamStyle=p:a:f:y:h a custom camera for the take: pitch, arm (cm), FOV, yaw, aim height (cm)
 *   -DodgeTrailerOrbit=p:a:f:y:r:h  with -DodgeTrailerBeauty: the beauty frames orbit him instead of the title drift:
 *                                   pitch, arm, FOV, start yaw, degrees per second, aim height
 *   -DodgeTrailerLogoOnly           with -DodgeTrailerCard: only the logo and its seal (no level line, tagline, end line
 *                                   or credits; the edit adds its own text)
 */
namespace DodgeAutopilot
{
	bool IsEnabled();
	/** -DodgeTrailerCard: the title screen shows the end card's lines instead of PRESS ANY BUTTON and the credits. */
	bool IsEndCard();
	/** -DodgeTrailerCleanHUD: no play HUD (see above). False without -DodgeAutopilot. */
	bool IsCleanHUD();
	/** -DodgeTrailerCallouts: with the clean HUD, the over-the-head move names and tiered titles still show. */
	bool ShowCallouts();
	/** The title screen draws nothing this frame (-DodgeTrailerBeauty's opening frames). */
	bool HideTitle();
	/** -DodgeTrailerLogoOnly: the end card's title draws only the logo and the seal. */
	bool IsLogoOnly();

	/** Plays this frame instead of the player's input (ADodgePlayerController::PlayerTick). */
	void Tick(ADodgePlayerController* Controller, ADodgeCharacter* Dodger, float RealDeltaSeconds);

	/**
	 * The clock the on-screen text and a few cooldowns fade by: FPlatformTime::Seconds() normally (unchanged), the
	 * fixed-step app clock while the autopilot runs, so saving frames slowly does not make the text vanish early.
	 */
	double RealSeconds();

	/** One sound the game plays (after its take and pitch are picked); Location null for 2D sounds. */
	void LogSound(const UObject* WorldContext, const USoundBase* Sound, float Volume, float Pitch, const FVector* Location);
	/** The music's layer volumes this frame (already times its master), how muffled it is and its low-pass. */
	void LogMusic(const float* Volumes, int32 Count, float Master, float Muffle, float LowPassHz);
	/** A music layer started playing (its loop starts now). */
	void NoteMusicStart(int32 Layer);
}
