// The arena: the level's set (floor, walls, buildings, props), its lighting and the helpers that spawn shapes and meshes.
// Kept apart from DodgeGameMode.cpp (rules, waves, scoring, power-ups) so the two can be worked on separately.
#include "DodgeGameMode.h"
#include "DodgeAmbience.h"
#include "DodgeArenaLook.h"
#include "DodgeCharacter.h"
#include "DodgeFX.h"
#include "DodgeHUD.h"
#include "DodgeLauncher.h"
#include "DodgePlayerController.h"
#include "Components/StaticMeshComponent.h"
#include "Components/DecalComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundWave.h"
#include "HAL/PlatformTime.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/LightComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PointLight.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "EngineUtils.h"
#include "Math/RandomStream.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Engine/Texture.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Sound/SoundBase.h"
#include "Engine/Engine.h"
#include "HAL/IConsoleManager.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	/** How one material slot of the generated temple pieces looks (see Tools/make_temple.py for the slot names). */
	struct FTempleSurface
	{
		const TCHAR* Slot = nullptr;
		FLinearColor Color = FLinearColor::Gray;
		float Roughness = 0.7f;
		float Metallic = 0.f;
		float Mottle = 0.f;          // large soft blotches: how much they darken...
		float MottleScale = 300.f;   // ...and their size in cm
		float Speckle = 0.f;
		float SpeckleScale = 6.f;
		float Detail = 0.f;          // weathering from a photographed stone texture, projected from all sides
		float DetailScale = 220.f;
		bool bFoliage = false;
		bool bCastShadow = true;
		// Photographed (Fab) surfaces: the texture maps' path up to the map name (BaseColor/D, Normal/N, Roughness, AO).
		// With Maps set the slot uses M_DodgeTemplePBR, Color tints it and Roughness is used where there is no map.
		const TCHAR* Maps = nullptr;
		float UVScale = 1.f;          // repeats per metre (the generated pieces' UVs are in metres)
		float Desaturation = 0.f;
		float Macro = 0.f;            // brightness from the same map sampled ~6x larger, against visible repeats
		float NormalStrength = 1.f;
		float VertexColor = 0.f;      // how much the mesh's vertex colours (wear, moss) tint it
		bool bTwoSided = false;
	};

	const TCHAR* const StoneFloorMaps = TEXT("/Game/Dodge/Fab/shrine_stone_floor/Textures/Japanese_Shrine_Stone_Floor_tmgnacudy_2K_");
	const TCHAR* const WoodFacadeMaps = TEXT("/Game/Dodge/Fab/wooden_facade/Textures/Traditional_Japanese_Wooden_Facade_tlvkcfsn_2K_");
	const TCHAR* const RoofTileMaps = TEXT("/Game/Dodge/Fab/roof_tiles/Textures/Japanese_Roof_Tiles_vfgjddcew_2K_");
	const TCHAR* const CherryBarkMaps = TEXT("/Game/Dodge/Fab/cherry_tree/Textures/T_CherryBark_");

	// The palette: cool grey granite, vermilion lacquer and gold, dark slate tiles, white plaster, pink blossom,
	// dark green forest and blue-grey mountains.
	const FTempleSurface TempleSurfaces[] = {
		// Steps, kerbs, plinths and the podium's facing: the same photographed stone, at blocks of about 50 cm.
		{ .Slot = TEXT("Granite"), .Color = FLinearColor(1.1f, 1.18f, 1.3f), .Roughness = 0.8f, .Mottle = 0.2f, .MottleScale = 300.f,
			.Maps = StoneFloorMaps, .UVScale = 0.5f, .Desaturation = 0.72f, .Macro = 0.3f, .VertexColor = 1.f },
		{ .Slot = TEXT("Kerb"), .Color = FLinearColor(1.f, 1.07f, 1.18f), .Roughness = 0.82f, .Mottle = 0.2f, .MottleScale = 200.f,
			.Maps = StoneFloorMaps, .UVScale = 0.9f, .Desaturation = 0.72f, .Macro = 0.3f, .VertexColor = 1.f },
		// The courtyard: photographed shrine paving, 2.5 m per repeat (slabs of about 60 cm), cooled toward the granite
		// grey of the rest; the path's slabs are larger, paler and run the other way.
		{ .Slot = TEXT("Field"), .Color = FLinearColor(1.08f, 1.14f, 1.24f), .Roughness = 0.8f, .Mottle = 0.22f, .MottleScale = 700.f,
			.Maps = StoneFloorMaps, .UVScale = 0.4f, .Desaturation = 0.85f, .Macro = 0.5f, .VertexColor = 1.f },
		{ .Slot = TEXT("Path"), .Color = FLinearColor(1.2f, 1.26f, 1.36f), .Roughness = 0.8f, .Mottle = 0.15f, .MottleScale = 500.f,
			.Maps = StoneFloorMaps, .UVScale = 0.28f, .Desaturation = 0.85f, .Macro = 0.35f, .VertexColor = 1.f },
		{ .Slot = TEXT("Deck"), .Color = FLinearColor(0.75f, 0.68f, 0.62f), .Roughness = 0.7f, .Maps = WoodFacadeMaps, .UVScale = 0.25f,
			.Macro = 0.3f },
		{ .Slot = TEXT("WallBoard"), .Color = FLinearColor(0.7f, 0.6f, 0.52f), .Roughness = 0.7f, .Maps = WoodFacadeMaps, .UVScale = 0.25f,
			.Macro = 0.2f },
		// The Fab cherry tree: bark maps on its UVs; the blossom's colour is in its vertex colours.
		{ .Slot = TEXT("M_CherryBark"), .Color = FLinearColor(0.9f, 0.85f, 0.85f), .Roughness = 0.85f, .Maps = CherryBarkMaps },
		{ .Slot = TEXT("M_CherryBlossom"), .Color = FLinearColor(1.f, 0.88f, 0.92f), .Roughness = 0.7f, .bFoliage = true },
		// The Megascans modular shrine roof pieces (their own UVs and maps).
		{ .Slot = TEXT("RoofBottom"), .Color = FLinearColor(1.f, 1.f, 1.f), .Roughness = 0.6f,
			.Maps = TEXT("/Game/Dodge/Fab/shrine_roof_bottom/Textures/Modular_Shrine_Roof_Bottom_wkkmej0dw_Mid_2K_"), .bTwoSided = true },
		{ .Slot = TEXT("ShrineStairs"), .Color = FLinearColor(1.f, 1.05f, 1.13f), .Roughness = 0.8f,
			.Maps = TEXT("/Game/Dodge/Fab/shrine_stairs/Textures/Japanese_Shrine_Stairs_ud4mbgtfa_Mid_2K_"), .Desaturation = 0.5f },
		{ .Slot = TEXT("RoofTop"), .Color = FLinearColor(1.f, 1.f, 1.f), .Roughness = 0.6f,
			.Maps = TEXT("/Game/Dodge/Fab/shrine_roof_top/Textures/Modular_Shrine_Roof_Top_wkkmfaodw_Mid_2K_"), .bTwoSided = true },
		{ .Slot = TEXT("RoofApex"), .Color = FLinearColor(1.f, 1.f, 1.f), .Roughness = 0.6f,
			.Maps = TEXT("/Game/Dodge/Fab/shrine_roof_apex/Textures/Modular_Shrine_Roof_Apex_wkkmejcdw_Mid_2K_"), .bTwoSided = true },
		// The arena-look pass (Tools/make_arena_look.py, Temple_Courtyard): the dark granite flags inlaid round the play
		// floor's edge and in the medallion at its centre, a darker, cooler stone than the paving at a finer scale.
		{ .Slot = TEXT("Border"), .Color = FLinearColor(0.36f, 0.38f, 0.42f), .Roughness = 0.6f, .Mottle = 0.18f, .MottleScale = 260.f,
			.Maps = StoneFloorMaps, .UVScale = 0.85f, .Desaturation = 0.8f, .Macro = 0.35f, .VertexColor = 1.f },
		// The back terrace's dry garden: raked gravel, greyer and darker than the podium's.
		{ .Slot = TEXT("Raked"), .Color = FLinearColor(0.26f, 0.26f, 0.255f), .Roughness = 0.95f, .Mottle = 0.25f, .MottleScale = 260.f,
			.Speckle = 0.5f, .SpeckleScale = 0.9f },
		{ .Slot = TEXT("Joint"), .Color = FLinearColor(0.12f, 0.13f, 0.09f), .Roughness = 1.f, .Mottle = 0.4f, .MottleScale = 70.f },
		{ .Slot = TEXT("Gravel"), .Color = FLinearColor(0.48f, 0.48f, 0.47f), .Roughness = 0.95f, .Mottle = 0.18f, .MottleScale = 45.f,
			.Speckle = 0.55f, .SpeckleScale = 0.9f },
		{ .Slot = TEXT("WallStone"), .Color = FLinearColor(0.24f, 0.24f, 0.235f), .Roughness = 0.88f, .Mottle = 0.3f, .MottleScale = 170.f,
			.Speckle = 0.2f, .SpeckleScale = 2.5f, .Detail = 0.7f, .DetailScale = 260.f },
		{ .Slot = TEXT("Moss"), .Color = FLinearColor(0.045f, 0.07f, 0.025f), .Roughness = 0.95f, .Mottle = 0.4f, .MottleScale = 90.f },
		{ .Slot = TEXT("Lacquer"), .Color = FLinearColor(0.42f, 0.04f, 0.026f), .Roughness = 0.32f, .Mottle = 0.08f, .MottleScale = 90.f },
		{ .Slot = TEXT("Soffit"), .Color = FLinearColor(0.3f, 0.04f, 0.02f), .Roughness = 0.6f },
		{ .Slot = TEXT("Bronze"), .Color = FLinearColor(0.42f, 0.34f, 0.2f), .Roughness = 0.38f, .Metallic = 1.f, .Mottle = 0.35f, .MottleScale = 25.f },
		{ .Slot = TEXT("Gold"), .Color = FLinearColor(0.85f, 0.62f, 0.26f), .Roughness = 0.26f, .Metallic = 1.f, .Mottle = 0.1f, .MottleScale = 40.f },
		{ .Slot = TEXT("Wood"), .Color = FLinearColor(0.15f, 0.08f, 0.045f), .Roughness = 0.62f, .Mottle = 0.25f, .MottleScale = 50.f },
		{ .Slot = TEXT("WoodDark"), .Color = FLinearColor(0.03f, 0.02f, 0.015f), .Roughness = 0.8f },
		{ .Slot = TEXT("Plaster"), .Color = FLinearColor(0.72f, 0.7f, 0.65f), .Roughness = 0.9f, .Mottle = 0.08f, .MottleScale = 90.f,
			.Detail = 0.15f, .DetailScale = 400.f },
		// The hall's roof: photographed Japanese roof tiles (Megascans) over the modelled tile ribs.
		{ .Slot = TEXT("RoofTile"), .Color = FLinearColor(0.75f, 0.82f, 0.95f), .Roughness = 0.45f, .Mottle = 0.15f, .MottleScale = 600.f,
			.Maps = RoofTileMaps, .UVScale = 0.6f, .Desaturation = 0.6f, .Macro = 0.3f, .VertexColor = 1.f },
		{ .Slot = TEXT("Ridge"), .Color = FLinearColor(0.065f, 0.07f, 0.08f), .Roughness = 0.4f, .Mottle = 0.1f, .MottleScale = 200.f },
		{ .Slot = TEXT("Fascia"), .Color = FLinearColor(0.6f, 0.58f, 0.54f), .Roughness = 0.7f },
		{ .Slot = TEXT("Rope"), .Color = FLinearColor(0.42f, 0.34f, 0.16f), .Roughness = 0.92f, .Mottle = 0.2f, .MottleScale = 10.f },
		{ .Slot = TEXT("Paper"), .Color = FLinearColor(0.85f, 0.85f, 0.82f), .Roughness = 0.9f },
		{ .Slot = TEXT("Bark"), .Color = FLinearColor(0.06f, 0.045f, 0.04f), .Roughness = 0.85f, .Mottle = 0.3f, .MottleScale = 30.f,
			.Detail = 0.5f, .DetailScale = 70.f },
		{ .Slot = TEXT("FallenPetal"), .Color = FLinearColor(1.f, 0.78f, 0.8f), .Roughness = 0.7f, .bCastShadow = false },
		{ .Slot = TEXT("Blossom"), .Color = FLinearColor(1.f, 0.72f, 0.76f), .Roughness = 0.75f, .Mottle = 0.12f, .MottleScale = 120.f,
			.bFoliage = true },
		{ .Slot = TEXT("Ground"), .Color = FLinearColor(0.035f, 0.05f, 0.03f), .Roughness = 0.95f, .Mottle = 0.3f, .MottleScale = 2000.f },
		{ .Slot = TEXT("CedarTrunk"), .Color = FLinearColor(0.07f, 0.045f, 0.03f), .Roughness = 0.9f },
		{ .Slot = TEXT("Cedar"), .Color = FLinearColor(0.025f, 0.045f, 0.03f), .Roughness = 0.9f, .Mottle = 0.2f, .MottleScale = 400.f },
		{ .Slot = TEXT("Forest"), .Color = FLinearColor(0.035f, 0.055f, 0.045f), .Roughness = 0.9f, .Mottle = 0.25f, .MottleScale = 20000.f,
			.bCastShadow = false },
		{ .Slot = TEXT("Rock"), .Color = FLinearColor(0.2f, 0.21f, 0.24f), .Roughness = 0.9f, .Mottle = 0.25f, .MottleScale = 30000.f,
			.bCastShadow = false },
		{ .Slot = TEXT("Snow"), .Color = FLinearColor(0.85f, 0.87f, 0.9f), .Roughness = 0.8f, .Mottle = 0.1f, .MottleScale = 20000.f,
			.bCastShadow = false },
	};

	/** The Fab cherry trees round the hall: where (cm), how big (1 = the model's 11 m spread), which way they face. */
	struct FTempleTree
	{
		float X, Y, Size, Yaw;
	};
	const FTempleTree TempleTrees[] = {
		{ 1800.f, -1720.f, 1.0f, 20.f }, { 1850.f, 1700.f, 0.95f, 160.f }, { 2900.f, -1690.f, 0.9f, -60.f },
		{ 3000.f, 1720.f, 1.05f, 100.f }, { 4100.f, -1650.f, 0.95f, 200.f }, { 4150.f, 1680.f, 0.85f, -150.f },
	};

	/** Loads Maps + one of the names (the first that exists), e.g. ".../T_CherryBark_" + "D". */
	UTexture* LoadMap(const TCHAR* Maps, std::initializer_list<const TCHAR*> Names)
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

	/** The generated temple pieces, all modelled in world coordinates, so each is placed at the origin. */
	const TCHAR* TemplePieces[] = {
		TEXT("Temple_Paving"), TEXT("Temple_Railing"), TEXT("Temple_Podium"), TEXT("Temple_Hall"), TEXT("Temple_Walls"),
		TEXT("Temple_Land"), TEXT("Temple_Forest"), TEXT("Temple_Mountains"), TEXT("Temple_Pavilions"),
	};
}

