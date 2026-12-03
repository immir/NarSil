package org.narsil.android

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.SpanStyle
import androidx.compose.ui.text.buildAnnotatedString
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.withStyle
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

/** A thing a seed puts on a level: what it is, its name, where, and what it gives (name, effect) lines beneath. */
data class SeedEntry(val kind: String, val title: String, val at: String, val lines: List<Pair<String, String>>)

/** One level of a seed's summary. */
data class SeedLevel(val heading: String, val entries: List<SeedEntry>)

private val LEVEL = Regex("""(\d+) ft v(\d+)""")
private val PLACE = Regex("""^\((\d+),(\d+)\):? ?(.*)$""")

/** Splits "a; b = x; bad: y" into items, keeping a "bad:" clause with the item before it. */
private fun items(text: String): List<String> =
    text.split("; ").fold(emptyList<String>()) { acc, s -> if (s.startsWith("bad:") && acc.isNotEmpty()) acc.dropLast(1) + (acc.last() + "; " + s) else acc + s }

private fun named(text: String): Pair<String, String> =
    text.substringBefore(" = ") to (if (" = " in text) text.substringAfter(" = ") else "")

/** The catalog's text for one seed (seed_summary), as levels of entries. */
fun parseSeedSummary(lines: List<String>): List<SeedLevel> {
    val levels = mutableListOf<SeedLevel>()
    var heading = ""
    var entries = mutableListOf<SeedEntry>()
    fun flush() { if (heading.isNotEmpty()) levels += SeedLevel(heading, entries); entries = mutableListOf() }
    for (l in lines) {
        LEVEL.matchEntire(l)?.let { m ->
            flush()
            val visit = m.groupValues[2].toInt()
            heading = "${m.groupValues[1]} ft" + if (visit > 1) " · visit $visit" else ""
            return@let
        } ?: run {
            val body = l.trim()
            val kind = body.substringBefore(' ')
            val rest = body.substringAfter(' ', "")
            when (kind) {
                "item" -> PLACE.matchEntire(rest)?.let { p ->
                    val (name, effect) = named(p.groupValues[3])
                    entries += SeedEntry("item", name, "(${p.groupValues[1]},${p.groupValues[2]})", if (effect.isEmpty()) emptyList() else listOf("" to effect))
                }
                "chest" -> PLACE.matchEntire(rest)?.let { p ->
                    entries += SeedEntry("chest", "Chest", "(${p.groupValues[1]},${p.groupValues[2]})", items(p.groupValues[3]).map(::named))
                }
                "forge" -> PLACE.matchEntire(rest)?.let { p -> entries += SeedEntry("forge", "Forge", "(${p.groupValues[1]},${p.groupValues[2]})", emptyList()) }
                "vault" -> entries += SeedEntry("vault", rest, "", emptyList())
                "boss", "mon" -> {
                    val m = Regex("""^(.*?) \((\d+),(\d+)\):? ?(.*)$""").matchEntire(rest)
                    if (m != null) {
                        val tail = m.groupValues[4]
                        val carries = Regex("""carries (.*?)(?:\. [Dd]rops|$)""").find(tail)?.groupValues?.get(1)
                        val drops = Regex("""[Dd]rops (.*)$""").find(tail)?.groupValues?.get(1)
                        entries += SeedEntry(kind, m.groupValues[1], "(${m.groupValues[2]},${m.groupValues[3]})",
                            (carries?.let { items(it).map { s -> named(s).let { n -> "carries" to n.first + if (n.second.isEmpty()) "" else " = " + n.second } } } ?: emptyList()) +
                            (drops?.let { items(it).map { s -> named(s).let { n -> "drops" to n.first + if (n.second.isEmpty()) "" else " = " + n.second } } } ?: emptyList()))
                    }
                }
                else -> {}
            }
            Unit
        }
    }
    flush()
    return levels
}

private fun kindColour(kind: String, artefact: Boolean) = when {
    kind == "boss" -> Ui.Bad
    kind == "mon" -> Ui.Warn
    kind == "forge" -> Ui.Warn
    kind == "vault" -> Ui.Verse
    kind == "chest" -> Ui.Summary
    artefact -> Ui.Gold
    else -> Ui.Text
}

/** A seed's summary: one block per level, a coloured tag and name for each thing on it, and what it gives beneath. */
@Composable
fun SeedSummaryView(lines: List<String>) {
    val levels = parseSeedSummary(lines)
    if (levels.isEmpty()) { Text("Nothing notable.", color = Ui.Sub, fontSize = 13.sp); return }
    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
        levels.forEach { level ->
            Column(Modifier.fillMaxWidth().background(Color(0x14FFFFFF), RoundedCornerShape(8.dp)).padding(10.dp), verticalArrangement = Arrangement.spacedBy(6.dp)) {
                Text(level.heading, color = Ui.Gold, fontWeight = FontWeight.SemiBold, fontSize = 14.sp)
                level.entries.forEach { e ->
                    val artefact = e.title.startsWith("the ")
                    val colour = kindColour(e.kind, artefact)
                    Column {
                        Row(verticalAlignment = androidx.compose.ui.Alignment.Top) {
                            Text(e.kind.uppercase(), color = colour, fontSize = 10.sp, fontWeight = FontWeight.Bold, modifier = Modifier.padding(top = 3.dp, end = 8.dp))
                            Text(buildAnnotatedString {
                                withStyle(SpanStyle(color = colour, fontWeight = if (artefact || e.kind == "boss") FontWeight.SemiBold else FontWeight.Normal)) { append(e.title) }
                                if (e.at.isNotEmpty()) withStyle(SpanStyle(color = Ui.Sub, fontSize = 11.sp)) { append("  ${e.at}") }
                            }, fontSize = 13.sp)
                        }
                        e.lines.forEach { (label, text) ->
                            val name = text.substringBefore(" = ")
                            val effect = if (" = " in text) text.substringAfter(" = ") else ""
                            Text(buildAnnotatedString {
                                if (label.isNotEmpty()) withStyle(SpanStyle(color = Ui.Sub)) { append("$label ") }
                                if (e.kind == "item") withStyle(SpanStyle(color = Ui.Summary)) { append(text) }
                                else {
                                    withStyle(SpanStyle(color = if (name.startsWith("the ")) Ui.Gold else Ui.Body)) { append(name) }
                                    if (effect.isNotEmpty()) withStyle(SpanStyle(color = Ui.Summary)) { append("  $effect") }
                                }
                            }, fontSize = 12.sp, lineHeight = 15.sp, modifier = Modifier.padding(start = 30.dp, top = 1.dp))
                        }
                    }
                }
            }
        }
    }
}
