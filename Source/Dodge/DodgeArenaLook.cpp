#include "DodgeArenaLook.h"

#include "DodgeFX.h"

#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Materials/MaterialInterface.h"
#include "UObject/Package.h"

namespace
{
	using DodgeArenaLook::FNinjaLook;

	// Level 1, the courtyard at golden hour: the clan's ranks. Colours are albedo (linear); the suit map's folds and
	// stitching stay on top of them. Straps are the darker cloth: the wraps, the crossed straps, the belt and hood.
	const FNinjaLook CourtyardNinjas[] = {
		{ .Name = TEXT("Ash master"), .bMasterPlinth = true, .Suit = FLinearColor(0.30f, 0.29f, 0.27f), .Strap = FLinearColor(0.022f, 0.02f, 0.024f),
			.Scale = 1.07f, .IdleRate = 0.88f, .Posture = 3.f },
		{ .Name = TEXT("Shadow"), .Suit = FLinearColor(0.02f, 0.02f, 0.024f), .Strap = FLinearColor(0.16f, 0.008f, 0.006f),
			.Scale = 1.f, .IdleRate = 1.06f, .Posture = -3.f },
		{ .Name = TEXT("Crimson"), .Suit = FLinearColor(0.2f, 0.016f, 0.012f), .Strap = FLinearColor(0.016f, 0.012f, 0.012f),
			.Scale = 1.03f, .IdleRate = 0.96f, .Posture = 0.f },
		{ .Name = TEXT("Teal"), .Suit = FLinearColor(0.012f, 0.05f, 0.052f), .Strap = FLinearColor(0.012f, 0.014f, 0.016f),
			.Scale = 0.95f, .IdleRate = 1.12f, .Posture = -5.f },
		{ .Name = TEXT("Indigo"), .bRecolor = false, .Scale = 0.98f, .IdleRate = 1.f, .Posture = -1.5f },
	};
	// Round the ring (slot 0 is ahead and to the right of the game camera, by the hall; they go anticlockwise from
	// above): every pair of neighbours differs, and the far side, the one the game camera sees, shows four ranks.
	const int32 CourtyardRing[8] = { 0, 1, 2, 3, 1, 0, 4, 2 };

	// Level 2, the frozen pass by moonlight: winter kit. Dark suits get a faint silk sheen so they keep their outline
	// against the night.
	const FNinjaLook PassNinjas[] = {
		{ .Name = TEXT("Snow ghost"), .Suit = FLinearColor(0.42f, 0.45f, 0.5f), .Strap = FLinearColor(0.04f, 0.05f, 0.07f),
			.Scale = 1.06f, .IdleRate = 0.9f, .Posture = 2.f },
		{ .Name = TEXT("Midnight"), .Suit = FLinearColor(0.014f, 0.02f, 0.05f), .Strap = FLinearColor(0.035f, 0.06f, 0.1f), .Sheen = 0.04f,
			.Scale = 1.f, .IdleRate = 1.07f, .Posture = -3.f },
		{ .Name = TEXT("Blood on snow"), .Suit = FLinearColor(0.018f, 0.016f, 0.018f), .Strap = FLinearColor(0.2f, 0.01f, 0.008f),
			.Sheen = 0.03f, .Scale = 1.03f, .IdleRate = 0.95f, .Posture = 0.f },
		{ .Name = TEXT("Grey wolf"), .Suit = FLinearColor(0.1f, 0.1f, 0.11f), .Strap = FLinearColor(0.38f, 0.38f, 0.4f),
			.Scale = 0.96f, .IdleRate = 1.12f, .Posture = -5.f },
		{ .Name = TEXT("Indigo"), .bRecolor = false, .Scale = 0.98f, .IdleRate = 1.f, .Posture = -1.5f },
	};
	const int32 PassRing[8] = { 0, 1, 2, 3, 1, 0, 4, 2 };

	/** How one slot of a pedestal model looks (as the set's FTempleSurface / FSnowSurface, trimmed to what is used). */
	struct FPedestalSurface
	{
		const TCHAR* Slot = nullptr;
		FLinearColor Color = FLinearColor::Gray;
		float Roughness = 0.7f;
		float Metallic = 0.f;
		float Mottle = 0.f;
		float MottleScale = 300.f;
		float Glow = 0.f;
		const TCHAR* Maps = nullptr;
		float UVScale = 1.f;
		float Desaturation = 0.f;
		float Macro = 0.f;
		float VertexColor = 0.f;
		bool bIce = false;
		// Level 2's snow layer (M_SnowPBR / M_SnowLit; see Tools/make_snow_materials.py).
		float Snow = 0.f;
		float SnowSlope = 0.45f;
		float SnowNoise = 0.6f;
		float SnowNoiseScale = 220.f;
		float SnowThreshold = 0.35f;
		float SnowContrast = 5.f;
		float SnowCavity = 0.f;
		float SnowSparkle = 0.f;
	};

