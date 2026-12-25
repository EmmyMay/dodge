#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;
class UMaterialInstanceDynamic;
class UStaticMesh;

/**
 * The arena-look pass (Dec 2026): how the throwers and their pedestals look on each level, kept apart from their
 * behaviour (DodgeLauncher.cpp) and from the set (DodgeGameModeArena.cpp, DodgeArenaSnow.cpp).
 *
 * Pedestals are the generated Temple_Pedestal (level 1: carved granite, gold-leaf panels, red lacquer top) and
 * Temple_PedestalSnow (level 2: weathered stone under snow, icicles), made by Tools/make_arena_look.py. Each slot's
 * material is made once per level and shared by every pedestal.
 *
 * Ninjas: M_DodgeNinja (Tools/make_arena_look_materials.py) recolours the Mixamo suit's two cloth tones, so the eight
 * throwers come in ranks with their own colours, sizes, stances and idle tempo.
 */
namespace DodgeArenaLook
{
	/** False with -DodgeNoArenaLook: the old block pedestals, identical ninjas and the bare court (for A/B timing). */
	bool IsEnabled();
	/**
	 * The second look pass (Dec 2026): level 1's paving without its visible repeat (M_DodgeCourtFloor), level 2's
	 * edge made to read (a swept dark border, darker kerb, lamps on the fence posts) and the masters' gold-trimmed
	 * plinth (Temple_PedestalMaster). False with -DodgeArenaLookV1 (the first pass as it was, for A/B) or when the
	 * arena look is off.
	 */
	bool IsSecondPass();

	/** Level 1's paving slots (Field, Path) in the second pass: the court floor material for the slot, else null
	 *  (the caller keeps its own). Shared, made once. */
	UMaterialInterface* CourtFloorSurface(FName Slot);

	/** One rank of thrower. */
	struct FNinjaLook
	{
		const TCHAR* Name = TEXT("");
		/** False keeps the model's own indigo suit. */
		bool bRecolor = true;
		/** Stands on a black-lacquered plinth (level 1's masters) instead of the oxblood one. */
		bool bMasterPlinth = false;
		FLinearColor Suit = FLinearColor::Black;
		FLinearColor Strap = FLinearColor::Black;
		float Sheen = 0.f;
		/** Size against the model (1 = as imported), how fast its idle runs, and how it carries itself: degrees the
		 *  chest leans back (negative: forward, a crouch). */
		float Scale = 1.f;
		float IdleRate = 1.f;
		float Posture = 0.f;
	};

	/** The look for the thrower at Slot (0..7, counted round the ring the way ADodgeGameMode::SpawnLaunchers places them). */
	const FNinjaLook& NinjaLookFor(int32 Level, int32 Slot);
	/** The ring slot nearest a world position (the launchers sit on a ring round the middle at 22.5 + 45 * N degrees). */
	int32 RingSlotAt(const FVector& Location);

	/** The thrower's material for that look (shared), or null when M_DodgeNinja is missing (the model's own is kept). */
	UMaterialInterface* NinjaMaterial(int32 Level, int32 Slot);

	/** The pedestal model for the level, or null (then the launcher keeps its old block pedestal). bMaster: level 1's
	 *  masters' plinth (second pass), or null when it is missing (then the caller uses the ordinary one). */
	UStaticMesh* PedestalMesh(int32 Level, bool bMaster = false);
	/** The material for one slot of the pedestal model (shared by all pedestals of the level), or null for "Band". */
	UMaterialInterface* PedestalSurface(int32 Level, FName Slot);
}
