#include "DodgeProfile.h"

#include "DodgePickup.h"
#include "DodgeCharacter.h"
#include "DodgePractice.h"
#include "DodgeHero.h"
#include "Containers/Ticker.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/Crc.h"
#include "PlatformFeatures.h"
#include "SaveGameSystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogDodgeProfile, Log, All);

namespace
{
	const TCHAR* const RealSlot = TEXT("DodgeProfile");
	const TCHAR* const ShowcaseSlot = TEXT("DodgeProfile_Showcase");
	const TCHAR* const SelfTestSlot = TEXT("DodgeProfile_SelfTest");
	const TCHAR* const BackupSuffix = TEXT("_Backup");
	const TCHAR* const DefaultName = TEXT("PLAYER");

	/** The rank ladder: the level each title starts at. */
	struct FRank { int32 Level; const TCHAR* Title; };
	const FRank Ranks[] = {
		{ 1,  TEXT("INITIATE") },
		{ 3,  TEXT("APPRENTICE") },
		{ 6,  TEXT("SHADOW") },
		{ 10, TEXT("BLADE DANCER") },
		{ 15, TEXT("WIND WALKER") },
		{ 21, TEXT("STORM RIDER") },
		{ 28, TEXT("KENSEI") },
		{ 36, TEXT("GRANDMASTER") },
		{ 45, TEXT("LEGEND") },
	};

	/** XP from a round (see Docs/Scoring.md). */
	constexpr int32 ScorePerXP = 15;
	constexpr int32 XPPerDodge = 2;
	constexpr int32 XPPerPerfect = 5;
	constexpr int32 XPPerKickBack = 20;
	constexpr int32 XPPerWave = 100;
	constexpr int32 XPLevelClear = 400;
	constexpr int32 XPPerStar = 100;
	constexpr int32 XPNewHighScore = 250;
	constexpr int32 XPPerBadge = 150;
	int32 XPForGrade(const FString& Grade)
	{
		return Grade == TEXT("S") ? 600 : Grade == TEXT("A") ? 400 : Grade == TEXT("B") ? 200 : Grade == TEXT("C") ? 100 : 0;
	}

	constexpr int32 AllCombosMask = (1 << 9) - 1; // Eight combo moves and the taunt (EDodgeCombo).

	struct FBadgeDef
	{
		const TCHAR* Id;
		const TCHAR* Name;
		const TCHAR* Description;
		/** Earned by this round (Stats) and the profile after it was updated (Profile). */
		bool (*Test)(const FDodgeRoundStats& Stats, const FDodgePlayerProfile& Profile);
	};
	const FBadgeDef BadgeDefs[] = {
		{ TEXT("first_steps"), TEXT("FIRST STEPS"), TEXT("Finish your first round"),
			[](const FDodgeRoundStats&, const FDodgePlayerProfile& P) { return P.RoundsPlayed >= 1; } },
		{ TEXT("survivor"), TEXT("SURVIVOR"), TEXT("Clear Level 1"),
			[](const FDodgeRoundStats& S, const FDodgePlayerProfile&) { return S.bCleared; } },
		{ TEXT("dance_with_blades"), TEXT("DANCE WITH BLADES"), TEXT("Reach a 10-dodge chain"),
			[](const FDodgeRoundStats& S, const FDodgePlayerProfile&) { return S.BestChain >= 10; } },
		{ TEXT("whirlwind"), TEXT("WHIRLWIND"), TEXT("Reach a 30-dodge chain"),
			[](const FDodgeRoundStats& S, const FDodgePlayerProfile&) { return S.BestChain >= 30; } },
		{ TEXT("eightfold_path"), TEXT("EIGHTFOLD PATH"), TEXT("Reach the x8 multiplier"),
			[](const FDodgeRoundStats& S, const FDodgePlayerProfile&) { return S.MaxMultiplier >= UDodgeScoreKeeper::MaxMultiplier; } },
		{ TEXT("hairs_breadth"), TEXT("HAIR'S BREADTH"), TEXT("10 perfect dodges in one round"),
			[](const FDodgeRoundStats& S, const FDodgePlayerProfile&) { return S.PerfectDodges >= 10; } },
		{ TEXT("acrobat"), TEXT("ACROBAT"), TEXT("25 acrobatic dodges in one round"),
			[](const FDodgeRoundStats& S, const FDodgePlayerProfile&) { return S.AcrobaticDodges >= 25; } },
		{ TEXT("double_trouble"), TEXT("DOUBLE TROUBLE"), TEXT("Dodge two weapons in one breath"),
			[](const FDodgeRoundStats& S, const FDodgePlayerProfile&) { return S.BestMultiDodge >= 2; } },
		{ TEXT("thread_the_needle"), TEXT("THREAD THE NEEDLE"), TEXT("Dodge three weapons in one breath"),
			[](const FDodgeRoundStats& S, const FDodgePlayerProfile&) { return S.BestMultiDodge >= 3; } },
		{ TEXT("special_delivery"), TEXT("SPECIAL DELIVERY"), TEXT("Kick back 3 weapons in one round"),
			[](const FDodgeRoundStats& S, const FDodgePlayerProfile&) { return S.KickBacks >= 3; } },
		{ TEXT("return_to_sender"), TEXT("RETURN TO SENDER"), TEXT("Kick back 25 weapons in all"),
			[](const FDodgeRoundStats&, const FDodgePlayerProfile& P) { return P.TotalKickBacks >= 25; } },
		{ TEXT("untouchable"), TEXT("UNTOUCHABLE"), TEXT("Clear a level without a hit"),
			[](const FDodgeRoundStats& S, const FDodgePlayerProfile&) { return S.bCleared && S.HitsTaken == 0; } },
		{ TEXT("last_breath"), TEXT("LAST BREATH"), TEXT("Clear a level on your last life"),
			[](const FDodgeRoundStats& S, const FDodgePlayerProfile&) { return S.bCleared && S.LivesLeft == 1; } },
		{ TEXT("combo_artist"), TEXT("COMBO ARTIST"), TEXT("Dodge during all eight combo moves and a showboat"),
			[](const FDodgeRoundStats&, const FDodgePlayerProfile& P) { return (P.ComboMovesUsedMask & AllCombosMask) == AllCombosMask; } },
		{ TEXT("power_hungry"), TEXT("POWER HUNGRY"), TEXT("Collect 5 power-ups in one round"),
			[](const FDodgeRoundStats& S, const FDodgePlayerProfile&) { return S.PowerUpsCollected >= 5; } },
		{ TEXT("rising_star"), TEXT("RISING STAR"), TEXT("Score 25,000 in one round"),
			[](const FDodgeRoundStats& S, const FDodgePlayerProfile&) { return S.FinalScore >= 25000; } },
		{ TEXT("living_legend"), TEXT("LIVING LEGEND"), TEXT("Score 100,000 in one round"),
			[](const FDodgeRoundStats& S, const FDodgePlayerProfile&) { return S.FinalScore >= 100000; } },
		{ TEXT("s_rank"), TEXT("S RANK"), TEXT("Earn an S grade"),
			[](const FDodgeRoundStats& S, const FDodgePlayerProfile&) { return S.Grade == TEXT("S"); } },
		{ TEXT("thousand_cuts"), TEXT("A THOUSAND CUTS"), TEXT("Dodge 1,000 weapons in all"),
			[](const FDodgeRoundStats&, const FDodgePlayerProfile& P) { return P.TotalDodges >= 1000; } },
		{ TEXT("dedicated"), TEXT("DEDICATED"), TEXT("Play 25 rounds"),
			[](const FDodgeRoundStats&, const FDodgePlayerProfile& P) { return P.RoundsPlayed >= 25; } },
	};

	/**
	 * The perk ladder: at each level, one power-up number goes up to the value given (level 1 is the base tuning in
	 * FDodgePowerTuning). About one every three levels, the last at level 30. Kept modest so a high level is felt
	 * but the waves stay a test: at the top, a shield lasts 16 s instead of 12, Double Style 14 s instead of 10.
	 * See Docs/Scoring.md.
	 */
	struct FPerkStep { int32 Level; EDodgePerkStat Stat; float To; };
	const FPerkStep PerkSteps[] = {
		{ 2,  EDodgePerkStat::ShieldSeconds,   14.f },
		{ 4,  EDodgePerkStat::PickupSeconds,   11.f },
		{ 6,  EDodgePerkStat::GoldSeconds,     12.f },
		{ 8,  EDodgePerkStat::KickBackCharges, 4.f },
		{ 9,  EDodgePerkStat::SpeedSeconds,    9.5f },
		{ 10, EDodgePerkStat::FocusSeconds,    7.5f },
		{ 11, EDodgePerkStat::CloudSeconds,    15.f },
		{ 12, EDodgePerkStat::SmokeSeconds,    5.f },
		{ 13, EDodgePerkStat::StillWaterSeconds, 3.5f },
		{ 14, EDodgePerkStat::CloneSeconds,    11.5f },
		{ 15, EDodgePerkStat::ShieldSeconds,   16.f },
		{ 16, EDodgePerkStat::ThunderRadius,   750.f },
		{ 17, EDodgePerkStat::SkatesSeconds,   11.5f },
		{ 18, EDodgePerkStat::KickBackSeconds, 20.f },
		{ 20, EDodgePerkStat::CloudJumps,      2.f },
		{ 21, EDodgePerkStat::GoldSeconds,     14.f },
		{ 22, EDodgePerkStat::SpeedSeconds,    11.f },
		{ 24, EDodgePerkStat::PickupSeconds,   13.f },
		{ 25, EDodgePerkStat::ThunderCharges,  2.f },
		{ 26, EDodgePerkStat::StillWaterSeconds, 4.f },
		{ 27, EDodgePerkStat::FocusSeconds,    9.f },
		{ 28, EDodgePerkStat::SkatesSeconds,   13.f },
		{ 29, EDodgePerkStat::CloneSeconds,    13.f },
		{ 30, EDodgePerkStat::KickBackCharges, 5.f },
	};

