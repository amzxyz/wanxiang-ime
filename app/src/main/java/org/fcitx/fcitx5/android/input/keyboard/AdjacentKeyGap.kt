/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.keyboard

import org.fcitx.fcitx5.android.core.pinyinKeyBit

internal data class TapKeyBounds(
    val left: Int,
    val top: Int,
    val right: Int,
    val bottom: Int,
    val horizontalMargin: Int,
    val verticalMargin: Int,
) {
    val faceLeft get() = left + horizontalMargin
    val faceRight get() = right - horizontalMargin
    val faceTop get() = top + verticalMargin
    val faceBottom get() = bottom - verticalMargin
}

/** Reassigns only the facing margin of an ordinary tap between two adjacent key cells. */
internal fun preferAdjacentKey(
    pressed: TapKeyBounds,
    adjacent: TapKeyBounds,
    x: Float,
    y: Float,
    pressedCode: Char,
    adjacentCode: Char,
    preferredKeys: Long,
    contextKey: Char? = null,
): Boolean {
    val pressedBit = pinyinKeyBit(pressedCode)
    val adjacentBit = pinyinKeyBit(adjacentCode)
    if (pressedBit == 0L || adjacentBit == 0L || preferredKeys and adjacentBit == 0L) return false
    if (preferredKeys and pressedBit != 0L && contextKey != adjacentCode) return false

    if (pressed.faceLeft >= pressed.faceRight || adjacent.faceLeft >= adjacent.faceRight ||
        x < pressed.left || x >= pressed.right ||
        y < maxOf(pressed.faceTop, adjacent.faceTop) ||
        y >= minOf(pressed.faceBottom, adjacent.faceBottom)
    ) return false

    return when {
        adjacent.left - pressed.right in 0..1 -> x >= pressed.faceRight
        pressed.left - adjacent.right in 0..1 -> x < pressed.faceLeft
        else -> false
    }
}
