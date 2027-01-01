/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.keyboard

import android.view.View
import androidx.core.view.allViews
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.jsonObject
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.core.InputMethodEntry
import org.fcitx.fcitx5.android.data.prefs.SplitKeyboardStateManager
import org.fcitx.fcitx5.android.data.theme.ThemePreset
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config

/** 合成态按键的标签和滑动方向都来自覆盖键，退出合成态后恢复基础键的设置。 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35], application = FcitxApplication::class, shadows = [EditorApplicationShadow::class])
class ComposeSwipeLabelDirectionTest {
    private fun macro(key: String) = """{"macro":[{"type":"tap","keys":[{"fcitx":"$key"}]}]}"""

    private fun checkOverride(independentColor: Boolean) {
        val layout = Json.parseToJsonElement("""
            {"default":[[
              {"type":"AlphabetKey","main":"g","alt":"+","composeOverride":{
                "type":"AlphabetKey","main":"g","independentColor":$independentColor,
                "swipeDownLabel":"=","swipeDown":${macro("equal")}}}
            ]]}
        """).jsonObject
        TextKeyboard.withPreviewLayout(layout) {
            val context = RuntimeEnvironment.getApplication()
            SplitKeyboardStateManager.init(context)
            val ime = InputMethodEntry("preview")
            val keyboard = TextKeyboard(context, ThemePreset.PixelLight, initialIme = ime, isPreview = true)
            keyboard.onInputMethodUpdate(ime)
            fun key() = keyboard.allViews.filterIsInstance<AltTextKeyView>().single()
            try {
                assertFalse(key().renderedAppearance.directionalSwipeLabels)
                assertEquals(View.VISIBLE, key().altText.visibility)
                // 往返两次，确认合成态没有改写基础键自己的设置。
                repeat(2) {
                    keyboard.onCompositionStateChanged(true)
                    assertTrue(key().renderedAppearance.directionalSwipeLabels)
                    assertEquals("=", key().altText1.text.toString())
                    assertEquals(View.VISIBLE, key().altText1.visibility)
                    assertTrue(key().shouldTriggerAltBySwipe(1, SwipeSymbolDirection.Up))
                    assertFalse(key().shouldTriggerAltBySwipe(-1, SwipeSymbolDirection.Up))

                    keyboard.onCompositionStateChanged(false)
                    assertFalse(key().renderedAppearance.directionalSwipeLabels)
                    assertEquals("+", key().altText.text.toString())
                    assertEquals(View.VISIBLE, key().altText.visibility)
                    assertEquals(View.GONE, key().altText1.visibility)
                }
            } finally {
                keyboard.onDetach()
            }
        }
    }

    @Test fun overrideKeepsItsOwnDirectionWithInheritedColors() = checkOverride(false)

    @Test fun overrideKeepsItsOwnDirectionWithIndependentColors() = checkOverride(true)
}