	FString SlotPath(const FString& Slot)
	{
		return FPaths::ProjectSavedDir() / TEXT("SaveGames") / (Slot + TEXT(".sav"));
	}

	/**
	 * The file is Unreal's save-game bytes wrapped in a small checked envelope: "DGSV", the envelope version, the
	 * payload's size and its CRC32, then the payload. Unreal's own loader trusts its input (a damaged file can crash
	 * it), so only bytes that pass the check are ever handed to it.
	 */
	constexpr uint32 EnvelopeMagic = 0x56534744; // "DGSV" little-endian.
	constexpr uint32 EnvelopeVersion = 1;
	constexpr int32 EnvelopeHeaderBytes = 16;

	void WriteU32(TArray<uint8>& Out, int32 At, uint32 Value)
	{
		for (int32 Byte = 0; Byte < 4; ++Byte)
		{
			Out[At + Byte] = static_cast<uint8>((Value >> (8 * Byte)) & 0xFF);
		}
	}

	uint32 ReadU32(const TArray<uint8>& In, int32 At)
	{
		uint32 Value = 0;
		for (int32 Byte = 0; Byte < 4; ++Byte)
		{
			Value |= static_cast<uint32>(In[At + Byte]) << (8 * Byte);
		}
		return Value;
	}

	bool WrapPayload(const TArray<uint8>& Payload, TArray<uint8>& Out)
	{
		Out.SetNumZeroed(EnvelopeHeaderBytes);
		WriteU32(Out, 0, EnvelopeMagic);
		WriteU32(Out, 4, EnvelopeVersion);
		WriteU32(Out, 8, static_cast<uint32>(Payload.Num()));
		WriteU32(Out, 12, FCrc::MemCrc32(Payload.GetData(), Payload.Num()));
		Out.Append(Payload);
		return true;
	}

	/** False (with a reason) if the file is not a whole, unchanged envelope. */
	bool UnwrapPayload(const TArray<uint8>& In, TArray<uint8>& OutPayload, FString& OutReason)
	{
		if (In.Num() < EnvelopeHeaderBytes || ReadU32(In, 0) != EnvelopeMagic)
		{
			OutReason = TEXT("not a Dodge save");
			return false;
		}
		if (ReadU32(In, 4) > EnvelopeVersion)
		{
			OutReason = TEXT("envelope from a newer build");
			return false;
		}
		const uint32 Size = ReadU32(In, 8);
		if (Size == 0 || static_cast<int64>(Size) != static_cast<int64>(In.Num()) - EnvelopeHeaderBytes)
		{
			OutReason = TEXT("cut short or padded");
			return false;
		}
		OutPayload = TArray<uint8>(In.GetData() + EnvelopeHeaderBytes, static_cast<int32>(Size));
		if (FCrc::MemCrc32(OutPayload.GetData(), OutPayload.Num()) != ReadU32(In, 12))
		{
			OutReason = TEXT("checksum mismatch");
			return false;
		}
		return true;
	}

	bool WriteSaveSlot(USaveGame* Save, const FString& Slot)
	{
		TArray<uint8> Payload;
		TArray<uint8> File;
		return UGameplayStatics::SaveGameToMemory(Save, Payload) && WrapPayload(Payload, File)
			&& UGameplayStatics::SaveDataToSlot(File, Slot, 0);
	}
}

bool DodgeSaveEnvelope::Wrap(const TArray<uint8>& Payload, TArray<uint8>& Out)
{
	return WrapPayload(Payload, Out);
}

bool DodgeSaveEnvelope::Unwrap(const TArray<uint8>& In, TArray<uint8>& OutPayload, FString& OutReason)
{
	return UnwrapPayload(In, OutPayload, OutReason);
}

bool DodgeSaveEnvelope::HasEnvelope(const TArray<uint8>& In)
{
	return In.Num() >= EnvelopeHeaderBytes && ReadU32(In, 0) == EnvelopeMagic;
}

int32 FDodgePlayerProfile::GetUnlockedBadgeCount() const
{
	int32 Count = 0;
	for (const FDodgeBadge& Badge : Badges)
	{
		Count += Badge.bUnlocked ? 1 : 0;
	}
	return Count;
}

// ---- Ladders ----------------------------------------------------------------------------------

int32 UDodgeProfileSubsystem::GetXPForLevel(int32 Level)
{
	return 1000 + 400 * (FMath::Clamp(Level, 1, MaxLevel) - 1);
}

FString UDodgeProfileSubsystem::GetRankTitle(int32 Level)
{
	const TCHAR* Title = Ranks[0].Title;
	for (const FRank& Rank : Ranks)
	{
		if (Level >= Rank.Level)
		{
			Title = Rank.Title;
		}
	}
	return Title;
}

void UDodgeProfileSubsystem::GetRankLadder(TArray<TPair<int32, FString>>& Out)
{
	Out.Reset();
	for (const FRank& Rank : Ranks)
	{
		Out.Emplace(Rank.Level, Rank.Title);
	}
}

const TArray<FDodgeBadge>& UDodgeProfileSubsystem::GetBadgeDefinitions()
{
	static TArray<FDodgeBadge> Definitions;
	if (Definitions.IsEmpty())
	{
		for (const FBadgeDef& Def : BadgeDefs)
		{
			FDodgeBadge& Badge = Definitions.AddDefaulted_GetRef();
			Badge.Id = Def.Id;
			Badge.Name = Def.Name;
			Badge.Description = Def.Description;
		}
	}
	return Definitions;
}

// ---- Perks ------------------------------------------------------------------------------------

float FDodgePowerTuning::Get(EDodgePerkStat Stat) const
{
	switch (Stat)
	{
	case EDodgePerkStat::PickupSeconds:   return PickupSeconds;
	case EDodgePerkStat::ShieldSeconds:   return ShieldSeconds;
	case EDodgePerkStat::FocusSeconds:    return FocusSeconds;
	case EDodgePerkStat::SmokeSeconds:    return SmokeSeconds;
	case EDodgePerkStat::GoldSeconds:     return GoldSeconds;
	case EDodgePerkStat::KickBackCharges: return static_cast<float>(KickBackCharges);
	case EDodgePerkStat::KickBackSeconds: return KickBackSeconds;
	case EDodgePerkStat::CloneSeconds:    return CloneSeconds;
	case EDodgePerkStat::SpeedSeconds:    return SpeedSeconds;
	case EDodgePerkStat::StillWaterSeconds: return StillWaterSeconds;
	case EDodgePerkStat::ThunderRadius:   return ThunderRadius;
	case EDodgePerkStat::ThunderCharges:  return static_cast<float>(ThunderCharges);
	case EDodgePerkStat::CloudSeconds:    return CloudSeconds;
	case EDodgePerkStat::CloudJumps:      return static_cast<float>(CloudJumps);
	case EDodgePerkStat::SkatesSeconds:   return SkatesSeconds;
	default:                              return 0.f;
	}
}

void FDodgePowerTuning::Set(EDodgePerkStat Stat, float Value)
{
	switch (Stat)
	{
	case EDodgePerkStat::PickupSeconds:   PickupSeconds = Value; break;
	case EDodgePerkStat::ShieldSeconds:   ShieldSeconds = Value; break;
	case EDodgePerkStat::FocusSeconds:    FocusSeconds = Value; break;
	case EDodgePerkStat::SmokeSeconds:    SmokeSeconds = Value; break;
	case EDodgePerkStat::GoldSeconds:     GoldSeconds = Value; break;
	case EDodgePerkStat::KickBackCharges: KickBackCharges = FMath::RoundToInt(Value); break;
	case EDodgePerkStat::KickBackSeconds: KickBackSeconds = Value; break;
	case EDodgePerkStat::CloneSeconds:    CloneSeconds = Value; break;
	case EDodgePerkStat::SpeedSeconds:    SpeedSeconds = Value; break;
	case EDodgePerkStat::StillWaterSeconds: StillWaterSeconds = Value; break;
	case EDodgePerkStat::ThunderRadius:   ThunderRadius = Value; break;
	case EDodgePerkStat::ThunderCharges:  ThunderCharges = FMath::RoundToInt(Value); break;
	case EDodgePerkStat::CloudSeconds:    CloudSeconds = Value; break;
	case EDodgePerkStat::CloudJumps:      CloudJumps = FMath::RoundToInt(Value); break;
	case EDodgePerkStat::SkatesSeconds:   SkatesSeconds = Value; break;
	default: break;
	}
}

