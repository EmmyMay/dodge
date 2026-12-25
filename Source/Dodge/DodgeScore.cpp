#include "DodgeScore.h"
#include "DodgeAutopilot.h"
#include "DodgeCharacter.h"

#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "UObject/Package.h"

DEFINE_LOG_CATEGORY_STATIC(LogDodgeScore, Log, All);

namespace
{
	/** The chain (dodges in a row) at which each multiplier starts: x1, x2, ... x8. */
	constexpr int32 ChainForMultiplier[UDodgeScoreKeeper::MaxMultiplier] = { 0, 5, 12, 20, 30, 42, 56, 75 };

	/** Game seconds without a dodge before the multiplier drops a tier: shorter the higher it is. */
	constexpr float ChainWindowAtX1 = 3.5f;
	constexpr float ChainWindowPerTier = 0.15f;

	/** Closeness: perfect dodges pay double, close calls half as much again. */
	constexpr float PerfectFactor = 2.f;
	constexpr float CloseFactor = 1.5f;

	/** Two, three, four or more weapons dodged in one breath (base points, times the multiplier). */
	constexpr int32 DoubleDodgePoints = 150;
	constexpr int32 TripleDodgePoints = 375;
	constexpr int32 BladeStormPoints = 750;

	/** Flat bonuses: not multiplied. */
	constexpr int32 WaveClearPointsPerWave = 500;   // Wave 1: 500; wave 2: 1,000; wave 3: 1,500.
	constexpr int32 UntouchablePointsPerWave = 750; // A wave without a hit: 750, 1,500, 2,250.
	constexpr int32 LevelClearPoints = 2500;
	constexpr int32 FlawlessPoints = 5000;         // The whole level without a hit.
	constexpr int32 TimeBonusPerSecond = 25;
	constexpr int32 ChainBonusPerLink = 50;        // Times the round's best chain.

	/** Score needed for each grade. S also needs the level cleared with every life; A and B need it cleared. */
	constexpr int32 GradeS = 75000;
	constexpr int32 GradeA = 50000;
	constexpr int32 GradeB = 30000;
	constexpr int32 GradeC = 10000;

	const TCHAR* KindName(EDodgeScoreEventKind Kind)
	{
		switch (Kind)
		{
		case EDodgeScoreEventKind::Dodge:       return TEXT("Dodge");
		case EDodgeScoreEventKind::MultiDodge:  return TEXT("MultiDodge");
		case EDodgeScoreEventKind::KickBack:    return TEXT("KickBack");
		case EDodgeScoreEventKind::Multiplier:  return TEXT("Multiplier");
		case EDodgeScoreEventKind::ChainBroken: return TEXT("ChainBroken");
		case EDodgeScoreEventKind::PowerUp:     return TEXT("PowerUp");
		case EDodgeScoreEventKind::Move:        return TEXT("Move");
		case EDodgeScoreEventKind::WaveClear:   return TEXT("WaveClear");
		case EDodgeScoreEventKind::RoundBonus:  return TEXT("RoundBonus");
		case EDodgeScoreEventKind::StandStyle:  return TEXT("StandStyle");
		case EDodgeScoreEventKind::IceStyle:    return TEXT("IceStyle");
		default:                                return TEXT("Info");
		}
	}

	const FLinearColor Gold(1.f, 0.8f, 0.25f);
	const FLinearColor Legendary(1.f, 0.45f, 0.2f);
	const FLinearColor Cyan(0.45f, 0.9f, 1.f);
	const FLinearColor Pale(0.85f, 0.87f, 0.92f);
	const FLinearColor Red(1.f, 0.3f, 0.25f);
	/** The standing dodges' style bonus: jade, unlike anything else in the feed. */
	const FLinearColor Jade(0.35f, 1.f, 0.72f);
	/** The Ice Skates' callouts: glacier blue, the power's own colour. */
	const FLinearColor Glacier(0.55f, 0.85f, 1.f);
	/** Super Speed's TOO FAST: the power's own lime. */
	const FLinearColor SpeedLime(0.75f, 1.f, 0.3f);
}

// ---- Reading ----------------------------------------------------------------------------------

int32 UDodgeScoreKeeper::GetChainForMultiplier(int32 InMultiplier)
{
	return ChainForMultiplier[FMath::Clamp(InMultiplier, 1, MaxMultiplier) - 1];
}

float UDodgeScoreKeeper::GetMultiplierProgress() const
{
	if (Multiplier >= MaxMultiplier)
	{
		return 1.f;
	}
	const int32 From = GetChainForMultiplier(Multiplier);
	const int32 To = GetChainForMultiplier(Multiplier + 1);
	return FMath::Clamp(float(Chain - From) / float(FMath::Max(1, To - From)), 0.f, 1.f);
}

float UDodgeScoreKeeper::GetChainWindow() const
{
	const float Window = ChainWindowAtX1 - ChainWindowPerTier * (Multiplier - 1);
	return Hero == 0 ? Window * FlowWindowScale : Window; // James's flow: his chain fades slower.
}

float UDodgeScoreKeeper::GetChainTimeLeft01() const
{
	return Chain > 0 ? FMath::Clamp(ChainTimeLeft / GetChainWindow(), 0.f, 1.f) : 0.f;
}

void UDodgeScoreKeeper::GetRecentEvents(TArray<FDodgeScoreEvent>& Out, float MaxAgeSeconds) const
{
	Out.Reset();
	const double Now = DodgeAutopilot::RealSeconds(); // FPlatformTime::Seconds() unless the trailer autopilot runs.
	for (const FDodgeScoreEvent& Event : Events)
	{
		if (Now - Event.RealTime <= MaxAgeSeconds)
		{
			Out.Add(Event);
		}
	}
}

TConstArrayView<FDodgeScoreEvent> UDodgeScoreKeeper::GetRecentEventsView(float MaxAgeSeconds) const
{
	const double Now = DodgeAutopilot::RealSeconds(); // FPlatformTime::Seconds() unless the trailer autopilot runs.
	int32 First = Events.Num();
	while (First > 0 && Now - Events[First - 1].RealTime <= MaxAgeSeconds)
	{
		--First;
	}
	return TConstArrayView<FDodgeScoreEvent>(Events.GetData() + First, Events.Num() - First);
}

