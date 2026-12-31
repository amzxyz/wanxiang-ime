/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.picker

import android.os.Looper
import android.os.SystemClock
import android.view.MotionEvent
import android.view.ViewGroup
import androidx.activity.ComponentActivity
import androidx.core.view.descendants
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.data.theme.ThemeManager
import org.fcitx.fcitx5.android.input.BackspaceBoundaryGuard
import org.fcitx.fcitx5.android.input.bar.ui.ToolButton
import org.fcitx.fcitx5.android.input.keyboard.CustomGestureView
import org.fcitx.fcitx5.android.input.keyboard.KeyActionListener
import org.fcitx.fcitx5.android.input.popup.PopupActionListener
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import java.time.Duration

/** 面板退格键配合真实的 [BackspaceBoundaryGuard]：删空编码后，新的按压应能删正文。 */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [Config.OLDEST_SDK], application = FcitxApplication::class, shadows = [EditorApplicationShadow::class])
class SymbolPanelBackspaceTest {

    private class Editor(var codeLength: Int) {
        val guard = BackspaceBoundaryGuard().apply { onComposingStateChanged(nonEmpty = true) }
        var deleted = 0
        var consumed = 0

        fun backspace() {
            if (codeLength > 0) {
                if (--codeLength == 0) guard.onComposingStateChanged(nonEmpty = false)
            } else when (guard.onBackspace()) {
                BackspaceBoundaryGuard.Decision.Consume -> consumed++
                BackspaceBoundaryGuard.Decision.PassThrough -> deleted++
            }
        }
    }

    private fun idle(ms: Long) = shadowOf(Looper.getMainLooper()).idleFor(Duration.ofMillis(ms))

    private fun withBackspace(editor: Editor, block: (touch: (Int) -> Unit) -> Unit) {
        val controller = Robolectric.buildActivity(ComponentActivity::class.java).setup()
        try {
            val panel = SymbolPanelUi(
                controller.get(), ThemeManager.DefaultTheme, SymbolCatalogType.Symbols, 6, 14f,
                DefaultPickerPolicy(), KeyActionListener { _, _ -> editor.backspace() },
                PopupActionListener {},
                onBackspaceTouch = { down ->
                    if (down) editor.guard.onBackspacePressStarted() else editor.guard.onUserKeyAction()
                },
                onCommitText = { _, _ -> }
            )
            controller.get().setContentView(panel.root)
            layoutPicker(panel)
            val description = panel.ctx.getString(R.string.backspace)
            val key = (panel.root as ViewGroup).descendants.filterIsInstance<ToolButton>()
                .single { it.contentDescription == description }
            var down = 0L
            block { action ->
                if (action == MotionEvent.ACTION_DOWN) down = SystemClock.uptimeMillis()
                val event = MotionEvent.obtain(down, SystemClock.uptimeMillis(), action,
                    key.width / 2f, key.height / 2f, 0)
                try { key.onTouchEvent(event) } finally { event.recycle() }
            }
        } finally {
            controller.pause().stop().destroy()
        }
    }

    @Test fun tapsAfterClearingTheCodeKeepDeletingText() {
        val editor = Editor(codeLength = 2)
        withBackspace(editor) { touch ->
            repeat(7) {
                touch(MotionEvent.ACTION_DOWN)
                idle(60)
                touch(MotionEvent.ACTION_UP)
                idle(190)
            }
        }
        assertEquals(0, editor.consumed)
        assertEquals(5, editor.deleted)
    }

    @Test fun aNewHoldRightAfterATapClearsTheCodeCanDeleteText() {
        val editor = Editor(codeLength = 1)
        withBackspace(editor) { touch ->
            touch(MotionEvent.ACTION_DOWN)
            idle(50)
            touch(MotionEvent.ACTION_UP)
            idle(30)
            touch(MotionEvent.ACTION_DOWN)
            idle(CustomGestureView.longPressDelay + 500L)
            touch(MotionEvent.ACTION_UP)
        }
        assertTrue(editor.deleted > 0)
        assertEquals(0, editor.consumed)
    }

    @Test fun aHoldStopsAtTheCodeBoundaryAndLaterTapsDeleteText() {
        val editor = Editor(codeLength = 2)
        withBackspace(editor) { touch ->
            touch(MotionEvent.ACTION_DOWN)
            idle(CustomGestureView.longPressDelay + 500L)
            touch(MotionEvent.ACTION_UP)
            assertTrue(editor.consumed > 0)
            assertEquals(0, editor.deleted)
            repeat(3) {
                idle(240)
                touch(MotionEvent.ACTION_DOWN)
                idle(60)
                touch(MotionEvent.ACTION_UP)
            }
        }
        assertEquals(3, editor.deleted)
    }
}