FString FDodgePerk::GetName() const
{
	switch (Stat)
	{
	case EDodgePerkStat::PickupSeconds:   return TEXT("POWER-UPS WAIT");
	case EDodgePerkStat::ShieldSeconds:   return TEXT("SHIELD");
	case EDodgePerkStat::FocusSeconds:    return TEXT("FOCUS SURGE");
	case EDodgePerkStat::SmokeSeconds:    return TEXT("SMOKE BOMB");
	case EDodgePerkStat::GoldSeconds:     return TEXT("DOUBLE STYLE");
	case EDodgePerkStat::KickBackCharges: return TEXT("KICK BACK");
	case EDodgePerkStat::KickBackSeconds: return TEXT("KICK BACK");
	case EDodgePerkStat::CloneSeconds:    return TEXT("SHADOW CLONE");
	case EDodgePerkStat::SpeedSeconds:    return TEXT("SUPER SPEED");
	case EDodgePerkStat::StillWaterSeconds: return TEXT("STILL WATER");
	case EDodgePerkStat::ThunderRadius:
	case EDodgePerkStat::ThunderCharges:  return TEXT("THUNDER CLAP");
	case EDodgePerkStat::CloudSeconds:
	case EDodgePerkStat::CloudJumps:      return TEXT("CLOUD STEP");
	case EDodgePerkStat::SkatesSeconds:   return TEXT("ICE SKATES");
	default:                              return TEXT("");
	}
}

FString FDodgePerk::FormatValue(float Value) const
{
	if (Stat == EDodgePerkStat::KickBackCharges)
	{
		return FString::Printf(TEXT("%d KICKS"), FMath::RoundToInt(Value));
	}
	if (Stat == EDodgePerkStat::ThunderCharges)
	{
		return FString::Printf(TEXT("%d CHARGES"), FMath::RoundToInt(Value));
	}
	if (Stat == EDodgePerkStat::CloudJumps)
	{
		return FMath::RoundToInt(Value) == 1 ? FString(TEXT("1 JUMP")) : FString::Printf(TEXT("%d JUMPS"), FMath::RoundToInt(Value));
	}
	if (Stat == EDodgePerkStat::ThunderRadius)
	{
		// Centimetres, shown in metres: "6m", "7.5m".
		const float Metres = Value / 100.f;
		return FMath::IsNearlyEqual(Metres, FMath::RoundToFloat(Metres)) ? FString::Printf(TEXT("%dm"), FMath::RoundToInt(Metres))
			: FString::Printf(TEXT("%.1fm"), Metres);
	}
	// Whole seconds as "14s", halves as "7.5s".
	return FMath::IsNearlyEqual(Value, FMath::RoundToFloat(Value)) ? FString::Printf(TEXT("%ds"), FMath::RoundToInt(Value))
		: FString::Printf(TEXT("%.1fs"), Value);
}

FString FDodgePerk::GetDescription() const
{
	const FString Value = FormatValue(To).Replace(TEXT("s"), TEXT(" s"));
	switch (Stat)
	{
	case EDodgePerkStat::PickupSeconds:   return FString::Printf(TEXT("Power-ups wait %s on the floor"), *Value);
	case EDodgePerkStat::ShieldSeconds:   return FString::Printf(TEXT("A shield lasts %s"), *Value);
	case EDodgePerkStat::FocusSeconds:    return FString::Printf(TEXT("Free slow time for %s"), *Value);
	case EDodgePerkStat::SmokeSeconds:    return FString::Printf(TEXT("The ninjas are blind for %s"), *Value);
	case EDodgePerkStat::GoldSeconds:     return FString::Printf(TEXT("Double points for %s"), *Value);
	case EDodgePerkStat::KickBackCharges: return FString::Printf(TEXT("%d kicks per kick back"), FMath::RoundToInt(To));
	case EDodgePerkStat::KickBackSeconds: return FString::Printf(TEXT("Kick back lasts %s"), *Value);
	case EDodgePerkStat::CloneSeconds:    return FString::Printf(TEXT("Shadow clones for %s"), *Value);
	case EDodgePerkStat::SpeedSeconds:    return FString::Printf(TEXT("Super speed for %s"), *Value);
	case EDodgePerkStat::StillWaterSeconds: return FString::Printf(TEXT("Time stands still for %s"), *Value);
	case EDodgePerkStat::ThunderRadius:   return FString::Printf(TEXT("The thunder clap reaches %s"), *FormatValue(To).Replace(TEXT("m"), TEXT(" m")));
	case EDodgePerkStat::ThunderCharges:  return FString::Printf(TEXT("%d thunder claps per pickup"), FMath::RoundToInt(To));
	case EDodgePerkStat::CloudSeconds:    return FString::Printf(TEXT("Cloud steps for %s"), *Value);
	case EDodgePerkStat::CloudJumps:      return FString::Printf(TEXT("%d cloud jumps per leap"), FMath::RoundToInt(To));
	case EDodgePerkStat::SkatesSeconds:   return FString::Printf(TEXT("Skate on the frozen pass for %s"), *Value);
	default:                              return FString();
	}
}

EDodgePower FDodgePerk::GetPower() const
{
	switch (Stat)
	{
	case EDodgePerkStat::ShieldSeconds:   return EDodgePower::Shield;
	case EDodgePerkStat::FocusSeconds:    return EDodgePower::Focus;
	case EDodgePerkStat::SmokeSeconds:    return EDodgePower::Smoke;
	case EDodgePerkStat::GoldSeconds:     return EDodgePower::Gold;
	case EDodgePerkStat::KickBackCharges:
	case EDodgePerkStat::KickBackSeconds: return EDodgePower::KickBack;
	case EDodgePerkStat::CloneSeconds:    return EDodgePower::ShadowClone;
	case EDodgePerkStat::SpeedSeconds:    return EDodgePower::SuperSpeed;
	case EDodgePerkStat::StillWaterSeconds: return EDodgePower::StillWater;
	case EDodgePerkStat::ThunderRadius:
	case EDodgePerkStat::ThunderCharges:  return EDodgePower::ThunderClap;
	case EDodgePerkStat::CloudSeconds:
	case EDodgePerkStat::CloudJumps:      return EDodgePower::CloudStep;
	case EDodgePerkStat::SkatesSeconds:   return EDodgePower::IceSkates;
	default:                              return EDodgePower::Count;
	}
}

const TArray<FDodgePerk>& UDodgeProfileSubsystem::GetPerkLadder()
{
	static TArray<FDodgePerk> Ladder;
	if (Ladder.IsEmpty())
	{
		FDodgePowerTuning Tuning;
		for (const FPerkStep& Step : PerkSteps)
		{
			FDodgePerk& Perk = Ladder.AddDefaulted_GetRef();
			Perk.Level = Step.Level;
			Perk.Stat = Step.Stat;
			Perk.From = Tuning.Get(Step.Stat);
			Perk.To = Step.To;
			Tuning.Set(Step.Stat, Step.To);
		}
	}
	return Ladder;
}

FDodgePowerTuning UDodgeProfileSubsystem::GetPowerTuning(int32 Level)
{
	FDodgePowerTuning Tuning;
	for (const FDodgePerk& Perk : GetPerkLadder())
	{
		if (Level >= Perk.Level)
		{
			Tuning.Set(Perk.Stat, Perk.To);
		}
	}
	return Tuning;
}

const FDodgePerk* UDodgeProfileSubsystem::GetNextPerk(int32 Level)
{
	return GetPerkLadder().FindByPredicate([Level](const FDodgePerk& Perk) { return Perk.Level > Level; });
}

int32 UDodgeProfileSubsystem::GetUnlockedPerkCount(int32 Level)
{
	int32 Count = 0;
	for (const FDodgePerk& Perk : GetPerkLadder())
	{
		Count += Level >= Perk.Level ? 1 : 0;
	}
	return Count;
}

void UDodgeProfileSubsystem::RecomputeLevel(FDodgePlayerProfile& Profile)
{
	Profile.TotalXP = FMath::Max<int64>(0, Profile.TotalXP);
	int64 Left = Profile.TotalXP;
	int32 Level = 1;
	while (Level < MaxLevel && Left >= GetXPForLevel(Level))
	{
		Left -= GetXPForLevel(Level);
		++Level;
	}
	Profile.Level = Level;
	Profile.XPToNextLevel = Level < MaxLevel ? GetXPForLevel(Level) : 0;
	Profile.XP = Level < MaxLevel ? static_cast<int32>(Left) : 0;
	Profile.RankTitle = GetRankTitle(Level);
}