int32 UDodgeScoreKeeper::GetGradeScore(const TCHAR* Grade)
{
	switch (Grade ? Grade[0] : TEXT('D'))
	{
	case TEXT('S'): return GradeS;
	case TEXT('A'): return GradeA;
	case TEXT('B'): return GradeB;
	case TEXT('C'): return GradeC;
	default:        return 0;
	}
}

FString UDodgeScoreKeeper::GetGrade() const
{
	if (Stats.bFinished && !Stats.Grade.IsEmpty())
	{
		return Stats.Grade;
	}
	const bool bCleared = Stats.bCleared;
	const bool bAllLives = Stats.LivesLeft >= Stats.MaxLives;
	if (bCleared && bAllLives && Score >= GradeS)
	{
		return TEXT("S");
	}
	if (bCleared && Score >= GradeA)
	{
		return TEXT("A");
	}
	if (bCleared && Score >= GradeB)
	{
		return TEXT("B");
	}
	if (bCleared || Score >= GradeC)
	{
		return TEXT("C");
	}
	return TEXT("D");
}

FString UDodgeScoreKeeper::FormatPoints(int32 Points)
{
	// 12345 -> "12,345".
	FString Digits = FString::FromInt(FMath::Abs(Points));
	FString Out;
	for (int32 Index = 0; Index < Digits.Len(); ++Index)
	{
		if (Index > 0 && (Digits.Len() - Index) % 3 == 0)
		{
			Out.AppendChar(TEXT(','));
		}
		Out.AppendChar(Digits[Index]);
	}
	return Points < 0 ? TEXT("-") + Out : Out;
}

FString UDodgeScoreKeeper::FormatCallout(const FDodgeScoreEvent& Event)
{
	FString Text = Event.Title;
	if (!Event.Detail.IsEmpty())
	{
		Text += TEXT("  ") + Event.Detail;
	}
	if (Event.Multiplier > 1 && Event.Points > 0)
	{
		Text += FString::Printf(TEXT("  x%d"), Event.Multiplier);
	}
	if (Event.Points > 0)
	{
		Text += TEXT("   +") + FormatPoints(Event.Points);
	}
	if (Event.bGold && Event.Points > 0)
	{
		Text += TEXT("  GOLD");
	}
	return Text;
}

// ---- Feeding ----------------------------------------------------------------------------------

void UDodgeScoreKeeper::ResetRound()
{
	Score = 0;
	Chain = 0;
	Multiplier = 1;
	ChainTimeLeft = 0.f;
	HitsThisWave = 0;
	LastDodgeGameTime = -100.0;
	DodgesInBurst = 0;
	StandStreak = 0;
	RecentMoves[0].Reset();
	RecentMoves[1].Reset();
	Stats = FDodgeRoundStats();
	Stats.Hero = Hero;
	Events.Reset();
	// Serial keeps counting across rounds, so a HUD that remembers the last serial it showed never repeats one.
}

FDodgeScoreEvent& UDodgeScoreKeeper::AddEvent(EDodgeScoreEventKind Kind, const FString& Title, const FString& Detail,
	int32 Points, int32 InMultiplier, int32 Tier, bool bGold, const FVector* Location, const FLinearColor& Color)
{
	Score += Points;
	if (bGold)
	{
		Stats.GoldPoints += Points;
	}
	Stats.FinalScore = Score;

	FDodgeScoreEvent& Event = Events.AddDefaulted_GetRef();
	Event.Kind = Kind;
	Event.Title = Title;
	Event.Detail = Detail;
	Event.Points = Points;
	Event.Multiplier = InMultiplier;
	Event.Tier = Tier;
	Event.bGold = bGold;
	Event.RealTime = DodgeAutopilot::RealSeconds(); // FPlatformTime::Seconds() unless the trailer autopilot runs.
	Event.bHasLocation = Location != nullptr;
	Event.WorldLocation = Location ? *Location : FVector::ZeroVector;
	Event.ScoreAfter = Score;
	Event.Serial = ++Serial;
	Event.Color = Color;

	UE_LOG(LogDodgeScore, Display, TEXT("DodgeScore: #%d %-11s %-18s %-16s %6d pts x%d tier %d%s | score %d chain %d"),
		Event.Serial, KindName(Kind), *Title, *Detail, Points, InMultiplier, Tier, bGold ? TEXT(" GOLD") : TEXT(""),
		Score, Chain);

	// Keep the list short: the HUD only shows the last few seconds. (The new event is last, so it survives the trim.)
	if (Events.Num() > 48)
	{
		Events.RemoveAt(0, Events.Num() - 48, EAllowShrinking::No);
	}
	return Events.Last();
}

void UDodgeScoreKeeper::AdvanceChain(int32 Links, const FVector* Location)
{
	Chain += Links;
	Stats.BestChain = FMath::Max(Stats.BestChain, Chain);
	const int32 Before = Multiplier;
	while (Multiplier < MaxMultiplier && Chain >= GetChainForMultiplier(Multiplier + 1))
	{
		++Multiplier;
	}
	ChainTimeLeft = GetChainWindow();
	if (Multiplier > Before)
	{
		Stats.MaxMultiplier = FMath::Max(Stats.MaxMultiplier, Multiplier);
		const bool bMax = Multiplier == MaxMultiplier;
		AddEvent(EDodgeScoreEventKind::Multiplier,
			bMax ? FString(TEXT("MAX MULTIPLIER")) : FString::Printf(TEXT("MULTIPLIER x%d"), Multiplier),
			FString::Printf(TEXT("%d CHAIN"), Chain), 0, Multiplier, Multiplier >= 6 ? 2 : (Multiplier >= 3 ? 1 : 0), false,
			Location, bMax ? Legendary : Gold);
	}
}

void UDodgeScoreKeeper::Tick(float DeltaSeconds, bool bChainTimerRuns)
{
	if (!bChainTimerRuns || Chain <= 0 || Stats.bFinished)
	{
		return;
	}
	ChainTimeLeft -= DeltaSeconds;
	if (ChainTimeLeft > 0.f)
	{
		return;
	}
	// Gone quiet: the multiplier fades a tier at a time, not all at once.
	if (Multiplier > 1)
	{
		--Multiplier;
		Chain = GetChainForMultiplier(Multiplier);
		ChainTimeLeft = 0.5f * GetChainWindow();
		AddEvent(EDodgeScoreEventKind::Multiplier, FString::Printf(TEXT("MULTIPLIER x%d"), Multiplier),
			TEXT("CHAIN FADING"), 0, Multiplier, 0, false, nullptr, Pale);
		if (Multiplier == 1)
		{
			Chain = 0; // The last tier ends the chain itself the next time it runs out.
			ChainTimeLeft = 0.f;
		}
	}
	else
	{
		Chain = 0;
		ChainTimeLeft = 0.f;
		StandStreak = 0;
	}
}

