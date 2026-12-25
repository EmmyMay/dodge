// Practice mode (24 Dec 2026): the session's options, the move drills, and which drill James is doing now.

#include "DodgePractice.h"

#include "DodgeCharacter.h"
#include "DodgePickup.h"
#include "DodgeProjectile.h"
#include "GameFramework/CharacterMovementComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogDodgePractice, Log, All);

// ---- Options -------------------------------------------------------------------------------------

float FDodgePracticeOptions::GetDifficulty() const
{
	static const float Difficulty[RateCount] = { 0.05f, 0.35f, 0.65f, 0.95f };
	return Difficulty[FMath::Clamp(Rate, 0, RateCount - 1)];
}

int32 FDodgePracticeOptions::GetNinjaChoice(int32 Index)
{
	static const int32 Choices[NinjaChoiceCount] = { 1, 2, 4, 8 };
	return Choices[FMath::Clamp(Index, 0, NinjaChoiceCount - 1)];
}

int32 FDodgePracticeOptions::GetNinjaCount() const
{
	return GetNinjaChoice(Ninjas);
}

float FDodgePracticeOptions::GetTimeScale() const
{
	static const float Scales[SpeedCount] = { 1.f, 0.75f, 0.5f };
	return Scales[FMath::Clamp(Speed, 0, SpeedCount - 1)];
}

bool FDodgePracticeOptions::AllowsWeapon(EDodgeProjectileType Type) const
{
	switch (Type)
	{
	case EDodgeProjectileType::Shuriken: return bShuriken;
	case EDodgeProjectileType::Kunai: return bKunai;
	case EDodgeProjectileType::Skimmer: return bSkimmer;
	case EDodgeProjectileType::Fuma: return bFuma;
	default: return false;
	}
}

int32 FDodgePracticeOptions::CountWeapons() const
{
	return (bShuriken ? 1 : 0) + (bKunai ? 1 : 0) + (bSkimmer ? 1 : 0) + (bFuma ? 1 : 0);
}

EDodgeProjectileType FDodgePracticeOptions::PickWeapon(float Roll) const
{
	// The real waves' mix, roughly: shuriken and kunai most, skimmers often, the fuma now and then.
	struct FWeight { EDodgeProjectileType Type; float Weight; };
	const FWeight Weights[] = {
		{ EDodgeProjectileType::Shuriken, 3.f }, { EDodgeProjectileType::Kunai, 3.f },
		{ EDodgeProjectileType::Skimmer, 2.5f }, { EDodgeProjectileType::Fuma, 1.5f },
	};
	float Total = 0.f;
	for (const FWeight& Entry : Weights)
	{
		Total += AllowsWeapon(Entry.Type) ? Entry.Weight : 0.f;
	}
	if (Total <= 0.f)
	{
		return EDodgeProjectileType::Shuriken; // Never happens: the setup keeps one weapon on.
	}
	float Left = FMath::Clamp(Roll, 0.f, 0.9999f) * Total;
	EDodgeProjectileType Last = EDodgeProjectileType::Shuriken;
	for (const FWeight& Entry : Weights)
	{
		if (!AllowsWeapon(Entry.Type))
		{
			continue;
		}
		Last = Entry.Type;
		if (Left < Entry.Weight)
		{
			return Entry.Type;
		}
		Left -= Entry.Weight;
	}
	return Last;
}

const TCHAR* FDodgePracticeOptions::GetRateName(int32 InRate)
{
	static const TCHAR* const Names[RateCount] = { TEXT("SLOW"), TEXT("NORMAL"), TEXT("FAST"), TEXT("FRANTIC") };
	return Names[FMath::Clamp(InRate, 0, RateCount - 1)];
}

const TCHAR* FDodgePracticeOptions::GetSpeedName(int32 InSpeed)
{
	static const TCHAR* const Names[SpeedCount] = { TEXT("100%"), TEXT("75%"), TEXT("50%") };
	return Names[FMath::Clamp(InSpeed, 0, SpeedCount - 1)];
}

const TCHAR* FDodgePracticeOptions::GetPowerModeName(int32 Mode)
{
	static const TCHAR* const Names[PowerModeCount] = { TEXT("NONE"), TEXT("DROP IN"), TEXT("ON DEMAND"), TEXT("BOTH") };
	return Names[FMath::Clamp(Mode, 0, PowerModeCount - 1)];
}

const TCHAR* FDodgePracticeOptions::GetDropRateName(int32 InRate)
{
	static const TCHAR* const Names[DropRateCount] = { TEXT("0.25X"), TEXT("0.5X"), TEXT("1X"), TEXT("2X"), TEXT("4X") };
	return Names[FMath::Clamp(InRate, 0, DropRateCount - 1)];
}

