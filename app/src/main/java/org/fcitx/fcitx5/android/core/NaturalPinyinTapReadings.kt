/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.core

/** Associates the engine's existing first candidate with an exact two-key pronunciation. */
internal class NaturalPinyinTapReadings private constructor(private val charactersByCode: Map<String, String>) {
    fun contextualKey(raw: String, candidate: String, eligibleKeys: Long): Char? {
        if (raw.length < 3 || raw.length % 2 == 0 || raw.any { it !in 'a'..'z' }) return null
        val syllableCount = raw.length / 2 + 1
        if (candidate.codePointCount(0, candidate.length) != syllableCount) return null

        var start = 0
        for (i in 0 until syllableCount - 1) {
            val end = candidate.offsetByCodePoints(start, 1)
            val code = raw.substring(i * 2, i * 2 + 2)
            if (charactersByCode[code]?.contains(candidate.substring(start, end)) != true) return null
            start = end
        }

        val lastCharacter = candidate.substring(start)
        val initial = raw.last().toString()
        var matched: Char? = null
        for (key in 'a'..'z') {
            if (eligibleKeys and pinyinKeyBit(key) == 0L) continue
            if (charactersByCode[initial + key]?.contains(lastCharacter) != true) continue
            if (matched != null) return null
            matched = key
        }
        return matched
    }

    companion object {
        const val Mode = "\$zrm"
        const val AssetPath = "keyboard/zrm-touch-readings.tsv"
        const val DictionaryPath = "dicts/zi.dict.yaml"

        fun read(codeLines: Sequence<String>, dictionaryLines: Sequence<String>): NaturalPinyinTapReadings {
            val codesByReading = mutableMapOf<String, MutableList<String>>()
            for (line in codeLines) {
                val code = line.substringBefore('\t')
                if (code.length != 2 || code.any { it !in 'a'..'z' } || '\t' !in line) continue
                for (reading in line.substringAfter('\t').split(' ')) {
                    if (reading.isNotEmpty()) codesByReading.getOrPut(reading) { mutableListOf() }.add(code)
                }
            }

            val byCode = mutableMapOf<String, StringBuilder>()
            for (line in dictionaryLines) {
                val tab = line.indexOf('\t')
                if (tab <= 0 || line.startsWith('#') || line.codePointCount(0, tab) != 1) continue
                val reading = line.substringAfter('\t').substringBefore('\t')
                for (code in codesByReading[reading].orEmpty()) {
                    byCode.getOrPut(code) { StringBuilder() }.append(line, 0, tab)
                }
            }
            return NaturalPinyinTapReadings(byCode.mapValues { it.value.toString() })
        }
    }
}
