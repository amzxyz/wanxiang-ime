/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.core

import org.junit.Assert.*
import org.junit.Test

class PinyinTapPredictorTest {
    private val predictor = PinyinTapPredictor(listOf("ni", "nan", "zhong", "zhu", "zhe", "hang", "han"))

    @Test fun unfinishedSyllablesUseTheOriginalInputAndItsPossibleBoundaries() {
        assertEquals(pinyinKeyBit('g'), predictor.nextKeys("zhon", 4))
        assertEquals(pinyinKeyBit('g'), predictor.nextKeys("nizhon", 6))
        assertEquals(pinyinKeyBit('g'), predictor.nextKeys("ni'zhon", 7))
        assertEquals(pinyinKeyBit('o'), predictor.nextKeys("x'zh", 4) and pinyinKeyBit('o'))
        assertEquals(pinyinKeyBit('e') or pinyinKeyBit('o') or pinyinKeyBit('u'), predictor.nextKeys("zh", 2))
    }

    @Test fun decisionsAtSyllableBoundariesAndAwayFromTheCaretStayNeutral() {
        assertEquals(0L, predictor.nextKeys("han", 3))
        assertEquals(0L, predictor.nextKeys("nizhong", 7))
        assertEquals(0L, predictor.nextKeys("ni'", 3))
        assertEquals(0L, predictor.nextKeys("zhon", 3))
        assertEquals(0L, predictor.nextKeys("zh/@", 4))
        assertEquals(0L, predictor.nextKeys("ni".repeat(30) + "z", 61))
    }

    @Test fun differentModesOperateOnTheCodesTheirKeysSend() {
        val modes = PinyinTapPredictor.readProfiles(sequenceOf(
            "# Normal Prism codes", "\$t9\t64 4664", "\$zrm\tni vs", "\$pinyin_14key\tcs cas",
        ))
        assertEquals(pinyinKeyBit('4'), modes.getValue("\$t9").value.nextKeys("466", 3))
        assertEquals(pinyinKeyBit('4'), modes.getValue("\$t9").value.nextKeys("64466", 5))
        assertEquals(pinyinKeyBit('s'), modes.getValue("\$zrm").value.nextKeys("niv", 3))
        assertEquals(pinyinKeyBit('s'), modes.getValue("\$pinyin_14key").value.nextKeys("ca", 2))
        assertNull(modes["\$external"])
    }

    @Test fun onlyOneSelectedRuntimeValueDeterminesTheProfile() {
        val result = arrayOf(
            "输入方式", "1", "0",
            "\$pinyin", "全拼", "0",
            "\$flypy", "小鹤双拼", "1",
        )
        assertEquals("\$flypy", PinyinTapPredictor.selectedProfile(result))
        result[6] = "flypy"
        assertEquals("\$flypy", PinyinTapPredictor.selectedProfile(result))
        result[6] = ""
        assertNull(PinyinTapPredictor.selectedProfile(result))
        result[6] = "flypy"
        result[5] = "1"
        assertNull(PinyinTapPredictor.selectedProfile(result))
        assertNull(PinyinTapPredictor.selectedProfile(result.dropLast(1).toTypedArray()))
        assertNull(PinyinTapPredictor.selectedProfile(emptyArray()))
    }
}
