/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.core

internal fun pinyinKeyBit(key: Char): Long = when (key) {
    in 'a'..'z' -> 1L shl (key - 'a')
    in '0'..'9' -> 1L shl (26 + (key - '0'))
    ';' -> 1L shl 36
    else -> 0L
}

data class TapKeyPrediction(val eligibleKeys: Long, val contextKey: Char? = null)

/** An index of complete sound codes. Prediction is limited to unfinished syllables. */
internal class PinyinTapPredictor(codes: Iterable<String>) {
    private class Node {
        val children = HashMap<Char, Node>()
        var nextKeys = 0L
        var complete = false
    }

    private val root = Node()

    init {
        for (code in codes) {
            if (code.isEmpty() || code.any { pinyinKeyBit(it) == 0L }) continue
            var node = root
            for (key in code) {
                node.nextKeys = node.nextKeys or pinyinKeyBit(key)
                node = node.children.getOrPut(key) { Node() }
            }
            node.complete = true
        }
    }

    /** Raw input is ASCII for these presets, so byte offsets and character indices agree. */
    fun nextKeys(raw: String, caretBytes: Int): Long {
        if (raw.isEmpty() || raw.length > MaxInputLength || caretBytes != raw.length ||
            raw.any { it != '\'' && pinyinKeyBit(it) == 0L }
        ) return 0L

        val start = raw.lastIndexOf('\'') + 1
        var boundaries = 1L shl start
        var keys = 0L
        for (offset in start until raw.length) {
            if (boundaries and (1L shl offset) == 0L) continue
            var node = root
            for (position in offset until raw.length) {
                node = node.children[raw[position]] ?: break
                if (node.complete) boundaries = boundaries or (1L shl (position + 1))
                if (position == raw.lastIndex) keys = keys or node.nextKeys
            }
        }
        // A complete interpretation can start a new syllable. Leave that tap neutral.
        return if (boundaries and (1L shl raw.length) == 0L) keys else 0L
    }

    companion object {
        const val MaxInputLength = 60
        const val AssetPath = "keyboard/pinyin-touch-codes.tsv"

        fun isWanxiangSchema(schema: String): Boolean = when (schema) {
            "wanxiang", "wanxiang_9key", "wanxiang_14key", "wanxiang_17key", "wanxiang_18key" -> true
            else -> false
        }

        fun readProfiles(lines: Sequence<String>): Map<String, Lazy<PinyinTapPredictor>> = lines
            .filter { it.startsWith('$') && '\t' in it }
            .associate { line ->
                val mode = line.substringBefore('\t')
                val codes = line.substringAfter('\t')
                mode to lazy(LazyThreadSafetyMode.NONE) {
                    PinyinTapPredictor(codes.splitToSequence(' ').asIterable())
                }
            }

        // The runtime setting is a header followed by (value, label, selected) rows.
        fun selectedProfile(descriptor: Array<String>): String? {
            if (descriptor.size < 6 || (descriptor.size - 3) % 3 != 0) return null
            var selected: String? = null
            for (i in 3 until descriptor.size step 3) {
                if (descriptor[i + 2] != "1") continue
                if (selected != null) return null
                val mode = descriptor[i].removePrefix("\$")
                if (mode.isEmpty()) return null
                selected = "\$$mode"
            }
            return selected
        }
    }
}
