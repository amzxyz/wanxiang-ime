/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.main.settings.behavior

import android.os.Looper
import android.widget.LinearLayout
import android.widget.TextView
import androidx.appcompat.app.AlertDialog
import androidx.core.view.descendants
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.R
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.jsonObject
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.input.config.BuiltinLayoutCatalog
import org.fcitx.fcitx5.android.input.config.KeyboardCompanions
import org.fcitx.fcitx5.android.input.config.KeyboardLayoutDefinition
import org.fcitx.fcitx5.android.input.config.KeyboardLibraryStore
import org.fcitx.fcitx5.android.input.config.KeyboardRole
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.shadows.ShadowDialog
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode
import org.robolectric.util.ReflectionHelpers

@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [35], qualifiers = "zh-rCN-w393dp-h851dp-mdpi", application = FcitxApplication::class,
    shadows = [EditorApplicationShadow::class])
class LayoutProfilePresentationTest {
    private fun awaitList(activity: TextKeyboardLayoutProfileManagerActivity): LinearLayout {
        val list = ReflectionHelpers.getField<LinearLayout>(activity, "list")
        val deadline = System.nanoTime() + 10_000_000_000L
        while (list.childCount == 0 && System.nanoTime() < deadline) {
            Thread.sleep(10); shadowOf(Looper.getMainLooper()).idle()
        }
        assertTrue(list.childCount > 0)
        return list
    }

    @Test fun libraryShowsGroupsBeforeCreateKeyboardWithoutChangingSelectionOnEntry() {
        val prefs = AppPrefs.getInstance().keyboard
        val bindings = prefs.schemaKeyboardBindings.getValue()
        val controller = Robolectric.buildActivity(TextKeyboardLayoutProfileManagerActivity::class.java).setup()
        try {
            val activity = controller.get()
            val list = awaitList(activity)
            val groupsEntry = list.getChildAt(0) as TextView
            assertEquals(activity.getString(R.string.keyboard_library_groups), groupsEntry.text.toString())
            assertEquals(activity.getString(R.string.keyboard_library_new_layout), (list.getChildAt(1) as TextView).text.toString())
            val labels = list.descendants.filterIsInstance<TextView>().map { it.text.toString() }.toList()
            assertTrue(labels.contains("万象"))
            for (name in listOf("中文26键", "中文9键", "中文14键", "中文17键", "中文18键", "英文26键", "数字键盘")) {
                assertTrue("Missing keyboard: $name", labels.any { it == name || it.startsWith("$name · ") })
            }
            val title = list.descendants.filterIsInstance<TextView>().first { it.text == "中文18键" }
            val column = title.parent as LinearLayout
            assertEquals("中文键盘", (column.getChildAt(1) as TextView).text.toString())
            val row = column.parent as LinearLayout
            assertEquals("万象", (row.getChildAt(1) as TextView).text.toString())
            assertTrue(labels.contains("英文键盘"))
            assertTrue(labels.contains("功能键盘"))
            groupsEntry.performClick()
            val dialog = requireNotNull(ShadowDialog.getLatestDialog() as? AlertDialog)
            try {
                val choices = requireNotNull(dialog.listView).adapter
                val groups = (0 until choices.count).map { choices.getItem(it).toString() }
                assertTrue(groups.any { it.startsWith("中文26键") })
                assertFalse(groups.any { it.startsWith("英文26键") || it.startsWith("数字键盘") })
            } finally { dialog.dismiss() }
            assertEquals(bindings, prefs.schemaKeyboardBindings.getValue())
        } finally { controller.pause().stop().destroy() }
    }