void UDodgeProfileSubsystem::MergeBadges(FDodgePlayerProfile& Profile)
{
	// Every defined badge, in definition order, keeping what was saved for each id; unknown ids are dropped.
	TArray<FDodgeBadge> Merged = GetBadgeDefinitions();
	for (FDodgeBadge& Badge : Merged)
	{
		if (const FDodgeBadge* Saved = Profile.Badges.FindByPredicate([&Badge](const FDodgeBadge& B) { return B.Id == Badge.Id; }))
		{
			Badge.bUnlocked = Saved->bUnlocked;
			Badge.UnlockTime = Saved->UnlockTime;
		}
	}
	Profile.Badges = MoveTemp(Merged);
}

FString UDodgeProfileSubsystem::CleanName(const FString& Name)
{
	FString Clean;
	for (const TCHAR Char : Name.ToUpper())
	{
		if (Clean.Len() >= MaxNameLength)
		{
			break;
		}
		if (FChar::IsAlnum(Char) || Char == TEXT('-') || Char == TEXT('_') || Char == TEXT('.'))
		{
			Clean.AppendChar(Char);
		}
		else if (FChar::IsWhitespace(Char) && !Clean.IsEmpty() && !Clean.EndsWith(TEXT(" ")))
		{
			Clean.AppendChar(TEXT(' '));
		}
	}
	Clean.TrimEndInline();
	return Clean.IsEmpty() ? FString(DefaultName) : Clean;
}

FDodgePlayerProfile UDodgeProfileSubsystem::MakeProfile(const FString& Name)
{
	FDodgePlayerProfile Profile;
	Profile.Name = CleanName(Name);
	Profile.Created = FDateTime::UtcNow();
	Profile.LastPlayed = Profile.Created;
	RecomputeLevel(Profile);
	MergeBadges(Profile);
	return Profile;
}

int32 UDodgeProfileSubsystem::GradeValue(const FString& Grade)
{
	return Grade == TEXT("S") ? 5 : Grade == TEXT("A") ? 4 : Grade == TEXT("B") ? 3 : Grade == TEXT("C") ? 2 : Grade == TEXT("D") ? 1 : 0;
}

// ---- Loading and saving -----------------------------------------------------------------------

void UDodgeProfileSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	const TCHAR* CommandLine = FCommandLine::Get();
	const bool bSelfTest = FParse::Param(CommandLine, TEXT("DodgeProfileSelfTest"));
	FString Override;
	if (bSelfTest)
	{
		SlotName = SelfTestSlot;
	}
	else if (FParse::Value(CommandLine, TEXT("DodgeProfileSlot="), Override) && !Override.IsEmpty())
	{
		SlotName = Override;
	}
	else
	{
		// The scripted showcase plays its own rounds: never let it touch the player's profile.
		SlotName = FParse::Param(CommandLine, TEXT("DodgeShowcase")) ? ShowcaseSlot : RealSlot;
	}
	Load();

	if (bSelfTest)
	{
		// Once the engine is fully up: test, report and quit.
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
		{
			const bool bScorePassed = UDodgeScoreKeeper::RunSelfTest();
			const bool bStandPassed = ADodgeCharacter::RunStandSelfTest(); // The standing dodges' auto-pick.
			const bool bPassed = RunSelfTest() && bScorePassed && bStandPassed;
			UE_LOG(LogDodgeProfile, Display, TEXT("DodgeProfile: SELFTEST %s"), bPassed ? TEXT("PASS") : TEXT("FAIL"));
			FPlatformMisc::RequestExit(false);
			return false;
		}), 1.f);
	}
}

void UDodgeProfileSubsystem::Deinitialize()
{
	FlushPendingSaves(); // A round's save still being written finishes before the game goes.
	Super::Deinitialize();
}

void UDodgeProfileSubsystem::FlushPendingSaves()
{
	if (PendingSave.IsValid())
	{
		PendingSave.Wait();
		PendingSave = UE::Tasks::FTask();
	}
}

UDodgeSaveGame* UDodgeProfileSubsystem::TryLoadSlot(const FString& Slot, bool& bOutFileExisted) const
{
	bOutFileExisted = UGameplayStatics::DoesSaveGameExist(Slot, 0);
	if (!bOutFileExisted)
	{
		return nullptr;
	}
	TArray<uint8> File;
	TArray<uint8> Payload;
	FString Reason = TEXT("could not be read");
	UDodgeSaveGame* Loaded = nullptr;
	if (UGameplayStatics::LoadDataFromSlot(File, Slot, 0) && UnwrapPayload(File, Payload, Reason))
	{
		Loaded = Cast<UDodgeSaveGame>(UGameplayStatics::LoadGameFromMemory(Payload));
		Reason = Loaded ? FString() : FString(TEXT("not a Dodge profile save"));
	}
	if (!Loaded)
	{
		// Unreadable: keep a copy for the curious, so starting fresh loses nothing for good.
		const FString From = SlotPath(Slot);
		const FString To = SlotPath(Slot + TEXT(".corrupt"));
		const bool bCopied = IFileManager::Get().Copy(*To, *From) == COPY_OK;
		UE_LOG(LogDodgeProfile, Warning, TEXT("DodgeProfile: slot %s is damaged (%s)%s"), *Slot, *Reason,
			bCopied ? *FString::Printf(TEXT("; copy kept at %s"), *To) : TEXT(""));
	}
	return Loaded;
}

void UDodgeProfileSubsystem::Load()
{
	FlushPendingSaves();
	bool bMainExisted = false;
	bool bBackupExisted = false;
	UDodgeSaveGame* Loaded = TryLoadSlot(SlotName, bMainExisted);
	const TCHAR* Source = TEXT("main");
	if (!Loaded)
	{
		Loaded = TryLoadSlot(SlotName + BackupSuffix, bBackupExisted);
		Source = TEXT("backup");
	}
	if (!Loaded)
	{
		Loaded = Cast<UDodgeSaveGame>(UGameplayStatics::CreateSaveGameObject(UDodgeSaveGame::StaticClass()));
		Source = bMainExisted || bBackupExisted ? TEXT("fresh (save unreadable)") : TEXT("fresh (no save yet)");
	}
	if (Loaded->Version > UDodgeSaveGame::CurrentVersion)
	{
		// Made by a newer build: read what we know, and keep the original before it is ever overwritten.
		IFileManager::Get().Copy(*SlotPath(SlotName + FString::Printf(TEXT(".v%d"), Loaded->Version)), *SlotPath(SlotName));
		UE_LOG(LogDodgeProfile, Warning, TEXT("DodgeProfile: save version %d is newer than %d; reading what this build knows"),
			Loaded->Version, UDodgeSaveGame::CurrentVersion);
	}
	// Upgrades, keyed on Loaded->Version. Version 2 (24 Dec 2026) only added FDodgePlayerProfile::PracticeDrillsMask: a
	// version 1 save has no such property, so the tagged loader leaves it 0 (no drills done) and nothing else is needed.
	if (Loaded->Version < 2)
	{
		UE_LOG(LogDodgeProfile, Display, TEXT("DodgeProfile: upgraded a version %d save to %d (practice drills start empty)"), Loaded->Version,
			UDodgeSaveGame::CurrentVersion);
	}
	// Version 3 (25 Dec 2026) only added FDodgePlayerProfile::LastHero and FDodgeLeaderboardEntry::Hero: missing from an
	// older save, they load as 0, James, who played every round before there was a choice.
	if (Loaded->Version < 3)
	{
		UE_LOG(LogDodgeProfile, Display, TEXT("DodgeProfile: upgraded a version %d save to %d (every round so far was James's)"), Loaded->Version,
			UDodgeSaveGame::CurrentVersion);
	}
	Loaded->Version = UDodgeSaveGame::CurrentVersion;
	Sanitize(Loaded);
	Data = Loaded;

	const FDodgePlayerProfile& Active = GetActiveProfile();
	UE_LOG(LogDodgeProfile, Display, TEXT("DodgeProfile: loaded slot %s from %s: %d profile(s), active \"%s\" level %d %s, %d XP, best %d, %d leaderboard entries"),
		*SlotName, Source, Data->Profiles.Num(), *Active.Name, Active.Level, *Active.RankTitle, static_cast<int32>(Active.TotalXP),
		Active.BestScore, Data->Leaderboard.Num());
}

