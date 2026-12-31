/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.clipboardsync.network

import kotlinx.coroutines.runBlocking
import okhttp3.mockwebserver.Dispatcher
import okhttp3.mockwebserver.MockResponse
import okhttp3.mockwebserver.MockWebServer
import okhttp3.mockwebserver.RecordedRequest
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.fcitx.fcitx5.android.utils.appContext
import org.junit.Assert.*
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.shadows.ShadowLog
import java.io.IOException

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [Config.OLDEST_SDK], application = FcitxApplication::class, shadows = [EditorApplicationShadow::class])
class SyncClipboardUnavailableDataTest {
    private class Server : Dispatcher() {
        @Volatile var records = listOf(text("old", 0))
        @Volatile var current = """{"Type":"Text","Text":"old"}"""
        @Volatile var data: () -> MockResponse = { MockResponse().setResponseCode(404) }
        override fun dispatch(request: RecordedRequest): MockResponse {
            val path = request.requestUrl!!.encodedPath
            return when {
                path == "/api/history/query" -> MockResponse().setBody(records.joinToString(",", "[", "]"))
                path == "/SyncClipboard.json" -> MockResponse().setBody(current)
                path == "/file/broken.bin" || path == "/api/history/File-broken/data" -> data()
                else -> MockResponse().setResponseCode(500)
            }
        }
    }

    private companion object {
        fun time(second: Int) = "2026-01-01T00:00:%02dZ".format(second)
        fun text(value: String, second: Int) =
            """{"hash":"$value","text":"$value","type":"Text","createTime":"${time(second)}","lastModified":"${time(second)}"}"""
        fun broken(second: Int) =
            """{"hash":"broken","text":"broken.bin","type":"File","hasData":true,"createTime":"${time(second)}","lastModified":"${time(second)}"}"""
        const val BROKEN_CURRENT = """{"Type":"File","Text":"broken.bin","HasData":true,"DataName":"broken.bin"}"""

        val unavailable = mapOf<String, () -> MockResponse>(
            "missing" to { MockResponse().setResponseCode(404) },
            "damaged" to { MockResponse().setResponseCode(422) },
            "too large" to { MockResponse().setHeader("Content-Length", 32L * 1024 * 1024 + 1) },
        )
        val temporary = mapOf<String, () -> MockResponse>(
            "unauthorized" to { MockResponse().setResponseCode(401) },
            "server error" to { MockResponse().setResponseCode(500) },
            "unavailable" to { MockResponse().setResponseCode(503) },
        )
    }

    private suspend fun fetch(url: String, revision: String?) =
        SyncClient.fetchClipboard(appContext, url, "user", "pass", SyncClient.ServerBackend.SYNCCLIPBOARD, revision)

    /** Runs [block] with the revision left by a first, successful synchronisation. */
    private fun forEach(cases: Map<String, () -> MockResponse>, block: suspend (String, Server, String, String) -> Unit) {
        for ((name, response) in cases) MockWebServer().use { web ->
            val server = Server()
            web.dispatcher = server
            web.start()
            val url = web.url("/").toString()
            runBlocking {
                val revision = requireNotNull(fetch(url, null).revision)
                server.data = response
                block(name, server, url, revision)
            }
        }
    }

    @Test fun historyContinuesPastUnavailableData() = forEach(unavailable) { name, server, url, revision ->
        server.records = listOf(text("before", 1), broken(2), text("after", 3))
        val result = runCatching { fetch(url, revision) }
        assertNull("$name: ${result.exceptionOrNull()}", result.exceptionOrNull())
        assertEquals(name, listOf("before", "after"), result.getOrThrow().items.map { it.text })

        // The cursor has moved on: the same records are not delivered again.
        server.current = """{"Type":"Text","Text":"after"}"""
        val next = fetch(url, result.getOrThrow().revision)
        assertEquals(name, listOf("after"), next.items.map { it.text })
        assertEquals(name, result.getOrThrow().revision, next.revision)
    }

    @Test fun unavailableCurrentFileDoesNotStopSynchronisation() = forEach(unavailable) { name, server, url, revision ->
        server.current = BROKEN_CURRENT
        val result = runCatching { fetch(url, revision) }
        assertNull("$name: ${result.exceptionOrNull()}", result.exceptionOrNull())
        assertTrue(name, result.getOrThrow().items.isEmpty())
        assertEquals(name, revision, result.getOrThrow().revision)
        assertFalse(ShadowLog.getLogs().any { it.msg?.contains("broken.bin") == true })
        server.records = listOf(text("later", 5))
        assertEquals(name, listOf("later"), fetch(url, result.getOrThrow().revision).items.map { it.text })
    }

    @Test fun temporaryFailuresAreStillRetried() = forEach(temporary) { name, server, url, revision ->
        server.records = listOf(broken(2), text("after", 3))
        assertTrue(name, runCatching { fetch(url, revision) }.exceptionOrNull() is IOException)
        server.records = emptyList()
        server.current = BROKEN_CURRENT
        assertTrue(name, runCatching { fetch(url, revision) }.exceptionOrNull() is IOException)
    }
}
