/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.preedit

import android.content.Context
import android.view.Gravity
import android.widget.HorizontalScrollView
import android.widget.LinearLayout
import android.widget.TextView
import androidx.core.graphics.ColorUtils
import org.fcitx.fcitx5.android.core.AuxiliaryPanel
import org.fcitx.fcitx5.android.core.AuxiliaryTarget
import org.fcitx.fcitx5.android.data.theme.Theme
import org.fcitx.fcitx5.android.input.font.FontProviders
import splitties.dimensions.dp

/** A separate touch surface. Nothing in this row contributes to editor text or cursor offsets. */
internal class AuxiliaryStrip(
    ctx: Context,
    private val theme: Theme,
    private val select: (AuxiliaryTarget) -> Unit
) : HorizontalScrollView(ctx) {
    private val row = LinearLayout(ctx).apply { gravity = Gravity.CENTER_VERTICAL }
    private var panel: AuxiliaryPanel? = null
    private var fontGeneration = FontProviders.fontGeneration

    init {
        isHorizontalScrollBarEnabled = false
        visibility = GONE
        addView(row, LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT)
    }

    fun bind(value: AuxiliaryPanel?) {
        val generation = FontProviders.fontGeneration
        if (panel == value && fontGeneration == generation) return
        val resetScroll = panel?.candidates?.map { it.text } != value?.candidates?.map { it.text }
        panel = value
        fontGeneration = generation
        // A new revision invalidates every old touch target, including a finger still down.
        row.removeAllViews()
        if (value == null) {
            visibility = GONE
            return
        }
        for (tip in value.tips) {
            row.addView(label(tip.text).apply {
                if (tip.level == "error") setTextColor(ColorUtils.blendARGB(theme.keyTextColor, 0xffdf413b.toInt(), 0.7f))
            })
        }
        for (word in value.candidates) {
            row.addView(label(word.text).apply {
                if (word.comment.isNotEmpty()) contentDescription = "${word.text} ${word.comment}"
                setBackgroundColor(ColorUtils.setAlphaComponent(theme.accentKeyBackgroundColor, 24))
                setOnClickListener { select(word.target) }
            })
        }
        visibility = VISIBLE
        if (resetScroll) scrollTo(0, 0)
    }

    private fun label(value: String) = TextView(context).apply {
        text = value
        setTextColor(theme.keyTextColor)
        textSize = FontProviders.getFontSize("preedit_font", 16f)
        typeface = FontProviders.resolveTypeface("preedit_font", typeface)
        setSingleLine()
        gravity = Gravity.CENTER
        minimumWidth = dp(36)
        minimumHeight = dp(32)
        setPadding(dp(9), 0, dp(9), 0)
    }
}
