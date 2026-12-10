/*
 * SPDX-License-Identifier: LGPL-2.1-or-later
 * SPDX-FileCopyrightText: Copyright 2021-2025 Fcitx5 for Android Contributors
 */
package org.fcitx.fcitx5.android.ui.main.settings.im

import androidx.preference.PreferenceScreen
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.core.FcitxAPI
import org.fcitx.fcitx5.android.core.RawConfig
import org.fcitx.fcitx5.android.ui.main.settings.FcitxPreferenceFragment
import org.fcitx.fcitx5.android.ui.main.settings.SettingsRoute
import org.fcitx.fcitx5.android.utils.lazyRoute
import org.fcitx.fcitx5.android.utils.setSettingsIcon

/** Rime's remaining data-management entries reuse the existing engine descriptors. */
class InputMethodConfigFragment : FcitxPreferenceFragment() {
    val args by lazyRoute<SettingsRoute.InputMethodConfig>()

    override fun getPageTitle(): String =
        if (args.uniqueName == "rime") getString(R.string.settings_rime_section_data) else args.name

    override suspend fun obtainConfig(fcitx: FcitxAPI): RawConfig =
        fcitx.getImConfig(args.uniqueName)

    override suspend fun saveConfig(fcitx: FcitxAPI, newConfig: RawConfig) {
        fcitx.setImConfig(args.uniqueName, newConfig)
    }

    override fun postDecoratePreferenceScreen(screen: PreferenceScreen) {
        if (args.uniqueName != "rime") return
        // The home owns scheme selection, deployment and engine variants.
        // Input & candidates owns PreeditMode and the password-field preference.
        screen.title = getString(R.string.settings_rime_section_data)
        val entries = (0 until screen.preferenceCount).map(screen::getPreference)
        for (preference in entries) {
            val (title, icon) = when (preference.key) {
                "UserDataDir" -> R.string.rime_data_directory to R.drawable.ic_settings_folder
                "DataDirManager" -> R.string.rime_data_directory_manager to R.drawable.ic_settings_folder_manage
                "ImportProfile" -> R.string.rime_import_profile_zip to R.drawable.ic_settings_archive_import
                else -> {
                    screen.removePreference(preference)
                    continue
                }
            }
            preference.setTitle(title)
            preference.setSettingsIcon(icon)
            preference.widgetLayoutResource = R.layout.preference_settings_navigation
        }
    }
}