namespace
{
	/**
	 * Wear on the court (M_DodgeGrime decals): grime along the railing, moss in the corners and at the terraces' feet,
	 * dark rings where the throwers' pedestals have stood for years, soft blotches that break up the paving's repeat, and
	 * a paler, foot-polished stretch down the middle. Thin boxes (4 cm either side of the floor), so they mark the stone
	 * and only the very soles of anything standing on it.
	 */
	void SpawnCourtyardWear(AActor* Owner, float Top)
	{
		UWorld* World = Owner ? Owner->GetWorld() : nullptr;
		UMaterialInterface* Grime = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Dodge/Materials/M_DodgeGrime.M_DodgeGrime"), nullptr,
			LOAD_NoWarn | LOAD_Quiet);
		if (!World || !Grime)
		{
			UE_LOG(LogTemp, Warning, TEXT("Dodge: M_DodgeGrime is missing (Tools/make_arena_look_materials.py): no wear on the court"));
			return;
		}
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AActor* Holder = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
		if (!Holder)
		{
			return;
		}
		USceneComponent* Root = NewObject<USceneComponent>(Holder, TEXT("Wear"));
		Holder->SetRootComponent(Root);
		Root->RegisterComponent();

		auto Look = [&](const FLinearColor& Color, float Opacity, float Pattern, float Bias, float Scale, float Roughness)
		{
			UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Grime, Holder);
			Material->SetVectorParameterValue(TEXT("Color"), Color);
			Material->SetScalarParameterValue(TEXT("Opacity"), Opacity);
			Material->SetScalarParameterValue(TEXT("PatternAmount"), Pattern);
			Material->SetScalarParameterValue(TEXT("PatternBias"), Bias);
			Material->SetScalarParameterValue(TEXT("PatternScale"), Scale);
			Material->SetScalarParameterValue(TEXT("Roughness"), Roughness);
			Material->SetScalarParameterValue(TEXT("Softness"), 0.65f);
			return Material;
		};
		UMaterialInstanceDynamic* Dirt = Look(FLinearColor(0.025f, 0.022f, 0.018f), 0.55f, 0.75f, 0.05f, 380.f, 0.92f);
		UMaterialInstanceDynamic* Blotch = Look(FLinearColor(0.03f, 0.028f, 0.024f), 0.38f, 0.6f, 0.15f, 900.f, 0.9f);
		UMaterialInstanceDynamic* Moss = Look(FLinearColor(0.022f, 0.04f, 0.012f), 0.65f, 0.85f, -0.05f, 220.f, 0.95f);
		UMaterialInstanceDynamic* Polish = Look(FLinearColor(0.2f, 0.19f, 0.17f), 0.14f, 0.5f, 0.2f, 700.f, 0.55f);

		int32 Count = 0;
		auto Decal = [&](UMaterialInterface* Material, float X, float Y, float Length, float Width, float Yaw, float Z)
		{
			UDecalComponent* Component = NewObject<UDecalComponent>(Holder);
			Component->SetupAttachment(Root);
			Component->SetDecalMaterial(Material);
			// The decal projects along its X axis: pointed straight down, 4 cm either side of the surface.
			Component->DecalSize = FVector(4.f, Width * 0.5f, Length * 0.5f);
			Component->SetRelativeLocationAndRotation(FVector(X, Y, Z), FRotator(-90.f, 0.f, Yaw));
			Component->SetFadeScreenSize(0.f);
			Component->RegisterComponent();
			++Count;
		};
		const float Floor = Top + 1.f;
		FRandomStream Rng(1213);
		const float Edge = 1330.f;
		for (int32 Side = 0; Side < 4; ++Side)
		{
			const bool bAlongY = Side < 2;
			const float Sign = Side % 2 == 0 ? 1.f : -1.f;
			for (const float Along : { -1000.f, -320.f, 380.f, 1060.f })
			{
				const float A = Along + Rng.FRandRange(-120.f, 120.f);
				const float Length = Rng.FRandRange(480.f, 720.f);
				const float Width = Rng.FRandRange(200.f, 300.f);
				if (bAlongY)
				{
					Decal(Dirt, Sign * Edge, A, Width, Length, 0.f, Floor);
				}
				else
				{
					Decal(Dirt, A, Sign * Edge, Length, Width, 0.f, Floor);
				}
			}
		}
		for (const float SX : { -1.f, 1.f })
		{
			for (const float SY : { -1.f, 1.f })
			{
				Decal(Moss, SX * 1340.f, SY * 1340.f, 380.f, 380.f, Rng.FRandRange(0.f, 90.f), Floor);
				// Moss at the foot of the terraces' risers, near the corners.
				Decal(Moss, SX * Rng.FRandRange(900.f, 1300.f), SY * 1475.f, 520.f, 150.f, 0.f, Top + 8.f);
			}
		}
		for (int32 Slot = 0; Slot < 8; ++Slot)
		{
			const float Angle = FMath::DegreesToRadians(22.5f + 45.f * Slot);
			Decal(Dirt, 1250.f * FMath::Cos(Angle), 1250.f * FMath::Sin(Angle), 250.f, 250.f, Rng.FRandRange(0.f, 90.f), Floor);
		}
		for (int32 Index = 0; Index < 9; ++Index)
		{
			const float Size = Rng.FRandRange(520.f, 900.f);
			Decal(Blotch, Rng.FRandRange(-1050.f, 1050.f), Rng.FRandRange(-1050.f, 1050.f), Size, Size * Rng.FRandRange(0.55f, 0.9f),
				Rng.FRandRange(0.f, 180.f), Floor);
		}
		for (const float X : { -850.f, -150.f, 550.f })
		{
			Decal(Polish, X, Rng.FRandRange(-60.f, 60.f), 760.f, 420.f, Rng.FRandRange(-8.f, 8.f), Floor);
		}
		// Second look pass: more kinds of wear, so the court is not evenly worn all over: pale dust blown into a few
		// stretches and darker, slightly glossy damp stains. Faint, so weapons stay as readable on it as before.
		if (DodgeArenaLook::IsSecondPass())
		{
			UMaterialInstanceDynamic* Dust = Look(FLinearColor(0.3f, 0.28f, 0.25f), 0.14f, 0.8f, 0.f, 320.f, 0.95f);
			UMaterialInstanceDynamic* Damp = Look(FLinearColor(0.018f, 0.02f, 0.022f), 0.28f, 0.8f, 0.1f, 170.f, 0.5f);
			for (int32 Index = 0; Index < 6; ++Index)
			{
				const float Size = Rng.FRandRange(320.f, 620.f);
				Decal(Dust, Rng.FRandRange(-1150.f, 1150.f), Rng.FRandRange(-1150.f, 1150.f), Size, Size * Rng.FRandRange(0.4f, 0.7f),
					Rng.FRandRange(0.f, 180.f), Floor);
			}
			for (int32 Index = 0; Index < 5; ++Index)
			{
				const float Size = Rng.FRandRange(150.f, 320.f);
				Decal(Damp, Rng.FRandRange(-1150.f, 1150.f), Rng.FRandRange(-1150.f, 1150.f), Size, Size * Rng.FRandRange(0.6f, 0.95f),
					Rng.FRandRange(0.f, 180.f), Floor);
			}
		}
		UE_LOG(LogTemp, Display, TEXT("Dodge: %d wear decals on the court"), Count);
	}
}

