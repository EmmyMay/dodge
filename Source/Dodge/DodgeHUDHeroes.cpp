// The hero select page (25 Dec 2026): the title's PLAY opens it. Three tabs (James, Kaede, Tsuki), the chosen hero live
// in the world on the right of the screen, turning slowly (ADodgeCharacter::SetPreviewTurn), and a card on the left with
// the name, title, story, STRENGTH, WEAKNESS and KICK BACK. Left and right (or the mouse over a tab) preview a hero;
// confirm (or a click) picks them, remembers the pick in the profile and starts the round. Back restores the hero
// the page opened with. In play, the hero art's prompt and cooldown sit under the Focus bar (DrawHeroArtPrompt).

#include "DodgeHUD.h"

#include "DodgeCharacter.h"
#include "DodgeGameMode.h"
#include "DodgeHero.h"
#include "DodgePlayerController.h"
#include "DodgeUIStyle.h"

using namespace DodgeUI;

namespace
{
	constexpr float PageLeft = 150.f;

	/** Splits Text into lines no wider than Width. */
	TArray<FString> WrapHeroText(const FDodgeCanvas& C, const FString& Text, EFont Face, float Px, float Width)
	{
		TArray<FString> Words;
		Text.ParseIntoArray(Words, TEXT(" "));
		TArray<FString> Lines;
		FString Line;
		for (const FString& Word : Words)
		{
			const FString Trial = Line.IsEmpty() ? Word : Line + TEXT(" ") + Word;
			if (!Line.IsEmpty() && C.Measure(Trial, Face, Px).X > Width)
			{
				Lines.Add(Line);
				Line = Word;
			}
			else
			{
				Line = Trial;
			}
		}
		if (!Line.IsEmpty())
		{
			Lines.Add(Line);
		}
		return Lines;
	}
}

void ADodgeHUD::PreviewHero(int32 Index)
{
	HeroSelectIndex = FMath::Clamp(Index, 0, DodgeHero::Count - 1);
	HeroChangeTime = UINow();
	const EDodgeHero Hero = DodgeHero::FromIndex(HeroSelectIndex);
	DodgeHero::SetSession(this, Hero, false);
	// At once, not on the character's next tick: the page and the model change together.
	if (ADodgeCharacter* Player = Cast<ADodgeCharacter>(GetOwningPawn()))
	{
		if (Player->GetHero() != Hero)
		{
			Player->ApplyHero(Hero);
		}
	}
}

