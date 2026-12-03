/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class NaturalPinyinTapReadingsTest {
    private val readings = NaturalPinyinTapReadings.read(
        sequenceOf("ni\tnǐ", "ta\ttā", "al\tǎi", "zl\tzài zǎi", "zb\tzǒu", "zv\tzuì", "za\tzǎ", "ze\tzé"),
        sequenceOf("# YAML header", "你\tnǐ\t42", "他\ttā\t40", "𠼞\tǎi\t1", "在\tzài\t30", "在\tzǎi\t1",
            "走\tzǒu\t20", "最\tzuì\t15", "咋\tzǎ\t5", "咋\tzé\t4", "我再\tzài\t2"),
    )
    private val allowed = "lbvae".fold(0L) { keys, key -> keys or pinyinKeyBit(key) }

    @Test fun aCandidateWithAnExactPathBreaksTheTieBetweenLegalKeys() {
        assertEquals('l', readings.contextualKey("niz", "你在", allowed))
        assertEquals('b', readings.contextualKey("niz", "你走", allowed))
        assertEquals('v', readings.contextualKey("niz", "你最", allowed))
        assertEquals('l', readings.contextualKey("alz", "𠼞在", allowed))
    }

    @Test fun ambiguousAndIncompleteCandidateEvidenceStaysNeutral() {
        assertNull(readings.contextualKey("niz", "你咋", allowed))
        assertNull(readings.contextualKey("niz", "他在", allowed))
        assertNull(readings.contextualKey("niz", "你再", allowed))
        assertNull(readings.contextualKey("niz", "你在这里", allowed))
        assertNull(readings.contextualKey("niz", "你在", pinyinKeyBit('b')))
        assertNull(readings.contextualKey("nizl", "你在", allowed))
        assertNull(readings.contextualKey("ni'az", "你在", allowed))
        assertNull(readings.contextualKey("z", "在", allowed))
    }
}
