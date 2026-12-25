// The hero select page (25 Dec 2026; staged second pass the same day). PLAY opens it. The heroes stand together on a
// lit dais of their own (ADodgeHeroStage: a turntable that brings the chosen one to the front, a long lens, a shallow
// focus, the arena's throwers hidden), and the page sits in a shaded column on the left: who they are in one line, then
// three short cards (STRENGTH, WEAKNESS, KICK BACK), lives, run and the art's button, and PLAY. Triangle or Tab shows
// the long explanations over the cards. Left and right (or the chevrons, or a click on a figure) turn the dais; a click
// on the hero in front, confirm or START picks them, remembers the pick in the profile and starts the round. Back
// restores the hero the page opened with. In play, the hero art's prompt and cooldown sit under the Focus bar.

#include "DodgeHUD.h"

#include "DodgeCharacter.h"
#include "DodgeGameMode.h"
#include "DodgeHero.h"
#include "DodgeHeroStage.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "DodgePlayerController.h"
#include "DodgeUIStyle.h"

using namespace DodgeUI;

namespace
{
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
	// The (hidden) character takes the hero at once, so the round starts with them.
	if (ADodgeCharacter* Player = Cast<ADodgeCharacter>(GetOwningPawn()))
	{
		if (Player->GetHero() != Hero)
		{
			Player->ApplyHero(Hero);
		}
	}
	if (HeroStage)
	{
		HeroStage->SetSelected(HeroSelectIndex);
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
	bHeroDetails = false;
	PlayUISound(true);
	StartFromTitle();
}

void ADodgeHUD::HandleHeroSelectInput(const FDodgeMenuInput& Input)
{
	const int32 Count = DodgeHero::Count;
	if (Input.bLeft || Input.bUp || Input.bRight || Input.bDown || Input.bConfirm || Input.bAlt1)
	{
		HeroHoverIndex = -1;
	}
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
	if (Input.bAlt1)
	{
		bHeroDetails = !bHeroDetails;
		HeroChangeTime = UINow();
		PlayUISound(false);
	}
	if (Input.bConfirm || Input.bStart)
	{
		ConfirmHero();
	}
	else if (Input.bBack)
	{
		if (bHeroDetails)
		{
			bHeroDetails = false;
			PlayUISound(false);
			return;
		}
		PreviewHero(HeroSelectOpenHero);
		PlayUISound(false);
		CloseScreen();
	}
}

void ADodgeHUD::HandleHeroClick(int32 HitIndex)
{
	const int32 Count = DodgeHero::Count;
	if (HitIndex == HeroPrevHit || HitIndex == HeroNextHit)
	{
		PreviewHero((HeroSelectIndex + (HitIndex == HeroNextHit ? 1 : Count - 1)) % Count);
		PlayUISound(false);
	}
	else if (HitIndex >= 0 && HitIndex < Count && HitIndex != HeroSelectIndex)
	{
		PreviewHero(HitIndex);
		PlayUISound(false);
	}
	else if (HitIndex == HeroSelectIndex || HitIndex == HeroConfirmHit)
	{
		ConfirmHero();
	}
}

void ADodgeHUD::UpdateHeroStage()
{
	UWorld* World = GetWorld();
	const ADodgeGameMode* GameMode = World ? World->GetAuthGameMode<ADodgeGameMode>() : nullptr;
	static const bool bNoStage = FParse::Param(FCommandLine::Get(), TEXT("DodgeNoHeroStage"));
	const bool bWanted = !bNoStage && GameMode && GameMode->IsWaitingToStart() && GetScreen() == EDodgeScreen::HeroSelect;
	if (bWanted && !HeroStage)
	{
		ADodgeCharacter* Player = Cast<ADodgeCharacter>(GetOwningPawn());
		APlayerController* Controller = GetOwningPlayerController();
		if (!Player || !Controller)
		{
			return;
		}
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		HeroStage = World->SpawnActor<ADodgeHeroStage>(ADodgeHeroStage::StaticClass(), FTransform::Identity, Params);
		if (HeroStage)
		{
			// The title camera's heading, so the stage faces the way the arena was seen from.
			const float Yaw = Controller->PlayerCameraManager ? Controller->PlayerCameraManager->GetCameraRotation().Yaw : Player->GetActorRotation().Yaw;
			HeroStage->Activate(Controller, Player->GetFeetLocation(), Yaw, HeroSelectIndex);
		}
	}
	else if (!bWanted && HeroStage)
	{
		HeroStage->Deactivate();
		HeroStage->Destroy();
		HeroStage = nullptr;
		bHeroDetails = false;
		HeroHoverIndex = -1;
	}
	else if (HeroStage && HeroStage->GetSelected() != HeroSelectIndex)
	{
		HeroStage->SetSelected(HeroSelectIndex);
	}
}

FString ADodgeHUD::ShowcaseHeroMouseTest()
{
	FString Report;
	auto Find = [this](int32 Index) -> const FMouseHit*
	{
		for (const FMouseHit& Hit : MouseHits)
		{
			if (Hit.Index == Index && Hit.Part == 0)
			{
				return &Hit;
			}
		}
		return nullptr;
	};
	// Over the figure on the right: its plate lights, nothing turns. Then a click on the right chevron turns the dais.
	const int32 Right = (HeroSelectIndex + 1) % DodgeHero::Count;
	if (const FMouseHit* Hit = Find(Right))
	{
		HandleMouseMove(Hit->Box.GetCenter());
		Report += FString::Printf(TEXT("[figure %d at %.0f,%.0f: hover %d, selected %d] "), Right, Hit->Box.GetCenter().X, Hit->Box.GetCenter().Y,
			HeroHoverIndex, HeroSelectIndex);
	}
	else
	{
		Report += FString::Printf(TEXT("[figure %d: no hit] "), Right);
	}
	if (const FMouseHit* Hit = Find(HeroNextHit))
	{
		const FVector2D At = Hit->Box.GetCenter();
		HandleMouseClick(At);
		Report += FString::Printf(TEXT("[next chevron at %.0f,%.0f: selected %d, session %s] "), At.X, At.Y, HeroSelectIndex,
			DodgeHero::Get(DodgeHero::GetSession(this)).Name);
	}
	else
	{
		Report += TEXT("[next chevron: no hit] ");
	}
	Report += FString::Printf(TEXT("%d hits on screen %d"), MouseHits.Num(), static_cast<int32>(MouseHitScreen));
	return Report;
}

namespace
{
	enum class ECardGlyph : uint8 { Strength, Weakness, KickBack };

