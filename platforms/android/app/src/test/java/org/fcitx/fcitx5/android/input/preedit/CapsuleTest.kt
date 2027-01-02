/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.preedit

import android.graphics.Color
import android.view.View
import android.view.ViewGroup
import android.widget.HorizontalScrollView
import org.fcitx.fcitx5.android.core.PanelTip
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
import org.robolectric.annotation.GraphicsMode
import splitties.dimensions.dp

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

    @GraphicsMode(GraphicsMode.Mode.NATIVE)
    @Test fun auxiliaryTargetsSurviveBothLayoutsWithFirstHighlightOff() {
        val prefs = AppPrefs.getInstance().keyboard
        assertFalse(prefs.highlightFirstCandidate.getValue())
        assertEquals(AuxiliaryAlignment.Follow, prefs.auxiliaryAlignment.getValue())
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
            val words = List(12) { AuxiliaryCandidate("abbr", if (it == 1) "✋" else "上班", "", AuxiliaryTarget(1, revision, it)) }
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
        // Check spacing separately from font metrics, including emoji fallback.
        val touchHeight = root.dp(32)
        assertTrue(strip.height >= touchHeight)
        assertEquals(0, content.paddingTop + content.paddingBottom)
        assertEquals(0, strip.paddingTop + strip.paddingBottom)
        val fill = (strip.background as android.graphics.drawable.InsetDrawable).drawable!!
        strip.background.setBounds(0, 0, strip.width, strip.height)
        assertEquals(strip.height - root.dp(8), fill.bounds.height())
        assertEquals(maxOf(touchHeight, strip.height), root.height)
        val width = strip.width
        assertTrue(width > 0 && width <= root.width - root.dp(64))
        update("ub".repeat(120), 2)
        assertEquals(maxOf(touchHeight, editor.height, strip.height), root.height)
        assertTrue(strip.width in 1 until width)
        assertTrue(strip.right <= root.width - root.dp(64))
        assertTrue(editor.right <= strip.left)
        val row = (strip.getChildAt(1) as HorizontalScrollView).getChildAt(0) as ViewGroup
        assertTrue(row.getChildAt(0).height >= touchHeight)
        assertTrue(row.getChildAt(1).height >= touchHeight)
        row.getChildAt(0).performClick()
        assertEquals(AuxiliaryTarget(1, 2, 0), selected)
        // Larger glyphs must still be able to grow the row.
        val label = row.getChildAt(0) as android.widget.TextView
        label.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, touchHeight * 2f)
        root.measure(View.MeasureSpec.makeMeasureSpec(360, View.MeasureSpec.EXACTLY),
            View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED))
        assertTrue(root.measuredHeight > touchHeight)
        assertTrue(root.measuredHeight >= label.measuredHeight)
        ui.update(FcitxEvent.InputPanelEvent.Data())
        assertFalse(ui.visible)
    }

    @GraphicsMode(GraphicsMode.Mode.NATIVE)
    @Test fun overlaysOnlyAppearForVisibleCodeOrTipsAndLeaveTheGapTouchable() {
        val ui = PreeditUi(RuntimeEnvironment.getApplication(), ThemePreset.MaterialLight, keyboardRow = true)
        ui.configureDecoration(ThemePreset.MaterialLight.backgroundColor)
        val root = ui.root as ViewGroup
        val content = (root.getChildAt(0) as ViewGroup).getChildAt(0) as ViewGroup
        val strip = content.getChildAt(1) as AuxiliaryStrip
        val row = (strip.getChildAt(1) as HorizontalScrollView).getChildAt(0) as ViewGroup
        val idle = FcitxEvent.InputPanelEvent.Data()
        val typing = idle.copy(codeChoiceInputSession = 7L)
        val tip = typing.copy(auxiliary = AuxiliaryPanel(listOf(PanelTip("info", "提示")), emptyList()))
        val words = typing.copy(auxiliary = AuxiliaryPanel(emptyList(),
            listOf(AuxiliaryCandidate("abbr", "扫描", "", AuxiliaryTarget(1, 1, 0)))))
        fun height(panel: FcitxEvent.InputPanelEvent.Data): Int {
            ui.update(panel)
            root.measure(View.MeasureSpec.makeMeasureSpec(360, View.MeasureSpec.EXACTLY),
                View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED))
            root.layout(0, 0, 360, root.measuredHeight)
            return root.height
        }
        assertEquals(0, height(idle))
        assertEquals(0, height(typing))
        assertFalse(ui.visible)
        assertTrue(height(tip) >= root.dp(32))
        assertEquals(View.VISIBLE, strip.visibility)
        assertNull((root.getChildAt(0) as ViewGroup).background)
        val regions = android.graphics.Region()
        ui.addTouchableRegions(regions)
        assertTrue(regions.contains(strip.right - 1, strip.height / 2))
        assertEquals(0, strip.left)
        assertFalse(regions.contains(root.width - 1, strip.height / 2))
        height(words)
        assertTrue(row.getChildAt(0).isClickable)
        assertEquals(0, height(typing))
        assertEquals(View.GONE, strip.visibility)
        assertEquals(0, row.childCount)
        val code = typing.copy(preedit = FormattedText(arrayOf("ub"), intArrayOf(0), 2))
        val codeHeight = height(code)
        val editor = content.getChildAt(0)
        assertTrue(codeHeight in 1 until root.dp(32))
        assertEquals(editor.height, codeHeight)
        fun editorPixels(): IntArray {
            val bitmap = android.graphics.Bitmap.createBitmap(root.width, root.height,
                android.graphics.Bitmap.Config.ARGB_8888)
            root.draw(android.graphics.Canvas(bitmap))
            val pixels = IntArray(editor.width * editor.height)
            bitmap.getPixels(pixels, 0, editor.width, editor.left, root.height - editor.height,
                editor.width, editor.height)
            return pixels
        }
        val plain = editorPixels()
        height(code.copy(auxiliary = tip.auxiliary))
        assertEquals(codeHeight, editor.height)
        assertEquals(root.height, editor.bottom)
        assertArrayEquals(plain, editorPixels())
        assertEquals(root.dp(4), strip.left - editor.right)
        regions.setEmpty()
        ui.addTouchableRegions(regions)
        assertTrue(regions.contains(editor.left + 1, editor.top + editor.height / 2))
        assertFalse(regions.contains((editor.right + strip.left) / 2, 10))
        assertTrue(regions.contains(strip.left + 1, 10))
        assertEquals(0, height(idle))
        assertFalse(ui.visible)
    }

    @GraphicsMode(GraphicsMode.Mode.NATIVE)
    @Test fun largeAuxiliaryFontOnlyTakesSpaceWhileShown() {
        val ui = PreeditUi(RuntimeEnvironment.getApplication(), ThemePreset.MaterialLight,
            keyboardRow = true, candidateSizeSp = { 72f })
        fun height(panel: FcitxEvent.InputPanelEvent.Data): Int {
            ui.update(panel)
            ui.root.measure(View.MeasureSpec.makeMeasureSpec(360, View.MeasureSpec.EXACTLY),
                View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED))
            return ui.root.measuredHeight
        }
        val idle = FcitxEvent.InputPanelEvent.Data()
        val typing = idle.copy(codeChoiceInputSession = 7L)
        assertEquals(0, height(idle))
        assertEquals(0, height(typing))
        assertTrue(height(typing.copy(auxiliary =
            AuxiliaryPanel(listOf(PanelTip("info", "提示")), emptyList()))) > ui.root.dp(32))
        assertEquals(0, height(typing))
        assertEquals(0, height(idle))
    }
}