float FDodgePracticeOptions::GetDropRate() const
{
	static const float Rates[DropRateCount] = { 0.25f, 0.5f, 1.f, 2.f, 4.f };
	return Rates[FMath::Clamp(DropRate, 0, DropRateCount - 1)];
}

FVector2D FDodgePracticeOptions::GetDropInterval(const FVector2D& RealRoundInterval) const
{
	return RealRoundInterval / GetDropRate();
}

int32 FDodgePracticeOptions::GetMaxDropsAtOnce() const
{
	const float Times = GetDropRate();
	return Times >= 4.f ? 3 : (Times >= 2.f ? 2 : 1);
}

bool FDodgePracticeOptions::AllowsDrop(EDodgePower Power) const
{
	const int32 Index = static_cast<int32>(Power);
	return Index >= 0 && Index < static_cast<int32>(EDodgePower::Count) && (DropMask & (1u << Index)) != 0;
}

void FDodgePracticeOptions::SetDrop(EDodgePower Power, bool bAllowed)
{
	const int32 Index = static_cast<int32>(Power);
	if (Index >= 0 && Index < static_cast<int32>(EDodgePower::Count))
	{
		DropMask = bAllowed ? (DropMask | (1u << Index)) : (DropMask & ~(1u << Index));
	}
}

int32 FDodgePracticeOptions::CountDrops() const
{
	int32 Count = 0;
	for (int32 Index = 0; Index < static_cast<int32>(EDodgePower::Count); ++Index)
	{
		Count += AllowsDrop(static_cast<EDodgePower>(Index)) ? 1 : 0;
	}
	return Count;
}

// ---- Drills --------------------------------------------------------------------------------------

namespace DodgePractice
{
	FDodgePracticeOptions& Options()
	{
		static FDodgePracticeOptions Session;
		return Session;
	}

