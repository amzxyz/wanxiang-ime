/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.data

import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import java.io.File

/** A single immutable catalog for the current engine configuration. Both the settings
 * warmup and the resource page use it; callers revalidate the workspace on the owner. */
internal class RimeResourceCatalogCache {
    data class Key(val profile: String, val user: File, val shared: File, val revision: Long)

    private val mutex = Mutex()
    private var entry: Pair<Key, String>? = null

    suspend fun read(key: Key, refresh: Boolean = false, load: suspend () -> String): String =
        mutex.withLock {
            if (!refresh) entry?.takeIf { it.first == key }?.let { return@withLock it.second }
            // No failed or cancelled load can publish a partial result.
            load().also { entry = key to it }
        }
}
