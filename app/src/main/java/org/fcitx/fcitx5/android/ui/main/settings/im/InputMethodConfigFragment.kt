/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2021-2025 Fcitx5 for Android Contributors
 */
package org.fcitx.fcitx5.android.ui.main.settings.im

import android.content.Intent
import androidx.preference.Preference
import androidx.preference.PreferenceScreen
import androidx.preference.PreferenceCategory
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.core.FcitxAPI
import org.fcitx.fcitx5.android.core.RawConfig
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.ui.main.modified.MySwitchPreference
import org.fcitx.fcitx5.android.ui.main.settings.FcitxPreferenceFragment
import org.fcitx.fcitx5.android.ui.main.settings.SettingsRoute
import org.fcitx.fcitx5.android.utils.lazyRoute
import org.fcitx.fcitx5.android.utils.setSettingsIcon
import org.fcitx.fcitx5.android.utils.setup

class InputMethodConfigFragment : FcitxPreferenceFragment() {
    val args by lazyRoute<SettingsRoute.InputMethodConfig>()

    override fun getPageTitle(): String = args.name

    override suspend fun obtainConfig(fcitx: FcitxAPI): RawConfig =
        fcitx.getImConfig(args.uniqueName)

    override suspend fun saveConfig(fcitx: FcitxAPI, newConfig: RawConfig) {
        fcitx.setImConfig(args.uniqueName, newConfig)
    }

    override fun decorateLoadingPreferenceScreen(screen: PreferenceScreen) {
        if (args.uniqueName != RIME_UNIQUE_NAME) return
        // Engine management needs the native owner. Keep the action visible,
        // but do not start a second maintenance operation during initialization.
        decoratePreferenceScreen(screen)
        for (index in 0 until screen.preferenceCount) {
            screen.getPreference(index).isEnabled = false
        }
        postDecoratePreferenceScreen(screen)
    }

    override fun decoratePreferenceScreen(screen: PreferenceScreen) {
        if (args.uniqueName != RIME_UNIQUE_NAME) return
        screen.addPreference(Preference(requireContext()).apply {
            key = "rime_engine_variants"
            isPersistent = false
            setup(getString(R.string.rime_engine_variants_title),
                getString(R.string.rime_engine_variants_summary)) {
                startActivity(Intent(requireContext(), RimeEngineManagerActivity::class.java))
            }
            setSettingsIcon(R.drawable.ic_baseline_code_24)
            widgetLayoutResource = R.layout.preference_settings_navigation
        })
    }

    /**
     * 「中州韵」页由引擎的 `desc` 树生成，本应用自己的条目在引擎配置项之后追加。
     * 「输入方案」已提升至设置首页，按方案逐个调整；这里只保留仅对 Rime 生效的
     * 「密码框是否交给 Rime」开关。
     */
    override fun postDecoratePreferenceScreen(screen: PreferenceScreen) {
        if (args.uniqueName != RIME_UNIQUE_NAME) return
        // The settings home owns the scheme and maintenance entry points.
        for (key in listOf("SchemaSelector", "DeployAction", "SynchronizeAction")) {
            screen.findPreference<Preference>(key)?.let(screen::removePreference)
        }
        // Engine-provided entries are keyed by descriptor name, not localized titles.
        // Only decorate this page; do not alter their listeners or summary providers.
        for (index in 0 until screen.preferenceCount) {
            val preference = screen.getPreference(index)
            val icon = when (preference.key) {
                "PreeditMode" -> R.drawable.ic_baseline_text_format_24
                "UserDataDir" -> R.drawable.ic_settings_folder
                "DataDirManager" -> R.drawable.ic_settings_folder_manage
                "ImportProfile" -> R.drawable.ic_settings_archive_import
                else -> continue
            }
            preference.setSettingsIcon(icon)
            if (preference.key in setOf("UserDataDir", "DataDirManager", "ImportProfile")) {
                preference.widgetLayoutResource = R.layout.preference_settings_navigation
            }
        }
        val pref = AppPrefs.getInstance().keyboard.allowImeInPasswordFields
        val switch = MySwitchPreference(requireContext()).apply {
            key = pref.key
            setTitle(R.string.allow_ime_in_password_fields)
            setSummary(R.string.allow_ime_in_password_fields_summary)
            setDefaultValue(pref.defaultValue)
            setSettingsIcon(R.drawable.ic_settings_password)
            isSingleLineTitle = false
        }
        screen.addPreference(switch)
        // Group the known Rime screen without hiding extra descriptors from other engines.
        val sections = listOf(
            R.string.settings_rime_section_engine to setOf("rime_engine_variants", "PreeditMode", pref.key),
            R.string.settings_rime_section_data to setOf("UserDataDir", "DataDirManager", "ImportProfile"),
        )
        val items = (0 until screen.preferenceCount).map(screen::getPreference)
        if (items.none { it.key == "PreeditMode" } ||
            items.any { item -> sections.none { item.key in it.second } }) return
        screen.removeAll()
        sections.forEachIndexed { index, (title, keys) ->
            val members = items.filter { it.key in keys }
            if (members.isEmpty()) return@forEachIndexed
            val category = PreferenceCategory(screen.context).apply {
                setTitle(title)
                order = index
                isIconSpaceReserved = false
            }
            screen.addPreference(category)
            members.forEachIndexed { position, item ->
                item.order = position
                category.addPreference(item)
            }
        }
    }

    companion object {
        private const val RIME_UNIQUE_NAME = "rime"
    }
}
