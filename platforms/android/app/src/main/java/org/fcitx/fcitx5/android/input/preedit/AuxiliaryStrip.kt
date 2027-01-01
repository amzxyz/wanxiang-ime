/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.preedit

import android.content.Context
import android.graphics.Canvas
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.InsetDrawable
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import android.graphics.Paint
import android.view.Gravity
import android.view.View
import android.widget.HorizontalScrollView
import android.widget.LinearLayout
import android.widget.TextClock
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
    private val select: (AuxiliaryTarget) -> Unit,
    private val keyboardRow: Boolean
) : LinearLayout(ctx) {
    private val scroller = HorizontalScrollView(ctx).apply { isHorizontalScrollBarEnabled = false }
    private val row = LinearLayout(ctx).apply { gravity = Gravity.CENTER_VERTICAL }
    private var panel: AuxiliaryPanel? = null
    private var fontGeneration = FontProviders.fontGeneration
    private var mainSize = 0f

    private val prefs = AppPrefs.getInstance().keyboard
    private val gradient by prefs.auxiliaryGradient
    private var colors = prefs.candidateAccent.getValue().capsule(theme, theme.backgroundColor)

    fun configureColors(surface: Int) {
        colors = prefs.candidateAccent.getValue().capsule(theme, surface)
        background = if (gradient) {
            val start = colors.start
            val fill = GradientDrawable(GradientDrawable.Orientation.LEFT_RIGHT, intArrayOf(
                start, ColorUtils.setAlphaComponent(start, android.graphics.Color.alpha(start) / 2),
                ColorUtils.setAlphaComponent(start, 0)
            )).apply { cornerRadius = dp(100).toFloat() }
            if (keyboardRow) InsetDrawable(fill, 0, dp(2), 0, dp(2)) else fill
        } else null
        // InsetDrawable reports its insets as view padding. Keep the full-height
        // labels and touch targets, including when the gradient is disabled.
        setPadding(0, 0, 0, 0)
        // Rebind labels on the next panel update after a preference change.
        fontGeneration = -1
        invalidate()
    }

    init {
        configureColors(theme.backgroundColor)
        gravity = Gravity.CENTER_VERTICAL
        visibility = GONE
        // The marker stays at the boundary even if the user scrolls the words.
        // It is not part of the preedit, the selectable list or TalkBack order.
        val marker = object : View(ctx) {
            private val ink = Paint(Paint.ANTI_ALIAS_FLAG).apply {
                strokeWidth = 1.7f * resources.displayMetrics.density
                strokeCap = Paint.Cap.ROUND
            }

            override fun onDraw(canvas: Canvas) {
                ink.color = colors.arrow
                val x = width / 2f
                val y = height / 2f
                val dx = dp(5) / 2f
                val dy = dp(9) / 2f
                canvas.drawLine(x - dx, y - dy, x + dx, y, ink)
                canvas.drawLine(x - dx, y + dy, x + dx, y, ink)
            }
        }
        marker.importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_NO
        addView(marker, dp(22), dp(20))
        scroller.addView(row, LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT)
        addView(scroller, LayoutParams.WRAP_CONTENT, LayoutParams.WRAP_CONTENT)
    }

    private var dateAction: ((String) -> Unit)? = null

    fun bind(value: AuxiliaryPanel?, idleDate: ((String) -> Unit)? = null) {
        val generation = FontProviders.fontGeneration
        val size = candidateSizeSp?.invoke()
            ?: FontProviders.getFontSize("cand_font", FontProviders.DEFAULT_CANDIDATE_FONT_SIZE)
        if (dateAction === idleDate && panel == value && fontGeneration == generation && mainSize == size) return
        mainSize = size
        val resetScroll = panel?.candidates?.map { it.text } != value?.candidates?.map { it.text }
        dateAction = idleDate
        panel = value
        fontGeneration = generation
        // A new revision invalidates every old touch target, including a finger still down.
        row.removeAllViews()
        if (idleDate != null) {
            // TextClock follows date and time-zone changes while the keyboard stays open.
            row.addView(TextClock(context).apply {
                format12Hour = "yyyy年M月d日"
                format24Hour = format12Hour
                styleLabel()
                setOnClickListener {
                    if (parent === row && dateAction === idleDate && isShown) idleDate(text.toString())
                }
            })
            scroller.scrollTo(0, 0)
            visibility = VISIBLE
            return
        }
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
                setOnClickListener { select(word.target) }
            })
        }
        visibility = VISIBLE
        if (resetScroll) scroller.scrollTo(0, 0)
    }

    private fun label(value: String) = TextView(context).apply {
        text = value
        styleLabel()
    }

    private fun TextView.styleLabel() {
        setTextColor(colors.ink)
        textSize = (mainSize * 2f / 3f).coerceAtLeast(minOf(mainSize, 11f))
        typeface = FontProviders.resolveTypeface("cand_font", typeface)
        setSingleLine()
        gravity = Gravity.CENTER
        minimumWidth = dp(36)
        minimumHeight = dp(36)
        setPadding(dp(9), 0, dp(9), 0)
    }
}