	const TCHAR* const StoneMaps = TEXT("/Game/Dodge/Fab/shrine_stone_floor/Textures/Japanese_Shrine_Stone_Floor_tmgnacudy_2K_");

	const FPedestalSurface CourtyardPedestal[] = {
		// Pale cool granite, the photographed shrine stone at a finer scale than the paving (blocks of ~20 cm).
		{ .Slot = TEXT("PedStone"), .Color = FLinearColor(1.12f, 1.16f, 1.24f), .Roughness = 0.78f, .Mottle = 0.12f, .MottleScale = 60.f,
			.Maps = StoneMaps, .UVScale = 1.3f, .Desaturation = 0.7f, .Macro = 0.3f, .VertexColor = 1.f },
		{ .Slot = TEXT("PedPanel"), .Color = FLinearColor(0.5f, 0.52f, 0.56f), .Roughness = 0.85f, .Mottle = 0.15f, .MottleScale = 40.f,
			.Maps = StoneMaps, .UVScale = 1.8f, .Desaturation = 0.8f, .Macro = 0.2f, .VertexColor = 1.f },
		// Deep oxblood lacquer (the bright vermilion of the railing reads salmon on a flat top in this light), and black
		// lacquer for the masters' plinths.
		{ .Slot = TEXT("PedLacquer"), .Color = FLinearColor(0.15f, 0.013f, 0.009f), .Roughness = 0.42f, .Mottle = 0.1f, .MottleScale = 50.f },
		{ .Slot = TEXT("PedLacquerBlack"), .Color = FLinearColor(0.012f, 0.011f, 0.011f), .Roughness = 0.22f, .Mottle = 0.08f, .MottleScale = 50.f },
		{ .Slot = TEXT("PedGold"), .Color = FLinearColor(0.9f, 0.64f, 0.27f), .Roughness = 0.28f, .Metallic = 1.f, .Mottle = 0.12f, .MottleScale = 15.f },
		// The masters' plinth (second pass, Temple_PedestalMaster): a warm charcoal lacquer (not pure black) with a
		// clear sheen, so its panels show the sky's reflection and its bright-edged bevels; the model's lacquer faces
		// carry half-bright vertex colour, so Color is twice the albedo (about 0.05). Its gold is broader and a touch
		// rougher than the others' so it reads gold from every angle, not only where it catches the sun.
		{ .Slot = TEXT("MasterLacquer"), .Color = FLinearColor(0.1f, 0.086f, 0.08f), .Roughness = 0.15f, .Mottle = 0.06f, .MottleScale = 40.f },
		{ .Slot = TEXT("MasterGold"), .Color = FLinearColor(0.95f, 0.7f, 0.32f), .Roughness = 0.34f, .Metallic = 1.f, .Mottle = 0.08f, .MottleScale = 20.f },
	};

	const FPedestalSurface PassPedestal[] = {
		// Old, cold stone: darker and bluer, frost in its pits and snow on every ledge (the snow layer, from above).
		{ .Slot = TEXT("PedStone"), .Color = FLinearColor(0.95f, 1.f, 1.12f), .Roughness = 0.85f, .Mottle = 0.25f, .MottleScale = 45.f,
			.Maps = StoneMaps, .UVScale = 1.2f, .Desaturation = 0.8f, .Macro = 0.35f, .VertexColor = 1.f,
			.Snow = 1.f, .SnowSlope = 0.7f, .SnowNoise = 0.5f, .SnowNoiseScale = 35.f, .SnowThreshold = 0.4f, .SnowContrast = 5.f,
			.SnowCavity = 0.12f, .SnowSparkle = 1.f },
		{ .Slot = TEXT("PedSnow"), .Color = FLinearColor(0.86f, 0.9f, 0.98f), .Roughness = 0.75f, .Mottle = 0.05f, .MottleScale = 60.f,
			.Snow = 1.f, .SnowSlope = -0.5f, .SnowNoise = 0.f, .SnowThreshold = 0.f, .SnowSparkle = 2.f },
		{ .Slot = TEXT("PedIron"), .Color = FLinearColor(0.06f, 0.06f, 0.065f), .Roughness = 0.45f, .Metallic = 1.f, .Mottle = 0.3f,
			.MottleScale = 12.f, .Snow = 0.6f, .SnowSlope = 0.6f },
		{ .Slot = TEXT("PedIce"), .Color = FLinearColor(0.32f, 0.55f, 0.75f), .Roughness = 0.08f, .Glow = 0.5f, .bIce = true },
	};