void ADodgeHUD::ConfirmHero()
{
	const EDodgeHero Hero = DodgeHero::FromIndex(HeroSelectIndex);
	DodgeHero::SetSession(this, Hero, true);
	if (ADodgeCharacter* Player = Cast<ADodgeCharacter>(GetOwningPawn()))
	{
		Player->SetPreviewTurn(false);
		if (Player->GetHero() != Hero)
		{
			Player->ApplyHero(Hero);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("Dodge hero select: %s"), DodgeHero::Get(Hero).Name);
	PlayUISound(true);
	StartFromTitle();
}

void ADodgeHUD::HandleHeroSelectInput(const FDodgeMenuInput& Input)
{
	const int32 Count = DodgeHero::Count;
	if (Input.bLeft || Input.bUp)
	{
		PreviewHero((HeroSelectIndex + Count - 1) % Count);
		PlayUISound(false);
	}
	else if (Input.bRight || Input.bDown)
	{
		PreviewHero((HeroSelectIndex + 1) % Count);
		PlayUISound(false);
	}
	if (Input.bConfirm || Input.bStart)
	{
		ConfirmHero();
	}
	else if (Input.bBack)
	{
		PreviewHero(HeroSelectOpenHero);
		PlayUISound(false);
		CloseScreen();
	}
}

FString ADodgeHUD::ShowcaseHeroMouseTest()
{
	FString Report;
	auto Hover = [this, &Report](int32 Index)
	{
		for (const FMouseHit& Hit : MouseHits)
		{
			if (Hit.Index == Index && Hit.Part == 0)
			{
				const FVector2D Pos = Hit.Box.GetCenter();
				HandleMouseMove(Pos);
				Report += FString::Printf(TEXT("[tab %d at %.0f,%.0f: highlighted %d, session %s] "), Index, Pos.X, Pos.Y, HeroSelectIndex,
					DodgeHero::Get(DodgeHero::GetSession(this)).Name);
				return;
			}
		}
		Report += FString::Printf(TEXT("[tab %d: no hit] "), Index);
	};
	Hover(2);
	Hover(1);
	Report += FString::Printf(TEXT("%d hits on screen %d"), MouseHits.Num(), static_cast<int32>(MouseHitScreen));
	return Report;
}

void ADodgeHUD::DrawHeroSelect(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad)
{
	const float S = C.S;
	const double Now = UINow();
	const float Age = static_cast<float>(Now - ScreenOpenTime);
	const float Appear = EaseOutCubic(Age / 0.35f);
	const float Change = EaseOutCubic(static_cast<float>(Now - HeroChangeTime) / 0.3f);
	HeroSelectIndex = FMath::Clamp(HeroSelectIndex, 0, DodgeHero::Count - 1);
	const FDodgeHeroInfo& Info = DodgeHero::Get(DodgeHero::FromIndex(HeroSelectIndex));
	const FLinearColor HeroColor = Info.Color;

	// Shade on the left for the card; the hero stays clear on the right.
	DrawBackdrop(C, 0.5f, true);
	C.RectH(0.f, 0.f, C.W * 0.55f, C.H, WithAlpha(Ink, 0.35f * Appear), Clear);
	// A soft pool of the hero's colour where they stand.
	C.Glow(FVector2D(C.W * 0.68f, C.H * 0.62f), 420.f * S, 360.f * S, WithAlpha(HeroColor, 0.07f * Appear));

	const int32 Level = GameMode ? (TitleLevel > 0 ? TitleLevel : GameMode->GetLevelNumber()) : 1;
	DrawHeading(C, FString::Printf(TEXT("PLAY  \u00B7  LEVEL %d"), Level), TEXT("CHOOSE YOUR HERO"), PageLeft * S, 70.f * S, Appear);

	// The tabs.
	const float TabW = 214.f * S;
	const float TabH = 64.f * S;
	const float TabGap = 14.f * S;
	const float TabY = 232.f * S;
	for (int32 Index = 0; Index < DodgeHero::Count; ++Index)
	{
		const FDodgeHeroInfo& Tab = DodgeHero::Get(DodgeHero::FromIndex(Index));
		const bool bSelected = Index == HeroSelectIndex;
		const float In = EaseOutCubic((Age - 0.05f * Index) / 0.3f);
		const float X = PageLeft * S + Index * (TabW + TabGap);
		const float Y = TabY + (1.f - In) * 24.f * S - (bSelected ? 6.f * S : 0.f);
		AddMouseHit(X, TabY - 6.f * S, TabW, TabH + 6.f * S, Index);
		C.Opacity = In;
		if (bSelected)
		{
			C.Glow(FVector2D(X + TabW * 0.5f, Y + TabH * 0.5f), TabW * 0.8f, TabH * 1.1f, WithAlpha(Tab.Color, 0.18f));
		}
		C.SoftRect(X, Y, TabW, TabH, WithAlpha(Ink, bSelected ? 0.82f : 0.55f), 10.f * S);
		C.Rect(X, Y + TabH - 3.f * S, TabW, 3.f * S, bSelected ? Tab.Color : WithAlpha(PaperDim, 0.25f));
		const FVector2D Gem(X + 34.f * S, Y + TabH * 0.5f);
		C.Diamond(Gem, 17.f * S, 17.f * S, bSelected ? Tab.Color : WithAlpha(Tab.Color, 0.45f));
		C.Text(FString(Tab.Name).Left(1), EFont::Heading, 18.f * S, Gem.X, Gem.Y - 11.f * S, Ink, EAlign::Center, 0.f, 1.f, 0.f);
		C.Text(Tab.Name, EFont::Heading, 26.f * S, X + 64.f * S, Y + 16.f * S, bSelected ? Paper : PaperDim, EAlign::Left, 4.f * S);
	}
	C.Opacity = 1.f;

	// The card: the name and title slide in on a change.
	const float CardX = PageLeft * S;
	const float CardW = 3.f * TabW + 2.f * TabGap;
	float Y = 334.f * S;
	C.Opacity = Appear * Change;
	const float Slide = (1.f - Change) * 26.f * S;
	C.Rect(CardX, Y + 8.f * S, 5.f * S, 74.f * S, HeroColor);
	C.GlowText(Info.Name, EFont::Display, 84.f * S, CardX + 24.f * S + Slide, Y - 6.f * S, Paper, WithAlpha(HeroColor, 0.35f), 6.f * S, EAlign::Left, 3.f * S);
	Y += 100.f * S;
	C.Text(Info.Title, EFont::Heading, 24.f * S, CardX + 26.f * S + Slide * 0.6f, Y, HeroColor, EAlign::Left, 6.f * S);
	Y += 44.f * S;
	for (const FString& Line : WrapHeroText(C, Info.Story, EFont::Italic, 22.f * S, CardW - 30.f * S))
	{
		C.Text(Line, EFont::Italic, 22.f * S, CardX + 26.f * S, Y, WithAlpha(Paper, 0.85f));
		Y += 30.f * S;
	}
	Y += 18.f * S;

	struct FBlock { const TCHAR* Label; const TCHAR* Text; FLinearColor Color; };
	const FBlock Blocks[] = {
		{ TEXT("STRENGTH"), Info.Strength, Jade },
		{ TEXT("WEAKNESS"), Info.Weakness, Vermilion },
		{ TEXT("KICK BACK"), Info.KickBack, Gold },
	};
	for (const FBlock& Block : Blocks)
	{
		C.Rect(CardX + 26.f * S, Y + 6.f * S, 9.f * S, 9.f * S, Block.Color);
		C.Text(Block.Label, EFont::Heading, 17.f * S, CardX + 46.f * S, Y, Block.Color, EAlign::Left, 4.f * S);
		Y += 26.f * S;
		for (const FString& Line : WrapHeroText(C, Block.Text, EFont::Medium, 21.f * S, CardW - 50.f * S))
		{
			C.Text(Line, EFont::Medium, 21.f * S, CardX + 46.f * S, Y, Paper);
			Y += 28.f * S;
		}
		Y += 12.f * S;
	}

	// Lives, run speed and the art's button.
	Y += 4.f * S;
	C.Rect(CardX + 26.f * S, Y, CardW - 26.f * S, 1.f * S, WithAlpha(Gold, 0.3f));
	Y += 16.f * S;
	for (int32 Life = 0; Life < Info.MaxLives; ++Life)
	{
		C.Heart(FVector2D(CardX + 40.f * S + Life * 30.f * S, Y + 13.f * S), 24.f * S, Vermilion);
	}
	float StatX = CardX + 40.f * S + 3 * 30.f * S + 10.f * S;
	StatX += C.Text(FString::Printf(TEXT("%d LIVES"), Info.MaxLives), EFont::Heading, 18.f * S, StatX, Y + 2.f * S, PaperDim, EAlign::Left, 3.f * S).X;
	StatX += 34.f * S;
	StatX += C.Text(FString::Printf(TEXT("RUN %d%%"), FMath::RoundToInt(Info.RunScale * 100.f)), EFont::Heading, 18.f * S, StatX, Y + 2.f * S, PaperDim,
		EAlign::Left, 3.f * S).X;
	Y += 42.f * S;
	const FString ArtKey = bGamepad ? TEXT("{R3}") : TEXT("{K:R}");
	const FString ArtLine = Info.ArtName ? FString::Printf(TEXT("%s  %s"), *ArtKey, Info.ArtPrompt)
		: FString(bGamepad ? TEXT("NO ART  \u00B7  {R3} TAUNTS") : TEXT("NO ART  \u00B7  {K:T} TAUNTS"));
	C.Text(ArtLine, EFont::Heading, 20.f * S, CardX + 26.f * S, Y, Info.ArtName ? HeroColor : PaperDim, EAlign::Left, 3.f * S);
	Y += 50.f * S;
	C.Opacity = 1.f;

	// START.
	{
		const float BW = 300.f * S;
		const float BH = 58.f * S;
		const float BX = CardX + 26.f * S;
		const float BY = FMath::Max(Y, 900.f * S);
		const float Pulse = 0.5f + 0.5f * FMath::Sin(static_cast<float>(Now) * 3.f);
		C.Opacity = Appear;
		C.Glow(FVector2D(BX + BW * 0.5f, BY + BH * 0.5f), BW * 0.75f, BH * 1.2f, WithAlpha(Vermilion, 0.16f + 0.1f * Pulse));
		C.Slant(BX, BY, BW, BH, 14.f * S, Vermilion, VermilionDeep);
		C.Text(FString::Printf(TEXT("%s  PLAY AS %s"), bGamepad ? TEXT("{X}") : TEXT("{K:ENTER}"), Info.Name), EFont::Heading, 24.f * S, BX + BW * 0.5f,
			BY + 15.f * S, Paper, EAlign::Center, 4.f * S);
		AddMouseHit(BX, BY, BW, BH, HeroConfirmHit);
		C.Opacity = 1.f;
	}

	// Her own model is not in yet: say so by the model.
	if (const ADodgeCharacter* Player = Cast<ADodgeCharacter>(GetOwningPawn()))
	{
		if (Player->IsHeroStandIn())
		{
			C.Text(TEXT("STAND-IN: HER OWN MODEL IS ON ITS WAY"), EFont::Heading, 16.f * S, C.W - 90.f * S, 160.f * S, WithAlpha(PaperDim, 0.8f * Appear),
				EAlign::Right, 3.f * S);
		}
	}

	DrawPrompts(C, bGamepad ? TEXT("{LS} HERO     {X} PLAY     {O} BACK") : TEXT("{K:A} {K:D} HERO     {K:ENTER} PLAY     {K:ESC} BACK"));
}

void ADodgeHUD::DrawHeroArtPrompt(FDodgeCanvas& C, const ADodgeCharacter* Player, float X, float Y)
{
	const float S = C.S;
	const FDodgeHeroInfo& Info = DodgeHero::Get(Player->GetHero());
	if (!Info.ArtName)
	{
		return;
	}
	const float Cool = Player->GetHeroArtCooldown01();
	const bool bReady = Cool <= 0.f;
	const bool bHeld = Player->IsIaidoReady();
	const FString Key = UsePadPrompts() ? TEXT("{R3}") : TEXT("{K:R}");
	const FString Label = bHeld ? FString(TEXT("RELEASE TO CUT")) : FString(Info.ArtName);
	const FLinearColor Color = bReady ? Info.Color : WithAlpha(PaperDim, 0.7f);
	if (bHeld)
	{
		const float Pulse = 0.5f + 0.5f * FMath::Sin(static_cast<float>(UINow()) * 10.f);
		C.Glow(FVector2D(X + 90.f * S, Y + 10.f * S), 150.f * S, 22.f * S, WithAlpha(Info.Color, 0.25f + 0.2f * Pulse));
	}
	const FVector2D Size = C.Text(Key + TEXT("  ") + Label, EFont::Heading, 16.f * S, X, Y, Color, EAlign::Left, 3.f * S);
	if (!bReady)
	{
		// The cooldown: a thin bar that fills back up.
		const float BarW = FMath::Max(Size.X, 120.f * S);
		const float BarY = Y + Size.Y + 4.f * S;
		C.RoundRect(X, BarY, BarW, 4.f * S, 2.f * S, WithAlpha(Ink, 0.6f));
		C.Rect(X, BarY + 1.f, BarW * (1.f - Cool), 4.f * S - 2.f, WithAlpha(Info.Color, 0.85f));
	}
}
