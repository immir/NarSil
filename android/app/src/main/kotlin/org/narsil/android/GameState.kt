package org.narsil.android

import android.view.Choreographer
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import org.narsil.android.NarSilNative as N

/**
 * The UI thread's copy of everything the game publishes, refreshed once per vsync
 * and only when a generation counter moves.  Views register for invalidation;
 * Compose reads the observable fields.
 */
class GameState {
    val cols = N.nativeCols()
    val rows = N.nativeRows()

    val term = IntArray(2 * cols * rows)
    val termCursor = IntArray(3)
    /** The game's own colours (0xRRGGBB) and the themed ones the UI draws with (ARGB). */
    var gamePalette = IntArray(0)
        private set
    var palette = IntArray(0)
        private set
    /** Index into [Theme.ALL]; changing it recolours at the next frame (the next poll sees a new generation). */
    var themeIndex = 0
        set(v) { if (v != field) { field = v; termGen = -1; mapGen = -1 } }

    val meta = IntArray(N.META_COUNT)
    var map = IntArray(0)
        private set
    val path = IntArray(2 * 600)
    var pathPairs = 0
        private set

    var mapMode by mutableStateOf(false)
        private set
    var atPrompt by mutableStateOf(false)
        private set
    var status by mutableStateOf(Status())
        private set
    var messageLine by mutableStateOf("")
        private set
    var statusLine by mutableStateOf("")
        private set

    /** What a textui screen is waiting for, judged from its text; picks the key bar's buttons. */
    enum class Waiting { MENU, YES_NO, MORE, ANY_KEY, AT_SIGN }
    var waiting by mutableStateOf(Waiting.MENU)
        private set

    var prompt by mutableStateOf<Prompt?>(null)
        private set
    /** The character panel tab the prompt belongs to, or -1. */
    var panelTab by mutableStateOf(-1)
        private set
    var messages by mutableStateOf<List<Message>>(emptyList())
        private set

    data class Item(val index: Int, val section: Int, val label: Char, val glyph: Int, val attr: Int,
                    val weightTenthsLb: Int, val name: String,
                    /** 0 ordinary, 1 known ego item, 2 known artefact, 3 properties still unknown ("??"). */ val special: Int = 0)
    data class Action(val index: Int, val valid: Boolean, val label: String)
    data class Target(val x: Int, val y: Int, val inRange: Boolean, val name: String)
    data class Message(val attr: Int, val count: Int, val text: String, val spans: List<Span> = emptyList()) {
        /** A special item's name inside [text]; [tier] as in [Item.special]. */
        data class Span(val start: Int, val end: Int, val tier: Int)
    }

    /** The game's open question; mirrors enum nb_prompt_kind. */
    sealed interface Prompt {
        data class Items(val title: String, val items: List<Item>) : Prompt
        /** The whole pack; [expanded] (an item index, or -1) shows its [actions] and [description]. */
        data class Pack(val expanded: Int, val focus: Int, val weight: Int, val limit: Int, val items: List<Item>,
                        val actions: List<Action>, val description: String, val resumed: Boolean,
                        /** The expanded item's object kind if it can be pinned as a quick slot, else -1. */
                        val kind: Int = -1) : Prompt
        data class Check(val question: String) : Prompt
        data class Aim(val range: Int, val current: Pair<Int, Int>?, val targets: List<Target>) : Prompt
        data class Direction(val allowHere: Boolean, val neighbours: List<Neighbour>) : Prompt
        data class Choice(val title: String, val options: List<Option>) : Prompt
        data class Skills(val expLeft: Int, val skills: List<Skill>) : Prompt
        data class Smith(val view: String, val title: String, val notes: List<String>, val item: SmithItem?,
                         val costs: List<SmithCost>, val description: List<String>, val options: List<SmithOption>) : Prompt
        /** The knowledge browser: [rows] in order; [expanded] (an entry index or -1) has [text]. */
        data class Knowledge(val view: String, val title: String, val expanded: Int, val rows: List<KnowRow>, val text: String,
                             val actions: List<Pair<Int, String>> = emptyList()) : Prompt
        /** How many (e.g. of a stack to drop): 0..[max], starting at [initial]. */
        data class Quantity(val title: String, val max: Int, val initial: Int) : Prompt
        /** The panel's Character tab. */
        data class Character(val info: Info.Character) : Prompt
        data class Options(val page: String, val title: String, val rows: List<OptionRow>) : Prompt
        data class Text(val title: String, val initial: String, val maxBytes: Int, val random: Boolean, val seed: SeedPage? = null) : Prompt
        /** The seed prompt's page: whether the summary is shown, how far it reaches, and the summary's lines. */
        data class SeedPage(val show: Boolean, val depth: Int, val visits: Int, val best: Boolean, val summary: List<String>)
        data class Screen(val stage: String, val title: String, val paragraphs: List<String>, val options: List<ScreenOption>,
                          val stats: List<BirthStat>, val pointsLeft: Int, val pointsTotal: Int,
                          val skills: List<Pair<String, String>> = emptyList(), val combat: List<Pair<String, String>> = emptyList(),
                          val verse: List<String> = emptyList()) : Prompt
        data class Abilities(val expLeft: Int, val skills: List<AbilitySkill>, val abilities: List<Ability>) : Prompt
    }

