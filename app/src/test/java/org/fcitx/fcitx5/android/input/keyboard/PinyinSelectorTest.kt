/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.keyboard

import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonObject
import org.fcitx.fcitx5.android.core.CandidateAction
import org.fcitx.fcitx5.android.core.CandidateTabActionContext
import org.fcitx.fcitx5.android.core.CandidateTabActionTarget
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class PinyinSelectorTest {
    private val session = 42L
    private val symbols = AuxBarConfig.defaultCodeChoiceSymbols

    private fun parseAuxBar(json: String) = AuxBarConfig.parse(Json.parseToJsonElement(
        """{"__meta__":{"aux_bar":$json}}"""
    ))

    @Test fun selectorIsOptInAndItsDefaultSymbolsHaveTheRequestedOrder() {
        val existing = parseAuxBar("""{"position":"left","size_percent":15}""")
        assertNull(existing?.codeChoiceSymbols)
        assertFalse(requireNotNull(existing).reservesBottomRow(4))
        val selector = parseAuxBar("""{"position":"left","size_percent":15,"code_choices":{}}""")
        assertEquals(listOf("，", "。", "？", "！"), selector?.codeChoiceSymbols?.take(4))
        assertTrue(symbols.size > 4)
    }

    @Test fun theEditorStoresWidthSymbolsAndBottomRowTogether() {
        val config = AuxBarConfig(AuxBarPosition.Left, 18f, listOf("·", "——", "🙂"), fullWidthBottomRow = true)
        assertEquals(config, parseAuxBar(JsonObject(config.toJsonFields()).toString()))
        assertTrue(config.reservesBottomRow(4))
        assertFalse(config.reservesBottomRow(1))
    }

    @Test fun inactiveOrPreviousEditorShowsSymbols() {
        for (composing in listOf(null, session - 1)) {
            val items = pinyinSelectorItems(symbols, emptyArray(), composing, session)
            assertEquals(symbols, items.map { it.label })
            assertTrue(items.all { it.inputSession == session && it.target == null })
        }
    }

    @Test fun codeChoicesKeepEngineOrderAndTheExactDropDownTargets() {
        val target = CandidateTabActionTarget(CandidateTabActionContext(session, 13), 4)
        val nextTarget = target.copy(id = 8)
        val stale = target.copy(context = target.context.copy(inputSession = session - 1))
        val tabs = arrayOf(choice("zhao", target), choice("", target, true),
            choice("cao", stale), choice("chao", nextTarget), choice("zh", null))
        val items = pinyinSelectorItems(symbols, tabs, session, session)
        assertEquals(listOf("zhao", "chao"), items.map { it.label })
        assertEquals(listOf(target, nextTarget), items.map { it.target })
    }

    @Test fun activeInputWithoutAvailableChoicesLeavesTheColumnEmpty() {
        assertTrue(pinyinSelectorItems(symbols, emptyArray(), session, session).isEmpty())
    }

    @Test fun firstLevelUsesBareSpellingsAndKeepsCaseSensitiveTargets() {
        val view = PinyinSelectorPresentation(symbols)
        val raw = tabs(13, "bU", "bU0", "bi", "bi9", "bu0", "ni", "ni9", "nu", "nu8")
        val first = view.items(raw, session, session, pinyinToneLabels = true)
        assertEquals(listOf("bu", "bi", "ni", "nu"), first.map { it.label })
        assertEquals(listOf("bU", "bi", "ni", "nu"), first.map { it.rawToneStem })
        assertEquals(listOf(0, 2, 5, 7), first.map { it.target!!.id })
        view.onSelect(first[0])
        assertEquals(first, view.items(raw, session, session, pinyinToneLabels = true))
        val nextRaw = tabs(14, "bU0", "bU7", "bU8", "bU9")
        val tones = view.items(nextRaw, session, session, pinyinToneLabels = true)
        assertEquals(listOf("bù", "bū", "bú", "bǔ"), tones.map { it.label })
        assertEquals(nextRaw.map { it.tabTarget }, tones.map { it.target })
    }

    @Test fun displayPreferenceChangesLabelsWithoutChangingLevelsOrTargets() {
        val view = PinyinSelectorPresentation(symbols)
        val raw = tabs(13, "bU", "bU0", "bU9", "ni", "ni0", "ni9")
        val firstOriginal = view.items(raw, session, session, pinyinToneLabels = true, showOriginalCodes = true)
        val firstConverted = view.items(raw, session, session, pinyinToneLabels = true)
        assertEquals(listOf("bU", "ni"), firstOriginal.map { it.label })
        assertEquals(listOf("bu", "ni"), firstConverted.map { it.label })
        assertEquals(firstConverted.map { it.target }, firstOriginal.map { it.target })

        view.onSelect(firstOriginal[1])
        val narrowed = tabs(14, "ni0", "ni9")
        val original = view.items(narrowed, session, session, pinyinToneLabels = true, showOriginalCodes = true)
        val converted = view.items(narrowed, session, session, pinyinToneLabels = true)
        assertEquals(listOf("ni0", "ni9"), original.map { it.label })
        assertEquals(listOf("nì", "nǐ"), converted.map { it.label })
        assertEquals(narrowed.map { it.tabTarget }, original.map { it.target })
        assertEquals(original.map { it.target }, converted.map { it.target })
    }

    @Test fun toneLabelsHandlePinyinVowelsAndLeaveTheEngineActionsIntact() {
        for ((stem, expected) in listOf(
            "ni" to "nǐ", "gui" to "guǐ", "lve" to "lüě", "ng" to "ňg", "ou" to "ǒu",
        )) {
            val view = PinyinSelectorPresentation(symbols)
            val first = view.items(tabs(5, stem, "${stem}9"), session, session, pinyinToneLabels = true)
            view.onSelect(first.single())
            val target = tabs(6, "${stem}9")
            val tone = view.items(target, session, session, pinyinToneLabels = true).single()
            assertEquals(expected, tone.label)
            assertEquals(target.single().tabTarget, tone.target)
        }
    }

    @Test fun unrelatedUpdatesAndOtherProjectionsCannotActivateTonePresentation() {
        val view = PinyinSelectorPresentation(symbols)
        val raw = tabs(11, "ni", "ni7", "ni9")
        assertEquals(raw.map { it.text }, view.items(raw, session, session, pinyinToneLabels = false).map { it.label })
        view.onSelect(view.items(raw, session, session, pinyinToneLabels = true).single())
        val unrelated = tabs(12, "bi7", "bi9")
        assertEquals(unrelated.map { it.text }, view.items(unrelated, session, session, pinyinToneLabels = true).map { it.label })
        assertEquals(listOf("ni9"), view.items(tabs(13, "ni9"), session, session, pinyinToneLabels = true).map { it.label })
        val legacy = tabs(14, "bu0", "bu7", "bu8", "bu9")
        assertEquals(legacy.map { it.text }, view.items(legacy, session, session, pinyinToneLabels = true).map { it.label })
        view.onSelect(view.items(raw, session, session, pinyinToneLabels = true).single())
        assertEquals(symbols, view.items(emptyArray(), null, session + 1, pinyinToneLabels = true).map { it.label })
    }

    private fun tabs(version: Long, vararg labels: String): Array<CandidateAction> =
        Array(labels.size) { id -> choice(labels[id], CandidateTabActionTarget(CandidateTabActionContext(session, version), id)) }

    private fun choice(text: String, target: CandidateTabActionTarget?, separator: Boolean = false) =
        CandidateAction(target?.id ?: -1, text, separator, "", false, false, target)
}