	namespace
	{
		using EDr = EDrill;
		// The prompts use the HUD's icon tokens (see FDodgeCanvas::Text): pad first, then the keyboard.
		const FDrillInfo Drills[] = {
			{ EDr::Jump, TEXT("MOVE & AERIALS"), TEXT("JUMP"), TEXT("{X}"), TEXT("{K:SPACE}") },
			{ EDr::FrontFlip, TEXT("MOVE & AERIALS"), TEXT("FRONT FLIP"), TEXT("{X} {X} + {LS}"), TEXT("{K:SPACE} {K:SPACE} + way") },
			{ EDr::BackFlip, TEXT("MOVE & AERIALS"), TEXT("BACKFLIP"), TEXT("{X} {X}  no stick"), TEXT("{K:SPACE} {K:SPACE}  no direction") },
			{ EDr::ButterflyTwist, TEXT("MOVE & AERIALS"), TEXT("BUTTERFLY TWIST"), TEXT("{T}  alone"), TEXT("{K:F}  alone") },
			{ EDr::FrontSomersault, TEXT("MOVE & AERIALS"), TEXT("FRONT SOMERSAULT"), TEXT("{T} + ahead"), TEXT("{K:F} + ahead") },
			{ EDr::BackSomersault, TEXT("MOVE & AERIALS"), TEXT("BACK SOMERSAULT"), TEXT("{T} + back"), TEXT("{K:F} + back") },
			{ EDr::SideSomersault, TEXT("MOVE & AERIALS"), TEXT("SIDE SOMERSAULT"), TEXT("{T} + side"), TEXT("{K:F} + side") },
			{ EDr::TwistFlip, TEXT("MOVE & AERIALS"), TEXT("TWIST FLIP"), TEXT("flick {RS} ahead"), TEXT("{K:I}{K:J}{K:K}{K:L} ahead") },
			{ EDr::StylishFlip, TEXT("MOVE & AERIALS"), TEXT("STYLISH FLIP"), TEXT("flick {RS} back"), TEXT("{K:I}{K:J}{K:K}{K:L} back") },
			{ EDr::AerialEvade, TEXT("MOVE & AERIALS"), TEXT("AERIAL EVADE"), TEXT("flick {RS} side"), TEXT("{K:I}{K:J}{K:K}{K:L} side") },
			{ EDr::Focus, TEXT("MOVE & AERIALS"), TEXT("FOCUS"), TEXT("hold {R2}"), TEXT("hold {K:SHIFT}") },
			{ EDr::Roll, TEXT("EVADE"), TEXT("DIVE ROLL"), TEXT("{O}"), TEXT("{K:Q}") },
			{ EDr::Slide, TEXT("EVADE"), TEXT("SLIDE"), TEXT("{S}"), TEXT("{K:C}") },
			{ EDr::Duck, TEXT("EVADE"), TEXT("CAPOEIRA DUCK"), TEXT("{L1}"), TEXT("{K:Z}") },
			{ EDr::Cartwheel, TEXT("EVADE"), TEXT("CARTWHEEL"), TEXT("{R1}"), TEXT("{K:E}") },
			{ EDr::Slip, TEXT("EVADE"), TEXT("SLIP"), TEXT("{L3} + side"), TEXT("{K:X} + side") },
			{ EDr::SwayBack, TEXT("EVADE"), TEXT("SWAY BACK"), TEXT("{L3} + back"), TEXT("{K:X} + back") },
			{ EDr::Taunt, TEXT("EVADE"), TEXT("TAUNT"), TEXT("{R3}"), TEXT("{K:T}") },
			{ EDr::StandSway, TEXT("STAND DODGE"), TEXT("SWAY"), TEXT("{L2} + flick side"), TEXT("{K:V} + tap side") },
			{ EDr::Moonwalk, TEXT("STAND DODGE"), TEXT("MOONWALK"), TEXT("{L2} + hold side"), TEXT("{K:V} + hold side") },
			{ EDr::MatrixLean, TEXT("STAND DODGE"), TEXT("MATRIX LEAN"), TEXT("{L2} + back"), TEXT("{K:V} + back") },
			{ EDr::BobWeave, TEXT("STAND DODGE"), TEXT("BOB AND WEAVE"), TEXT("{L2} + ahead"), TEXT("{K:V} + ahead") },
			{ EDr::TuckHop, TEXT("STAND DODGE"), TEXT("TUCK HOP"), TEXT("{L2} + {X}"), TEXT("{K:V} + {K:SPACE}") },
			{ EDr::ReadTheBlade, TEXT("STAND DODGE"), TEXT("READ THE BLADE"), TEXT("{L2}  blade coming"), TEXT("{K:V}  blade coming") },
			{ EDr::Hurricane, TEXT("COMBOS"), TEXT("HURRICANE KICK"), TEXT("{X}+{O}"), TEXT("{K:SPACE}+{K:Q}") },
			{ EDr::Crescent, TEXT("COMBOS"), TEXT("CRESCENT KICK"), TEXT("{X}+{S}"), TEXT("{K:SPACE}+{K:C}") },
			{ EDr::Butterfly, TEXT("COMBOS"), TEXT("BUTTERFLY KICKS"), TEXT("{O}+{S}"), TEXT("{K:Q}+{K:C}") },
			{ EDr::FlipKick, TEXT("COMBOS"), TEXT("BACKFLIP KICK"), TEXT("{T}+{O}"), TEXT("{K:F}+{K:Q}") },
			{ EDr::JumpBack, TEXT("COMBOS"), TEXT("JUMP BACK"), TEXT("{L1}+{R1}"), TEXT("{K:Z}+{K:E}") },
			{ EDr::FlipUppercut, TEXT("COMBOS"), TEXT("BACKFLIP UPPERCUT"), TEXT("{S}+{T}"), TEXT("{K:C}+{K:F}") },
			{ EDr::BicycleKick, TEXT("COMBOS"), TEXT("BICYCLE KICK"), TEXT("{X}+{T}"), TEXT("{K:SPACE}+{K:F}") },
			{ EDr::SpinBackKick, TEXT("COMBOS"), TEXT("SPINNING BACK KICK"), TEXT("{O}+{R1}"), TEXT("{K:Q}+{K:E}") },
		};
		static_assert(UE_ARRAY_COUNT(Drills) == DrillCount, "One row per drill");
	}

	const FDrillInfo& GetDrill(int32 Index)
	{
		return Drills[FMath::Clamp(Index, 0, DrillCount - 1)];
	}

	int64 DrillBit(EDrill Drill)
	{
		return int64(1) << static_cast<int32>(Drill);
	}

	int32 CountDone(int64 Mask)
	{
		return FMath::CountBits(static_cast<uint64>(Mask & AllDrillsMask));
	}