    data class Neighbour(val dir: Int, val x: Int, val y: Int, val what: String)
    data class Option(val index: Int, val label: String, val description: String)
    sealed interface KnowRow {
        data class Group(val title: String) : KnowRow
        data class Entry(val index: Int, val glyph: Int, val attr: Int, val name: String, val note: String) : KnowRow
    }
    /** A line of the options screen (narsil_options.c). */
    sealed interface OptionRow {
        data class Heading(val text: String) : OptionRow
        data class Toggle(val answer: Int, val on: Boolean, val locked: Boolean, val description: String, val name: String) : OptionRow
        data class Number(val base: Int, val label: String, val value: Int, val min: Int, val max: Int, val detail: String) : OptionRow
        data class Link(val answer: Int, val label: String, val detail: String) : OptionRow
    }
    data class ScreenOption(val index: Int, val state: Int, val label: String, val summary: String, val description: String)
    data class BirthStat(val index: Int, val name: String, val value: Int, val spent: Int, val nextCost: Int,
                         val canSell: Boolean, val canBuy: Boolean)
    data class SmithItem(val name: String, val difficulty: Int, val max: Int, val drains: Boolean, val turns: Int, val turnsLeft: Int)
    data class SmithCost(val label: String, val state: Int)
    data class SmithOption(val index: Int, val state: Int, val label: String, val detail: String)
    data class Ability(val index: Int, val skill: Int, val state: Int, val points: Int, val cost: Int,
                       val prereqs: String, val name: String, val description: String)
    /** A skill tab: abilities need [base] points (without stat or equipment modifiers). */
    data class AbilitySkill(val name: String, val base: Int, val total: Int)
    data class Skill(val index: Int, val name: String, val base: Int, val total: Int, val spent: Int, val nextCost: Int)

    /** Read-only descriptions the player asked for; dismissable, the game is not waiting on them. */
    sealed interface Info {
        data class Inspect(val x: Int, val y: Int, val monster: Monster?, val objects: List<String>, val terrain: String?,
                           val targetable: Boolean = false, val isTarget: Boolean = false) : Info
        data class LookList(val entries: List<LookEntry>, val monstersOnly: Boolean = false) : Info
        data class Character(val sections: List<Section>) : Info
    }
    data class Monster(val name: String, val state: String, val recall: String)
    data class Section(val title: String, val rows: List<SheetRow>, val text: String?)
    data class SheetRow(val label: String, val value: String, val attr: Int, val detail: String)
    data class LookEntry(val x: Int, val y: Int, val summary: String)

    var info by mutableStateOf<Info?>(null)

    /** Glyph and attr the map shows at (x, y), or null off the map. */
    fun mapCell(x: Int, y: Int): Pair<Int, Int>? {
        val w = meta[N.META_WIDTH]
        val h = meta[N.META_HEIGHT]
        if (x !in 0 until w || y !in 0 until h) return null
        val i = N.MAP_CELL_INTS * (y * w + x)
        return map[i] to (map[i + 1] and 0xFFFF)
    }

    /** The monster being fought or targeted, as the textui sidebar tracks it. */
    data class Foe(val x: Int, val y: Int, val name: String, val healthPct: Int, val stance: Int, val morale: Int)

