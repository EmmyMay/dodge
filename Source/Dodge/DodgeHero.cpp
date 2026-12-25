#include "DodgeHero.h"

#include "DodgeProfile.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace
{
	const FDodgeHeroInfo Heroes[] = {
		{
			TEXT("JAMES"), TEXT("THE OUTSIDER"),
			TEXT("A boxer from far away who walked into the temple trials uninvited and never learned to stand still."),
			TEXT("Flow. His chain fades slower, and a move unlike his last two builds it faster."),
			TEXT("No trick to fall back on. Footwork, nerve and nothing else."),
			TEXT("A kick: crescent, martelo, chapa, queshada. The blade goes home burning."),
			nullptr, nullptr,
			TEXT("/Game/Dodge/Player/SK_Player.SK_Player"), TEXT("/Game/Dodge/Player/RTG_Manny_To_Player.RTG_Manny_To_Player"),
			FLinearColor(1.f, 0.62f, 0.2f), 3, 1.f, TEXT("RETURN TO SENDER"),
			TEXT("A boxer from far away who walked into the temple trials uninvited."),
			TEXT("UNBROKEN FLOW"), TEXT("His chain fades slower; mixed-up moves build it faster."),
			TEXT("NO TRICKS"), TEXT("Footwork and nerve. Nothing else to fall back on."),
			TEXT("BURNING KICK"), TEXT("Four kicks that send the blade home on fire."),
		},
		{
			TEXT("KAEDE"), TEXT("THE STILL BLADE"),
			TEXT("Swore never to strike a person. She cuts only steel."),
			TEXT("Iaido. Stand still, hold the art, and let go as a blade arrives: every blade in front of her is cut."),
			TEXT("Rooted while ready, open while she resheathes. Nothing behind her, no fuma, no ice. Runs slower, flips less."),
			TEXT("A return cut: the blade she parries flies home to its thrower."),
			TEXT("IAIDO"), TEXT("HOLD  IAIDO  \u00B7  RELEASE TO CUT"),
			TEXT("/Game/Dodge/Heroes/Kaede/SK_Kaede.SK_Kaede"), TEXT("/Game/Dodge/Heroes/Kaede/RTG_Manny_To_Kaede.RTG_Manny_To_Kaede"),
			FLinearColor(0.92f, 0.16f, 0.2f), 3, 0.9f, TEXT("RETURN CUT"),
			TEXT("Swore never to strike a person. She cuts only steel."),
			TEXT("IAIDO DRAW"), TEXT("Hold still, release as blades arrive: cut them all."),
			TEXT("ROOTED BLADE"), TEXT("Can't move while ready. No fuma, ice or blades behind."),
			TEXT("RETURN CUT"), TEXT("The blade she cuts flies home to its thrower."),
		},
		{
			TEXT("TSUKI"), TEXT("THE FOX OF THE PASS"),
			TEXT("The fox spirit of the Frozen Pass shrine, come down to see what the noise is."),
			TEXT("Rewind step. She snaps back to where she stood a second ago, leaving foxfire behind."),
			TEXT("Two lives, not three. The past is not always safe: she can step back into a blade."),
			TEXT("Foxfire: the blade burns blue and hunts down the one who threw it."),
			TEXT("REWIND STEP"), TEXT("REWIND STEP"),
			TEXT("/Game/Dodge/Heroes/Tsuki/SK_Tsuki.SK_Tsuki"), TEXT("/Game/Dodge/Heroes/Tsuki/RTG_Manny_To_Tsuki.RTG_Manny_To_Tsuki"),
			FLinearColor(0.45f, 0.75f, 1.f), 2, 1.f, TEXT("FOXFIRE"),
			TEXT("The fox spirit of the Frozen Pass shrine, come down to see the noise."),
			TEXT("REWIND STEP"), TEXT("Snap back to where she stood a second ago."),
			TEXT("TWO LIVES"), TEXT("One heart fewer, and the past can hold a blade."),
			TEXT("FOXFIRE"), TEXT("The blade burns blue and hunts its thrower."),
		},
	};
	static_assert(UE_ARRAY_COUNT(Heroes) == DodgeHero::Count, "One entry per EDodgeHero");

	bool GSessionSet = false;
	EDodgeHero GSessionHero = EDodgeHero::James;
}