	UMaterialInterface* LoadMaterial(const TCHAR* Path)
	{
		return LoadObject<UMaterialInterface>(nullptr, Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
	}

	UTexture* LoadMap(const TCHAR* Maps, const TCHAR* Name)
	{
		const FString Package = FString(Maps) + Name;
		FString Asset;
		Package.Split(TEXT("/"), nullptr, &Asset, ESearchCase::IgnoreCase, ESearchDir::FromEnd);
		return LoadObject<UTexture>(nullptr, *(Package + TEXT(".") + Asset), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}

	/** Made once and shared; weak, so each lives only as long as something uses it. */
	TMap<FString, TWeakObjectPtr<UMaterialInstanceDynamic>>& Cache()
	{
		static TMap<FString, TWeakObjectPtr<UMaterialInstanceDynamic>> Materials;
		return Materials;
	}

	UMaterialInstanceDynamic* MakePedestalSurface(int32 Level, const FPedestalSurface& Surface)
	{
		const bool bSnow = Level == 2;
		UMaterialInterface* Parent = nullptr;
		if (Surface.bIce)
		{
			Parent = LoadMaterial(TEXT("/Game/Dodge/Level2/M_Ice.M_Ice"));
		}
		else if (bSnow)
		{
			Parent = Surface.Maps ? LoadMaterial(TEXT("/Game/Dodge/Level2/M_SnowPBR.M_SnowPBR")) : LoadMaterial(TEXT("/Game/Dodge/Level2/M_SnowLit.M_SnowLit"));
		}
		else
		{
			Parent = Surface.Maps ? LoadMaterial(TEXT("/Game/Dodge/Materials/M_DodgeTemplePBR.M_DodgeTemplePBR"))
				: LoadMaterial(TEXT("/Game/Dodge/Materials/M_DodgeTemple.M_DodgeTemple"));
		}
		if (!Parent)
		{
			UE_LOG(LogTemp, Warning, TEXT("Dodge: pedestal surface %s (level %d) has no parent material"), Surface.Slot, Level);
			return nullptr;
		}
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Parent, GetTransientPackage());
		if (Surface.bIce)
		{
			Material->SetVectorParameterValue(TEXT("IceColor"), Surface.Color);
			Material->SetScalarParameterValue(TEXT("Roughness"), Surface.Roughness);
			Material->SetScalarParameterValue(TEXT("Glow"), Surface.Glow);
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
			UTexture* BaseColor = LoadMap(Surface.Maps, TEXT("BaseColor"));
			UTexture* Normal = LoadMap(Surface.Maps, TEXT("Normal"));
			UTexture* Rough = LoadMap(Surface.Maps, TEXT("Roughness"));
			UTexture* AO = LoadMap(Surface.Maps, TEXT("AO"));
			if (BaseColor) { Material->SetTextureParameterValue(TEXT("BaseColorMap"), BaseColor); }
			if (Normal) { Material->SetTextureParameterValue(TEXT("NormalMap"), Normal); }
			if (Rough) { Material->SetTextureParameterValue(TEXT("RoughnessMap"), Rough); }
			if (AO) { Material->SetTextureParameterValue(TEXT("AOMap"), AO); }
			Material->SetScalarParameterValue(TEXT("RoughnessMapAmount"), Rough ? 1.f : 0.f);
			Material->SetScalarParameterValue(TEXT("AOAmount"), AO ? 1.f : 0.f);
		}
		else
		{
			Material->SetVectorParameterValue(TEXT("Color"), Surface.Color);
			Material->SetScalarParameterValue(TEXT("Metallic"), Surface.Metallic);
			Material->SetScalarParameterValue(TEXT("Glow"), Surface.Glow);
			// The models' vertex colours carry the darker bevels (cavity shading): always on for plain surfaces.
			Material->SetScalarParameterValue(TEXT("VertexColorAmount"), 1.f);
		}
		if (bSnow)
		{
			// Every snow-layer parameter, so none falls back to the parent's defaults.
			Material->SetScalarParameterValue(TEXT("SnowAmount"), Surface.Snow);
			Material->SetScalarParameterValue(TEXT("SnowSlope"), Surface.SnowSlope);
			Material->SetScalarParameterValue(TEXT("SnowNoise"), Surface.SnowNoise);
			Material->SetScalarParameterValue(TEXT("SnowNoiseScale"), Surface.SnowNoiseScale);
			Material->SetScalarParameterValue(TEXT("SnowThreshold"), Surface.SnowThreshold);
			Material->SetScalarParameterValue(TEXT("SnowContrast"), Surface.SnowContrast);
			Material->SetScalarParameterValue(TEXT("SnowCavity"), Surface.SnowCavity);
			Material->SetScalarParameterValue(TEXT("SnowSparkle"), Surface.SnowSparkle);
			Material->SetScalarParameterValue(TEXT("SnowDriftNormal"), 0.f);
			Material->SetScalarParameterValue(TEXT("SnowUseVertexAlpha"), 0.f);
			Material->SetScalarParameterValue(TEXT("SnowNormalStrength"), 0.6f);
			Material->SetScalarParameterValue(TEXT("SnowRoughness"), 0.75f);
			Material->SetScalarParameterValue(TEXT("SnowTexScale"), 120.f);
			Material->SetScalarParameterValue(TEXT("SnowTrodden"), 0.f);
			Material->SetScalarParameterValue(TEXT("SnowDetailSlope"), 0.f);
			Material->SetVectorParameterValue(TEXT("SnowColor"), FLinearColor(0.88f, 0.92f, 1.f));
		}
		return Material;
	}
}

namespace
{
	/** Level 1's paving in the second pass (M_DodgeCourtFloor, Tools/make_arena_look_materials.py). Base values as
	 *  the first pass's Field and Path (DodgeGameModeArena.cpp's TempleSurfaces), plus the anti-repeat blend. */
	struct FCourtFloor
	{
		const TCHAR* Slot;
		FLinearColor Tint;
		float UVScale;
		float Macro;
		float VariantScale;
		FLinearColor VariantOffset;
	};
	const FCourtFloor CourtFloors[] = {
		// 2.5 m per repeat, the turned sample at 2.7 m: together they repeat only every ~68 m, beyond the court.
		{ TEXT("Field"), FLinearColor(1.08f, 1.14f, 1.24f), 0.4f, 0.45f, 0.93f, FLinearColor(0.37f, 0.71f, 0.f) },
		// The path's larger slabs.
		{ TEXT("Path"), FLinearColor(1.2f, 1.26f, 1.36f), 0.28f, 0.35f, 0.9f, FLinearColor(0.53f, 0.19f, 0.f) },
	};
}

namespace DodgeArenaLook
{
	bool IsEnabled()
	{
		static const bool bEnabled = !FParse::Param(FCommandLine::Get(), TEXT("DodgeNoArenaLook"));
		return bEnabled;
	}

