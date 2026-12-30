/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.preedit

import android.content.Context
import android.graphics.Canvas
import android.graphics.Paint
import android.view.Gravity
import android.view.View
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
    private val candidateSizeSp: (() -> Float)?,
    private val select: (AuxiliaryTarget) -> Unit
) : LinearLayout(ctx) {
    private val scroller = HorizontalScrollView(ctx).apply { isHorizontalScrollBarEnabled = false }
    private val row = LinearLayout(ctx).apply { gravity = Gravity.CENTER_VERTICAL }
    private var panel: AuxiliaryPanel? = null
    private var fontGeneration = FontProviders.fontGeneration
    private var mainSize = 0f

    init {
        gravity = Gravity.CENTER_VERTICAL
        visibility = GONE
        // The marker stays at the boundary even if the user scrolls the words.
        // It is not part of the preedit, the selectable list or TalkBack order.
        val marker = object : View(ctx) {
            private val ink = Paint(Paint.ANTI_ALIAS_FLAG).apply {
                color = ColorUtils.blendARGB(theme.keyTextColor, theme.accentKeyBackgroundColor, 0.5f)
                strokeWidth = 1.7f * resources.displayMetrics.density
                strokeCap = Paint.Cap.ROUND
            }

            override fun onDraw(canvas: Canvas) {
                val x = width / 2f
                val y = height / 2f
                val dx = dp(5) / 2f
                val dy = dp(9) / 2f
                canvas.drawLine(x - dx, y - dy, x + dx, y, ink)
                canvas.drawLine(x - dx, y + dy, x + dx, y, ink)
            }
        }
        marker.importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_NO
        addView(marker, dp(16), dp(20))
        scroller.addView(row, LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT)
        addView(scroller, LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT)
    }

    fun bind(value: AuxiliaryPanel?) {
        val generation = FontProviders.fontGeneration
        val size = candidateSizeSp?.invoke()
            ?: FontProviders.getFontSize("cand_font", FontProviders.DEFAULT_CANDIDATE_FONT_SIZE)
        if (panel == value && fontGeneration == generation && mainSize == size) return
        mainSize = size
        val resetScroll = panel?.candidates?.map { it.text } != value?.candidates?.map { it.text }
        panel = value
        fontGeneration = generation
        // A new revision invalidates every old touch target, including a finger still down.
        row.removeAllViews()
        if (value == null || (value.tips.isEmpty() && value.candidates.isEmpty())) {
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
        if (resetScroll) scroller.scrollTo(0, 0)
    }

    private fun label(value: String) = TextView(context).apply {
        text = value
        setTextColor(theme.keyTextColor)
        textSize = (mainSize * 2f / 3f).coerceAtLeast(minOf(mainSize, 11f))
        typeface = FontProviders.resolveTypeface("cand_font", typeface)
        setSingleLine()
        gravity = Gravity.CENTER
        minimumWidth = dp(36)
        minimumHeight = dp(32)
        setPadding(dp(9), 0, dp(9), 0)
    }
}
