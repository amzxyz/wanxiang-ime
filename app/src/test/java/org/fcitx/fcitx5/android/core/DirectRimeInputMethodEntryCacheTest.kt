/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.core

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotSame
import org.junit.Assert.assertSame
import org.junit.Test

class DirectRimeInputMethodEntryCacheTest {
    @Test fun stableChinesePresentationReusesTheEntry() {
        val cache = DirectRimeInputMethodEntryCache()
        val first = cache.get(false, "wanxiang", "万象", "万象拼音")
        val second = cache.get(false, "wanxiang", "万象", "万象拼音")

        assertSame(first, second)
        assertEquals("fcitx-rime:wanxiang", second.subMode.icon)
        assertEquals("wanxiang", second.schemaId)
    }

    @Test fun englishInputTypeFollowsTheOptionsRevisionWithoutReadingOnEverySnapshot() {
        var choice = "key17"
        var reads = 0
        val cache = DirectRimeInputMethodEntryCache {
            reads++
            choice
        }
        fun english(revision: Long) = cache.get(false, "wanxiang_english", "万象英文", "万象拼音", revision)

        val first = english(1)
        assertEquals("key17", first.rimeInputType)
        assertSame(first, english(1))
        assertEquals(1, reads)

        choice = "key18"
        val switched = english(2)
        assertNotSame(first, switched)
        assertEquals("key18", switched.rimeInputType)
        assertEquals(null, cache.get(false, "wanxiang_17key", "万象拼音·17键", "万象拼音", 3).rimeInputType)
        assertEquals(2, reads)
    }

    @Test fun everyVisibleChineseOrResourceFieldInvalidatesTheEntry() {
        val cache = DirectRimeInputMethodEntryCache()
        val original = cache.get(false, "one", "方案一", "万象拼音")
        val renamedSchema = cache.get(false, "one", "方案甲", "万象拼音")
        val changedSchema = cache.get(false, "two", "方案甲", "万象拼音")
        val changedResource = cache.get(false, "two", "方案甲", "Rime")

        assertNotSame(original, renamedSchema)
        assertNotSame(renamedSchema, changedSchema)
        assertNotSame(changedSchema, changedResource)
        assertEquals("Rime", changedResource.name)
    }

    @Test fun asciiPresentationKeepsExplicitSchemaIdentity() {
        val cache = DirectRimeInputMethodEntryCache()
        val ascii = cache.get(true, "one", "方案一", "万象拼音")
        val hiddenSchemaChanged = cache.get(true, "two", "方案二", "万象拼音")
        val localized = cache.get(true, "two", "方案二", "Rime")
        val chinese = cache.get(false, "two", "方案二", "Rime")

        assertNotSame(ascii, hiddenSchemaChanged)
        assertEquals("two", hiddenSchemaChanged.schemaId)
        assertNotSame(hiddenSchemaChanged, localized)
        assertNotSame(localized, chinese)
        assertEquals("abc", localized.subMode.label)
        assertEquals("方案二", chinese.subMode.label)
    }

    @Test fun changingEngineSlotsInvalidatesAnOtherwiseIdenticalEntry() {
        val cache = DirectRimeInputMethodEntryCache()
        val firstSlot = cache.get(false, "wanxiang", "万象", "万象拼音")

        cache.clear()
        val secondSlot = cache.get(false, "wanxiang", "万象", "万象拼音")

        assertNotSame(firstSlot, secondSlot)
        assertEquals(firstSlot, secondSlot)
    }
}