void UDodgeProfileSubsystem::Sanitize(UDodgeSaveGame* Save) const
{
	if (Save->Profiles.Num() > MaxProfiles)
	{
		Save->Profiles.SetNum(MaxProfiles);
	}
	if (Save->Profiles.IsEmpty())
	{
		Save->Profiles.Add(MakeProfile(DefaultName));
	}
	for (FDodgePlayerProfile& Profile : Save->Profiles)
	{
		Profile.Name = CleanName(Profile.Name);
		auto NonNegative = [](auto& Value) { Value = FMath::Max<std::decay_t<decltype(Value)>>(0, Value); };
		NonNegative(Profile.RoundsPlayed);
		NonNegative(Profile.RoundsCleared);
		NonNegative(Profile.TotalDodges);
		NonNegative(Profile.TotalPerfectDodges);
		NonNegative(Profile.TotalAcrobaticDodges);
		NonNegative(Profile.TotalKickBacks);
		NonNegative(Profile.TotalPowerUps);
		NonNegative(Profile.TotalHitsTaken);
		NonNegative(Profile.TotalScore);
		NonNegative(Profile.BestScore);
		NonNegative(Profile.BestChain);
		NonNegative(Profile.BestStars);
		NonNegative(Profile.HighestLevelCleared);
		Profile.PracticeDrillsMask &= DodgePractice::AllDrillsMask;
		Profile.LastHero = static_cast<uint8>(DodgeHero::FromIndex(Profile.LastHero));
		Profile.BestMultiplier = FMath::Clamp(Profile.BestMultiplier, 1, UDodgeScoreKeeper::MaxMultiplier);
		Profile.BestTime = FMath::IsFinite(Profile.BestTime) ? FMath::Max(0.f, Profile.BestTime) : 0.f;
		Profile.PlayTimeSeconds = FMath::IsFinite(Profile.PlayTimeSeconds) ? FMath::Max(0.0, Profile.PlayTimeSeconds) : 0.0;
		if (GradeValue(Profile.BestGrade) == 0)
		{
			Profile.BestGrade.Reset();
		}
		RecomputeLevel(Profile);
		MergeBadges(Profile);
	}
	Save->ActiveProfile = FMath::Clamp(Save->ActiveProfile, 0, Save->Profiles.Num() - 1);

	Save->Leaderboard.RemoveAll([](const FDodgeLeaderboardEntry& Entry) { return Entry.Score <= 0; });
	Save->Leaderboard.StableSort([](const FDodgeLeaderboardEntry& A, const FDodgeLeaderboardEntry& B) { return A.Score > B.Score; });
	if (Save->Leaderboard.Num() > LeaderboardSize)
	{
		Save->Leaderboard.SetNum(LeaderboardSize);
	}
	for (FDodgeLeaderboardEntry& Entry : Save->Leaderboard)
	{
		Entry.Name = CleanName(Entry.Name);
		Entry.PlayerLevel = FMath::Clamp(Entry.PlayerLevel, 1, MaxLevel);
		Entry.Hero = static_cast<uint8>(DodgeHero::FromIndex(Entry.Hero));
	}
}

bool UDodgeProfileSubsystem::Save(bool bAsync)
{
	if (!Data || SlotName.IsEmpty())
	{
		return false;
	}
	Data->Version = UDodgeSaveGame::CurrentVersion;
	Data->Saved = FDateTime::UtcNow();
	ISaveGameSystem* SaveSystem = IPlatformFeaturesModule::Get().GetSaveGameSystem();
	if (bAsync && SaveSystem && SlotName != SelfTestSlot) // The self test reads the files straight back: always in step.
	{
		// The bytes are made here, from the profile as it is now; only the file writes go to the worker.
		TArray<uint8> Payload;
		TArray<uint8> File;
		if (!UGameplayStatics::SaveGameToMemory(Data, Payload) || !WrapPayload(Payload, File))
		{
			UE_LOG(LogDodgeProfile, Display, TEXT("DodgeProfile: saved slot %s FAILED"), *SlotName);
			return false;
		}
		auto Write = [SaveSystem, Slot = SlotName, File = MoveTemp(File)]()
		{
			const bool bSaved = SaveSystem->SaveGame(false, *Slot, 0, File);
			// A second copy: if the main file is ever cut short (a crash mid-write), the backup is loaded instead.
			const bool bBackedUp = bSaved && SaveSystem->SaveGame(false, *(Slot + BackupSuffix), 0, File);
			UE_LOG(LogDodgeProfile, Display, TEXT("DodgeProfile: saved slot %s%s%s (written in the background)"), *Slot,
				bSaved ? TEXT("") : TEXT(" FAILED"), bBackedUp ? TEXT(" (+ backup)") : TEXT(""));
		};
		PendingSave = PendingSave.IsValid()
			? UE::Tasks::Launch(UE_SOURCE_LOCATION, MoveTemp(Write), UE::Tasks::Prerequisites(PendingSave))
			: UE::Tasks::Launch(UE_SOURCE_LOCATION, MoveTemp(Write));
		return true;
	}
	FlushPendingSaves(); // An older save still being written must not land after this one.
	const bool bSaved = WriteSaveSlot(Data, SlotName);
	// A second copy: if the main file is ever cut short (a crash mid-write), the backup is loaded instead.
	const bool bBackedUp = bSaved && WriteSaveSlot(Data, SlotName + BackupSuffix);
	UE_LOG(LogDodgeProfile, Display, TEXT("DodgeProfile: saved slot %s%s%s"), *SlotName, bSaved ? TEXT("") : TEXT(" FAILED"),
		bBackedUp ? TEXT(" (+ backup)") : TEXT(""));
	return bSaved;
}

// ---- Profiles ---------------------------------------------------------------------------------

const FDodgePlayerProfile& UDodgeProfileSubsystem::GetActiveProfile() const
{
	static const FDodgePlayerProfile Empty = MakeProfile(DefaultName);
	return Data && Data->Profiles.IsValidIndex(Data->ActiveProfile) ? Data->Profiles[Data->ActiveProfile] : Empty;
}

FDodgePlayerProfile& UDodgeProfileSubsystem::GetActiveProfileMutable()
{
	check(Data && Data->Profiles.IsValidIndex(Data->ActiveProfile));
	return Data->Profiles[Data->ActiveProfile];
}

int32 UDodgeProfileSubsystem::GetActiveProfileIndex() const
{
	return Data ? Data->ActiveProfile : 0;
}

const TArray<FDodgePlayerProfile>& UDodgeProfileSubsystem::GetProfiles() const
{
	static const TArray<FDodgePlayerProfile> None;
	return Data ? Data->Profiles : None;
}

bool UDodgeProfileSubsystem::CreateProfile(const FString& Name)
{
	if (!Data || Data->Profiles.Num() >= MaxProfiles)
	{
		return false;
	}
	Data->ActiveProfile = Data->Profiles.Add(MakeProfile(Name));
	DodgeHero::ForgetSession(); // The new profile's own pick (James).
	UE_LOG(LogDodgeProfile, Display, TEXT("DodgeProfile: created \"%s\""), *GetActiveProfile().Name);
	Save();
	return true;
}

bool UDodgeProfileSubsystem::SelectProfile(int32 Index)
{
	if (!Data || !Data->Profiles.IsValidIndex(Index))
	{
		return false;
	}
	Data->ActiveProfile = Index;
	DodgeHero::ForgetSession(); // This profile's last pick is the session's again.
	Save();
	return true;
}

bool UDodgeProfileSubsystem::RenameProfile(const FString& Name)
{
	if (!Data)
	{
		return false;
	}
	GetActiveProfileMutable().Name = CleanName(Name);
	Save();
	return true;
}

bool UDodgeProfileSubsystem::DeleteProfile(int32 Index)
{
	if (!Data || !Data->Profiles.IsValidIndex(Index))
	{
		return false;
	}
	if (Data->Profiles.Num() == 1)
	{
		Data->Profiles[0] = MakeProfile(DefaultName);
	}
	else
	{
		Data->Profiles.RemoveAt(Index);
		if (Data->ActiveProfile > Index)
		{
			--Data->ActiveProfile;
		}
		Data->ActiveProfile = FMath::Clamp(Data->ActiveProfile, 0, Data->Profiles.Num() - 1);
		DodgeHero::ForgetSession();
	}
	Save();
	return true;
}

TArray<FDodgeLeaderboardEntry> UDodgeProfileSubsystem::GetLeaderboard() const
{
	return Data ? Data->Leaderboard : TArray<FDodgeLeaderboardEntry>();
}

// ---- A round ended ----------------------------------------------------------------------------

