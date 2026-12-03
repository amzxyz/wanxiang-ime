/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.keyboard

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.view.View
import androidx.core.graphics.ColorUtils
import androidx.recyclerview.widget.RecyclerView
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.core.CandidateAction
import org.fcitx.fcitx5.android.core.CandidateTabActionContext
import org.fcitx.fcitx5.android.core.CandidateTabActionTarget
import org.fcitx.fcitx5.android.core.FcitxEvent
import org.fcitx.fcitx5.android.data.theme.ThemePreset
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [35], qualifiers = "w360dp-h800dp-mdpi", application = FcitxApplication::class,
    shadows = [EditorApplicationShadow::class])
class PinyinSelectorViewTest {
    @Test fun drawsAnInsetTrackAndMovingThinThumbOnlyWhileChoicesOverflow() {
        val context = RuntimeEnvironment.getApplication()
        val theme = ThemePreset.PixelLight
        val selector = PinyinSelectorView(context, theme, 3, 2, emptyList()) { }
        selector.layoutDirection = View.LAYOUT_DIRECTION_LTR
        val list = selector.getChildAt(0) as RecyclerView
        val thumbColor = theme.keyTextColor
        val trackColor = ColorUtils.blendARGB(theme.altKeyBackgroundColor, thumbColor, 0.22f)
        val session = 42L
        fun showChoices(count: Int) {
            val actions = Array(count) { index ->
                val target = CandidateTabActionTarget(CandidateTabActionContext(session, 1), index)
                CandidateAction(index, index.toString(), false, "", false, false, target)
            }
            selector.updatePanel(FcitxEvent.InputPanelEvent.Data().copy(
                tabs = actions,
                codeChoiceInputSession = session,
            ), session)
            layoutSelector(selector)
        }

        fun thumbRows(overflow: Boolean): List<Int> = drawSelector(selector) { bitmap ->
            val x = list.right - 3
            val rows = (list.top until list.bottom).filter { bitmap.getPixel(x, it) == thumbColor }
            assertEquals(overflow, (list.top until list.bottom).any { bitmap.getPixel(x, it) == trackColor })
            if (rows.isNotEmpty()) {
                val middle = rows[rows.size / 2]
                assertEquals(thumbColor, bitmap.getPixel(x - 1, middle))
                assertEquals(theme.altKeyBackgroundColor, bitmap.getPixel(x - 2, middle))
                assertEquals(theme.altKeyBackgroundColor, bitmap.getPixel(x + 1, middle))
            }
            rows
        }

        showChoices(4)
        assertTrue(thumbRows(overflow = false).isEmpty())
        showChoices(5)
        assertTrue(thumbRows(overflow = true).isNotEmpty())
        showChoices(80)
        val before = thumbRows(overflow = true)
        assertTrue(before.size >= 16)
        list.scrollBy(0, list.height)
        assertTrue(thumbRows(overflow = true).first() > before.first())
        showChoices(4)
        assertTrue(thumbRows(overflow = false).isEmpty())
    }

    @Test fun keepsTheIndicatorVisibleWithLowContrastThemeColorsInRtl() {
        val context = RuntimeEnvironment.getApplication()
        val dark = ThemePreset.PixelDark
        val theme = dark.copy(keyTextColor = dark.altKeyBackgroundColor,
            altKeyTextColor = dark.altKeyBackgroundColor)
        val selector = PinyinSelectorView(context, theme, 3, 2, List(12) { "。" }) { }
        selector.layoutDirection = View.LAYOUT_DIRECTION_RTL
        selector.updatePanel(null, 42L)
        layoutSelector(selector)
        val list = selector.getChildAt(0) as RecyclerView
        drawSelector(selector) { bitmap ->
            val x = list.left + 3
            val rows = (list.top until list.bottom).filter { bitmap.getPixel(x, it) == Color.WHITE }
            assertTrue(rows.isNotEmpty())
            val middle = rows[rows.size / 2]
            assertEquals(Color.WHITE, bitmap.getPixel(x - 1, middle))
            assertEquals(theme.altKeyBackgroundColor, bitmap.getPixel(list.right - 3, middle))
        }
    }

    private fun layoutSelector(selector: PinyinSelectorView) {
        selector.measure(
            View.MeasureSpec.makeMeasureSpec(64, View.MeasureSpec.EXACTLY),
            View.MeasureSpec.makeMeasureSpec(160, View.MeasureSpec.EXACTLY),
        )
        selector.layout(0, 0, 64, 160)
    }

    private fun <T> drawSelector(selector: PinyinSelectorView, check: (Bitmap) -> T): T {
        val bitmap = Bitmap.createBitmap(selector.width, selector.height, Bitmap.Config.ARGB_8888)
        return try {
            selector.draw(Canvas(bitmap))
            check(bitmap)
        } finally {
            bitmap.recycle()
        }
    }
}