	bool IsSecondPass()
	{
		static const bool bSecond = IsEnabled() && !FParse::Param(FCommandLine::Get(), TEXT("DodgeArenaLookV1"));
		return bSecond;
	}

	UMaterialInterface* CourtFloorSurface(FName Slot)
	{
		if (!IsSecondPass())
		{
			return nullptr;
		}
		const FCourtFloor* Floor = nullptr;
		for (const FCourtFloor& Candidate : CourtFloors)
		{
			if (Slot == FName(Candidate.Slot))
			{
				Floor = &Candidate;
			}
		}
		if (!Floor)
		{
			return nullptr;
		}
		const FString Key = FString::Printf(TEXT("Court:%s"), Floor->Slot);
		if (UMaterialInstanceDynamic* Found = Cache().FindRef(Key).Get())
		{
			return Found;
		}
		UMaterialInterface* Parent = LoadMaterial(TEXT("/Game/Dodge/Materials/M_DodgeCourtFloor.M_DodgeCourtFloor"));
		if (!Parent)
		{
			UE_LOG(LogTemp, Warning, TEXT("Dodge: M_DodgeCourtFloor is missing (Tools/make_arena_look_materials.py): the paving keeps its first-pass look"));
			return nullptr;
		}
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Parent, GetTransientPackage());
		Material->SetVectorParameterValue(TEXT("Tint"), Floor->Tint);
		Material->SetScalarParameterValue(TEXT("UVScale"), Floor->UVScale);
		Material->SetScalarParameterValue(TEXT("MacroAmount"), Floor->Macro);
		Material->SetScalarParameterValue(TEXT("VariantScale"), Floor->VariantScale);
		Material->SetVectorParameterValue(TEXT("VariantOffset"), Floor->VariantOffset);
		// Broad brightness drifts a little stronger than the material's default, so the court has large-scale light
		// and dark stretches instead of an even grey.
		Material->SetScalarParameterValue(TEXT("BrightVariation"), 0.09f);
		Cache().Add(Key, Material);
		return Material;
	}