const FDodgeRoundRewards& UDodgeProfileSubsystem::ApplyRound(const FDodgeRoundStats& InStats)
{
	FDodgeRoundRewards Rewards;
	if (bPracticeActive)
	{
		// Practice never counts: nothing given, placed or saved (the last real round's rewards are kept as they were).
		UE_LOG(LogDodgeProfile, Display, TEXT("DodgeProfile: a round during practice was refused (practice never counts)"));
		static const FDodgeRoundRewards Refused;
		return Refused;
	}
	if (!Data)
	{
		LastRewards = Rewards;
		return LastRewards;
	}
	FDodgePlayerProfile& Profile = GetActiveProfileMutable();
	FDodgeRoundStats Stats = InStats;

	Rewards.bValid = true;
	Rewards.LevelBefore = Profile.Level;
	Rewards.XPBefore = Profile.XP;
	Rewards.XPToNextBefore = Profile.XPToNextLevel;
	Rewards.RankBefore = Profile.RankTitle;
	Rewards.PreviousBest = Profile.BestScore;
	Stats.bNewHighScore = Stats.FinalScore > 0 && Stats.FinalScore > Profile.BestScore;

	// Lifetime stats.
	++Profile.RoundsPlayed;
	Profile.RoundsCleared += Stats.bCleared ? 1 : 0;
	Profile.TotalDodges += Stats.Dodges;
	Profile.TotalPerfectDodges += Stats.PerfectDodges;
	Profile.TotalAcrobaticDodges += Stats.AcrobaticDodges;
	Profile.TotalKickBacks += Stats.KickBacks;
	Profile.TotalPowerUps += Stats.PowerUpsCollected;
	Profile.TotalHitsTaken += Stats.HitsTaken;
	Profile.TotalScore += Stats.FinalScore;
	Profile.BestScore = FMath::Max(Profile.BestScore, Stats.FinalScore);
	Profile.BestChain = FMath::Max(Profile.BestChain, Stats.BestChain);
	Profile.BestMultiplier = FMath::Max(Profile.BestMultiplier, Stats.MaxMultiplier);
	Profile.BestStars = FMath::Max(Profile.BestStars, Stats.Stars);
	Profile.BestTime = FMath::Max(Profile.BestTime, Stats.TimeSurvived);
	if (GradeValue(Stats.Grade) > GradeValue(Profile.BestGrade))
	{
		Profile.BestGrade = Stats.Grade;
	}
	Profile.PlayTimeSeconds += Stats.TimeSurvived;
	Profile.ComboMovesUsedMask |= Stats.ComboMovesUsedMask;
	Profile.LastPlayed = FDateTime::UtcNow();
	if (Stats.bCleared)
	{
		// Clearing level N opens level N + 1.
		Rewards.LevelCleared = FMath::Max(1, Stats.LevelNumber);
		Rewards.bNewLevelOpened = Rewards.LevelCleared > Profile.HighestLevelCleared;
		Profile.HighestLevelCleared = FMath::Max(Profile.HighestLevelCleared, Rewards.LevelCleared);
	}

	// Badges.
	MergeBadges(Profile);
	for (int32 Index = 0; Index < Profile.Badges.Num() && Index < static_cast<int32>(UE_ARRAY_COUNT(BadgeDefs)); ++Index)
	{
		FDodgeBadge& Badge = Profile.Badges[Index];
		if (!Badge.bUnlocked && BadgeDefs[Index].Test(Stats, Profile))
		{
			Badge.bUnlocked = true;
			Badge.UnlockTime = FDateTime::UtcNow();
			Rewards.BadgesUnlocked.Add(Badge);
		}
	}

	// XP.
	auto AddXP = [&Rewards](const TCHAR* Label, int32 XP)
	{
		if (XP > 0)
		{
			FDodgeXPLine& Line = Rewards.Breakdown.AddDefaulted_GetRef();
			Line.Label = Label;
			Line.XP = XP;
			Rewards.XPGained += XP;
		}
	};
	AddXP(TEXT("Score"), Stats.FinalScore / ScorePerXP);
	AddXP(TEXT("Dodges"), Stats.Dodges * XPPerDodge);
	AddXP(TEXT("Perfect dodges"), Stats.PerfectDodges * XPPerPerfect);
	AddXP(TEXT("Return to sender"), Stats.KickBacks * XPPerKickBack);
	AddXP(TEXT("Waves cleared"), Stats.WavesCleared * XPPerWave);
	AddXP(TEXT("Level clear"), Stats.bCleared ? XPLevelClear : 0);
	AddXP(TEXT("Stars"), Stats.Stars * XPPerStar);
	AddXP(*FString::Printf(TEXT("Grade %s"), *Stats.Grade), XPForGrade(Stats.Grade));
	AddXP(TEXT("New high score"), Stats.bNewHighScore ? XPNewHighScore : 0);
	AddXP(TEXT("Badges"), Rewards.BadgesUnlocked.Num() * XPPerBadge);
	Profile.TotalXP += Rewards.XPGained;
	RecomputeLevel(Profile);
	Rewards.LevelAfter = Profile.Level;
	Rewards.LevelsGained = Profile.Level - Rewards.LevelBefore;
	Rewards.NewRank = Profile.RankTitle;
	Rewards.bRankUp = Rewards.NewRank != Rewards.RankBefore;
	for (const FDodgePerk& Perk : GetPerkLadder())
	{
		if (Perk.Level > Rewards.LevelBefore && Perk.Level <= Rewards.LevelAfter)
		{
			Rewards.PerksUnlocked.Add(Perk);
		}
	}

	// The local top 10.
	if (Stats.FinalScore > 0)
	{
		FDodgeLeaderboardEntry Entry;
		Entry.Name = Profile.Name;
		Entry.Score = Stats.FinalScore;
		Entry.Grade = Stats.Grade;
		Entry.Date = FDateTime::UtcNow();
		Entry.PlayerLevel = Profile.Level;
		Entry.WavesCleared = Stats.WavesCleared;
		Entry.bCleared = Stats.bCleared;
		Entry.Stars = Stats.Stars;
		Entry.BestChain = Stats.BestChain;
		Entry.Hero = static_cast<uint8>(DodgeHero::FromIndex(Stats.Hero));
		int32 Place = 0;
		while (Place < Data->Leaderboard.Num() && Data->Leaderboard[Place].Score >= Entry.Score)
		{
			++Place;
		}
		if (Place < LeaderboardSize)
		{
			Data->Leaderboard.Insert(Entry, Place);
			if (Data->Leaderboard.Num() > LeaderboardSize)
			{
				Data->Leaderboard.SetNum(LeaderboardSize);
			}
			Stats.LeaderboardRank = Place + 1;
		}
	}
	Rewards.bNewHighScore = Stats.bNewHighScore;
	Rewards.LeaderboardRank = Stats.LeaderboardRank;
	Rewards.Stats = Stats;
	LastRewards = Rewards;

	FString Lines;
	for (const FDodgeXPLine& Line : Rewards.Breakdown)
	{
		Lines += FString::Printf(TEXT("%s +%d, "), *Line.Label, Line.XP);
	}
	FString Badges;
	for (const FDodgeBadge& Badge : Rewards.BadgesUnlocked)
	{
		Badges += Badge.Name + TEXT(", ");
	}
	FString Perks;
	for (const FDodgePerk& Perk : Rewards.PerksUnlocked)
	{
		Perks += FString::Printf(TEXT("LV %d %s %s -> %s, "), Perk.Level, *Perk.GetName(), *Perk.FormatValue(Perk.From), *Perk.FormatValue(Perk.To));
	}
	UE_LOG(LogDodgeProfile, Display, TEXT("DodgeProfile: PERKS unlocked: %s; level cleared %d (highest %d%s)"),
		Perks.IsEmpty() ? TEXT("none") : *Perks.LeftChop(2), Rewards.LevelCleared, Profile.HighestLevelCleared,
		Rewards.bNewLevelOpened ? TEXT(", new level opened") : TEXT(""));
	UE_LOG(LogDodgeProfile, Display,
		TEXT("DodgeProfile: ROUND REWARDS \"%s\": +%d XP (%s) level %d -> %d (%s%s), %d/%d XP; high score %s (was %d); leaderboard #%d; badges: %s"),
		*Profile.Name, Rewards.XPGained, *Lines.LeftChop(2), Rewards.LevelBefore, Rewards.LevelAfter, *Rewards.NewRank,
		Rewards.bRankUp ? TEXT(", RANK UP") : TEXT(""), Profile.XP, Profile.XPToNextLevel, Rewards.bNewHighScore ? TEXT("NEW") : TEXT("no"),
		Rewards.PreviousBest, Rewards.LeaderboardRank, Badges.IsEmpty() ? TEXT("none") : *Badges.LeftChop(2));

	// The round's end: the victory starts this same frame, so the two file writes happen in the background.
	Save(true);
	return LastRewards;
}

// ---- Practice drills ---------------------------------------------------------------------------

bool UDodgeProfileSubsystem::MarkPracticeDrills(int64 Bits)
{
	if (!Data)
	{
		return false;
	}
	FDodgePlayerProfile& Profile = GetActiveProfileMutable();
	const int64 New = Bits & ~Profile.PracticeDrillsMask & DodgePractice::AllDrillsMask;
	if (New == 0)
	{
		return false;
	}
	Profile.PracticeDrillsMask |= New;
	Save(true); // Off the game thread: a drill ticks off mid-move.
	return true;
}

void UDodgeProfileSubsystem::SetLastHero(int32 Hero)
{
	if (!Data)
	{
		return;
	}
	FDodgePlayerProfile& Profile = GetActiveProfileMutable();
	const uint8 Clean = static_cast<uint8>(DodgeHero::FromIndex(Hero));
	if (Profile.LastHero != Clean)
	{
		Profile.LastHero = Clean;
		Save(true);
	}
}

// ---- Self test (-DodgeProfileSelfTest) --------------------------------------------------------

