/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.keyboard

import org.fcitx.fcitx5.android.core.pinyinKeyBit
import org.junit.Assert.*
import org.junit.Test

class AdjacentKeyGapTest {
    private val left = TapKeyBounds(0, 0, 40, 56, 4, 5)
    private val right = TapKeyBounds(40, 0, 86, 56, 4, 5)
    private val preferH = pinyinKeyBit('h')
    private val preferG = pinyinKeyBit('g')

    @Test fun eitherKeyCanBorrowTheFacingMarginOfItsImmediateNeighbor() {
        assertTrue(preferAdjacentKey(left, right, 36f, 25f, 'g', 'h', preferH))
        assertTrue(preferAdjacentKey(left, right, 39.9f, 25f, 'g', 'h', preferH))
        assertTrue(preferAdjacentKey(right, left, 40f, 25f, 'h', 'g', preferG))
        assertTrue(preferAdjacentKey(right, left, 43.9f, 25f, 'h', 'g', preferG))
        assertFalse(preferAdjacentKey(left, right, 35.9f, 25f, 'g', 'h', preferH))
        assertFalse(preferAdjacentKey(right, left, 44f, 25f, 'h', 'g', preferG))
    }

    @Test fun edgesVerticalGapsAndSplitSeamsStayWithTheirOriginalTargets() {
        assertFalse(preferAdjacentKey(left, right, 2f, 25f, 'g', 'h', preferH))
        assertFalse(preferAdjacentKey(left, right, -1f, 25f, 'g', 'h', preferH))
        assertFalse(preferAdjacentKey(left, right, 39f, 4.9f, 'g', 'h', preferH))
        assertFalse(preferAdjacentKey(left, right, 39f, 51f, 'g', 'h', preferH))
        assertFalse(preferAdjacentKey(left, right.copy(top = 24), 39f, 15f, 'g', 'h', preferH))
        assertFalse(preferAdjacentKey(left, right.copy(left = 50), 39f, 25f, 'g', 'h', preferH))
        assertFalse(preferAdjacentKey(left.copy(horizontalMargin = 0), right, 39f, 25f, 'g', 'h', preferH))
    }

    @Test fun contextCanBreakALegalTieWithinTheSameFacingMargin() {
        val both = preferG or preferH
        assertTrue(preferAdjacentKey(left, right, 39f, 25f, 'g', 'h', both, 'h'))
        assertTrue(preferAdjacentKey(right, left, 43f, 25f, 'h', 'g', both, 'g'))
        assertFalse(preferAdjacentKey(left, right, 39f, 25f, 'g', 'h', both, 'g'))
        assertFalse(preferAdjacentKey(left, right, 35f, 25f, 'g', 'h', both, 'h'))
        assertFalse(preferAdjacentKey(left, right.copy(left = 50), 39f, 25f, 'g', 'h', both, 'h'))
    }

    @Test fun tiesBothUnlikelyAndNonInputKeysKeepTheOriginalTarget() {
        assertFalse(preferAdjacentKey(left, right, 39f, 25f, 'g', 'h', preferG or preferH))
        assertFalse(preferAdjacentKey(left, right, 39f, 25f, 'g', 'h', pinyinKeyBit('z')))
        assertFalse(preferAdjacentKey(left, right, 39f, 25f, 'h', 'h', preferH))
        assertFalse(preferAdjacentKey(left, right, 39f, 25f, ' ', 'h', preferH))
        assertFalse(preferAdjacentKey(left, right, 39f, 25f, 'g', '=', preferH))
    }
}