void UDodgeScoreKeeper::RegisterDodge(const FDodgeInfo& Info)
{
	if (Stats.bFinished)
	{
		return;
	}
	if (Info.Kind == EDodgeKind::Outrun)
	{
		// Super Speed: the blade went through an afterimage. A dodge (it counts, it keeps the chain), but a modest one:
		// flat points, one link, no closeness, no burst or skate bonus, and it ends a standing streak like any other.
		++Stats.Dodges;
		++Stats.SpeedDodges;
		StandStreak = 0;
		AdvanceChain(1, Info.bHasLocation ? &Info.Location : nullptr);
		const int32 Points = OutrunPoints * Multiplier * (Info.bGold ? 2 : 1);
		AddEvent(EDodgeScoreEventKind::Dodge, TEXT("TOO FAST"), Info.MoveName.IsEmpty() ? FString(TEXT("AFTERIMAGE")) : Info.MoveName,
			Points, Multiplier, 0, Info.bGold, Info.bHasLocation ? &Info.Location : nullptr, SpeedLime);
		return;
	}
	const bool bPerfect = Info.Gap >= 0.f && Info.Gap < PerfectGap;
	const bool bClose = !bPerfect && Info.Gap >= 0.f && Info.Gap < CloseGap;
	const bool bComboLike = Info.Kind == EDodgeKind::ComboMove || Info.Kind == EDodgeKind::Showboat;
	const bool bStand = Info.Kind == EDodgeKind::Stand;
	const bool bAcro = Info.Kind == EDodgeKind::Acrobatic || bComboLike || bStand;

	++Stats.Dodges;
	if (Info.Kind != EDodgeKind::Sidestep)
	{
		++Stats.AcrobaticDodges;
	}
	Stats.PerfectDodges += bPerfect ? 1 : 0;
	Stats.CloseDodges += bClose ? 1 : 0;
	if (bComboLike)
	{
		++(Info.Kind == EDodgeKind::Showboat ? Stats.Showboats : Stats.ComboMoveDodges);
		if (Info.ComboIndex >= 0 && Info.ComboIndex < 31)
		{
			Stats.ComboMovesUsedMask |= 1 << Info.ComboIndex;
		}
	}

	// James's flow: a dodge in a move unlike his last two links one more (a sidestep never does).
	const FString MoveKey = Info.MoveName.IsEmpty() ? FString(TEXT("DODGE")) : Info.MoveName;
	const bool bFlow = Hero == 0 && Info.Kind != EDodgeKind::Sidestep && !RecentMoves[0].IsEmpty() && !RecentMoves[1].IsEmpty()
		&& MoveKey != RecentMoves[0] && MoveKey != RecentMoves[1];
	if (Info.Kind != EDodgeKind::Sidestep)
	{
		RecentMoves[1] = RecentMoves[0];
		RecentMoves[0] = MoveKey;
	}
	Stats.FlowLinks += bFlow ? 1 : 0;
	Stats.FoxSteps += Info.bFoxStep ? 1 : 0;
	AdvanceChain((bPerfect ? 2 : 1) + (bFlow ? FlowExtraLinks : 0), Info.bHasLocation ? &Info.Location : nullptr);

	int32 Base = SidestepPoints;
	switch (Info.Kind)
	{
	case EDodgeKind::Ground:    Base = GroundPoints; break;
	case EDodgeKind::Air:       Base = AirPoints; break;
	case EDodgeKind::Acrobatic: Base = AcrobaticPoints; break;
	case EDodgeKind::ComboMove: Base = ComboPoints; break;
	case EDodgeKind::Showboat:  Base = ShowboatPoints; break;
	case EDodgeKind::Stand:     Base = StandPoints; break;
	default: break;
	}
	const float Closeness = bPerfect ? PerfectFactor : (bClose ? CloseFactor : 1.f);
	const int32 Points = FMath::RoundToInt(Base * Closeness) * Multiplier * (Info.bGold ? 2 : 1);

	// The callout: closeness first, then the move.
	const bool bSidestep = Info.Kind == EDodgeKind::Sidestep;
	const FString Move = Info.MoveName.IsEmpty() ? FString(TEXT("DODGE")) : Info.MoveName;
	FString Title;
	FString Detail;
	int32 Tier = bComboLike ? 1 : 0;
	FLinearColor Color = bAcro ? Gold : Pale;
	if (bPerfect)
	{
		Title = TEXT("PERFECT DODGE");
		Detail = Move;
		Tier = bAcro ? 2 : 1;
		Color = bAcro ? Legendary : Gold;
	}
	else if (bClose)
	{
		Title = bSidestep ? FString(TEXT("CLOSE CALL")) : Move;
		Detail = bSidestep ? FString() : FString(TEXT("CLOSE CALL"));
		Tier = bAcro ? 1 : Tier;
	}
	else
	{
		Title = bSidestep ? FString(TEXT("NEAR MISS")) : Move;
	}
	if (bFlow)
	{
		Detail = Detail.IsEmpty() ? FString(TEXT("FLOW")) : Detail + TEXT("  ·  FLOW");
	}
	if (Info.Kind == EDodgeKind::ComboMove)
	{
		Color = Cyan;
	}
	else if (Info.Kind == EDodgeKind::Showboat)
	{
		Color = Gold;
	}
	AddEvent(EDodgeScoreEventKind::Dodge, Title, Detail, Points, Multiplier, Tier, Info.bGold,
		Info.bHasLocation ? &Info.Location : nullptr, Color);

	// A standing dodge by a hair, the feet all but still: the style bonus, growing with a streak of them.
	const bool bStandStill = bStand && Info.Gap >= 0.f && Info.Gap < CloseGap
		&& Info.StandTravel <= (Info.bStandGlide ? StandGlideTravel : StandStillTravel);
	StandStreak = bStandStill ? StandStreak + 1 : 0;
	if (bStand)
	{
		++Stats.StandDodges;
	}
	if (bStandStill)
	{
		++Stats.StandBonuses;
		Stats.BestStandStreak = FMath::Max(Stats.BestStandStreak, StandStreak);
		const float Closer = 1.f - FMath::Clamp(Info.Gap / CloseGap, 0.f, 1.f);
		const float Streak = FMath::Min(1.f + StandStreakStep * (StandStreak - 1), StandStreakMax);
		const int32 Bonus = FMath::RoundToInt((StandBonusPoints + StandBonusClosePoints * Closer) * Streak) * Multiplier * (Info.bGold ? 2 : 1);
		AddEvent(EDodgeScoreEventKind::StandStyle, Info.bStandGlide ? TEXT("SHIMMER") : TEXT("UNTOUCHED"),
			StandStreak > 1 ? FString::Printf(TEXT("STILL x%d"), StandStreak) : Move, Bonus, Multiplier,
			bPerfect || StandStreak >= 3 ? 2 : 1, Info.bGold, Info.bHasLocation ? &Info.Location : nullptr, Jade);
	}

	// On the Ice Skates: ON ICE on top of any dodge, CARVE for one carved along the ice in a ground move or the glide.
	if (Info.bSkating)
	{
		const bool bCarve = Info.Kind == EDodgeKind::Ground || (bStand && Info.bStandGlide);
		++Stats.SkateDodges;
		Stats.SkateCarves += bCarve ? 1 : 0;
		const int32 Bonus = FMath::RoundToInt((bCarve ? SkateCarvePoints : SkatePoints) * Closeness) * Multiplier * (Info.bGold ? 2 : 1);
		AddEvent(EDodgeScoreEventKind::IceStyle, bCarve ? TEXT("CARVE") : TEXT("ON ICE"), Move, Bonus, Multiplier,
			bPerfect ? 2 : (bCarve ? 1 : 0), Info.bGold, Info.bHasLocation ? &Info.Location : nullptr, Glacier);
	}

	// Several weapons in one breath (one volley passing together): a bonus on top.
	UWorld* World = GetWorld();
	const double Now = Info.GameTime >= 0.0 ? Info.GameTime : (World ? World->GetTimeSeconds() : FPlatformTime::Seconds());
	DodgesInBurst = Now - LastDodgeGameTime <= MultiDodgeSeconds ? DodgesInBurst + 1 : 1;
	LastDodgeGameTime = Now;
	Stats.BestMultiDodge = FMath::Max(Stats.BestMultiDodge, DodgesInBurst);
	if (DodgesInBurst >= 2)
	{
		const int32 BurstBase = DodgesInBurst == 2 ? DoubleDodgePoints : (DodgesInBurst == 3 ? TripleDodgePoints : BladeStormPoints);
		const TCHAR* BurstTitle = DodgesInBurst == 2 ? TEXT("DOUBLE DODGE") : (DodgesInBurst == 3 ? TEXT("TRIPLE DODGE") : TEXT("BLADE STORM"));
		AddEvent(EDodgeScoreEventKind::MultiDodge, BurstTitle, FString::Printf(TEXT("%d AT ONCE"), DodgesInBurst),
			BurstBase * Multiplier * (Info.bGold ? 2 : 1), Multiplier, DodgesInBurst >= 3 ? 2 : 1, Info.bGold,
			Info.bHasLocation ? &Info.Location : nullptr, DodgesInBurst >= 3 ? Legendary : Gold);
	}
}

