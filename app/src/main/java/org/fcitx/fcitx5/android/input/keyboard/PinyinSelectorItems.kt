/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.keyboard

import org.fcitx.fcitx5.android.core.CandidateAction
import org.fcitx.fcitx5.android.core.CandidateTabActionContext
import org.fcitx.fcitx5.android.core.CandidateTabActionTarget
import java.text.Normalizer

internal data class PinyinSelectorItem(
    val label: String,
    val inputSession: Long,
    val target: CandidateTabActionTarget? = null,
    val rawToneStem: String? = null,
)

internal fun pinyinSelectorItems(
    symbols: List<String>,
    tabs: Array<CandidateAction>,
    composingSession: Long?,
    inputSession: Long,
): List<PinyinSelectorItem> {
    if (composingSession != inputSession) {
        return symbols.map { PinyinSelectorItem(it, inputSession) }
    }
    return tabs.mapNotNull { tab ->
        val target = tab.tabTarget ?: return@mapNotNull null
        if (tab.isSeparator || tab.text.isBlank() || target.context.inputSession != inputSession) return@mapNotNull null
        PinyinSelectorItem(tab.text, inputSession, target)
    }
}

/** The display level follows the next verified set of engine targets after a tap. */
internal class PinyinSelectorPresentation(private val symbols: List<String>) {
    private data class ToneRequest(val rawStem: String, val source: CandidateTabActionContext)

    private var toneRequest: ToneRequest? = null

    fun onSelect(item: PinyinSelectorItem) {
        val stem = item.rawToneStem
        val context = item.target?.context
        toneRequest = if (stem != null && context != null) ToneRequest(stem, context) else null
    }

    fun items(
        tabs: Array<CandidateAction>,
        composingSession: Long?,
        inputSession: Long,
        pinyinToneLabels: Boolean,
        showOriginalCodes: Boolean = false,
    ): List<PinyinSelectorItem> {
        val items = pinyinSelectorItems(symbols, tabs, composingSession, inputSession)
        if (!pinyinToneLabels || composingSession != inputSession) {
            toneRequest = null
            return items
        }
        val request = toneRequest?.takeIf { it.source.inputSession == inputSession }
        toneRequest = request
        val version = items.firstOrNull()?.target?.context?.version
        if (request != null && (version == null || version < request.source.version)) {
            toneRequest = null
        } else if (request != null && version != request.source.version) {
            val tones = items.mapNotNull { item ->
                if (splitToneCode(item.label) != request.rawStem) null
                else if (showOriginalCodes) item
                else item.copy(label = toneLabel(request.rawStem, item.label.last()))
            }
            if (tones.isNotEmpty() && tones.size == items.size) return tones
            toneRequest = null
        }
        val toneStems = items.mapNotNullTo(mutableSetOf()) { splitToneCode(it.label) }
        if (items.none { it.label in toneStems }) return items
        return items.mapNotNull { item ->
            if (splitToneCode(item.label) != null) null
            else item.copy(
                label = if (showOriginalCodes) item.label else plainPinyin(item.label),
                rawToneStem = item.label.takeIf { it in toneStems }
            )
        }
    }

    private fun splitToneCode(code: String): String? {
        if (code.length < 2 || code.last() !in "7890") return null
        val stem = code.dropLast(1)
        return stem.takeIf { it.all { c -> c in 'a'..'z' || c in 'A'..'Z' } }
    }

    private fun plainPinyin(code: String): String {
        val lower = code.lowercase()
        return lower.replace('v', if (lower.first() in "jqxy") 'u' else 'ü')
    }

    private fun toneLabel(rawStem: String, tone: Char): String {
        val stem = plainPinyin(rawStem)
        val accent = when (tone) {
            '7' -> '\u0304'
            '8' -> '\u0301'
            '9' -> '\u030C'
            else -> '\u0300'
        }
        val index = stem.indexOf('a').takeIf { it >= 0 }
            ?: stem.indexOf('e').takeIf { it >= 0 }
            ?: stem.indexOf("ou").takeIf { it >= 0 }
            ?: stem.indexOfLast { it in "iouü" }.takeIf { it >= 0 }
            ?: stem.indexOfFirst { it in "mn" }.takeIf { it >= 0 }
            ?: return stem
        return Normalizer.normalize(stem.substring(0, index + 1) + accent + stem.substring(index + 1), Normalizer.Form.NFC)
    }
}
