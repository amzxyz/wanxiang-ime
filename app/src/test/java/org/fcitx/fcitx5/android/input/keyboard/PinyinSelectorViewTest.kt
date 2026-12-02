/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.keyboard

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.view.View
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
    @Test fun drawsAThinThumbOnlyWhileChoicesOverflow() {
        val context = RuntimeEnvironment.getApplication()
        val theme = ThemePreset.PixelLight
        val selector = PinyinSelectorView(context, theme, 0, 0, emptyList()) { }
        val list = selector.getChildAt(0) as RecyclerView
        list.layoutDirection = View.LAYOUT_DIRECTION_LTR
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
            selector.measure(
                View.MeasureSpec.makeMeasureSpec(64, View.MeasureSpec.EXACTLY),
                View.MeasureSpec.makeMeasureSpec(160, View.MeasureSpec.EXACTLY),
            )
            selector.layout(0, 0, 64, 160)
        }

        fun thumbRows(): List<Int> {
            val bitmap = Bitmap.createBitmap(list.width, list.height, Bitmap.Config.ARGB_8888)
            return try {
                list.draw(Canvas(bitmap))
                val ink = theme.altKeyTextColor
                val rows = (0 until list.height).filter { bitmap.getPixel(list.width - 1, it) == ink }
                if (rows.isNotEmpty()) {
                    val middle = rows[rows.size / 2]
                    assertEquals(ink, bitmap.getPixel(list.width - 2, middle))
                    assertEquals(Color.TRANSPARENT, bitmap.getPixel(list.width - 3, middle))
                }
                rows
            } finally {
                bitmap.recycle()
            }
        }

        showChoices(4)
        assertTrue(thumbRows().isEmpty())
        showChoices(5)
        assertTrue(thumbRows().isNotEmpty())
        showChoices(80)
        val before = thumbRows()
        assertTrue(before.size >= 10)
        list.scrollBy(0, list.height)
        assertTrue(thumbRows().first() > before.first())
        showChoices(4)
        assertTrue(thumbRows().isEmpty())
    }
}
