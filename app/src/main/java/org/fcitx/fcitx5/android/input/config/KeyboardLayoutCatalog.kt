/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.config

import kotlinx.serialization.Serializable
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonElement
import kotlinx.serialization.json.JsonNull
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import org.fcitx.fcitx5.android.core.DirectRimeInputMethodEntryCache
import org.fcitx.fcitx5.android.input.keyboard.LayoutVariant
import org.fcitx.fcitx5.android.input.keyboard.LayoutVariantResolver
import org.fcitx.fcitx5.android.input.keyboard.normalizeSharedKeyLetters

/** Usage is structural; an alias is display metadata, never a selection rule. */
@Serializable
internal enum class KeyboardRole { CHINESE, ENGLISH, NUMBER, SYMBOL, FUNCTION }

/** A group keeps its stable layout ID and may select a different Chinese keyboard. */
@Serializable
internal data class KeyboardCompanions(
    val englishId: String = BuiltinLayoutCatalog.ENGLISH_ID,
    val numberId: String = BuiltinLayoutCatalog.NUMBER_ID,
    val symbolId: String = BuiltinLayoutCatalog.SYMBOL_PICKER_ID,
    val mainId: String? = null,
) {
    fun layoutId(role: KeyboardRole) = when (role) {
        KeyboardRole.ENGLISH -> englishId
        KeyboardRole.NUMBER -> numberId
        KeyboardRole.SYMBOL -> symbolId
        else -> error("No companion layout for $role")
    }

    fun withLayout(role: KeyboardRole, id: String) = when (role) {
        KeyboardRole.CHINESE -> copy(mainId = id)
        KeyboardRole.ENGLISH -> copy(englishId = id)
        KeyboardRole.NUMBER -> copy(numberId = id)
        KeyboardRole.SYMBOL -> copy(symbolId = id)
        else -> error("No companion layout for $role")
    }
}

@Serializable
internal data class KeyboardLayoutDefinition(
    val id: String,
    val name: String,
    val role: KeyboardRole,
    val content: JsonElement,
    val author: String = "",
    val alias: String = "",
    val themeId: String? = null,
    val fontId: String? = null,
    val uppercaseLetters: Boolean = role == KeyboardRole.CHINESE,
    // A missing field in an older layout keeps its default group. New standalone Chinese
    // layouts persist an explicit null until they become the main keyboard of a group.
    val companions: KeyboardCompanions? = if (role == KeyboardRole.CHINESE) KeyboardCompanions() else null,
) {
    val isGroup: Boolean get() = role == KeyboardRole.CHINESE && companions != null
}

@Serializable
internal data class KeyboardLayoutLibrary(val layouts: List<KeyboardLayoutDefinition>) {
    init {
        require(layouts.all { it.id.isNotBlank() && it.name.isNotBlank() })
        require(layouts.map { it.id }.distinct().size == layouts.size)
    }
}

/** Read-only index. A scheme owns its optional layout ID, not the reverse. */
internal class KeyboardLayoutCatalog(library: KeyboardLayoutLibrary) {
    val layouts = library.layouts.associateBy { it.id }

    fun mainFor(group: KeyboardLayoutDefinition): KeyboardLayoutDefinition =
        group.companions?.mainId?.let(layouts::get)?.takeIf { it.role == KeyboardRole.CHINESE } ?: group

    fun companionsFor(group: KeyboardLayoutDefinition): KeyboardCompanions {
        val set = group.companions ?: return KeyboardCompanions()
        val english = set.englishId.takeIf { layouts[it]?.role == KeyboardRole.ENGLISH }
            ?: BuiltinLayoutCatalog.ENGLISH_ID
        val number = set.numberId.takeIf { layouts[it]?.role == KeyboardRole.NUMBER }
            ?: BuiltinLayoutCatalog.NUMBER_ID
        val symbols = set.symbolId.takeIf { layouts[it]?.role == KeyboardRole.SYMBOL }
            ?: BuiltinLayoutCatalog.SYMBOL_PICKER_ID
        val main = mainFor(group).id.takeIf { it != group.id }
        return KeyboardCompanions(english, number, symbols, main)
    }

    fun groupFor(schemaId: String?, bindings: Map<String, String> = emptyMap()): KeyboardLayoutDefinition? {
        val bound = schemaId?.let(bindings::get)?.let(layouts::get)
        return bound?.takeIf { it.isGroup }
            ?: layouts[BuiltinLayoutCatalog.defaultId(KeyboardRole.CHINESE, schemaId)]
                ?.takeIf { it.isGroup }
            ?: layouts[BuiltinLayoutCatalog.CHINESE_ID]?.takeIf { it.isGroup }
    }

    fun resolve(role: KeyboardRole, schemaId: String? = null,
                bindings: Map<String, String> = emptyMap()): KeyboardLayoutDefinition? {
        if (role == KeyboardRole.CHINESE) return groupFor(schemaId, bindings)?.let(::mainFor)
        if (role != KeyboardRole.FUNCTION && !schemaId.isNullOrBlank()) {
            val id = groupFor(schemaId, bindings)?.companions?.layoutId(role)
            id?.let(layouts::get)?.takeIf { it.role == role }?.let { return it }
        }
        return layouts[BuiltinLayoutCatalog.defaultId(role)]?.takeIf { it.role == role }
    }

    fun resolveStandaloneEnglish(
        inputType: String?,
        bindings: Map<String, String>,
        builtins: KeyboardLayoutCatalog,
    ): KeyboardLayoutDefinition? {
        val bound = resolve(KeyboardRole.ENGLISH, DirectRimeInputMethodEntryCache.ENGLISH_SCHEMA_ID, bindings)
        val presetId = BuiltinLayoutCatalog.layoutIdForEnglishInputType(inputType)
        val original = builtins.layouts[presetId] ?: return bound
        val layout = sequenceOf(bound, layouts[presetId]).filterNotNull().firstOrNull { layout ->
            LayoutVariant.entries.all { variant ->
                val expected = sharedTapMapping(original.content, variant)
                expected != null && sharedTapMapping(layout.content, variant) == expected
            }
        } ?: original
        // Share the compact rows and ID while presenting this use of the layout in English.
        return if (layout.role == KeyboardRole.ENGLISH) layout else layout.copy(
            role = KeyboardRole.ENGLISH,
            uppercaseLetters = false,
            companions = null,
        )
    }

    private fun sharedTapMapping(content: JsonElement, variant: LayoutVariant): Map<String, String>? {
        val rows = LayoutVariantResolver.resolveRowsElement(content, variant, emptyList()) as? JsonArray ?: return null
        val keys = rows.asSequence().filterIsInstance<JsonArray>().flatten().filterIsInstance<JsonObject>()
        val mapping = mutableMapOf<String, String>()
        for (key in keys) {
            val rawMembers = key["sharedLetters"] as? JsonArray ?: continue
            val members = normalizeSharedKeyLetters(rawMembers.map { (it as? JsonPrimitive)?.content }) ?: return null
            if (members.isEmpty()) continue
            val tap = (key["main"] as? JsonPrimitive)?.content?.lowercase()
            if (key["type"] != JsonPrimitive("AlphabetKey") || tap == null || tap !in members ||
                key["tap"]?.let { it != JsonNull } == true ||
                key["composeOverride"]?.let { it != JsonNull } == true
            ) return null
            for (member in members) {
                val previous = mapping.put(member, tap)
                if (previous != null && previous != tap) return null
            }
        }
        return mapping
    }
}