bool UDodgeProfileSubsystem::RunSelfTest()
{
	if (SlotName != SelfTestSlot)
	{
		return false; // Never on a real slot.
	}
	bool bAllPassed = true;
	auto Check = [&bAllPassed](bool bOk, const TCHAR* What)
	{
		UE_LOG(LogDodgeProfile, Display, TEXT("DodgeProfile: selftest %s: %s"), bOk ? TEXT("ok  ") : TEXT("FAIL"), What);
		bAllPassed &= bOk;
	};
	auto Wipe = [this]()
	{
		FlushPendingSaves();
		for (const FString& Slot : { SlotName, SlotName + BackupSuffix })
		{
			UGameplayStatics::DeleteGameInSlot(Slot, 0);
		}
		IFileManager::Get().Delete(*SlotPath(SlotName + TEXT(".corrupt")), false, true, true);
		IFileManager::Get().Delete(*SlotPath(SlotName + BackupSuffix + TEXT(".corrupt")), false, true, true);
	};

	// 1. A fresh start gives one default profile.
	Wipe();
	Load();
	Check(GetProfiles().Num() == 1 && GetActiveProfile().Name == DefaultName && GetActiveProfile().Level == 1, TEXT("fresh start: one PLAYER at level 1"));
	Check(GetActiveProfile().Badges.Num() == GetBadgeDefinitions().Num() && GetActiveProfile().GetUnlockedBadgeCount() == 0, TEXT("fresh start: all badges, none unlocked"));

	// 2. Profile management.
	Check(CreateProfile(TEXT("  ninja   kid!!  ")) && GetActiveProfile().Name == TEXT("NINJA KID") && GetActiveProfileIndex() == 1, TEXT("create cleans the name and selects it"));
	Check(RenameProfile(TEXT("Kage")) && GetActiveProfile().Name == TEXT("KAGE"), TEXT("rename"));
	Check(CreateProfile(TEXT("Ren")) && !CreateProfile(TEXT("Fourth")) && GetProfiles().Num() == 3, TEXT("three profiles at most"));
	Check(SelectProfile(1) && GetActiveProfile().Name == TEXT("KAGE") && !SelectProfile(7), TEXT("select"));

	// 3. A great round, then a weaker one.
	FDodgeRoundStats Great;
	Great.bFinished = true;
	Great.bCleared = true;
	Great.TimeSurvived = 100.5f;
	Great.Dodges = 140;
	Great.AcrobaticDodges = 80;
	Great.PerfectDodges = 22;
	Great.CloseDodges = 40;
	Great.BestChain = 55;
	Great.MaxMultiplier = 8;
	Great.KickBacks = 3;
	Great.PowerUpsCollected = 6;
	Great.WavesCleared = 3;
	Great.LivesLeft = 3;
	Great.MaxLives = 3;
	Great.Stars = 3;
	Great.BestMultiDodge = 3;
	Great.ComboMovesUsedMask = 0b101010101;
	Great.FinalScore = 160000;
	Great.Grade = TEXT("S");
	const FDodgeRoundRewards First = ApplyRound(Great);
	Check(First.bNewHighScore && First.LeaderboardRank == 1 && First.XPGained > 5000 && First.LevelAfter > 1, TEXT("great round: high score, #1, XP and levels"));
	Check(First.BadgesUnlocked.Num() >= 10, *FString::Printf(TEXT("great round unlocks badges (%d)"), First.BadgesUnlocked.Num()));
	FDodgeRoundStats Weak = Great;
	Weak.bCleared = false;
	Weak.FinalScore = 9000;
	Weak.Grade = TEXT("D");
	Weak.Stars = 0;
	Weak.ComboMovesUsedMask = 0b010101010;
	const FDodgeRoundRewards Second = ApplyRound(Weak);
	Check(!Second.bNewHighScore && Second.LeaderboardRank == 2, TEXT("weaker round: no high score, #2"));
	Check(Second.BadgesUnlocked.ContainsByPredicate([](const FDodgeBadge& B) { return B.Id == TEXT("combo_artist"); }), TEXT("combo mask adds up across rounds"));

	// 3b. Practice (24 Dec 2026): while it runs, a round gives nothing at all; only drills are saved.
	{
		const FDodgePlayerProfile Was = GetActiveProfile();
		const int32 BoardWas = GetLeaderboard().Num();
		const FDodgeRoundRewards LastWas = GetLastRoundRewards();
		SetPracticeActive(true);
		const FDodgeRoundRewards& InPractice = ApplyRound(Great);
		const FDodgePlayerProfile& Now = GetActiveProfile();
		Check(!InPractice.bValid && InPractice.XPGained == 0 && Now.TotalXP == Was.TotalXP && Now.RoundsPlayed == Was.RoundsPlayed
			&& Now.TotalDodges == Was.TotalDodges && Now.BestScore == Was.BestScore && Now.GetUnlockedBadgeCount() == Was.GetUnlockedBadgeCount()
			&& Now.HighestLevelCleared == Was.HighestLevelCleared && GetLeaderboard().Num() == BoardWas
			&& GetLastRoundRewards().XPGained == LastWas.XPGained, TEXT("practice: a round gives no XP, stats, badges or leaderboard place"));
		const bool bFirstMark = MarkPracticeDrills(DodgePractice::DrillBit(DodgePractice::EDrill::Hurricane) | DodgePractice::DrillBit(DodgePractice::EDrill::MatrixLean));
		const bool bAgain = MarkPracticeDrills(DodgePractice::DrillBit(DodgePractice::EDrill::Hurricane));
		const bool bUnknown = MarkPracticeDrills(int64(1) << 62);
		Check(bFirstMark && !bAgain && !bUnknown && DodgePractice::CountDone(GetActiveProfile().PracticeDrillsMask) == 2
			&& GetActiveProfile().TotalXP == Was.TotalXP, TEXT("practice: drills tick off once each, unknown bits ignored, nothing else changes"));
		SetPracticeActive(false);
		Check(!IsPracticeActive(), TEXT("practice lock released"));
		Check(DodgePractice::RunSelfTest(), TEXT("practice options and drill table"));
	}

	// 4. Round trip: what is on disk is what was in memory.
	const FDodgePlayerProfile Before = GetActiveProfile();
	const TArray<FDodgeLeaderboardEntry> BoardBefore = GetLeaderboard();
	const int32 CountBefore = GetProfiles().Num();
	const int32 ActiveBefore = GetActiveProfileIndex();
	Data = nullptr;
	Load();
	const FDodgePlayerProfile& After = GetActiveProfile();
	bool bSame = GetProfiles().Num() == CountBefore && GetActiveProfileIndex() == ActiveBefore && After.Name == Before.Name
		&& After.TotalXP == Before.TotalXP && After.Level == Before.Level && After.XP == Before.XP && After.RankTitle == Before.RankTitle
		&& After.BestScore == Before.BestScore && After.BestChain == Before.BestChain && After.RoundsPlayed == Before.RoundsPlayed
		&& After.TotalDodges == Before.TotalDodges && After.ComboMovesUsedMask == Before.ComboMovesUsedMask
		&& After.PracticeDrillsMask == Before.PracticeDrillsMask && DodgePractice::CountDone(After.PracticeDrillsMask) == 2
		&& FMath::IsNearlyEqual(After.PlayTimeSeconds, Before.PlayTimeSeconds) && After.BestGrade == Before.BestGrade
		&& After.Badges.Num() == Before.Badges.Num() && GetLeaderboard().Num() == BoardBefore.Num();
	for (int32 Index = 0; bSame && Index < After.Badges.Num(); ++Index)
	{
		bSame = After.Badges[Index].Id == Before.Badges[Index].Id && After.Badges[Index].bUnlocked == Before.Badges[Index].bUnlocked
			&& After.Badges[Index].UnlockTime == Before.Badges[Index].UnlockTime && !After.Badges[Index].Name.IsEmpty();
	}
	for (int32 Index = 0; bSame && Index < BoardBefore.Num(); ++Index)
	{
		bSame = GetLeaderboard()[Index].Score == BoardBefore[Index].Score && GetLeaderboard()[Index].Name == BoardBefore[Index].Name
			&& GetLeaderboard()[Index].Date == BoardBefore[Index].Date && GetLeaderboard()[Index].Grade == BoardBefore[Index].Grade;
	}
	Check(bSame, TEXT("save and reload give the same profiles, badges, drills and leaderboard"));

	// 4b. A version 1 save (before the practice drills) still loads, as version 2 with no drills.
	{
		UDodgeSaveGame* Old = Cast<UDodgeSaveGame>(UGameplayStatics::CreateSaveGameObject(UDodgeSaveGame::StaticClass()));
		Old->Version = 1;
		Old->Profiles = Data->Profiles;
		Old->ActiveProfile = Data->ActiveProfile;
		Old->Leaderboard = Data->Leaderboard;
		for (FDodgePlayerProfile& Profile : Old->Profiles)
		{
			Profile.PracticeDrillsMask = 0;
		}
		FlushPendingSaves();
		const bool bWritten = WriteSaveSlot(Old, SlotName);
		Data = nullptr;
		Load();
		Check(bWritten && Data && Data->Version == UDodgeSaveGame::CurrentVersion && GetActiveProfile().TotalXP == Before.TotalXP
			&& GetActiveProfile().PracticeDrillsMask == 0 && GetProfiles().Num() == CountBefore, TEXT("a version 1 save loads as the current version, no drills done"));
		MarkPracticeDrills(Before.PracticeDrillsMask); // Saves (main and backup) for the tests below.
	}

	// 4c. Heroes (25 Dec 2026): the last pick and each entry's hero are saved; a version 2 save loads them as James.
	{
		FDodgeRoundStats Kaede = Great;
		Kaede.FinalScore = 170000;
		Kaede.Hero = static_cast<int32>(EDodgeHero::Kaede);
		const FDodgeRoundRewards& Placed = ApplyRound(Kaede);
		const bool bPlaced = Placed.LeaderboardRank == 1 && GetLeaderboard()[0].Hero == static_cast<uint8>(EDodgeHero::Kaede)
			&& GetLeaderboard().Last().Hero == static_cast<uint8>(EDodgeHero::James);
		SetLastHero(static_cast<int32>(EDodgeHero::Tsuki));
		SetLastHero(99); // Out of range: James.
		const bool bClamped = GetActiveProfile().LastHero == 0;
		SetLastHero(static_cast<int32>(EDodgeHero::Tsuki));
		FlushPendingSaves();
		Data = nullptr;
		Load();
		Check(bPlaced && bClamped && GetActiveProfile().LastHero == static_cast<uint8>(EDodgeHero::Tsuki)
			&& GetLeaderboard()[0].Hero == static_cast<uint8>(EDodgeHero::Kaede), TEXT("heroes: last pick and leaderboard tags saved and reloaded"));

		UDodgeSaveGame* Old = Cast<UDodgeSaveGame>(UGameplayStatics::CreateSaveGameObject(UDodgeSaveGame::StaticClass()));
		Old->Version = 2;
		Old->Profiles = Data->Profiles;
		Old->ActiveProfile = Data->ActiveProfile;
		Old->Leaderboard = Data->Leaderboard;
		for (FDodgePlayerProfile& Profile : Old->Profiles)
		{
			Profile.LastHero = 0; // A version 2 save has no such property: the loader leaves it at its default.
		}
		for (FDodgeLeaderboardEntry& Entry : Old->Leaderboard)
		{
			Entry.Hero = 0;
		}
		FlushPendingSaves();
		const bool bWritten = WriteSaveSlot(Old, SlotName);
		Data = nullptr;
		Load();
		Check(bWritten && Data && Data->Version == UDodgeSaveGame::CurrentVersion && GetActiveProfile().LastHero == 0
			&& GetLeaderboard().Num() == Old->Leaderboard.Num() && GetLeaderboard()[0].Hero == 0 && GetActiveProfile().TotalXP > 0,
			TEXT("heroes: a version 2 save loads, every entry and pick James"));
		EDodgeHero Parsed = EDodgeHero::James;
		Check(DodgeHero::Parse(TEXT("kaede"), Parsed) && Parsed == EDodgeHero::Kaede && DodgeHero::Parse(TEXT(" TSUKI "), Parsed)
			&& Parsed == EDodgeHero::Tsuki && !DodgeHero::Parse(TEXT("ninja"), Parsed) && DodgeHero::Get(EDodgeHero::Tsuki).MaxLives == 2
			&& DodgeHero::Get(EDodgeHero::Kaede).RunScale < 1.f && DodgeHero::FromIndex(7) == EDodgeHero::James,
			TEXT("heroes: names parse, Tsuki has two lives, Kaede runs slower"));
		Check(ADodgeCharacter::RunHeroSelfTest(), TEXT("heroes: iaido arc and rewind rules"));
		SetLastHero(static_cast<int32>(EDodgeHero::Kaede)); // Saves (main and backup) for the tests below.
		FlushPendingSaves();
	}

	// 5. A broken main file: the backup is used.
	const int64 XPNow = GetActiveProfile().TotalXP; // The heroes round above added some.
	const FString MainPath = SlotPath(SlotName);
	const bool bFileWhereExpected = IFileManager::Get().FileExists(*MainPath);
	Check(bFileWhereExpected, *FString::Printf(TEXT("save file at %s"), *MainPath));
	if (bFileWhereExpected)
	{
		FFileHelper::SaveStringToFile(TEXT("this is not a save game"), *MainPath);
		Data = nullptr;
		Load();
		Check(GetActiveProfile().TotalXP == XPNow && GetProfiles().Num() == CountBefore, TEXT("corrupt main file: loaded from the backup"));
		Check(IFileManager::Get().FileExists(*SlotPath(SlotName + TEXT(".corrupt"))), TEXT("corrupt file kept as .corrupt"));

		// A file cut short (a crash mid-write) is caught too.
		TArray<uint8> Whole;
		FFileHelper::LoadFileToArray(Whole, *SlotPath(SlotName + BackupSuffix));
		Whole.SetNum(Whole.Num() / 2);
		FFileHelper::SaveArrayToFile(Whole, *MainPath);
		Data = nullptr;
		Load();
		Check(GetActiveProfile().TotalXP == XPNow, TEXT("truncated main file: loaded from the backup"));

		// 6. Both broken: a fresh profile, no crash.
		FFileHelper::SaveStringToFile(TEXT("garbage"), *MainPath);
		FFileHelper::SaveStringToFile(TEXT("more garbage"), *SlotPath(SlotName + BackupSuffix));
		Data = nullptr;
		Load();
		Check(GetProfiles().Num() == 1 && GetActiveProfile().Name == DefaultName && GetActiveProfile().TotalXP == 0, TEXT("both files corrupt: fresh PLAYER"));
	}

	// 7. Deleting: the last profile is reset, not removed.
	CreateProfile(TEXT("Temp"));
	Check(DeleteProfile(1) && GetProfiles().Num() == 1 && GetActiveProfileIndex() == 0, TEXT("delete a profile"));
	Check(DeleteProfile(0) && GetProfiles().Num() == 1 && GetActiveProfile().Name == DefaultName, TEXT("deleting the last one resets it"));

	// Perk ladder: level 1 is the base tuning, every perk is reached by level 30 and only ever raises a number.
	{
		const FDodgePowerTuning Base;
		const FDodgePowerTuning One = GetPowerTuning(1);
		const FDodgePowerTuning Top = GetPowerTuning(MaxLevel);
		bool bRises = true;
		for (const FDodgePerk& Perk : GetPerkLadder())
		{
			bRises &= Perk.To > Perk.From && Perk.Level >= 2 && Perk.Level <= 30;
		}
		Check(One.ShieldSeconds == Base.ShieldSeconds && One.PickupSeconds == Base.PickupSeconds && One.FocusSeconds == Base.FocusSeconds
			&& One.SmokeSeconds == Base.SmokeSeconds && One.GoldSeconds == Base.GoldSeconds && One.KickBackCharges == Base.KickBackCharges
			&& One.KickBackSeconds == Base.KickBackSeconds && Base.ShieldSeconds == 12.f && Base.KickBackCharges == 3, TEXT("perks: level 1 is the base tuning"));
		Check(bRises && GetUnlockedPerkCount(30) == GetPerkLadder().Num() && GetNextPerk(30) == nullptr && GetNextPerk(1) && GetNextPerk(1)->Level == 2,
			TEXT("perks: each one raises a number, all by level 30"));
		Check(Top.ShieldSeconds == 16.f && Top.KickBackCharges == 5 && GetPowerTuning(2).ShieldSeconds == 14.f, TEXT("perks: values at levels 2 and 50"));
		Check(Base.SkatesSeconds == 10.f && GetPowerTuning(16).SkatesSeconds == 10.f && GetPowerTuning(17).SkatesSeconds == 11.5f
			&& Top.SkatesSeconds == 13.f, TEXT("perks: ice skates 10 s, 11.5 s at level 17, 13 s at 28"));
	}

	// Snow and ice (DodgeSurface.h): level 1 untouched, level 2 slides and skids farther, ice farther still, the skates.
	{
		int32 FootingChecks = 0;
		TArray<FString> FootingFailures;
		DodgeFooting::RunSelfTest(FootingChecks, FootingFailures);
		for (const FString& Failure : FootingFailures)
		{
			UE_LOG(LogDodgeProfile, Display, TEXT("DodgeProfile: selftest FAIL: %s"), *Failure);
		}
		Check(FootingFailures.IsEmpty() && FootingChecks >= 10, *FString::Printf(TEXT("footing: %d snow and ice checks"), FootingChecks));
		Check(FCString::Strcmp(ADodgePickup::GetName(EDodgePower::IceSkates), TEXT("ICE SKATES")) == 0
			&& FDodgePowerTuning().Get(EDodgePerkStat::SkatesSeconds) == 10.f, TEXT("ice skates: named and tuned"));
	}

	// Rank ladder sanity.
	Check(GetRankTitle(1) == TEXT("INITIATE") && GetRankTitle(10) == TEXT("BLADE DANCER") && GetRankTitle(50) == TEXT("LEGEND"), TEXT("rank ladder"));

	Wipe();
	return bAllPassed;
}
