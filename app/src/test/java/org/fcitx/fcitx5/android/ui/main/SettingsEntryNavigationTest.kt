/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.main

import android.content.Intent
import android.graphics.drawable.GradientDrawable
import android.graphics.drawable.LayerDrawable
import android.os.Looper
import android.view.Gravity
import android.view.View
import android.widget.FrameLayout
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.TextView
import androidx.appcompat.view.menu.MenuItemImpl
import androidx.coordinatorlayout.widget.CoordinatorLayout
import androidx.navigation.fragment.FragmentNavigator
import androidx.navigation.fragment.NavHostFragment
import androidx.navigation.fragment.findNavController
import androidx.preference.ListPreference
import androidx.preference.Preference
import androidx.preference.PreferenceFragmentCompat
import androidx.preference.PreferenceGroup
import com.google.android.material.appbar.MaterialToolbar
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.awaitCancellation
import org.fcitx.fcitx5.android.BuildConfig
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.R
import org.fcitx.fcitx5.android.core.FcitxAPI
import org.fcitx.fcitx5.android.daemon.FcitxConnection
import org.fcitx.fcitx5.android.data.prefs.AppPrefs
import org.fcitx.fcitx5.android.input.keyboard.CodeChoiceDisplay
import org.fcitx.fcitx5.android.testing.FcitxDaemonTestDelegate
import org.fcitx.fcitx5.android.testing.FcitxDaemonTestShadow
import org.fcitx.fcitx5.android.ui.main.settings.behavior.AdvancedSettingsFragment
import org.fcitx.fcitx5.android.ui.main.settings.behavior.CodeChoiceSettingsFragment
import org.fcitx.fcitx5.android.ui.main.settings.behavior.KeyboardGroupFragment
import org.fcitx.fcitx5.android.ui.main.settings.behavior.RimeSchemeUpdatesFragment
import org.fcitx.fcitx5.android.ui.main.settings.group.SettingsGroupAction
import org.fcitx.fcitx5.android.ui.main.settings.group.SettingsGroupFragment
import org.fcitx.fcitx5.android.ui.main.settings.group.SettingsGroupSpecs
import org.fcitx.fcitx5.android.ui.main.settings.im.InputMethodConfigFragment
import org.fcitx.fcitx5.android.ui.main.settings.im.RimeResourceImportsActivity
import org.fcitx.fcitx5.android.ui.main.settings.voice.JsVoicePluginsActivity
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.fcitx.fcitx5.android.ui.main.settings.search.SettingsSearchIndex
import org.fcitx.fcitx5.android.ui.main.settings.SettingsRoute
import org.fcitx.fcitx5.android.utils.Const
import org.junit.Assert.*
import org.junit.After
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import java.lang.reflect.Proxy

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [28, 35], application = FcitxApplication::class,
    shadows = [EditorApplicationShadow::class, FcitxDaemonTestShadow::class])
class SettingsEntryNavigationTest {
    @Before fun prepareDaemon() { FcitxDaemonTestShadow.install(SettingsNavigationDaemonDelegate()) }
    @After fun resetDaemon() { FcitxDaemonTestShadow.reset() }

    private fun page(block: (MainActivity, () -> PreferenceFragmentCompat) -> Unit) {
        // STARTED is enough to navigate; About's foreground release check is outside this test.
        val controller = Robolectric.buildActivity(MainActivity::class.java, Intent()).create().start().visible()
        try {
            val activity = controller.get()
            val nav = activity.supportFragmentManager.findFragmentById(R.id.nav_host_fragment) as NavHostFragment
            fun current(): PreferenceFragmentCompat {
                nav.childFragmentManager.executePendingTransactions()
                return nav.childFragmentManager.primaryNavigationFragment as PreferenceFragmentCompat
            }
            block(activity, ::current)
        } finally { controller.stop().destroy() }
    }

    private fun PreferenceGroup.entries(): List<Preference> = (0 until preferenceCount).map(::getPreference)
    private fun PreferenceGroup.find(title: CharSequence): Preference = entries().firstOrNull { it.title == title }
        ?: entries().filterIsInstance<PreferenceGroup>().firstNotNullOfOrNull { group ->
            runCatching { group.find(title) }.getOrNull()
        } ?: error("Missing preference: $title")