void ADodgeGameMode::BuildArena()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// The template level's own floor is replaced by the temple below.
	for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
	{
		It->SetActorHiddenInGame(true);
	}

	const float H = ArenaHalfSize;
	const float Top = DodgeArena::FloorTopZ;

	// Collision only, where the old floor and walls stood: the floor, and walls too tall to jump over at the edge
	// of the play area. They are hidden; what shows is the paving and a low railing on a stone kerb.
	if (AStaticMeshActor* Floor = SpawnShape(CubeMesh, FVector(0.f, 0.f, Top - 25.f), FVector(2.f * H, 2.f * H, 50.f), FRotator::ZeroRotator,
		FLinearColor::Black, 1.f))
	{
		Floor->SetActorHiddenInGame(true);
		Floor->GetStaticMeshComponent()->SetVisibility(false);
	}
	if (AStaticMeshActor* Ground = SpawnShape(CubeMesh, FVector(0.f, 0.f, -50.f), FVector(16000.f, 16000.f, 100.f), FRotator::ZeroRotator,
		FLinearColor::Black, 1.f))
	{
		Ground->SetActorHiddenInGame(true);
		Ground->GetStaticMeshComponent()->SetVisibility(false);
	}
	const float WallHeight = 220.f;
	const float WallThickness = 100.f;
	for (int32 Side = 0; Side < 4; ++Side)
	{
		const bool bAlongY = Side < 2;
		const float Sign = (Side % 2 == 0) ? 1.f : -1.f;
		const float Offset = H + WallThickness * 0.5f;
		const float Length = 2.f * H + 2.f * WallThickness;
		const FVector Center = bAlongY ? FVector(Sign * Offset, 0.f, Top + WallHeight * 0.5f) : FVector(0.f, Sign * Offset, Top + WallHeight * 0.5f);
		const FVector Size = bAlongY ? FVector(WallThickness, Length, WallHeight) : FVector(Length, WallThickness, WallHeight);
		if (AStaticMeshActor* Wall = SpawnShape(CubeMesh, Center, Size, FRotator::ZeroRotator, FLinearColor::Black, 1.f))
		{
			Wall->SetActorHiddenInGame(true);
		Wall->GetStaticMeshComponent()->SetVisibility(false);
		}
	}

	// Level 2 is a different arena on the same footprint: the frozen pass (DodgeArenaSnow.cpp).
	if (LevelNumber == 2)
	{
		BuildSnowArena();
		return;
	}

	// The mountain temple: paving, railing, stairs, the hall, the terrace walls, cherry trees, forest and mountains.
	// Each slot of each piece gets its look from TempleSurfaces; slots that share a name share a material.
	UMaterialInterface* TempleMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Dodge/Materials/M_DodgeTemple.M_DodgeTemple"));
	UMaterialInterface* FoliageMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Dodge/Materials/M_DodgeTempleFoliage.M_DodgeTempleFoliage"));
	UMaterialInterface* PBRMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Dodge/Materials/M_DodgeTemplePBR.M_DodgeTemplePBR"));
	UMaterialInterface* PBRTwoSidedMaterial = LoadObject<UMaterialInterface>(nullptr,
		TEXT("/Game/Dodge/Materials/M_DodgeTemplePBRTwoSided.M_DodgeTemplePBRTwoSided"));
	TMap<FName, UMaterialInstanceDynamic*> Surfaces;
	auto SurfaceFor = [&](FName Slot, bool& bCastShadow) -> UMaterialInterface*
	{
		bCastShadow = true;
		// The second look pass's paving (DodgeArenaLook): the photographed stone without its visible repeat.
		if (UMaterialInterface* Court = DodgeArenaLook::CourtFloorSurface(Slot))
		{
			return Court;
		}
		for (const FTempleSurface& Surface : TempleSurfaces)
		{
			if (Slot != FName(Surface.Slot))
			{
				continue;
			}
			bCastShadow = Surface.bCastShadow;
			if (UMaterialInstanceDynamic** Found = Surfaces.Find(Slot))
			{
				return *Found;
			}
			UMaterialInterface* Parent = Surface.bFoliage ? FoliageMaterial
				: Surface.Maps ? (Surface.bTwoSided ? PBRTwoSidedMaterial : PBRMaterial) : TempleMaterial;
			if (!Parent)
			{
				return nullptr;
			}
			UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Parent, this);
			Material->SetScalarParameterValue(TEXT("Roughness"), Surface.Roughness);
			Material->SetScalarParameterValue(TEXT("Mottle"), Surface.Mottle);
			Material->SetScalarParameterValue(TEXT("MottleScale"), Surface.MottleScale);
			if (Surface.Maps && !Surface.bFoliage)
			{
				Material->SetVectorParameterValue(TEXT("Tint"), Surface.Color);
				Material->SetScalarParameterValue(TEXT("UVScale"), Surface.UVScale);
				Material->SetScalarParameterValue(TEXT("Desaturation"), Surface.Desaturation);
				Material->SetScalarParameterValue(TEXT("MacroAmount"), Surface.Macro);
				Material->SetScalarParameterValue(TEXT("NormalStrength"), Surface.NormalStrength);
				Material->SetScalarParameterValue(TEXT("VertexColorAmount"), Surface.VertexColor);
				UTexture* BaseColor = LoadMap(Surface.Maps, { TEXT("BaseColor"), TEXT("D") });
				UTexture* Normal = LoadMap(Surface.Maps, { TEXT("Normal"), TEXT("N") });
				UTexture* Rough = LoadMap(Surface.Maps, { TEXT("Roughness") });
				UTexture* AO = LoadMap(Surface.Maps, { TEXT("AO") });
				if (BaseColor) { Material->SetTextureParameterValue(TEXT("BaseColorMap"), BaseColor); }
				if (Normal) { Material->SetTextureParameterValue(TEXT("NormalMap"), Normal); }
				if (Rough) { Material->SetTextureParameterValue(TEXT("RoughnessMap"), Rough); }
				if (AO) { Material->SetTextureParameterValue(TEXT("AOMap"), AO); }
				Material->SetScalarParameterValue(TEXT("RoughnessMapAmount"), Rough ? 1.f : 0.f);
				Material->SetScalarParameterValue(TEXT("AOAmount"), AO ? 1.f : 0.f);
				if (!BaseColor)
				{
					UE_LOG(LogTemp, Warning, TEXT("Dodge: temple surface %s: no maps at %s"), Surface.Slot, Surface.Maps);
				}
			}
			else
			{
				Material->SetVectorParameterValue(TEXT("Color"), Surface.Color);
				Material->SetScalarParameterValue(TEXT("Metallic"), Surface.Metallic);
				Material->SetScalarParameterValue(TEXT("Speckle"), Surface.Speckle);
				Material->SetScalarParameterValue(TEXT("SpeckleScale"), Surface.SpeckleScale);
				Material->SetScalarParameterValue(TEXT("DetailAmount"), Surface.Detail);
				Material->SetScalarParameterValue(TEXT("DetailScale"), Surface.DetailScale);
			}
			if (Surface.bFoliage)
			{
				Material->SetVectorParameterValue(TEXT("SubsurfaceColor"), FLinearColor(0.9f, 0.42f, 0.42f));
			}
			Surfaces.Add(Slot, Material);
			return Material;
		}
		UE_LOG(LogTemp, Warning, TEXT("Dodge: temple slot %s has no surface"), *Slot.ToString());
		return nullptr;
	};
	// A Fab or generated mesh, no collision; each slot's look from TempleSurfaces, by the slot's name or by Key.
	auto SpawnTempleMesh = [&](UStaticMesh* Mesh, const FTransform& Transform, FName Key) -> UStaticMeshComponent*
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
		bool bCastsShadow = false;
		const TArray<FStaticMaterial>& Slots = Mesh->GetStaticMaterials();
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
		return Component;
	};
	for (const TCHAR* Piece : TemplePieces)
	{
		const FString Path = FString::Printf(TEXT("/Game/Dodge/Temple/%s.%s"), Piece, Piece);
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *Path);
		if (!Mesh)
		{
			UE_LOG(LogTemp, Warning, TEXT("Dodge: temple piece %s is missing"), Piece);
			continue;
		}
		SpawnTempleMesh(Mesh, FTransform::Identity, NAME_None);
	}

	// Cherry trees (Fab, Flynn's Garage, CC BY 4.0). The model is in metres, hence the 100.
	// (-DodgeNoTrees leaves them out, for measuring what they cost.)
	UStaticMesh* Tree = FParse::Param(FCommandLine::Get(), TEXT("DodgeNoTrees")) ? nullptr
		: LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Dodge/Fab/cherry_tree/SM_CherryBlossomTree_LOD1.SM_CherryBlossomTree_LOD1"));
	if (Tree)
	{
		for (const FTempleTree& Spot : TempleTrees)
		{
			SpawnTempleMesh(Tree, FTransform(FRotator(0.f, Spot.Yaw, 0.f), FVector(Spot.X, Spot.Y, Top - 4.f), FVector(100.f * Spot.Size)), NAME_None);
		}
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("Dodge: the Fab cherry tree is missing"));
	}

	// The two pavilions by the stairs (Temple_Pavilions) are roofed with the Megascans Modular Shrine Roof kit: its
	// "Bottom" piece is one corner of a square hipped roof, its apex at the bounds' (max X, min Y) corner, so four of
	// them turned about that point make the roof. Positions match PAVILIONS in Tools/make_temple.py.
	if (UStaticMesh* RoofCorner = LoadObject<UStaticMesh>(nullptr,
		TEXT("/Game/Dodge/Fab/shrine_roof_bottom/Modular_Shrine_Roof_Bottom_wkkmej0dw_Mid.Modular_Shrine_Roof_Bottom_wkkmej0dw_Mid")))
	{
		const FBox Bounds = RoofCorner->GetBoundingBox();
		const FVector Apex(Bounds.Max.X, Bounds.Min.Y, 0.f);
		for (const float Side : { -1.f, 1.f })
		{
			const FVector Centre(2050.f, Side * 1000.f, Top + 370.f);
			for (int32 Turn = 0; Turn < 4; ++Turn)
			{
				const FRotator Yaw(0.f, 90.f * Turn, 0.f);
				SpawnTempleMesh(RoofCorner, FTransform(Yaw, Centre - Yaw.RotateVector(Apex)), TEXT("RoofBottom"));
			}
		}
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("Dodge: the Megascans shrine roof is missing"));
	}

	// The stairs up to the hall's platform: the Megascans Japanese Shrine Stairs, a scanned flight that climbs toward
	// its -X, turned to climb +X and fitted to the climb (from STAIRS_X0 = 2250 to the platform's edge at 2650,
	// 150 cm up), two side by side to fill the 6 m between the cheek walls (Tools/make_temple.py).
	if (UStaticMesh* Stairs = LoadObject<UStaticMesh>(nullptr,
		TEXT("/Game/Dodge/Fab/shrine_stairs/Japanese_Shrine_Stairs_ud4mbgtfa_Mid.Japanese_Shrine_Stairs_ud4mbgtfa_Mid")))
	{
		const FBox Bounds = Stairs->GetBoundingBox();
		const float Run = 400.f, Rise = 150.f, HalfWidth = 300.f;
		const FVector Scale(Run / Bounds.GetSize().X, HalfWidth / Bounds.GetSize().Y, Rise / FMath::Max(Bounds.Max.Z, 1.f));
		for (const float Side : { -1.f, 1.f })
		{
			// Turned 180 degrees, the flight's foot (its max X) goes to X = 2250 and its middle (in Y) to Y = +-150.
			const FVector Foot(2250.f, Side * HalfWidth * 0.5f, Top);
			const FVector Local(Bounds.Max.X * Scale.X, Bounds.GetCenter().Y * Scale.Y, 0.f);
			const FRotator Turn(0.f, 180.f, 0.f);
			SpawnTempleMesh(Stairs, FTransform(Turn, Foot - Turn.RotateVector(Local), Scale), TEXT("ShrineStairs"));
		}
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("Dodge: the Megascans shrine stairs are missing"));
	}

	// The sunken court (Tools/make_arena_look.py): a frame of dark flags flush round the play floor's edge, a stone
	// and bronze medallion at its centre, and terraces two steps up on three sides beyond the railing, open toward
	// the hall's stairs. The play floor itself is untouched (the inlays lie flush, 0.35 cm proud, no collision).
	const bool bLook = DodgeArenaLook::IsEnabled();
	if (UStaticMesh* Courtyard = !bLook ? nullptr : LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Dodge/Temple/Temple_Courtyard.Temple_Courtyard"), nullptr,
		LOAD_NoWarn | LOAD_Quiet))
	{
		SpawnTempleMesh(Courtyard, FTransform::Identity, NAME_None);
	}
	else if (bLook)
	{
		UE_LOG(LogTemp, Warning, TEXT("Dodge: Temple_Courtyard is missing (Tools/make_arena_look.py)"));
	}
	// The terraces' top (TerraceTop), where their props stand.
	const float TerraceTop = Top + (bLook ? 32.f : 0.f);

	// Megascans stone lanterns: a pair either side of the path in front of the stairs, another pair at the top,
	// and a row down each side of the courtyard on the terraces, leading the eye to the hall.
	const TCHAR* StoneLantern = TEXT("/Game/Dodge/Fab/stone_lantern/Japanese_Stone_Lantern_veniffjdb_Mid");
	const TCHAR* WoodenLamp = TEXT("/Game/Dodge/Fab/wooden_lamp/Japanese_Wooden_Lamp_vcyraiyga_Mid");
	const TCHAR* Boulder = TEXT("/Game/Dodge/Fab/mossy_boulder/Japanese_Mossy_Boulder_veqhehl_Mid");
	for (const float Side : { -1.f, 1.f })
	{
		SpawnProp({ StoneLantern }, FVector(2010.f, Side * 560.f, Top), FRotator(0.f, Side * 90.f, 0.f), 250.f);
		SpawnProp({ StoneLantern }, FVector(2790.f, Side * 620.f, Top + 150.f), FRotator(0.f, Side * 90.f, 0.f), 200.f);
		for (const float X : { -1100.f, 0.f, 1100.f })
		{
			SpawnProp({ StoneLantern }, FVector(X, Side * (bLook ? 1640.f : 1600.f), TerraceTop), FRotator(0.f, 180.f, 0.f), bLook ? 200.f : 190.f);
		}
		if (!bLook)
		{
			continue;
		}
		// Paper floor lamps between them, and mossy boulders gathered at the terraces' corners.
		for (const float X : { -550.f, 550.f })
		{
			SpawnProp({ WoodenLamp }, FVector(X, Side * 1660.f, TerraceTop), FRotator(0.f, Side * 90.f, 0.f), 105.f);
		}
		SpawnProp({ Boulder }, FVector(-1420.f, Side * 1820.f, TerraceTop - 6.f), FRotator(0.f, 40.f * Side, 0.f), 95.f);
		SpawnProp({ Boulder }, FVector(-1250.f, Side * 1890.f, TerraceTop - 6.f), FRotator(0.f, 160.f, 0.f), 55.f);
		SpawnProp({ Boulder }, FVector(1420.f, Side * 1860.f, TerraceTop - 6.f), FRotator(0.f, -70.f * Side, 0.f), 80.f);
		// The back terrace, behind the game camera: a tall pair of lanterns facing the hall, boulders, lamps.
		SpawnProp({ StoneLantern }, FVector(-1760.f, Side * 620.f, TerraceTop), FRotator(0.f, 0.f, 0.f), 260.f);
		SpawnProp({ WoodenLamp }, FVector(-1700.f, Side * 1250.f, TerraceTop), FRotator(0.f, 0.f, 0.f), 105.f);
		SpawnProp({ Boulder }, FVector(-2300.f, Side * 1550.f, TerraceTop - 6.f), FRotator(0.f, 75.f * Side, 0.f), 120.f);
		SpawnProp({ Boulder }, FVector(-2120.f, Side * 1700.f, TerraceTop - 6.f), FRotator(0.f, 200.f, 0.f), 60.f);
	}

	// The dry garden on the back terrace: a few boulders set in the raked gravel, as islands.
	const struct { float X, Y, Height, Yaw; } GardenStones[] = {
		{ -2520.f, -320.f, 135.f, 30.f }, { -2380.f, -120.f, 70.f, 200.f }, { -2700.f, 520.f, 85.f, 110.f }, { -2180.f, 760.f, 55.f, -40.f },
	};
	for (const auto& Stone : GardenStones)
	{
		if (!bLook)
		{
			break;
		}
		SpawnProp({ Boulder }, FVector(Stone.X, Stone.Y, TerraceTop - 4.f), FRotator(0.f, Stone.Yaw, 0.f), Stone.Height);
	}

	if (bLook)
	{
		SpawnCourtyardWear(this, Top);
	}

	// Cherry blossom petals drifting through the courtyard.
	FActorSpawnParameters AmbienceParams;
	AmbienceParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	GetWorld()->SpawnActor<ADodgeAmbience>(FVector::ZeroVector, FRotator::ZeroRotator, AmbienceParams);

	StyleLighting();
}

