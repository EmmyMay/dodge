// Level 2, the frozen pass: a small shrine high on the mountain on a winter night. Built at StartPlay, like level 1
// (DodgeGameModeArena.cpp), on the same footprint, so the play area, the floor height, the throwers' ring, the camera
// and the moves are all unchanged. The pieces are made by Tools/make_snow.py (geometry) and
// Tools/make_snow_materials.py (materials) into /Game/Dodge/Level2; level 1's walls, land, forest and mountains are
// reused, dressed in snow, and the Fab props (stairs, roof kit, torii, lanterns, boulders) get snowy materials made
// from their own photographed maps.
#include "DodgeGameMode.h"
#include "DodgeAmbience.h"
#include "DodgeCharacter.h"
#include "DodgeFX.h"
#include "DodgeHUD.h"
#include "DodgePlayerController.h"
#include "DodgeIcicle.h"
#include "DodgeLauncher.h"
#include "DodgeArenaLook.h"
#include "DodgeShadowClone.h"
#include "DodgeSurface.h"
#include "ProceduralMeshComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PointLight.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/HUD.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UObject/UObjectIterator.h"

namespace
{
	/** How one material slot of level 2 looks. Plain slots use M_SnowLit, slots with Maps use M_SnowPBR (the
	 *  photographed maps at Maps + BaseColor/Normal/Roughness/AO), Ice uses M_Ice. The Snow* fields drive the snow
	 *  layer (see Tools/make_snow_materials.py). */
	struct FSnowSurface
	{
		const TCHAR* Slot = nullptr;
		FLinearColor Color = FLinearColor::Gray;
		float Roughness = 0.7f;
		float Metallic = 0.f;
		float Mottle = 0.f;
		float MottleScale = 300.f;
		float Detail = 0.f;
		float DetailScale = 220.f;
		float Glow = 0.f;
		const TCHAR* Maps = nullptr;
		float UVScale = 1.f;
		float Desaturation = 0.f;
		float Macro = 0.f;
		float VertexColor = 0.f;
		bool bTwoSided = false;
		float Snow = 1.f;
		float SnowSlope = 0.45f;
		float SnowNoise = 0.6f;
		float SnowNoiseScale = 220.f;
		float SnowThreshold = 0.35f;
		float SnowContrast = 5.f;
		float SnowCavity = 0.f;
		float SnowSparkle = 0.f;
		float SnowDriftNormal = 0.f;
		/** How far the mesh's vertex alpha thins the snow (0: not at all, 1: alpha 0 is bare). */
		float SnowVertexAlpha = 0.f;
		/** The Megascans snow scan's relief (SnowNormalStrength), how rough it is (times the scan's roughness map),
		 *  and its repeat in cm (the scan covers 2 x 2 m). */
		float SnowNormal = 0.7f;
		float SnowRough = 0.75f;
		float SnowTexScale = 200.f;
		/** Packed snow where the vertex alpha is low (a trodden path): smoother and a touch darker, never bare. */
		float SnowTrodden = 0.f;
		/** How much the surface's own normal map decides where snow settles (snow on the rocks' ledges). */
		float SnowDetail = 0.f;
		/** The snow's colour (the scan is normalised to its mean, so this is its albedo). */
		FLinearColor SnowColor = FLinearColor(0.86f, 0.9f, 0.98f);
		bool bIce = false;
		bool bCastShadow = true;
	};

	const TCHAR* const SnowStoneMaps = TEXT("/Game/Dodge/Fab/shrine_stone_floor/Textures/Japanese_Shrine_Stone_Floor_tmgnacudy_2K_");
	const TCHAR* const SnowWoodMaps = TEXT("/Game/Dodge/Fab/wooden_facade/Textures/Traditional_Japanese_Wooden_Facade_tlvkcfsn_2K_");
	const FLinearColor SnowWhite(0.86f, 0.9f, 0.98f);
	/** The play area's snow: a little brighter and less blue, so it reads clean from the game camera. */
	const FLinearColor SnowBright(0.95f, 0.97f, 1.f);
	const TCHAR* const SnowCliffMediumMaps = TEXT("/Game/Dodge/Fab/Level2/rock_cliff_medium/Textures/Tundra_Icelandic_Rock_Cliff_Volcanic_Medium_08_yh5rdel_Mid_2K_");
	const TCHAR* const SnowCliffLargeMaps = TEXT("/Game/Dodge/Fab/Level2/rock_cliff_large/Textures/Tundra_Icelandic_Rock_Cliff_Volcanic_Large_08_yh1ubby_Mid_2K_");
	const TCHAR* const SnowEmbankmentMaps = TEXT("/Game/Dodge/Fab/Level2/snow_embankment/Textures/Snow_Embankment_uhqffeyfa_Mid_2K_");
	const TCHAR* const SnowCliffMedium = TEXT("/Game/Dodge/Fab/Level2/rock_cliff_medium/Tundra_Icelandic_Rock_Cliff_Volcanic_Medium_08_yh5rdel_Mid.Tundra_Icelandic_Rock_Cliff_Volcanic_Medium_08_yh5rdel_Mid");
	const TCHAR* const SnowCliffLarge = TEXT("/Game/Dodge/Fab/Level2/rock_cliff_large/Tundra_Icelandic_Rock_Cliff_Volcanic_Large_08_yh1ubby_Mid.Tundra_Icelandic_Rock_Cliff_Volcanic_Large_08_yh1ubby_Mid");
	const TCHAR* const SnowEmbankment = TEXT("/Game/Dodge/Fab/Level2/snow_embankment/Snow_Embankment_uhqffeyfa_Mid.Snow_Embankment_uhqffeyfa_Mid");

	// Moonlit snow on cold blue-grey stone; dark cedar and rock; the shrine's lacquer and bronze; warm lamps.
	const FSnowSurface SnowSurfaces[] = {
		// The terrace: fresh snow (the Megascans Fresh Windswept Snow scan, from the snow layer) over the flagstones
		// everywhere. The mesh's vertex alpha (low on the path to the shrine and round the lanterns) no longer bares the
		// stone, which read as grey blotches from the game camera: it only packs the snow there (SnowTrodden).
		{ .Slot = TEXT("SnowFloor"), .Color = FLinearColor(1.6f, 1.7f, 1.9f), .Roughness = 0.7f, .Mottle = 0.12f, .MottleScale = 700.f,
			.Maps = SnowStoneMaps, .UVScale = 0.4f, .Desaturation = 0.85f, .Macro = 0.3f, .VertexColor = 1.f,
			.SnowSlope = 0.3f, .SnowNoise = 0.35f, .SnowNoiseScale = 90.f, .SnowThreshold = 0.3f, .SnowContrast = 3.5f,
			.SnowSparkle = 2.f, .SnowDriftNormal = 0.08f, .SnowVertexAlpha = 0.25f, .SnowNormal = 0.45f, .SnowTrodden = 0.9f,
			.SnowColor = SnowBright },
		{ .Slot = TEXT("Drift"), .Color = SnowWhite, .Roughness = 0.6f, .Mottle = 0.06f, .MottleScale = 400.f,
			.SnowSlope = -0.5f, .SnowNoise = 0.f, .SnowThreshold = 0.f, .SnowSparkle = 2.f, .SnowNormal = 0.6f, .SnowColor = SnowBright },
		{ .Slot = TEXT("Kerb"), .Color = FLinearColor(0.75f, 0.8f, 0.9f), .Roughness = 0.82f, .Maps = SnowStoneMaps, .UVScale = 0.9f,
			.Desaturation = 0.72f, .Macro = 0.3f, .VertexColor = 1.f, .SnowSlope = 0.5f, .SnowNoise = 0.5f, .SnowNoiseScale = 80.f,
			.SnowThreshold = 0.3f, .SnowCavity = 0.3f },
		// The arena-look pass (Tools/make_arena_look.py, Snow_Courtyard): level 1's flush frame of dark flags and the
		// medallion, here old stone showing through the snow in patches, swept clear in places by the wind.
		{ .Slot = TEXT("Border"), .Color = FLinearColor(0.42f, 0.46f, 0.56f), .Roughness = 0.6f, .Mottle = 0.2f, .MottleScale = 300.f,
			.Maps = SnowStoneMaps, .UVScale = 0.85f, .Desaturation = 0.8f, .Macro = 0.3f, .VertexColor = 1.f, .SnowSlope = 0.35f,
			.SnowNoise = 0.85f, .SnowNoiseScale = 110.f, .SnowThreshold = 0.5f, .SnowContrast = 4.f, .SnowCavity = 0.4f, .SnowSparkle = 1.f },
		// The medallion's flags (their own slot since the second look pass), as the frame's were: stone in patches.
		{ .Slot = TEXT("Medallion"), .Color = FLinearColor(0.42f, 0.46f, 0.56f), .Roughness = 0.6f, .Mottle = 0.2f, .MottleScale = 300.f,
			.Maps = SnowStoneMaps, .UVScale = 0.85f, .Desaturation = 0.8f, .Macro = 0.3f, .VertexColor = 1.f, .SnowSlope = 0.35f,
			.SnowNoise = 0.85f, .SnowNoiseScale = 110.f, .SnowThreshold = 0.5f, .SnowContrast = 4.f, .SnowCavity = 0.4f, .SnowSparkle = 1.f },
		{ .Slot = TEXT("Rope"), .Color = FLinearColor(0.3f, 0.24f, 0.12f), .Roughness = 0.92f, .Mottle = 0.2f, .MottleScale = 10.f,
			.Snow = 0.8f, .SnowSlope = 0.55f, .SnowNoiseScale = 40.f, .SnowThreshold = 0.45f },
		{ .Slot = TEXT("Paper"), .Color = FLinearColor(0.8f, 0.8f, 0.78f), .Roughness = 0.9f, .Snow = 0.f },
		{ .Slot = TEXT("ShrineStone"), .Color = FLinearColor(0.8f, 0.86f, 0.96f), .Roughness = 0.82f, .Maps = SnowStoneMaps, .UVScale = 0.5f,
			.Desaturation = 0.72f, .Macro = 0.3f, .VertexColor = 1.f, .SnowSlope = 0.45f, .SnowThreshold = 0.3f, .SnowCavity = 0.4f },
		{ .Slot = TEXT("Deck"), .Color = FLinearColor(0.55f, 0.5f, 0.46f), .Roughness = 0.7f, .Maps = SnowWoodMaps, .UVScale = 0.25f,
			.Macro = 0.3f, .SnowSlope = 0.6f, .SnowThreshold = 0.35f },
		{ .Slot = TEXT("Lacquer"), .Color = FLinearColor(0.3f, 0.03f, 0.02f), .Roughness = 0.35f, .Mottle = 0.08f, .MottleScale = 90.f,
			.SnowSlope = 0.6f, .SnowNoise = 0.5f, .SnowNoiseScale = 60.f },
		{ .Slot = TEXT("WoodWall"), .Color = FLinearColor(0.62f, 0.54f, 0.48f), .Roughness = 0.7f, .Maps = SnowWoodMaps, .UVScale = 0.25f,
			.Macro = 0.2f, .Snow = 0.f },
		{ .Slot = TEXT("Soffit"), .Color = FLinearColor(0.07f, 0.02f, 0.012f), .Roughness = 0.6f, .Snow = 0.f },
		{ .Slot = TEXT("Bronze"), .Color = FLinearColor(0.3f, 0.25f, 0.15f), .Roughness = 0.4f, .Metallic = 1.f, .Mottle = 0.35f,
			.MottleScale = 25.f, .Snow = 0.8f, .SnowSlope = 0.6f },
		{ .Slot = TEXT("Ember"), .Color = FLinearColor(1.f, 0.3f, 0.06f), .Roughness = 0.9f, .Glow = 12.f, .Snow = 0.f, .bCastShadow = false },
		{ .Slot = TEXT("Cliff"), .Color = FLinearColor(0.12f, 0.13f, 0.16f), .Roughness = 0.88f, .Mottle = 0.3f, .MottleScale = 1200.f,
			.Detail = 0.8f, .DetailScale = 420.f, .SnowSlope = 0.32f, .SnowNoise = 0.8f, .SnowNoiseScale = 600.f, .SnowThreshold = 0.3f,
			.SnowContrast = 4.f },
		{ .Slot = TEXT("Ice"), .Color = FLinearColor(0.3f, 0.52f, 0.72f), .Roughness = 0.1f, .Glow = 0.6f, .bIce = true },
		// Level 1's pieces, reused.
		{ .Slot = TEXT("WallStone"), .Color = FLinearColor(0.16f, 0.165f, 0.18f), .Roughness = 0.88f, .Mottle = 0.3f, .MottleScale = 170.f,
			.Detail = 0.7f, .DetailScale = 260.f, .SnowSlope = 0.5f, .SnowNoiseScale = 120.f },
		{ .Slot = TEXT("Joint"), .Color = SnowWhite, .SnowSlope = -0.5f, .SnowNoise = 0.f, .SnowThreshold = 0.f },
		{ .Slot = TEXT("Gravel"), .Color = SnowWhite, .SnowSlope = -0.5f, .SnowNoise = 0.f, .SnowThreshold = 0.f },
		{ .Slot = TEXT("Ground"), .Color = FLinearColor(0.05f, 0.055f, 0.065f), .Roughness = 0.95f, .Mottle = 0.3f, .MottleScale = 2000.f,
			.SnowSlope = 0.25f, .SnowNoise = 0.9f, .SnowNoiseScale = 2500.f, .SnowThreshold = 0.25f, .SnowContrast = 3.f },
		{ .Slot = TEXT("Cedar"), .Color = FLinearColor(0.018f, 0.03f, 0.026f), .Roughness = 0.9f, .Mottle = 0.2f, .MottleScale = 400.f,
			.SnowSlope = 0.2f, .SnowNoise = 0.8f, .SnowNoiseScale = 350.f, .SnowThreshold = 0.35f, .SnowContrast = 3.f },
		{ .Slot = TEXT("CedarTrunk"), .Color = FLinearColor(0.05f, 0.035f, 0.03f), .Roughness = 0.9f, .Snow = 0.f },
		// The far ranges (level 1's Temple_Mountains): snowfields over dark forest and rock, in broad sweeps rather than
		// spots, so they read as moonlit mountains instead of a dark band.
		{ .Slot = TEXT("Forest"), .Color = FLinearColor(0.03f, 0.04f, 0.05f), .Roughness = 0.9f, .Mottle = 0.25f, .MottleScale = 20000.f,
			.SnowSlope = 0.15f, .SnowNoise = 0.9f, .SnowNoiseScale = 45000.f, .SnowThreshold = 0.2f, .SnowContrast = 2.5f,
			.SnowNormal = 0.3f, .bCastShadow = false },
		{ .Slot = TEXT("Rock"), .Color = FLinearColor(0.14f, 0.155f, 0.19f), .Roughness = 0.9f, .Mottle = 0.25f, .MottleScale = 30000.f,
			.SnowSlope = 0.35f, .SnowNoise = 0.8f, .SnowNoiseScale = 60000.f, .SnowThreshold = 0.1f, .SnowContrast = 3.f,
			.SnowNormal = 0.3f, .bCastShadow = false },
		{ .Slot = TEXT("Snow"), .Color = SnowWhite, .Roughness = 0.8f, .SnowSlope = -0.5f, .SnowNoise = 0.f, .SnowThreshold = 0.f,
			.bCastShadow = false },
		// The Fab props, each with its own photographed maps.
		{ .Slot = TEXT("StoneLantern"), .Color = FLinearColor(0.8f, 0.85f, 0.95f), .Roughness = 0.8f,
			.Maps = TEXT("/Game/Dodge/Fab/stone_lantern/Textures/Japanese_Stone_Lantern_veniffjdb_Mid_2K_"), .Desaturation = 0.4f,
			.SnowSlope = 0.55f, .SnowNoise = 0.5f, .SnowNoiseScale = 50.f, .SnowThreshold = 0.3f, .SnowCavity = 0.3f },
		{ .Slot = TEXT("Boulder"), .Color = FLinearColor(0.7f, 0.75f, 0.85f), .Roughness = 0.85f,
			.Maps = TEXT("/Game/Dodge/Fab/mossy_boulder/Textures/Japanese_Mossy_Boulder_veqhehl_Mid_2K_"), .Desaturation = 0.6f,
			.SnowSlope = 0.25f, .SnowNoise = 0.7f, .SnowNoiseScale = 120.f, .SnowThreshold = 0.25f },
		{ .Slot = TEXT("Torii"), .Color = FLinearColor(0.9f, 0.85f, 0.85f), .Roughness = 0.6f,
			.Maps = TEXT("/Game/Dodge/Fab/torii/Textures/Material_001_"), .Desaturation = 0.15f,
			.SnowSlope = 0.6f, .SnowNoise = 0.5f, .SnowNoiseScale = 60.f },
		{ .Slot = TEXT("RoofBottom"), .Color = FLinearColor(0.85f, 0.9f, 1.f), .Roughness = 0.6f,
			.Maps = TEXT("/Game/Dodge/Fab/shrine_roof_bottom/Textures/Modular_Shrine_Roof_Bottom_wkkmej0dw_Mid_2K_"), .bTwoSided = true,
			.SnowSlope = 0.3f, .SnowNoiseScale = 150.f, .SnowThreshold = 0.25f, .SnowContrast = 4.f, .SnowCavity = 0.5f },
		{ .Slot = TEXT("ShrineStairs"), .Color = FLinearColor(0.85f, 0.9f, 1.f), .Roughness = 0.8f,
			.Maps = TEXT("/Game/Dodge/Fab/shrine_stairs/Textures/Japanese_Shrine_Stairs_ud4mbgtfa_Mid_2K_"), .Desaturation = 0.5f,
			.SnowSlope = 0.5f, .SnowNoiseScale = 90.f, .SnowThreshold = 0.3f, .SnowCavity = 0.4f },
		{ .Slot = TEXT("MetalLantern"), .Color = FLinearColor(0.8f, 0.8f, 0.8f), .Roughness = 0.5f,
			.Maps = TEXT("/Game/Dodge/Fab/metal_lantern/Textures/Japanese_Metal_Lantern_vfvjddova_Mid_2K_"), .Snow = 0.7f, .SnowSlope = 0.6f },
		// The Megascans packs of level 2 (Tools/import_snow_fab.py): Icelandic volcanic cliffs, snow on every ledge
		// their own normal maps make, and snow embankments.
		{ .Slot = TEXT("CliffRock"), .Color = FLinearColor(0.95f, 1.f, 1.12f), .Roughness = 0.85f, .Maps = SnowCliffMediumMaps,
			.Desaturation = 0.7f, .SnowSlope = 0.42f, .SnowNoise = 0.55f, .SnowNoiseScale = 380.f, .SnowThreshold = 0.3f, .SnowContrast = 4.f,
			.SnowCavity = 0.15f, .SnowDetail = 0.65f },
		{ .Slot = TEXT("OutcropRock"), .Color = FLinearColor(1.5f, 1.58f, 1.75f), .Roughness = 0.85f, .Maps = SnowCliffLargeMaps,
			.Desaturation = 0.65f, .SnowSlope = 0.42f, .SnowNoise = 0.55f, .SnowNoiseScale = 160.f, .SnowThreshold = 0.3f, .SnowContrast = 4.f,
			.SnowCavity = 0.15f, .SnowDetail = 0.65f },
		// The crags down in the valley and the far peaks: mostly snow, no shadows, the snow's relief at their scale.
		{ .Slot = TEXT("PeakRock"), .Color = FLinearColor(1.1f, 1.14f, 1.25f), .Roughness = 0.85f, .Maps = SnowCliffMediumMaps,
			.Desaturation = 0.75f, .SnowSlope = 0.3f, .SnowNoise = 0.5f, .SnowNoiseScale = 2500.f, .SnowThreshold = 0.25f, .SnowContrast = 3.5f,
			.SnowNormal = 0.4f, .SnowTexScale = 1600.f, .SnowDetail = 0.7f, .bCastShadow = false },
		{ .Slot = TEXT("Embankment"), .Color = FLinearColor(1.08f, 1.1f, 1.16f), .Roughness = 0.75f, .Maps = SnowEmbankmentMaps,
			.Desaturation = 0.25f, .SnowSlope = 0.55f, .SnowNoise = 0.4f, .SnowNoiseScale = 120.f, .SnowThreshold = 0.35f, .SnowContrast = 3.f,
			.SnowDetail = 0.5f },
	};

