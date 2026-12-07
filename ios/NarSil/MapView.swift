import SwiftUI
import UIKit

/// Lets the UI ask the map view for things only it can do (the overview).
@MainActor
final class MapHandle {
    fileprivate weak var view: MapUIView?
    func toggleOverview() { view?.toggleOverview() }
}

/// Native, zoomable map of the whole level, drawn from the game's own glyphs or MicroChasm tiles (MapView.kt).
///  - tap an adjacent grid: step there; tap a distant one: ghost path, tap again to go
///  - long press: describe the grid
///  - swipe: by option, pan the map, or one step or a run; always answers aim and direction prompts
///  - pinch: zoom; two-finger drag: pan (the camera follows the player again once they move)
struct MapView: UIViewRepresentable {
    @ObservedObject var game: GameState
    let handle: MapHandle
    var swipeMode: Int
    var tiles: Bool
    var tileset: String
    var itemScale: Double
    var padShown: Bool

    func makeUIView(context: Context) -> MapUIView {
        let v = MapUIView(game: game)
        handle.view = v
        return v
    }

    func updateUIView(_ v: MapUIView, context: Context) {
        v.swipeMode = SwipeMode(rawValue: swipeMode) ?? .step
        v.tilesWanted = tiles
        v.tileset = tileset
        v.itemScale = CGFloat(itemScale)
        v.padShown = padShown
        v.mapChanged()
    }
}

@MainActor
final class MapUIView: UIView {
    private let game: GameState
    private let painter = GlyphPainter()
    var swipeMode = SwipeMode.step
    /// With the d-pad on, a direction prompt is shown on its keys, not on the map.
    var padShown = false { didSet { if oldValue != padShown { setNeedsDisplay() } } }
    var tilesWanted = false { didSet { if oldValue != tilesWanted { setNeedsDisplay() } } }

    var itemScale: CGFloat = 1 { didSet { if oldValue != itemScale { setNeedsDisplay() } } }
    var tileset = "" {
        didSet {
            guard oldValue != tileset else { return }
            tileSheet = Tilesets.load(tileset)
            autotiles = Tilesets.autotiles(tileset)
            tileCache.removeAll()
            haloCache.removeAll()
            rageSheet = makeRageSheet()
            setNeedsDisplay()
        }
    }
    private var tileSheet: UIImage?
    private var tileCache = [Int: UIImage]()
    fileprivate var haloCache = [Int: UIImage]()
    fileprivate var autotiles = [String: (tile: Int, variants: Int)]()
    fileprivate var ticking = false
    fileprivate var tickPending = false
    fileprivate var curMap = [Int32](), curW = 0, curH = 0
    fileprivate let defaults = UserDefaults.standard
    /// The sheet tinted as Sil-Q tints it while the player rages: each pixel's luma becomes (1, 0.3, 0.3) of it.
    private var rageSheet: CGImage?
    private func makeRageSheet() -> CGImage? {
        guard let src = tileSheet?.cgImage else { return nil }
        let w = src.width, h = src.height
        guard let ctx = CGContext(data: nil, width: w, height: h, bitsPerComponent: 8, bytesPerRow: 4 * w,
                                  space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue),
              let data = ctx.data else { return nil }
        ctx.draw(src, in: CGRect(x: 0, y: 0, width: w, height: h))
        let px = data.bindMemory(to: UInt8.self, capacity: 4 * w * h)
        for i in stride(from: 0, to: 4 * w * h, by: 4) {
            let luma = min(255, (299 * Int(px[i]) + 587 * Int(px[i + 1]) + 114 * Int(px[i + 2])) / 1000)
            px[i] = UInt8(luma)
            px[i + 1] = UInt8(luma * 3 / 10)
            px[i + 2] = UInt8(luma * 3 / 10)
        }
        return ctx.makeImage()
    }
    fileprivate var animTime: Double = 0
    private var tilePx: CGFloat { CGFloat((tileSheet?.cgImage?.width ?? 512) / 32) }
    private var tilesOn: Bool { tilesWanted && tileSheet != nil }
    private var cellW: CGFloat { tilesOn ? painter.cellH : painter.cellW }
    private var cellH: CGFloat { painter.cellH }

    private static let defaultCell: CGFloat = 22, minCell: CGFloat = 8, maxCell: CGFloat = 64
    private var cellHeight = MapUIView.defaultCell { didSet { cellHeight = min(max(cellHeight, minCellLimit), Self.maxCell); painter.setCellHeight(cellHeight) } }
    private var minCellLimit = MapUIView.minCell
    private var overviewFrom: CGFloat?

    /// Grid coordinate shown at the view centre.
    private var camX: CGFloat = 0, camY: CGFloat = 0
    private var followPlayer = true
    private var lastPlayer: Point?
    private var selected: Point?
    private var pinchStart: CGFloat = 0
    private var panFocus = CGPoint.zero

