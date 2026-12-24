#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "Fonts/SlateFontInfo.h"

class UCanvas;
enum class EDodgePower : uint8;
enum class EDodgeProjectileType : uint8;

/**
 * Dodge's look on screen: one palette (temple gold, vermilion lacquer, ink black, rice-paper white), one family of
 * type (Roboto, which ships with the engine, in its Black, Bold Condensed, Medium and Light cuts), easing curves,
 * and a canvas painter that draws soft gradients, plates, rings, icons and tracked text with real anti-aliased
 * edges faked by feathering. Everything the HUD and the menus draw goes through it, so the screens match.
 */
namespace DodgeUI
{
	// ---- Palette ----
	// Written as sRGB (what a colour picker shows) and turned into the linear values the canvas wants.
	inline FLinearColor Hex(uint8 R, uint8 G, uint8 B) { return FLinearColor::FromSRGBColor(FColor(R, G, B)); }
	inline const FLinearColor Ink = Hex(0x0B, 0x0A, 0x0C);
	inline const FLinearColor InkWarm = Hex(0x22, 0x14, 0x10);
	inline const FLinearColor Paper = Hex(0xF7, 0xF0, 0xE3);
	inline const FLinearColor PaperDim = Hex(0xBF, 0xB5, 0xA6);
	inline const FLinearColor Gold = Hex(0xF4, 0xB9, 0x48);
	inline const FLinearColor GoldDeep = Hex(0xC4, 0x84, 0x26);
	inline const FLinearColor Vermilion = Hex(0xE2, 0x3D, 0x28);
	inline const FLinearColor VermilionDeep = Hex(0x86, 0x16, 0x0F);
	inline const FLinearColor Jade = Hex(0x5C, 0xD6, 0xA4);
	inline const FLinearColor FocusBlue = Hex(0x7C, 0xA2, 0xFF);
	inline const FLinearColor Clear(0.f, 0.f, 0.f, 0.f);

	inline FLinearColor WithAlpha(FLinearColor Color, float Alpha) { Color.A = Alpha; return Color; }
	inline FLinearColor Fade(FLinearColor Color, float Alpha) { Color.A *= Alpha; return Color; }
	inline FLinearColor Mix(const FLinearColor& A, const FLinearColor& B, float T) { return A + (B - A) * T; }

	// ---- Type ----
	enum class EFont : uint8
	{
		Display,       // Roboto Black: titles, big numbers.
		DisplayItalic, // Roboto Black Italic: banners and callouts, things in motion.
		Heading,       // Roboto Bold Condensed: labels, menu items, names.
		HeadingItalic, // Bold Condensed Italic.
		Bold,
		Medium,        // Body text.
		Light,         // Taglines, secondary lines.
		Italic,
	};

	/** The font at Px pixels of em size on a 1080-line screen times Scale. */
	FSlateFontInfo Font(EFont Face, float Px);

	enum class EAlign : uint8 { Left, Center, Right };

	// ---- Easing ----
	inline float Saturate(float X) { return FMath::Clamp(X, 0.f, 1.f); }
	inline float EaseOutCubic(float T) { T = Saturate(T); const float U = 1.f - T; return 1.f - U * U * U; }
	inline float EaseInCubic(float T) { T = Saturate(T); return T * T * T; }
	inline float EaseInOut(float T) { T = Saturate(T); return T * T * (3.f - 2.f * T); }
	inline float EaseOutBack(float T, float Overshoot = 1.70158f)
	{
		T = Saturate(T) - 1.f;
		return 1.f + T * T * ((Overshoot + 1.f) * T + Overshoot);
	}
	/** 0 -> 1 over In seconds from Start, held, then 1 -> 0 over Out seconds before End. */
	inline float InHoldOut(float Age, float In, float Hold, float Out)
	{
		if (Age < 0.f) { return 0.f; }
		if (Age < In) { return EaseOutCubic(Age / In); }
		if (Age < In + Hold) { return 1.f; }
		return 1.f - EaseInCubic((Age - In - Hold) / Out);
	}
	/** A power-up's or a weapon's colour (made for lit materials) deepened to read as strongly on screen. */
	FLinearColor PowerColor(EDodgePower Power);
	FLinearColor Vivid(const FLinearColor& MaterialColor);
	FLinearColor WeaponColor(EDodgeProjectileType Type);

	/** Number with thousands separators: 12,345. */
	FString Thousands(int64 Value);
}

/**
 * Draws onto a UCanvas for one frame. Shapes are gathered into one triangle batch and flushed before any text,
 * so draw order is kept and the GPU sees few draw calls. All sizes are canvas pixels; S is the UI scale
 * (canvas height / 1080), so layout code writes 1080p numbers times S.
 */
class FDodgeCanvas
{
public:
	FDodgeCanvas(UCanvas* InCanvas);
	~FDodgeCanvas() { Flush(); }

	UCanvas* Canvas = nullptr;
	float S = 1.f;
	float W = 0.f;
	float H = 0.f;
	/** Multiplies every alpha drawn (whole-screen fades). */
	float Opacity = 1.f;

	void Flush();