	// The second look pass (DodgeArenaLook::IsSecondPass): the play area's edge made to read from the game camera
	// instead of white on white. The flush frame of flags just inside the kerb is swept: dark, damp stone with snow
	// left only in its joints and pits and a few wind-blown patches; the kerb's top is mostly bare dark stone (the
	// banked drift outside still rises over its outer edge); and a lamp glows on every other fence post
	// (Snow_EdgeLamps). These replace SnowSurfaces' entries of the same slot.
	const FSnowSurface SnowEdgeSurfaces[] = {
		{ .Slot = TEXT("Border"), .Color = FLinearColor(2.4f, 2.6f, 3.f), .Roughness = 0.7f, .Mottle = 0.22f, .MottleScale = 260.f,
			.Maps = SnowStoneMaps, .UVScale = 0.85f, .Desaturation = 0.8f, .Macro = 0.3f, .VertexColor = 1.f, .Snow = 0.22f,
			.SnowSlope = 0.35f, .SnowNoise = 1.f, .SnowNoiseScale = 140.f, .SnowThreshold = 0.45f, .SnowContrast = 5.f, .SnowCavity = 1.f,
			.SnowSparkle = 1.f },
		{ .Slot = TEXT("Kerb"), .Color = FLinearColor(2.f, 2.15f, 2.45f), .Roughness = 0.8f, .Maps = SnowStoneMaps, .UVScale = 0.9f,
			.Desaturation = 0.72f, .Macro = 0.3f, .VertexColor = 1.f, .Snow = 0.5f, .SnowSlope = 0.5f, .SnowNoise = 0.9f,
			.SnowNoiseScale = 90.f, .SnowThreshold = 0.55f, .SnowContrast = 4.f, .SnowCavity = 0.4f },
		{ .Slot = TEXT("LampPaper"), .Color = FLinearColor(1.f, 0.6f, 0.28f), .Roughness = 0.9f, .Glow = 25.f, .Snow = 0.f, .bCastShadow = false },
	};

	// Where things stand (match Tools/make_snow.py).
	constexpr float SnowPodiumTop = 150.f;            // above the floor
	constexpr float SnowEaveZ = 5.f + 150.f + 40.f + 360.f;
	const FVector SnowHallCentre(3400.f, 0.f, 0.f);
	constexpr float SnowRoofHalfX = 450.f + 300.f;
	constexpr float SnowRoofHalfY = 650.f + 300.f;
	const FVector2D SnowBraziers[] = { { 2130.f, -440.f }, { 2130.f, 440.f } };
	/** The moon's light comes from behind the game camera and to the left, so James and the throwers read against the snow
	 *  rather than as silhouettes; the moon itself is drawn low over the valley. */
	const FRotator SnowMoonLight(-34.f, 40.f, 0.f);
	const FVector SnowMoonInSky = FRotator(9.f, -24.f, 0.f).Vector();

	/** Loads Maps + the first of Names that exists. */
	UTexture* SnowLoadMap(const TCHAR* Maps, std::initializer_list<const TCHAR*> Names)
	{
		for (const TCHAR* Name : Names)
		{
			const FString Package = FString(Maps) + Name;
			FString Asset;
			Package.Split(TEXT("/"), nullptr, &Asset, ESearchCase::IgnoreCase, ESearchDir::FromEnd);
			if (UTexture* Texture = LoadObject<UTexture>(nullptr, *(Package + TEXT(".") + Asset), nullptr, LOAD_NoWarn | LOAD_Quiet))
			{
				return Texture;
			}
		}
		return nullptr;
	}

	UMaterialInterface* SnowLevelMaterial(const TCHAR* Name)
	{
		return LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/Dodge/Level2/%s.%s"), Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}

	UStaticMesh* SnowLevelMesh(const TCHAR* Path)
	{
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Mesh)
		{
			UE_LOG(LogTemp, Warning, TEXT("Dodge: level 2 mesh %s is missing"), Path);
		}
		return Mesh;
	}

	/** Snow depth (cm) outside the kerb, roughly as Tools/make_snow.py's drift_depth: for sinking props into it. */
	float SnowDriftDepth(float X, float Y)
	{
		const float Out = FMath::Max(FMath::Abs(X), FMath::Abs(Y)) - 1444.f;
		return Out <= 0.f ? 0.f : 35.f + 30.f * FMath::Clamp(1.f - Out / 240.f, 0.f, 1.f) + (Y > 1650.f ? 120.f * FMath::Clamp((Y - 1650.f) / 350.f, 0.f, 1.f) : 0.f);
	}
}