    @Test fun homeHasOnlyTheKeyboardTestActionAndAboutIsTheLastMoreEntry() = page { activity, current ->
        val home = current() as MainFragment
        val menu = home.requireView().findViewById<MaterialToolbar>(R.id.toolbar).menu
        assertEquals(1, menu.size())
        val testInput = menu.getItem(0)
        assertEquals(R.id.keyboard_test_entry, testInput.itemId)
        assertTrue(testInput.isVisible && testInput.isEnabled)
        assertTrue((testInput as MenuItemImpl).requiresActionButton())
        val more = home.preferenceScreen.find(activity.getString(R.string.settings_home_category_more)) as PreferenceGroup
        assertEquals(activity.getString(R.string.about), more.entries().last().title)
        assertFalse(more.entries().any { it.title == activity.getString(R.string.faq) || it.title == activity.getString(R.string.developer) })
    }

    @Test fun rimeMaintenanceFloatsOnTheSettingsHomeAndRunsTheExistingActions() {
        val pending = CompletableDeferred<Unit>()
        val daemon = SettingsNavigationDaemonDelegate(pending)
        FcitxDaemonTestShadow.install(daemon)
        page { activity, current ->
            val home = current()
            val root = home.requireView()
            val actions = root.findViewById<View>(R.id.settings_home_rime_actions)
            val deploy = root.findViewById<LinearLayout>(R.id.settings_rime_redeploy)
            val sync = root.findViewById<LinearLayout>(R.id.settings_rime_sync)
            val deployCircle = root.findViewById<FrameLayout>(R.id.settings_rime_redeploy_circle)
            val syncCircle = root.findViewById<FrameLayout>(R.id.settings_rime_sync_circle)
            val deployIcon = root.findViewById<ImageView>(R.id.settings_rime_redeploy_icon)
            val syncIcon = root.findViewById<ImageView>(R.id.settings_rime_sync_icon)
            val deployLabel = root.findViewById<TextView>(R.id.settings_rime_redeploy_label)
            val syncLabel = root.findViewById<TextView>(R.id.settings_rime_sync_label)
            val palette = SettingsHomeRimeActionStyle.resolve(activity)
            val deployLayers = deployCircle.background as LayerDrawable
            val syncLayers = syncCircle.background as LayerDrawable

            assertEquals(Gravity.BOTTOM or Gravity.END, (actions.layoutParams as CoordinatorLayout.LayoutParams).gravity)
            assertEquals(LinearLayout.VERTICAL, deploy.orientation)
            assertEquals(LinearLayout.VERTICAL, sync.orientation)
            assertEquals(0, deploy.indexOfChild(deployCircle))
            assertEquals(1, deploy.indexOfChild(deployLabel))
            assertEquals(0, sync.indexOfChild(syncCircle))
            assertEquals(1, sync.indexOfChild(syncLabel))
            val circleSize = activity.resources.getDimensionPixelSize(R.dimen.settings_home_rime_action_diameter)
            val iconSize = activity.resources.getDimensionPixelSize(R.dimen.settings_home_rime_action_icon_size)
            for (circle in listOf(deployCircle, syncCircle)) {
                assertEquals(circleSize, circle.layoutParams.width)
                assertEquals(circleSize, circle.layoutParams.height)
            }
            for (icon in listOf(deployIcon, syncIcon)) {
                assertEquals(iconSize, icon.layoutParams.width)
                assertEquals(iconSize, icon.layoutParams.height)
            }
            assertEquals(sync.minimumWidth, deploy.minimumWidth)
            assertTrue(deploy.minimumWidth >= circleSize)
            assertEquals(syncLabel.textSize, deployLabel.textSize, 0f)
            assertEquals(3, deployLayers.numberOfLayers)
            assertEquals(3, syncLayers.numberOfLayers)
            assertEquals(GradientDrawable.OVAL, (deployLayers.getDrawable(0) as GradientDrawable).shape)
            assertEquals(GradientDrawable.OVAL, (syncLayers.getDrawable(0) as GradientDrawable).shape)
            assertEquals(palette.onPrimary, deployIcon.imageTintList?.defaultColor)
            assertEquals(palette.primary, syncIcon.imageTintList?.defaultColor)
            assertEquals(palette.primary, deployLabel.currentTextColor)
            assertEquals(palette.syncLabel, syncLabel.currentTextColor)
            assertEquals(activity.getString(R.string.settings_home_action_deploy), deployLabel.text.toString())
            assertEquals(activity.getString(R.string.settings_home_action_sync), syncLabel.text.toString())
            assertEquals(activity.getString(R.string.settings_home_action_deploy), deploy.contentDescription.toString())
            assertEquals(activity.getString(R.string.settings_home_action_sync), sync.contentDescription.toString())
            assertTrue(deploy.isClickable)
            assertTrue(sync.isClickable)

            val indexed = SettingsSearchIndex.entries(activity)
            assertEquals(deploy.id, indexed.single { it.titleRes == R.string.reload_config }.homeActionId)
            assertEquals(sync.id, indexed.single { it.titleRes == R.string.rime_sync_user_dictionary }.homeActionId)

            deploy.performClick()
            shadowOf(Looper.getMainLooper()).idle()
            assertEquals(listOf("rime" to "deploy"), daemon.maintenanceCalls)
            assertFalse(deploy.isEnabled)
            assertFalse(sync.isEnabled)

            sync.performClick()
            shadowOf(Looper.getMainLooper()).idle()
            assertEquals(listOf("rime" to "deploy"), daemon.maintenanceCalls)

            pending.complete(Unit)
            shadowOf(Looper.getMainLooper()).idle()
            assertTrue(sync.isEnabled)
            sync.performClick()
            shadowOf(Looper.getMainLooper()).idle()
            assertEquals(listOf("rime" to "deploy", "rime" to "sync"), daemon.maintenanceCalls)

            val engineGroup = home.preferenceScreen.find(
                activity.getString(R.string.settings_home_category_rime_engine),
            ) as PreferenceGroup
            engineGroup.entries().single { it.title == activity.getString(R.string.rime_settings) }.performClick()
            val engineSettings = current() as InputMethodConfigFragment
            assertEquals("rime", engineSettings.args.uniqueName)
            assertNull(engineSettings.requireView().findViewById<View>(R.id.settings_home_rime_actions))
        }
    }