    /** A pinned object kind on the action bar: how many are carried, and its short name. */
    data class QuickSlot(val kind: Int, val count: Int, val name: String)
    var quickSlots by mutableStateOf(emptyList<QuickSlot>())
        private set

    data class Status(val hp: Int = 0, val maxHp: Int = 0, val voice: Int = 0, val maxVoice: Int = 0,
                      val depth: Int = 0, val exp: Int = 0, val context: Int = 0, val foe: Foe? = null,
                      val newExp: Int = 0, val hpWarn: Int = 0, val autoMore: Boolean = false,
                      val threats: Int = 0, val threatsAlert: Int = 0, val threatNearest: Int = -1, val lightTurns: Int = -1,
                      val minDepth: Int = 0, val feelSeq: Int = 0, val feelBits: Int = 0) {
        fun has(flag: Int) = context and flag != 0
        /** Below the game's hitpoint warning (tenths of maximum health). */
        val lowHp get() = maxHp > 0 && hpWarn > 0 && hp * 10 < maxHp * hpWarn
    }

    private var termGen = 0L
    private var mapGen = 0L
    private var pathGen = 0L
    private var promptGen = 0L
    private var messagesGen = 0L
    private var infoGen = -1L
    private val termListeners = mutableListOf<() -> Unit>()
    private val mapListeners = mutableListOf<() -> Unit>()

    fun onTermChanged(f: () -> Unit) { termListeners += f }
    fun onMapChanged(f: () -> Unit) { mapListeners += f }

    private val frame = object : Choreographer.FrameCallback {
        override fun doFrame(frameTimeNanos: Long) {
            poll()
            Choreographer.getInstance().postFrameCallback(this)
        }
    }

    /** Polls once per display frame while started; idempotent. */
    fun start() = Choreographer.getInstance().run { removeFrameCallback(frame); postFrameCallback(frame) }
    fun stop() = Choreographer.getInstance().removeFrameCallback(frame)

    private fun poll() {
        if (N.nativeGeneration() != termGen) {
            termGen = N.nativeSnapshot(term, termCursor)
            gamePalette = N.nativePalette()
            palette = Theme.byIndex(themeIndex).apply(gamePalette)
            messageLine = rowText(0)
            statusLine = rowText(rows - 1)
            waiting = (0 until rows).map(::rowText).let { text ->
                fun any(re: Regex) = text.any { re.containsMatchIn(it) }
                when {
                    any(AT_SIGN) -> Waiting.AT_SIGN
                    any(YES_NO) -> Waiting.YES_NO
                    any(MORE) -> Waiting.MORE
                    any(ANY_KEY) -> Waiting.ANY_KEY
                    else -> Waiting.MENU
                }
            }
            termListeners.forEach { it() }
        }
        val mapChanged = pollMap()
        val pathChanged = N.nativePathGeneration().let { gen ->
            if (gen == pathGen) false else { pathGen = gen; pathPairs = N.nativePath(path); true }
        }
        if (mapChanged || pathChanged) mapListeners.forEach { it() }
        N.nativePromptGeneration().let { gen ->
            if (gen != promptGen) {
                promptGen = gen
                val next = Parse.prompt(N.nativePrompt())
                if (next != null || !holding) {
                    prompt = next
                    panelTab = N.nativePanelTab()
                    holdUntilNanos = 0
                }  // else: the pack is about to reopen; keep showing it rather than flash the map
                mapListeners.forEach { it() }  // the map draws aim targets
            }
        }
        if (holding && System.nanoTime() > holdUntilNanos) {
            holdUntilNanos = 0
            prompt = null
            panelTab = N.nativePanelTab()
        }
        traceTransitions()
        N.nativeMessagesGeneration().let { gen -> if (gen != messagesGen) { messagesGen = gen; messages = Parse.messages(N.nativeMessages()) } }
        N.nativeInfoGeneration().let { gen ->
            if (infoGen < 0) infoGen = gen  // ignore whatever was there before this UI existed
            else if (gen != infoGen) { infoGen = gen; info = Parse.info(N.nativeInfo()); info?.let { Trace.log("info.show", "kind" to traceName(it)) } }
        }
    }

    private var holdUntilNanos = 0L
    /** A pack action or Make it: that screen stays shown while the command runs; it reopens within moments. */
    val holding get() = holdUntilNanos != 0L

