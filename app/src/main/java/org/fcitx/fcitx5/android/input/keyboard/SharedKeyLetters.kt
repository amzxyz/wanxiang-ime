/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */
package org.fcitx.fcitx5.android.input.keyboard

internal fun normalizeSharedKeyLetters(letters: List<*>): List<String>? {
    if (letters.isEmpty()) return emptyList()
    if (letters.size !in 2..4) return null
    val normalized = letters.map { value ->
        val letter = (value as? String)?.singleOrNull() ?: return null
        if (letter !in 'a'..'z' && letter !in 'A'..'Z') return null
        letter.lowercase()
    }
    return normalized.takeIf { it.toSet().size == it.size }
}
