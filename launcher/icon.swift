// Draws the app's icon, the fin of docs/index.html: swift icon.swift out.png
import AppKit

let size = 1024.0
let image = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: 1024, pixelsHigh: 1024, bitsPerSample: 8, samplesPerPixel: 4,
                             hasAlpha: true, isPlanar: false, colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: image)
NSColor(srgbRed: 0.043, green: 0.165, blue: 0.235, alpha: 1).setFill()
NSBezierPath(roundedRect: NSRect(x: 100, y: 100, width: 824, height: 824), xRadius: 185, yRadius: 185).fill()
func at(_ x: Double, _ y: Double) -> NSPoint { NSPoint(x: 100 + x * 824 / 32, y: size - 100 - y * 824 / 32) }  // 32 units, y down
let fin = NSBezierPath()
fin.move(to: at(7, 24))
fin.curve(to: at(25, 6), controlPoint1: at(10, 13), controlPoint2: at(16, 7))
fin.curve(to: at(24, 24), controlPoint1: at(21, 11), controlPoint2: at(21, 17))
fin.close()
NSColor(srgbRed: 0.373, green: 0.878, blue: 0.816, alpha: 1).setFill()
fin.fill()
try image.representation(using: .png, properties: [:])!.write(to: URL(filePath: CommandLine.arguments[1]))