void ADodgeGameMode::BuildSnowArena()
{
	UWorld* World = GetWorld();
	const float Top = DodgeArena::FloorTopZ;

	// The icicles' meshes, materials and sounds, loaded now rather than by the first icicle mid-wave.
	ADodgeIcicle::PreloadAssets(PreloadedAssets);
	// Everything spawned from now on joins the character lights' channel as it appears (see UpdateSnowArena).
	if (World && !ActorSpawnedHandle.IsValid())
	{
		ActorSpawnedHandle = World->AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateWeakLambda(this,
			[this](AActor* Actor) { JoinCharacterLights(Actor); }));
	}

	UMaterialInterface* LitMaterial = SnowLevelMaterial(TEXT("M_SnowLit"));
	UMaterialInterface* PBRMaterial = SnowLevelMaterial(TEXT("M_SnowPBR"));
	UMaterialInterface* PBRTwoSidedMaterial = SnowLevelMaterial(TEXT("M_SnowPBRTwoSided"));
	UMaterialInterface* IceMaterial = SnowLevelMaterial(TEXT("M_Ice"));
	if (!LitMaterial || !PBRMaterial || !IceMaterial)
	{
		UE_LOG(LogTemp, Warning, TEXT("Dodge: level 2's materials are missing (run Tools/make_snow_materials.py)"));
	}

	// Level 2 renders no Nanite shadows (r.Shadow.Nanite 0, StyleSnowLighting): their fixed cost into the moon's cascades
	// was ~1.4 ms a frame on this Mac whatever cast them. A Nanite mesh that should still cast (level 1's land and
	// forest, the torii) stops casting and gets a twin that only casts: hidden, non-Nanite (its fallback mesh). Level 2's
	// own rocks, banks and cliffs are ordinary meshes (Tools/import_snow_fab.py), so they cast as they are.
	auto CastThroughProxy = [&](UStaticMeshComponent* Component)
	{
		UStaticMesh* Mesh = Component ? Component->GetStaticMesh() : nullptr;
		if (!Mesh || !Mesh->HasValidNaniteData() || Component->IsForceDisableNanite() || !Component->CastShadow || !Component->GetOwner())
		{
			return;
		}
		if (Component->IsA<UInstancedStaticMeshComponent>())
		{
			UE_LOG(LogTemp, Warning, TEXT("Dodge: level 2's %s is Nanite and instanced: it casts no shadow"), *Mesh->GetName());
			Component->SetCastShadow(false);
			return;
		}
		UStaticMeshComponent* Proxy = NewObject<UStaticMeshComponent>(Component->GetOwner());
		Proxy->SetMobility(EComponentMobility::Movable);
		Proxy->SetStaticMesh(Mesh);
		Proxy->SetForceDisableNanite(true);
		Proxy->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		for (int32 Index = 0; Index < Component->GetNumMaterials(); ++Index)
		{
			Proxy->SetMaterial(Index, Component->GetMaterial(Index));
		}
		Proxy->SetHiddenInGame(true);
		Proxy->bCastHiddenShadow = true;
		Proxy->SetCastShadow(true);
		Proxy->SetupAttachment(Component);
		Proxy->RegisterComponent();
		Component->SetCastShadow(false);
	};

	TMap<FName, UMaterialInstanceDynamic*> Surfaces;
	const bool bSecondLook = DodgeArenaLook::IsSecondPass();
	auto SurfaceFor = [&](FName Slot, bool& bCastShadow) -> UMaterialInterface*
	{
		bCastShadow = true;
		// The second look pass's entries first, then the table.
		TArray<const FSnowSurface*, TInlineAllocator<64>> Candidates;
		if (bSecondLook)
		{
			for (const FSnowSurface& Surface : SnowEdgeSurfaces)
			{
				Candidates.Add(&Surface);
			}
		}
		for (const FSnowSurface& Surface : SnowSurfaces)
		{
			Candidates.Add(&Surface);
		}
		for (const FSnowSurface* SurfacePtr : Candidates)
		{
			const FSnowSurface& Surface = *SurfacePtr;
			if (Slot != FName(Surface.Slot))
			{
				continue;
			}
			bCastShadow = Surface.bCastShadow;
			if (UMaterialInstanceDynamic** Found = Surfaces.Find(Slot))
			{
				return *Found;
			}
			UMaterialInterface* Parent = Surface.bIce ? IceMaterial
				: Surface.Maps ? (Surface.bTwoSided ? PBRTwoSidedMaterial : PBRMaterial) : LitMaterial;
			if (!Parent)
			{
				return nullptr;
			}
			UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Parent, this);
			if (Surface.bIce)
			{
				Material->SetVectorParameterValue(TEXT("IceColor"), Surface.Color);
				Material->SetScalarParameterValue(TEXT("Roughness"), Surface.Roughness);
				Material->SetScalarParameterValue(TEXT("Glow"), Surface.Glow);
				Surfaces.Add(Slot, Material);
				return Material;
			}
			Material->SetScalarParameterValue(TEXT("Roughness"), Surface.Roughness);
			Material->SetScalarParameterValue(TEXT("Mottle"), Surface.Mottle);
			Material->SetScalarParameterValue(TEXT("MottleScale"), Surface.MottleScale);
			if (Surface.Maps)
			{
				Material->SetVectorParameterValue(TEXT("Tint"), Surface.Color);
				Material->SetScalarParameterValue(TEXT("UVScale"), Surface.UVScale);
				Material->SetScalarParameterValue(TEXT("Desaturation"), Surface.Desaturation);
				Material->SetScalarParameterValue(TEXT("MacroAmount"), Surface.Macro);
				Material->SetScalarParameterValue(TEXT("VertexColorAmount"), Surface.VertexColor);
				UTexture* BaseColor = SnowLoadMap(Surface.Maps, { TEXT("BaseColor"), TEXT("D"), TEXT("Base_color") });
				UTexture* Normal = SnowLoadMap(Surface.Maps, { TEXT("Normal"), TEXT("N"), TEXT("Normal_DirectX") });
				UTexture* Rough = SnowLoadMap(Surface.Maps, { TEXT("Roughness") });
				UTexture* AO = SnowLoadMap(Surface.Maps, { TEXT("AO"), TEXT("Mixed_AO") });
				if (BaseColor) { Material->SetTextureParameterValue(TEXT("BaseColorMap"), BaseColor); }
				if (Normal) { Material->SetTextureParameterValue(TEXT("NormalMap"), Normal); }
				if (Rough) { Material->SetTextureParameterValue(TEXT("RoughnessMap"), Rough); }
				if (AO) { Material->SetTextureParameterValue(TEXT("AOMap"), AO); }
				Material->SetScalarParameterValue(TEXT("RoughnessMapAmount"), Rough ? 1.f : 0.f);
				Material->SetScalarParameterValue(TEXT("AOAmount"), AO ? 1.f : 0.f);
				if (!BaseColor)
				{
					UE_LOG(LogTemp, Warning, TEXT("Dodge: level 2 surface %s: no maps at %s"), Surface.Slot, Surface.Maps);
				}
			}
			else
			{
				Material->SetVectorParameterValue(TEXT("Color"), Surface.Color);
				Material->SetScalarParameterValue(TEXT("Metallic"), Surface.Metallic);
				Material->SetScalarParameterValue(TEXT("Glow"), Surface.Glow);
				Material->SetScalarParameterValue(TEXT("DetailAmount"), Surface.Detail);
				Material->SetScalarParameterValue(TEXT("DetailScale"), Surface.DetailScale);
			}
			Material->SetScalarParameterValue(TEXT("SnowAmount"), Surface.Snow);
			Material->SetScalarParameterValue(TEXT("SnowSlope"), Surface.SnowSlope);
			Material->SetScalarParameterValue(TEXT("SnowNoise"), Surface.SnowNoise);
			Material->SetScalarParameterValue(TEXT("SnowNoiseScale"), Surface.SnowNoiseScale);
			Material->SetScalarParameterValue(TEXT("SnowThreshold"), Surface.SnowThreshold);
			Material->SetScalarParameterValue(TEXT("SnowContrast"), Surface.SnowContrast);
			Material->SetScalarParameterValue(TEXT("SnowCavity"), Surface.SnowCavity);
			Material->SetScalarParameterValue(TEXT("SnowSparkle"), Surface.SnowSparkle);
			Material->SetScalarParameterValue(TEXT("SnowDriftNormal"), Surface.SnowDriftNormal);
			Material->SetScalarParameterValue(TEXT("SnowUseVertexAlpha"), Surface.SnowVertexAlpha);
			Material->SetScalarParameterValue(TEXT("SnowNormalStrength"), Surface.SnowNormal);
			Material->SetScalarParameterValue(TEXT("SnowRoughness"), Surface.SnowRough);
			Material->SetScalarParameterValue(TEXT("SnowTexScale"), Surface.SnowTexScale);
			Material->SetScalarParameterValue(TEXT("SnowTrodden"), Surface.SnowTrodden);
			Material->SetScalarParameterValue(TEXT("SnowDetailSlope"), Surface.SnowDetail);
			Material->SetVectorParameterValue(TEXT("SnowColor"), Surface.SnowColor);
			Surfaces.Add(Slot, Material);
			return Material;
		}
		UE_LOG(LogTemp, Warning, TEXT("Dodge: level 2 slot %s has no surface"), *Slot.ToString());
		return nullptr;
	};
	// Every slot of a mesh gets its look from SnowSurfaces, by the slot's own name or (Key) one name for all.
	auto Dress = [&](UStaticMeshComponent* Component, FName Key)
	{
		bool bCastsShadow = false;
		const TArray<FStaticMaterial>& Slots = Component->GetStaticMesh()->GetStaticMaterials();
		for (int32 Index = 0; Index < Slots.Num(); ++Index)
		{
			bool bCastShadow = true;
			if (UMaterialInterface* Material = SurfaceFor(Key.IsNone() ? Slots[Index].MaterialSlotName : Key, bCastShadow))
			{
				Component->SetMaterial(Index, Material);
			}
			bCastsShadow |= bCastShadow;
		}
		Component->SetCastShadow(bCastsShadow);
	};
	auto SpawnPiece = [&](UStaticMesh* Mesh, const FTransform& Transform, FName Key) -> UStaticMeshComponent*
	{
		if (!Mesh)
		{
			return nullptr;
		}
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>(Transform.GetLocation(), Transform.Rotator(), Params);
		if (!Actor)
		{
			return nullptr;
		}
		UStaticMeshComponent* Component = Actor->GetStaticMeshComponent();
		Component->SetMobility(EComponentMobility::Movable);
		Component->SetStaticMesh(Mesh);
		Component->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
		Actor->SetActorScale3D(Transform.GetScale3D());
		Dress(Component, Key);
		CastThroughProxy(Component);
		return Component;
	};
	auto SpawnDressedProp = [&](const TArray<FString>& Paths, const FVector& Base, const FRotator& Rotation, float Height, FName Key)
	{
		TArray<AStaticMeshActor*> Parts = SpawnProp(Paths, Base, Rotation, Height);
		for (AStaticMeshActor* Part : Parts)
		{
			Dress(Part->GetStaticMeshComponent(), Key);
			CastThroughProxy(Part->GetStaticMeshComponent());
		}
		return Parts;
	};

	// The set: level 2's own pieces, and level 1's walls, land, forest and mountains under snow.
	for (const TCHAR* Piece : { TEXT("Snow_Floor"), TEXT("Snow_Drifts"), TEXT("Snow_Kerb"), TEXT("Snow_Shrine"), TEXT("Snow_Cliffs"),
		TEXT("Snow_Icefall") })
	{
		SpawnPiece(SnowLevelMesh(*FString::Printf(TEXT("/Game/Dodge/Level2/%s.%s"), Piece, Piece)), FTransform::Identity, NAME_None);
	}
	for (const TCHAR* Piece : { TEXT("Temple_Walls"), TEXT("Temple_Land"), TEXT("Temple_Forest"), TEXT("Temple_Mountains") })
	{
		SpawnPiece(SnowLevelMesh(*FString::Printf(TEXT("/Game/Dodge/Temple/%s.%s"), Piece, Piece)), FTransform::Identity, NAME_None);
	}
	// The flush stone frame and medallion (as level 1's), a hair lower than there so the ice patches always lie over it.
	if (DodgeArenaLook::IsEnabled())
	{
		SpawnPiece(SnowLevelMesh(TEXT("/Game/Dodge/Temple/Snow_Courtyard.Snow_Courtyard")), FTransform(FVector(0.f, 0.f, -0.2f)), NAME_None);
	}
	// Lamps on the fence posts round the play area (second look pass; Tools/make_arena_look.py).
	if (bSecondLook)
	{
		SpawnPiece(SnowLevelMesh(TEXT("/Game/Dodge/Temple/Snow_EdgeLamps.Snow_EdgeLamps")), FTransform::Identity, NAME_None);
	}
	BuildIcePatches(IceMaterial);
	// Mist in the valleys, moonlit.
	if (UStaticMesh* Mist = SnowLevelMesh(TEXT("/Game/Dodge/Level2/Snow_Mist.Snow_Mist")))
	{
		if (UMaterialInterface* MistMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Dodge/Materials/M_DodgeTempleMist.M_DodgeTempleMist")))
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			if (AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>(FVector::ZeroVector, FRotator::ZeroRotator, Params))
			{
				UStaticMeshComponent* Component = Actor->GetStaticMeshComponent();
				Component->SetMobility(EComponentMobility::Movable);
				Component->SetStaticMesh(Mist);
				Component->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
				Component->SetCastShadow(false);
				UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(MistMaterial, this);
				Material->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.16f, 0.2f, 0.3f));
				Material->SetScalarParameterValue(TEXT("Opacity"), 0.4f);
				Material->SetScalarParameterValue(TEXT("FadeDistance"), 1500.f);
				Component->SetMaterial(0, Material);
			}
		}
	}

	// The stairs up to the shrine: the Megascans flight, placed as in level 1.
	if (UStaticMesh* Stairs = SnowLevelMesh(TEXT("/Game/Dodge/Fab/shrine_stairs/Japanese_Shrine_Stairs_ud4mbgtfa_Mid.Japanese_Shrine_Stairs_ud4mbgtfa_Mid")))
	{
		const FBox Bounds = Stairs->GetBoundingBox();
		const float Run = 400.f, Rise = SnowPodiumTop, HalfWidth = 300.f;
		const FVector Scale(Run / Bounds.GetSize().X, HalfWidth / Bounds.GetSize().Y, Rise / FMath::Max(Bounds.Max.Z, 1.f));
		for (const float Side : { -1.f, 1.f })
		{
			const FVector Foot(2250.f, Side * HalfWidth * 0.5f, Top);
			const FVector Local(Bounds.Max.X * Scale.X, Bounds.GetCenter().Y * Scale.Y, 0.f);
			const FRotator Turn(0.f, 180.f, 0.f);
			SpawnPiece(Stairs, FTransform(Turn, Foot - Turn.RotateVector(Local), Scale), TEXT("ShrineStairs"));
		}
	}

	// The shrine's roof: four corners of the Megascans hipped roof kit (apex at the bounds' max X, min Y corner),
	// stretched to the hall's rectangle with a deep overhang.
	if (UStaticMesh* RoofCorner = SnowLevelMesh(TEXT("/Game/Dodge/Fab/shrine_roof_bottom/Modular_Shrine_Roof_Bottom_wkkmej0dw_Mid.Modular_Shrine_Roof_Bottom_wkkmej0dw_Mid")))
	{
		const FBox Bounds = RoofCorner->GetBoundingBox();
		const FVector Apex(Bounds.Max.X, Bounds.Min.Y, 0.f);
		const FVector Size = Bounds.GetSize();
		for (int32 Turn = 0; Turn < 4; ++Turn)
		{
			const bool bSwap = Turn % 2 == 1;
			const float SX = (bSwap ? SnowRoofHalfY : SnowRoofHalfX) / FMath::Max(Size.X, 1.f);
			const float SY = (bSwap ? SnowRoofHalfX : SnowRoofHalfY) / FMath::Max(Size.Y, 1.f);
			const FVector Scale(SX, SY, 0.5f * (SX + SY) * 0.9f);
			const FVector Centre(SnowHallCentre.X, SnowHallCentre.Y, SnowEaveZ - 8.f - Bounds.Min.Z * Scale.Z);
			const FRotator Yaw(0.f, 90.f * Turn, 0.f);
			SpawnPiece(RoofCorner, FTransform(Yaw, Centre - Yaw.RotateVector(Apex * Scale), Scale), TEXT("RoofBottom"));
		}
	}

	// Icicles along the eaves (and the torii's top beam, below): one instanced mesh, no shadows.
	UStaticMesh* IcicleMesh = SnowLevelMesh(TEXT("/Game/Dodge/Level2/Ice_Icicle.Ice_Icicle"));
	UInstancedStaticMeshComponent* Icicles = nullptr;
	if (IcicleMesh)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (AActor* Holder = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params))
		{
			Icicles = NewObject<UInstancedStaticMeshComponent>(Holder, TEXT("Icicles"));
			Holder->SetRootComponent(Icicles);
			Icicles->SetMobility(EComponentMobility::Movable);
			Icicles->SetStaticMesh(IcicleMesh);
			Icicles->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Icicles->SetCastShadow(false);
			bool bUnused = false;
			if (UMaterialInterface* Ice = SurfaceFor(TEXT("Ice"), bUnused))
			{
				Icicles->SetMaterial(0, Ice);
			}
			Icicles->RegisterComponent();
		}
	}
	FRandomStream Rng(7331);
	auto HangIcicles = [&](const FVector& From, const FVector& To, float Spacing, float MinLength, float MaxLength)
	{
		if (!Icicles)
		{
			return;
		}
		const int32 Count = FMath::Max(1, FMath::RoundToInt(FVector::Dist(From, To) / Spacing));
		for (int32 Index = 0; Index <= Count; ++Index)
		{
			if (Rng.FRand() < 0.25f)
			{
				continue;
			}
			const float Length = FMath::Lerp(MinLength, MaxLength, FMath::Square(Rng.FRand()));
			const float Thick = Rng.FRandRange(0.6f, 1.1f) * FMath::Sqrt(Length / 50.f);
			const FVector Spot = FMath::Lerp(From, To, (Index + Rng.FRandRange(-0.3f, 0.3f)) / Count);
			// The mesh's tip is at its origin and it grows up 100 cm: so its base hangs from Spot.
			Icicles->AddInstance(FTransform(FRotator(0.f, Rng.FRandRange(0.f, 360.f), 0.f), Spot - FVector(0.f, 0.f, Length),
				FVector(Thick, Thick, Length / 100.f)), true);
		}
	};
	{
		const float Z = SnowEaveZ - 10.f;
		const FVector C = SnowHallCentre;
		const FVector Corners[] = { C + FVector(-SnowRoofHalfX, -SnowRoofHalfY, Z), C + FVector(-SnowRoofHalfX, SnowRoofHalfY, Z),
			C + FVector(SnowRoofHalfX, SnowRoofHalfY, Z), C + FVector(SnowRoofHalfX, -SnowRoofHalfY, Z) };
		for (int32 Side = 0; Side < 4; ++Side)
		{
			HangIcicles(Corners[Side] + FVector(Side == 0 ? 10.f : 0.f, 0.f, 0.f), Corners[(Side + 1) % 4], 32.f, 12.f, 75.f);
		}
	}

	// A torii on the approach, half buried: sunk deep in a drift and leaning a little, snow along its beams.
	{
		const FString Gate = TEXT("/Game/Dodge/Fab/torii/");
		const FQuat Leaning = FQuat(FVector(1.f, 0.f, 0.f), FMath::DegreesToRadians(-4.f)) * ToriiRotation.Quaternion();
		const float Height = 600.f;
		const FVector Base(1880.f, 0.f, Top - 150.f);
		TArray<AStaticMeshActor*> Parts = SpawnDressedProp({ Gate + TEXT("Gate"), Gate + TEXT("Barrier1"), Gate + TEXT("Barrier2"),
			Gate + TEXT("Peg1"), Gate + TEXT("Peg2") }, Base, Leaning.Rotator(), Height, TEXT("Torii"));
		// Mounds of snow round its two posts, and icicles under its top beam.
		FBox Bounds(ForceInit);
		for (AStaticMeshActor* Part : Parts)
		{
			Bounds += Part->GetComponentsBoundingBox();
		}
		if (Bounds.IsValid)
		{
			const float HalfWidth = Bounds.GetExtent().Y;
			bool bUnused = false;
			UMaterialInterface* Drift = SurfaceFor(TEXT("Drift"), bUnused);
			for (const float Side : { -1.f, 1.f })
			{
				if (AStaticMeshActor* Mound = SpawnShape(DodgeFX::SphereMesh(), FVector(Base.X, Side * HalfWidth * 0.78f, Top - 20.f),
					FVector(330.f, 300.f, 150.f), FRotator(0.f, 20.f * Side, 0.f), SnowWhite, 0.6f, 0.f, 0.f, false))
				{
					if (Drift)
					{
						Mound->GetStaticMeshComponent()->SetMaterial(0, Drift);
					}
				}
			}
			HangIcicles(FVector(Bounds.GetCenter().X, -HalfWidth * 0.85f, Bounds.Max.Z - 70.f),
				FVector(Bounds.GetCenter().X, HalfWidth * 0.85f, Bounds.Max.Z - 50.f), 40.f, 10.f, 45.f);
		}
	}

	// Snow-capped boulders in the drifts and against the cliffs.
	struct FSnowRock { float X, Y, Height, Yaw; };
	const FSnowRock Rocks[] = {
		{ -2300.f, -1760.f, 230.f, 10.f }, { -1650.f, 1820.f, 320.f, 80.f }, { -500.f, -1800.f, 170.f, 140.f }, { 900.f, 1860.f, 290.f, 200.f },
		{ 1700.f, -1760.f, 240.f, 260.f }, { 2350.f, -1550.f, 330.f, 30.f }, { 2250.f, 1700.f, 380.f, 120.f }, { -2950.f, 650.f, 260.f, 300.f },
		{ -2950.f, -900.f, 200.f, 60.f }, { 4400.f, -1350.f, 520.f, 170.f }, { 1250.f, -1700.f, 150.f, 320.f }, { -900.f, 1800.f, 200.f, 15.f },
	};
	for (const FSnowRock& Rock : Rocks)
	{
		SpawnDressedProp({ TEXT("/Game/Dodge/Fab/mossy_boulder/Japanese_Mossy_Boulder_veqhehl_Mid") },
			FVector(Rock.X, Rock.Y, Top + SnowDriftDepth(Rock.X, Rock.Y) - Rock.Height * 0.3f), FRotator(0.f, Rock.Yaw, 0.f), Rock.Height,
			TEXT("Boulder"));
	}

	// ---- The Megascans packs (Tools/import_snow_fab.py): cliffs, outcrops, far crags and snow embankments ----
	// One instanced (Nanite) component per mesh and look. The scans are facades: their face looks along local +Y and
	// they are open at the back (local Y = 0) and underneath, so each is turned to face the pass and sunk at its foot.
	auto Instances = [&](const TCHAR* Path, FName Key) -> UInstancedStaticMeshComponent*
	{
		UStaticMesh* Mesh = SnowLevelMesh(Path);
		if (!Mesh)
		{
			return nullptr;
		}
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AActor* Holder = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
		if (!Holder)
		{
			return nullptr;
		}
		UInstancedStaticMeshComponent* Component = NewObject<UInstancedStaticMeshComponent>(Holder);
		Holder->SetRootComponent(Component);
		Component->SetMobility(EComponentMobility::Movable);
		Component->SetStaticMesh(Mesh);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Dress(Component, Key);
		CastThroughProxy(Component);
		Component->RegisterComponent();
		return Component;
	};
	/** Yaw that turns a scan's face (local +Y) toward the point Look. */
	auto FaceToward = [](const FVector& From, const FVector2D& Look)
	{
		const FVector2D To = (Look - FVector2D(From.X, From.Y)).GetSafeNormal();
		return FMath::RadiansToDegrees(FMath::Atan2(-To.X, To.Y));
	};
	FRandomStream FabRng(4242);

	// Cliffs: the Medium 08 scan (20.5 x 8 x 6.5 m), stacked up the back cliff behind the shrine and the right-hand
	// wall, each a little turned, tilted and stretched so no two read the same. The smooth generated cliffs stay
	// behind them and fill the gaps. The frozen waterfall's alcove (y 550..1550, below 3400 cm) is left open.
	if (UInstancedStaticMeshComponent* Cliffs = Instances(SnowCliffMedium, TEXT("CliffRock")))
	{
		// Face: where the scan's face stands (x for the back cliff, which faces -X; y for the right-hand wall, which
		// faces -Y). Along: its centre along the cliff. The scan runs back 8 m from its face, times Scale * Depth.
		struct FCliffRock { bool bBack; float Face, Along, Z, Scale, Depth, Height, Yaw; };
		const FCliffRock CliffRocks[] = {
			// The back cliff behind the shrine: a low row clear of the podium (its back is at x 4150), then up the
			// strata, each row set further back as the cliff steps back. Gap at y 550..1550 for the frozen waterfall.
			{ true, 4380.f, -1350.f, -700.f, 1.6f, 0.5f, 1.2f, 0.f }, { true, 4420.f, 2950.f, -650.f, 1.7f, 0.5f, 1.3f, -4.f },
			{ true, 4600.f, -300.f, 900.f, 1.4f, 0.5f, 1.f, 5.f }, { true, 4700.f, 3500.f, 700.f, 1.9f, 0.5f, 1.4f, 3.f },
			{ true, 5150.f, 2700.f, 2600.f, 1.9f, 0.5f, 1.2f, 4.f },
			{ true, 5500.f, 1050.f, 3700.f, 1.8f, 0.5f, 1.1f, 0.f }, { true, 5600.f, 4800.f, 3500.f, 2.1f, 0.5f, 1.3f, -5.f },
			{ true, 6000.f, 2300.f, 5100.f, 2.2f, 0.5f, 1.2f, 3.f }, { true, 6200.f, 6200.f, 4900.f, 2.4f, 0.5f, 1.3f, -2.f },
			// The right-hand wall, from the back corner toward the camera's end: faces at least 1.5 m beyond the
			// terrace's edge (2000), so no camera style ever reaches them.
			{ false, 2180.f, 4300.f, -600.f, 1.5f, 0.5f, 1.2f, 0.f }, { false, 2170.f, 1700.f, -900.f, 1.8f, 0.5f, 1.3f, -4.f },
			{ false, 2160.f, -1300.f, -1000.f, 1.8f, 0.5f, 1.2f, 4.f }, { false, 2200.f, -4300.f, -1100.f, 1.8f, 0.5f, 1.1f, -2.f },
			{ false, 2500.f, 3100.f, 1300.f, 1.7f, 0.5f, 1.1f, 2.f }, { false, 2450.f, 200.f, 900.f, 1.8f, 0.5f, 1.f, -3.f },
			{ false, 2400.f, -2900.f, 600.f, 1.7f, 0.5f, 0.9f, 3.f },
			// A third row up the wall, where it is tall enough (it rises toward the back).
			{ false, 2850.f, 600.f, 2000.f, 1.8f, 0.5f, 1.1f, 2.f }, { false, 2900.f, 3600.f, 2400.f, 1.9f, 0.5f, 1.2f, -3.f },
			{ false, 2800.f, -1500.f, 1400.f, 1.6f, 0.5f, 1.f, 4.f },
		};
		for (const FCliffRock& Rock : CliffRocks)
		{
			const float Back = 800.f * Rock.Scale * Rock.Depth;
			const FVector At = Rock.bBack ? FVector(Rock.Face + Back, Rock.Along, Rock.Z) : FVector(Rock.Along, Rock.Face + Back, Rock.Z);
			const FRotator Turn(FabRng.FRandRange(-3.f, 3.f), (Rock.bBack ? 90.f : 180.f) + Rock.Yaw, FabRng.FRandRange(-2.f, 2.f));
			Cliffs->AddInstance(FTransform(Turn, At, FVector(Rock.Scale, Rock.Scale * Rock.Depth, Rock.Scale * Rock.Height)), true);
		}
		// More of the right-hand wall, with their own random stream so everything placed after keeps its look. Between
		// the first and second rows above, their tops (2..6 m) and bottoms (6..13 m) left a band of the smooth generated
		// wall showing, dark in the moon's shadow, in every wide shot toward the right; and the wall's own top
		// (18 m at the camera's end, 44 m at the back) rose above the third row. So: a row between, one more at the
		// camera's end of the third row, and a crest above the wall's top, so the skyline on the right is rock and snow.
		const FCliffRock MoreRocks[] = {
			{ false, 2320.f, 3400.f, 150.f, 1.75f, 0.5f, 1.15f, -3.f }, { false, 2300.f, 600.f, -50.f, 1.75f, 0.5f, 1.1f, 4.f },
			{ false, 2290.f, -2300.f, -150.f, 1.6f, 0.5f, 1.05f, -2.f },
			{ false, 2700.f, -3900.f, 1000.f, 1.6f, 0.5f, 1.f, -4.f },
			{ false, 3000.f, 1500.f, 2900.f, 1.8f, 0.5f, 1.15f, -2.f }, { false, 3050.f, 4300.f, 3300.f, 1.9f, 0.5f, 1.2f, 3.f },
			{ false, 2950.f, -1300.f, 2100.f, 1.6f, 0.5f, 1.05f, 5.f },
		};
		FRandomStream MoreRng(5150);
		for (const FCliffRock& Rock : MoreRocks)
		{
			const float Back = 800.f * Rock.Scale * Rock.Depth;
			const FVector At(Rock.Along, Rock.Face + Back, Rock.Z);
			const FRotator Turn(MoreRng.FRandRange(-3.f, 3.f), 180.f + Rock.Yaw, MoreRng.FRandRange(-2.f, 2.f));
			Cliffs->AddInstance(FTransform(Turn, At, FVector(Rock.Scale, Rock.Scale * Rock.Depth, Rock.Scale * Rock.Height)), true);
		}
	}
	// Outcrops: the Large 08 scan (6.7 x 3.5 x 3 m) at the left-hand end of the back cliff, framing the shrine against
	// the sky, and on the terrace's rim above the valley, all facing the pass.
	if (UInstancedStaticMeshComponent* Outcrops = Instances(SnowCliffLarge, TEXT("OutcropRock")))
	{
		struct FOutcrop { float X, Y, Z, Scale, Height; };
		const FOutcrop OutcropRocks[] = {
			{ 4500.f, -1300.f, -250.f, 1.6f, 1.5f }, { 5100.f, -1700.f, -100.f, 2.f, 1.8f }, { 4200.f, -1750.f, -150.f, 1.2f, 1.2f },
			{ 3300.f, -2350.f, -450.f, 1.5f, 1.3f }, { 1500.f, -2450.f, -500.f, 1.3f, 1.2f }, { -1800.f, -2450.f, -500.f, 1.4f, 1.2f },
			{ -3700.f, -2000.f, -350.f, 1.6f, 1.4f }, { -3800.f, 1600.f, -300.f, 1.5f, 1.4f },
		};
		for (const FOutcrop& Rock : OutcropRocks)
		{
			const FVector At(Rock.X, Rock.Y, Rock.Z);
			const FRotator Turn(FabRng.FRandRange(-5.f, 5.f), FaceToward(At, FVector2D(0.f, 0.f)) + FabRng.FRandRange(-20.f, 20.f), FabRng.FRandRange(-5.f, 5.f));
			Outcrops->AddInstance(FTransform(Turn, At, FVector(Rock.Scale, Rock.Scale, Rock.Scale * Rock.Height)), true);
		}
	}
	// Crags down in the valley and far peaks beyond it, to the left and behind: the Medium scan at mountain scale,
	// mostly snow under the moon, kept below the moon's line (it hangs 9 degrees up, yaw -24).
	if (UInstancedStaticMeshComponent* Peaks = Instances(SnowCliffMedium, TEXT("PeakRock")))
	{
		struct FPeak { float Distance, Angle, TopZ, Scale; };
		const FPeak PeakRocks[] = {
			{ 30000.f, -75.f, 1500.f, 16.f }, { 36000.f, -100.f, 3000.f, 20.f }, { 30000.f, -128.f, 800.f, 15.f }, { 40000.f, -155.f, 2000.f, 18.f },
			{ 60000.f, -58.f, 4500.f, 34.f }, { 70000.f, -90.f, 9000.f, 42.f }, { 64000.f, -122.f, 6000.f, 38.f }, { 80000.f, -150.f, 8000.f, 45.f },
		};
		for (const FPeak& Peak : PeakRocks)
		{
			const float Angle = FMath::DegreesToRadians(Peak.Angle + FabRng.FRandRange(-4.f, 4.f));
			const float Height = 646.f * Peak.Scale * 1.4f;
			const FVector At(600.f + Peak.Distance * FMath::Cos(Angle), Peak.Distance * FMath::Sin(Angle), Peak.TopZ - Height);
			const FRotator Turn(FabRng.FRandRange(-6.f, 6.f), FaceToward(At, FVector2D(0.f, 0.f)) + FabRng.FRandRange(-25.f, 25.f), FabRng.FRandRange(-6.f, 6.f));
			Peaks->AddInstance(FTransform(Turn, At, FVector(Peak.Scale, Peak.Scale, Peak.Scale * 1.4f)), true);
		}
	}
	// Snow embankments: banked against the outside of the kerb all round (their slope faces the pass), one of them
	// straight behind each ninja's pedestal. None near the gate to the stairs, the torii or the lanterns. All of them
	// stay outside the kerb (the play area's walls stand at ArenaHalfSize, inside it): they have no collision, so a
	// drift James could reach would be one he runs straight through.
	if (UInstancedStaticMeshComponent* Banks = Instances(SnowEmbankment, TEXT("Embankment")))
	{
		constexpr float KerbOut = 1444.f;
		const FVector2D Keep[] = { { -950.f, -1640.f }, { -950.f, 1640.f }, { 450.f, -1640.f }, { 450.f, 1640.f } };
		// Behind each pedestal (the ring at ArenaHalfSize - 150, as SpawnLaunchers): where the line out from the middle
		// through it meets the kerb, so from the game camera the drift sits just past the pedestal, over the railing.
		// Not on the +X side's middle, which stays open toward the stairs.
		struct FBehind { FVector2D Spot; float Yaw; };
		TArray<FBehind, TInlineAllocator<8>> Behind;
		{
			const float Step = 360.f / FMath::Max(1, LauncherCount);
			for (int32 Index = 0; Index < LauncherCount; ++Index)
			{
				const float Radians = FMath::DegreesToRadians(Step * Index + Step * 0.5f);
				const FVector2D Dir(FMath::Cos(Radians), FMath::Sin(Radians));
				const bool bOnX = FMath::Abs(Dir.X) >= FMath::Abs(Dir.Y);
				const float Out = KerbOut + 105.f;
				float Along = (bOnX ? Dir.Y / FMath::Abs(Dir.X) : Dir.X / FMath::Abs(Dir.Y)) * Out;
				if (bOnX && Dir.X > 0.f && FMath::Abs(Along) < 700.f)
				{
					continue;
				}
				// Slid along the kerb, clear of a lantern's foot.
				for (const FVector2D& Lamp : Keep)
				{
					const float LampAlong = bOnX ? Lamp.Y : Lamp.X;
					const float LampOut = bOnX ? Lamp.X : Lamp.Y;
					if (FMath::Sign(LampOut) == FMath::Sign(bOnX ? Dir.X : Dir.Y) && FMath::Abs(Along - LampAlong) < 340.f)
					{
						Along = LampAlong + (Along >= LampAlong ? 340.f : -340.f);
					}
				}
				const FVector2D Spot = bOnX ? FVector2D(FMath::Sign(Dir.X) * Out, Along) : FVector2D(Along, FMath::Sign(Dir.Y) * Out);
				const float Yaw = bOnX ? (Dir.X > 0.f ? 90.f : -90.f) : (Dir.Y > 0.f ? 180.f : 0.f);
				Behind.Add({ Spot, Yaw });
			}
		}
		for (int32 Side = 0; Side < 4; ++Side)
		{
			// Side 0: +X (toward the stairs), 1: -X, 2: +Y, 3: -Y. Local X runs along the side, the slope (+Y) faces in.
			const float Yaw = Side == 0 ? 90.f : Side == 1 ? -90.f : Side == 2 ? 180.f : 0.f;
			for (float Along = -KerbOut - 150.f; Along <= KerbOut + 150.f; Along += FabRng.FRandRange(330.f, 420.f))
			{
				const float Scale = FabRng.FRandRange(0.75f, 1.25f);
				const float Out = KerbOut + 95.f * Scale + FabRng.FRandRange(0.f, 70.f);
				const FVector2D Spot = Side == 0 ? FVector2D(Out, Along) : Side == 1 ? FVector2D(-Out, Along)
					: Side == 2 ? FVector2D(Along, Out) : FVector2D(Along, -Out);
				if (Side == 0 && FMath::Abs(Along) < 700.f)
				{
					continue;
				}
				bool bClear = true;
				for (const FVector2D& Lamp : Keep)
				{
					bClear &= FVector2D::Distance(Lamp, Spot) > 230.f;
				}
				if (!bClear)
				{
					continue;
				}
				for (const FBehind& Pedestal : Behind)
				{
					bClear &= FVector2D::Distance(Pedestal.Spot, Spot) > 300.f;
				}
				if (!bClear)
				{
					// Room for a pedestal's own drift (below). Draw what this bank would have, so the rest keep theirs.
					for (int32 Draw = 0; Draw < 5; ++Draw)
					{
						FabRng.FRand();
					}
					continue;
				}
				const FVector At(Spot.X, Spot.Y, Top + SnowDriftDepth(Spot.X, Spot.Y) * 0.55f - 12.f);
				Banks->AddInstance(FTransform(FRotator(FabRng.FRandRange(-2.f, 2.f), Yaw + FabRng.FRandRange(-16.f, 16.f), FabRng.FRandRange(-2.f, 2.f)), At,
					FVector(Scale, Scale * FabRng.FRandRange(0.75f, 1.1f), Scale * FabRng.FRandRange(0.5f, 0.85f))), true);
			}
		}
		// The pedestals' drifts: square to the kerb (so the slope's foot, 92 cm in front of the spot at this scale, stays
		// just outside it) and a little fuller than their neighbours.
		for (const FBehind& Pedestal : Behind)
		{
			const FVector At(Pedestal.Spot.X, Pedestal.Spot.Y, Top + SnowDriftDepth(Pedestal.Spot.X, Pedestal.Spot.Y) * 0.55f - 12.f);
			Banks->AddInstance(FTransform(FRotator(0.f, Pedestal.Yaw + FabRng.FRandRange(-4.f, 4.f), 0.f), At,
				FVector(1.1f, 1.05f, 0.8f)), true);
		}
	}

	// Warm lamps against the cold: stone lanterns down both sides and at the top of the stairs, lit inside.
	auto WarmLight = [&](const FVector& At, float Candelas, float Radius) -> UPointLightComponent*
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		APointLight* Light = World->SpawnActor<APointLight>(At, FRotator::ZeroRotator, Params);
		if (!Light)
		{
			return nullptr;
		}
		UPointLightComponent* Component = Cast<UPointLightComponent>(Light->GetLightComponent());
		Component->SetMobility(EComponentMobility::Movable);
		Component->SetIntensityUnits(ELightUnits::Candelas);
		Component->SetIntensity(Candelas);
		Component->SetLightColor(FLinearColor(1.f, 0.55f, 0.25f));
		Component->SetAttenuationRadius(Radius);
		Component->SetSourceRadius(40.f);
		Component->SetCastShadows(false);
		Component->SetSpecularScale(0.3f);
		Component->bAffectTranslucentLighting = false;   // No lit translucency in level 2 (see StyleSnowLighting).
		Component->MarkRenderStateDirty();
		return Component;
	};
	const TCHAR* StoneLantern = TEXT("/Game/Dodge/Fab/stone_lantern/Japanese_Stone_Lantern_veniffjdb_Mid");
	struct FSnowLamp { float X, Y, Z, Height, Yaw; };
	const FSnowLamp Lamps[] = {
		{ -950.f, -1640.f, 0.f, 210.f, 0.f }, { -950.f, 1640.f, 0.f, 210.f, 180.f }, { 450.f, -1640.f, 0.f, 210.f, 0.f },
		{ 450.f, 1640.f, 0.f, 210.f, 180.f }, { 2800.f, -760.f, SnowPodiumTop, 190.f, 90.f }, { 2800.f, 760.f, SnowPodiumTop, 190.f, -90.f },
	};
	for (const FSnowLamp& Lamp : Lamps)
	{
		const float Sink = Lamp.Z > 0.f ? 0.f : SnowDriftDepth(Lamp.X, Lamp.Y) * 0.6f;
		const FVector Base(Lamp.X, Lamp.Y, Top + Lamp.Z + Sink - 10.f);
		SpawnDressedProp({ StoneLantern }, Base, FRotator(0.f, Lamp.Yaw, 0.f), Lamp.Height, TEXT("StoneLantern"));
		const FVector Flame = Base + FVector(0.f, 0.f, Lamp.Height * 0.6f);
		SpawnShape(DodgeFX::SphereMesh(), Flame, FVector(Lamp.Height * 0.05f), FRotator::ZeroRotator, FLinearColor(1.f, 0.5f, 0.15f), 0.8f, 0.f, 3.f, false);
		// The podium lanterns sit beside the bright shrine, so they burn lower.
		const float Candelas = Lamp.Z > 0.f ? 140.f : 160.f;
		if (UPointLightComponent* Light = WarmLight(Flame, Candelas, 1200.f))
		{
			FlickerLights.Add(Light);
			FlickerCandelas.Add(Candelas);
		}
	}
	// Two hanging bronze lanterns under the front eaves.
	for (const float Side : { -1.f, 1.f })
	{
		const FVector Hang(SnowHallCentre.X - 450.f - 120.f, Side * 380.f, SnowEaveZ - 150.f);
		SpawnDressedProp({ TEXT("/Game/Dodge/Fab/metal_lantern/Japanese_Metal_Lantern_vfvjddova_Mid") }, Hang, FRotator(0.f, 0.f, 0.f), 80.f,
			TEXT("MetalLantern"));
		SpawnShape(DodgeFX::SphereMesh(), Hang + FVector(0.f, 0.f, 34.f), FVector(6.f), FRotator::ZeroRotator, FLinearColor(1.f, 0.5f, 0.15f), 0.8f, 0.f, 3.f, false);
		if (UPointLightComponent* Light = WarmLight(Hang + FVector(0.f, 0.f, 34.f), 220.f, 1000.f))
		{
			FlickerLights.Add(Light);
			FlickerCandelas.Add(220.f);
		}
	}
	// The braziers at the foot of the stairs: a fire in each bowl (soft glowing flames that flicker in
	// UpdateSnowArena), embers rising from it, and a strong warm light.
	UMaterialInterface* FlameMaterial = DodgeFX::GlowMaterial();
	for (const FVector2D& Spot : SnowBraziers)
	{
		const FVector Bowl(Spot.X, Spot.Y, Top + 85.f + 30.f);
		for (int32 Tongue = 0; Tongue < 3; ++Tongue)
		{
			const FVector Offset(Rng.FRandRange(-12.f, 12.f), Rng.FRandRange(-12.f, 12.f), 22.f + 10.f * Tongue);
			const FVector Scale = FVector(0.35f, 0.35f, 0.8f) * (1.f - 0.2f * Tongue);
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			if (AStaticMeshActor* Flame = World->SpawnActor<AStaticMeshActor>(Bowl + Offset, FRotator::ZeroRotator, Params))
			{
				UStaticMeshComponent* Component = Flame->GetStaticMeshComponent();
				Component->SetMobility(EComponentMobility::Movable);
				Component->SetStaticMesh(DodgeFX::SphereMesh());
				Component->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
				Component->SetCastShadow(false);
				if (UMaterialInstanceDynamic* Material = Component->CreateDynamicMaterialInstance(0, FlameMaterial))
				{
					Material->SetVectorParameterValue(TEXT("Color"), Tongue == 0 ? FLinearColor(1.f, 0.42f, 0.1f) : FLinearColor(1.f, 0.62f, 0.25f));
					Material->SetScalarParameterValue(TEXT("Glow"), 2.f + 0.5f * Tongue);
					Material->SetScalarParameterValue(TEXT("Softness"), 1.8f);
					Material->SetScalarParameterValue(TEXT("WhiteCore"), 0.2f);
					Material->SetScalarParameterValue(TEXT("Fade"), 1.f);
				}
				Flame->SetActorScale3D(Scale);
				FlickerFlames.Add(Component);
				FlickerFlameScales.Add(Scale);
			}
		}
		if (UPointLightComponent* Light = WarmLight(Bowl + FVector(0.f, 0.f, 70.f), 800.f, 1800.f))
		{
			FlickerLights.Add(Light);
			FlickerCandelas.Add(800.f);
		}
	}

	// The night sky: a dome far beyond the mountains, with the moon low over the valley.
	if (UMaterialInterface* SkyMaterial = SnowLevelMaterial(TEXT("M_NightSky")))
	{
		if (AStaticMeshActor* Sky = SpawnShape(DodgeFX::SphereMesh(), FVector::ZeroVector, FVector(9000000.f), FRotator::ZeroRotator,
			FLinearColor::Black, 1.f, 0.f, 0.f, false))
		{
			UStaticMeshComponent* Component = Sky->GetStaticMeshComponent();
			Component->SetCastShadow(false);
			Component->bAffectDistanceFieldLighting = false;
			Component->SetAffectDynamicIndirectLighting(false);
			UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(SkyMaterial, this);
			Material->SetVectorParameterValue(TEXT("MoonDirection"), FLinearColor(SnowMoonInSky.X, SnowMoonInSky.Y, SnowMoonInSky.Z, 0.f));
			// Fewer, brighter stars: the material's defaults make a fine noise that reads as grain.
			Material->SetScalarParameterValue(TEXT("StarThreshold"), 0.9f);
			Material->SetScalarParameterValue(TEXT("StarBrightness"), 2.5f);
			Component->SetMaterial(0, Material);
		}
	}

	// Falling snow, blown across the pass.
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Params.bDeferConstruction = true;
		if (ADodgeAmbience* Snow = World->SpawnActor<ADodgeAmbience>(ADodgeAmbience::StaticClass(), FTransform::Identity, Params))
		{
			Snow->SetSnow(true);
			Snow->FinishSpawning(FTransform::Identity);
		}
	}

	StyleSnowLighting();
}

