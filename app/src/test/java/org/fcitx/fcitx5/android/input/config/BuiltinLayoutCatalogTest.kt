/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.input.config

import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.jsonArray
import org.junit.Assert.assertEquals
import org.junit.Assert.assertSame
import org.junit.Test

class BuiltinLayoutCatalogTest {
    @Test fun preparationIncludesBuiltInBoundAndActiveSchemasWithoutDuplicates() {
        assertEquals(
            listOf("wanxiang_9key", "wanxiang_14key", "wanxiang_17key", "wanxiang_18key", "custom", "active"),
            BuiltinLayoutCatalog.schemaIdsForPreparation(
                bindings = mapOf("custom" to "layout", "wanxiang_17key" to "another-layout"),
                currentSchemaId = "active"
            )
        )
    }

    @Test fun preparationIgnoresBlankSchemaIds() {
        assertEquals(
            BuiltinLayoutCatalog.DEFAULT_CHINESE_SCHEMA_IDS,
            BuiltinLayoutCatalog.schemaIdsForPreparation(mapOf("" to "layout"), " ")
        )
    }

    @Test fun defaultMappingsMatchThePreparedBuiltInSchemaSet() {
        assertEquals("builtin-zh-9", BuiltinLayoutCatalog.defaultId(KeyboardRole.CHINESE, "wanxiang_9key"))
        assertEquals("builtin-zh-14", BuiltinLayoutCatalog.defaultId(KeyboardRole.CHINESE, "wanxiang_14key"))
        assertEquals("builtin-zh-17", BuiltinLayoutCatalog.defaultId(KeyboardRole.CHINESE, "wanxiang_17key"))
        assertEquals("builtin-zh-18", BuiltinLayoutCatalog.defaultId(KeyboardRole.CHINESE, "wanxiang_18key"))
    }

    @Test fun sharedLettersAreAddedOnlyToMatchingKeysWithoutAnExplicitSetting() {
        val oldKey = JsonObject(mapOf(
            "type" to JsonPrimitive("AlphabetKey"),
            "main" to JsonPrimitive("Q"),
            "alt" to JsonPrimitive("1"),
            "displayText" to JsonPrimitive("Q W")
        ))
        val presetKey = JsonObject(oldKey + ("sharedLetters" to JsonArray(listOf(JsonPrimitive("q"), JsonPrimitive("w")))))
        val customKey = JsonObject(oldKey + ("displayText" to JsonPrimitive("快捷")))
        val disabledKey = JsonObject(oldKey + ("sharedLetters" to JsonArray(emptyList())))
        val explicitKey = JsonObject(oldKey + ("sharedLetters" to JsonArray(listOf(JsonPrimitive("w"), JsonPrimitive("e")))))
        val layout = KeyboardLayoutDefinition("builtin-zh-14", "14键", KeyboardRole.CHINESE,
            JsonArray(listOf(JsonArray(listOf(oldKey, customKey, disabledKey, explicitKey)))))
        val preset = layout.copy(content = JsonArray(listOf(JsonArray(listOf(presetKey)))))

        val refreshed = BuiltinLayoutCatalog.refreshPresetRows(layout, preset)
        assertEquals(listOf(presetKey, customKey, disabledKey, explicitKey), refreshed.content.jsonArray.single().jsonArray)
        assertSame(refreshed, BuiltinLayoutCatalog.refreshPresetRows(refreshed, preset))
    }
}
