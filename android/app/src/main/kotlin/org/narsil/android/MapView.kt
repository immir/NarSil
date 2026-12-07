package org.narsil.android

import android.animation.ValueAnimator
import android.annotation.SuppressLint
import android.content.Context
import android.graphics.Canvas
import android.graphics.RectF
import android.graphics.Rect
import android.graphics.BitmapFactory
import android.graphics.Bitmap
import android.graphics.Color
import android.graphics.ColorMatrix
import android.graphics.ColorMatrixColorFilter
import android.graphics.Paint
import android.graphics.ColorFilter
import android.graphics.RadialGradient
import android.graphics.LinearGradient
import android.graphics.Shader
import kotlin.math.sin
import android.os.SystemClock
import android.graphics.LightingColorFilter
import android.view.GestureDetector
import android.view.MotionEvent
import android.view.ScaleGestureDetector
import android.view.View
import android.view.animation.DecelerateInterpolator
import kotlin.math.abs
import kotlin.math.floor
import kotlin.math.hypot
import org.narsil.android.NarSilNative as N

/**
 * Native, zoomable map of the whole level, drawn from the game's own glyphs.
 *
 *  - tap an adjacent grid: step there
 *  - tap a distant grid: ghost path (from the game's pathfinder); tap it again to go
 *  - long press: describe the grid (monster recall, objects, terrain)
 *  - swipe: by option, pan the map, or one step or a run in that direction; always answers aim and direction prompts
 *  - pinch: zoom; two-finger drag: pan (the camera follows the player again once they move)
 */