    @Test fun schemeBindingsSaveBuiltInAndImportedKeyboardsAndClearDeletedLayouts() {
        val prefs = AppPrefs.getInstance().keyboard.schemaKeyboardBindings
        val original = prefs.getValue()
        val legacy = Json.parseToJsonElement("""{"legacy":[[{"type":"SpaceKey"}]]}""").jsonObject
        val layouts = KeyboardLibraryStore.importLegacy("导入方案", legacy)
        val imported = layouts.layouts.values.single { it.alias == "导入方案" }
        try {
            KeyboardLibraryStore.bind("wanxiang_9key", BuiltinLayoutCatalog.CHINESE_ID)
            KeyboardLibraryStore.bind("wanxiang", imported.id)
            val saved = Json.decodeFromString<Map<String, String>>(prefs.getValue())
            assertEquals(BuiltinLayoutCatalog.CHINESE_ID, saved["wanxiang_9key"])
            assertEquals(imported.id, saved["wanxiang"])
            assertEquals(imported.id, layouts.resolve(KeyboardRole.CHINESE, "wanxiang", saved)?.id)

            KeyboardLibraryStore.deleteLayout(imported.id)
            assertEquals(saved - "wanxiang", Json.decodeFromString<Map<String, String>>(prefs.getValue()))
            KeyboardLibraryStore.bind("wanxiang_9key", null)
            assertFalse("wanxiang_9key" in Json.decodeFromString<Map<String, String>>(prefs.getValue()))
        } finally {
            if (imported.id in KeyboardLibraryStore.read().layouts) KeyboardLibraryStore.deleteLayout(imported.id)
            prefs.setValue(original)
        }
    }

    @Test fun keyboardActionsOnlyManageResources() {
        val controller = Robolectric.buildActivity(TextKeyboardLayoutProfileManagerActivity::class.java).setup()
        var dialog: AlertDialog? = null
        try {
            val activity = controller.get()
            val list = awaitList(activity)
            val label = list.descendants.filterIsInstance<TextView>().first {
                it.text.toString().substringBefore(" · ") == "中文9键"
            }
            ((label.parent as LinearLayout).parent as LinearLayout).performLongClick()
            val shown = requireNotNull(ShadowDialog.getLatestDialog() as? AlertDialog)
            dialog = shown
            val choices = requireNotNull(shown.listView).adapter
            val labels = (0 until choices.count).map { choices.getItem(it).toString() }
            assertFalse(labels.contains(activity.getString(R.string.keyboard_library_use_layout)))
            assertFalse(labels.contains(activity.getString(R.string.keyboard_library_use_associated)))
            assertTrue(labels.contains(activity.getString(R.string.text_keyboard_layout_manage_edit)))
            assertTrue(labels.contains(activity.getString(R.string.keyboard_library_copy)))
        } finally {
            dialog?.dismiss()
            controller.pause().stop().destroy()
        }
    }

    @Test fun symbolLayoutCanOnlyApplyThroughAGroupAndDeletionRestoresTheDefault() {
        val layout = KeyboardLibraryStore.read().layouts.getValue(BuiltinLayoutCatalog.CHINESE_ID)
        val mainId = KeyboardLibraryStore.newId()
        val symbolId = KeyboardLibraryStore.newId()
        val schema = "test-layout-group"
        val symbol = KeyboardLayoutDefinition(symbolId, "测试符号", KeyboardRole.SYMBOL, layout.content)
        KeyboardLibraryStore.saveLayout(symbol)
        try {
            assertThrows(IllegalArgumentException::class.java) {
                KeyboardLibraryStore.bind(schema, symbolId)
            }
            val main = layout.copy(id = mainId)
            KeyboardLibraryStore.saveLayout(main)
            val groupSaved = KeyboardLibraryStore.saveCompanions(mainId, KeyboardCompanions(symbolId = symbolId))
            assertEquals(main.content, groupSaved.layouts.getValue(mainId).content)
            val staleEdit = KeyboardLibraryStore.saveLayout(main.copy(name = "测试主键盘"), preserveCompanions = true)
            assertEquals(symbolId, staleEdit.layouts.getValue(mainId).companions?.symbolId)
            KeyboardLibraryStore.bind(schema, mainId)
            val bindings = KeyboardLibraryStore.bindings()
            assertEquals(symbolId, KeyboardLibraryStore.read().resolve(KeyboardRole.SYMBOL, schema, bindings)?.id)
            val updated = KeyboardLibraryStore.deleteLayout(symbolId)
            assertNull(updated.resolve(KeyboardRole.SYMBOL, schema, bindings))
            assertEquals(BuiltinLayoutCatalog.SYMBOL_PICKER_ID, updated.layouts.getValue(mainId).companions?.symbolId)
        } finally {
            KeyboardLibraryStore.deleteLayout(mainId)
            KeyboardLibraryStore.deleteLayout(symbolId)
        }
    }
}
