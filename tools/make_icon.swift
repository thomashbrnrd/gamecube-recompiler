// Draws the app icon (our own artwork, no game or console marks) as a 1024x1024 PNG.
// Usage: swift tools/make_icon.swift out.png
import AppKit

let size: CGFloat = 1024
let image = NSImage(size: NSSize(width: size, height: size))
image.lockFocus()
let ctx = NSGraphicsContext.current!.cgContext

// Rounded square with a deep blue to teal gradient, as macOS icons are.
let inset: CGFloat = 100
let rect = CGRect(x: inset, y: inset, width: size - 2 * inset, height: size - 2 * inset)
let body = CGPath(roundedRect: rect, cornerWidth: 185, cornerHeight: 185, transform: nil)
ctx.saveGState()
ctx.addPath(body)
ctx.clip()
let colors = [NSColor(srgbRed: 0.10, green: 0.12, blue: 0.32, alpha: 1).cgColor,
              NSColor(srgbRed: 0.05, green: 0.45, blue: 0.55, alpha: 1).cgColor] as CFArray
let gradient = CGGradient(colorsSpace: CGColorSpaceCreateDeviceRGB(), colors: colors, locations: [0, 1])!
ctx.drawLinearGradient(gradient, start: CGPoint(x: 0, y: size), end: CGPoint(x: size, y: 0), options: [])

// A chip outline with pins: code translated for this machine.
ctx.setStrokeColor(NSColor(white: 1, alpha: 0.9).cgColor)
ctx.setLineWidth(22)
let chip = CGRect(x: 312, y: 312, width: 400, height: 400)
ctx.addPath(CGPath(roundedRect: chip, cornerWidth: 48, cornerHeight: 48, transform: nil))
ctx.strokePath()
ctx.setLineCap(.round)
for i in 0..<4 {
  let o = 372 + CGFloat(i) * 93
  for (a, b) in [(CGPoint(x: o, y: 312), CGPoint(x: o, y: 232)), (CGPoint(x: o, y: 712), CGPoint(x: o, y: 792)),
                 (CGPoint(x: 312, y: o), CGPoint(x: 232, y: o)), (CGPoint(x: 712, y: o), CGPoint(x: 792, y: o))] {
    ctx.move(to: a)
    ctx.addLine(to: b)
  }
}
ctx.strokePath()

// A play triangle inside the chip.
ctx.setFillColor(NSColor(srgbRed: 1, green: 0.78, blue: 0.30, alpha: 1).cgColor)
ctx.move(to: CGPoint(x: 450, y: 400))
ctx.addLine(to: CGPoint(x: 450, y: 624))
ctx.addLine(to: CGPoint(x: 640, y: 512))
ctx.closePath()
ctx.fillPath()
ctx.restoreGState()
image.unlockFocus()

let rep = NSBitmapImageRep(data: image.tiffRepresentation!)!
try! rep.representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: CommandLine.arguments[1]))
