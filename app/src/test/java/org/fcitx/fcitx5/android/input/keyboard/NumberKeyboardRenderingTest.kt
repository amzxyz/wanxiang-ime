/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.keyboard

import android.graphics.Bitmap
import android.graphics.Canvas
import android.view.View
import androidx.constraintlayout.widget.ConstraintLayout
import androidx.core.view.allViews
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.data.prefs.SplitKeyboardStateManager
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
class NumberKeyboardRenderingTest {
    @Test fun builtInPadDrawsLabelsWithinShortKeys() {
        val context = RuntimeEnvironment.getApplication()
        SplitKeyboardStateManager.init(context)
        val keyboard = NumberKeyboard(context, ThemePreset.PixelLight)
        try {
            keyboard.measure(
                View.MeasureSpec.makeMeasureSpec(320, View.MeasureSpec.EXACTLY),
                View.MeasureSpec.makeMeasureSpec(112, View.MeasureSpec.EXACTLY),
            )
            keyboard.layout(0, 0, 320, 112)
            val keys = keyboard.allViews.filterIsInstance<TextKeyView>().toList()
            assertEquals(
                listOf("+", "1", "2", "3", "/", "-", "4", "5", "6", "*", "7", "8", "9",
                    "ABC", ",", "!?#", "0", "=", "."),
                keys.map { it.mainText.text.toString() },
            )
            for (key in keys) {
                val label = key.mainText
                assertEquals(ConstraintLayout.LayoutParams.MATCH_CONSTRAINT, label.layoutParams.height)
                assertTrue("${label.text} must fit inside its key",
                    label.width > 0 && label.height in 1..key.height)
                val bitmap = Bitmap.createBitmap(label.width, label.height, Bitmap.Config.ARGB_8888)
                label.draw(Canvas(bitmap))
                val pixels = IntArray(label.width * label.height)
                bitmap.getPixels(pixels, 0, label.width, 0, 0, label.width, label.height)
                assertTrue("${label.text} must draw visible pixels", pixels.any { it ushr 24 != 0 })
                bitmap.recycle()
            }
        } finally {
            keyboard.onDetach()
        }
    }
}