	bool RunSelfTest()
	{
		bool bAll = true;
		auto Check = [&bAll](bool bOk, const TCHAR* What)
		{
			UE_LOG(LogDodgePractice, Display, TEXT("DodgePractice: selftest %s: %s"), bOk ? TEXT("ok  ") : TEXT("FAIL"), What);
			bAll &= bOk;
		};
		bool bOrdered = true;
		for (int32 Index = 0; Index < DrillCount; ++Index)
		{
			bOrdered &= static_cast<int32>(Drills[Index].Drill) == Index && Drills[Index].Name && Drills[Index].Pad && Drills[Index].Key;
		}
		Check(bOrdered && DrillCount == 32, TEXT("32 drills, each in its saved bit"));
		Check(CountDone(AllDrillsMask) == DrillCount && CountDone(int64(-1)) == DrillCount && CountDone(0) == 0, TEXT("drill counts ignore unknown bits"));

		FDodgePracticeOptions Options;
		Check(Options.GetTimeScale() == 1.f && Options.GetNinjaCount() == 8 && Options.CountWeapons() == 4 && Options.bThrowing && !Options.bNoDamage,
			TEXT("defaults: full speed, all eight ninjas, every weapon, damage on"));
		Options.Speed = 2;
		Options.Ninjas = 0;
		Options.Rate = 3;
		Check(Options.GetTimeScale() == 0.5f && Options.GetNinjaCount() == 1 && Options.GetDifficulty() > 0.9f, TEXT("50% speed, one ninja, frantic"));
		Options.bShuriken = Options.bKunai = Options.bSkimmer = false;
		bool bOnlyFuma = true;
		for (int32 Step = 0; Step < 50; ++Step)
		{
			bOnlyFuma &= Options.PickWeapon(Step / 50.f) == EDodgeProjectileType::Fuma;
		}
		Check(bOnlyFuma && Options.CountWeapons() == 1, TEXT("only fuma on: only fuma thrown"));
		Options.bKunai = true;
		bool bBoth = true;
		bool bSawKunai = false;
		bool bSawFuma = false;
		for (int32 Step = 0; Step < 50; ++Step)
		{
			const EDodgeProjectileType Type = Options.PickWeapon(Step / 50.f);
			bBoth &= Type == EDodgeProjectileType::Fuma || Type == EDodgeProjectileType::Kunai;
			bSawKunai |= Type == EDodgeProjectileType::Kunai;
			bSawFuma |= Type == EDodgeProjectileType::Fuma;
		}
		Check(bBoth && bSawKunai && bSawFuma, TEXT("kunai and fuma on: both thrown, nothing else"));

		// Power-ups (25 Dec 2026): dropping in and on demand, the rate, which ones drop.
		FDodgePracticeOptions Drops;
		const int32 PowerCount = static_cast<int32>(EDodgePower::Count);
		Check(Drops.DropsOn() && Drops.OnDemandOn() && Drops.GetDropRate() == 1.f && Drops.CountDrops() == PowerCount
			&& Drops.GetMaxDropsAtOnce() == 1, TEXT("power-ups default: BOTH, 1x (a real round's rate), every power, one at a time"));
		const FVector2D Round(8.f, 12.f);
		Drops.DropRate = 0;
		const FVector2D Slow = Drops.GetDropInterval(Round);
		Drops.DropRate = 4;
		const FVector2D Fast = Drops.GetDropInterval(Round);
		Check(Slow.Equals(FVector2D(32.f, 48.f)) && Fast.Equals(FVector2D(2.f, 3.f)) && Drops.GetMaxDropsAtOnce() == 3,
			TEXT("drop rate: 0.25x is every 32-48 s, 4x every 2-3 s with three on the floor at most"));
		Check(FCString::Strcmp(FDodgePracticeOptions::GetDropRateName(4), TEXT("4X")) == 0
			&& FCString::Strcmp(FDodgePracticeOptions::GetPowerModeName(1), TEXT("DROP IN")) == 0, TEXT("drop names"));
		bool bModes = true;
		const bool WantDrops[] = { false, true, false, true };
		const bool WantDemand[] = { false, false, true, true };
		for (int32 Mode = 0; Mode < FDodgePracticeOptions::PowerModeCount; ++Mode)
		{
			Drops.PowerMode = Mode;
			bModes &= Drops.DropsOn() == WantDrops[Mode] && Drops.OnDemandOn() == WantDemand[Mode];
		}
		Check(bModes, TEXT("power-up modes: NONE, DROP IN (drops only), ON DEMAND (menu only), BOTH"));
		Drops.SetDrop(EDodgePower::SuperSpeed, false);
		Drops.SetDrop(EDodgePower::Life, false);
		Check(!Drops.AllowsDrop(EDodgePower::SuperSpeed) && Drops.AllowsDrop(EDodgePower::Shield) && Drops.CountDrops() == PowerCount - 2,
			TEXT("which drop: two turned off, the rest still drop"));
		Drops.SetDrop(EDodgePower::SuperSpeed, true);
		Check(Drops.AllowsDrop(EDodgePower::SuperSpeed) && !Drops.AllowsDrop(EDodgePower::Count), TEXT("which drop: back on; Count is never a power"));
		return bAll;
	}
}