void UDodgeScoreKeeper::RegisterReturnToSender(const FVector& At, int32 BasePoints, bool bGold, const TCHAR* Title)
{
	if (Stats.bFinished)
	{
		return;
	}
	++Stats.KickBacks;
	AdvanceChain(2, &At);
	const FLinearColor Color = Hero == 1 ? FLinearColor(0.8f, 0.86f, 1.f) : Hero == 2 ? FLinearColor(0.45f, 0.75f, 1.f)
		: FLinearColor(1.f, 0.55f, 0.15f);
	AddEvent(EDodgeScoreEventKind::KickBack, Title ? Title : TEXT("RETURN TO SENDER"), TEXT("NINJA DOWN"),
		BasePoints * Multiplier * (bGold ? 2 : 1), Multiplier, 2, bGold, &At, Color);
}

void UDodgeScoreKeeper::RegisterSteelCut(const FVector& At, int32 Blades, bool bPerfect, bool bGold)
{
	if (Stats.bFinished || Blades <= 0)
	{
		return;
	}
	// Every blade is a dodge (the chain, the dodge count and the badges see it as one); the perfect draw is perfect.
	Stats.Dodges += Blades;
	Stats.AcrobaticDodges += Blades;
	Stats.PerfectDodges += bPerfect ? Blades : 0;
	Stats.SteelCuts += Blades;
	Stats.PerfectDraws += bPerfect ? 1 : 0;
	StandStreak = 0;
	RecentMoves[1] = RecentMoves[0];
	RecentMoves[0] = TEXT("STEEL CUT");
	AdvanceChain(Blades * (bPerfect ? 2 : 1), &At);
	const int32 Points = SteelCutPoints * Blades * (bPerfect ? 2 : 1) * Multiplier * (bGold ? 2 : 1);
	const FString Detail = Blades == 1 ? FString(TEXT("ONE BLADE")) : FString::Printf(TEXT("%d BLADES"), Blades);
	AddEvent(EDodgeScoreEventKind::Dodge, bPerfect ? TEXT("PERFECT DRAW") : TEXT("STEEL CUT"), Detail, Points, Multiplier,
		bPerfect ? 2 : (Blades > 1 ? 1 : 0), bGold, &At, bPerfect ? Legendary : FLinearColor(0.82f, 0.88f, 1.f));
}

void UDodgeScoreKeeper::RegisterDecoy(const FVector& At, bool bGold)
{
	if (Stats.bFinished)
	{
		return;
	}
	++Stats.Decoys;
	const bool bFirst = Stats.Decoys == 1;
	AddEvent(EDodgeScoreEventKind::KickBack, TEXT("DECOY"), bFirst ? TEXT("THE SHADOW TOOK IT") : TEXT(""),
		DecoyPoints * (bGold ? 2 : 1), 1, bFirst ? 1 : 0, bGold, &At, FLinearColor(0.72f, 0.6f, 1.f));
}