namespace DodgeHero
{
	const FName KatanaSocket(TEXT("KatanaHand")); // Tools/import_hero.py makes these on SK_Kaede.
	const FName SayaSocket(TEXT("SayaHip"));
	const FName KatanaHandBone(TEXT("hand_r"));
	const FName SayaHipBone(TEXT("pelvis"));

	FTransform KatanaInHand()
	{
		// First guesses, to be tuned once SM_Katana is in (its origin at the grip, the blade along +X is assumed): the grip
		// in the mannequin's right palm, the blade out past the thumb.
		return FTransform(FRotator(0.f, 0.f, 90.f), FVector(-4.f, 2.f, 0.f));
	}

	FTransform SayaAtHip()
	{
		// First guesses, as above (SM_Saya's origin at its mouth, along +X): through the obi on her left hip, the mouth
		// forward and a little up. The mannequin's pelvis is turned in its mesh (X up the spine).
		return FTransform(FRotator(-20.f, 90.f, 0.f), FVector(-2.f, -6.f, 18.f));
	}

	FTransform KatanaInSaya()
	{
		return FTransform::Identity; // The props are made to fit: the katana's origin is the saya's.
	}

	const FDodgeHeroInfo& Get(EDodgeHero Hero)
	{
		return Heroes[FMath::Clamp(static_cast<int32>(Hero), 0, Count - 1)];
	}

	EDodgeHero FromIndex(int32 Index)
	{
		return Index >= 0 && Index < Count ? static_cast<EDodgeHero>(Index) : EDodgeHero::James;
	}

	bool Parse(const FString& Text, EDodgeHero& Out)
	{
		const FString Clean = Text.TrimStartAndEnd();
		for (int32 Index = 0; Index < Count; ++Index)
		{
			if (Clean.Equals(Heroes[Index].Name, ESearchCase::IgnoreCase) || Clean == FString::FromInt(Index))
			{
				Out = static_cast<EDodgeHero>(Index);
				return true;
			}
		}
		return false;
	}

	bool GetCommandLineHero(EDodgeHero& Out)
	{
		FString Value;
		return FCommandLine::IsInitialized() && FParse::Value(FCommandLine::Get(), TEXT("DodgeHero="), Value) && Parse(Value, Out);
	}

	EDodgeHero GetSession(const UObject* WorldContext)
	{
		if (GSessionSet)
		{
			return GSessionHero;
		}
		EDodgeHero FromCommandLine;
		if (GetCommandLineHero(FromCommandLine))
		{
			GSessionHero = FromCommandLine;
			GSessionSet = true;
			return GSessionHero;
		}
		const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
		const UGameInstance* Instance = World ? World->GetGameInstance() : nullptr;
		if (const UDodgeProfileSubsystem* Profiles = Instance ? Instance->GetSubsystem<UDodgeProfileSubsystem>() : nullptr)
		{
			GSessionHero = FromIndex(Profiles->GetActiveProfile().LastHero);
			GSessionSet = true;
		}
		return GSessionHero;
	}

	void SetSession(const UObject* WorldContext, EDodgeHero Hero, bool bRemember)
	{
		GSessionHero = FromIndex(static_cast<int32>(Hero));
		GSessionSet = true;
		if (!bRemember)
		{
			return;
		}
		const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
		const UGameInstance* Instance = World ? World->GetGameInstance() : nullptr;
		if (UDodgeProfileSubsystem* Profiles = Instance ? Instance->GetSubsystem<UDodgeProfileSubsystem>() : nullptr)
		{
			Profiles->SetLastHero(static_cast<int32>(GSessionHero));
		}
	}

	void ForgetSession()
	{
		EDodgeHero FromCommandLine;
		if (!GetCommandLineHero(FromCommandLine))
		{
			GSessionSet = false;
		}
	}
}
