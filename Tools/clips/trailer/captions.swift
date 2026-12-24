// captions.swift <spec.json> : renders the trailer's caption layer as RGBA PNG frames (c_%05d.png), Dodge UI style.
// Paper-white Roboto Bold Condensed Italic over a soft ink shadow, a gold tracked label, a vermilion brush stroke.
import Foundation
import CoreGraphics
import CoreText
import ImageIO
import UniformTypeIdentifiers

let FONTS = "/Users/Shared/Epic Games/UE_5.9/Engine/Content/Slate/Fonts/"
func loadFont(_ file: String, _ size: CGFloat) -> CTFont {
    let url = URL(fileURLWithPath: FONTS + file) as CFURL
    let descs = CTFontManagerCreateFontDescriptorsFromURL(url) as! [CTFontDescriptor]
    return CTFontCreateWithFontDescriptor(descs[0], size, nil)
}
func rgb(_ h: UInt32, _ a: CGFloat = 1) -> CGColor {
    CGColor(srgbRed: CGFloat((h >> 16) & 255) / 255, green: CGFloat((h >> 8) & 255) / 255, blue: CGFloat(h & 255) / 255, alpha: a)
}
let Paper: UInt32 = 0xF7F0E3, Gold: UInt32 = 0xF4B948, Verm: UInt32 = 0xE23D28, VermDeep: UInt32 = 0x86160F, Ink: UInt32 = 0x0B0A0C

func clamp(_ x: Double) -> Double { max(0, min(1, x)) }
func easeOut(_ x: Double) -> Double { let t = clamp(x); return 1 - pow(1 - t, 3) }
func easeIn(_ x: Double) -> Double { let t = clamp(x); return t * t * t }
func easeOutBack(_ x: Double, _ s: Double = 1.7) -> Double { let t = clamp(x) - 1; return 1 + (s + 1) * t * t * t + s * t * t }

struct Cap: Decodable {
    var kind: String          // slam | slide | flash | text
    var start: Int            // frame
    var end: Int              // frame (exclusive)
    var text: String?
    var label: String?        // small gold line above
    var sub: String?          // small paper line below
    var size: Double?         // main px
    var x: Double?            // anchor x fraction (0.5 centre)
    var y: Double?            // baseline-ish y fraction of the main line's centre
    var align: String?        // left | center | right
    var stroke: Bool?         // brush underline
    var band: Double?         // ink band alpha behind (0 none)
    var color: String?        // flash colour hex
    var peak: Double?         // flash alpha
    var font: String?         // main font file
    var tracking: Double?
    var exit: Int?            // frames of the exit (default 6)
}
struct Spec: Decodable { var w: Int; var h: Int; var frames: Int; var out: String; var captions: [Cap] }

let args = CommandLine.arguments
let spec = try! JSONDecoder().decode(Spec.self, from: Data(contentsOf: URL(fileURLWithPath: args[1])))
let W = spec.w, H = spec.h
try? FileManager.default.createDirectory(atPath: spec.out, withIntermediateDirectories: true)
let cs = CGColorSpace(name: CGColorSpace.sRGB)!

func line(_ s: String, _ font: CTFont, _ color: CGColor, _ kern: Double) -> CTLine {
    let attrs: [NSAttributedString.Key: Any] = [NSAttributedString.Key(kCTFontAttributeName as String): font,
        NSAttributedString.Key(kCTForegroundColorAttributeName as String): color, NSAttributedString.Key(kCTKernAttributeName as String): kern]
    return CTLineCreateWithAttributedString(NSAttributedString(string: s, attributes: attrs))
}
func width(_ l: CTLine) -> Double { Double(CTLineGetTypographicBounds(l, nil, nil, nil)) }

// Draw text with its centre-left at (x, yc) in top-left coordinates; returns width.
func drawLine(_ ctx: CGContext, _ l: CTLine, _ font: CTFont, x: Double, yc: Double, shadow: Double) {
    let capH = Double(CTFontGetCapHeight(font))
    ctx.saveGState()
    // Flip to CoreText's y-up locally.
    ctx.translateBy(x: CGFloat(x), y: CGFloat(Double(H) - yc - capH / 2))
    if shadow > 0 {
        ctx.setShadow(offset: CGSize(width: 0, height: -shadow * 0.35), blur: CGFloat(shadow), color: rgb(Ink, 0.85))
    }
    ctx.textPosition = .zero
    CTLineDraw(l, ctx)
    ctx.restoreGState()
}

