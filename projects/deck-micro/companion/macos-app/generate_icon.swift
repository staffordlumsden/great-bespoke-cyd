import AppKit
import Foundation

// Renders Deck Micro's rounded 3x2 tile deck iconset into the specified directory.
let outDir = URL(fileURLWithPath: CommandLine.arguments[1], isDirectory: true)
try FileManager.default.createDirectory(at: outDir, withIntermediateDirectories: true)

func renderIcon(px: Int) -> Data {
    let s = CGFloat(px)
    let rep = NSBitmapImageRep(
        bitmapDataPlanes: nil,
        pixelsWide: px,
        pixelsHigh: px,
        bitsPerSample: 8,
        samplesPerPixel: 4,
        hasAlpha: true,
        isPlanar: false,
        colorSpaceName: .deviceRGB,
        bytesPerRow: 0,
        bitsPerPixel: 0
    )!
    NSGraphicsContext.saveGraphicsState()
    NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: rep)
    let ctx = NSGraphicsContext.current!.cgContext

    ctx.clear(CGRect(x: 0, y: 0, width: s, height: s))

    let margin = s * 0.085
    let cardRect = CGRect(x: margin, y: margin, width: s - 2 * margin, height: s - 2 * margin)
    let corner = s * 0.19
    let bgPath = CGPath(roundedRect: cardRect, cornerWidth: corner, cornerHeight: corner, transform: nil)

    // Subtle dark gradient backdrop
    ctx.saveGState()
    ctx.addPath(bgPath)
    ctx.clip()
    let cs = CGColorSpaceCreateDeviceRGB()
    let colors = [
        CGColor(red: 0.08, green: 0.11, blue: 0.15, alpha: 1.0),
        CGColor(red: 0.04, green: 0.06, blue: 0.09, alpha: 1.0),
    ] as CFArray
    let grad = CGGradient(colorsSpace: cs, colors: colors, locations: [0.0, 1.0])!
    ctx.drawLinearGradient(
        grad,
        start: CGPoint(x: s * 0.5, y: cardRect.maxY),
        end: CGPoint(x: s * 0.5, y: cardRect.minY),
        options: []
    )
    ctx.restoreGState()

    // Crisp rim border
    ctx.saveGState()
    ctx.addPath(bgPath)
    ctx.setStrokeColor(CGColor(red: 0.30, green: 0.40, blue: 0.48, alpha: 0.45))
    ctx.setLineWidth(max(1.0, s * 0.015))
    ctx.strokePath()
    ctx.restoreGState()

    // Top status bar indicator (green connected dot + subtle bar)
    let barY = cardRect.maxY - s * 0.145
    let dotR = s * 0.026
    ctx.setFillColor(CGColor(red: 0.20, green: 0.85, blue: 0.58, alpha: 1.0))
    ctx.fillEllipse(in: CGRect(x: cardRect.minX + s * 0.10, y: barY - dotR, width: dotR * 2, height: dotR * 2))

    let pillRect = CGRect(x: cardRect.maxX - s * 0.28, y: barY - s * 0.016, width: s * 0.18, height: s * 0.032)
    let pillPath = CGPath(roundedRect: pillRect, cornerWidth: pillRect.height / 2, cornerHeight: pillRect.height / 2, transform: nil)
    ctx.setFillColor(CGColor(red: 0.28, green: 0.37, blue: 0.45, alpha: 0.65))
    ctx.addPath(pillPath)
    ctx.fillPath()

    // 3x2 Deck Micro tile grid
    let cols = 3
    let rows = 2
    let padX = s * 0.10
    let padBottom = s * 0.115
    let gap = s * 0.042
    let gridTop = barY - s * 0.075
    let gridW = cardRect.width - 2 * padX
    let gridH = gridTop - (cardRect.minY + padBottom)
    let tileW = (gridW - CGFloat(cols - 1) * gap) / CGFloat(cols)
    let tileH = (gridH - CGFloat(rows - 1) * gap) / CGFloat(rows)
    let tileR = s * 0.045

    let palette: [CGColor] = [
        CGColor(red: 0.22, green: 0.74, blue: 0.97, alpha: 1.0), // sky
        CGColor(red: 0.20, green: 0.83, blue: 0.60, alpha: 1.0), // mint
        CGColor(red: 0.19, green: 0.26, blue: 0.34, alpha: 1.0), // slate
        CGColor(red: 0.19, green: 0.26, blue: 0.34, alpha: 1.0), // slate
        CGColor(red: 0.96, green: 0.62, blue: 0.04, alpha: 1.0), // amber
        CGColor(red: 0.18, green: 0.65, blue: 0.76, alpha: 1.0), // teal
    ]

    for r in 0..<rows {
        for c in 0..<cols {
            let x = cardRect.minX + padX + CGFloat(c) * (tileW + gap)
            let y = cardRect.minY + padBottom + CGFloat(rows - 1 - r) * (tileH + gap)
            let rect = CGRect(x: x, y: y, width: tileW, height: tileH)
            let path = CGPath(roundedRect: rect, cornerWidth: tileR, cornerHeight: tileR, transform: nil)
            let idx = r * cols + c
            ctx.setFillColor(palette[idx])
            ctx.addPath(path)
            ctx.fillPath()

            // Subtle inner highlight line
            ctx.setStrokeColor(CGColor(red: 1.0, green: 1.0, blue: 1.0, alpha: 0.18))
            ctx.setLineWidth(max(1.0, s * 0.008))
            ctx.addPath(path)
            ctx.strokePath()
        }
    }

    NSGraphicsContext.restoreGraphicsState()
    return rep.representation(using: .png, properties: [:])!
}

let sizes: [(String, Int)] = [
    ("icon_16x16.png", 16),
    ("icon_16x16@2x.png", 32),
    ("icon_32x32.png", 32),
    ("icon_32x32@2x.png", 64),
    ("icon_128x128.png", 128),
    ("icon_128x128@2x.png", 256),
    ("icon_256x256.png", 256),
    ("icon_256x256@2x.png", 512),
    ("icon_512x512.png", 512),
    ("icon_512x512@2x.png", 1024),
]

for (name, px) in sizes {
    try renderIcon(px: px).write(to: outDir.appendingPathComponent(name))
}