@SuppressLint("ViewConstructor")
class MapView(context: Context, private val state: GameState, private val router: KeyRouter,
              private val swipeMode: () -> Int, private val tiles: () -> Boolean, private val tileset: () -> String, private val itemScale: () -> Float, private val monsterGlow: () -> Float, private val mapAnim: () -> Boolean, private val variants: () -> Boolean, private val lightShade: () -> Boolean, private val lightStrength: () -> Float, private val torchGlow: () -> Float,
              private val padShown: () -> Boolean) : View(context) {
    init { contentDescription = "Dungeon map. Tap a square to preview the path, tap it again to walk there. Long-press to describe what is there." }
    private val painter = GlyphPainter(context, state::colour)
    /** The chosen tile set's sheet (see Tilesets), reloaded when the choice changes. */
    private var sheetId = ""
    private var tileSheet: Bitmap? = null
    /** The sheet tinted as Sil-Q tints it while the player rages: each pixel's luma becomes (1, 0.3, 0.3) of it. */
    private var rageSheet: Bitmap? = null
    private var autotiles: Map<String, Tilesets.Piece> = emptyMap()
    private fun refreshSheet() {
        val id = tileset()
        if (id == sheetId) return
        val firstSheet = sheetId.isEmpty()
        sheetId = id
        val src = Tilesets.load(context, id)
        if (firstSheet && src != null && cellHeightPx == DEFAULT_CELL_DP * density) cellHeightPx = TILE_CELL_DP * density
        tileSheet = src
        autotiles = Tilesets.autotiles(context, id)
        tilePaint.isFilterBitmap = src != null && src.width / Tilesets.COLS > 16 &&
            id !in setOf("iron-and-ash", "elven-manuscript", "spirit-haunted")
        rageSheet = src?.let {
            val luma = floatArrayOf(0.299f, 0.587f, 0.114f, 0f, 0f)
            val dim = luma.map { it * 0.3f }.toFloatArray()
            val tint = Paint().apply { colorFilter = ColorMatrixColorFilter(ColorMatrix(luma + dim + dim + floatArrayOf(0f, 0f, 0f, 1f, 0f))) }
            Bitmap.createBitmap(it.width, it.height, Bitmap.Config.ARGB_8888).also { out -> Canvas(out).drawBitmap(it, 0f, 0f, tint) }
        }
    }
    private val tilePaint = Paint().apply { isFilterBitmap = false }
    private val tileSrc = Rect()
    private val tileDst = RectF()
    private val tilesOn get() = tiles().also { if (it) refreshSheet() } && tileSheet != null
    /* Tiles are square; glyph cells are as wide as the widest glyph. */
    private val cellW get() = if (tilesOn) painter.cellH else painter.cellW
    private val cellH get() = painter.cellH
    private val density = resources.displayMetrics.density
    private var cellHeightPx = DEFAULT_CELL_DP * density
        set(v) { field = v.coerceIn(minCellPx, MAX_CELL_DP * density); painter.setCellHeight(field) }
    /* Lowered while the whole level is shown (see toggleOverview). */
    private var minCellPx = MIN_CELL_DP * density
    private var overviewFrom: Float? = null

    /** Grid coordinate shown at the view centre. */
    private var camX = 0f
    private var camY = 0f
    private var followPlayer = true
    private var lastPlayer = -1 to -1
    private var camAnimator: ValueAnimator? = null

    private var selected: Pair<Int, Int>? = null
    private var multiTouch = false

    private val pathPaint = Paint().apply { color = Color.argb(90, 255, 200, 60) }
    private val targetPaint = Paint().apply { color = Color.rgb(255, 200, 60); style = Paint.Style.STROKE; strokeWidth = 2f * density }
    private val targetRingPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.rgb(255, 90, 80); style = Paint.Style.STROKE; strokeWidth = 2.5f * density }
    private val playerPaint = Paint().apply { color = Color.argb(140, 120, 200, 255); style = Paint.Style.STROKE; strokeWidth = 1.5f * density }

    init {
        painter.setCellHeight(cellHeightPx)
        state.onMapChanged { onMapChanged() }
    }

    private val mapW get() = state.meta[N.META_WIDTH]
    private val mapH get() = state.meta[N.META_HEIGHT]
    private val player get() = state.meta[N.META_PLAYER_X] to state.meta[N.META_PLAYER_Y]

    /**
     * The whole level at once (☰ → Map), or back to the zoom it came from.  Moving
     * also ends it.
     */
    fun toggleOverview() {
        val from = overviewFrom
        if (from != null) { endOverview(from); return }
        if (mapW <= 0 || mapH <= 0 || width == 0 || cellH <= 0f) return
        overviewFrom = cellHeightPx
        val aspect = cellW / cellH
        val fit = minOf(height.toFloat() / mapH, width.toFloat() / (mapW * aspect))
        minCellPx = minOf(MIN_CELL_DP * density, fit)
        cellHeightPx = fit
        camAnimator?.cancel()
        followPlayer = false
        camX = mapW / 2f
        camY = mapH / 2f
        invalidate()
    }

    private fun endOverview(from: Float) {
        overviewFrom = null
        minCellPx = MIN_CELL_DP * density
        cellHeightPx = from
        followPlayer = true
        keepPlayerInView(animate = false)
        invalidate()
    }

    /** The tracked foe as last drawn, and a brief red fill on its square when its health drops (no animation: on, then off). */
    private var lastFoe: GameState.Foe? = null
    private var flash: Pair<Int, Int>? = null
    private val flashPaint = Paint().apply { color = Color.argb(115, 255, 60, 50) }

    private fun noteFoe() {
        val f = state.status.foe
        val was = lastFoe
        lastFoe = f
        if (f == null || was == null || f.name != was.name || f.healthPct >= was.healthPct) return
        flash = f.x to f.y
        postDelayed({ flash = null; invalidate() }, FLASH_MS)
    }

    private fun onMapChanged() {
        noteFoe()
        overviewFrom?.let { from -> if (player != lastPlayer && lastPlayer.first >= 0) endOverview(from) }
        if (player != lastPlayer) {
            val first = lastPlayer.first < 0
            lastPlayer = player
            followPlayer = true
            if (selected == player) selected = null
            keepPlayerInView(animate = !first)
        }
        if (isShown) invalidate()
    }

    /** Recentre when the player leaves the middle half of the view. */
    private fun keepPlayerInView(animate: Boolean) {
        if (!followPlayer || cellW <= 0f || width == 0) return
        val (px, py) = player
        val halfW = width / cellW / 2f
        val halfH = height / cellH / 2f
        val outside = abs(px + 0.5f - camX) > halfW * 0.5f || abs(py + 0.5f - camY) > halfH * 0.5f
        if (!outside && animate) return
        val (tx, ty) = px + 0.5f to py + 0.5f
        camAnimator?.cancel()
        if (!animate) { camX = tx; camY = ty; return }
        val (sx, sy) = camX to camY
        camAnimator = ValueAnimator.ofFloat(0f, 1f).apply {
            duration = 220
            interpolator = DecelerateInterpolator()
            addUpdateListener { a ->
                val t = a.animatedValue as Float
                camX = sx + (tx - sx) * t
                camY = sy + (ty - sy) * t
                invalidate()
            }
            start()
        }
    }

    override fun onSizeChanged(w: Int, h: Int, oldw: Int, oldh: Int) = keepPlayerInView(animate = false)

    private fun originX() = width / 2f - camX * cellW
    private fun originY() = height / 2f - camY * cellH

    private fun gridAt(px: Float, py: Float): Pair<Int, Int>? {
        val x = floor((px - originX()) / cellW).toInt()
        val y = floor((py - originY()) / cellH).toInt()
        return if (x in 0 until mapW && y in 0 until mapH) x to y else null
    }

    override fun onDraw(canvas: Canvas) {
        /* Compose's AndroidView does not clip children: drawColor() would paint the whole window. */
        canvas.clipRect(0, 0, width, height)
        canvas.drawColor(Color.BLACK)
        ticking = false
        flickerTime = SystemClock.uptimeMillis() / 1000.0
        val w = mapW
        val h = mapH
        if (w == 0 || state.palette.isEmpty()) return
        val cw = cellW
        val ch = cellH
        val ox = originX()
        val oy = originY()
        val x0 = maxOf(0, floor(-ox / cw).toInt())
        val y0 = maxOf(0, floor(-oy / ch).toInt())
        val x1 = minOf(w - 1, floor((width - ox) / cw).toInt())
        val y1 = minOf(h - 1, floor((height - oy) / ch).toInt())
        val map = state.map
        val sheet = tileSheet.takeIf { tilesOn }
        for (y in y0..y1) for (x in x0..x1) {
            val i = N.MAP_CELL_INTS * (y * w + x)
            val tile = map[i + 2]
            if (sheet != null && tile >= 0) {
                tileDst.set(ox + x * cw, oy + y * ch, ox + (x + 1) * cw, oy + (y + 1) * ch)
                /* Tiles are transparent: the terrain goes beneath, the alert / glow marker on top. */
                val bg = map[i + 3]
                val flags = map[i + 4]
                val cellSheet = if (flags and N.TILE_RAGE != 0) rageSheet ?: sheet else sheet
                val vary = flags and (N.TILE_FLOOR or N.TILE_WALL or N.TILE_CHASM)
                val plain = bg < 0 || bg == tile
                if (!plain) drawVaried(canvas, cellSheet, bg, x, y, vary, flags) else if (vary != 0 && flags and (N.TILE_MON or N.TILE_ITEM) == 0) drawVaried(canvas, cellSheet, tile, x, y, vary, flags)
                val animated = mapAnim()
                if (flags and N.TILE_MON != 0) when {
                    x == player.first && y == player.second && animated -> drawHalo(canvas, cellSheet, tile, tileDst, 0xFFC832, true)
                    flags and N.TILE_ALERT != 0 && animated -> drawHalo(canvas, cellSheet, tile, tileDst, 0xFF5040, true)
                    else -> drawHalo(canvas, cellSheet, tile, tileDst)
                }
                if (flags and N.TILE_ITEM != 0) {
                    val s = itemScale()
                    val l = tileDst.left; val t = tileDst.top; val r = tileDst.right; val b = tileDst.bottom
                    val inset = (r - l) * (1 - s) / 2
                    tileDst.set(l + inset, t + inset, r - inset, b - inset)
                    drawHalo(canvas, cellSheet, tile, tileDst)
                    tilePaint.colorFilter = filterFor(4, flags, x, y)
                    drawTile(canvas, cellSheet, tile)
                    tilePaint.colorFilter = null
                    if (flags and N.TILE_SPARKLE != 0 && mapAnim()) { ticking = true; stars(canvas, x, y, 4, SystemClock.uptimeMillis() / 1000.0) }
                    tileDst.set(l, t, r, b)
                } else if (!(plain && vary != 0)) {
                    if (flags and N.TILE_MON == 0) tilePaint.colorFilter = filterFor(4, flags, x, y)
                    drawTile(canvas, cellSheet, tile)
                    tilePaint.colorFilter = null
                }
                if (flags and N.TILE_ALERT != 0 && !animated) drawTile(canvas, cellSheet, state.meta[N.META_TILE_ALERT])
                if (flags and N.TILE_GLOW != 0) drawSparkle(canvas, cellSheet, state.meta[N.META_TILE_GLOW], x, y)
            } else {
                val effect = (map[i + 1] ushr 16) and (N.CELL_ANIM or N.CELL_TRAIL or N.CELL_MARK)
                if (effect != 0) drawEffect(canvas, sheet, map[i + 3], ox + x * cw, oy + y * ch, cw, ch, effect, map[i + 1] and 0xFF)
                painter.drawCell(canvas, ox + x * cw, oy + y * ch, map[i], map[i + 1] and 0xFFFF)
            }
        }
        drawPath(canvas, ox, oy, cw, ch)
        /* The current target, between shots (aiming draws its own). */
        val tx = state.meta[N.META_TARGET_X]
        val ty = state.meta[N.META_TARGET_Y]
        if (tx >= 0 && aim == null) drawReticle(canvas, ox + tx * cw, oy + ty * ch, ox + (tx + 1) * cw, oy + (ty + 1) * ch)
        flash?.let { (fx, fy) -> canvas.drawRect(ox + fx * cw, oy + fy * ch, ox + (fx + 1) * cw, oy + (fy + 1) * ch, flashPaint) }
        val (px, py) = player
        if (!mapAnim()) canvas.drawRect(ox + px * cw, oy + py * ch, ox + (px + 1) * cw, oy + (py + 1) * ch, playerPaint)
        if (ticking) postDelayed(tick, 100)
    }

    private val glowPaint = Paint(Paint.ANTI_ALIAS_FLAG)

    /** Colour filters by [variant shade 0-3 or 4 = none][light 0-5 in view, 6 = remembered, 7 = off][flicker 0-5], at one darkness strength. */
    private fun buildFilters(strength: Float, glow: Float) = Array(5) { v -> Array(8) { l -> Array(7) { fl ->
        val base = if (v == 4) 255f else 255f - v * 7
        val flick = if (fl == 6) 1f else 0.95f + 0.01f * fl
        /* 1 = full brightness; strength pulls each step's darkness in proportion */
        fun ease(f: Float) = 1f - strength * (1f - f)
        val (r, g, b) = when {
            l == 7 -> Triple(1f, 1f, 1f)
            l == 6 -> Triple(ease(0.34f), ease(0.36f), ease(0.48f))
            else -> {
                val f = ease(floatArrayOf(0.30f, 0.50f, 0.75f, 1.0f)[minOf(l, 3)]) * (if (l in 1..3) flick else 1f)
                val warm = minOf(l, 3) / 3f
                Triple(f, f * (1f - 0.08f * warm), f * (1f - 0.28f * warm))
            }
        }
        /* torch-lit cells (fl < 6) also get a warm additive lift, so the light is brighter than plain floor, and it flickers */
        val lift = if (fl < 6 && l in 1..5) glow * minOf(l, 3) / 3f * (0.82f + 0.036f * fl) else 0f
        LightingColorFilter(Color.rgb(minOf(255f, base * r).toInt(), minOf(255f, base * g).toInt(), minOf(255f, base * b).toInt()),
            Color.rgb((70 * lift).toInt().coerceIn(0, 255), (42 * lift).toInt().coerceIn(0, 255), (14 * lift).toInt().coerceIn(0, 255)))
    } } }
    private var filterStep = -1
    private var tintFilters = buildFilters(0.6f, 0.5f)

    private fun filterFor(v: Int, flags: Int, x: Int, y: Int): ColorFilter {
        val step = (lightStrength() * 20).toInt() * 32 + (torchGlow() * 20).toInt()
        if (step != filterStep) { filterStep = step; tintFilters = buildFilters(step / 32 / 20f, step % 32 / 20f) }
        val li = lightIndex(flags)
        var fl = 6
        if (flags and N.TILE_TORCH != 0 && mapAnim()) {
            ticking = true
            /* slow, with a phase that drifts smoothly across the map so the light ripples rather than shimmers */
            val ph = x * 0.3 + y * 0.22 + (cellHash(x, y) and 0xff) * 0.002
            fl = ((sin(flickerTime * 1.7 + ph) * 0.65 + sin(flickerTime * 2.9 + ph * 1.5) * 0.35 + 1.0) * 2.5).toInt().coerceIn(0, 5)
        }
        return tintFilters[v][li][fl]
    }
    private var flickerTime = 0.0

    private fun lightIndex(flags: Int): Int = when {
        !lightShade() -> 7
        flags and N.TILE_SEEN == 0 -> 6
        else -> minOf(5, (flags shr N.TILE_LIGHT_SHIFT) and 7)
    }

    private fun cellHash(x: Int, y: Int): Int {
        var h = x * -0x61c88647 xor y * 0x2c1b3c6d
        h = (h xor (h ushr 15)) * 0x2c1b3c6d
        return h xor (h ushr 13)
    }

    /** Terrain with a stable per-cell variation: floors rotate and flip, walls flip; both shade slightly. */
    private fun drawVaried(canvas: Canvas, sheet: Bitmap, t: Int, x: Int, y: Int, kind: Int, flags: Int) {
        if (kind and N.TILE_CHASM != 0) { drawChasm(canvas, sheet, x, y, flags); return }
        if (kind == 0 || !variants()) {
            tilePaint.colorFilter = filterFor(4, flags, x, y); drawTile(canvas, sheet, t); tilePaint.colorFilter = null; return
        }
        val h = cellHash(x, y) and 0x7fffffff
        val cx = (tileDst.left + tileDst.right) / 2f
        val cy = (tileDst.top + tileDst.bottom) / 2f
        canvas.save()
        if (kind and N.TILE_FLOOR != 0) canvas.rotate((h and 3) * 90f, cx, cy)
        if ((h shr 2) and 1 != 0) canvas.scale(-1f, 1f, cx, cy)
        tilePaint.colorFilter = filterFor((h shr 3) and 3, flags, x, y)
        drawTile(canvas, sheet, t)
        tilePaint.colorFilter = null
        canvas.restore()
    }

    private val voidPaint = Paint().apply { color = Color.rgb(9, 8, 14) }
    private val lipPaint = Paint().apply { isAntiAlias = false }
    private val shadowPaint = Paint(Paint.ANTI_ALIAS_FLAG)
    private val mistPaint = Paint(Paint.ANTI_ALIAS_FLAG)
    private val LIP = Color.rgb(70, 52, 46)
    private val LIP_HI = Color.rgb(112, 86, 72)

    /** The tile drawn at a known, non-chasm cell (the ground the chasm borders), or -1. */
    private fun groundTile(x: Int, y: Int): Int {
        if (x < 0 || y < 0 || x >= mapW || y >= mapH) return -1
        val i = N.MAP_CELL_INTS * (y * mapW + x)
        val m = state.map
        return if (m[i + 2] >= 0 && m[i + 4] and N.TILE_CHASM == 0) (if (m[i + 3] >= 0 && m[i + 4] and (N.TILE_MON or N.TILE_ITEM) != 0) m[i + 3] else m[i + 2]) else -1
    }
    private fun solidAt(x: Int, y: Int) = groundTile(x, y) >= 0

    /** Draws the set's own connecting chasm pieces, chosen by the 8 neighbours and rotated to fit.  False when the set lacks them. */
    private fun drawAutoChasm(canvas: Canvas, sheet: Bitmap, x: Int, y: Int, flags: Int): Boolean {
        fun piece(name: String) = autotiles["chasm:$name"]
        val void = piece("void") ?: return false
        val n = solidAt(x, y - 1); val e = solidAt(x + 1, y); val s = solidAt(x, y + 1); val w = solidAt(x - 1, y)
        val cx = (tileDst.left + tileDst.right) / 2f
        val cy = (tileDst.top + tileDst.bottom) / 2f
        fun at(p: Tilesets.Piece?, quarterTurns: Int, variantHash: Int = 0) {
            val q = p ?: return
            canvas.save()
            canvas.rotate(quarterTurns * 90f, cx, cy)
            drawTile(canvas, sheet, q.tile + (if (q.variants > 1) Math.floorMod(variantHash, q.variants) else 0))
            canvas.restore()
        }
        tilePaint.colorFilter = filterFor(4, flags, x, y)
        val count = listOf(n, e, s, w).count { it }
        val h = cellHash(x, y)
        when (count) {
            0 -> {
                val nearSolid = (-2..2).any { dy -> (-2..2).any { dx -> solidAt(x + dx, y + dy) } }
                at(if (!nearSolid) piece("deep") ?: void else void, 0, h)
                /* inner corners: a nub for each diagonal that is ground */
                if (solidAt(x - 1, y - 1)) at(piece("nub"), 0)
                if (solidAt(x + 1, y - 1)) at(piece("nub"), 1)
                if (solidAt(x + 1, y + 1)) at(piece("nub"), 2)
                if (solidAt(x - 1, y + 1)) at(piece("nub"), 3)
            }
            1 -> at(piece("edge"), when { n -> 0; e -> 1; s -> 2; else -> 3 })
            2 -> if (n == s) at(piece("corridor"), 0) else if (e == w) at(piece("corridor"), 1)
                 else at(piece("corner"), when { n && w -> 0; n && e -> 1; e && s -> 2; else -> 3 })
            3 -> at(piece("peninsula"), when { !s -> 0; !w -> 1; !n -> 2; else -> 3 })
            else -> at(piece("pit"), 0)
        }
        tilePaint.colorFilter = null
        if (mapAnim()) {
            ticking = true
            val time = SystemClock.uptimeMillis() / 1000.0
            val ph = (cellHash(x, y) and 0xff) * 0.05
            val a = (20 + 10 * sin(time * 0.9 + ph)).toInt()
            mistPaint.shader = RadialGradient(cx + (tileDst.right - tileDst.left) * 0.2f * sin(time * 0.5 + ph).toFloat(), cy, (tileDst.right - tileDst.left) * 0.55f, Color.argb(a, 120, 130, 180), Color.argb(0, 120, 130, 180), Shader.TileMode.CLAMP)
            canvas.drawRect(tileDst, mistPaint)
            mistPaint.shader = null
        }
        return true
    }

    private val averageCache = HashMap<Long, Int>()

    /** The average colour of a tile, so the lip is drawn in the set's own stone. */
    private fun averageColour(sheet: Bitmap, t: Int): Int = averageCache.getOrPut(System.identityHashCode(sheet).toLong() shl 20 or t.toLong()) {
        val px = sheet.width / Tilesets.COLS
        val one = Bitmap.createScaledBitmap(Bitmap.createBitmap(sheet, (t and 0xFF) * px, (t shr 8) * px, px, px), 1, 1, true)
        one.getPixel(0, 0).also { one.recycle() }
    }

    private fun scaled(c: Int, f: Float) = Color.rgb(minOf(255, (Color.red(c) * f).toInt()), minOf(255, (Color.green(c) * f).toInt()), minOf(255, (Color.blue(c) * f).toInt()))

    /**
     * A chasm cell: black void, a stepped stone lip with a soft shadow only where it meets solid ground (so a field
     * of chasm reads as one drop, in the tiles' pixel style), and a faint drifting mist.
     */
    private fun drawChasm(canvas: Canvas, sheet: Bitmap, x: Int, y: Int, flags: Int) {
        if (autotiles.containsKey("chasm:edge") && drawAutoChasm(canvas, sheet, x, y, flags)) return
        val l = tileDst.left; val t = tileDst.top; val r = tileDst.right; val b = tileDst.bottom
        val w = r - l
        val u = w / 16f
        canvas.drawRect(l, t, r, b, voidPaint)
        val gu = groundTile(x, y - 1); val gd = groundTile(x, y + 1); val gl = groundTile(x - 1, y); val gr = groundTile(x + 1, y)
        val up = gu >= 0; val down = gd >= 0; val left = gl >= 0; val right = gr >= 0
        val shade = w * 0.42f
        fun shadow(x0: Float, y0: Float, x1: Float, y1: Float, gx0: Float, gy0: Float, gx1: Float, gy1: Float) {
            shadowPaint.shader = LinearGradient(gx0, gy0, gx1, gy1, Color.argb(170, 0, 0, 0), Color.argb(0, 0, 0, 0), Shader.TileMode.CLAMP)
            canvas.drawRect(x0, y0, x1, y1, shadowPaint)
        }
        if (mapAnim()) {
            ticking = true
            val time = SystemClock.uptimeMillis() / 1000.0
            val ph = (cellHash(x, y) and 0xff) * 0.05
            val cx = (l + r) / 2 + w * 0.2f * sin(time * 0.5 + ph).toFloat()
            val cy = (t + b) / 2 + w * 0.2f * kotlin.math.cos(time * 0.4 + ph).toFloat()
            val a = (26 + 14 * sin(time * 0.9 + ph)).toInt()
            mistPaint.shader = RadialGradient(cx, cy, w * 0.55f, Color.argb(a, 120, 130, 180), Color.argb(0, 120, 130, 180), Shader.TileMode.CLAMP)
            canvas.drawRect(l, t, r, b, mistPaint)
        }
        if (up) shadow(l, t, r, t + shade, 0f, t, 0f, t + shade)
        if (down) shadow(l, b - shade, r, b, 0f, b, 0f, b - shade)
        if (left) shadow(l, t, l + shade, b, l, 0f, l + shade, 0f)
        if (right) shadow(r - shade, t, r, b, r, 0f, r - shade, 0f)
        shadowPaint.shader = null
        /* the lip: ragged runs of stone, 1–3 pixels deep, with a lit top edge */
        fun lip(side: Int, ground: Int, along: (Int) -> Pair<Float, Float>, across: (Float) -> Pair<Float, Float>) {
            val stone = averageColour(sheet, ground)
            val dark = scaled(stone, 0.55f); val light = scaled(stone, 1.1f)
            for (i in 0 until 16) {
                val depth = 1 + (cellHash(x * 16 + i, y * 4 + side) and 0x7fffffff) % 3
                val (px, py) = along(i)
                for (d in 0 until depth) {
                    val (dx, dy) = across(d * u)
                    lipPaint.color = if (d == 0) light else dark
                    canvas.drawRect(px + dx, py + dy, px + dx + (if (side < 2) u else u), py + dy + u, lipPaint)
                }
            }
        }
        if (up) lip(0, gu, { i -> l + i * u to t }, { d -> 0f to d })
        if (down) lip(1, gd, { i -> l + i * u to b - u }, { d -> 0f to -d })
        if (left) lip(2, gl, { i -> l to t + i * u }, { d -> d to 0f })
        if (right) lip(3, gr, { i -> r - u to t + i * u }, { d -> -d to 0f })
        /* convex corners where only the diagonal is ground */
        fun nub(dx: Int, dy: Int, px: Float, py: Float) {
            val gt = groundTile(x + dx, y + dy)
            if (gt >= 0 && !solidAt(x + dx, y) && !solidAt(x, y + dy)) { lipPaint.color = scaled(averageColour(sheet, gt), 0.55f); canvas.drawRect(px, py, px + 2 * u, py + 2 * u, lipPaint) }
        }
        nub(-1, -1, l, t); nub(1, -1, r - 2 * u, t); nub(-1, 1, l, b - 2 * u); nub(1, 1, r - 2 * u, b - 2 * u)
    }

    private var ticking = false
    private val tick = Runnable { invalidate() }

    /** A glowing object: the overlay pulses and a few stars twinkle across it. */
    private fun drawSparkle(canvas: Canvas, sheet: Bitmap, t: Int, x: Int, y: Int) {
        if (!mapAnim()) { drawTile(canvas, sheet, t); return }
        ticking = true
        val time = SystemClock.uptimeMillis() / 1000.0
        val h = cellHash(x, y)
        val phase = (h and 0xff) / 255.0 * 6.283
        tilePaint.alpha = (170 + 85 * sin(time * 3.0 + phase)).toInt()
        drawTile(canvas, sheet, t)
        tilePaint.alpha = 255
        stars(canvas, x, y, 3, time)
    }

    private fun stars(canvas: Canvas, x: Int, y: Int, count: Int, time: Double) {
        val w = tileDst.right - tileDst.left
        for (k in 0 until count) {
            /* Each star glints for a third of its period, somewhere new every time. */
            val period = 1.5 + 0.45 * k
            val t = time / period + (cellHash(x, y * 3 + k) and 0xff) / 255.0
            val cycle = floor(t).toLong()
            val frac = (t - cycle) / 0.35
            if (frac >= 1.0) continue
            val a = sin(frac * Math.PI)
            val hk = cellHash(x * 31 + k, (y * 17 + cycle * 7919 + k).toInt())
            val px = tileDst.left + w * (0.15f + 0.7f * (hk and 0xff) / 255f)
            val py = tileDst.top + w * (0.15f + 0.7f * ((hk shr 8) and 0xff) / 255f)
            val r = w * (0.07f + 0.07f * ((hk shr 16) and 3) / 3f) * a.toFloat()
            sparkPaint.alpha = (255 * a).toInt()
            canvas.drawLine(px - r, py, px + r, py, sparkPaint)
            canvas.drawLine(px, py - r, px, py + r, sparkPaint)
        }
    }

    private val reticlePaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.rgb(90, 255, 120); style = Paint.Style.STROKE; strokeWidth = 2.5f * density; strokeCap = Paint.Cap.ROUND }
    private val reticleFill = Paint().apply { color = Color.rgb(90, 255, 120) }
    private val sparkPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply { color = Color.rgb(255, 250, 210); strokeWidth = 1.5f * density; strokeCap = Paint.Cap.ROUND }

    /** Corner brackets that breathe, around the current target. */
    private fun drawReticle(canvas: Canvas, l: Float, t: Float, r: Float, b: Float) {
        if (!mapAnim()) { canvas.drawRect(l, t, r, b, targetPaint); return }
        ticking = true
        val s = 0.5 + 0.5 * sin(SystemClock.uptimeMillis() / 1000.0 * 4.0)
        reticlePaint.alpha = (150 + 105 * s).toInt()
        reticleFill.alpha = (20 + 50 * s).toInt()
        canvas.drawRect(l, t, r, b, reticleFill)
        val inset = (r - l) * (0.02f + 0.05f * s.toFloat())
        val len = (r - l) * 0.28f
        val (L, T, R, B) = listOf(l + inset, t + inset, r - inset, b - inset)
        for ((px, py, dx, dy) in listOf(listOf(L, T, 1f, 1f), listOf(R, T, -1f, 1f), listOf(L, B, 1f, -1f), listOf(R, B, -1f, -1f))) {
            canvas.drawLine(px, py, px + dx * len, py, reticlePaint)
            canvas.drawLine(px, py, px, py + dy * len, reticlePaint)
        }
    }
    private val haloPaint = Paint(Paint.ANTI_ALIAS_FLAG)
    private val haloCache = HashMap<Long, Bitmap>()
    private val haloSrc = Rect()
    private val haloDst = RectF()

    /** The tile's own silhouette, padded and blurred outwards: a glow that follows the sprite's shape. */
    private fun haloOf(sheet: Bitmap, t: Int): Bitmap = haloCache.getOrPut(System.identityHashCode(sheet).toLong() shl 20 or t.toLong()) {
        val px = sheet.width / Tilesets.COLS
        val pad = maxOf(2, px / 6)
        val padded = Bitmap.createBitmap(px + 2 * pad, px + 2 * pad, Bitmap.Config.ARGB_8888)
        val c = Canvas(padded)
        haloSrc.set((t and 0xFF) * px, (t shr 8) * px, ((t and 0xFF) + 1) * px, (t shr 8) * px + px)
        c.drawBitmap(sheet, haloSrc, RectF(pad.toFloat(), pad.toFloat(), (pad + px).toFloat(), (pad + px).toFloat()), null)
        val blur = Paint().apply { maskFilter = android.graphics.BlurMaskFilter(pad * 0.7f, android.graphics.BlurMaskFilter.Blur.OUTER) }
        padded.extractAlpha(blur, null)
    }

    /** A pale glow in the shape of the monster's sprite, behind it, so small dark sprites stand out from the floor. */
    private fun drawHalo(canvas: Canvas, sheet: Bitmap, t: Int, r: RectF, rgb: Int = 0xFFE6B4, pulse: Boolean = false) {
        val g = monsterGlow()
        if (g <= 0f || t < 0) return
        val glow = haloOf(sheet, t)
        val px = sheet.width / Tilesets.COLS
        val pad = glow.width - px
        val grow = (r.right - r.left) * (pad / 2f) / px
        haloDst.set(r.left - grow, r.top - grow, r.right + grow, r.bottom + grow)
        val strength = if (pulse && mapAnim()) { ticking = true; 0.6 + 0.4 * sin(SystemClock.uptimeMillis() / 1000.0 * 4.5) } else 1.0
        haloPaint.color = ((minOf(1f, g * 1.2f) * strength * 255).toInt() shl 24) or rgb
        canvas.drawBitmap(glow, null, haloDst, haloPaint)
        canvas.drawBitmap(glow, null, haloDst, haloPaint)
        if (pulse) canvas.drawBitmap(glow, null, haloDst, haloPaint)
    }

    /** A spell, missile or hit mark in flight: the terrain beneath (tile mode), and a soft glow in the effect's colour behind its glyph. */
    private fun drawEffect(canvas: Canvas, sheet: Bitmap?, bgTile: Int, left: Float, top: Float, cw: Float, ch: Float, effect: Int, attr: Int) {
        if (sheet != null && bgTile >= 0) {
            tileDst.set(left, top, left + cw, top + ch)
            drawTile(canvas, sheet, bgTile)
        }
        if (effect and N.CELL_MARK != 0) return
        val head = effect and N.CELL_ANIM != 0
        glowPaint.color = (state.colour(attr % 32) and 0xFFFFFF) or ((if (head) 150 else 60) shl 24)
        canvas.drawCircle(left + cw / 2f, top + ch / 2f, minOf(cw, ch) * (if (head) 0.6f else 0.4f), glowPaint)
    }

    /** Draws tile [t] ((row << 8) | column) of [sheet] into [tileDst]. */
    private fun drawTile(canvas: Canvas, sheet: Bitmap, t: Int) {
        if (t < 0) return
        val col = t and 0xFF
        val row = t shr 8
        val px = sheet.width / Tilesets.COLS
        tileSrc.set(col * px, row * px, (col + 1) * px, (row + 1) * px)
        canvas.drawBitmap(sheet, tileSrc, tileDst, tilePaint)
    }

    private val aim get() = state.prompt as? GameState.Prompt.Aim
    private val direction get() = state.prompt as? GameState.Prompt.Direction

    /** Direction mode: outline all eight neighbours; fill the interesting ones.  The d-pad shows them instead when it is on. */
    private fun drawDirection(canvas: Canvas, d: GameState.Prompt.Direction, ox: Float, oy: Float, cw: Float, ch: Float) {
        if (padShown()) return
        val (px, py) = player
        for (dy in -1..1) for (dx in -1..1) {
            if (dx == 0 && dy == 0 && !d.allowHere) continue
            val x = px + dx
            val y = py + dy
            canvas.drawRect(ox + x * cw, oy + y * ch, ox + (x + 1) * cw, oy + (y + 1) * ch, targetPaint)
        }
        d.neighbours.forEach { n -> canvas.drawRect(ox + n.x * cw, oy + n.y * ch, ox + (n.x + 1) * cw, oy + (n.y + 1) * ch, pathPaint) }
    }

    /** Aim mode: ring every targetable monster; outline the current target. */
    private fun drawAim(canvas: Canvas, aim: GameState.Prompt.Aim, ox: Float, oy: Float, cw: Float, ch: Float) {
        aim.targets.forEach { t ->
            targetRingPaint.alpha = if (t.inRange) 255 else 90
            canvas.drawOval(ox + t.x * cw - 2f, oy + t.y * ch - 2f, ox + (t.x + 1) * cw + 2f, oy + (t.y + 1) * ch + 2f, targetRingPaint)
        }
        aim.current?.let { (x, y) -> canvas.drawRect(ox + x * cw, oy + y * ch, ox + (x + 1) * cw, oy + (y + 1) * ch, targetPaint) }
    }

    private fun drawPath(canvas: Canvas, ox: Float, oy: Float, cw: Float, ch: Float) {
        aim?.let { drawAim(canvas, it, ox, oy, cw, ch); return }
        direction?.let { drawDirection(canvas, it, ox, oy, cw, ch); return }
        val path = state.path
        for (k in 1 until state.pathPairs) {
            val x = path[2 * k]
            val y = path[2 * k + 1]
            canvas.drawRect(ox + x * cw, oy + y * ch, ox + (x + 1) * cw, oy + (y + 1) * ch, pathPaint)
        }
        selected?.let { (x, y) ->
            canvas.drawRect(ox + x * cw, oy + y * ch, ox + (x + 1) * cw, oy + (y + 1) * ch, targetPaint)
        }
    }

    private fun select(g: Pair<Int, Int>?) {
        selected = g
        if (g == null) N.nativeClearPreview() else N.nativeRequestPreview(g.first, g.second)
        invalidate()
    }

    private fun onTap(g: Pair<Int, Int>) {
        if (aim != null) { Trace.log("map.tap", "kind" to "aim"); N.nativeAnswer(aimAt(g.first, g.second)); return }
        /* In a fight -more- comes often and the eyes are on the map: any tap continues. */
        if (!state.atPrompt && state.prompt == null && state.messageLine.contains("-more-")) { Trace.log("more.tap", "via" to "map"); router.special(Keys.ENTER); return }
        direction?.let { d ->
            Trace.log("map.tap", "kind" to "direction")
            val (px, py) = player
            val dx = g.first - px
            val dy = g.second - py
            if (abs(dx) <= 1 && abs(dy) <= 1 && (dx != 0 || dy != 0 || d.allowHere)) N.nativeAnswer(keypadDir(dx, dy))
            return
        }
        if (!state.atPrompt) return
        val (px, py) = player
        val adjacent = abs(g.first - px) <= 1 && abs(g.second - py) <= 1 && g != player
        when {
            adjacent -> { Trace.log("map.tap", "kind" to "step"); select(null); N.nativeRequestTravel(g.first, g.second) }
            g == selected -> { Trace.log("map.tap", "kind" to "go", "dist" to maxOf(abs(g.first - px), abs(g.second - py))); selected = null; N.nativeRequestTravel(g.first, g.second) }
            else -> { Trace.log("map.tap", "kind" to "preview", "dist" to maxOf(abs(g.first - px), abs(g.second - py))); select(g) }
        }
    }

    private val gestures = GestureDetector(context, object : GestureDetector.SimpleOnGestureListener() {
        override fun onDown(e: MotionEvent) = true

        override fun onSingleTapUp(e: MotionEvent): Boolean {
            if (!multiTouch) gridAt(e.x, e.y)?.let(::onTap)
            return true
        }

        /** Long press: describe what is there (monster recall, objects, terrain). */
        override fun onLongPress(e: MotionEvent) {
            if (multiTouch || aim != null || direction != null) return
            gridAt(e.x, e.y)?.let { (x, y) ->
                Haptics.press()
                Trace.log("map.hold", "kind" to "inspect")
                N.nativeRequestInspect(x, y)
            }
        }

        /** Pan mode: one finger drags the map, except while a swipe answers a prompt. */
        override fun onScroll(e1: MotionEvent?, e2: MotionEvent, distanceX: Float, distanceY: Float): Boolean {
            if (multiTouch || !panning) return false
            if (!panned) Trace.log("map.swipe", "kind" to "pan")
            panned = true
            panBy(-distanceX, -distanceY)
            return true
        }

        override fun onFling(e1: MotionEvent?, e2: MotionEvent, vx: Float, vy: Float): Boolean {
            val start = e1 ?: return false
            if (multiTouch || panning) return false
            val dx = e2.x - start.x
            val dy = e2.y - start.y
            if (hypot(dx, dy) < 2f * cellW) return false
            val o = octant(dx, dy)
            val run = swipeMode() == Settings.SWIPE_RUN
            Trace.log("map.swipe", "kind" to if (answering) "answer" else if (state.atPrompt && state.prompt == null) (if (run) "run" else "step") else "key")
            when {
                answering -> N.nativeAnswer(OCTANT_TO_DIR[o])
                state.atPrompt && state.prompt == null -> N.nativeRequestMove(OCTANT_TO_DIR[o], run)
                else -> router.direction(o)
            }
            return true
        }
    })

    private val scaler = ScaleGestureDetector(context, object : ScaleGestureDetector.SimpleOnScaleGestureListener() {
        override fun onScale(d: ScaleGestureDetector): Boolean {
            cellHeightPx *= d.scaleFactor
            invalidate()
            return true
        }
    })

    private var lastFocus = 0f to 0f

    @SuppressLint("ClickableViewAccessibility")
    override fun onTouchEvent(e: MotionEvent): Boolean {
        scaler.onTouchEvent(e)
        when (e.actionMasked) {
            MotionEvent.ACTION_DOWN -> { multiTouch = false; panned = false }
            MotionEvent.ACTION_POINTER_DOWN -> { multiTouch = true; lastFocus = focus(e) }
            MotionEvent.ACTION_POINTER_UP -> lastFocus = focus(e, excluding = e.actionIndex)
            MotionEvent.ACTION_MOVE -> if (multiTouch && e.pointerCount >= 2) pan(e)
        }
        gestures.onTouchEvent(e)
        return true
    }

    /** Mean pointer position, optionally ignoring a pointer that is lifting. */
    private fun focus(e: MotionEvent, excluding: Int = -1): Pair<Float, Float> {
        val ids = (0 until e.pointerCount).filter { it != excluding }
        return ids.map { e.getX(it) }.average().toFloat() to ids.map { e.getY(it) }.average().toFloat()
    }

    private fun pan(e: MotionEvent) {
        val f = focus(e)
        panBy(f.first - lastFocus.first, f.second - lastFocus.second)
        lastFocus = f
    }

    /** Moves the map with the finger by (dx, dy) pixels; the camera stops following the player. */
    private fun panBy(dx: Float, dy: Float) {
        camAnimator?.cancel()
        followPlayer = false
        camX -= dx / cellW
        camY -= dy / cellH
        invalidate()
    }

    private val answering get() = aim != null || direction != null
    /** One finger pans: Pan mode, at the command prompt or a textui screen alike, but not while a swipe answers. */
    private val panning get() = swipeMode() == Settings.SWIPE_PAN && !answering
    private var panned = false

    private companion object {
        const val FLASH_MS = 180L
        const val DEFAULT_CELL_DP = 22f
        const val TILE_CELL_DP = 34f  /* tiles carry detail the letters don't, so start closer */
        const val MIN_CELL_DP = 8f
        const val MAX_CELL_DP = 128f
    }
}