// ---- Which drill James is doing (a member of ADodgeCharacter, here to keep practice together) -------------

int64 ADodgeCharacter::GetPracticeDrillMask() const
{
	using DodgePractice::EDrill;
	using DodgePractice::DrillBit;
	if (bDead)
	{
		return 0;
	}
	const bool bFalling = GetCharacterMovement() && GetCharacterMovement()->IsFalling();
	switch (CurrentMove)
	{
	case EDodgeMove::None: return bFalling ? DrillBit(EDrill::Jump) : 0;
	case EDodgeMove::Roll: return DrillBit(EDrill::Roll);
	case EDodgeMove::Slide: return DrillBit(EDrill::Slide);
	case EDodgeMove::Flip: return DrillBit(EDrill::FrontFlip);
	case EDodgeMove::BackFlip: return DrillBit(EDrill::BackFlip);
	case EDodgeMove::Cartwheel: return DrillBit(EDrill::Cartwheel);
	case EDodgeMove::Escape: return DrillBit(EDrill::Duck);
	case EDodgeMove::Slip: return DrillBit(CurrentSlip == EDodgeSlip::Back ? EDrill::SwayBack : EDrill::Slip);
	case EDodgeMove::Corkscrew:
	{
		// The Triangle leaps and the right-stick flicks are all corkscrew moves: the clip tells which.
		const UAnimSequenceBase* Clip = MoveAnimationOverride.Get();
		if (!Clip) { return DrillBit(EDrill::ButterflyTwist); }
		// The acrobatics added on 25 Dec 2026 stand in for the move they vary, so they count for its drill.
		if (Clip == FlipAnimation || Clip == FrontFlipKickAnimation) { return DrillBit(EDrill::FrontSomersault); }
		if (Clip == BackFlipAnimation || Clip == StandBackflipAnimation) { return DrillBit(EDrill::BackSomersault); }
		if (Clip == SideFlipRightAnimation || Clip == SideFlipLeftAnimation) { return DrillBit(EDrill::SideSomersault); }
		if (Clip == TwistFlipAnimation) { return DrillBit(EDrill::TwistFlip); }
		if (Clip == AerialBackFlipAnimation) { return DrillBit(EDrill::StylishFlip); }
		if (Clip == AerialEvadeAnimation || Clip == CorkscrewEvadeAnimation) { return DrillBit(EDrill::AerialEvade); }
		return 0;
	}
	case EDodgeMove::Stand:
	{
		int64 Mask = bLastStandAuto ? DrillBit(EDrill::ReadTheBlade) : 0;
		switch (CurrentStand)
		{
		case EDodgeStand::SwayLeft: case EDodgeStand::SwayRight: Mask |= DrillBit(EDrill::StandSway); break;
		case EDodgeStand::GlideLeft: case EDodgeStand::GlideRight: Mask |= DrillBit(EDrill::Moonwalk); break;
		case EDodgeStand::LeanBack: Mask |= DrillBit(EDrill::MatrixLean); break;
		case EDodgeStand::Duck: Mask |= DrillBit(EDrill::BobWeave); break;
		case EDodgeStand::Hop: Mask |= DrillBit(EDrill::TuckHop); break;
		default: break; // The low weave is only ever the auto-pick's.
		}
		return Mask;
	}
	case EDodgeMove::Combo:
		switch (CurrentCombo)
		{
		case EDodgeCombo::Hurricane: return DrillBit(EDrill::Hurricane);
		case EDodgeCombo::Crescent: return DrillBit(EDrill::Crescent);
		case EDodgeCombo::Butterfly: return DrillBit(EDrill::Butterfly);
		case EDodgeCombo::FlipKick: return DrillBit(EDrill::FlipKick);
		case EDodgeCombo::HopBack: return DrillBit(EDrill::JumpBack);
		case EDodgeCombo::FlipUppercut: return DrillBit(EDrill::FlipUppercut);
		case EDodgeCombo::BicycleKick: return DrillBit(EDrill::BicycleKick);
		case EDodgeCombo::SpinBackKick: return DrillBit(EDrill::SpinBackKick);
		case EDodgeCombo::Taunt: return DrillBit(EDrill::Taunt);
		default: return 0;
		}
	default:
		return 0; // A stagger or a hard landing is no drill.
	}
}