void UDodgeScoreKeeper::RegisterThunderClap(const FVector& At, int32 Shattered, bool bGold)
{
	if (Stats.bFinished)
	{
		return;
	}
	Stats.ThunderShattered += FMath::Max(Shattered, 0);
	if (Shattered > 0)
	{
		AdvanceChain(1, &At);
	}
	const FString Detail = Shattered == 1 ? FString(TEXT("1 SHATTERED")) : FString::Printf(TEXT("%d SHATTERED"), FMath::Max(Shattered, 0));
	AddEvent(EDodgeScoreEventKind::KickBack, TEXT("THUNDER CLAP"), Detail,
		ThunderPointsPerWeapon * FMath::Max(Shattered, 0) * Multiplier * (bGold ? 2 : 1), Multiplier, Shattered >= 3 ? 2 : 1, bGold, &At,
		FLinearColor(0.62f, 0.72f, 1.f));
}

void UDodgeScoreKeeper::RegisterHit(const FVector& At, bool bHasLocation)
{
	if (Stats.bFinished)
	{
		return;
	}
	++Stats.HitsTaken;
	++HitsThisWave;
	if (Chain >= 3 || Multiplier > 1)
	{
		AddEvent(EDodgeScoreEventKind::ChainBroken, TEXT("CHAIN BROKEN"),
			Multiplier > 1 ? FString::Printf(TEXT("x%d LOST"), Multiplier) : FString::Printf(TEXT("%d CHAIN LOST"), Chain),
			0, 1, 0, false, bHasLocation ? &At : nullptr, Red);
	}
	Chain = 0;
	Multiplier = 1;
	ChainTimeLeft = 0.f;
	DodgesInBurst = 0;
	StandStreak = 0;
}

void UDodgeScoreKeeper::RegisterPowerUp(const FString& Name, const FString& Description, int32 BonusPoints, bool bGold,
	const FLinearColor& Color)
{
	if (Stats.bFinished)
	{
		return;
	}
	++Stats.PowerUpsCollected;
	AddEvent(EDodgeScoreEventKind::PowerUp, Name, Description, BonusPoints * (bGold ? 2 : 1), 1, 1, bGold && BonusPoints > 0,
		nullptr, Color);
}

void UDodgeScoreKeeper::RegisterMove(const FString& Name)
{
	if (!Stats.bFinished)
	{
		AddEvent(EDodgeScoreEventKind::Move, Name, FString(), 0, Multiplier, 0, false, nullptr, Cyan);
	}
}

void UDodgeScoreKeeper::RegisterInfo(const FString& Text, const FLinearColor& Color)
{
	AddEvent(EDodgeScoreEventKind::Info, Text, FString(), 0, 1, 0, false, nullptr, Color);
}

void UDodgeScoreKeeper::RegisterWaveStart(int32 WaveIndex)
{
	HitsThisWave = 0;
}

void UDodgeScoreKeeper::RegisterWaveClear(int32 WaveIndex, bool bFinalWave)
{
	if (Stats.bFinished)
	{
		return;
	}
	++Stats.WavesCleared;
	const int32 Wave = WaveIndex + 1;
	AddEvent(EDodgeScoreEventKind::WaveClear, bFinalWave ? FString(TEXT("FINAL WAVE CLEAR")) : FString(TEXT("WAVE CLEAR")),
		FString::Printf(TEXT("WAVE %d"), Wave), WaveClearPointsPerWave * Wave, 1, 1, false, nullptr, Gold);
	if (HitsThisWave == 0)
	{
		AddEvent(EDodgeScoreEventKind::WaveClear, TEXT("UNTOUCHABLE"), FString::Printf(TEXT("NO HITS IN WAVE %d"), Wave),
			UntouchablePointsPerWave * Wave, 1, 2, false, nullptr, Legendary);
	}
	HitsThisWave = 0;
}

void UDodgeScoreKeeper::FinishRound(bool bCleared, int32 LivesLeft, int32 MaxLives, float TimeSurvived, int32 Stars,
	int32 LifeBonusPerLife, const FString& LevelName)
{
	if (Stats.bFinished)
	{
		return;
	}
	Stats.bCleared = bCleared;
	Stats.LivesLeft = bCleared ? LivesLeft : 0;
	Stats.MaxLives = MaxLives;
	Stats.Stars = bCleared ? Stars : 0;
	Stats.TimeSurvived = TimeSurvived;

	if (bCleared)
	{
		AddEvent(EDodgeScoreEventKind::RoundBonus, TEXT("LEVEL CLEAR"), LevelName, LevelClearPoints, 1, 2, false,
			nullptr, Gold);
		if (LivesLeft > 0)
		{
			AddEvent(EDodgeScoreEventKind::RoundBonus, TEXT("LIFE BONUS"),
				FString::Printf(TEXT("%d %s LEFT"), LivesLeft, LivesLeft == 1 ? TEXT("LIFE") : TEXT("LIVES")),
				LifeBonusPerLife * LivesLeft, 1, 1, false, nullptr, Gold);
		}
		if (Stats.HitsTaken == 0)
		{
			AddEvent(EDodgeScoreEventKind::RoundBonus, TEXT("FLAWLESS"), TEXT("NOT A SCRATCH"), FlawlessPoints, 1, 2, false,
				nullptr, Legendary);
		}
	}
	const int32 Seconds = FMath::FloorToInt(TimeSurvived);
	if (Seconds > 0)
	{
		AddEvent(EDodgeScoreEventKind::RoundBonus, TEXT("TIME BONUS"),
			FString::Printf(TEXT("%d:%02d SURVIVED"), Seconds / 60, Seconds % 60), TimeBonusPerSecond * Seconds, 1, 0, false,
			nullptr, Pale);
	}
	if (Stats.BestChain >= 5)
	{
		AddEvent(EDodgeScoreEventKind::RoundBonus, TEXT("CHAIN BONUS"), FString::Printf(TEXT("BEST CHAIN %d"), Stats.BestChain),
			ChainBonusPerLink * Stats.BestChain, 1, Stats.BestChain >= 25 ? 2 : 1, false, nullptr, Gold);
	}

	Stats.FinalScore = Score;
	Stats.Grade = GetGrade();
	Stats.bFinished = true;
	Chain = 0;
	ChainTimeLeft = 0.f;

	UE_LOG(LogDodgeScore, Display,
		TEXT("DodgeScore: ROUND SUMMARY %s score %d grade %s | time %.1fs, dodges %d (acrobatic %d, perfect %d, close %d, combo %d), ")
		TEXT("best chain %d, max x%d, best multi %d, kick-backs %d, hits %d, power-ups %d, waves %d, lives %d/%d, stars %d, gold pts %d, too fast %d"),
		bCleared ? TEXT("CLEARED") : TEXT("FAILED"), Stats.FinalScore, *Stats.Grade, Stats.TimeSurvived, Stats.Dodges,
		Stats.AcrobaticDodges, Stats.PerfectDodges, Stats.CloseDodges, Stats.ComboMoveDodges, Stats.BestChain, Stats.MaxMultiplier,
		Stats.BestMultiDodge, Stats.KickBacks, Stats.HitsTaken, Stats.PowerUpsCollected, Stats.WavesCleared, Stats.LivesLeft,
		Stats.MaxLives, Stats.Stars, Stats.GoldPoints, Stats.SpeedDodges);
}

