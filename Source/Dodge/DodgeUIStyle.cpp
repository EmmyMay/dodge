#include "DodgeUIStyle.h"

#include "DodgePickup.h"
#include "DodgeProjectile.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Font.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"

using namespace DodgeUI;

namespace
{
	// The colours PlayStation buttons have always had.
	const FLinearColor CrossColor(0.49f, 0.7f, 0.95f);
	const FLinearColor CircleColor(1.f, 0.42f, 0.45f);
	const FLinearColor SquareColor(0.9f, 0.55f, 0.88f);
	const FLinearColor TriangleColor(0.3f, 0.82f, 0.68f);

	/** Splits text into plain runs and {icon} tokens, in order. */
	void SplitIcons(const FString& Text, TArray<TPair<bool, FString>>& OutParts)
	{
		int32 Start = 0;
		while (Start < Text.Len())
		{
			const int32 Open = Text.Find(TEXT("{"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Start);
			const int32 Close = Open == INDEX_NONE ? INDEX_NONE : Text.Find(TEXT("}"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Open);
			if (Open == INDEX_NONE || Close == INDEX_NONE)
			{
				OutParts.Add({ false, Text.Mid(Start) });
				return;
			}
			if (Open > Start)
			{
				OutParts.Add({ false, Text.Mid(Start, Open - Start) });
			}
			OutParts.Add({ true, Text.Mid(Open + 1, Close - Open - 1) });
			Start = Close + 1;
		}
	}

	/**
	 * Canvas text items only draw when they hold a UFont, even when their FSlateFontInfo names the font to use.
	 * The engine's Roboto font asset (a runtime-cached font) is that UFont; the glyphs come from the composite font.
	 */
	const UFont* CanvasFont()
	{
		static TWeakObjectPtr<const UFont> Cache;
		if (!Cache.IsValid())
		{
			Cache = LoadObject<UFont>(nullptr, TEXT("/Engine/EngineFonts/Roboto.Roboto"));
		}
		return Cache.Get();
	}

	FVector2D Polar(const FVector2D& Centre, float Radius, float Angle)
	{
		// Angle 0 is straight up, increasing clockwise (screen Y points down).
		return Centre + FVector2D(FMath::Sin(Angle), -FMath::Cos(Angle)) * Radius;
	}
}

FSlateFontInfo DodgeUI::Font(EFont Face, float Px)
{
	static const FName Names[] = {
		TEXT("Black"), TEXT("BlackItalic"), TEXT("BoldCondensed"), TEXT("BoldCondensedItalic"), TEXT("Bold"), TEXT("Medium"),
		TEXT("Light"), TEXT("Italic"),
	};
	// Slate sizes are points at 96 dpi: 0.75 of a pixel each. Whole points keep the glyph cache small.
	const float Points = FMath::Max(5.f, FMath::RoundToFloat(Px * 0.75f));
	return FCoreStyle::GetDefaultFontStyle(Names[static_cast<int32>(Face)], Points);
}

namespace
{
	FLinearColor Deepen(const FLinearColor& Color)
	{
		return FLinearColor(FMath::Pow(Color.R, 1.8f), FMath::Pow(Color.G, 1.8f), FMath::Pow(Color.B, 1.8f), Color.A);
	}
}

FLinearColor DodgeUI::Vivid(const FLinearColor& MaterialColor)
{
	return Deepen(MaterialColor);
}

FLinearColor DodgeUI::PowerColor(EDodgePower Power)
{
	return Deepen(ADodgePickup::GetColor(Power));
}

FLinearColor DodgeUI::WeaponColor(EDodgeProjectileType Type)
{
	return Deepen(ADodgeProjectile::GetColor(Type));
}

FString DodgeUI::Thousands(int64 Value)
{
	const bool bNegative = Value < 0;
	FString Digits = FString::Printf(TEXT("%lld"), bNegative ? -Value : Value);
	FString Out;
	const int32 Len = Digits.Len();
	for (int32 Index = 0; Index < Len; ++Index)
	{
		Out.AppendChar(Digits[Index]);
		const int32 Left = Len - Index - 1;
		if (Left > 0 && Left % 3 == 0)
		{
			Out.AppendChar(TEXT(','));
		}
	}
	return bNegative ? TEXT("-") + Out : Out;
}

FDodgeCanvas::FDodgeCanvas(UCanvas* InCanvas)
	: Canvas(InCanvas)
{
	if (Canvas)
	{
		W = Canvas->ClipX;
		H = Canvas->ClipY;
		S = H / 1080.f;
	}
}

void FDodgeCanvas::Flush()
{
	if (Pending.Num() > 0 && Canvas)
	{
		FCanvasTriangleItem Item(Pending, GWhiteTexture);
		Item.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Item);
	}
	Pending.Reset();
}

// ---- Text ---------------------------------------------------------------------------------------

FVector2D FDodgeCanvas::MeasurePlain(const FString& Text, const FSlateFontInfo& FontInfo, float Tracking) const
{
	if (Text.IsEmpty())
	{
		return FVector2D(0.f, 0.f);
	}
	if (!FSlateApplication::IsInitialized())
	{
		return FVector2D(Text.Len() * FontInfo.Size * 0.8f, FontInfo.Size * 1.8f);
	}
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	FVector2D Size = Measure->Measure(Text, FontInfo);
	if (Tracking != 0.f)
	{
		Size.X += Tracking * (Text.Len() - 1);
	}
	return Size;
}

float FDodgeCanvas::LineHeight(EFont Face, float Px) const
{
	return MeasurePlain(TEXT("Ag"), Font(Face, Px), 0.f).Y;
}

FVector2D FDodgeCanvas::Measure(const FString& Text, EFont Face, float Px, float Tracking) const
{
	const FSlateFontInfo FontInfo = Font(Face, Px);
	if (!Text.Contains(TEXT("{")))
	{
		return MeasurePlain(Text, FontInfo, Tracking);
	}
	TArray<TPair<bool, FString>> Parts;
	SplitIcons(Text, Parts);
	const float Height = MeasurePlain(TEXT("Ag"), FontInfo, 0.f).Y;
	FVector2D Size(0.f, Height);
	for (const TPair<bool, FString>& Part : Parts)
	{
		Size.X += Part.Key ? IconWidth(Part.Value, Height) : MeasurePlain(Part.Value, FontInfo, Tracking).X;
	}
	return Size;
}

void FDodgeCanvas::PlainText(const FString& Text, const FSlateFontInfo& FontInfo, float X, float Y, const FLinearColor& Color,
	float Tracking, float Scale, float Shadow)
{
	if (Text.IsEmpty() || Color.A * Opacity <= 0.002f)
	{
		return;
	}
	Flush();
	FLinearColor Drawn = Color;
	Drawn.A *= Opacity;
	auto DrawRun = [&](const FString& Run, float RX, float RY)
	{
		// A soft two-step shadow under every line keeps it readable over the bright floor without a box.
		if (Shadow > 0.f)
		{
			const float Drop = FMath::Max(1.f, FontInfo.Size * 0.07f) * Scale;
			FCanvasTextItem Under(FVector2D(RX, RY + Drop * 1.6f), FText::FromString(Run), FontInfo, FLinearColor(0.f, 0.f, 0.f, 0.28f * Shadow * Drawn.A));
			Under.Font = CanvasFont();
			Under.Scale = FVector2D(Scale, Scale);
			Canvas->DrawItem(Under);
			FCanvasTextItem Near(FVector2D(RX, RY + Drop * 0.7f), FText::FromString(Run), FontInfo, FLinearColor(0.f, 0.f, 0.f, 0.45f * Shadow * Drawn.A));
			Near.Font = CanvasFont();
			Near.Scale = FVector2D(Scale, Scale);
			Canvas->DrawItem(Near);
		}
		FCanvasTextItem Item(FVector2D(RX, RY), FText::FromString(Run), FontInfo, Drawn);
		Item.Font = CanvasFont();
		Item.Scale = FVector2D(Scale, Scale);
		Canvas->DrawItem(Item);
	};
	if (Tracking == 0.f)
	{
		DrawRun(Text, X, Y);
		return;
	}
	// Tracked caps: one letter at a time, each followed by the extra space.
	for (int32 Index = 0; Index < Text.Len(); ++Index)
	{
		const FString Letter = Text.Mid(Index, 1);
		DrawRun(Letter, X, Y);
		X += (MeasurePlain(Letter, FontInfo, 0.f).X + Tracking) * Scale;
	}
}

FVector2D FDodgeCanvas::Text(const FString& Text, EFont Face, float Px, float X, float Y, const FLinearColor& Color, EAlign Align,
	float Tracking, float Scale, float Shadow)
{
	const FVector2D Size = Measure(Text, Face, Px, Tracking);
	float Left = Align == EAlign::Left ? X : Align == EAlign::Center ? X - Size.X * 0.5f : X - Size.X;
	float Top = Y;
	// Grow about the middle of the line.
	Left -= (Scale - 1.f) * Size.X * 0.5f;
	Top -= (Scale - 1.f) * Size.Y * 0.5f;

	const FSlateFontInfo FontInfo = Font(Face, Px);
	if (!Text.Contains(TEXT("{")))
	{
		PlainText(Text, FontInfo, Left, Top, Color, Tracking, Scale, Shadow);
		return Size;
	}
	TArray<TPair<bool, FString>> Parts;
	SplitIcons(Text, Parts);
	const float Height = MeasurePlain(TEXT("Ag"), FontInfo, 0.f).Y;
	for (const TPair<bool, FString>& Part : Parts)
	{
		if (Part.Key)
		{
			Icon(Part.Value, Left, Top, Height * Scale, Color.A);
			Left += IconWidth(Part.Value, Height) * Scale;
		}
		else
		{
			PlainText(Part.Value, FontInfo, Left, Top, Color, Tracking, Scale, Shadow);
			Left += MeasurePlain(Part.Value, FontInfo, Tracking).X * Scale;
		}
	}
	return Size;
}

FVector2D FDodgeCanvas::GlowText(const FString& Text, EFont Face, float Px, float X, float Y, const FLinearColor& Color,
	const FLinearColor& GlowColor, float GlowRadius, EAlign Align, float Tracking, float Scale)
{
	// Eight faint copies in a ring make a soft halo around the letters.
	for (int32 Tap = 0; Tap < 8; ++Tap)
	{
		const float Angle = Tap * PI / 4.f;
		FLinearColor Halo = GlowColor;
		Halo.A *= 0.16f;
		this->Text(Text, Face, Px, X + FMath::Cos(Angle) * GlowRadius, Y + FMath::Sin(Angle) * GlowRadius, Halo, Align, Tracking, Scale, 0.f);
	}
	return this->Text(Text, Face, Px, X, Y, Color, Align, Tracking, Scale, 1.f);
}

// ---- Shapes -------------------------------------------------------------------------------------

void FDodgeCanvas::Tri(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FLinearColor& CA, const FLinearColor& CB, const FLinearColor& CC)
{
	if (CA.A <= 0.f && CB.A <= 0.f && CC.A <= 0.f)
	{
		return;
	}
	FCanvasUVTri& T = Pending.AddDefaulted_GetRef();
	T.V0_Pos = A; T.V1_Pos = B; T.V2_Pos = C;
	T.V0_UV = T.V1_UV = T.V2_UV = FVector2D::ZeroVector;
	T.V0_Color = CA; T.V1_Color = CB; T.V2_Color = CC;
	T.V0_Color.A *= Opacity; T.V1_Color.A *= Opacity; T.V2_Color.A *= Opacity;
}

void FDodgeCanvas::Quad(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FVector2D& D,
	const FLinearColor& CA, const FLinearColor& CB, const FLinearColor& CC, const FLinearColor& CD)
{
	Tri(A, B, C, CA, CB, CC);
	Tri(A, C, D, CA, CC, CD);
}

void FDodgeCanvas::Rect(float X, float Y, float RW, float RH, const FLinearColor& Color)
{
	RectGradient(X, Y, RW, RH, Color, Color, Color, Color);
}

void FDodgeCanvas::RectGradient(float X, float Y, float RW, float RH, const FLinearColor& TL, const FLinearColor& TR, const FLinearColor& BR, const FLinearColor& BL)
{
	Quad(FVector2D(X, Y), FVector2D(X + RW, Y), FVector2D(X + RW, Y + RH), FVector2D(X, Y + RH), TL, TR, BR, BL);
}

void FDodgeCanvas::Band(float CX, float Y, float HalfWidth, float RH, const FLinearColor& Color, float SolidFraction)
{
	const float Solid = HalfWidth * SolidFraction;
	const FLinearColor None = WithAlpha(Color, 0.f);
	RectH(CX - HalfWidth, Y, HalfWidth - Solid, RH, None, Color);
	Rect(CX - Solid, Y, Solid * 2.f, RH, Color);
	RectH(CX + Solid, Y, HalfWidth - Solid, RH, Color, None);
}

void FDodgeCanvas::SoftRect(float X, float Y, float RW, float RH, const FLinearColor& Color, float Feather)
{
	const FLinearColor None = WithAlpha(Color, 0.f);
	Rect(X, Y, RW, RH, Color);
	if (Feather <= 0.f)
	{
		return;
	}
	RectV(X, Y - Feather, RW, Feather, None, Color);
	RectV(X, Y + RH, RW, Feather, Color, None);
	RectH(X - Feather, Y, Feather, RH, None, Color);
	RectH(X + RW, Y, Feather, RH, Color, None);
	// Quarter-glows in the corners.
	const FVector2D Corners[] = { FVector2D(X, Y), FVector2D(X + RW, Y), FVector2D(X + RW, Y + RH), FVector2D(X, Y + RH) };
	for (int32 Corner = 0; Corner < 4; ++Corner)
	{
		const float Start = (Corner * 0.25f - 0.25f) * 2.f * PI; // TL faces up-left, i.e. from -90 to 0 degrees.
		constexpr int32 Steps = 6;
		for (int32 Step = 0; Step < Steps; ++Step)
		{
			const float A = Start + Step * (HALF_PI / Steps);
			const float B = Start + (Step + 1) * (HALF_PI / Steps);
			Tri(Corners[Corner], Polar(Corners[Corner], Feather, A), Polar(Corners[Corner], Feather, B), Color, None, None);
		}
	}
}

void FDodgeCanvas::Glow(const FVector2D& Centre, float RX, float RY, const FLinearColor& Inner, const FLinearColor& Outer, int32 Segments)
{
	FLinearColor Rim = Outer;
	if (Outer.A <= 0.f && Outer.R == 0.f && Outer.G == 0.f && Outer.B == 0.f)
	{
		Rim = WithAlpha(Inner, 0.f);
	}
	for (int32 Index = 0; Index < Segments; ++Index)
	{
		const float A = 2.f * PI * Index / Segments;
		const float B = 2.f * PI * (Index + 1) / Segments;
		Tri(Centre, Centre + FVector2D(FMath::Sin(A) * RX, -FMath::Cos(A) * RY), Centre + FVector2D(FMath::Sin(B) * RX, -FMath::Cos(B) * RY), Inner, Rim, Rim);
	}
}

void FDodgeCanvas::Disc(const FVector2D& Centre, float Radius, const FLinearColor& Color, int32 Segments)
{
	for (int32 Index = 0; Index < Segments; ++Index)
	{
		Tri(Centre, Polar(Centre, Radius, 2.f * PI * Index / Segments), Polar(Centre, Radius, 2.f * PI * (Index + 1) / Segments), Color);
	}
	// A half-pixel feathered rim softens the polygon edge.
	Arc(Centre, Radius + 0.5f, 1.f, WithAlpha(Color, Color.A * 0.4f), 1.f, 0.f, Segments);
}

void FDodgeCanvas::Arc(const FVector2D& Centre, float Radius, float Thickness, const FLinearColor& Color, float Fraction, float StartAngle, int32 Segments)
{
	Fraction = FMath::Clamp(Fraction, 0.f, 1.f);
	if (Fraction <= 0.f)
	{
		return;
	}
	const int32 Steps = FMath::Max(2, FMath::CeilToInt(Segments * Fraction));
	const float Inner = Radius - Thickness * 0.5f;
	const float Outer = Radius + Thickness * 0.5f;
	for (int32 Step = 0; Step < Steps; ++Step)
	{
		const float A = StartAngle + 2.f * PI * Fraction * Step / Steps;
		const float B = StartAngle + 2.f * PI * Fraction * (Step + 1) / Steps;
		Quad(Polar(Centre, Inner, A), Polar(Centre, Outer, A), Polar(Centre, Outer, B), Polar(Centre, Inner, B), Color, Color, Color, Color);
	}
}

void FDodgeCanvas::RoundRect(float X, float Y, float RW, float RH, float Radius, const FLinearColor& Color)
{
	Radius = FMath::Min(Radius, FMath::Min(RW, RH) * 0.5f);
	Rect(X + Radius, Y, RW - 2.f * Radius, RH, Color);
	Rect(X, Y + Radius, Radius, RH - 2.f * Radius, Color);
	Rect(X + RW - Radius, Y + Radius, Radius, RH - 2.f * Radius, Color);
	const FVector2D Centres[] = { FVector2D(X + Radius, Y + Radius), FVector2D(X + RW - Radius, Y + Radius),
		FVector2D(X + RW - Radius, Y + RH - Radius), FVector2D(X + Radius, Y + RH - Radius) };
	for (int32 Corner = 0; Corner < 4; ++Corner)
	{
		const float Start = (Corner * 0.25f - 0.25f) * 2.f * PI;
		constexpr int32 Steps = 6;
		for (int32 Step = 0; Step < Steps; ++Step)
		{
			Tri(Centres[Corner], Polar(Centres[Corner], Radius, Start + Step * HALF_PI / Steps),
				Polar(Centres[Corner], Radius, Start + (Step + 1) * HALF_PI / Steps), Color);
		}
	}
}

void FDodgeCanvas::Slant(float X, float Y, float RW, float RH, float Skew, const FLinearColor& Left, const FLinearColor& Right)
{
	Quad(FVector2D(X + Skew, Y), FVector2D(X + RW + Skew, Y), FVector2D(X + RW, Y + RH), FVector2D(X, Y + RH), Left, Right, Right, Left);
}

void FDodgeCanvas::Diamond(const FVector2D& Centre, float RX, float RY, const FLinearColor& Color)
{
	Quad(Centre + FVector2D(0.f, -RY), Centre + FVector2D(RX, 0.f), Centre + FVector2D(0.f, RY), Centre + FVector2D(-RX, 0.f), Color, Color, Color, Color);
}

void FDodgeCanvas::DiamondOutline(const FVector2D& Centre, float RX, float RY, float Thickness, const FLinearColor& Color)
{
	const FVector2D P[] = { Centre + FVector2D(0.f, -RY), Centre + FVector2D(RX, 0.f), Centre + FVector2D(0.f, RY), Centre + FVector2D(-RX, 0.f) };
	for (int32 Index = 0; Index < 4; ++Index)
	{
		Line(P[Index], P[(Index + 1) % 4], Thickness, Color);
	}
}

void FDodgeCanvas::Arrow(float X, float Y, float Width, float Thickness, const FLinearColor& Color)
{
	const float Head = FMath::Min(Width * 0.45f, Thickness * 3.6f);
	const FVector2D Tip(X + Width, Y);
	Line(FVector2D(X, Y), Tip - FVector2D(Thickness * 0.6f, 0.f), Thickness, Color);
	Tri(Tip, Tip + FVector2D(-Head, -Head * 0.75f), Tip + FVector2D(-Head, Head * 0.75f), Color);
}

void FDodgeCanvas::Line(const FVector2D& A, const FVector2D& B, float Thickness, const FLinearColor& Color)
{
	FVector2D Dir = B - A;
	if (!Dir.Normalize())
	{
		return;
	}
	const FVector2D Side = FVector2D(-Dir.Y, Dir.X) * Thickness * 0.5f;
	// Extend a little past the ends so joined segments meet cleanly.
	const FVector2D Ext = Dir * Thickness * 0.35f;
	Quad(A - Ext + Side, B + Ext + Side, B + Ext - Side, A - Ext - Side, Color, Color, Color, Color);
}

void FDodgeCanvas::Rule(float CX, float Y, float HalfWidth, float Thickness, const FLinearColor& Color)
{
	Band(CX, Y - Thickness * 0.5f, HalfWidth, Thickness, Color, 0.25f);
}

void FDodgeCanvas::Star(const FVector2D& Centre, float Radius, const FLinearColor& Color, float Inner)
{
	for (int32 Index = 0; Index < 10; ++Index)
	{
		auto Corner = [&](int32 I) { return Polar(Centre, (I % 2 == 0) ? Radius : Radius * Inner, I * PI / 5.f); };
		Tri(Centre, Corner(Index), Corner(Index + 1), Color);
	}
}

void FDodgeCanvas::Heart(const FVector2D& Centre, float Size, const FLinearColor& Color)
{
	// Two lobes and a point.
	const float R = Size * 0.29f;
	const FVector2D LeftLobe = Centre + FVector2D(-Size * 0.24f, -Size * 0.12f);
	const FVector2D RightLobe = Centre + FVector2D(Size * 0.24f, -Size * 0.12f);
	Disc(LeftLobe, R, Color, 20);
	Disc(RightLobe, R, Color, 20);
	const FVector2D Tip = Centre + FVector2D(0.f, Size * 0.5f);
	// The lower part: from the outer sides of the lobes down to the tip.
	const FVector2D OuterL = LeftLobe + FVector2D(-R * 0.93f, R * 0.35f);
	const FVector2D OuterR = RightLobe + FVector2D(R * 0.93f, R * 0.35f);
	Tri(OuterL, Centre + FVector2D(0.f, -Size * 0.05f), Tip, Color);
	Tri(OuterR, Tip, Centre + FVector2D(0.f, -Size * 0.05f), Color);
	Tri(OuterL, LeftLobe, Centre + FVector2D(0.f, -Size * 0.05f), Color);
	Tri(OuterR, Centre + FVector2D(0.f, -Size * 0.05f), RightLobe, Color);
}

void FDodgeCanvas::Hexagon(const FVector2D& Centre, float Radius, const FLinearColor& Color)
{
	for (int32 Index = 0; Index < 6; ++Index)
	{
		Tri(Centre, Polar(Centre, Radius, HALF_PI + Index * PI / 3.f), Polar(Centre, Radius, HALF_PI + (Index + 1) * PI / 3.f), Color);
	}
}

void FDodgeCanvas::HexagonOutline(const FVector2D& Centre, float Radius, float Thickness, const FLinearColor& Color)
{
	for (int32 Index = 0; Index < 6; ++Index)
	{
		const float A = HALF_PI + Index * PI / 3.f;
		const float B = HALF_PI + (Index + 1) * PI / 3.f;
		const float In = Radius - Thickness * 0.5f;
		const float Out = Radius + Thickness * 0.5f;
		Quad(Polar(Centre, In, A), Polar(Centre, Out, A), Polar(Centre, Out, B), Polar(Centre, In, B), Color, Color, Color, Color);
	}
}

void FDodgeCanvas::Vignette(const FLinearColor& Color, float Depth)
{
	const FLinearColor None = WithAlpha(Color, 0.f);
	RectV(0.f, 0.f, W, Depth, Color, None);
	RectV(0.f, H - Depth, W, Depth, None, Color);
	RectH(0.f, 0.f, Depth * 1.2f, H, Color, None);
	RectH(W - Depth * 1.2f, 0.f, Depth * 1.2f, H, None, Color);
}

// ---- Icons --------------------------------------------------------------------------------------

float FDodgeCanvas::KeyCapWidth(const FString& Label, float Height) const
{
	const float CapH = Height * 0.86f;
	const float TextW = MeasurePlain(Label, Font(EFont::Heading, CapH * 0.62f), 0.f).X;
	return FMath::Max(CapH, TextW + CapH * 0.55f) + Height * 0.24f;
}

void FDodgeCanvas::KeyCap(const FString& Label, float X, float Y, float Height, float Alpha)
{
	const float CapH = Height * 0.86f;
	const float Gap = Height * 0.12f;
	const float CapW = KeyCapWidth(Label, Height) - Height * 0.24f;
	const float Top = Y + (Height - CapH) * 0.5f;
	const float Round = CapH * 0.22f;
	// A keycap: a lighter rim, a dark face and a lip at the bottom.
	RoundRect(X + Gap, Top, CapW, CapH, Round, FLinearColor(0.62f, 0.58f, 0.52f, 0.85f * Alpha));
	RoundRect(X + Gap + 1.5f, Top + 1.5f, CapW - 3.f, CapH - 4.5f, Round * 0.8f, FLinearColor(0.09f, 0.085f, 0.09f, 0.95f * Alpha));
	const FSlateFontInfo FontInfo = Font(EFont::Heading, CapH * 0.62f);
	const FVector2D Size = MeasurePlain(Label, FontInfo, 0.f);
	PlainText(Label, FontInfo, X + Gap + (CapW - Size.X) * 0.5f, Top + (CapH - 3.f - Size.Y) * 0.5f, WithAlpha(Paper, Alpha), 0.f, 1.f, 0.f);
}

float FDodgeCanvas::IconWidth(const FString& Token, float Height) const
{
	const float Gap = Height * 0.12f;
	if (Token.StartsWith(TEXT("K:")))
	{
		return KeyCapWidth(Token.Mid(2), Height);
	}
	if (Token == TEXT("X") || Token == TEXT("O") || Token == TEXT("S") || Token == TEXT("T") || Token == TEXT("LS")
		|| Token == TEXT("RS") || Token == TEXT("L3") || Token == TEXT("R3") || Token == TEXT("DPAD"))
	{
		return Height * 0.95f + 2.f * Gap;
	}
	if (Token == TEXT("L1") || Token == TEXT("R1") || Token == TEXT("L2") || Token == TEXT("R2"))
	{
		return Height * 1.35f + 2.f * Gap;
	}
	if (Token == TEXT("OPT"))
	{
		return Height * 0.85f + 2.f * Gap;
	}
	if (Token == TEXT("PAD"))
	{
		return Height * 1.5f + 2.f * Gap;
	}
	return 0.f;
}

void FDodgeCanvas::Icon(const FString& Token, float X, float Y, float Height, float Alpha)
{
	if (Token.StartsWith(TEXT("K:")))
	{
		KeyCap(Token.Mid(2), X, Y, Height, Alpha);
		return;
	}
	const float Gap = Height * 0.12f;
	const float Size = Height * 0.95f;
	const FVector2D Centre(X + Gap + Size * 0.5f, Y + Height * 0.5f);
	const float Radius = Size * 0.5f;
	const FLinearColor Body(0.07f, 0.065f, 0.07f, 0.92f * Alpha);
	const FLinearColor Rim(0.62f, 0.58f, 0.52f, 0.85f * Alpha);
	const float Stroke = FMath::Max(1.5f, Height * 0.09f);

	if (Token == TEXT("X") || Token == TEXT("O") || Token == TEXT("S") || Token == TEXT("T"))
	{
		Disc(Centre, Radius, Body, 28);
		Arc(Centre, Radius - 0.5f, FMath::Max(1.f, Stroke * 0.45f), Rim, 1.f, 0.f, 28);
		const float R = Radius * 0.48f;
		if (Token == TEXT("X"))
		{
			Line(Centre + FVector2D(-R, -R), Centre + FVector2D(R, R), Stroke, WithAlpha(CrossColor, Alpha));
			Line(Centre + FVector2D(-R, R), Centre + FVector2D(R, -R), Stroke, WithAlpha(CrossColor, Alpha));
		}
		else if (Token == TEXT("O"))
		{
			Arc(Centre, R * 1.05f, Stroke, WithAlpha(CircleColor, Alpha), 1.f, 0.f, 24);
		}
		else if (Token == TEXT("S"))
		{
			const float Q = R * 0.85f;
			const FLinearColor Color = WithAlpha(SquareColor, Alpha);
			Line(Centre + FVector2D(-Q, -Q), Centre + FVector2D(Q, -Q), Stroke, Color);
			Line(Centre + FVector2D(Q, -Q), Centre + FVector2D(Q, Q), Stroke, Color);
			Line(Centre + FVector2D(Q, Q), Centre + FVector2D(-Q, Q), Stroke, Color);
			Line(Centre + FVector2D(-Q, Q), Centre + FVector2D(-Q, -Q), Stroke, Color);
		}
		else
		{
			const FLinearColor Color = WithAlpha(TriangleColor, Alpha);
			const FVector2D Top = Centre + FVector2D(0.f, -R * 1.0f);
			const FVector2D Left = Centre + FVector2D(-R * 1.05f, R * 0.75f);
			const FVector2D Right = Centre + FVector2D(R * 1.05f, R * 0.75f);
			Line(Top, Right, Stroke, Color);
			Line(Right, Left, Stroke, Color);
			Line(Left, Top, Stroke, Color);
		}
		return;
	}

	if (Token == TEXT("L1") || Token == TEXT("R1") || Token == TEXT("L2") || Token == TEXT("R2"))
	{
		const float BW = Height * 1.35f;
		const float BH = Height * 0.82f;
		const float Left = X + Gap;
		const float Top = Y + (Height - BH) * 0.5f;
		RoundRect(Left, Top, BW, BH, BH * 0.32f, Rim);
		RoundRect(Left + 1.5f, Top + 1.5f, BW - 3.f, BH - 3.f, BH * 0.28f, Body);
		const FSlateFontInfo FontInfo = Font(EFont::Heading, BH * 0.66f);
		const FVector2D TextSize = MeasurePlain(Token, FontInfo, 0.f);
		PlainText(Token, FontInfo, Left + (BW - TextSize.X) * 0.5f, Top + (BH - TextSize.Y) * 0.5f, WithAlpha(Paper, Alpha), 0.f, 1.f, 0.f);
		return;
	}

	if (Token == TEXT("LS") || Token == TEXT("RS"))
	{
		Disc(Centre, Radius, Body, 28);
		Arc(Centre, Radius - 0.5f, FMath::Max(1.f, Stroke * 0.45f), Rim, 1.f, 0.f, 28);
		Arc(Centre, Radius * 0.62f, FMath::Max(1.f, Stroke * 0.4f), FLinearColor(0.45f, 0.43f, 0.42f, 0.9f * Alpha), 1.f, 0.f, 24);
		const FString Letter = Token == TEXT("LS") ? TEXT("L") : TEXT("R");
		const FSlateFontInfo FontInfo = Font(EFont::Heading, Size * 0.55f);
		const FVector2D TextSize = MeasurePlain(Letter, FontInfo, 0.f);
		PlainText(Letter, FontInfo, Centre.X - TextSize.X * 0.5f, Centre.Y - TextSize.Y * 0.5f, WithAlpha(Paper, Alpha), 0.f, 1.f, 0.f);
		return;
	}

	if (Token == TEXT("L3") || Token == TEXT("R3"))
	{
		// A stick pressed in: the cap sunk into a bright ring, its name on it.
		Disc(Centre, Radius, Body, 28);
		Arc(Centre, Radius - 0.5f, FMath::Max(1.f, Stroke * 0.45f), Rim, 1.f, 0.f, 28);
		Arc(Centre, Radius * 0.7f, FMath::Max(1.2f, Stroke * 0.6f), FLinearColor(0.85f, 0.8f, 0.72f, 0.95f * Alpha), 1.f, 0.f, 24);
		Disc(Centre, Radius * 0.58f, FLinearColor(0.16f, 0.15f, 0.16f, 0.95f * Alpha), 24);
		const FSlateFontInfo FontInfo = Font(EFont::Heading, Size * 0.42f);
		const FVector2D TextSize = MeasurePlain(Token, FontInfo, 0.f);
		PlainText(Token, FontInfo, Centre.X - TextSize.X * 0.5f, Centre.Y - TextSize.Y * 0.5f, WithAlpha(Paper, Alpha), 0.f, 1.f, 0.f);
		return;
	}

	if (Token == TEXT("DPAD"))
	{
		const float Arm = Radius * 0.36f;
		Rect(Centre.X - Arm, Centre.Y - Radius, 2.f * Arm, 2.f * Radius, Body);
		Rect(Centre.X - Radius, Centre.Y - Arm, 2.f * Radius, 2.f * Arm, Body);
		const FLinearColor Arrow(0.8f, 0.77f, 0.72f, Alpha);
		const float Tip = Radius * 0.85f;
		const float Base = Radius * 0.45f;
		const float Half = Arm * 0.6f;
		for (int32 Side = 0; Side < 4; ++Side)
		{
			const FVector2D Dir = Side == 0 ? FVector2D(0.f, -1.f) : Side == 1 ? FVector2D(1.f, 0.f) : Side == 2 ? FVector2D(0.f, 1.f) : FVector2D(-1.f, 0.f);
			const FVector2D Across(-Dir.Y, Dir.X);
			Tri(Centre + Dir * Tip, Centre + Dir * Base + Across * Half, Centre + Dir * Base - Across * Half, Arrow);
		}
		return;
	}

	if (Token == TEXT("OPT"))
	{
		const float PW = Height * 0.6f;
		const float PH = Height * 0.98f;
		const float Left = X + Gap + (Height * 0.85f - PW) * 0.5f;
		const float Top = Y + (Height - PH) * 0.5f;
		RoundRect(Left, Top, PW, PH, PW * 0.5f, Body);
		const FLinearColor Lines(0.88f, 0.85f, 0.8f, Alpha);
		for (int32 Row = -1; Row <= 1; ++Row)
		{
			const float LineY = Top + PH * 0.5f + Row * PH * 0.17f;
			Line(FVector2D(Left + PW * 0.27f, LineY), FVector2D(Left + PW * 0.73f, LineY), FMath::Max(1.2f, Stroke * 0.7f), Lines);
		}
		return;
	}

	if (Token == TEXT("PAD"))
	{
		const float PW = Height * 1.5f;
		const float PH = Height * 0.7f;
		const float Left = X + Gap;
		const float Top = Y + (Height - PH) * 0.5f;
		RoundRect(Left, Top, PW, PH, PH * 0.25f, Rim);
		RoundRect(Left + 1.5f, Top + 1.5f, PW - 3.f, PH - 3.f, PH * 0.22f, Body);
	}
}

void FDodgeCanvas::PowerGlyph(EDodgePower Power, const FVector2D& Centre, float Radius, const FLinearColor& Color)
{
	const float R = Radius;
	const float Stroke = FMath::Max(2.f, R * 0.16f);
	switch (Power)
	{
	case EDodgePower::Shield:
	{
		// A kite shield: flat top, sides curving into a point.
		const FVector2D TL = Centre + FVector2D(-R * 0.72f, -R * 0.78f);
		const FVector2D TR = Centre + FVector2D(R * 0.72f, -R * 0.78f);
		const FVector2D ML = Centre + FVector2D(-R * 0.72f, R * 0.05f);
		const FVector2D MR = Centre + FVector2D(R * 0.72f, R * 0.05f);
		const FVector2D Bottom = Centre + FVector2D(0.f, R * 0.95f);
		Quad(TL, TR, MR, ML, Color, Color, Color, Color);
		Tri(ML, MR, Centre + FVector2D(R * 0.5f, R * 0.55f), Color);
		Tri(ML, Centre + FVector2D(R * 0.5f, R * 0.55f), Centre + FVector2D(-R * 0.5f, R * 0.55f), Color);
		Tri(Centre + FVector2D(-R * 0.5f, R * 0.55f), Centre + FVector2D(R * 0.5f, R * 0.55f), Bottom, Color);
		// A dark crest down the middle.
		Line(Centre + FVector2D(0.f, -R * 0.55f), Centre + FVector2D(0.f, R * 0.6f), Stroke * 0.8f, WithAlpha(Ink, Color.A * 0.55f));
		break;
	}
	case EDodgePower::Life:
		Heart(Centre + FVector2D(0.f, R * 0.05f), R * 1.75f, Color);
		break;
	case EDodgePower::Focus:
	{
		// An hourglass: time slowed.
		const float HW = R * 0.62f;
		const float HH = R * 0.82f;
		Rect(Centre.X - HW * 1.15f, Centre.Y - HH - Stroke, HW * 2.3f, Stroke, Color);
		Rect(Centre.X - HW * 1.15f, Centre.Y + HH, HW * 2.3f, Stroke, Color);
		Tri(Centre + FVector2D(-HW, -HH), Centre + FVector2D(HW, -HH), Centre + FVector2D(0.f, -R * 0.05f), WithAlpha(Color, Color.A * 0.55f));
		Tri(Centre + FVector2D(0.f, R * 0.05f), Centre + FVector2D(HW, HH), Centre + FVector2D(-HW, HH), Color);
		break;
	}
	case EDodgePower::Smoke:
		Disc(Centre + FVector2D(-R * 0.42f, R * 0.18f), R * 0.42f, Color, 20);
		Disc(Centre + FVector2D(R * 0.42f, R * 0.2f), R * 0.4f, Color, 20);
		Disc(Centre + FVector2D(0.f, -R * 0.16f), R * 0.52f, Color, 20);
		Rect(Centre.X - R * 0.42f, Centre.Y + R * 0.18f, R * 0.84f, R * 0.42f, Color);
		break;
	case EDodgePower::Gold:
	{
		const FSlateFontInfo FontInfo = Font(EFont::DisplayItalic, R * 1.45f);
		const FVector2D Size = MeasurePlain(TEXT("x2"), FontInfo, 0.f);
		PlainText(TEXT("x2"), FontInfo, Centre.X - Size.X * 0.5f, Centre.Y - Size.Y * 0.52f, Color, 0.f, 1.f, 0.f);
		break;
	}
	case EDodgePower::KickBack:
	{
		// A U-turn arrow: the weapon goes back where it came from.
		// Up the right side, round the bottom, and back up the left with the arrowhead.
		const float Bend = R * 0.5f;
		const FVector2D Hub = Centre + FVector2D(0.f, R * 0.18f);
		const float Thick = Stroke * 1.2f;
		Arc(Hub, Bend, Thick, Color, 0.5f, HALF_PI, 24);
		Line(Hub + FVector2D(Bend, 0.f), Hub + FVector2D(Bend, -R * 0.95f), Thick, Color);
		Line(Hub + FVector2D(-Bend, 0.f), Hub + FVector2D(-Bend, -R * 0.42f), Thick, Color);
		Tri(Hub + FVector2D(-Bend, -R * 1.05f), Hub + FVector2D(-Bend + R * 0.36f, -R * 0.4f), Hub + FVector2D(-Bend - R * 0.36f, -R * 0.4f), Color);
		break;
	}
	case EDodgePower::ShadowClone:
	{
		// Two figures, a faint double a step behind the solid one: the decoy.
		auto Figure = [this, R](const FVector2D& At, const FLinearColor& Tint)
		{
			Disc(At + FVector2D(0.f, -R * 0.62f), R * 0.24f, Tint, 16);
			Quad(At + FVector2D(-R * 0.3f, -R * 0.32f), At + FVector2D(R * 0.3f, -R * 0.32f), At + FVector2D(R * 0.4f, R * 0.95f),
				At + FVector2D(-R * 0.4f, R * 0.95f), Tint, Tint, Tint, Tint);
		};
		Figure(Centre + FVector2D(-R * 0.36f, -R * 0.02f), WithAlpha(Color, Color.A * 0.38f));
		Figure(Centre + FVector2D(R * 0.3f, R * 0.02f), Color);
		break;
	}
	case EDodgePower::SuperSpeed:
	{
		// A double chevron racing right, with streaks of speed behind it.
		const float Thick = Stroke * 1.25f;
		for (int32 Index = 0; Index < 2; ++Index)
		{
			const float X0 = Centre.X - R * 0.25f + Index * R * 0.55f;
			Line(FVector2D(X0 - R * 0.35f, Centre.Y - R * 0.62f), FVector2D(X0 + R * 0.2f, Centre.Y), Thick, Color);
			Line(FVector2D(X0 + R * 0.2f, Centre.Y), FVector2D(X0 - R * 0.35f, Centre.Y + R * 0.62f), Thick, Color);
		}
		Line(Centre + FVector2D(-R * 1.0f, -R * 0.3f), Centre + FVector2D(-R * 0.62f, -R * 0.3f), Stroke * 0.6f, WithAlpha(Color, Color.A * 0.6f));
		Line(Centre + FVector2D(-R * 1.05f, R * 0.3f), Centre + FVector2D(-R * 0.7f, R * 0.3f), Stroke * 0.6f, WithAlpha(Color, Color.A * 0.6f));
		break;
	}
	case EDodgePower::StillWater:
	{
		// A drop of water over a still ripple.
		Disc(Centre + FVector2D(0.f, R * 0.12f), R * 0.5f, Color, 24);
		Tri(Centre + FVector2D(0.f, -R * 0.95f), Centre + FVector2D(R * 0.47f, R * 0.0f), Centre + FVector2D(-R * 0.47f, R * 0.0f), Color);
		Line(Centre + FVector2D(-R * 0.95f, R * 0.85f), Centre + FVector2D(R * 0.95f, R * 0.85f), Stroke * 0.7f, WithAlpha(Color, Color.A * 0.6f));
		break;
	}
	case EDodgePower::ThunderClap:
	{
		// A lightning bolt: two slanted wedges meeting in the middle.
		Tri(Centre + FVector2D(R * 0.32f, -R * 1.0f), Centre + FVector2D(-R * 0.55f, R * 0.14f), Centre + FVector2D(R * 0.12f, R * 0.14f), Color);
		Tri(Centre + FVector2D(-R * 0.12f, -R * 0.14f), Centre + FVector2D(R * 0.55f, -R * 0.14f), Centre + FVector2D(-R * 0.32f, R * 1.0f), Color);
		break;
	}
	case EDodgePower::CloudStep:
	{
		// A small cloud, and a step up off it.
		const FVector2D Low = Centre + FVector2D(0.f, R * 0.35f);
		Disc(Low + FVector2D(-R * 0.36f, R * 0.1f), R * 0.32f, Color, 18);
		Disc(Low + FVector2D(R * 0.36f, R * 0.12f), R * 0.3f, Color, 18);
		Disc(Low + FVector2D(0.f, -R * 0.1f), R * 0.4f, Color, 18);
		Rect(Low.X - R * 0.36f, Low.Y + R * 0.1f, R * 0.72f, R * 0.32f, Color);
		Line(Centre + FVector2D(-R * 0.42f, -R * 0.45f), Centre + FVector2D(0.f, -R * 0.9f), Stroke, Color);
		Line(Centre + FVector2D(0.f, -R * 0.9f), Centre + FVector2D(R * 0.42f, -R * 0.45f), Stroke, Color);
		break;
	}
	case EDodgePower::IceSkates:
	{
		// An ice skate side-on, toe to the right: the boot's shaft and foot, two posts and a long blade curling up at the toe.
		const FVector2D P = Centre + FVector2D(-R * 0.05f, -R * 0.08f);
		auto At = [&P, R](float X, float Y) { return P + FVector2D(R * X, R * Y); };
		Quad(At(-0.62f, -0.88f), At(-0.08f, -0.88f), At(-0.02f, 0.05f), At(-0.66f, 0.05f), Color, Color, Color, Color);
		Quad(At(-0.66f, -0.05f), At(0.25f, -0.02f), At(0.55f, 0.36f), At(-0.66f, 0.36f), Color, Color, Color, Color);
		Disc(At(0.48f, 0.24f), R * 0.14f, Color, 14);
		// Laces: two dark notches across the shaft.
		Line(At(-0.5f, -0.55f), At(-0.18f, -0.55f), Stroke * 0.55f, WithAlpha(Ink, Color.A * 0.55f));
		Line(At(-0.48f, -0.3f), At(-0.14f, -0.3f), Stroke * 0.55f, WithAlpha(Ink, Color.A * 0.55f));
		Line(At(-0.42f, 0.36f), At(-0.42f, 0.72f), Stroke * 0.75f, Color);
		Line(At(0.3f, 0.36f), At(0.3f, 0.72f), Stroke * 0.75f, Color);
		Line(At(-0.82f, 0.74f), At(0.78f, 0.74f), Stroke, Color);
		Line(At(0.74f, 0.76f), At(0.98f, 0.5f), Stroke, Color);
		break;
	}
	case EDodgePower::Count:
	{
		// No one power: every power-up's wait on the floor. A clock face.
		Arc(Centre, R * 0.82f, Stroke, Color, 1.f, 0.f, 28);
		Line(Centre, Centre + FVector2D(0.f, -R * 0.55f), Stroke, Color);
		Line(Centre, Centre + FVector2D(R * 0.42f, 0.f), Stroke, Color);
		break;
	}
	default:
		Disc(Centre, R * 0.5f, Color);
		break;
	}
}

void FDodgeCanvas::BadgeGlyph(int32 Index, const FVector2D& Centre, float Radius, const FLinearColor& Color)
{
	switch (((Index % 6) + 6) % 6)
	{
	case 0: Star(Centre, Radius, Color); break;
	case 1:
		// A shuriken: four blades around a hole.
		for (int32 Blade = 0; Blade < 4; ++Blade)
		{
			const float A = Blade * HALF_PI + 0.3f;
			Tri(Polar(Centre, Radius, A), Polar(Centre, Radius * 0.3f, A + 0.9f), Polar(Centre, Radius * 0.3f, A - 0.9f), Color);
		}
		Disc(Centre, Radius * 0.34f, Color, 16);
		Disc(Centre, Radius * 0.13f, WithAlpha(Ink, Color.A), 12);
		break;
	case 2: Diamond(Centre, Radius * 0.7f, Radius, Color); break;
	case 3:
		// A flame.
		Disc(Centre + FVector2D(0.f, Radius * 0.28f), Radius * 0.55f, Color, 20);
		Tri(Centre + FVector2D(-Radius * 0.53f, Radius * 0.15f), Centre + FVector2D(Radius * 0.53f, Radius * 0.15f), Centre + FVector2D(Radius * 0.1f, -Radius), Color);
		break;
	case 4: Hexagon(Centre, Radius * 0.9f, Color); break;
	default:
		// A crescent moon.
		Disc(Centre, Radius * 0.8f, Color, 24);
		Disc(Centre + FVector2D(Radius * 0.38f, -Radius * 0.22f), Radius * 0.66f, WithAlpha(InkWarm, Color.A), 24);
		break;
	}
}
