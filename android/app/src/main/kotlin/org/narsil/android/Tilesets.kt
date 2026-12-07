package org.narsil.android

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory

/**
 * Map tile sets.  Each is a folder under the game's lib/tiles (NarSil-Q's under lib-silq/tiles) holding one sheet, in any
 * resolution: the grid is [COLS] tiles across, as in MicroChasm's 16x16.png, so graf-mcm.prf maps to every sheet and
 * a tile's size is the sheet's width over [COLS].  A new set is a new folder; nothing here lists them.
 */
object Tilesets {
    const val COLS = 32
    const val DEFAULT = "microchasm"
    private val NAMES = mapOf("microchasm" to "MicroChasm", "narsil" to "NarSil flat",
        "iron-and-ash" to "Iron and Ash", "elven-manuscript" to "Elven Manuscript", "painted-legend" to "Painted Legend",
        "spirit-haunted" to "Spirit-Haunted")
    private val SHEET = Regex("""(?i).+\.(png|webp)""")

    data class Set(val id: String, val name: String, val asset: String)

    private fun lib(context: Context) = if (GameLauncher.game(context) == GameLauncher.Game.SILQ) "lib-silq" else "lib"

    /** The sets this game ships, the default first. */
    fun available(context: Context): List<Set> {
        val dir = "${lib(context)}/tiles"
        return runCatching {
            (context.assets.list(dir) ?: emptyArray()).mapNotNull { id ->
                val sheet = context.assets.list("$dir/$id")?.firstOrNull { SHEET.matches(it) } ?: return@mapNotNull null
                Set(id, NAMES[id] ?: id.replaceFirstChar { it.uppercase() }, "$dir/$id/$sheet")
            }
        }.getOrDefault(emptyList()).sortedBy { if (it.id == DEFAULT) "" else it.id }
    }

    /** A connecting piece of an autotile group: its tile ((row << 8) | column) and how many consecutive variants it has. */
    data class Piece(val tile: Int, val variants: Int)

    /** The set's autotile.txt (`kind:piece:row:col[:variants]` per line) as "kind:piece" -> piece, empty when it has none. */
    fun autotiles(context: Context, id: String): Map<String, Piece> {
        val sets = available(context)
        val set = sets.firstOrNull { it.id == id } ?: sets.firstOrNull() ?: return emptyMap()
        val path = set.asset.substringBeforeLast('/') + "/autotile.txt"
        return runCatching {
            context.assets.open(path).bufferedReader().useLines { lines ->
                lines.map { it.trim() }.filter { it.isNotEmpty() && !it.startsWith("#") }.mapNotNull { line ->
                    val f = line.split(':')
                    if (f.size < 4) return@mapNotNull null
                    val row = f[2].toIntOrNull() ?: return@mapNotNull null
                    val col = f[3].toIntOrNull() ?: return@mapNotNull null
                    "${f[0]}:${f[1]}" to Piece((row shl 8) or col, f.getOrNull(4)?.toIntOrNull() ?: 1)
                }.toMap()
            }
        }.getOrDefault(emptyMap())
    }

    /** The sheet of set [id] (the default's when [id] is not shipped), or null when no tiles are installed. */
    fun load(context: Context, id: String): Bitmap? {
        val sets = available(context)
        val set = sets.firstOrNull { it.id == id } ?: sets.firstOrNull() ?: return null
        return runCatching { context.assets.open(set.asset).use { BitmapFactory.decodeStream(it) } }.getOrNull()
    }
}
