/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.preedit

import android.graphics.Color
import android.view.View
import android.view.ViewGroup
import android.widget.HorizontalScrollView
import androidx.core.graphics.ColorUtils
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.core.AuxiliaryCandidate
import org.fcitx.fcitx5.android.core.AuxiliaryPanel
import org.fcitx.fcitx5.android.core.AuxiliaryTarget
import org.fcitx.fcitx5.android.core.FcitxEvent
import org.fcitx.fcitx5.android.core.FormattedText
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.data.theme.ThemePreset
import org.fcitx.fcitx5.android.input.candidates.CandidateAccent
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35], qualifiers = "w360dp-h800dp-mdpi", application = FcitxApplication::class,
    shadows = [EditorApplicationShadow::class])
class CapsuleTest {
    @Test fun gradientHasReadableTextAtBothEnds() {
        for (theme in listOf(ThemePreset.MaterialLight, ThemePreset.MaterialDark)) {
            val surface = ColorUtils.setAlphaComponent(theme.backgroundColor, 255)
            for (accent in CandidateAccent.values()) {
                val palette = accent.capsule(theme, surface)
                val start = ColorUtils.compositeColors(palette.start, surface)
                for (background in listOf(start, surface)) {
                    assertTrue(ColorUtils.calculateContrast(palette.ink, background) >= 4.5)
                    assertTrue(ColorUtils.calculateContrast(palette.arrow, background) >= 3)
                }
                if (accent != CandidateAccent.ThemeColor) {
                    assertTrue(ColorUtils.calculateContrast(Color.WHITE, accent.background(theme)) >= 4.5)
                }
            }
        }
    }

    @Test fun auxiliaryTargetsSurviveBothLayoutsWithFirstHighlightOff() {
        val prefs = AppPrefs.getInstance().keyboard
        assertFalse(prefs.highlightFirstCandidate.getValue())
        assertEquals(AuxiliaryAlignment.End, prefs.auxiliaryAlignment.getValue())
        var selected: AuxiliaryTarget? = null
        val theme = ThemePreset.MaterialLight
        val ui = PreeditUi(RuntimeEnvironment.getApplication(), theme, keyboardRow = true,
            onAuxiliarySelected = { selected = it })
        ui.configureDecoration(theme.backgroundColor)
        val root = ui.root as ViewGroup
        val wrapper = root.getChildAt(0) as ViewGroup
        val content = wrapper.getChildAt(0) as ViewGroup
        val editor = content.getChildAt(0) as ViewGroup
        val strip = content.getChildAt(1) as AuxiliaryStrip
        fun update(code: String, revision: Long) {
            val words = List(12) { AuxiliaryCandidate("abbr", "上班", "", AuxiliaryTarget(1, revision, it)) }
            ui.update(FcitxEvent.InputPanelEvent.Data(
                FormattedText(arrayOf(code), intArrayOf(0), code.length), FormattedText.Empty,
                FormattedText.Empty, emptyArray(), auxiliary = AuxiliaryPanel(emptyList(), words)
            ))
            root.measure(View.MeasureSpec.makeMeasureSpec(360, View.MeasureSpec.EXACTLY),
                View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED))
            root.layout(0, 0, 360, root.measuredHeight)
        }
        update("", 1)
        assertEquals(View.GONE, editor.visibility)
        assertEquals(View.VISIBLE, strip.visibility)
        assertNotNull(strip.background)
        val width = strip.width
        assertTrue(width > 300)
        update("ub".repeat(120), 2)
        assertTrue(strip.width in 1 until width)
        assertEquals(content.width - content.paddingRight, strip.right)
        assertTrue(editor.right <= strip.left)
        val row = (strip.getChildAt(1) as HorizontalScrollView).getChildAt(0) as ViewGroup
        row.getChildAt(0).performClick()
        assertEquals(AuxiliaryTarget(1, 2, 0), selected)
        ui.update(FcitxEvent.InputPanelEvent.Data())
        assertFalse(ui.hasCompositionRow)
        assertFalse(ui.visible)
    }
}
