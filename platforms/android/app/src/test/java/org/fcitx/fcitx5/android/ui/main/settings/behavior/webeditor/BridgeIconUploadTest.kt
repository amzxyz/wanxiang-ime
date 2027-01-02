/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.ui.main.settings.behavior.webeditor

import android.os.Looper
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.buildJsonObject
import org.fcitx.fcitx5.android.FcitxApplication
import org.fcitx.fcitx5.android.data.theme.IconThemeManager
import org.fcitx.fcitx5.android.input.config.ButtonIconFile
import org.fcitx.fcitx5.android.ui.main.settings.behavior.editor.EditorApplicationShadow
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import java.io.File
import java.net.Socket
import java.util.Base64
import java.util.concurrent.CompletableFuture
import java.util.concurrent.TimeUnit

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [Config.OLDEST_SDK], application = FcitxApplication::class, shadows = [EditorApplicationShadow::class])
class BridgeIconUploadTest {
    private val slot = "keys.letter.q"

    private fun send(session: ImeWebEditorBridgeServer.Session, method: String, path: String,
                     body: String, cookie: String? = null): String = Socket("127.0.0.1", session.port).use { socket ->
        socket.soTimeout = 5000
        val bytes = body.toByteArray(Charsets.UTF_8)
        val headers = "$method $path HTTP/1.1\r\nHost: 127.0.0.1:${session.port}\r\n" +
            "Content-Length: ${bytes.size}\r\n" + (cookie?.let { "Cookie: $it\r\n" } ?: "") + "\r\n"
        socket.getOutputStream().apply { write(headers.toByteArray()); write(bytes) }
        socket.getInputStream().bufferedReader().readText()
    }

    /** The bridge saves themes on the main thread, so keep it running while the request waits. */
    private fun save(session: ImeWebEditorBridgeServer.Session, cookie: String, name: String, image: String): String {
        val icon = buildJsonObject { put(slot, JsonPrimitive(image)) }
        val body = buildJsonObject {
            put("name", JsonPrimitive(name))
            put("icons", icon)
            put("_uploads", icon)
        }.toString()
        val reply = CompletableFuture.supplyAsync { send(session, "PUT", "/api/v1/icon-theme", body, cookie) }
        val deadline = System.nanoTime() + TimeUnit.SECONDS.toNanos(10)
        while (!reply.isDone && System.nanoTime() < deadline) {
            shadowOf(Looper.getMainLooper()).idle()
            Thread.sleep(10)
        }
        return reply.get(1, TimeUnit.SECONDS)
    }

    @Test fun anUploadedImageIsStoredAsAFileTheThemeRefersTo() {
        ImeWebEditorBridgeServer.stop()
        val name = "bridge-icon-upload-test"
        try {
            val session = ImeWebEditorBridgeServer.start()
            val cookie = send(session, "POST", "/pair", "code=${session.pairingCode}")
                .lineSequence().first { it.startsWith("Set-Cookie: ") }
                .removePrefix("Set-Cookie: ").substringBefore(';')
            // Saving twice also covers replacing an image that already exists.
            for (data in listOf(byteArrayOf(1, 2, 3), byteArrayOf(4, 5, 6, 7))) {
                val image = "data:image/png;base64," + Base64.getEncoder().encodeToString(data)
                val saved = save(session, cookie, name, image)
                assertTrue(saved, saved.startsWith("HTTP/1.1 200"))
                val icon = IconThemeManager.iconThemes.first { it.name == name }.icons.getValue(slot)
                assertTrue(icon, icon.startsWith("${ButtonIconFile.PREFIX}${ButtonIconFile.DIR}/$name/"))
                assertArrayEquals(data, File(ButtonIconFile.resolvePath(icon)!!).readBytes())
                assertEquals(1, IconThemeManager.pngDirForTheme(name).list()!!.size)
            }
            val rejected = save(session, cookie, "$name-bad", "data:image/png,not-base64")
            assertTrue(rejected, rejected.startsWith("HTTP/1.1 500"))
            assertNull(IconThemeManager.iconThemes.firstOrNull { it.name == "$name-bad" })
        } finally {
            ImeWebEditorBridgeServer.stop()
            IconThemeManager.deleteTheme(name)
        }
    }
}