	void DrawCardGlyph(FDodgeCanvas& C, ECardGlyph Glyph, const FVector2D& Centre, float R, const FLinearColor& Color)
	{
		C.Disc(Centre, R, WithAlpha(Color, 0.14f));
		C.Arc(Centre, R, 1.5f * C.S, WithAlpha(Color, 0.55f));
		const float G = R * 0.5f;
		switch (Glyph)
		{
		case ECardGlyph::Strength:
			C.Star(Centre, G * 1.15f, Color);
			break;
		case ECardGlyph::Weakness:
			// A cracked diamond: the gift's price.
			C.DiamondOutline(Centre, G, G * 1.2f, 2.5f * C.S, Color);
			C.Line(Centre + FVector2D(-G * 0.35f, -G * 0.9f), Centre + FVector2D(G * 0.2f, G * 0.1f), 2.5f * C.S, Color);
			C.Line(Centre + FVector2D(G * 0.2f, G * 0.1f), Centre + FVector2D(-G * 0.1f, G * 0.9f), 2.5f * C.S, Color);
			break;
		case ECardGlyph::KickBack:
			// A blade going home: an arrow back the way it came.
			C.Line(Centre + FVector2D(G, 0.f), Centre + FVector2D(-G, 0.f), 3.f * C.S, Color);
			C.Line(Centre + FVector2D(-G, 0.f), Centre + FVector2D(-G * 0.3f, -G * 0.6f), 3.f * C.S, Color);
			C.Line(Centre + FVector2D(-G, 0.f), Centre + FVector2D(-G * 0.3f, G * 0.6f), 3.f * C.S, Color);
			break;
		}
	}

	/** Text no wider than Width: the size comes down until it fits (one line, always). */
	float FitPx(const FDodgeCanvas& C, const FString& Text, EFont Face, float Px, float Width, float Tracking = 0.f)
	{
		const float W = C.Measure(Text, Face, Px, Tracking).X;
		return W > Width ? Px * Width / W : Px;
	}