	// ---- Text ----
	/**
	 * Text may hold button icons: {X} {O} {S} {T} (PlayStation face buttons), {L1} {R1} {L2} {R2}, {LS} {RS},
	 * {DPAD}, {OPT}, {PAD} (touchpad), and keyboard keys as {K:SPACE}. Tracking is extra pixels between letters.
	 */
	FVector2D Measure(const FString& Text, DodgeUI::EFont Face, float Px, float Tracking = 0.f) const;
	/** Draws Text with its top at Y, aligned on X. Scale grows it about its own middle (for pops). Returns its size. */
	FVector2D Text(const FString& Text, DodgeUI::EFont Face, float Px, float X, float Y, const FLinearColor& Color,
		DodgeUI::EAlign Align = DodgeUI::EAlign::Left, float Tracking = 0.f, float Scale = 1.f, float Shadow = 1.f);
	/** The same with a soft glow around the letters (eight faint copies), for titles and banners. */
	FVector2D GlowText(const FString& Text, DodgeUI::EFont Face, float Px, float X, float Y, const FLinearColor& Color,
		const FLinearColor& GlowColor, float GlowRadius, DodgeUI::EAlign Align = DodgeUI::EAlign::Center, float Tracking = 0.f, float Scale = 1.f);
	/** How tall a line of this font is. */
	float LineHeight(DodgeUI::EFont Face, float Px) const;

	// ---- Shapes ----
	void Tri(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FLinearColor& CA, const FLinearColor& CB, const FLinearColor& CC);
	void Tri(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FLinearColor& Color) { Tri(A, B, C, Color, Color, Color); }
	void Quad(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FVector2D& D,
		const FLinearColor& CA, const FLinearColor& CB, const FLinearColor& CC, const FLinearColor& CD);
	void Rect(float X, float Y, float RW, float RH, const FLinearColor& Color);
	/** Corner colours: top-left, top-right, bottom-right, bottom-left. */
	void RectGradient(float X, float Y, float RW, float RH, const FLinearColor& TL, const FLinearColor& TR, const FLinearColor& BR, const FLinearColor& BL);
	void RectH(float X, float Y, float RW, float RH, const FLinearColor& Left, const FLinearColor& Right) { RectGradient(X, Y, RW, RH, Left, Right, Right, Left); }
	void RectV(float X, float Y, float RW, float RH, const FLinearColor& Top, const FLinearColor& Bottom) { RectGradient(X, Y, RW, RH, Top, Top, Bottom, Bottom); }
	/** A horizontal band that fades out at both ends: the plate behind banners. */
	void Band(float CX, float Y, float HalfWidth, float RH, const FLinearColor& Color, float SolidFraction = 0.4f);
	/** A soft-edged rectangle: solid inside, fading to nothing over Feather pixels outside. Shadows and plates. */
	void SoftRect(float X, float Y, float RW, float RH, const FLinearColor& Color, float Feather);
	/** A soft ellipse, Inner colour in the middle fading to Outer at the rim. */
	void Glow(const FVector2D& Centre, float RX, float RY, const FLinearColor& Inner, const FLinearColor& Outer = DodgeUI::Clear, int32 Segments = 40);
	void Disc(const FVector2D& Centre, float Radius, const FLinearColor& Color, int32 Segments = 40);
	/** A ring Thickness wide, or part of one: from StartAngle (radians, 0 = up, clockwise) through Fraction of a turn. */
	void Arc(const FVector2D& Centre, float Radius, float Thickness, const FLinearColor& Color, float Fraction = 1.f, float StartAngle = 0.f, int32 Segments = 48);
	void RoundRect(float X, float Y, float RW, float RH, float Radius, const FLinearColor& Color);
	/** A slanted bar, its top edge shifted right by Skew: the brush stroke behind selected items and banners. */
	void Slant(float X, float Y, float RW, float RH, float Skew, const FLinearColor& Left, const FLinearColor& Right);
	void Diamond(const FVector2D& Centre, float RX, float RY, const FLinearColor& Color);
	void DiamondOutline(const FVector2D& Centre, float RX, float RY, float Thickness, const FLinearColor& Color);
	void Line(const FVector2D& A, const FVector2D& B, float Thickness, const FLinearColor& Color);
	/** A right-pointing arrow from X to X + Width, centred on Y (drawn, so it never depends on the font having one). */
	void Arrow(float X, float Y, float Width, float Thickness, const FLinearColor& Color);
	/** A thin line fading out at both ends (rules under headings). */
	void Rule(float CX, float Y, float HalfWidth, float Thickness, const FLinearColor& Color);
	void Star(const FVector2D& Centre, float Radius, const FLinearColor& Color, float Inner = 0.42f);
	void Heart(const FVector2D& Centre, float Size, const FLinearColor& Color);
	/** A filled hexagon (pointy sides left and right). */
	void Hexagon(const FVector2D& Centre, float Radius, const FLinearColor& Color);
	void HexagonOutline(const FVector2D& Centre, float Radius, float Thickness, const FLinearColor& Color);
	/** Darkens the screen's edges. */
	void Vignette(const FLinearColor& Color, float Depth);

	// ---- Icons ----
	/** Width of the icon for Token at this text height, 0 if Token is not one. */
	float IconWidth(const FString& Token, float Height) const;
	void Icon(const FString& Token, float X, float Y, float Height, float Alpha);
	/** The symbol of a power-up, drawn in Color, about Radius in size. */
	void PowerGlyph(EDodgePower Power, const FVector2D& Centre, float Radius, const FLinearColor& Color);
	/** A small badge emblem: Index picks one of a few shapes. */
	void BadgeGlyph(int32 Index, const FVector2D& Centre, float Radius, const FLinearColor& Color);

private:
	void PlainText(const FString& Text, const FSlateFontInfo& FontInfo, float X, float Y, const FLinearColor& Color, float Tracking, float Scale, float Shadow);
	FVector2D MeasurePlain(const FString& Text, const FSlateFontInfo& FontInfo, float Tracking) const;
	void KeyCap(const FString& Label, float X, float Y, float Height, float Alpha);
	float KeyCapWidth(const FString& Label, float Height) const;

	TArray<FCanvasUVTri> Pending;
};
