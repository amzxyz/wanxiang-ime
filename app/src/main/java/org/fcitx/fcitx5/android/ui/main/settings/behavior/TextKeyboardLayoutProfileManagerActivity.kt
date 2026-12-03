/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.main.settings.behavior

import android.content.Intent
import android.os.Bundle
import android.widget.LinearLayout
import android.widget.ScrollView
import android.widget.TextView
import android.widget.Toast
import androidx.lifecycle.lifecycleScope
import com.google.android.material.appbar.MaterialToolbar
import com.google.android.material.button.MaterialButton
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import kotlinx.serialization.json.jsonObject
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.input.config.*
import org.fcitx.fcitx5.android.ui.common.SettingsUiActivity
import org.fcitx.fcitx5.android.ui.common.showSettingsChoices
import splitties.dimensions.dp
import timber.log.Timber

/** The library manages resources; the editor never applies them implicitly. */
class TextKeyboardLayoutProfileManagerActivity : SettingsUiActivity() {
    private lateinit var list: LinearLayout
    private var catalog: KeyboardLayoutCatalog? = null
    private var busy = false

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val root = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        val toolbar = MaterialToolbar(this)
        root.addView(toolbar)
        setContentView(root)
        setSupportActionBar(toolbar)
        supportActionBar?.setTitle(R.string.keyboard_library_title)
        supportActionBar?.setDisplayHomeAsUpEnabled(true)
        list = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setPadding(dp(16), dp(8), dp(16), dp(16))
        }
        root.addView(ScrollView(this).apply { addView(list) },
            LinearLayout.LayoutParams(-1, 0, 1f))
    }

    override fun onSupportNavigateUp(): Boolean { finish(); return true }

    override fun onResume() {
        super.onResume()
        reload()
    }

    private fun reload() = work { KeyboardLibraryStore.read() }

    private fun work(operation: () -> KeyboardLayoutCatalog) {
        if (busy) return
        busy = true
        list.isEnabled = false
        lifecycleScope.launch {
            try {
                catalog = withContext(Dispatchers.IO) { operation() }
            } catch (c: CancellationException) { throw c }
            catch (e: Exception) {
                Timber.e(e, "Keyboard library operation failed")
                toast(R.string.keyboard_library_error)
            } finally {
                busy = false
                list.isEnabled = true
                if (!isDestroyed) render()
            }
        }
    }

    private fun toast(id: Int) = Toast.makeText(this, id, Toast.LENGTH_SHORT).show()

    private fun button(title: String, action: () -> Unit) = MaterialButton(this, null,
        com.google.android.material.R.attr.materialButtonOutlinedStyle).apply {
        text = title
        isAllCaps = false
        setOnClickListener { if (!busy) action() }
    }

    private fun render() {
        list.removeAllViews()
        val data = catalog ?: return
        list.addView(button(getString(R.string.keyboard_library_new_layout)) { chooseCreationMode() })
        data.layouts.values.sortedWith(compareBy({ it.role.ordinal }, { it.name }, { it.alias })).forEach { layout ->
            val row = LinearLayout(this).apply {
                orientation = LinearLayout.HORIZONTAL
                gravity = android.view.Gravity.CENTER_VERTICAL
                minimumHeight = dp(72)
                setPaddingRelative(dp(12), dp(10), dp(12), dp(10))
                val value = android.util.TypedValue()
                if (theme.resolveAttribute(android.R.attr.selectableItemBackground, value, true))
                    setBackgroundResource(value.resourceId)
                isFocusable = true
                setOnClickListener { if (!busy) openEditor(layout.id, false) }
                setOnLongClickListener {
                    if (!busy) layoutActions(layout)
                    true
                }
            }
            val labels = LinearLayout(this).apply {
                orientation = LinearLayout.VERTICAL
                addView(TextView(this@TextKeyboardLayoutProfileManagerActivity).apply {
                    text = layout.name
                    textSize = 16f
                })
                addView(TextView(this@TextKeyboardLayoutProfileManagerActivity).apply {
                    setText(when (layout.role) {
                        KeyboardRole.CHINESE -> R.string.keyboard_library_role_chinese
                        KeyboardRole.ENGLISH -> R.string.keyboard_library_role_english
                        KeyboardRole.NUMBER -> R.string.keyboard_library_role_number
                        KeyboardRole.SYMBOL -> R.string.keyboard_library_role_symbol
                        KeyboardRole.FUNCTION -> R.string.keyboard_library_role_function
                    })
                    textSize = 13f
                    alpha = 0.7f
                    setPaddingRelative(0, dp(3), 0, 0)
                })
            }
            row.addView(labels, LinearLayout.LayoutParams(0, -2, 1f))
            row.addView(TextView(this).apply {
                text = layout.alias
                textSize = 13f
                alpha = 0.7f
                maxLines = 1
                maxWidth = dp(120)
                ellipsize = android.text.TextUtils.TruncateAt.END
                gravity = android.view.Gravity.END
            })
            list.addView(row)
        }
        list.addView(button(getString(R.string.keyboard_library_import_legacy)) { importLegacy() })
    }

    private fun layoutActions(layout: KeyboardLayoutDefinition) {
        val actions = mutableListOf<Pair<String, () -> Unit>>()
        actions += getString(R.string.text_keyboard_layout_manage_edit) to { openEditor(layout.id, false) }
        actions += getString(R.string.keyboard_library_copy) to { openEditor(layout.id, true) }
        if (!layout.id.startsWith("builtin-")) actions += getString(R.string.keyboard_library_delete) to {
            MaterialAlertDialogBuilder(this).setTitle(R.string.keyboard_library_delete)
                .setMessage(layout.name).setNegativeButton(android.R.string.cancel, null)
                .setPositiveButton(android.R.string.ok) { _, _ ->
                    work { KeyboardLibraryStore.deleteLayout(layout.id) }
                }.show()
        }
        showSettingsChoices(this, actions.map { it.first }, selected = -1, title = layout.name) { index ->
            actions[index].second()
        }
    }

    private fun chooseCreationMode() {
        showSettingsChoices(this, listOf(
            getString(R.string.keyboard_library_create_blank),
            getString(R.string.keyboard_library_create_from_existing)
        ), selected = -1, title = getString(R.string.keyboard_library_new_layout)) { index ->
            if (index == 0) {
                startActivity(Intent(this, TextKeyboardLayoutEditorActivity::class.java).apply {
                    putExtra(TextKeyboardLayoutEditorActivity.EXTRA_LIBRARY_BLANK, true)
                })
            } else chooseTemplate()
        }
    }

    private fun chooseTemplate() {
        val layouts = catalog?.layouts?.values?.sortedWith(
            compareBy({ it.role.ordinal }, { it.name }, { it.alias })
        ).orEmpty()
        showSettingsChoices(this, layouts.map {
            it.name + if (it.alias.isBlank()) "" else " · " + it.alias
        }, selected = -1, title = getString(R.string.keyboard_library_create_from_existing)) { i ->
            openEditor(layouts[i].id, true)
        }
    }

    private fun openEditor(id: String, copy: Boolean) {
        startActivity(Intent(this, TextKeyboardLayoutEditorActivity::class.java).apply {
            putExtra(TextKeyboardLayoutEditorActivity.EXTRA_LIBRARY_LAYOUT_ID, id)
            putExtra(TextKeyboardLayoutEditorActivity.EXTRA_LIBRARY_COPY, copy)
        })
    }

    private fun importLegacy() {
        val profiles = UserConfigFiles.listTextKeyboardLayoutProfiles()
            .filter { UserConfigFiles.textKeyboardLayoutJson(it)?.isFile == true }
        MaterialAlertDialogBuilder(this).setTitle(R.string.keyboard_library_import_legacy)
            .setItems(profiles.toTypedArray()) { _, index ->
                val name = profiles[index]
                work {
                    val file = requireNotNull(UserConfigFiles.textKeyboardLayoutJson(name))
                    val root = UserJsonConfigStore.parser.parseToJsonElement(
                        UserJsonConfigStore.stripLineComments(file.readText())).jsonObject
                    KeyboardLibraryStore.importLegacy(name, root)
                }
            }.show()
    }
}