// The brush stroke: a slanted band, vermilion to deep, ragged at the trailing end, wiped in by `wipe` (0..1).
func brush(_ ctx: CGContext, x: Double, y: Double, w: Double, h: Double, wipe: Double, alpha: Double, seed: Int) {
    if wipe <= 0 { return }
    let ww = w * wipe
    let slant = h * 0.55
    ctx.saveGState()
    let yy = Double(H) - y // to CG coords (bottom-left)
    let path = CGMutablePath()
    path.move(to: CGPoint(x: x + slant, y: yy + h / 2))
    // Ragged right end.
    var rnd = UInt64(seed * 7919 + 17)
    func r() -> Double { rnd = rnd &* 6364136223846793005 &+ 1442695040888963407; return Double((rnd >> 33) % 1000) / 1000.0 }
    let steps = 7
    for i in 0...steps {
        let t = Double(i) / Double(steps)
        let jag = (i % 2 == 0 ? 1.0 : 0.35) * h * 0.5 * r()
        path.addLine(to: CGPoint(x: x + ww + slant * (1 - t) - jag, y: yy + h / 2 - h * t))
    }
    path.addLine(to: CGPoint(x: x, y: yy - h / 2))
    path.closeSubpath()
    ctx.addPath(path)
    ctx.clip()
    let grad = CGGradient(colorsSpace: cs, colors: [rgb(Verm, alpha), rgb(Verm, alpha * 0.95), rgb(VermDeep, alpha * 0.85)] as CFArray, locations: [0, 0.6, 1])!
    ctx.drawLinearGradient(grad, start: CGPoint(x: x, y: yy), end: CGPoint(x: x + w, y: yy), options: [])
    // Bristle streaks: thin darker lines along the stroke.
    for i in 0..<5 {
        let ly = yy - h / 2 + h * (0.15 + 0.17 * Double(i)) + (r() - 0.5) * 3
        ctx.setStrokeColor(rgb(VermDeep, alpha * 0.35))
        ctx.setLineWidth(CGFloat(1.2 + r() * 1.5))
        ctx.move(to: CGPoint(x: x + w * 0.1 * r(), y: ly))
        ctx.addLine(to: CGPoint(x: x + ww * (0.7 + 0.3 * r()), y: ly))
        ctx.strokePath()
    }
    ctx.restoreGState()
}

// A soft ink band behind a caption (readability over busy footage).
func band(_ ctx: CGContext, cx: Double, cy: Double, w: Double, h: Double, alpha: Double) {
    if alpha <= 0 { return }
    ctx.saveGState()
    let yy = Double(H) - cy
    let g = CGGradient(colorsSpace: cs, colors: [rgb(Ink, 0), rgb(Ink, alpha), rgb(Ink, alpha), rgb(Ink, 0)] as CFArray, locations: [0, 0.25, 0.75, 1])!
    ctx.clip(to: CGRect(x: cx - w / 2, y: yy - h / 2, width: w, height: h))
    ctx.drawLinearGradient(g, start: CGPoint(x: cx - w / 2, y: yy), end: CGPoint(x: cx + w / 2, y: yy), options: [])
    ctx.restoreGState()
    // Soften top and bottom with a vertical fade overlay drawn as two gradients of transparent (approximate: thin bands).
}

var fontCache: [String: CTFont] = [:]
func font(_ file: String, _ size: Double) -> CTFont {
    let k = "\(file)@\(Int(size * 10))"
    if let f = fontCache[k] { return f }
    let f = loadFont(file, CGFloat(size)); fontCache[k] = f; return f
}