void ADodgeGameMode::SpawnLantern(const FVector& Base, float Height, const TCHAR* MeshPath, float LightHeight, float Yaw, float Brightness)
{
	SpawnProp({ MeshPath }, Base, FRotator(0.f, Yaw, 0.f), Height);

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FVector LampCentre = Base + FVector(0.f, 0.f, Height * LightHeight);
	// A small glow where the flame is, then the warm light it casts.
	SpawnShape(DodgeFX::SphereMesh(), LampCentre, FVector(Height * 0.09f), FRotator::ZeroRotator, FLinearColor(1.f, 0.5f, 0.15f), 0.8f, 0.f, 6.f, false);
	if (APointLight* Light = GetWorld()->SpawnActor<APointLight>(LampCentre, FRotator::ZeroRotator, Params))
	{
		UPointLightComponent* Component = Cast<UPointLightComponent>(Light->GetLightComponent());
		Component->SetMobility(EComponentMobility::Movable);
		Component->SetIntensityUnits(ELightUnits::Candelas);
		Component->SetIntensity(LanternCandelas * Brightness);
		Component->SetLightColor(FLinearColor(1.f, 0.6f, 0.3f));
		Component->SetAttenuationRadius(2600.f * FMath::Sqrt(Brightness));
		Component->SetSourceRadius(20.f);
		Component->SetCastShadows(false);
		// Warm pools of light on the floor, without mirror-bright glare spots in the polished wood.
		Component->SetSpecularScale(0.15f);
	}
}