    @Test fun aboutOpensFromHomeAndFaqFollowsTheGuideAndOpensItsUrl() = page { activity, current ->
        val home = current()
        val aboutEntry = home.preferenceScreen.find(activity.getString(R.string.about))
        assertEquals(activity.getString(R.string.settings_home_about_version, BuildConfig.VERSION_NAME),
            aboutEntry.summary.toString())
        aboutEntry.performClick()
        val about = current() as AboutFragment
        val entries = about.preferenceScreen.entries()
        val guide = entries.indexOfFirst { it.title == activity.getString(R.string.direct_rime_about_guide) }
        val faq = entries[guide + 1]
        assertEquals(activity.getString(R.string.faq), faq.title)
        faq.performClick()
        val intent = shadowOf(activity).nextStartedActivity
        assertEquals(Intent.ACTION_VIEW, intent.action)
        assertEquals(Const.faqUrl, intent.data.toString())
        val indexed = SettingsSearchIndex.entries(activity).single { it.titleRes == R.string.faq }
        assertEquals(SettingsRoute.About, indexed.route)
        assertEquals(listOf(R.string.about), indexed.pathRes)
    }

    @Test fun jsPluginSettingsOpensTheSameManagerFromConvenienceAndVoice() = page { activity, current ->
        current().preferenceScreen.find(activity.getString(R.string.settings_group_convenience)).performClick()
        val convenience = current() as SettingsGroupFragment
        convenience.preferenceScreen.find(activity.getString(R.string.js_voice_plugins_title)).performClick()
        val shortcut = shadowOf(activity).nextStartedActivity
        assertEquals(JsVoicePluginsActivity::class.java.name, shortcut.component?.className)
        assertTrue(convenience.findNavController().popBackStack())
        current().preferenceScreen.find(activity.getString(R.string.settings_group_input)).performClick()
        current().preferenceScreen.find(activity.getString(R.string.keyboard_category_voice)).performClick()
        current().preferenceScreen.find(activity.getString(R.string.js_voice_plugins_title)).performClick()
        val original = shadowOf(activity).nextStartedActivity
        assertEquals(shortcut.component, original.component)
        val indexed = SettingsSearchIndex.entries(activity).single { it.titleRes == R.string.js_voice_plugins_title }
        assertEquals(JsVoicePluginsActivity::class.java, indexed.activityClass)
        assertEquals(listOf(R.string.settings_search_group_android, R.string.settings_group_convenience), indexed.pathRes)
    }

