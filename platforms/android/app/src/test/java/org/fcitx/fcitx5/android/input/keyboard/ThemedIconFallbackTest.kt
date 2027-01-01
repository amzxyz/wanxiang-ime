/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.keyboard

import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.data.theme.IconTheme
import org.fcitx.fcitx5.android.data.theme.IconThemeManager
import org.fcitx.fcitx5.android.data.theme.ThemePreset
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertSame
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

/** 换到没有该图标的主题后，带标签的图标键要恢复内置图标。 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35], application = FcitxApplication::class, shadows = [EditorApplicationShadow::class])
@GraphicsMode(GraphicsMode.Mode.NATIVE)
class ThemedIconFallbackTest {
    private val context get() = RuntimeEnvironment.getApplication()
    private val builtin = R.drawable.ic_baseline_backspace_24
    private val themed = IconTheme(name = "icon-fallback-themed", icons = mapOf(
        "keys.backspace" to "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'>" +
            "<rect x='0' y='0' width='24' height='24' fill='#FF0000'/></svg>"))
    private val empty = IconTheme(name = "icon-fallback-empty")

    @After fun restoreTheme() {
        IconThemeManager.selectTheme(IconThemeManager.iconThemes.first())
    }

    @Test fun imageKeyWithSwipeLabelRestoresItsBuiltinIcon() {
        IconThemeManager.selectTheme(themed)
        val key = ImageAltTextKeyView(context, ThemePreset.PixelLight,
            KeyDef.Appearance.ImageAltText(builtin, "清空"), iconSlot = "keys.backspace")
        assertNotEquals(builtin, shadowOf(key.img.drawable).createdFromResId)
        IconThemeManager.selectTheme(empty)
        key.reapplyIconThemeOverride()
        assertEquals(builtin, shadowOf(key.img.drawable).createdFromResId)
    }

    @Test fun imageKeyWithTextRestoresItsBuiltinIcon() {
        IconThemeManager.selectTheme(themed)
        val key = ImageTextKeyView(context, ThemePreset.PixelLight,
            KeyDef.Appearance.ImageText(",", 23f, src = builtin), iconSlot = "keys.backspace")
        assertNotEquals(builtin, shadowOf(key.img.drawable).createdFromResId)
        IconThemeManager.selectTheme(empty)
        key.reapplyIconThemeOverride()
        assertEquals(builtin, shadowOf(key.img.drawable).createdFromResId)
    }

    /** 回车键的“搜索”“发送”等图标由外部设置，主题没有图标时不能被冲掉。 */
    @Test fun externallyAssignedIconSurvivesWhenNoThemeIconWasShown() {
        IconThemeManager.selectTheme(empty)
        val key = ImageAltTextKeyView(context, ThemePreset.PixelLight,
            KeyDef.Appearance.ImageAltText(builtin, "清空"), iconSlot = "keys.backspace")
        key.img.setImageResource(R.drawable.ic_baseline_tag_faces_24)
        val assigned = key.img.drawable
        key.reapplyIconThemeOverride()
        assertSame(assigned, key.img.drawable)
    }
}