AStaticMeshActor* ADodgeGameMode::SpawnMesh(UStaticMesh* Mesh, const FVector& Base, const FRotator& Rotation, const FVector& Scale, bool bCollide)
{
	if (!Mesh)
	{
		return nullptr;
	}
	// Base is where the middle of the mesh's footprint goes, on the bottom of its bounds.
	const FBox Box = Mesh->GetBoundingBox();
	const FVector Pivot(Box.GetCenter().X, Box.GetCenter().Y, Box.Min.Z);
	const FVector Location = Base - Rotation.RotateVector(Pivot * Scale);

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AStaticMeshActor* Actor = GetWorld()->SpawnActor<AStaticMeshActor>(Location, Rotation, Params);
	if (!Actor)
	{
		return nullptr;
	}
	UStaticMeshComponent* Component = Actor->GetStaticMeshComponent();
	Component->SetMobility(EComponentMobility::Movable);
	Component->SetStaticMesh(Mesh);
	Component->SetCollisionProfileName(bCollide ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
	Actor->SetActorScale3D(Scale);
	return Actor;
}

TArray<AStaticMeshActor*> ADodgeGameMode::SpawnProp(const TArray<FString>& MeshPaths, const FVector& Base, const FRotator& Rotation, float Height)
{
	// Parts of one model share an origin: measure them together once turned, then scale them all to the height.
	TArray<UStaticMesh*> Meshes;
	FBox Bounds(ForceInit);
	for (const FString& Path : MeshPaths)
	{
		if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *Path))
		{
			Meshes.Add(Mesh);
			Bounds += Mesh->GetBoundingBox().TransformBy(FTransform(Rotation));
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("Dodge: prop mesh %s is missing"), *Path);
		}
	}
	TArray<AStaticMeshActor*> Parts;
	if (Meshes.IsEmpty())
	{
		return Parts;
	}
	const float Scale = Height / FMath::Max(Bounds.GetSize().Z, 0.001f);
	const FVector Location = Base - FVector(Bounds.GetCenter().X, Bounds.GetCenter().Y, Bounds.Min.Z) * Scale;
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	for (UStaticMesh* Mesh : Meshes)
	{
		if (AStaticMeshActor* Actor = GetWorld()->SpawnActor<AStaticMeshActor>(Location, Rotation, Params))
		{
			UStaticMeshComponent* Component = Actor->GetStaticMeshComponent();
			Component->SetMobility(EComponentMobility::Movable);
			Component->SetStaticMesh(Mesh);
			Component->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
			Actor->SetActorScale3D(FVector(Scale));
			Parts.Add(Actor);
		}
	}
	return Parts;
}

