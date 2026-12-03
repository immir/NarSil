package org.narsil.android

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Checkbox
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import org.narsil.android.NarSilNative as N

private const val MAX_DEPTH = 12
private const val MAX_VISITS = 5

/**
 * The dungeon seed (NB_PROMPT_TEXT with a seed page): type one or press Random; tick the box to see what the seed holds
 * (the seed catalog, made on the spot), down to a chosen depth and number of visits to each level.
 * The game remakes the prompt after every action, so this keeps no state of its own beyond the text being edited.
 */
@Composable
fun SeedPrompt(p: GameState.Prompt.Text, page: GameState.Prompt.SeedPage, onCancel: () -> Unit) {
    var text by remember(p) { mutableStateOf(p.initial) }
    fun act(action: String, show: Boolean = page.show, depth: Int = page.depth, visits: Int = page.visits, best: Boolean = page.best) =
        N.nativeAnswerText("\t$action\t${text.trim()}\t${if (show) 1 else 0}\t$depth\t$visits\t${if (best) 1 else 0}")
    AlertDialog(
        onDismissRequest = onCancel,
        title = { Text(p.title) },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                OutlinedTextField(text, { t -> if (t.length <= p.maxBytes && t.all { it.isDigit() }) text = t }, singleLine = true,
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number), modifier = Modifier.fillMaxWidth())
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Checkbox(page.show, { act("U", show = it) })
                    Text("Show what this seed holds", modifier = Modifier.weight(1f))
                    if (page.show) TextButton(onClick = { act("U") }) { Text("Update") }
                }
                if (page.show) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Checkbox(page.best, { act("U", best = it) })
                        Text("Only the best finds", modifier = Modifier.weight(1f))
                    }
                    Stepper("Deepest level", "${page.depth * 50} ft", page.depth > 1, page.depth < MAX_DEPTH,
                        { act("U", depth = page.depth - 1) }, { act("U", depth = page.depth + 1) })
                    Stepper("Visits to each level", "${page.visits}", page.visits > 1, page.visits < MAX_VISITS,
                        { act("U", visits = page.visits - 1) }, { act("U", visits = page.visits + 1) })
                    Column(Modifier.heightIn(max = 360.dp).verticalScroll(rememberScrollState())) { SeedSummaryView(page.summary) }
                }
            }
        },
        confirmButton = { TextButton(onClick = { N.nativeAnswerText(text.trim()) }) { Text("OK") } },
        dismissButton = {
            Row {
                TextButton(onClick = { act("R") }) { Text("Random") }
                TextButton(onClick = onCancel) { Text("Cancel") }
            }
        },
    )
}

@Composable
private fun Stepper(label: String, value: String, canDown: Boolean, canUp: Boolean, down: () -> Unit, up: () -> Unit) {
    Row(verticalAlignment = Alignment.CenterVertically) {
        Text(label, Modifier.weight(1f))
        TextButton(onClick = down, enabled = canDown) { Text("\u2212") }
        Text(value, Modifier.padding(horizontal = 4.dp))
        TextButton(onClick = up, enabled = canUp) { Text("+") }
    }
}