	const FNinjaLook& NinjaLookFor(int32 Level, int32 Slot)
	{
		const int32 Index = ((Slot % 8) + 8) % 8;
		return Level == 2 ? PassNinjas[PassRing[Index]] : CourtyardNinjas[CourtyardRing[Index]];
	}

	int32 RingSlotAt(const FVector& Location)
	{
		const float Degrees = FMath::RadiansToDegrees(FMath::Atan2(Location.Y, Location.X));
		return ((FMath::RoundToInt((Degrees - 22.5f) / 45.f) % 8) + 8) % 8;
	}

	UMaterialInterface* NinjaMaterial(int32 Level, int32 Slot)
	{
		const FNinjaLook& Look = NinjaLookFor(Level, Slot);
		const FString Key = FString::Printf(TEXT("Ninja:%d:%s"), Level, Look.Name);
		if (UMaterialInstanceDynamic* Found = Cache().FindRef(Key).Get())
		{
			return Found;
		}
		UMaterialInterface* Parent = LoadMaterial(TEXT("/Game/Dodge/Materials/M_DodgeNinja.M_DodgeNinja"));
		if (!Parent)
		{
			return nullptr;
		}
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Parent, GetTransientPackage());
		Material->SetScalarParameterValue(TEXT("Recolor"), Look.bRecolor ? 1.f : 0.f);
		Material->SetVectorParameterValue(TEXT("SuitColor"), Look.Suit);
		Material->SetVectorParameterValue(TEXT("StrapColor"), Look.Strap);
		Material->SetScalarParameterValue(TEXT("Sheen"), Look.Sheen);
		Cache().Add(Key, Material);
		return Material;
	}

	UStaticMesh* PedestalMesh(int32 Level, bool bMaster)
	{
		if (bMaster)
		{
			UStaticMesh* Master = Level == 2 ? nullptr : LoadObject<UStaticMesh>(nullptr,
				TEXT("/Game/Dodge/Temple/Temple_PedestalMaster.Temple_PedestalMaster"), nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (!Master && Level != 2)
			{
				UE_LOG(LogTemp, Warning, TEXT("Dodge: Temple_PedestalMaster is missing (Tools/make_arena_look.py): masters get the ordinary plinth"));
			}
			return Master;
		}
		const TCHAR* Path = Level == 2 ? TEXT("/Game/Dodge/Temple/Temple_PedestalSnow.Temple_PedestalSnow")
			: TEXT("/Game/Dodge/Temple/Temple_Pedestal.Temple_Pedestal");
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Mesh)
		{
			UE_LOG(LogTemp, Warning, TEXT("Dodge: the pedestal model %s is missing (Tools/make_arena_look.py)"), Path);
		}
		return Mesh;
	}

	UMaterialInterface* PedestalSurface(int32 Level, FName Slot)
	{
		if (Slot == FName(TEXT("Band")))
		{
			return nullptr;
		}
		const FString Key = FString::Printf(TEXT("Pedestal:%d:%s"), Level, *Slot.ToString());
		if (UMaterialInstanceDynamic* Found = Cache().FindRef(Key).Get())
		{
			return Found;
		}
		const TArrayView<const FPedestalSurface> Table = Level == 2 ? TArrayView<const FPedestalSurface>(PassPedestal)
			: TArrayView<const FPedestalSurface>(CourtyardPedestal);
		for (const FPedestalSurface& Surface : Table)
		{
			if (Slot == FName(Surface.Slot))
			{
				UMaterialInstanceDynamic* Material = MakePedestalSurface(Level, Surface);
				if (Material)
				{
					Cache().Add(Key, Material);
				}
				return Material;
			}
		}
		UE_LOG(LogTemp, Warning, TEXT("Dodge: pedestal slot %s (level %d) has no surface"), *Slot.ToString(), Level);
		return nullptr;
	}
}