void ADodgeGameMode::StyleSnowLighting()
{
	UWorld* World = GetWorld();

	// As level 1 (see StyleLighting): TSR's history at 100% keeps 3200x1800 near 60 fps on this Mac.
	if (IConsoleVariable* TSRHistory = IConsoleManager::Get().FindConsoleVariable(TEXT("r.TSR.History.ScreenPercentage")))
	{
		TSRHistory->Set(100.f, ECVF_SetByGameSetting);
	}

	// No Nanite shadows in level 2 (see BuildSnowArena's CastThroughProxy), put back when this world goes, so level 1
	// keeps its own.
	if (IConsoleVariable* NaniteShadows = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Shadow.Nanite")))
	{
		static TWeakObjectPtr<UWorld> SetFor;
		static int32 Previous = 1;
		static bool bHooked = false;
		if (!SetFor.IsValid())
		{
			Previous = NaniteShadows->GetInt();
		}
		SetFor = World;
		NaniteShadows->Set(0, ECVF_SetByGameSetting);
		if (!bHooked)
		{
			bHooked = true;
			FWorldDelegates::OnWorldCleanup.AddLambda([](UWorld* Cleaned, bool, bool)
			{
				if (Cleaned && Cleaned == SetFor.Get())
				{
					SetFor.Reset();
					if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Shadow.Nanite")))
					{
						Variable->Set(Previous, ECVF_SetByGameSetting);
					}
				}
			});
		}
	}

	// Exposure a little up from 0.25 (Dec 2026, with the Megascans snow): the play area's snow reads bright and clean
	// from the game camera, and the night still reads as night.
	float MoonLux = 3.f, ExposureBias = 0.5f, FogDensity = 0.0014f, CloudDensity = 0.45f;
	const TCHAR* CommandLine = FCommandLine::Get();
	FParse::Value(CommandLine, TEXT("DodgeMoonLux="), MoonLux);
	FParse::Value(CommandLine, TEXT("DodgeExposure="), ExposureBias);
	FParse::Value(CommandLine, TEXT("DodgeFog="), FogDensity);
	FParse::Value(CommandLine, TEXT("DodgeCloud="), CloudDensity);

	// The daytime sky and its clouds go: the night sky is the dome (BuildSnowArena), which the sky light captures.
	TArray<AActor*> DaySky;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		const FString Kind = It->GetClass()->GetName();
		if (Kind == TEXT("SkyAtmosphere") || Kind == TEXT("VolumetricCloud"))
		{
			DaySky.Add(*It);
		}
	}
	for (AActor* Actor : DaySky)
	{
		Actor->Destroy();
	}

	// Moonlight: cold, blue-white, from the left and a little ahead, with long soft shadows across the snow.
	for (TActorIterator<ADirectionalLight> It(World); It; ++It)
	{
		It->SetActorRotation(SnowMoonLight);
		if (UDirectionalLightComponent* Moon = Cast<UDirectionalLightComponent>(It->GetLightComponent()))
		{
			Moon->SetLightColor(FLinearColor(0.6f, 0.72f, 1.f));
			Moon->SetIntensity(MoonLux);
			Moon->SetVolumetricScatteringIntensity(0.f);
			Moon->bEnableLightShaftBloom = false;
			Moon->LightSourceAngle = 0.8f;
			// Nothing in level 2 is lit translucency (mist, snowflakes, rings and FX are all unlit), so no light
			// fills the translucency lighting volume (~0.4 ms at 3200x1800).
			Moon->bAffectTranslucentLighting = false;
			Moon->MarkRenderStateDirty();
		}
	}
	for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
	{
		// A thin cold haze, glowing a little toward the moon, over a sea of cloud in the valley far below.
		It->SetActorLocation(FVector(0.f, 0.f, 0.f));
		UExponentialHeightFogComponent* Fog = It->GetComponent();
		Fog->SetFogDensity(FogDensity);
		Fog->SetFogHeightFalloff(0.18f);
		Fog->SetStartDistance(2500.f);
		Fog->SetFogInscatteringColor(FLinearColor(0.06f, 0.08f, 0.13f));
		Fog->SetDirectionalInscatteringExponent(6.f);
		Fog->SetDirectionalInscatteringStartDistance(6000.f);
		Fog->SetDirectionalInscatteringColor(FLinearColor(0.14f, 0.18f, 0.28f));
		Fog->SetFogMaxOpacity(0.97f);
		Fog->SecondFogData.FogDensity = CloudDensity;
		Fog->SecondFogData.FogHeightFalloff = 3.f;
		Fog->SecondFogData.FogHeightOffset = -1800.f;
		Fog->SetVolumetricFog(false);
		Fog->MarkRenderStateDirty();
	}
	for (TActorIterator<ASkyLight> It(World); It; ++It)
	{
		if (USkyLightComponent* Sky = It->GetLightComponent())
		{
			Sky->SetLightColor(FLinearColor(0.55f, 0.68f, 1.f));
			Sky->SetIntensity(1.4f);
			Sky->RecaptureSky();
		}
	}

	// Character lights, on lighting channel 1 only (UpdateSnowArena puts every character on it): a soft cool fill
	// from the game camera's side and a rim from beyond, so dark outfits read against the snow. No shadows; the
	// arena itself (channel 0) does not see them.
	struct FCharacterLight { FRotator Rotation; float Lux; FLinearColor Color; };
	const FCharacterLight CharacterLights[] = {
		{ FRotator(-30.f, 10.f, 0.f), 2.2f, FLinearColor(0.75f, 0.84f, 1.f) },
		{ FRotator(-20.f, 195.f, 0.f), 3.5f, FLinearColor(0.7f, 0.82f, 1.f) },
	};
	for (const FCharacterLight& Spec : CharacterLights)
	{
		FActorSpawnParameters LightParams;
		LightParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (ADirectionalLight* Light = World->SpawnActor<ADirectionalLight>(FVector::ZeroVector, Spec.Rotation, LightParams))
		{
			if (UDirectionalLightComponent* Component = Cast<UDirectionalLightComponent>(Light->GetLightComponent()))
			{
				Component->SetMobility(EComponentMobility::Movable);
				Component->SetIntensity(Spec.Lux);
				Component->SetLightColor(Spec.Color);
				Component->SetCastShadows(false);
				Component->SetAtmosphereSunLight(false);
				Component->SetVolumetricScatteringIntensity(0.f);
				Component->SetSpecularScale(0.6f);
				Component->SetLightingChannels(false, true, false);
			Component->bAffectTranslucentLighting = false;
				Component->MarkRenderStateDirty();
			}
		}
	}

	// The grade: cold and clear. Blue in the shadows, a little less saturation (the lamps stay warm), deeper vignette,
	// a soft bloom so the lamps, the moon and the ice glow.
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (APostProcessVolume* Post = World->SpawnActor<APostProcessVolume>(FVector::ZeroVector, FRotator::ZeroRotator, Params))
	{
		Post->bUnbound = true;
		Post->Priority = 10.f;
		FPostProcessSettings& Settings = Post->Settings;
		Settings.bOverride_VignetteIntensity = true;
		Settings.VignetteIntensity = 0.42f;
		Settings.bOverride_BloomIntensity = true;
		Settings.BloomIntensity = 0.7f;
		Settings.bOverride_BloomThreshold = true;
		Settings.BloomThreshold = 1.1f;
		Settings.bOverride_AutoExposureBias = true;
		Settings.AutoExposureBias = ExposureBias;
		Settings.bOverride_AutoExposureSpeedUp = true;
		Settings.AutoExposureSpeedUp = 2.f;
		Settings.bOverride_AutoExposureSpeedDown = true;
		Settings.AutoExposureSpeedDown = 1.f;
		Settings.bOverride_ColorContrast = true;
		Settings.ColorContrast = FVector4(1.1f, 1.1f, 1.1f, 1.f);
		Settings.bOverride_ColorSaturation = true;
		Settings.ColorSaturation = FVector4(1.f, 1.f, 1.f, 0.95f);
		Settings.bOverride_ColorGainShadows = true;
		Settings.ColorGainShadows = FVector4(0.9f, 0.97f, 1.12f, 1.f);
		Settings.bOverride_FilmGrainIntensity = true;
		Settings.FilmGrainIntensity = 0.06f;
		Settings.bOverride_SceneFringeIntensity = true;
		Settings.SceneFringeIntensity = 0.12f;
		Settings.bOverride_MotionBlurAmount = true;
		Settings.MotionBlurAmount = 0.15f;
		Settings.bOverride_MotionBlurMax = true;
		Settings.MotionBlurMax = 2.f;
		Settings.bOverride_LumenReflectionQuality = true;
		Settings.LumenReflectionQuality = 1.f;
		Settings.bOverride_LumenSceneLightingQuality = true;
		Settings.LumenSceneLightingQuality = 1.f;
	}
}