void ADodgeGameMode::StyleLighting()
{
	UWorld* World = GetWorld();

	// TSR's default 200% history costs about 6-9 ms a frame at 3200x1800 on this Mac. 100% keeps it near 60 fps
	// with little visible loss. Set at game-setting priority, so -ExecCmds can still raise it (e.g. for recordings).
	if (IConsoleVariable* TSRHistory = IConsoleManager::Get().FindConsoleVariable(TEXT("r.TSR.History.ScreenPercentage")))
	{
		TSRHistory->Set(100.f, ECVF_SetByGameSetting);
	}

	// The look's main dials. Each can be overridden on the command line for tuning (-DodgeSunPitch=-30 ...).
	float SunPitch = -24.f, SunYaw = 38.f, SunLux = 8.f, ExposureBias = 0.f;
	float FogDensity = 0.0008f, FogFalloff = 0.2f, FogZ = 0.f, FogStart = 3000.f, CloudDensity = 0.5f, CloudFalloff = 3.f, CloudOffset = -1800.f;
	const TCHAR* CommandLine = FCommandLine::Get();
	FParse::Value(CommandLine, TEXT("DodgeFogFalloff="), FogFalloff);
	FParse::Value(CommandLine, TEXT("DodgeFogZ="), FogZ);
	FParse::Value(CommandLine, TEXT("DodgeFogStart="), FogStart);
	FParse::Value(CommandLine, TEXT("DodgeCloud="), CloudDensity);
	FParse::Value(CommandLine, TEXT("DodgeCloudFalloff="), CloudFalloff);
	FParse::Value(CommandLine, TEXT("DodgeCloudOffset="), CloudOffset);
	FParse::Value(CommandLine, TEXT("DodgeSunPitch="), SunPitch);
	FParse::Value(CommandLine, TEXT("DodgeSunYaw="), SunYaw);
	FParse::Value(CommandLine, TEXT("DodgeSunLux="), SunLux);
	FParse::Value(CommandLine, TEXT("DodgeFog="), FogDensity);
	FParse::Value(CommandLine, TEXT("DodgeExposure="), ExposureBias);
	const FRotator SunRotation(SunPitch, SunYaw, 0.f);

	// What the template level brought, for the log.
	{
		TMap<FString, int32> Kinds;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			Kinds.FindOrAdd(It->GetClass()->GetName())++;
		}
		FString List;
		for (const TPair<FString, int32>& Kind : Kinds)
		{
			List += FString::Printf(TEXT("%s x%d, "), *Kind.Key, Kind.Value);
		}
		UE_LOG(LogTemp, Display, TEXT("Dodge level actors: %s"), *List);
	}

	// Late-afternoon mountain light: a clear, slightly warm sun from behind the camera's left shoulder, so the
	// fighters' faces and the hall's front are lit, shadows fall across the courtyard to the right, and the
	// sky stays blue rather than orange.
	for (TActorIterator<ADirectionalLight> It(World); It; ++It)
	{
		It->SetActorRotation(SunRotation);
		if (UDirectionalLightComponent* Sun = Cast<UDirectionalLightComponent>(It->GetLightComponent()))
		{
			Sun->SetLightColor(FLinearColor(1.f, 0.88f, 0.74f));
			Sun->SetIntensity(SunLux);
			Sun->SetVolumetricScatteringIntensity(1.f);
			Sun->bEnableLightShaftBloom = false;
			Sun->LightSourceAngle = 1.2f;
			Sun->MarkRenderStateDirty();
			UE_LOG(LogTemp, Display, TEXT("Dodge sun intensity: %.2f"), Sun->Intensity);
		}
	}
	for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
	{
		// Two layers: a thin, cool haze that blues the mountains with distance, and a dense sea of cloud lying in
		// the valleys well below the terrace.
		It->SetActorLocation(FVector(0.f, 0.f, FogZ));
		UExponentialHeightFogComponent* Fog = It->GetComponent();
		Fog->SetFogDensity(FogDensity);
		Fog->SetFogHeightFalloff(FogFalloff);
		Fog->SetStartDistance(FogStart);
		Fog->SetFogInscatteringColor(FLinearColor(0.36f, 0.45f, 0.6f));
		Fog->SetDirectionalInscatteringExponent(8.f);
		Fog->SetDirectionalInscatteringStartDistance(8000.f);
		Fog->SetDirectionalInscatteringColor(FLinearColor(0.5f, 0.42f, 0.3f));
		Fog->SetFogMaxOpacity(0.97f);
		Fog->SecondFogData.FogDensity = CloudDensity;
		Fog->SecondFogData.FogHeightFalloff = CloudFalloff;
		Fog->SecondFogData.FogHeightOffset = CloudOffset;
		Fog->SetVolumetricFog(false);
		Fog->MarkRenderStateDirty();
	}
	for (TActorIterator<ASkyLight> It(World); It; ++It)
	{
		if (USkyLightComponent* Sky = It->GetLightComponent())
		{
			// Cool sky fill in the shade: warm sun against blue shadow.
			Sky->SetLightColor(FLinearColor(0.82f, 0.9f, 1.f));
			Sky->SetIntensity(1.f);
			Sky->RecaptureSky();
		}
	}

	// The grade: clean and gently filmic. Neutral highlights (no orange cast), a touch of cool in the shadows,
	// a little saturation for lacquer and blossom, a soft vignette.
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (APostProcessVolume* Post = World->SpawnActor<APostProcessVolume>(FVector::ZeroVector, FRotator::ZeroRotator, Params))
	{
		Post->bUnbound = true;
		Post->Priority = 10.f;
		FPostProcessSettings& Settings = Post->Settings;
		Settings.bOverride_VignetteIntensity = true;
		Settings.VignetteIntensity = 0.32f;
		Settings.bOverride_BloomIntensity = true;
		Settings.BloomIntensity = 0.45f;
		Settings.bOverride_BloomThreshold = true;
		Settings.BloomThreshold = 1.5f;
		Settings.bOverride_AutoExposureBias = true;
		Settings.AutoExposureBias = ExposureBias;
		Settings.bOverride_AutoExposureSpeedUp = true;
		Settings.AutoExposureSpeedUp = 2.f;
		Settings.bOverride_AutoExposureSpeedDown = true;
		Settings.AutoExposureSpeedDown = 1.f;
		Settings.bOverride_ColorContrast = true;
		Settings.ColorContrast = FVector4(1.06f, 1.06f, 1.06f, 1.f);
		Settings.bOverride_ColorSaturation = true;
		Settings.ColorSaturation = FVector4(1.f, 1.f, 1.f, 1.06f);
		Settings.bOverride_ColorGainShadows = true;
		Settings.ColorGainShadows = FVector4(0.96f, 0.99f, 1.05f, 1.f);
		Settings.bOverride_FilmGrainIntensity = true;
		Settings.FilmGrainIntensity = 0.05f;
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

void ADodgeGameMode::SetGrain(AStaticMeshActor* Shape, float Amount, const FLinearColor& Stretch)
{
	if (!Shape)
	{
		return;
	}
	if (UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(Shape->GetStaticMeshComponent()->GetMaterial(0)))
	{
		Material->SetScalarParameterValue(TEXT("GrainAmount"), Amount);
		Material->SetVectorParameterValue(TEXT("GrainStretch"), Stretch);
	}
}

AStaticMeshActor* ADodgeGameMode::SpawnBlock(const FVector& Center, const FVector& Size, const FLinearColor& Color)
{
	return SpawnShape(CubeMesh, Center, Size, FRotator::ZeroRotator, Color, 0.6f);
}

AStaticMeshActor* ADodgeGameMode::SpawnShape(UStaticMesh* Mesh, const FVector& Center, const FVector& Size, const FRotator& Rotation,
	const FLinearColor& Color, float Roughness, float Metallic, float Glow, bool bCollide)
{
	UWorld* World = GetWorld();
	if (!World || !Mesh)
	{
		return nullptr;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AStaticMeshActor* Block = World->SpawnActor<AStaticMeshActor>(Center, Rotation, Params);
	if (!Block)
	{
		return nullptr;
	}

	UStaticMeshComponent* Component = Block->GetStaticMeshComponent();
	Component->SetMobility(EComponentMobility::Movable);
	Component->SetStaticMesh(Mesh);
	Component->SetCollisionProfileName(bCollide ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
	Block->SetActorScale3D(Size / 100.f); // The engine shapes are 100 units across.

	if (UMaterialInstanceDynamic* Material = Component->CreateDynamicMaterialInstance(0, DodgeFX::SurfaceMaterial()))
	{
		Material->SetVectorParameterValue(TEXT("Color"), Color);
		Material->SetScalarParameterValue(TEXT("Roughness"), Roughness);
		Material->SetScalarParameterValue(TEXT("Metallic"), Metallic);
		Material->SetScalarParameterValue(TEXT("Glow"), Glow);
	}
	return Block;
}