    @Test fun codeSelectorOpensFromTheThirdInputEntryWithDictionaryCodesByDefault() = page { activity, current ->
        current().preferenceScreen.find(activity.getString(R.string.settings_group_input)).performClick()
        val input = current() as SettingsGroupFragment
        val title = activity.getString(R.string.code_choice_settings)
        assertEquals(title, input.preferenceScreen.entries()[2].title)

        val group = requireNotNull(SettingsGroupSpecs.find(SettingsGroupSpecs.ID_INPUT))
        assertEquals(SettingsGroupAction.Route(SettingsRoute.CodeChoices), group.entries(activity)[2].action)
        val destinations = input.findNavController().graph.filterIsInstance<FragmentNavigator.Destination>()
        val selector = destinations.single { it.className == CodeChoiceSettingsFragment::class.java.name }
        assertEquals(title, selector.label)

        val displayKey = AppPrefs.getInstance().codeChoices.display.key
        assertEquals("code_choice_display", displayKey)
        assertFalse(displayKey in KeyboardGroupFragment.KEYS_BY_GROUP.getValue(KeyboardGroupFragment.GROUP_CANDIDATE))

        val indexed = SettingsSearchIndex.entries(activity).single { it.titleRes == R.string.code_choice_display }
        assertEquals(SettingsRoute.CodeChoices, indexed.route)
        assertEquals(R.string.code_choice_settings, indexed.pathRes.last())
        assertEquals(displayKey, indexed.preferenceKey)

        input.preferenceScreen.entries()[2].performClick()
        val settings = current() as CodeChoiceSettingsFragment
        val toolbar = settings.requireView().findViewById<MaterialToolbar>(R.id.toolbar)
        assertEquals(title, toolbar.title)
        val display = requireNotNull(settings.findPreference<ListPreference>(displayKey))
        assertEquals(CodeChoiceDisplay.Converted.name, display.value)
        assertEquals(activity.getString(R.string.code_choice_display_converted), display.entry)
    }

    @Test fun developerOpensFromAdvanced() = page { activity, current ->
        current().preferenceScreen.find(activity.getString(R.string.settings_group_advanced)).performClick()
        val advanced = current() as AdvancedSettingsFragment
        advanced.preferenceScreen.find(activity.getString(R.string.developer)).performClick()
        assertTrue(current() is DeveloperFragment)
    }

    @Test fun bundledRestorePrecedesWanxiangAndCustomUpdatesInTheSameGroup() = page { activity, current ->
        val rimeEngine = current().preferenceScreen.find(activity.getString(R.string.settings_home_category_rime_engine)) as PreferenceGroup
        assertEquals(
            listOf(
                activity.getString(R.string.rime_settings),
                activity.getString(R.string.rime_schema_selector_title),
                activity.getString(R.string.rime_resource_imports),
                activity.getString(R.string.wanxiang_group)
            ),
            rimeEngine.entries().map { it.title }
        )
        val schemes = rimeEngine.find(activity.getString(R.string.rime_schema_selector_title))
        assertNotNull(schemes.icon)
        assertEquals(activity.getString(R.string.settings_home_input_schemes_summary), schemes.summary)
        val indexedSchemes = SettingsSearchIndex.entries(activity).single {
            it.titleRes == R.string.rime_schema_selector_title
        }
        assertEquals(SettingsRoute.MultiSelect(activity.getString(R.string.rime_schema_selector_title),
            "rime", "schema-selector", "Items", 1), indexedSchemes.route)
        val dictionaries = rimeEngine.find(activity.getString(R.string.rime_resource_imports))
        assertNotNull(dictionaries.icon)
        assertEquals(activity.getString(R.string.rime_resource_imports_summary), dictionaries.summary)
        val indexedDictionaries = SettingsSearchIndex.entries(activity).single {
            it.titleRes == R.string.rime_resource_imports
        }
        assertEquals(RimeResourceImportsActivity::class.java, indexedDictionaries.activityClass)
        assertEquals(indexedSchemes.pathRes, indexedDictionaries.pathRes)
        dictionaries.performClick()
        assertEquals(RimeResourceImportsActivity::class.java.name,
            shadowOf(activity).nextStartedActivity.component?.className)
        rimeEngine.find(activity.getString(R.string.wanxiang_group)).performClick()
        val group = current() as RimeSchemeUpdatesFragment
        val bundledAvailable = org.fcitx.fcitx5.android.data.BundledWanxiang.available(activity)
        val expectedTitles = buildList {
            if (bundledAvailable) add(activity.getString(R.string.bundled_wanxiang_restore))
            add(activity.getString(R.string.wanxiang_update))
            add(activity.getString(R.string.scheme_update_title))
        }
        assertEquals(expectedTitles, group.preferenceScreen.entries().map { it.title })

        val searchEntries = SettingsSearchIndex.entries(activity)
        if (bundledAvailable) {
            val bundled = searchEntries.single { it.titleRes == R.string.bundled_wanxiang_restore }
            assertEquals(SettingsRoute.RimeSchemeUpdates, bundled.route)
            group.preferenceScreen.entries()[0].performClick()
            val restoreIntent = shadowOf(activity).nextStartedActivity
            assertEquals(org.fcitx.fcitx5.android.ui.main.settings.im.RimeImportActivity::class.java.name,
                restoreIntent.component?.className)
            assertTrue(restoreIntent.getBooleanExtra(
                org.fcitx.fcitx5.android.ui.main.settings.im.RimeImportActivity.EXTRA_BUNDLED_WANXIANG, false))
        } else {
            assertTrue(searchEntries.none { it.titleRes == R.string.bundled_wanxiang_restore })
        }

        val wanxiangIndex = if (bundledAvailable) 1 else 0
        val wanxiang = searchEntries.single { it.titleRes == R.string.wanxiang_update }
        assertEquals(org.fcitx.fcitx5.android.ui.main.wanxiang.WanxiangUpdateActivity::class.java, wanxiang.activityClass)
        group.preferenceScreen.entries()[wanxiangIndex].performClick()
        assertEquals(org.fcitx.fcitx5.android.ui.main.wanxiang.WanxiangUpdateActivity::class.java.name,
            shadowOf(activity).nextStartedActivity.component?.className)

        val custom = searchEntries.single { it.titleRes == R.string.scheme_update_title }
        assertEquals(org.fcitx.fcitx5.android.ui.main.rimeupdate.RimeSchemeUpdateActivity::class.java, custom.activityClass)
        group.preferenceScreen.entries()[wanxiangIndex + 1].performClick()
        assertEquals(org.fcitx.fcitx5.android.ui.main.rimeupdate.RimeSchemeUpdateActivity::class.java.name,
            shadowOf(activity).nextStartedActivity.component?.className)
        assertTrue(searchEntries.none { it.titleRes == R.string.wanxiang_model_download })
    }