    /** The usage trace's names for prompts and info sheets: spelled out, as release builds rename classes. */
    private fun traceName(p: Prompt): String = when (p) {
        is Prompt.Items -> "Items"; is Prompt.Pack -> "Pack"; is Prompt.Check -> "Check"; is Prompt.Aim -> "Aim"
        is Prompt.Direction -> "Direction"; is Prompt.Choice -> "Choice"; is Prompt.Skills -> "Skills"; is Prompt.Smith -> "Smith"
        is Prompt.Knowledge -> "Knowledge"; is Prompt.Quantity -> "Quantity"; is Prompt.Character -> "Character"
        is Prompt.Options -> "Options"; is Prompt.Text -> "Text"; is Prompt.Screen -> "Screen"; is Prompt.Abilities -> "Abilities"
    }
    private fun traceName(i: Info): String = when (i) { is Info.Inspect -> "Inspect"; is Info.LookList -> "LookList"; is Info.Character -> "Character" }

    private var tracedRunSeq = -1
    private var tracedPanelTab = -1
    private var tracedPrompt: String? = null
    private var tracedDepth = -1
    private var panelOpenedAt = 0L
    private var actedInPanel = false

    /** Usage trace: what changed on screen since the last poll (the panel opening, closing, switching tab; a new prompt; a new level). */
    private fun traceTransitions() {
        if (!Trace.enabled) return
        val now = System.nanoTime()
        if (panelTab != tracedPanelTab) {
            when {
                tracedPanelTab < 0 -> { panelOpenedAt = now; actedInPanel = false; Trace.log("panel.open", "tab" to panelTab) }
                panelTab < 0 -> Trace.log("panel.close", "open_ms" to (now - panelOpenedAt) / 1_000_000, "acted" to actedInPanel)
                else -> Trace.log("tab.show", "tab" to panelTab)
            }
            tracedPanelTab = panelTab
        }
        val kind = prompt?.let(::traceName)
        if (kind != tracedPrompt) { if (kind != null) Trace.log("prompt.show", "kind" to kind); tracedPrompt = kind }
        if (status.depth != tracedDepth) { if (tracedDepth >= 0) Trace.log("level", "depth" to status.depth); tracedDepth = status.depth }
        meta[N.META_RUN_SEQ].let { seq ->
            if (tracedRunSeq >= 0 && seq != tracedRunSeq) {
                val stop = meta[N.META_RUN_STOP]
                Trace.log("run.end", "steps" to meta[N.META_RUN_STEPS], "why" to (N.RUN_STOP_NAMES.getOrNull(stop and 0xff) ?: "?"),
                          "path" to ((stop and N.RUN_PATH) != 0), "threats" to status.threats)
            }
            tracedRunSeq = seq
        }
    }

    /** Called with every answer the UI sends: an action from the pack keeps the pack on screen until it reopens. */
    fun answered(value: Int) {
        val runsCommand = when (val p = prompt) {
            is Prompt.Pack -> value >= N.PACK_ACT && value < N.PANEL_TAB  // not a tab switch or the panel closing
            is Prompt.Smith -> p.view == "main" && value == SMITH_MAKE && p.options.getOrNull(value)?.state != N.OPT_OFF
            else -> false
        }
        if (runsCommand) holdUntilNanos = System.nanoTime() + HOLD_NANOS
        traceAnswer(value)
    }

    private fun traceAnswer(value: Int) {
        if (!Trace.enabled) return
        when {
            value >= N.PANEL_TAB && value < N.PANEL_CLOSE -> Trace.log("tab.pick", "tab" to value - N.PANEL_TAB)
            value == N.PANEL_CLOSE -> Trace.log("panel.dismiss")
            else -> {
                val p = prompt
                if (p is Prompt.Pack && value >= N.PACK_ACT && value < N.PANEL_TAB) {
                    actedInPanel = true
                    val i = (value - N.PACK_ACT) / N.PACK_ACT_STRIDE
                    val k = (value - N.PACK_ACT) % N.PACK_ACT_STRIDE
                    val item = p.items.getOrNull(i)
                    /* The item's kind of thing (its map symbol) and where it is, never its name; the action's game label. */
                    Trace.log("pack.action", "item" to i, "act" to k, "symbol" to (item?.glyph?.let { if (it in 33..126) it.toChar().toString() else it.toString() } ?: "?"),
                              "section" to (item?.section ?: -1), "label" to (p.actions.getOrNull(k)?.label ?: "?"))
                } else {
                    if (!(p is Prompt.Pack && value < N.PACK_ACT) && p !is Prompt.Knowledge) actedInPanel = true
                    Trace.log("answer", "prompt" to (p?.let(::traceName) ?: "none"), "v" to value)
                }
            }
        }
    }