	void DrawChevron(FDodgeCanvas& C, const FVector2D& Centre, bool bRight, bool bHot, const FLinearColor& Color)
	{
		const float S = C.S;
		C.Disc(Centre, 30.f * S, WithAlpha(Ink, bHot ? 0.7f : 0.45f));
		C.Arc(Centre, 30.f * S, 1.5f * S, WithAlpha(bHot ? Color : Paper, bHot ? 0.9f : 0.35f));
		const float Dir = bRight ? 1.f : -1.f;
		const FVector2D Tip = Centre + FVector2D(Dir * 7.f * S, 0.f);
		const FLinearColor Ink2 = bHot ? Paper : WithAlpha(Paper, 0.8f);
		C.Line(Tip, Tip + FVector2D(-Dir * 11.f * S, -12.f * S), 3.f * S, Ink2);
		C.Line(Tip, Tip + FVector2D(-Dir * 11.f * S, 12.f * S), 3.f * S, Ink2);
	}
}

void ADodgeHUD::DrawHeroSelect(FDodgeCanvas& C, const ADodgeGameMode* GameMode, bool bGamepad)
{
	const float S = C.S;
	const double Now = UINow();
	const float Age = static_cast<float>(Now - ScreenOpenTime);
	const float Appear = EaseOutCubic(Age / 0.45f);
	const float Change = EaseOutCubic(static_cast<float>(Now - HeroChangeTime) / 0.28f);
	HeroSelectIndex = FMath::Clamp(HeroSelectIndex, 0, DodgeHero::Count - 1);
	const FDodgeHeroInfo& Info = DodgeHero::Get(DodgeHero::FromIndex(HeroSelectIndex));
	const FLinearColor HeroColor = Info.Color;
	const bool bStaged = HeroStage && HeroStage->IsActive();

	// The shade: a column on the left for the page, a little at the top and bottom; the dais stays clear.
	if (!bStaged)
	{
		DrawBackdrop(C, 0.6f, true);
	}
	C.RectH(0.f, 0.f, C.W * 0.56f, C.H, WithAlpha(Ink, 0.86f * Appear), Clear);
	C.RectH(0.f, 0.f, C.W * 0.3f, C.H, WithAlpha(Ink, 0.3f * Appear), Clear);
	C.RectV(0.f, 0.f, C.W, 150.f * S, WithAlpha(Ink, 0.45f * Appear), Clear);
	C.RectV(0.f, C.H - 170.f * S, C.W, 170.f * S, Clear, WithAlpha(Ink, 0.6f * Appear));

	const float X = 120.f * S;
	const float ColumnW = 600.f * S;
	const float In = (1.f - Appear) * -30.f * S;

	// The eyebrow.
	{
		const int32 Level = GameMode ? (TitleLevel > 0 ? TitleLevel : GameMode->GetLevelNumber()) : 1;
		C.Opacity = Appear;
		C.Diamond(FVector2D(X + 7.f * S + In, 108.f * S), 6.f * S, 6.f * S, Gold);
		const FVector2D Eye = C.Text(TEXT("CHOOSE YOUR HERO"), EFont::Heading, 18.f * S, X + 24.f * S + In, 96.f * S, Gold, EAlign::Left, 6.f * S);
		C.Text(FString::Printf(TEXT("\u00B7   LEVEL %d"), Level), EFont::Heading, 18.f * S, X + 24.f * S + Eye.X + 18.f * S + In, 96.f * S, WithAlpha(PaperDim, 0.8f),
			EAlign::Left, 6.f * S);
		C.Opacity = 1.f;
	}

	// The name, the title and the one line.
	const float Slide = (1.f - Change) * 34.f * S;
	C.Opacity = Appear * Change;
	{
		const FString Name = Info.Name;
		const float NamePx = FitPx(C, Name, EFont::Display, 132.f * S, ColumnW, 4.f * S);
		C.GlowText(Name, EFont::Display, NamePx, X - 4.f * S + Slide + In, 128.f * S, Paper, WithAlpha(HeroColor, 0.3f), 10.f * S, EAlign::Left, 4.f * S);
		C.Rect(X + In, 292.f * S, 44.f * S, 3.f * S, HeroColor);
		C.Text(Info.Title, EFont::Heading, 26.f * S, X + 60.f * S + Slide * 0.7f + In, 278.f * S, HeroColor, EAlign::Left, 8.f * S);
		const FString Line = Info.Tagline;
		C.Text(Line, EFont::Italic, FitPx(C, Line, EFont::Italic, 22.f * S, ColumnW), X + Slide * 0.4f + In, 330.f * S, WithAlpha(Paper, 0.82f));
	}

	// The three cards (or, with Triangle / Tab, the long explanations in their place).
	const float CardsY = 390.f * S;
	const float CardH = 92.f * S;
	const float CardGap = 12.f * S;
	struct FCard { ECardGlyph Glyph; const TCHAR* Label; const TCHAR* Tag; const TCHAR* Line; const TCHAR* Long; FLinearColor Color; };
	const FCard Cards[] = {
		{ ECardGlyph::Strength, TEXT("STRENGTH"), Info.StrengthTag, Info.StrengthLine, Info.Strength, Jade },
		{ ECardGlyph::Weakness, TEXT("WEAKNESS"), Info.WeaknessTag, Info.WeaknessLine, Info.Weakness, Vermilion },
		{ ECardGlyph::KickBack, TEXT("KICK BACK"), Info.KickBackTag, Info.KickBackLine, Info.KickBack, Gold },
	};
	if (!bHeroDetails)
	{
		for (int32 Index = 0; Index < 3; ++Index)
		{
			const FCard& Card = Cards[Index];
			const float CardIn = EaseOutCubic((static_cast<float>(Now - HeroChangeTime) - 0.04f * Index) / 0.3f);
			const float Y = CardsY + Index * (CardH + CardGap);
			const float CX = X + (1.f - CardIn) * 22.f * S + In;
			C.Opacity = Appear * CardIn;
			C.RectH(CX, Y, ColumnW, CardH, WithAlpha(InkWarm, 0.62f), WithAlpha(Ink, 0.18f));
			C.Rect(CX, Y, 3.f * S, CardH, Card.Color);
			DrawCardGlyph(C, Card.Glyph, FVector2D(CX + 46.f * S, Y + CardH * 0.5f), 24.f * S, Card.Color);
			const float TX = CX + 88.f * S;
			const float TW = ColumnW - 104.f * S;
			const FVector2D LabelSize = C.Text(Card.Label, EFont::Heading, 14.f * S, TX, Y + 13.f * S, WithAlpha(Card.Color, 0.95f), EAlign::Left, 5.f * S);
			const FString Tag = Card.Tag;
			C.Text(Tag, EFont::Heading, FitPx(C, Tag, EFont::Heading, 25.f * S, TW - LabelSize.X - 20.f * S, 2.f * S), TX + LabelSize.X + 16.f * S,
				Y + 6.f * S, Paper, EAlign::Left, 2.f * S);
			const FString Line = Card.Line;
			C.Text(Line, EFont::Medium, FitPx(C, Line, EFont::Medium, 19.f * S, TW), TX, Y + 50.f * S, WithAlpha(PaperDim, 0.95f));
		}
	}
	else
	{
		const float PanelH = 3.f * CardH + 2.f * CardGap;
		C.Opacity = Appear * Change;
		C.RectH(X + In, CardsY, ColumnW, PanelH, WithAlpha(InkWarm, 0.82f), WithAlpha(Ink, 0.5f));
		C.Rect(X + In, CardsY, 3.f * S, PanelH, HeroColor);
		float Y = CardsY + 18.f * S;
		for (const FCard& Card : Cards)
		{
			C.Text(Card.Label, EFont::Heading, 14.f * S, X + 26.f * S + In, Y, Card.Color, EAlign::Left, 5.f * S);
			Y += 22.f * S;
			for (const FString& Line : WrapHeroText(C, Card.Long, EFont::Medium, 18.f * S, ColumnW - 52.f * S))
			{
				C.Text(Line, EFont::Medium, 18.f * S, X + 26.f * S + In, Y, Paper);
				Y += 24.f * S;
			}
			Y += 12.f * S;
		}
	}

	// The footer: lives, run, the art.
	{
		const float Y = CardsY + 3.f * (CardH + CardGap) + 14.f * S;
		C.Opacity = Appear * Change;
		C.Rect(X + In, Y, ColumnW, 1.f * S, WithAlpha(Gold, 0.28f));
		const float RowY = Y + 20.f * S;
		float FX = X + 12.f * S + In;
		for (int32 Life = 0; Life < Info.MaxLives; ++Life)
		{
			C.Heart(FVector2D(FX + Life * 26.f * S, RowY + 11.f * S), 20.f * S, Vermilion);
		}
		FX += Info.MaxLives * 26.f * S + 6.f * S;
		FX += C.Text(FString::Printf(TEXT("%d LIVES"), Info.MaxLives), EFont::Heading, 17.f * S, FX, RowY, PaperDim, EAlign::Left, 3.f * S).X;
		auto Divider = [&C, S, RowY](float At) { C.Rect(At, RowY + 2.f * S, 1.f * S, 20.f * S, WithAlpha(PaperDim, 0.35f)); };
		FX += 20.f * S;
		Divider(FX);
		FX += 20.f * S;
		FX += C.Text(FString::Printf(TEXT("RUN %d%%"), FMath::RoundToInt(Info.RunScale * 100.f)), EFont::Heading, 17.f * S, FX, RowY, PaperDim, EAlign::Left, 3.f * S).X;
		FX += 20.f * S;
		Divider(FX);
		FX += 20.f * S;
		const FString ArtKey = bGamepad ? TEXT("{R3}") : TEXT("{K:R}");
		const FString Art = Info.ArtName ? FString::Printf(TEXT("%s  %s"), *ArtKey, Info.ArtName) : FString(TEXT("NO ART"));
		C.Text(Art, EFont::Heading, 17.f * S, FX, RowY, Info.ArtName ? HeroColor : WithAlpha(PaperDim, 0.7f), EAlign::Left, 3.f * S);
	}

	// PLAY.
	{
		const float BW = 400.f * S;
		const float BH = 66.f * S;
		const float BX = X + In;
		const float BY = CardsY + 3.f * (CardH + CardGap) + 92.f * S;
		const float Pulse = 0.5f + 0.5f * FMath::Sin(static_cast<float>(Now) * 2.6f);
		const bool bHot = HeroHoverIndex == HeroConfirmHit;
		C.Opacity = Appear;
		C.Glow(FVector2D(BX + BW * 0.5f, BY + BH * 0.5f), BW * 0.7f, BH * 1.3f, WithAlpha(Vermilion, (bHot ? 0.3f : 0.14f) + 0.08f * Pulse));
		C.Slant(BX, BY, BW, BH, 16.f * S, bHot ? Mix(Vermilion, Paper, 0.12f) : Vermilion, VermilionDeep);
		C.Rect(BX + 16.f * S, BY + BH - 3.f * S, BW - 32.f * S, 3.f * S, WithAlpha(Gold, 0.6f));
		C.Text(FString::Printf(TEXT("%s   PLAY AS %s"), bGamepad ? TEXT("{X}") : TEXT("{K:ENTER}"), Info.Name), EFont::Heading, 25.f * S, BX + BW * 0.5f,
			BY + 18.f * S, Paper, EAlign::Center, 5.f * S);
		AddMouseHit(BX, BY, BW, BH, HeroConfirmHit);
		C.Text(bGamepad ? (bHeroDetails ? TEXT("{T}  HIDE DETAILS") : TEXT("{T}  DETAILS")) : (bHeroDetails ? TEXT("{K:TAB}  HIDE DETAILS") : TEXT("{K:TAB}  DETAILS")),
			EFont::Heading, 15.f * S, BX + 4.f * S, BY + BH + 18.f * S, WithAlpha(PaperDim, 0.75f), EAlign::Left, 3.f * S);
	}
	C.Opacity = 1.f;

	// The lineup: a name plate under each figure on the dais, chevrons by the one in front, three pips.
	if (bStaged)
	{
		FVector2D FrontFeet = FVector2D::ZeroVector;
		float FrontHeight = 0.f;
		for (int32 Index = 0; Index < DodgeHero::Count; ++Index)
		{
			FVector Feet, Head;
			if (!HeroStage->GetHeroSpan(Index, Feet, Head))
			{
				continue;
			}
			const FVector A = Project(Feet);
			const FVector B = Project(Head);
			if (A.Z <= 0.f || B.Z <= 0.f)
			{
				continue;
			}
			const float Height = FMath::Max(A.Y - B.Y, 10.f);
			const float Back = HeroStage->GetBackness(Index);
			const bool bFront = Index == HeroSelectIndex;
			const bool bHover = Index == HeroHoverIndex && !bFront;
			const FDodgeHeroInfo& Hero = DodgeHero::Get(DodgeHero::FromIndex(Index));
			AddMouseHit(A.X - Height * 0.22f, B.Y, Height * 0.44f, Height + 30.f * S, Index);
			if (bFront)
			{
				FrontFeet = FVector2D(A.X, A.Y);
				FrontHeight = Height;
				continue; // Its name is the page's.
			}
			const float Alpha = Appear * FMath::Lerp(0.55f, 0.9f, bHover ? 1.f : 0.f) * FMath::Clamp(Back, 0.4f, 1.f);
			C.Opacity = Alpha;
			const FVector2D Plate(A.X, A.Y + 16.f * S);
			const FVector2D Size = C.Measure(Hero.Name, EFont::Heading, 18.f * S, 4.f * S);
			C.SoftRect(Plate.X - Size.X * 0.5f - 34.f * S, Plate.Y - 4.f * S, Size.X + 52.f * S, 32.f * S, WithAlpha(Ink, 0.6f), 6.f * S);
			C.Diamond(FVector2D(Plate.X - Size.X * 0.5f - 16.f * S, Plate.Y + 12.f * S), 6.f * S, 6.f * S, Hero.Color);
			C.Text(Hero.Name, EFont::Heading, 18.f * S, Plate.X - Size.X * 0.5f, Plate.Y, bHover ? Paper : PaperDim, EAlign::Left, 4.f * S);
			if (bHover)
			{
				C.Rect(Plate.X - Size.X * 0.5f, Plate.Y + 28.f * S, Size.X, 2.f * S, Hero.Color);
			}
		}
		C.Opacity = Appear;
		if (FrontHeight > 0.f)
		{
			// The front hero's own plate: brighter, with the pips under it.
			// Clear of the feet: about 4% of the screen's height between the boots and the name.
			const FVector2D Plate(FrontFeet.X, FrontFeet.Y + 42.f * S);
			const FVector2D Size = C.Measure(Info.Name, EFont::Heading, 22.f * S, 6.f * S);
			// A dark backing, so the dais's gold rim never runs through the name.
			C.Opacity = Appear;
			C.SoftRect(Plate.X - Size.X * 0.5f - 30.f * S, Plate.Y - 8.f * S, Size.X + 60.f * S, 74.f * S, WithAlpha(Ink, 0.72f), 8.f * S);
			C.Opacity = Appear * Change;
			C.Glow(FVector2D(Plate.X, Plate.Y + 14.f * S), Size.X * 0.9f, 26.f * S, WithAlpha(HeroColor, 0.16f));
			C.Text(Info.Name, EFont::Heading, 22.f * S, Plate.X, Plate.Y, Paper, EAlign::Center, 6.f * S);
			C.Rect(Plate.X - Size.X * 0.5f, Plate.Y + 32.f * S, Size.X, 2.f * S, HeroColor);
			C.Opacity = Appear;
			for (int32 Pip = 0; Pip < DodgeHero::Count; ++Pip)
			{
				const FVector2D At(Plate.X + (Pip - 1) * 22.f * S, Plate.Y + 54.f * S);
				if (Pip == HeroSelectIndex)
				{
					C.Diamond(At, 6.f * S, 6.f * S, HeroColor);
				}
				else
				{
					C.DiamondOutline(At, 5.f * S, 5.f * S, 1.5f * S, WithAlpha(PaperDim, 0.6f));
				}
			}
			// The chevrons, either side of the front hero's name.
			const float Off = Size.X * 0.5f + 64.f * S;
			const FVector2D LeftAt(Plate.X - Off, Plate.Y + 15.f * S);
			const FVector2D RightAt(Plate.X + Off, Plate.Y + 15.f * S);
			DrawChevron(C, LeftAt, false, HeroHoverIndex == HeroPrevHit, HeroColor);
			DrawChevron(C, RightAt, true, HeroHoverIndex == HeroNextHit, HeroColor);
			AddMouseHit(LeftAt.X - 34.f * S, LeftAt.Y - 34.f * S, 68.f * S, 68.f * S, HeroPrevHit);
			AddMouseHit(RightAt.X - 34.f * S, RightAt.Y - 34.f * S, 68.f * S, 68.f * S, HeroNextHit);
		}
		C.Opacity = 1.f;
		if (HeroStage->IsStandIn(HeroSelectIndex))
		{
			C.Text(TEXT("STAND-IN: HER OWN MODEL IS ON ITS WAY"), EFont::Heading, 15.f * S, C.W - 90.f * S, 110.f * S, WithAlpha(PaperDim, 0.8f * Appear),
				EAlign::Right, 3.f * S);
		}
	}

	DrawPrompts(C, bGamepad ? TEXT("{LS} HERO     {T} DETAILS     {X} PLAY     {O} BACK")
		: TEXT("{K:A} {K:D} HERO     {K:TAB} DETAILS     {K:ENTER} PLAY     {K:ESC} BACK"));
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