let emptyPath = spec.out + "/empty.png"
func writePNG(_ img: CGImage, _ path: String) {
    let d = CGImageDestinationCreateWithURL(URL(fileURLWithPath: path) as CFURL, UTType.png.identifier as CFString, 1, nil)!
    CGImageDestinationAddImage(d, img, nil)
    CGImageDestinationFinalize(d)
}
do {
    let ctx = CGContext(data: nil, width: W, height: H, bitsPerComponent: 8, bytesPerRow: 0, space: cs, bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
    writePNG(ctx.makeImage()!, emptyPath)
}

for f in 0..<spec.frames {
    let active = spec.captions.filter { f >= $0.start && f < $0.end }
    let path = String(format: "%@/c_%05d.png", spec.out, f)
    try? FileManager.default.removeItem(atPath: path)
    if active.isEmpty {
        try! FileManager.default.linkItem(atPath: emptyPath, toPath: path)
        continue
    }
    let ctx = CGContext(data: nil, width: W, height: H, bitsPerComponent: 8, bytesPerRow: 0, space: cs, bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
    ctx.setShouldAntialias(true)
    ctx.interpolationQuality = .high
    for (ci, c) in active.enumerated() {
        let age = Double(f - c.start)
        let left = Double(c.end - f)
        let exitN = Double(c.exit ?? 6)
        let outT = clamp(left / exitN) // 1 until the exit
        if c.kind == "flash" {
            let a = (c.peak ?? 0.85) * pow(1 - clamp(age / Double(c.end - c.start)), 2)
            ctx.setFillColor(rgb(UInt32(c.color ?? "FFFFFF", radix: 16)!, a))
            ctx.fill(CGRect(x: 0, y: 0, width: W, height: H))
            continue
        }
        let size = c.size ?? 120
        let mainFont = font(c.font ?? "Roboto-BoldCondensedItalic.ttf", size)
        let trk = c.tracking ?? size * 0.02
        let main = line(c.text ?? "", mainFont, rgb(Paper), trk)
        let mw = width(main)
        let align = c.align ?? "center"
        let ax = (c.x ?? 0.5) * Double(W)
        let cy = (c.y ?? 0.5) * Double(H)
        var x0 = align == "center" ? ax - mw / 2 : align == "right" ? ax - mw : ax
        var alpha = 1.0, scale = 1.0, dx = 0.0, dy = 0.0
        let capH = Double(CTFontGetCapHeight(mainFont))
        if c.kind == "slam" {
            let t = age / 7.0
            scale = 1.0 + 0.55 * (1 - easeOut(t))
            alpha = clamp(age / 3.0)
            let imp = age - 7
            if imp > 0 { dx = 9 * exp(-imp / 3.5) * sin(imp * 1.9); dy = -4 * exp(-imp / 3.5) * sin(imp * 2.3) }
        } else { // slide
            let t = age / 12.0
            dx = -70 * (1 - easeOut(t))
            alpha = clamp(age / 8.0)
        }
        // Exit: a quick lift and fade.
        alpha *= outT
        dy += -18 * (1 - easeOut(outT))
        // Band.
        if let b = c.band, b > 0 {
            let bw = mw + size * 3.2
            let bcx = align == "center" ? ax : align == "right" ? ax - mw / 2 : ax + mw / 2
            let bh = capH * 2.2 + (c.label != nil ? size * 0.55 : 0) + (c.sub != nil ? size * 0.5 : 0)
            let bcy = cy + (c.sub != nil ? size * 0.2 : 0) - (c.label != nil ? size * 0.25 : 0)
            band(ctx, cx: bcx, cy: bcy, w: bw, h: bh, alpha: b * alpha)
        }
        // Brush stroke behind the lower half of the text.
        if c.stroke ?? true {
            let wipe = c.kind == "slam" ? easeOut((age - 5) / 9.0) : easeOut((age - 3) / 12.0)
            let sh = capH * 0.42
            brush(ctx, x: x0 - size * 0.18 + dx * 0.5, y: cy + capH * 0.42, w: mw + size * 0.42, h: sh, wipe: wipe, alpha: 0.95 * alpha, seed: ci + c.start)
        }
        // Label above.
        if let lab = c.label {
            let lf = font("Roboto-BoldCondensed.ttf", size * 0.30)
            let la = clamp((age - 4) / 8.0) * outT
            let ll = line(lab, lf, rgb(Gold, la), size * 0.30 * 0.32)
            let lw = width(ll)
            let lx = align == "center" ? ax - lw / 2 : align == "right" ? ax - lw : ax
            let lslide = -30 * (1 - easeOut((age - 4) / 12.0))
            drawLine(ctx, ll, lf, x: lx + lslide + (align == "left" ? 4 : 0), yc: cy - capH * 0.5 - size * 0.34 + dy, shadow: 6)
        }
        // Main line with scale about its centre.
        ctx.saveGState()
        ctx.setAlpha(CGFloat(alpha))
        let pcx = x0 + mw / 2, pcy = Double(H) - cy
        ctx.translateBy(x: CGFloat(pcx + dx), y: CGFloat(pcy - dy))
        ctx.scaleBy(x: CGFloat(scale), y: CGFloat(scale))
        ctx.translateBy(x: CGFloat(-pcx), y: CGFloat(-pcy))
        drawLine(ctx, main, mainFont, x: x0, yc: cy, shadow: max(8, size * 0.09))
        ctx.restoreGState()
        // Sub line below.
        if let sub = c.sub {
            let sf = font("Roboto-Medium.ttf", size * 0.26)
            let sa = clamp((age - 8) / 10.0) * outT
            let sl = line(sub, sf, rgb(Paper, sa * 0.92), size * 0.26 * 0.12)
            let sw = width(sl)
            let sx = align == "center" ? ax - sw / 2 : align == "right" ? ax - sw : ax
            drawLine(ctx, sl, sf, x: sx, yc: cy + capH * 0.5 + size * 0.42 + dy, shadow: 6)
        }
        x0 += 0
    }
    writePNG(ctx.makeImage()!, path)
}
print("frames", spec.frames, "written to", spec.out)
