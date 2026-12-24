// How the floor under James changes the way he moves: level 2's snow and ice, and the Ice Skates power-up.
// Every number of that feel lives in this file and DodgeSurface.cpp, so it is tuned in one place. Level 1 (and the
// stand dodges everywhere) use Wood(), which is exactly the character's own movement settings: nothing changes there.
#pragma once

#include "CoreMinimal.h"

/** One footing: what the character movement and the ground moves become on it. */
struct FDodgeFooting
{
	// ---- Running (CharacterMovement) ----
	/** GroundFriction: how fast he changes direction (lower carries momentum through turns). Wood 8. */
	float GroundFriction = 8.f;
	/** BrakingDecelerationWalking, cm/s^2, when the stick is let go (lower skids farther). Wood 4000. */
	float BrakingDeceleration = 4000.f;
	/** MaxAcceleration x this (a touch slower to get going on snow). */
	float AccelerationScale = 1.f;
	/** RotationRate yaw, deg/s: how fast the body turns to face his run (lower reads as carving). Wood 900. */
	float RotationRate = 900.f;
	/** MaxWalkSpeed x this (the skates). */
	float RunScale = 1.f;

	// ---- Ground moves (slide, roll, the capoeira duck) ----
	/** Their distance x this. */
	float GroundMoveTravel = 1.f;
	/** Their length x this (the clip plays that much slower, a longer glide rather than a faster one). */
	float GroundMoveTime = 1.f;
	/** From this part of the move on (0..1) its speed eases down to TailFloor x, so it glides out instead of
	 *  stopping dead; the travel is kept (the speed is scaled to make up for the tail). 1: no tail. */
	float TailStart = 1.f;
	float TailFloor = 1.f;

	// ---- The rest ----
	/** The moonwalk glide's distance x this. */
	float GlideTravel = 1.f;
	/** A hard landing skids along his momentum: cm of skid per 1000 cm/s of speed he landed with. */
	float LandingSkid = 0.f;
	/** Snow spray behind slides, rolls, skids and landings (0: none, 1: full). */
	float Spray = 0.f;

	static FDodgeFooting Blend(const FDodgeFooting& A, const FDodgeFooting& B, float Alpha);
};

namespace DodgeFooting
{
	/** Level 1's floor (and the stand dodges): the character's own settings. */
	const FDodgeFooting& Wood();
	/** Level 2's packed snow. */
	const FDodgeFooting& Snow();
	/** Level 2's ice patches. */
	const FDodgeFooting& Ice();
	/** On the Ice Skates power-up (anywhere on level 2: he is on blades, the patches make no odds). */
	const FDodgeFooting& Skates();

	/** The skates' run speed with Super Speed on top is capped at this x his normal run. */
	constexpr float MaxCombinedRunScale = 1.8f;

	/** The footing for a level, a spot on the floor and whether he is skating. */
	FDodgeFooting For(int32 Level, const FVector& Feet, bool bSkating);

	/** One ice patch on level 2: a wobbly ellipse; a patch is two or three of them overlapping. */
	struct FIceShape
	{
		FVector2D Centre;
		FVector2D Radii;
		float YawDegrees = 0.f;
		/** How much the edge wobbles (0..0.2) and its phase, so no two shapes match. */
		float Wobble = 0.1f;
		float Phase = 0.f;
	};
	TConstArrayView<FIceShape> IceShapes();
	/** The shape's edge, distance from its centre, at an angle in its own frame (radians). */
	float ShapeRadius(const FIceShape& Shape, float LocalAngle);
	/** How far into level 2's ice a spot is: 0 on snow, 1 well inside a patch (softened over the last ~20 cm). */
	float IceAt(const FVector& Location);

	/**
	 * The speed multiplier of a ground move at T (0..1 of it): its travel and time scales and the ease-out tail,
	 * so that the whole move covers exactly GroundMoveTravel x its usual distance. StartSpeed/EndSpeed are the move's
	 * own speed profile (the slide slows from 1300 to 550; the roll is flat), which weights the tail.
	 * TimeScale is the GroundMoveTime the move was started with (its length is fixed then).
	 */
	float GroundMoveSpeedScale(const FDodgeFooting& Footing, float TimeScale, float T, float StartSpeed, float EndSpeed);

	/** How far he slides to a stop from Speed with the stick let go, cm (the CharacterMovement braking model). */
	float StopDistance(const FDodgeFooting& Footing, float Speed);

	/** Checks for -DodgeProfileSelfTest: level 1 is untouched, level 2 slides farther, ice farther still, the skates. */
	void RunSelfTest(int32& Checks, TArray<FString>& Failures);
}