void ADodgeGameMode::UpdateSnowArena(float DeltaSeconds)
{
	// Every character (James, the throwers, anyone spawned later) joins lighting channel 1, where the soft character
	// lights live (StyleSnowLighting); they keep channel 0, so the moon and lamps still light them.
	// Was: every 0.5 s a walk over every skeletal mesh component in the process. Now every actor once, each new actor
	// as it spawns (BuildSnowArena's handler), and twice a second only the characters that can grow a body later.
	CharacterLightCountdown -= DeltaSeconds;
	if (CharacterLightCountdown <= 0.f)
	{
		CharacterLightCountdown = 0.5f;
		if (!bCharacterLightScanned)
		{
			bCharacterLightScanned = true;
			for (TActorIterator<AActor> It(GetWorld()); It; ++It)
			{
				JoinCharacterLights(*It);
			}
		}
		JoinCharacterLights(UGameplayStatics::GetPlayerPawn(this, 0));
		for (ADodgeLauncher* Launcher : Launchers)
		{
			JoinCharacterLights(Launcher);
		}
		for (ADodgeShadowClone* Clone : Clones)
		{
			JoinCharacterLights(Clone);
		}
	}

	// The lamps and braziers flicker: two slow waves and a fast one, different for each.
	const float Time = GetWorld()->GetTimeSeconds();
	for (int32 Index = 0; Index < FlickerLights.Num(); ++Index)
	{
		if (UPointLightComponent* Light = FlickerLights[Index])
		{
			const float Offset = Index * 1.7f;
			const float Flicker = 0.86f + 0.08f * FMath::Sin(Time * 7.3f + Offset) + 0.05f * FMath::Sin(Time * 13.1f + Offset * 2.3f)
				+ 0.04f * FMath::Sin(Time * 23.f + Offset * 0.7f);
			Light->SetIntensity(FlickerCandelas[Index] * Flicker);
		}
	}
	for (int32 Index = 0; Index < FlickerFlames.Num(); ++Index)
	{
		if (UStaticMeshComponent* Flame = FlickerFlames[Index])
		{
			const float Offset = Index * 2.1f;
			const float Lick = 1.f + 0.18f * FMath::Sin(Time * 9.f + Offset) + 0.1f * FMath::Sin(Time * 17.f + Offset * 1.3f);
			const float Sway = 0.08f * FMath::Sin(Time * 5.f + Offset);
			const FVector Base = FlickerFlameScales[Index];
			Flame->SetWorldScale3D(FVector(Base.X * (1.f - 0.3f * (Lick - 1.f)), Base.Y * (1.f + Sway), Base.Z * Lick));
		}
	}
	// Embers drifting up from the braziers.
	EmberCountdown -= DeltaSeconds;
	if (EmberCountdown <= 0.f)
	{
		EmberCountdown = FMath::FRandRange(0.12f, 0.25f);
		const FVector2D& Spot = SnowBraziers[FMath::RandRange(0, 1)];
		DodgeFX::Motes(this, FVector(Spot.X, Spot.Y, DodgeArena::FloorTopZ + 150.f), FLinearColor(1.f, 0.45f, 0.12f), 1, 18.f, 160.f, 0.5f, 1.4f);
	}
}