void UDodgeScoreKeeper::SetRoundPlacement(bool bNewHighScore, int32 LeaderboardRank)
{
	Stats.bNewHighScore = bNewHighScore;
	Stats.LeaderboardRank = LeaderboardRank;
}

// ---- Self test (run with -DodgeProfileSelfTest) -----------------------------------------------

bool UDodgeScoreKeeper::RunSelfTest()
{
	bool bAllPassed = true;
	auto Check = [&bAllPassed](bool bOk, const FString& What)
	{
		UE_LOG(LogDodgeScore, Display, TEXT("DodgeScore: selftest %s: %s"), bOk ? TEXT("ok  ") : TEXT("FAIL"), *What);
		bAllPassed &= bOk;
	};
	UDodgeScoreKeeper* Keeper = NewObject<UDodgeScoreKeeper>(GetTransientPackage());
	Keeper->SetHero(1); // The plain rules (James's flow is tested on its own below).
	Keeper->ResetRound();
	double Clock = 100.0;
	auto Dodge = [Keeper, &Clock](EDodgeKind Kind, float Gap, bool bGold = false, double Step = 1.0)
	{
		Clock += Step;
		FDodgeInfo Info;
		Info.Kind = Kind;
		Info.MoveName = TEXT("TEST");
		Info.Gap = Gap;
		Info.bGold = bGold;
		Info.GameTime = Clock;
		const int32 Before = Keeper->GetScore();
		Keeper->RegisterDodge(Info);
		return Keeper->GetScore() - Before;
	};

	// Base points and closeness, at x1.
	Check(Dodge(EDodgeKind::Sidestep, 100.f) == SidestepPoints, TEXT("sidestep, not close: base points"));
	Check(Dodge(EDodgeKind::Ground, 50.f) == FMath::RoundToInt(GroundPoints * CloseFactor), TEXT("close call: x1.5"));
	Check(Dodge(EDodgeKind::Acrobatic, 10.f) == AcrobaticPoints * 2 && Keeper->GetChain() == 4, TEXT("perfect: x2 and 2 links"));
	Check(Keeper->GetMultiplier() == 1 && FMath::IsNearlyEqual(Keeper->GetMultiplierProgress(), 4.f / 5.f), TEXT("x1 at chain 4, 80% to x2"));
	Check(Dodge(EDodgeKind::ComboMove, 100.f) == ComboPoints * 2 && Keeper->GetMultiplier() == 2, TEXT("chain 5 reaches x2 and pays it"));
	Check(Dodge(EDodgeKind::Air, 100.f, true) == AirPoints * 2 * 2, TEXT("gold doubles"));
	{
		const int32 Showboat = Dodge(EDodgeKind::Showboat, 100.f);
		Check(Showboat == ShowboatPoints * Keeper->GetMultiplier() && Keeper->GetRoundStatsRef().Showboats == 1
			&& Keeper->GetRoundStatsRef().ComboMoveDodges == 1, TEXT("showboat: its own points, not a combo-move dodge"));
	}

	// Two in one breath.
	const int32 First = Dodge(EDodgeKind::Sidestep, 100.f);
	const int32 Second = Dodge(EDodgeKind::Sidestep, 100.f, false, 0.2);
	Check(Second == First + DoubleDodgePoints * 2 && Keeper->GetRoundStats().BestMultiDodge == 2, TEXT("double dodge bonus, multiplied"));

	// The chain fades a tier at a time when quiet, only during waves.
	for (int32 Index = 0; Index < 6; ++Index)
	{
		Dodge(EDodgeKind::Sidestep, 100.f);
	}
	const int32 Tier = Keeper->GetMultiplier();
	Keeper->Tick(10.f, false);
	Check(Keeper->GetMultiplier() == Tier, TEXT("no fading during breathers"));
	Keeper->Tick(GetChainForMultiplier(1) + 3.6f, true);
	Check(Keeper->GetMultiplier() == Tier - 1 && Keeper->GetChain() == GetChainForMultiplier(Tier - 1), TEXT("quiet: down one tier"));

	// A hit breaks it.
	Keeper->RegisterHit(FVector::ZeroVector, false);
	Check(Keeper->GetMultiplier() == 1 && Keeper->GetChain() == 0 && Keeper->GetRoundStats().HitsTaken == 1, TEXT("hit: back to x1"));

	// Kick-back, wave clear, untouchable.
	int32 Before = Keeper->GetScore();
	Keeper->RegisterReturnToSender(FVector::ZeroVector, 400, false);
	Check(Keeper->GetScore() - Before == 400 && Keeper->GetChain() == 2, TEXT("return to sender: 400, 2 links"));
	Keeper->RegisterWaveStart(1);
	Before = Keeper->GetScore();
	Keeper->RegisterWaveClear(1, false);
	Check(Keeper->GetScore() - Before == (WaveClearPointsPerWave + UntouchablePointsPerWave) * 2, TEXT("wave 2 clear with no hits"));

	// The end: bonuses, grade, then nothing more counts.
	Before = Keeper->GetScore();
	const int32 BestChain = Keeper->GetRoundStats().BestChain;
	Keeper->FinishRound(true, 2, 3, 100.4f, 2, 1250);
	const int32 Expected = LevelClearPoints + 1250 * 2 + TimeBonusPerSecond * 100 + (BestChain >= 5 ? ChainBonusPerLink * BestChain : 0);
	Check(Keeper->GetScore() - Before == Expected, FString::Printf(TEXT("end bonuses (%d, expected %d)"), Keeper->GetScore() - Before, Expected));
	Check(Keeper->GetRoundStats().bFinished && Keeper->GetGrade() == Keeper->GetRoundStats().Grade, TEXT("grade fixed at the end"));
	Before = Keeper->GetScore();
	Dodge(EDodgeKind::Acrobatic, 10.f);
	Check(Keeper->GetScore() == Before, TEXT("nothing scores after the end"));
	Check(FormatPoints(1234567) == TEXT("1,234,567") && FormatPoints(999) == TEXT("999"), TEXT("points format"));

	// Thresholds climb to x8.
	Keeper->ResetRound();
	for (int32 Index = 0; Index < GetChainForMultiplier(MaxMultiplier); ++Index)
	{
		Dodge(EDodgeKind::Sidestep, 100.f);
	}
	Check(Keeper->GetMultiplier() == MaxMultiplier && Keeper->GetMultiplierProgress() == 1.f, TEXT("x8 at the top threshold"));

	// Standing dodges: their base points, then the style bonus for a close one with the feet still, and its streak.
	Keeper->ResetRound();
	auto Stand = [Keeper, &Clock](float Gap, float Travel, bool bGlide)
	{
		Clock += 1.0;
		FDodgeInfo Info;
		Info.Kind = EDodgeKind::Stand;
		Info.MoveName = TEXT("SWAY");
		Info.Gap = Gap;
		Info.GameTime = Clock;
		Info.StandTravel = Travel;
		Info.bStandGlide = bGlide;
		const int32 Before = Keeper->GetScore();
		Keeper->RegisterDodge(Info);
		return Keeper->GetScore() - Before;
	};
	auto LastBonus = [Keeper]() -> const FDodgeScoreEvent*
	{
		const FDodgeScoreEvent* Last = Keeper->GetLastEvent();
		return Last && Last->Kind == EDodgeScoreEventKind::StandStyle ? Last : nullptr;
	};
	Check(Stand(100.f, 10.f, false) == StandPoints && !LastBonus(), TEXT("stand dodge, not close: base points, no bonus"));
	{
		const int32 Got = Stand(60.f, 30.f, false);
		const int32 Bonus = FMath::RoundToInt(StandBonusPoints + StandBonusClosePoints * (1.f - 60.f / CloseGap));
		const FDodgeScoreEvent* Event = LastBonus();
		Check(Event && Event->Title == TEXT("UNTOUCHED") && Event->Points == Bonus && Got == FMath::RoundToInt(StandPoints * CloseFactor) + Bonus,
			FString::Printf(TEXT("close stand dodge: UNTOUCHED +%d"), Bonus));
	}
	{
		Stand(60.f, 30.f, false);
		const FDodgeScoreEvent* Event = LastBonus();
		const int32 Bonus = FMath::RoundToInt((StandBonusPoints + StandBonusClosePoints * (1.f - 60.f / CloseGap)) * (1.f + StandStreakStep));
		Check(Event && Event->Detail == TEXT("STILL x2") && Event->Points == Bonus, TEXT("second in a row: STILL x2, +25%"));
	}
	{
		Stand(70.f, 120.f, true);
		const FDodgeScoreEvent* Event = LastBonus();
		Check(Event && Event->Title == TEXT("SHIMMER") && Event->Detail == TEXT("STILL x3") && Event->Tier == 2
			&& Keeper->GetRoundStatsRef().BestStandStreak == 3, TEXT("the glide: SHIMMER, the streak goes on (x3, loud)"));
	}
	Check(Stand(60.f, 150.f, false) > 0 && !LastBonus(), TEXT("feet moved too far: no bonus"));
	Stand(60.f, 30.f, false);
	Check(LastBonus() && LastBonus()->Detail == TEXT("SWAY"), TEXT("the miss ended the streak"));
	Dodge(EDodgeKind::Acrobatic, 100.f);
	Stand(60.f, 30.f, false);
	Check(LastBonus() && LastBonus()->Detail == TEXT("SWAY") && Keeper->GetRoundStatsRef().StandDodges == 7
		&& Keeper->GetRoundStatsRef().StandBonuses == 5, TEXT("another kind of dodge ends the streak; stats count"));

	// The Ice Skates: ON ICE on top of any dodge, CARVE for a ground move or the glide; nothing without them.
	Keeper->ResetRound();
	auto Skate = [Keeper, &Clock](EDodgeKind Kind, float Gap, bool bSkating, bool bGlide)
	{
		Clock += 1.0;
		FDodgeInfo Info;
		Info.Kind = Kind;
		Info.MoveName = TEXT("SLIDE");
		Info.Gap = Gap;
		Info.GameTime = Clock;
		Info.bSkating = bSkating;
		Info.bStandGlide = bGlide;
		Info.StandTravel = 500.f;
		const int32 Before = Keeper->GetScore();
		Keeper->RegisterDodge(Info);
		return Keeper->GetScore() - Before;
	};
	auto LastIce = [Keeper]() -> const FDodgeScoreEvent*
	{
		const FDodgeScoreEvent* Last = Keeper->GetLastEvent();
		return Last && Last->Kind == EDodgeScoreEventKind::IceStyle ? Last : nullptr;
	};
	// (The chain climbs as they go, so each sum is times the multiplier the dodge was scored at.)
	auto Mult = [Keeper]() { return Keeper->GetMultiplier(); };
	Check(Skate(EDodgeKind::Ground, 100.f, false, false) == GroundPoints * Mult() && !LastIce(), TEXT("skates: none without them"));
	Check(Skate(EDodgeKind::Ground, 100.f, true, false) == (GroundPoints + SkateCarvePoints) * Mult() && LastIce()
		&& LastIce()->Title == TEXT("CARVE"), TEXT("skates: a slide on them is a CARVE"));
	Check(Skate(EDodgeKind::Sidestep, 100.f, true, false) == (SidestepPoints + SkatePoints) * Mult() && LastIce()
		&& LastIce()->Title == TEXT("ON ICE"), TEXT("skates: any dodge on them is ON ICE"));
	{
		const int32 Got = Skate(EDodgeKind::Ground, 30.f, true, false);
		const int32 Want = (FMath::RoundToInt(GroundPoints * PerfectFactor) + FMath::RoundToInt(SkateCarvePoints * PerfectFactor)) * Mult();
		Check(Got == Want && LastIce() && LastIce()->Tier == 2, FString::Printf(TEXT("skates: a perfect carve +%d"), Want));
	}
	Check(Skate(EDodgeKind::Stand, 100.f, true, true) == (StandPoints + SkateCarvePoints) * Mult() && LastIce() && LastIce()->Title == TEXT("CARVE")
		&& Keeper->GetRoundStatsRef().SkateDodges == 4 && Keeper->GetRoundStatsRef().SkateCarves == 3,
		TEXT("skates: the glide carves too; stats count"));

	// Super Speed (25 Dec 2026): a blade through an afterimage is TOO FAST: a dodge, worth less than any perfect one.
	Keeper->ResetRound();
	{
		auto Outrun = [Keeper, &Clock](double Step)
		{
			Clock += Step;
			FDodgeInfo Info;
			Info.Kind = EDodgeKind::Outrun;
			Info.Gap = 0.f; // It touched: the gap must not make it "perfect".
			Info.GameTime = Clock;
			Info.bSkating = true;
			const int32 Before = Keeper->GetScore();
			Keeper->RegisterDodge(Info);
			return Keeper->GetScore() - Before;
		};
		const int32 Got = Outrun(1.0);
		const FDodgeScoreEvent* Event = Keeper->GetLastEvent();
		const FDodgeRoundStats& Now = Keeper->GetRoundStatsRef();
		Check(Got == OutrunPoints && Event && Event->Title == TEXT("TOO FAST") && Now.Dodges == 1 && Now.SpeedDodges == 1
			&& Now.PerfectDodges == 0 && Keeper->GetChain() == 1 && Now.SkateDodges == 0,
			TEXT("too fast: flat points, one link, a dodge but not a perfect one, no skate bonus"));
		Check(OutrunPoints < SidestepPoints * PerfectFactor && OutrunPoints < AcrobaticPoints, TEXT("too fast pays less than any perfect dodge"));
		const int32 Again = Outrun(0.1);
		Check(Again == OutrunPoints && Keeper->GetRoundStatsRef().BestMultiDodge <= 1, TEXT("too fast twice at once: no multi-dodge bonus"));
	}
	// Heroes (25 Dec 2026): James's flow, Kaede's steel cuts, the heroes' own return callouts.
	{
		Keeper->SetHero(0);
		Keeper->ResetRound();
		auto Named = [Keeper, &Clock](const TCHAR* Name)
		{
			Clock += 1.0;
			FDodgeInfo Info;
			Info.Kind = EDodgeKind::Acrobatic;
			Info.MoveName = Name;
			Info.Gap = 100.f;
			Info.GameTime = Clock;
			Keeper->RegisterDodge(Info);
		};
		Named(TEXT("FRONT FLIP"));
		Named(TEXT("CARTWHEEL"));
		Named(TEXT("DIVE ROLL")); // Unlike the two before: FLOW.
		const int32 ChainAfterFlow = Keeper->GetChain();
		Named(TEXT("DIVE ROLL")); // The same again: no flow.
		Check(ChainAfterFlow == 4 && Keeper->GetChain() == 5 && Keeper->GetRoundStatsRef().FlowLinks == 1, TEXT("James: a move unlike his last two links one more (FLOW)"));
		const float JamesWindow = Keeper->GetChainWindow();
		Keeper->SetHero(1);
		Check(FMath::IsNearlyEqual(JamesWindow, Keeper->GetChainWindow() * FlowWindowScale), TEXT("James: his chain window is 1.3x"));
		Keeper->ResetRound();
		Named(TEXT("FRONT FLIP"));
		Named(TEXT("CARTWHEEL"));
		Named(TEXT("DIVE ROLL"));
		Check(Keeper->GetChain() == 3 && Keeper->GetRoundStatsRef().FlowLinks == 0 && Keeper->GetRoundStatsRef().Hero == 1,
			TEXT("Kaede: no flow, the hero kept across a reset"));
		int32 Was = Keeper->GetScore();
		Keeper->RegisterSteelCut(FVector::ZeroVector, 2, false, false);
		const int32 Plain = Keeper->GetScore() - Was;
		const bool bPlainOk = Plain == SteelCutPoints * 2 * Keeper->GetMultiplier() && Keeper->GetLastEvent()->Title == TEXT("STEEL CUT")
			&& Keeper->GetChain() == 5;
		Was = Keeper->GetScore();
		const int32 MultBefore = Keeper->GetMultiplier();
		Keeper->RegisterSteelCut(FVector::ZeroVector, 1, true, false);
		const FDodgeRoundStats& Cut = Keeper->GetRoundStatsRef();
		Check(bPlainOk && Keeper->GetScore() - Was == SteelCutPoints * 2 * Keeper->GetMultiplier() && MultBefore >= 1
			&& Keeper->GetLastEvent()->Title == TEXT("PERFECT DRAW") && Cut.SteelCuts == 3 && Cut.PerfectDraws == 1
			&& Cut.PerfectDodges == 1 && Cut.Dodges == 6, TEXT("Kaede: steel cut per blade, the perfect draw doubles"));
		Was = Keeper->GetScore();
		Keeper->RegisterReturnToSender(FVector::ZeroVector, 400, false, TEXT("RETURN CUT"));
		Check(Keeper->GetLastEvent()->Title == TEXT("RETURN CUT") && Keeper->GetScore() - Was == 400 * Keeper->GetMultiplier(),
			TEXT("the hero's own return callout, the same points"));
		Keeper->SetHero(2);
		Clock += 1.0;
		FDodgeInfo Fox;
		Fox.Kind = EDodgeKind::Acrobatic;
		Fox.MoveName = TEXT("FOX STEP");
		Fox.bFoxStep = true;
		Fox.Gap = 100.f;
		Fox.GameTime = Clock;
		Keeper->RegisterDodge(Fox);
		Check(Keeper->GetRoundStatsRef().FoxSteps == 1 && Keeper->GetLastEvent()->Title == TEXT("FOX STEP"), TEXT("Tsuki: fox step counted"));
		Keeper->SetHero(0);
	}
	// ...and the rule for when a blade goes through him (ADodgeCharacter::OutrunsHit).
	Check(ADodgeCharacter::RunOutrunSelfTest(), TEXT("Super Speed: moving fast outruns a blade, standing still does not"));
	return bAllPassed;
}