    @Test fun inputStatisticsIsLastInConvenienceAndSearchUsesThatBreadcrumb() = page { activity, current ->
        current().preferenceScreen.find(activity.getString(R.string.settings_group_convenience)).performClick()
        val convenience = current()
        assertEquals(activity.getString(R.string.stats_title), convenience.preferenceScreen.entries().last().title)
        convenience.preferenceScreen.find(activity.getString(R.string.stats_title)).performClick()
        assertEquals(org.fcitx.fcitx5.android.ui.main.stats.InputStatsActivity::class.java.name,
            shadowOf(activity).nextStartedActivity.component?.className)
        assertTrue(convenience.findNavController().popBackStack())
        current().preferenceScreen.find(activity.getString(R.string.settings_group_input)).performClick()
        assertTrue(runCatching { current().preferenceScreen.find(activity.getString(R.string.stats_title)) }.isFailure)
        val indexed = SettingsSearchIndex.entries(activity).single { it.titleRes == R.string.stats_title }
        assertEquals(listOf(R.string.settings_search_group_android, R.string.settings_group_convenience), indexed.pathRes)
        assertEquals(org.fcitx.fcitx5.android.ui.main.stats.InputStatsActivity::class.java, indexed.activityClass)
    }
}

/** Navigation and entry placement do not require starting a native input engine. */
private class SettingsNavigationDaemonDelegate(
    private val maintenanceCompletion: CompletableDeferred<Unit>? = null,
) : FcitxDaemonTestDelegate {
    val maintenanceCalls = mutableListOf<Pair<String, String>>()
    private val maintenanceApi = Proxy.newProxyInstance(
        FcitxAPI::class.java.classLoader, arrayOf(FcitxAPI::class.java)
    ) { _, method, args ->
        check(method.name == "setAddonSubConfig") { "Unexpected engine call: ${method.name}" }
        maintenanceCalls += (args[0] as String) to (args[1] as String)
        Unit
    } as FcitxAPI

    override fun connect(name: String): FcitxConnection = object : FcitxConnection {
        override fun <T> runImmediately(block: suspend FcitxAPI.() -> T): T = error("Unexpected engine read")
        override suspend fun <T> runOnReady(block: suspend FcitxAPI.() -> T): T {
            if (!name.startsWith("settings-addon-action-")) awaitCancellation()
            val result = block(maintenanceApi)
            maintenanceCompletion?.await()
            return result
        }
        override fun runIfReady(block: suspend FcitxAPI.() -> Unit) {}
        override val lifecycleScope = CoroutineScope(Dispatchers.Unconfined)
    }
    override fun disconnect(name: String) {}
}