    private var meta: [Int32] { game.meta }
    private var mapW: Int { Int(meta[NB.META_WIDTH]) }
    private var mapH: Int { Int(meta[NB.META_HEIGHT]) }
    private var player: Point { Point(x: Int(meta[NB.META_PLAYER_X]), y: Int(meta[NB.META_PLAYER_Y])) }

    init(game: GameState) {
        self.game = game
        super.init(frame: .zero)
        backgroundColor = .black
        isOpaque = true
        isAccessibilityElement = true
        accessibilityLabel = "Dungeon map. Tap a square to preview the path, tap it again to walk there. Long-press to describe what is there."
        clipsToBounds = true
        contentMode = .redraw
        painter.setCellHeight(cellHeight)

        let tap = UITapGestureRecognizer(target: self, action: #selector(tapped(_:)))
        let long = UILongPressGestureRecognizer(target: self, action: #selector(pressed(_:)))
        let swipe = UIPanGestureRecognizer(target: self, action: #selector(swiped(_:)))
        swipe.maximumNumberOfTouches = 1
        let drag = UIPanGestureRecognizer(target: self, action: #selector(dragged(_:)))
        drag.minimumNumberOfTouches = 2
        let pinch = UIPinchGestureRecognizer(target: self, action: #selector(pinched(_:)))
        [tap, long, swipe, drag, pinch].forEach(addGestureRecognizer)
    }
    required init?(coder: NSCoder) { fatalError("not used") }

    // MARK: camera

    func toggleOverview() {
        if let from = overviewFrom { endOverview(from); return }
        guard mapW > 0, mapH > 0, bounds.width > 0, cellH > 0 else { return }
        overviewFrom = cellHeight
        let aspect = cellW / cellH
        let fit = min(bounds.height / CGFloat(mapH), bounds.width / (CGFloat(mapW) * aspect))
        minCellLimit = min(Self.minCell, fit)
        cellHeight = fit
        followPlayer = false
        camX = CGFloat(mapW) / 2
        camY = CGFloat(mapH) / 2
        setNeedsDisplay()
    }

    private func endOverview(_ from: CGFloat) {
        overviewFrom = nil
        minCellLimit = Self.minCell
        cellHeight = from
        followPlayer = true
        keepPlayerInView(snap: true)
        setNeedsDisplay()
    }

    /// The tracked foe as last drawn, and a brief red fill on its square when its health drops (no animation: on, then off).
    private var lastFoe: Foe?
    private var flash: Point?
    private static let flashFill = UIColor(red: 1, green: 60 / 255, blue: 50 / 255, alpha: 0.45)

    private func noteFoe() {
        let f = game.status.foe, was = lastFoe
        lastFoe = f
        guard let f, let was, f.name == was.name, f.healthPct < was.healthPct else { return }
        let cell = Point(x: f.x, y: f.y)
        flash = cell
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.18) { [weak self] in
            if self?.flash == cell { self?.flash = nil; self?.setNeedsDisplay() }
        }
    }

    /// Called whenever the game published a new map, path or prompt.
    func mapChanged() {
        noteFoe()
        painter.setPalette(game.palette)
        if let from = overviewFrom, let last = lastPlayer, player != last { endOverview(from) }
        if player != lastPlayer {
            let first = lastPlayer == nil
            lastPlayer = player
            followPlayer = true
            if selected == player { selected = nil }
            keepPlayerInView(snap: first)
        }
        setNeedsDisplay()
    }

    /// Recentre when the player leaves the middle half of the view (always, with `snap`).
    private func keepPlayerInView(snap: Bool) {
        guard followPlayer, cellW > 0, bounds.width > 0 else { return }
        let p = player
        let halfW = bounds.width / cellW / 2, halfH = bounds.height / cellH / 2
        let outside = abs(CGFloat(p.x) + 0.5 - camX) > halfW * 0.5 || abs(CGFloat(p.y) + 0.5 - camY) > halfH * 0.5
        if outside || snap { camX = CGFloat(p.x) + 0.5; camY = CGFloat(p.y) + 0.5 }
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        keepPlayerInView(snap: true)
    }

    private var originX: CGFloat { bounds.width / 2 - camX * cellW }
    private var originY: CGFloat { bounds.height / 2 - camY * cellH }

    private func grid(at p: CGPoint) -> Point? {
        let x = Int(floor((p.x - originX) / cellW)), y = Int(floor((p.y - originY) / cellH))
        return (0..<mapW).contains(x) && (0..<mapH).contains(y) ? Point(x: x, y: y) : nil
    }

    // MARK: drawing

    private func cellRect(_ x: Int, _ y: Int, ox: CGFloat, oy: CGFloat) -> CGRect {
        CGRect(x: ox + CGFloat(x) * cellW, y: oy + CGFloat(y) * cellH, width: cellW, height: cellH)
    }

    override func draw(_ rect: CGRect) {
        guard let ctx = UIGraphicsGetCurrentContext() else { return }
        ctx.setFillColor(UIColor.black.cgColor)
        ctx.fill(bounds)
        let w = mapW, h = mapH
        guard w > 0, h > 0, !game.palette.isEmpty, game.map.count >= NB.MAP_CELL_INTS * w * h else { return }
        let cw = cellW, ch = cellH, ox = originX, oy = originY
        let x0 = max(0, Int(floor(-ox / cw))), y0 = max(0, Int(floor(-oy / ch)))
        let x1 = min(w - 1, Int(floor((bounds.width - ox) / cw))), y1 = min(h - 1, Int(floor((bounds.height - oy) / ch)))
        guard x0 <= x1, y0 <= y1 else { return }
        let map = game.map
        let sheet = tilesOn
        ticking = false
        curMap = map; curW = w; curH = h
        animTime = CACurrentMediaTime()
        ctx.interpolationQuality = tilePx > 16 && tileset != "iron-and-ash" && tileset != "elven-manuscript" && tileset != "spirit-haunted" ? .default : .none
        for y in y0...y1 {
            for x in x0...x1 {
                let i = NB.MAP_CELL_INTS * (y * w + x)
                let tile = Int(map[i + 2])
                if sheet && tile >= 0 {
                    drawCell(ctx, x, y, tile: tile, bg: Int(map[i + 3]), flags: Int(map[i + 4]), r: cellRect(x, y, ox: ox, oy: oy))
                } else {
                    let effect = (Int(map[i + 1]) >> 16) & (NB.CELL_ANIM | NB.CELL_TRAIL | NB.CELL_MARK)
                    if effect != 0 { drawEffect(ctx, effect: effect, attr: Int(map[i + 1]) & 0xFF, bgTile: Int(map[i + 3]), sheet: sheet, in: cellRect(x, y, ox: ox, oy: oy)) }
                    painter.drawCell(ctx, x: ox + CGFloat(x) * cw, y: oy + CGFloat(y) * ch, glyph: Int(map[i]), attr: Int(map[i + 1]) & 0xFFFF)
                }
            }
        }
        drawOverlays(ctx, ox: ox, oy: oy)
        if ticking && !tickPending {
            tickPending = true
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.1) { [weak self] in self?.tickPending = false; self?.setNeedsDisplay() }
        }
    }

    /// A spell, missile or hit mark in flight: the terrain beneath (tile mode), and a soft glow in the effect's colour behind its glyph.
    private func drawEffect(_ ctx: CGContext, effect: Int, attr: Int, bgTile: Int, sheet: Bool, in r: CGRect) {
        if sheet && bgTile >= 0 { drawTile(bgTile, in: r) }
        if effect & NB.CELL_MARK != 0 { return }
        let head = effect & NB.CELL_ANIM != 0
        let rgb = game.colour(attr % 32)
        ctx.setFillColor(UIColor(red: CGFloat((rgb >> 16) & 0xFF) / 255, green: CGFloat((rgb >> 8) & 0xFF) / 255, blue: CGFloat(rgb & 0xFF) / 255, alpha: head ? 0.59 : 0.24).cgColor)
        let d = min(r.width, r.height) * (head ? 1.2 : 0.8)
        ctx.fillEllipse(in: CGRect(x: r.midX - d / 2, y: r.midY - d / 2, width: d, height: d))
    }

    /// The tile `t` ((row << 8) | column on the sheet) as an image; `rage` takes it from the red-tinted sheet.
    private func baseTile(_ t: Int, rage: Bool) -> UIImage? {
        guard t >= 0, let sheet = rage ? (rageSheet ?? tileSheet?.cgImage) : tileSheet?.cgImage else { return nil }
        let key = rage ? t | (1 << 20) : t
        if let cached = tileCache[key] { return cached }
        let src = CGRect(x: CGFloat(t & 0xFF) * tilePx, y: CGFloat(t >> 8) * tilePx, width: tilePx, height: tilePx)
        guard let part = sheet.cropping(to: src) else { return nil }
        let image = UIImage(cgImage: part)
        tileCache[key] = image
        return image
    }

    /// Draws a tile, optionally multiplied by a colour (`tint`, keyed so the result is cached), rotated by quarter turns and flipped.
    typealias Tint = (key: Int, colour: UIColor, lift: UIColor?)
    fileprivate func drawTile(_ t: Int, in r: CGRect, rage: Bool = false, tint: Tint? = nil, turns: Int = 0, flip: Bool = false) {
        guard var image = baseTile(t, rage: rage) else { return }
        if let tint {
            let key = (rage ? t | (1 << 20) : t) | ((tint.key + 1) << 21)
            if let cached = tileCache[key] { image = cached } else {
                let base = image
                let fmt = UIGraphicsImageRendererFormat(); fmt.scale = 1; fmt.opaque = false
                let box = CGRect(origin: .zero, size: base.size)
                image = UIGraphicsImageRenderer(size: base.size, format: fmt).image { rc in
                    base.draw(in: box)
                    rc.cgContext.setBlendMode(.multiply)
                    rc.cgContext.setFillColor(tint.colour.cgColor)
                    rc.cgContext.fill(box)
                    if let lift = tint.lift {
                        rc.cgContext.setBlendMode(.plusLighter); rc.cgContext.setFillColor(lift.cgColor); rc.cgContext.fill(box)
                    }
                    base.draw(in: box, blendMode: .destinationIn, alpha: 1)
                }
                if tileCache.count > 6000 { tileCache.removeAll() }
                tileCache[key] = image
            }
        }
        guard turns != 0 || flip, let ctx = UIGraphicsGetCurrentContext() else { image.draw(in: r); return }
        ctx.saveGState()
        ctx.translateBy(x: r.midX, y: r.midY)
        ctx.rotate(by: CGFloat(turns) * .pi / 2)
        if flip { ctx.scaleBy(x: -1, y: 1) }
        image.draw(in: CGRect(x: -r.width / 2, y: -r.height / 2, width: r.width, height: r.height))
        ctx.restoreGState()
    }

    private static let pathFill = UIColor(red: 1, green: 200 / 255, blue: 60 / 255, alpha: 90 / 255)
    private static let gold = UIColor(red: 1, green: 200 / 255, blue: 60 / 255, alpha: 1)
    private static let ring = UIColor(red: 1, green: 90 / 255, blue: 80 / 255, alpha: 1)
    private static let you = UIColor(red: 120 / 255, green: 200 / 255, blue: 1, alpha: 140 / 255)

    private func drawOverlays(_ ctx: CGContext, ox: CGFloat, oy: CGFloat) {
        func fill(_ c: UIColor, _ x: Int, _ y: Int) { ctx.setFillColor(c.cgColor); ctx.fill(cellRect(x, y, ox: ox, oy: oy)) }
        func outline(_ c: UIColor, _ x: Int, _ y: Int, width: CGFloat = 2) {
            ctx.setStrokeColor(c.cgColor); ctx.setLineWidth(width); ctx.stroke(cellRect(x, y, ox: ox, oy: oy))
        }
        let prompt = game.prompt
        if case .aim(let aim)? = prompt {
            for t in aim.targets {
                ctx.setStrokeColor(Self.ring.withAlphaComponent(t.inRange ? 1 : 0.35).cgColor)
                ctx.setLineWidth(2.5)
                ctx.strokeEllipse(in: cellRect(t.x, t.y, ox: ox, oy: oy).insetBy(dx: -2, dy: -2))
            }
            if let c = aim.current { outline(Self.gold, c.x, c.y) }
        } else if case .direction(let d)? = prompt {
            if !padShown {
                let p = player
                for dy in -1...1 {
                    for dx in -1...1 where !(dx == 0 && dy == 0 && !d.allowHere) { outline(Self.gold, p.x + dx, p.y + dy) }
                }
                d.neighbours.forEach { fill(Self.pathFill, $0.x, $0.y) }
            }
        } else {
            for k in stride(from: 1, to: game.pathPairs, by: 1) {
                let p = game.pathPoint(k)
                fill(Self.pathFill, p.x, p.y)
            }
            if let s = selected { outline(Self.gold, s.x, s.y) }
            /* The current target, between shots. */
            let tx = Int(meta[NB.META_TARGET_X]), ty = Int(meta[NB.META_TARGET_Y])
            if tx >= 0 {
                if mapAnim { drawReticle(ctx, cellRect(tx, ty, ox: ox, oy: oy)) } else { outline(Self.gold, tx, ty) }
            }
        }
        if let f = flash { fill(Self.flashFill, f.x, f.y) }
        if !(mapAnim && tilesOn) { outline(Self.you, player.x, player.y, width: 1.5) }
    }

    // MARK: gestures

    private func select(_ g: Point?) {
        selected = g
        if let g { Native.requestPreview(x: g.x, y: g.y) } else { Native.clearPreview() }
        setNeedsDisplay()
    }

    private func moreWaiting() -> Bool {
        !game.atPrompt && game.prompt == nil && game.topLine.contains("-more-")
    }

    @objc private func tapped(_ r: UITapGestureRecognizer) {
        guard r.state == .ended, let g = grid(at: r.location(in: self)) else { return }
        switch game.prompt {
        case .aim?:
            Trace.log("map.tap", ("kind", "aim"))
            Native.answer(Direction.aimAt(x: g.x, y: g.y))
            return
        case .direction(let d)?:
            Trace.log("map.tap", ("kind", "direction"))
            let dx = g.x - player.x, dy = g.y - player.y
            if abs(dx) <= 1 && abs(dy) <= 1 && (dx != 0 || dy != 0 || d.allowHere) { Native.answer(Direction.keypad(dx: dx, dy: dy)) }
            return
        default: break
        }
        /* In a fight -more- comes often and the eyes are on the map: any tap continues. */
        if moreWaiting() { Trace.log("more.tap", ("via", "map")); Native.pushKey(Keys.enter); return }
        guard game.atPrompt else { return }
        let p = player
        let adjacent = abs(g.x - p.x) <= 1 && abs(g.y - p.y) <= 1 && g != p
        let dist = max(abs(g.x - p.x), abs(g.y - p.y))
        if adjacent {
            Trace.log("map.tap", ("kind", "step"))
            select(nil)
            Native.requestTravel(x: g.x, y: g.y)
        } else if g == selected {
            Trace.log("map.tap", ("kind", "go"), ("dist", dist))
            selected = nil
            Native.requestTravel(x: g.x, y: g.y)
        } else {
            Trace.log("map.tap", ("kind", "preview"), ("dist", dist))
            select(g)
        }
    }

    /// Long press: describe what is there (monster recall, objects, terrain).
    @objc private func pressed(_ r: UILongPressGestureRecognizer) {
        guard r.state == .began, game.prompt == nil || !isAimingOrDirecting, let g = grid(at: r.location(in: self)) else { return }
        UIImpactFeedbackGenerator(style: .medium).impactOccurred()
        Trace.log("map.hold", ("kind", "inspect"))
        Native.requestInspect(x: g.x, y: g.y)
    }

    private var isAimingOrDirecting: Bool {
        switch game.prompt {
        case .aim?, .direction?: return true
        default: return false
        }
    }

    /// Pan mode drags the map with one finger, except while a swipe answers a prompt.
    @objc private func swiped(_ r: UIPanGestureRecognizer) {
        if swipeMode == .pan && !isAimingOrDirecting {
            if r.state == .began { Trace.log("map.swipe", ("kind", "pan")) }
            dragged(r)
            return
        }
        guard r.state == .ended else { return }
        let t = r.translation(in: self)
        guard hypot(t.x, t.y) >= 2 * cellW else { return }
        let dir = Direction.octantToDir[Direction.octant(dx: t.x, dy: t.y)]
        let run = swipeMode == .run
        Trace.log("map.swipe", ("kind", isAimingOrDirecting ? "answer" : (game.atPrompt && game.prompt == nil ? (run ? "run" : "step") : "none")))
        if isAimingOrDirecting {
            Native.answer(dir)
        } else if game.atPrompt && game.prompt == nil {
            Native.requestMove(dir, run: run)
        }
    }

    @objc private func pinched(_ r: UIPinchGestureRecognizer) {
        switch r.state {
        case .began: pinchStart = cellHeight
        case .changed:
            cellHeight = pinchStart * r.scale
            setNeedsDisplay()
        default: break
        }
    }

    @objc private func dragged(_ r: UIPanGestureRecognizer) {
        switch r.state {
        case .began: panFocus = r.location(in: self)
        case .changed:
            let f = r.location(in: self)
            followPlayer = false
            camX -= (f.x - panFocus.x) / cellW
            camY -= (f.y - panFocus.y) / cellH
            panFocus = f
            setNeedsDisplay()
        default: break
        }
    }
}


// MARK: tile effects (see MapView.kt): glow, variation, light, sparkle, reticle, chasm

extension MapUIView {
    fileprivate var monsterGlow: CGFloat { defaults.object(forKey: "monsterGlow") == nil ? 0.6 : CGFloat(defaults.double(forKey: "monsterGlow")) }
    fileprivate func option(_ key: String) -> Bool { defaults.object(forKey: key) == nil ? true : defaults.bool(forKey: key) }
    fileprivate var mapAnim: Bool { option("mapAnim") }

    fileprivate func cellHash(_ x: Int, _ y: Int) -> Int {
        var h = UInt32(truncatingIfNeeded: x) &* 0x9E3779B1 ^ UInt32(truncatingIfNeeded: y) &* 0x2c1b3c6d
        h = (h ^ (h >> 15)) &* 0x2c1b3c6d
        return Int((h ^ (h >> 13)) & 0x7fffffff)
    }

    /// The colour multiplier for a variant shade (0-3, 4 = none), a light index (0-5 seen, 6 remembered, 7 off) and a flicker step (0-5).
    fileprivate func tint(variant v: Int, light l: Int, flicker fl: Int) -> MapUIView.Tint? {
        if v == 4 && l == 7 { return nil }
        let base = v == 4 ? 1.0 : (255.0 - Double(v) * 7) / 255
        let glow = defaults.object(forKey: "torchGlow") == nil ? 0.5 : defaults.double(forKey: "torchGlow")
        var (r, g, b) = (1.0, 1.0, 1.0)
        let strength = (defaults.object(forKey: "lightStrength") == nil ? 0.6 : defaults.double(forKey: "lightStrength")).rounded(toPlaces: 20)
        func ease(_ f: Double) -> Double { 1 - strength * (1 - f) }
        if l == 6 { (r, g, b) = (ease(0.34), ease(0.36), ease(0.48)) } else if l < 6 {
            let f = ease([0.30, 0.50, 0.75, 1.0][min(l, 3)]) * (l >= 1 && l <= 3 && fl < 6 ? 0.95 + 0.01 * Double(fl) : 1)
            let warm = Double(min(l, 3)) / 3
            (r, g, b) = (f, f * (1 - 0.08 * warm), f * (1 - 0.28 * warm))
        }
        let lift = fl < 6 && l >= 1 && l <= 5 ? glow * Double(min(l, 3)) / 3 * (0.82 + 0.036 * Double(fl)) : 0
        let liftColour = lift > 0 ? UIColor(red: 70 / 255 * lift, green: 42 / 255 * lift, blue: 14 / 255 * lift, alpha: 1) : nil
        return ((v * 8 + l) * 7 + fl + 512 * Int(strength * 20) + 16384 * Int(glow * 20), UIColor(red: min(1, base * r), green: min(1, base * g), blue: min(1, base * b), alpha: 1), liftColour)
    }

    fileprivate func lightIndex(_ flags: Int) -> Int {
        if !option("lightShade") { return 7 }
        if flags & NB.TILE_SEEN == 0 { return 6 }
        return min(5, (flags >> NB.TILE_LIGHT_SHIFT) & 7)
    }

    fileprivate func filter(variant v: Int, flags: Int, _ x: Int, _ y: Int) -> MapUIView.Tint? {
        var fl = 6
        if flags & NB.TILE_TORCH != 0 && mapAnim {
            ticking = true
            let ph = Double(x) * 0.3 + Double(y) * 0.22 + Double(cellHash(x, y) & 0xff) * 0.002
            fl = max(0, min(5, Int((sin(animTime * 1.7 + ph) * 0.65 + sin(animTime * 2.9 + ph * 1.5) * 0.35 + 1) * 2.5)))
        }
        return tint(variant: v, light: lightIndex(flags), flicker: fl)
    }

    fileprivate func groundTile(_ x: Int, _ y: Int) -> Int {
        guard x >= 0, y >= 0, x < curW, y < curH else { return -1 }
        let i = NB.MAP_CELL_INTS * (y * curW + x)
        let tile = Int(curMap[i + 2]), bg = Int(curMap[i + 3]), flags = Int(curMap[i + 4])
        guard tile >= 0, flags & NB.TILE_CHASM == 0 else { return -1 }
        return bg >= 0 && flags & (NB.TILE_MON | NB.TILE_ITEM) != 0 ? bg : tile
    }
    fileprivate func solidAt(_ x: Int, _ y: Int) -> Bool { groundTile(x, y) >= 0 }

    /// A soft glow in the shape of the tile's own silhouette, cached per tile and colour.
    fileprivate func halo(_ t: Int, rgb: UInt32) -> UIImage? {
        let key = t | Int(rgb) << 16
        if let h = haloCache[key] { return h }
        guard let base = baseTile(t, rage: false) else { return nil }
        let px = base.size.width, pad = max(2, (px / 6).rounded())
        let size = CGSize(width: px + 2 * pad, height: px + 2 * pad)
        let fmt = UIGraphicsImageRendererFormat(); fmt.scale = 1; fmt.opaque = false
        let colour = UIColor(red: CGFloat((rgb >> 16) & 0xFF) / 255, green: CGFloat((rgb >> 8) & 0xFF) / 255, blue: CGFloat(rgb & 0xFF) / 255, alpha: 1)
        let flat = UIGraphicsImageRenderer(size: base.size, format: fmt).image { rc in
            base.draw(at: .zero)
            rc.cgContext.setBlendMode(.sourceIn); rc.cgContext.setFillColor(colour.cgColor); rc.cgContext.fill(CGRect(origin: .zero, size: base.size))
        }
        let glow = UIGraphicsImageRenderer(size: size, format: fmt).image { _ in
            for ring in 1...4 {
                for k in 0..<12 {
                    let a = Double(k) / 12 * 2 * .pi, d = Double(ring) * Double(pad) / 4
                    flat.draw(at: CGPoint(x: Double(pad) + cos(a) * d, y: Double(pad) + sin(a) * d), blendMode: .normal, alpha: 0.5 / CGFloat(ring))
                }
            }
        }
        haloCache[key] = glow
        return glow
    }

    fileprivate func drawHalo(_ t: Int, in r: CGRect, rgb: UInt32 = 0xFFE6B4, pulse: Bool = false) {
        let g = monsterGlow
        guard g > 0, t >= 0, let glow = halo(t, rgb: rgb) else { return }
        var strength = min(1, g * 1.2)
        if pulse && mapAnim { ticking = true; strength *= 0.6 + 0.4 * CGFloat(sin(animTime * 4.5)) }
        let grow = r.width * (glow.size.width - tilePxF) / 2 / tilePxF
        let box = r.insetBy(dx: -grow, dy: -grow)
        glow.draw(in: box, blendMode: .normal, alpha: strength)
        glow.draw(in: box, blendMode: .normal, alpha: strength)
    }
    fileprivate var tilePxF: CGFloat { CGFloat((tileSheet?.cgImage?.width ?? 512) / 32) }

    fileprivate func drawStars(_ ctx: CGContext, _ x: Int, _ y: Int, count: Int, in r: CGRect) {
        for k in 0..<count {
            let period = 1.5 + 0.45 * Double(k)
            let t = animTime / period + Double(cellHash(x, y * 3 + k) & 0xff) / 255
            let cycle = floor(t), frac = (t - cycle) / 0.35
            if frac >= 1 { continue }
            let a = sin(frac * .pi)
            let hk = cellHash(x * 31 + k, Int(truncatingIfNeeded: y * 17 + Int(cycle) * 7919 + k))
            let px = r.minX + r.width * (0.15 + 0.7 * CGFloat(hk & 0xff) / 255)
            let py = r.minY + r.width * (0.15 + 0.7 * CGFloat((hk >> 8) & 0xff) / 255)
            let len = r.width * (0.07 + 0.07 * CGFloat((hk >> 16) & 3) / 3) * CGFloat(a)
            ctx.setStrokeColor(UIColor(red: 1, green: 0.98, blue: 0.82, alpha: CGFloat(a)).cgColor)
            ctx.setLineWidth(1.5); ctx.setLineCap(.round)
            ctx.move(to: CGPoint(x: px - len, y: py)); ctx.addLine(to: CGPoint(x: px + len, y: py))
            ctx.move(to: CGPoint(x: px, y: py - len)); ctx.addLine(to: CGPoint(x: px, y: py + len))
            ctx.strokePath()
        }
    }

    fileprivate func drawReticle(_ ctx: CGContext, _ cell: CGRect) {
        ticking = true
        let s = 0.5 + 0.5 * sin(animTime * 4)
        let green = UIColor(red: 90 / 255, green: 1, blue: 120 / 255, alpha: 1)
        ctx.setFillColor(green.withAlphaComponent(CGFloat(0.08 + 0.2 * s)).cgColor); ctx.fill(cell)
        let inset = cell.width * CGFloat(0.02 + 0.05 * s), len = cell.width * 0.28
        let r = cell.insetBy(dx: inset, dy: inset)
        ctx.setStrokeColor(green.withAlphaComponent(CGFloat(0.6 + 0.4 * s)).cgColor)
        ctx.setLineWidth(2.5); ctx.setLineCap(.round)
        for (px, py, dx, dy) in [(r.minX, r.minY, 1.0, 1.0), (r.maxX, r.minY, -1.0, 1.0), (r.minX, r.maxY, 1.0, -1.0), (r.maxX, r.maxY, -1.0, -1.0)] {
            ctx.move(to: CGPoint(x: px, y: py)); ctx.addLine(to: CGPoint(x: px + CGFloat(dx) * len, y: py))
            ctx.move(to: CGPoint(x: px, y: py)); ctx.addLine(to: CGPoint(x: px, y: py + CGFloat(dy) * len))
        }
        ctx.strokePath()
    }

    /// Terrain with a stable per-cell variation: floors rotate and flip, walls flip; both shade slightly.
    fileprivate func drawVaried(_ ctx: CGContext, _ t: Int, _ x: Int, _ y: Int, kind: Int, flags: Int, rage: Bool, in r: CGRect) {
        if kind & NB.TILE_CHASM != 0 { drawChasm(ctx, x, y, flags: flags, in: r); return }
        if kind == 0 || !option("tileVariants") { drawTile(t, in: r, rage: rage, tint: filter(variant: 4, flags: flags, x, y)); return }
        let h = cellHash(x, y)
        drawTile(t, in: r, rage: rage, tint: filter(variant: (h >> 3) & 3, flags: flags, x, y),
                 turns: kind & NB.TILE_FLOOR != 0 ? h & 3 : 0, flip: (h >> 2) & 1 != 0)
    }

    fileprivate func drawCell(_ ctx: CGContext, _ x: Int, _ y: Int, tile: Int, bg: Int, flags: Int, r: CGRect) {
        let rage = flags & NB.TILE_RAGE != 0
        let vary = flags & (NB.TILE_FLOOR | NB.TILE_WALL | NB.TILE_CHASM)
        let plain = bg < 0 || bg == tile
        let overlay = flags & (NB.TILE_MON | NB.TILE_ITEM) != 0
        let animated = mapAnim
        if !plain { drawVaried(ctx, bg, x, y, kind: vary, flags: flags, rage: rage, in: r) }
        else if vary != 0 && !overlay { drawVaried(ctx, tile, x, y, kind: vary, flags: flags, rage: rage, in: r) }
        if flags & NB.TILE_MON != 0 {
            let isPlayer = x == Int(meta[NB.META_PLAYER_X]) && y == Int(meta[NB.META_PLAYER_Y])
            if isPlayer && animated { drawHalo(tile, in: r, rgb: 0xFFC832, pulse: true) }
            else if flags & NB.TILE_ALERT != 0 && animated { drawHalo(tile, in: r, rgb: 0xFF5040, pulse: true) }
            else { drawHalo(tile, in: r) }
        }
        if flags & NB.TILE_ITEM != 0 {
            let s = itemScale
            let box = r.insetBy(dx: r.width * (1 - s) / 2, dy: r.height * (1 - s) / 2)
            drawHalo(tile, in: box)
            drawTile(tile, in: box, rage: rage, tint: filter(variant: 4, flags: flags, x, y))
            if flags & NB.TILE_SPARKLE != 0 && animated { ticking = true; drawStars(ctx, x, y, count: 4, in: box) }
        } else if !(plain && vary != 0) {
            drawTile(tile, in: r, rage: rage, tint: flags & NB.TILE_MON == 0 ? filter(variant: 4, flags: flags, x, y) : nil)
        }
        if flags & NB.TILE_ALERT != 0 && !animated { drawTile(Int(meta[NB.META_TILE_ALERT]), in: r, rage: rage) }
        if flags & NB.TILE_GLOW != 0 {
            if animated {
                ticking = true
                let ph = Double(cellHash(x, y) & 0xff) / 255 * 6.283
                if let img = baseTile(Int(meta[NB.META_TILE_GLOW]), rage: rage) { img.draw(in: r, blendMode: .normal, alpha: CGFloat((170 + 85 * sin(animTime * 3 + ph)) / 255)) }
                drawStars(ctx, x, y, count: 3, in: r)
            } else { drawTile(Int(meta[NB.META_TILE_GLOW]), in: r, rage: rage) }
        }
    }

    /// A chasm cell: the set's own connecting pieces when it has them, else a black void with a stepped stone lip.
    fileprivate func drawChasm(_ ctx: CGContext, _ x: Int, _ y: Int, flags: Int, in r: CGRect) {
        let n = solidAt(x, y - 1), e = solidAt(x + 1, y), s = solidAt(x, y + 1), w = solidAt(x - 1, y)
        let tintValue = filter(variant: 4, flags: flags, x, y)
        if let void = autotiles["chasm:void"], autotiles["chasm:edge"] != nil {
            func at(_ name: String, _ turns: Int, hash: Int = 0) {
                guard let p = autotiles["chasm:\(name)"] else { return }
                drawTile(p.tile + (p.variants > 1 ? hash % p.variants : 0), in: r, tint: tintValue, turns: turns)
            }
            switch [n, e, s, w].filter({ $0 }).count {
            case 0:
                let near = (-2...2).contains { dy in (-2...2).contains { dx in solidAt(x + dx, y + dy) } }
                if !near, autotiles["chasm:deep"] != nil { at("deep", 0) } else { drawTile(void.tile + (void.variants > 1 ? cellHash(x, y) % void.variants : 0), in: r, tint: tintValue) }
                if solidAt(x - 1, y - 1) { at("nub", 0) }
                if solidAt(x + 1, y - 1) { at("nub", 1) }
                if solidAt(x + 1, y + 1) { at("nub", 2) }
                if solidAt(x - 1, y + 1) { at("nub", 3) }
            case 1: at("edge", n ? 0 : e ? 1 : s ? 2 : 3)
            case 2:
                if n == s { at("corridor", 0) } else if e == w { at("corridor", 1) }
                else { at("corner", n && w ? 0 : n && e ? 1 : e && s ? 2 : 3) }
            case 3: at("peninsula", !s ? 0 : !w ? 1 : !n ? 2 : 3)
            default: at("pit", 0)
            }
            return
        }
        ctx.setFillColor(UIColor(red: 9 / 255, green: 8 / 255, blue: 14 / 255, alpha: 1).cgColor); ctx.fill(r)
        let u = r.width / 16
        let lip = UIColor(red: 70 / 255, green: 52 / 255, blue: 46 / 255, alpha: 1), hi = UIColor(red: 112 / 255, green: 86 / 255, blue: 72 / 255, alpha: 1)
        func band(_ side: Int, _ i: Int, _ d: Int) -> CGRect {
            let off = CGFloat(d) * u
            switch side {
            case 0: return CGRect(x: r.minX + CGFloat(i) * u, y: r.minY + off, width: u, height: u)
            case 1: return CGRect(x: r.minX + CGFloat(i) * u, y: r.maxY - u - off, width: u, height: u)
            case 2: return CGRect(x: r.minX + off, y: r.minY + CGFloat(i) * u, width: u, height: u)
            default: return CGRect(x: r.maxX - u - off, y: r.minY + CGFloat(i) * u, width: u, height: u)
            }
        }
        for (side, present) in [n, s, w, e].enumerated() where present {
            for i in 0..<16 {
                let depth = 1 + cellHash(x * 16 + i, y * 4 + side) % 3
                for d in 0..<depth { ctx.setFillColor((d == 0 ? hi : lip).cgColor); ctx.fill(band(side, i, d)) }
            }
        }
    }
}

private extension Double {
    /// Rounds to 1/`steps` (so a cache key can be formed from it).
    func rounded(toPlaces steps: Double) -> Double { (self * steps).rounded() / steps }
}