    private fun pollMap(): Boolean {
        if (N.nativeMapGeneration() == mapGen) return false
        var gen = N.nativeMapSnapshot(meta, map)
        if (gen == 0L) {
            map = IntArray(N.MAP_CELL_INTS * meta[N.META_WIDTH] * meta[N.META_HEIGHT])
            gen = N.nativeMapSnapshot(meta, map)
        }
        mapGen = gen
        mapMode = meta[N.META_MAP_MODE] != 0
        atPrompt = meta[N.META_AT_PROMPT] != 0
        status = Status(meta[N.META_HP], meta[N.META_MAX_HP], meta[N.META_VOICE], meta[N.META_MAX_VOICE],
                        meta[N.META_DEPTH], meta[N.META_EXP], meta[N.META_CONTEXT],
                        if (meta[N.META_FOE_X] < 0) null else Foe(meta[N.META_FOE_X], meta[N.META_FOE_Y], N.nativeFoeName(),
                            meta[N.META_FOE_HEALTH], meta[N.META_FOE_STANCE], meta[N.META_FOE_MORALE]),
                        meta[N.META_NEW_EXP], meta[N.META_HP_WARN], meta[N.META_AUTO_MORE] != 0,
                        meta[N.META_THREATS], meta[N.META_THREATS_ALERT], meta[N.META_THREAT_NEAREST], meta[N.META_LIGHT_TURNS],
                        meta[N.META_MIN_DEPTH], meta[N.META_FEEL_SEQ], meta[N.META_FEEL_BITS])
        quickSlots = N.nativeQuickSlots().lines().filter { it.isNotEmpty() }.map { it.split('\t', limit = 3) }
            .map { f -> QuickSlot(f[0].toInt(), f[1].toInt(), f[2]) }
        return true
    }

    /** The game's bottom status line as its separate pieces, each with its game colour (runs of 2+ spaces separate them). */
    fun statusSegments(): List<Pair<String, Int>> =
        if (rows == 0) emptyList() else splitStatusRow(term, rows - 1, cols).map { (text, attr) -> text to colour(attr % 256 % 32) }

    private fun rowText(y: Int): String = buildString(cols) {
        for (x in 0 until cols) appendCodePoint(term[2 * (y * cols + x)])
    }.trim()

    private companion object {
        const val HOLD_NANOS = 800_000_000L
        const val SMITH_MAKE = 5  // the main smithing view's "Make it"
        val YES_NO = Regex("""\[y/n\]""", RegexOption.IGNORE_CASE)
        val MORE = Regex("-more-")
        val AT_SIGN = Regex("by typing the '@'")
        val ANY_KEY = Regex("any key", RegexOption.IGNORE_CASE)
    }

    fun colour(index: Int): Int = palette.getOrElse(index) { android.graphics.Color.WHITE }
}

/**
 * One term row (cells of codepoint, attr) cut into its pieces: a run of two or more blanks ends one, a single blank
 * stays inside it, and a piece takes the attr of its first character.  GameState.swift's splitStatusRow does the
 * same (both are tested on the same row).
 */
internal fun splitStatusRow(term: IntArray, y: Int, cols: Int): List<Pair<String, Int>> {
    val out = mutableListOf<Pair<String, Int>>()
    val text = StringBuilder()
    var attr = 0
    var spaces = 0
    fun flush() { if (text.isNotEmpty()) out += text.toString() to attr; text.setLength(0) }
    for (x in 0 until cols) {
        val cp = term[2 * (y * cols + x)]
        if (cp == ' '.code || cp == 0) { if (++spaces >= 2) flush(); continue }
        if (spaces == 1) text.append(' ')
        if (text.isEmpty()) attr = term[2 * (y * cols + x) + 1]
        spaces = 0
        text.appendCodePoint(cp)
    }
    flush()
    return out
}
