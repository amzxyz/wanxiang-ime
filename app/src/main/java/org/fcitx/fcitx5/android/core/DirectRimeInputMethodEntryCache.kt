/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.core

/** Reuses the immutable frontend entry while its actually displayed fields stay equal. */
internal class DirectRimeInputMethodEntryCache(
    private val readEnglishInputType: () -> String? = { null },
) {

    companion object {
        /** 前端唯一名，见 [get] 构造的 [InputMethodEntry]。 */
        const val IME_ID = "rime"

        /** ASCII mode 的 subMode 名；前端据此判断是否在英文直通状态。 */
        const val LATIN_MODE_NAME = "Latin Mode"
        const val ENGLISH_SCHEMA_ID = "wanxiang_english"
    }

    private var entry: InputMethodEntry? = null
    private var ascii: Boolean? = null
    private var schema = ""
    private var schemaName = ""
    private var displayName = ""
    private var englishOptionsRevision: Long? = null
    private var englishInputType: String? = null

    fun clear() {
        entry = null
        ascii = null
        schema = ""
        schemaName = ""
        displayName = ""
        englishOptionsRevision = null
        englishInputType = null
    }

    fun get(
        ascii: Boolean,
        schema: String,
        schemaName: String,
        displayName: String,
        optionsRevision: Long? = null,
    ): InputMethodEntry {
        val inputType = if (schema == ENGLISH_SCHEMA_ID && optionsRevision != null) {
            if (englishOptionsRevision != optionsRevision) {
                englishInputType = readEnglishInputType()
                englishOptionsRevision = optionsRevision
            }
            englishInputType
        } else null
        val cached = entry
        if (cached != null && this.ascii == ascii && this.displayName == displayName &&
            this.schema == schema && (ascii || this.schemaName == schemaName) &&
            cached.rimeInputType == inputType) return cached

        this.ascii = ascii
        this.schema = schema
        this.schemaName = schemaName
        this.displayName = displayName
        val subMode = if (ascii) {
            InputMethodSubMode(LATIN_MODE_NAME, "abc", "fcitx_rime_latin")
        } else {
            InputMethodSubMode(schemaName, schemaName, "fcitx-rime:$schema")
        }
        return InputMethodEntry(
            IME_ID, displayName, "fcitx-rime", "中州韵", "㞢", "zh", "rime", true, subMode,
            schemaId = schema,
            rimeInputType = inputType,
        ).also { entry = it }
    }
}
