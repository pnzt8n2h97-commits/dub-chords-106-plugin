import AppKit
// Redraws the web icon (icons/icon-512.png) at 1024, no alpha, for the iOS app.
let S: CGFloat = 1024
let cs = CGColorSpace(name: CGColorSpace.sRGB)!
let ctx = CGContext(data: nil, width: Int(S), height: Int(S), bitsPerComponent: 8, bytesPerRow: 0, space: cs, bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue)!
func c(_ h: UInt32) -> CGColor { CGColor(srgbRed: CGFloat(h >> 16 & 255)/255, green: CGFloat(h >> 8 & 255)/255, blue: CGFloat(h & 255)/255, alpha: 1) }
let g = CGGradient(colorsSpace: cs, colors: [c(0x27292f), c(0x1a1b1f), c(0x151619)] as CFArray, locations: [0, 0.3, 1])!
ctx.drawLinearGradient(g, start: CGPoint(x: 0, y: S), end: CGPoint(x: S, y: 0), options: [])
NSGraphicsContext.current = NSGraphicsContext(cgContext: ctx, flipped: false)
func text(_ s: String, _ font: NSFont, _ col: NSColor, kern: CGFloat, centerY: CGFloat) {
  let a = NSAttributedString(string: s, attributes: [.font: font, .foregroundColor: col, .kern: kern])
  let line = CTLineCreateWithAttributedString(a)
  ctx.textPosition = .zero; let b = CTLineGetImageBounds(line, ctx)
  ctx.textPosition = CGPoint(x: (S - b.width) / 2 - b.minX, y: S - centerY - b.height / 2 - b.minY)
  CTLineDraw(line, ctx)
}
let dub = NSFontManager.shared.convert(NSFont(name: "HelveticaNeue-Bold", size: 306)!, toHaveTrait: .italicFontMask)
ctx.saveGState(); ctx.setShadow(offset: CGSize(width: 0, height: -6), blur: 14, color: CGColor(gray: 0, alpha: 0.5))
text("DUB", dub, NSColor(cgColor: c(0xecebe6))!, kern: 0, centerY: 380)
ctx.restoreGState()
let cols: [UInt32] = [0xe7b754, 0xd86f3c, 0xc54539, 0x467ebc]
let x0: CGFloat = 194, w: CGFloat = 634, y: CGFloat = S - 618, h: CGFloat = 54
ctx.saveGState(); ctx.addPath(CGPath(roundedRect: CGRect(x: x0, y: y, width: w, height: h), cornerWidth: 8, cornerHeight: 8, transform: nil)); ctx.clip()
for (i, col) in cols.enumerated() { ctx.setFillColor(c(col)); ctx.fill(CGRect(x: x0 + w * CGFloat(i) / 4, y: y, width: w / 4 + 1, height: h)) }
ctx.restoreGState()
text("106", NSFont(name: "HelveticaNeue-Bold", size: 116)!, NSColor(cgColor: c(0xd86f3c))!, kern: 36, centerY: 728)
let dst = CGImageDestinationCreateWithURL(URL(fileURLWithPath: CommandLine.arguments[1]) as CFURL, "public.png" as CFString, 1, nil)!
CGImageDestinationAddImage(dst, ctx.makeImage()!, nil); CGImageDestinationFinalize(dst)
