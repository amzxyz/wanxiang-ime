/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.config

import kotlinx.serialization.Serializable
import kotlinx.serialization.json.JsonElement

/** Usage is structural; an alias is display metadata, never a selection rule. */
@Serializable
internal enum class KeyboardRole { CHINESE, ENGLISH, NUMBER, SYMBOL, FUNCTION }

/** Companion layouts belong to the main layout. Its split arrangement shares that layout ID. */
@Serializable
internal data class KeyboardCompanions(
    val englishId: String = BuiltinLayoutCatalog.ENGLISH_ID,
    val numberId: String = BuiltinLayoutCatalog.NUMBER_ID,
    val symbolId: String = BuiltinLayoutCatalog.SYMBOL_PICKER_ID,
) {
    fun layoutId(role: KeyboardRole) = when (role) {
        KeyboardRole.ENGLISH -> englishId
        KeyboardRole.NUMBER -> numberId
        KeyboardRole.SYMBOL -> symbolId
        else -> error("No companion layout for $role")
    }

    fun withLayout(role: KeyboardRole, id: String) = when (role) {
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

    fun companionsFor(main: KeyboardLayoutDefinition?): KeyboardCompanions {
        val set = main?.takeIf { it.role == KeyboardRole.CHINESE }?.companions ?: return KeyboardCompanions()
        val english = set.englishId.takeIf { layouts[it]?.role == KeyboardRole.ENGLISH }
            ?: BuiltinLayoutCatalog.ENGLISH_ID
        val number = set.numberId.takeIf { layouts[it]?.role == KeyboardRole.NUMBER }
            ?: BuiltinLayoutCatalog.NUMBER_ID
        val symbols = set.symbolId.takeIf { layouts[it]?.role == KeyboardRole.SYMBOL }
            ?: BuiltinLayoutCatalog.SYMBOL_PICKER_ID
        return KeyboardCompanions(english, number, symbols)
    }

    private fun primary(schemaId: String?, bindings: Map<String, String>): KeyboardLayoutDefinition? {
        val bound = schemaId?.let(bindings::get)?.let(layouts::get)
        return bound?.takeIf { it.isGroup }
            ?: layouts[BuiltinLayoutCatalog.defaultId(KeyboardRole.CHINESE, schemaId)]
                ?.takeIf { it.isGroup }
            ?: layouts[BuiltinLayoutCatalog.CHINESE_ID]?.takeIf { it.isGroup }
    }

    fun resolve(role: KeyboardRole, schemaId: String? = null,
                bindings: Map<String, String> = emptyMap()): KeyboardLayoutDefinition? {
        if (role == KeyboardRole.CHINESE) return primary(schemaId, bindings)
        if (role != KeyboardRole.FUNCTION && !schemaId.isNullOrBlank()) {
            val id = primary(schemaId, bindings)?.companions?.layoutId(role)
            id?.let(layouts::get)?.takeIf { it.role == role }?.let { return it }
        }
        return layouts[BuiltinLayoutCatalog.defaultId(role)]?.takeIf { it.role == role }
    }
}