void ADodgeGameMode::JoinCharacterLights(AActor* Actor) const
{
	if (!IsValid(Actor))
	{
		return;
	}
	TInlineComponentArray<USkeletalMeshComponent*> Meshes(Actor);
	for (USkeletalMeshComponent* Mesh : Meshes)
	{
		if (Mesh && !Mesh->LightingChannels.bChannel1)
		{
			Mesh->SetLightingChannels(true, true, Mesh->LightingChannels.bChannel2);
		}
	}
}

// ---- -DodgeArenaTour: the arena from the game camera and from wide angles, with screenshots ----------------

void ADodgeGameMode::UpdateArenaTour(float RealDeltaSeconds)
{
	static const bool bTour = FParse::Param(FCommandLine::Get(), TEXT("DodgeArenaTour"));
	if (!bTour)
	{
		return;
	}
	ADodgeCharacter* Player = Cast<ADodgeCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	APlayerController* Controller = UGameplayStatics::GetPlayerController(this, 0);
	if (!Player || !Controller)
	{
		return;
	}
	if (ArenaTourClock < 0.f)
	{
		ArenaTourClock = 0.f;
		UE_LOG(LogTemp, Display, TEXT("DodgeArenaTour: started on level %d"), LevelNumber);
	}
	ArenaTourClock += RealDeltaSeconds;

	// Actions: 0 start the round (god mode), 1 screenshot, 2 camera, 3 icicles round the player, 4 HUD off, 5 HUD on,
	// 6 quit, 7 a scatter of icicles ahead, 8 James moved to (X, Y) (close looks at the throwers and their pedestals).
	struct FTourStep { float Time; int32 Action; float Pitch, Yaw, Distance, X, Y; };
	static const FTourStep Steps[] = {
		{ 0.5f, 0 },
		{ 2.2f, 1 },                                   // Game camera: "LEVEL 2" banner
		{ 3.0f, 3 },                                   // Icicles: one ahead, one to the side
		{ 3.3f, 1 }, { 3.75f, 1 }, { 4.1f, 1 }, { 4.35f, 1 },
		{ 4.6f, 2, -24.f, 0.f, 1100.f }, { 5.4f, 1 },   // The camera as a move pushes it in
		{ 5.5f, 4 },
		{ 5.6f, 2, -10.f, 0.f, 1500.f }, { 6.4f, 1 },   // Low and wide, toward the shrine
		{ 6.5f, 2, -4.f, -40.f, 2400.f }, { 7.4f, 1 },  // Toward the valley and the moon
		{ 7.5f, 2, -8.f, 35.f, 2200.f }, { 8.4f, 1 },   // Toward the frozen waterfall and the right-hand cliff
		{ 8.5f, 2, -55.f, 0.f, 3200.f }, { 9.4f, 1 },   // High overview
		{ 9.5f, 2, -18.f, 180.f, 1800.f }, { 10.4f, 1 },// Looking back down the pass
		{ 10.5f, 2, -14.f, 15.f, 600.f }, { 11.3f, 1 }, // Close on James in the snow
		{ 11.4f, 5 },
		{ 11.5f, 2, -40.f, 0.f, 1250.f },               // Back to the game camera, wave 1 under way
		{ 14.5f, 7 }, { 15.1f, 1 }, { 15.5f, 1 },
		{ 18.f, 1 }, { 21.f, 1 }, { 24.f, 1 }, { 27.f, 1 },
		// Close on the throwers: two pedestals ahead, then the far corner from low down, HUD off.
		{ 27.2f, 4 }, { 27.3f, 8, 0.f, 0.f, 0.f, 900.f, 150.f }, { 27.35f, 2, -10.f, 30.f, 380.f }, { 28.2f, 1 },
		{ 28.3f, 8, 0.f, 0.f, 0.f, 150.f, 900.f }, { 28.35f, 2, -10.f, 60.f, 380.f }, { 29.2f, 1 },
		// The game camera near the edges, HUD on: the far corner by a master's plinth, the near corner, a side.
		{ 29.3f, 5 },
		{ 29.35f, 8, 0.f, 0.f, 0.f, 1000.f, 950.f }, { 29.4f, 2, -40.f, 0.f, 1250.f }, { 30.4f, 1 },
		{ 30.5f, 8, 0.f, 0.f, 0.f, -950.f, -1000.f }, { 31.5f, 1 },
		{ 31.6f, 8, 0.f, 0.f, 0.f, 200.f, -1150.f }, { 32.6f, 1 },
		{ 32.8f, 6 },
	};
	// -DodgeTourNoShots: the same tour without screenshots (for timing frames).
	static const bool bNoShots = FParse::Param(FCommandLine::Get(), TEXT("DodgeTourNoShots"));
	while (ArenaTourStep < static_cast<int32>(UE_ARRAY_COUNT(Steps)) && ArenaTourClock >= Steps[ArenaTourStep].Time)
	{
		const FTourStep& Step = Steps[ArenaTourStep++];
		// Icicles belong to level 2 only; elsewhere the tour just looks.
		if ((Step.Action == 3 || Step.Action == 7) && LevelNumber != 2)
		{
			continue;
		}
		if (Step.Action == 1 && bNoShots)
		{
			continue;
		}
		UE_LOG(LogTemp, Display, TEXT("DodgeArenaTour: step %d (action %d) at %.2fs"), ArenaTourStep - 1, Step.Action, ArenaTourClock);
		switch (Step.Action)
		{
		case 0:
			Player->SetGodMode(true);
			if (bWaitingToStart)
			{
				BeginRound();
			}
			break;
		case 1: Controller->ConsoleCommand(TEXT("HighResShot 1")); break;
		case 2:
			Player->SetCameraAngle(Step.Pitch, Step.Yaw);
			Player->SetCameraDistance(Step.Distance, false);
			break;
		case 3:
			SpawnIcicle(Player->GetActorLocation() + FVector(330.f, -60.f, 0.f), 1.f);
			SpawnIcicle(Player->GetActorLocation() + FVector(40.f, 320.f, 0.f), 1.3f);
			break;
		case 4: if (Controller->GetHUD()) { Controller->GetHUD()->bShowHUD = false; } break;
		case 5: if (Controller->GetHUD()) { Controller->GetHUD()->bShowHUD = true; } break;
		case 6: Controller->ConsoleCommand(TEXT("quit")); break;
		case 8:
			Player->SetActorLocation(FVector(Step.X, Step.Y, Player->GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
			break;
		case 7:
			for (int32 Index = 0; Index < 4; ++Index)
			{
				SpawnIcicle(Player->GetActorLocation() + FVector(250.f + 180.f * Index, -300.f + 200.f * Index, 0.f), 0.9f + 0.12f * Index);
			}
			break;
		default: break;
		}
	}
}

void ADodgeGameMode::BuildIcePatches(UMaterialInterface* IceMaterial)
{
	// Level 2's ice patches, where DodgeFooting's table puts them (the footing reads the same shapes): glossy dark
	// blue ice a few millimetres proud of the snow, with frosted cracks across it, so they read as ice from the game
	// camera. One procedural mesh for them all: the ice in one section, the cracks in another. No collision (the snow
	// floor below carries him) and no shadow.
	UWorld* World = GetWorld();
	if (!World || !IceMaterial)
	{
		return;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* Holder = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
	if (!Holder)
	{
		return;
	}
	UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(Holder, TEXT("IcePatches"));
	Mesh->SetMobility(EComponentMobility::Static);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(false);
	Holder->SetRootComponent(Mesh);
	Mesh->RegisterComponent();

	// The snow's top is 0.9 over FloorTopZ (Tools/make_snow.py); each shape of a patch sits a hair over the last.
	const float SnowTop = DodgeArena::FloorTopZ + 0.9f;
	constexpr int32 Segments = 56;
	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FColor> Colors;
	TArray<FProcMeshTangent> Tangents;
	TArray<FVector> CrackVertices;
	TArray<int32> CrackTriangles;
	TArray<FVector> CrackNormals;
	TArray<FVector2D> CrackUVs;
	// The glassy rim (a pale band inside the edge, where the ice is thin) and the moon's glints (soft streaks).
	TArray<FVector> RimVertices;
	TArray<int32> RimTriangles;
	TArray<FVector> GlintVertices;
	TArray<int32> GlintTriangles;
	auto AddQuad = [](TArray<FVector>& Into, TArray<int32>& Tris, const FVector& A, const FVector& B, const FVector& C, const FVector& D)
	{
		const int32 At = Into.Num();
		Into.Append({ A, B, C, D });
		Tris.Append({ At, At + 1, At + 2, At, At + 2, At + 3, At, At + 2, At + 1, At, At + 3, At + 2 });
	};
	const TConstArrayView<DodgeFooting::FIceShape> Shapes = DodgeFooting::IceShapes();
	float TopZ = SnowTop;
	/** Whether a floor point is well inside one of the shapes other than Self (where the rim would cross the ice). */
	auto InsideAnother = [&Shapes](const FVector2D& Point, int32 Self)
	{
		for (int32 Other = 0; Other < Shapes.Num(); ++Other)
		{
			if (Other == Self)
			{
				continue;
			}
			const DodgeFooting::FIceShape& Shape = Shapes[Other];
			const FVector2D Local = (Point - Shape.Centre).GetRotated(-Shape.YawDegrees);
			if (Local.Size() < DodgeFooting::ShapeRadius(Shape, FMath::Atan2(Local.Y, Local.X)) - 4.f)
			{
				return true;
			}
		}
		return false;
	};
	for (int32 ShapeIndex = 0; ShapeIndex < Shapes.Num(); ++ShapeIndex)
	{
		const DodgeFooting::FIceShape& Shape = Shapes[ShapeIndex];
		const float Z = SnowTop + 0.35f + 0.035f * ShapeIndex;
		TopZ = FMath::Max(TopZ, Z);
		const float Yaw = FMath::DegreesToRadians(Shape.YawDegrees);
		const FVector2D AxisX(FMath::Cos(Yaw), FMath::Sin(Yaw));
		const FVector2D AxisY(-AxisX.Y, AxisX.X);
		auto ToWorld = [&Shape, &AxisX, &AxisY](float LocalX, float LocalY, float AtZ)
		{
			const FVector2D Point = Shape.Centre + AxisX * LocalX + AxisY * LocalY;
			return FVector(Point.X, Point.Y, AtZ);
		};
		// The ice: a fan round the shape's centre.
		const int32 Base = Vertices.Num();
		Vertices.Add(ToWorld(0.f, 0.f, Z));
		for (int32 Step = 0; Step < Segments; ++Step)
		{
			const float Angle = UE_TWO_PI * Step / Segments;
			const float Edge = DodgeFooting::ShapeRadius(Shape, Angle);
			Vertices.Add(ToWorld(Edge * FMath::Cos(Angle), Edge * FMath::Sin(Angle), Z));
		}
		for (int32 Step = 0; Step < Segments; ++Step)
		{
			// Both windings, so one of them faces up whichever way round the fan goes (the other is culled).
			const int32 Here = Base + 1 + Step;
			const int32 Next = Base + 1 + (Step + 1) % Segments;
			Triangles.Append({ Base, Next, Here, Base, Here, Next });
		}
		// The rim: from 86% of the edge out to the edge itself, a hair over the ice.
		for (int32 Step = 0; Step < Segments; ++Step)
		{
			const float A0 = UE_TWO_PI * Step / Segments, A1 = UE_TWO_PI * (Step + 1) / Segments;
			const float E0 = DodgeFooting::ShapeRadius(Shape, A0), E1 = DodgeFooting::ShapeRadius(Shape, A1);
			const float In0 = FMath::Max(E0 - FMath::Clamp(E0 * 0.14f, 7.f, 16.f), 0.f);
			const float In1 = FMath::Max(E1 - FMath::Clamp(E1 * 0.14f, 7.f, 16.f), 0.f);
			const float RimZ = Z + 0.12f;
			const float AMid = 0.5f * (A0 + A1), EMid = 0.5f * (E0 + E1);
			const FVector Middle = ToWorld(EMid * FMath::Cos(AMid), EMid * FMath::Sin(AMid), RimZ);
			if (InsideAnother(FVector2D(Middle.X, Middle.Y), ShapeIndex))
			{
				continue;
			}
			AddQuad(RimVertices, RimTriangles,
				ToWorld(In0 * FMath::Cos(A0), In0 * FMath::Sin(A0), RimZ), ToWorld(E0 * FMath::Cos(A0), E0 * FMath::Sin(A0), RimZ),
				ToWorld(E1 * FMath::Cos(A1), E1 * FMath::Sin(A1), RimZ), ToWorld(In1 * FMath::Cos(A1), In1 * FMath::Sin(A1), RimZ));
		}
		// Frosted cracks: a few jagged lines out from near the middle, each forking once, inside the edge.
		if (FMath::Max(Shape.Radii.X, Shape.Radii.Y) < 100.f)
		{
			continue;
		}
		// Glints (the main shape of each patch only): two thin parallel streaks, the same way on every patch (toward the moon).
		{
			const FVector2D Streak = FVector2D(0.8f, 0.6f).GetSafeNormal();
			const FVector2D Side(-Streak.Y, Streak.X);
			const float Size = FMath::Min(Shape.Radii.X, Shape.Radii.Y);
			const float GlintZ = Z + 0.2f;
			// A long one through the middle and a short one off to the side.
			const float Offsets[] = { 0.12f, -0.32f }, Lengths[] = { 1.3f, 0.75f }, Widths[] = { 0.035f, 0.025f };
			for (int32 Glint = 0; Glint < 2; ++Glint)
			{
				const float Offset = Offsets[Glint] * Size;
				const float Long = Lengths[Glint] * Size, Wide = FMath::Max(Widths[Glint] * Size, 1.8f);
				const FVector2D Mid = Shape.Centre + Side * Offset;
				auto At = [&](const FVector2D& P) { return FVector(P.X, P.Y, GlintZ); };
				// A thin diamond: pointed ends, so it reads as light on glass, not paint.
				const FVector2D Tip = Streak * Long * 0.5f;
				AddQuad(GlintVertices, GlintTriangles, At(Mid - Tip), At(Mid - Side * Wide), At(Mid + Tip), At(Mid + Side * Wide));
			}
		}
		FRandomStream Random(1931 + ShapeIndex * 71);
		const float CrackZ = Z + 0.25f;
		auto AddCrack = [&](FVector2D From, float Angle, float Length, float Width)
		{
			FVector2D Point = From;
			const int32 Pieces = 5;
			for (int32 Piece = 0; Piece < Pieces; ++Piece)
			{
				const float Turn = Angle + Random.FRandRange(-0.45f, 0.45f);
				const FVector2D Next = Point + FVector2D(FMath::Cos(Turn), FMath::Sin(Turn)) * (Length / Pieces);
				// Stay inside the ice.
				const float NextAngle = FMath::Atan2(Next.Y, Next.X);
				if (Next.Size() > DodgeFooting::ShapeRadius(Shape, NextAngle) * 0.86f)
				{
					break;
				}
				const float W0 = Width * (1.f - 0.7f * Piece / Pieces);
				const float W1 = Width * (1.f - 0.7f * (Piece + 1) / Pieces);
				const FVector2D Along = (Next - Point).GetSafeNormal();
				const FVector2D Across(-Along.Y, Along.X);
				const int32 At = CrackVertices.Num();
				CrackVertices.Add(ToWorld(Point.X + Across.X * W0, Point.Y + Across.Y * W0, CrackZ));
				CrackVertices.Add(ToWorld(Point.X - Across.X * W0, Point.Y - Across.Y * W0, CrackZ));
				CrackVertices.Add(ToWorld(Next.X - Across.X * W1, Next.Y - Across.Y * W1, CrackZ));
				CrackVertices.Add(ToWorld(Next.X + Across.X * W1, Next.Y + Across.Y * W1, CrackZ));
				// Both windings: whichever way the piece runs, one faces up.
				CrackTriangles.Append({ At, At + 1, At + 2, At, At + 2, At + 3, At, At + 2, At + 1, At, At + 3, At + 2 });
				Point = Next;
			}
			return Point;
		};
		const int32 Cracks = Random.RandRange(3, 4);
		const float Start = Random.FRandRange(0.f, UE_TWO_PI);
		for (int32 Crack = 0; Crack < Cracks; ++Crack)
		{
			const float Angle = Start + UE_TWO_PI * Crack / Cracks + Random.FRandRange(-0.4f, 0.4f);
			const FVector2D From(Random.FRandRange(-18.f, 18.f), Random.FRandRange(-12.f, 12.f));
			const float Reach = DodgeFooting::ShapeRadius(Shape, Angle);
			const FVector2D Mid = AddCrack(From, Angle, Reach * Random.FRandRange(0.45f, 0.6f), 2.2f);
			AddCrack(Mid, Angle + Random.FRandRange(0.5f, 0.9f) * (Random.FRand() < 0.5f ? -1.f : 1.f), Reach * 0.35f, 1.4f);
			AddCrack(Mid, Angle + Random.FRandRange(-0.2f, 0.2f), Reach * 0.4f, 1.6f);
		}
	}
	Normals.Init(FVector::UpVector, Vertices.Num());
	for (const FVector& Vertex : Vertices)
	{
		UVs.Add(FVector2D(Vertex.X, Vertex.Y) * 0.01f);
	}
	CrackNormals.Init(FVector::UpVector, CrackVertices.Num());
	for (const FVector& Vertex : CrackVertices)
	{
		CrackUVs.Add(FVector2D(Vertex.X, Vertex.Y) * 0.01f);
	}
	Mesh->CreateMeshSection(0, Vertices, Triangles, Normals, UVs, Colors, Tangents, false);
	Mesh->CreateMeshSection(1, CrackVertices, CrackTriangles, CrackNormals, CrackUVs, Colors, Tangents, false);
	auto FlatSection = [&Mesh, &Colors, &Tangents](int32 Section, const TArray<FVector>& Points, const TArray<int32>& Tris)
	{
		TArray<FVector> Up;
		Up.Init(FVector::UpVector, Points.Num());
		TArray<FVector2D> Map;
		for (const FVector& Point : Points)
		{
			Map.Add(FVector2D(Point.X, Point.Y) * 0.01f);
		}
		Mesh->CreateMeshSection(Section, Points, Tris, Up, Map, Colors, Tangents, false);
	};
	FlatSection(2, RimVertices, RimTriangles);
	FlatSection(3, GlintVertices, GlintTriangles);

	// Dark, glassy, clear blue ice that catches the moon; it reads against the white snow round it.
	UMaterialInstanceDynamic* Ice = UMaterialInstanceDynamic::Create(IceMaterial, this);
	Ice->SetVectorParameterValue(TEXT("IceColor"), FLinearColor(0.12f, 0.27f, 0.46f));
	Ice->SetScalarParameterValue(TEXT("Roughness"), 0.05f);
	Ice->SetVectorParameterValue(TEXT("GlowColor"), FLinearColor(0.3f, 0.6f, 1.f));
	Ice->SetScalarParameterValue(TEXT("Glow"), 0.26f);
	Mesh->SetMaterial(0, Ice);
	// The rim: thin, pale, glassy ice over the snow.
	UMaterialInstanceDynamic* Rim = UMaterialInstanceDynamic::Create(IceMaterial, this);
	Rim->SetVectorParameterValue(TEXT("IceColor"), FLinearColor(0.42f, 0.66f, 0.86f));
	Rim->SetScalarParameterValue(TEXT("Roughness"), 0.08f);
	Rim->SetVectorParameterValue(TEXT("GlowColor"), FLinearColor(0.45f, 0.75f, 1.f));
	Rim->SetScalarParameterValue(TEXT("Glow"), 0.3f);
	Mesh->SetMaterial(2, Rim);
	if (UMaterialInterface* Frost = DodgeFX::SurfaceMaterial())
	{
		UMaterialInstanceDynamic* Cracks = UMaterialInstanceDynamic::Create(Frost, this);
		Cracks->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.78f, 0.88f, 1.f));
		Cracks->SetScalarParameterValue(TEXT("Roughness"), 0.45f);
		Cracks->SetScalarParameterValue(TEXT("Metallic"), 0.f);
		Cracks->SetScalarParameterValue(TEXT("Glow"), 0.12f);
		Mesh->SetMaterial(1, Cracks);
		// The glints: the moon on wet glass, brighter than the snow round it.
		UMaterialInstanceDynamic* Glints = UMaterialInstanceDynamic::Create(Frost, this);
		Glints->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.85f, 0.95f, 1.f));
		Glints->SetScalarParameterValue(TEXT("Roughness"), 0.1f);
		Glints->SetScalarParameterValue(TEXT("Metallic"), 0.f);
		Glints->SetScalarParameterValue(TEXT("Glow"), 0.6f);
		Mesh->SetMaterial(3, Glints);
	}
	UE_LOG(LogTemp, Display, TEXT("Dodge: level 2 ice patches: %d shapes, %d crack quads, top %.2f cm over the floor"), Shapes.Num(),
		CrackVertices.Num() / 4, TopZ - DodgeArena::FloorTopZ);
}
