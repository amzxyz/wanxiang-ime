/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.data.webdav

import java.io.File
import java.nio.file.Files
import java.util.concurrent.TimeUnit
import okhttp3.mockwebserver.Dispatcher
import okhttp3.mockwebserver.MockResponse
import okhttp3.mockwebserver.MockWebServer
import okhttp3.mockwebserver.RecordedRequest
import okhttp3.OkHttpClient
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Test

class WebDavClientTest {
    @Test
    fun listingOnlyReadsCompletedSnapshotsDirectlyInsideDeviceFolders() {
        MockWebServer().use { server ->
            server.dispatcher = object : Dispatcher() {
                override fun dispatch(request: RecordedRequest) = when (request.path) {
                    "/dav/sync/" -> listing(
                        "/dav/sync/" to true,
                        "/dav/sync/Phone/" to true,
                        "/dav/sync/Desk/" to true,
                        "/dav/sync/Desk/archive/" to true,
                        "/dav/sync/orphan.userdb.tsv" to false
                    )
                    "/dav/sync/Phone/" -> listing(
                        "/dav/sync/Phone/" to true,
                        "/dav/sync/Phone/zc.userdb.tsv" to false,
                        "/dav/sync/Phone/zc.pending.userdb.tsv" to false,
                        "/dav/sync/Phone/.hidden.userdb.tsv" to false,
                        "/dav/sync/Phone/settings.yaml" to false,
                        "/dav/sync/Phone/notes.tsv" to false,
                        "/dav/sync/Phone/archive/" to true,
                        "/dav/sync/Phone/archive/old.userdb.tsv" to false,
                        "/dav/sync/Desk/other.userdb.tsv" to false
                    )
                    "/dav/sync/Desk/" -> listing("/dav/sync/Desk/en.userdb.tsv" to false)
                    else -> MockResponse().setResponseCode(404)
                }
            }
            server.start()
            val config = WebDavConfig(server.url("/dav/").toString(), "sync", "", "")
            val snapshots = WebDavClient(config).listSnapshots()
            assertEquals(listOf("Phone/zc.userdb.tsv", "Desk/en.userdb.tsv"), snapshots.map { it.path })
            assertEquals(3, server.requestCount)
            repeat(3) {
                val request = server.takeRequest()
                assertEquals("PROPFIND", request.method)
                assertEquals("1", request.getHeader("Depth"))
            }
        }
    }

    @Test
    fun listingFindsSnapshotsWhenTheServerEscapesTheRootDifferently() {
        MockWebServer().use { server ->
            server.dispatcher = object : Dispatcher() {
                override fun dispatch(request: RecordedRequest) =
                    when (requireNotNull(request.path).replace("%40", "@")) {
                        "/me@example.com/" -> listing(
                            "/me@example.com/" to true,
                            "/me@example.com/Desk/" to true
                        )
                        "/me@example.com/Desk/" -> listing(
                            "/me@example.com/Desk/" to true,
                            "/me@example.com/Desk/zc.userdb.tsv" to false
                        )
                        else -> MockResponse().setResponseCode(404)
                    }
            }
            server.start()
            val config = WebDavConfig(server.url("/").toString(), "me@example.com", "", "")
            assertEquals(
                listOf("Desk/zc.userdb.tsv"),
                WebDavClient(config).listSnapshots().map { it.path }
            )
        }
    }

    private fun listing(vararg entries: Pair<String, Boolean>): MockResponse {
        val responses = entries.joinToString("") { (path, directory) ->
            val type = if (directory) "<D:collection/>" else ""
            "<D:response><D:href>$path</D:href><D:propstat>" +
                "<D:prop><D:resourcetype>$type</D:resourcetype></D:prop>" +
                "<D:status>HTTP/1.1 200 OK</D:status></D:propstat></D:response>"
        }
        return MockResponse().setResponseCode(207).setBody("<D:multistatus xmlns:D=\"DAV:\">$responses</D:multistatus>")
    }

    @Test
    fun connectionTestUsesSelectedRemoteFolder() {
        MockWebServer().use { server ->
            server.start()
            server.enqueue(listing("/home/rime-sync/" to true))
            val config = WebDavConfig(server.url("/").toString(), "home/rime-sync", "", "")
            WebDavClient(config).checkConnection()
            val request = server.takeRequest()
            assertEquals("PROPFIND", request.method)
            assertEquals("/home/rime-sync/", request.path)
            assertEquals("0", request.getHeader("Depth"))
        }
    }

    @Test
    fun uploadUsesObservedVersionAndSurfacesConcurrentChange() {
        MockWebServer().use { server ->
            server.start()
            server.enqueue(MockResponse().setResponseCode(412).setBody("Precondition Failed"))
            val root = Files.createTempDirectory("webdav-upload-test").toFile()
            try {
                val source = File(root, "snapshot.txt").apply { writeText("local update") }
                val config = WebDavConfig(server.url("/dav/").toString(), "sync", "", "")
                val result = runCatching {
                    WebDavClient(config).upload(
                        source,
                        "device/snapshot.txt",
                        UploadPrecondition(expectedEtag = "\"observed\"")
                    )
                }
                assertTrue(result.isFailure)
                assertEquals(412, (result.exceptionOrNull() as? WebDavException)?.status)
                val request = server.takeRequest()
                assertNotNull(request)
                assertEquals("\"observed\"", request.getHeader("If-Match"))
                assertEquals(null, request.getHeader("If-None-Match"))
            } finally {
                root.deleteRecursively()
            }
        }
    }

    @Test
    fun uploadChecksPublishedVersionBeforeRecordingSuccess() {
        MockWebServer().use { server ->
            server.start()
            val client = WebDavClient(WebDavConfig(server.url("/").toString(), "sync", "", ""))
            val source = Files.createTempFile("webdav-upload", ".tsv").toFile()
            try {
                source.writeText("local")
                fun upload() = client.upload(source, "device/a", UploadPrecondition(requireMissing = true))
                server.enqueue(MockResponse().setResponseCode(201))
                server.enqueue(MockResponse().setResponseCode(404))
                assertTrue(runCatching { upload() }.isFailure)
                for (content in listOf("other", "local")) {
                    server.enqueue(MockResponse().setResponseCode(204))
                    server.enqueue(listing("/sync/device/a" to false))
                    server.enqueue(MockResponse().setBody(content))
                    assertEquals(content == "local", runCatching { upload() }.isSuccess)
                }
                assertEquals("local", source.readText())
                assertEquals(8, server.requestCount)
            } finally {
                source.delete()
            }
        }
    }

    @Test
    fun firstUploadRequiresRemotePathToRemainMissing() {
        MockWebServer().use { server ->
            server.start()
            server.enqueue(MockResponse().setResponseCode(412).setBody("Precondition Failed"))
            val root = Files.createTempDirectory("webdav-upload-test").toFile()
            try {
                val source = File(root, "snapshot.txt").apply { writeText("local update") }
                val config = WebDavConfig(server.url("/dav/").toString(), "sync", "", "")
                runCatching {
                    WebDavClient(config).upload(
                        source,
                        "device/snapshot.txt",
                        UploadPrecondition(requireMissing = true)
                    )
                }
                assertEquals("*", server.takeRequest().getHeader("If-None-Match"))
            } finally {
                root.deleteRecursively()
            }
        }
    }

    @Test
    fun connectionRejectsLoginPageWrongDirectoryAndDeniedProperties() {
        MockWebServer().use { server ->
            server.start()
            val client = WebDavClient(WebDavConfig(server.url("/").toString(), "sync", "", ""))
            server.enqueue(MockResponse().setBody("<html/>"))
            server.enqueue(listing("/other/" to true))
            server.enqueue(listing("/sync/" to false))
            server.enqueue(MockResponse().setResponseCode(207).setBody(
                """<D:multistatus xmlns:D="DAV:"><D:response><D:href>/sync/</D:href>
                    <D:propstat><D:prop><D:resourcetype><D:collection/></D:resourcetype></D:prop>
                    <D:status>HTTP/1.1 403 Forbidden</D:status></D:propstat></D:response></D:multistatus>"""
            ))
            repeat(4) { assertTrue(runCatching { client.checkConnection() }.isFailure) }
        }
    }

    @Test
    fun splitPropertiesAndIncompleteDownloadsPreservePreviousSnapshot() {
        MockWebServer().use { server ->
            server.start()
            val client = WebDavClient(WebDavConfig(server.url("/").toString(), "sync", "", ""))
            val body = "#@/db_type\tuserdb\n#@/record_count\t1\n"
            server.enqueue(MockResponse().setResponseCode(207).setBody(
                """<D:multistatus xmlns:D="DAV:"><D:response><D:href>/sync/a</D:href>
                    <D:propstat><D:prop><D:getetag>"v1"</D:getetag></D:prop><D:status>HTTP/1.1 200 OK</D:status></D:propstat>
                    <D:propstat><D:prop><D:getcontentlength>100</D:getcontentlength></D:prop>
                    <D:status>HTTP/1.1 200 OK</D:status></D:propstat></D:response></D:multistatus>"""
            ))
            val entry = requireNotNull(client.stat("a"))
            assertEquals(100L, entry.size)
            assertEquals("\"v1\"", entry.etag)
            val root = Files.createTempDirectory("webdav-test").toFile()
            try {
                val target = File(root, "a").apply { writeText("old") }
                server.enqueue(MockResponse().setResponseCode(206).setBody(body))
                server.enqueue(MockResponse().setBody(body))
                server.enqueue(MockResponse().setHeader("ETag", "\"v2\"").setBody(body))
                for (size in listOf(-1L, entry.size, -1L)) {
                    val observed = RemoteSnapshot(size, 0L, entry.etag)
                    assertTrue(runCatching { client.download("a", target, root, observed) }.isFailure)
                    assertEquals("old", target.readText())
                    assertEquals(listOf("a"), root.list()?.toList())
                }
            } finally {
                root.deleteRecursively()
            }
        }
    }

    @Test
    fun interruptedDownloadPreservesExistingFile() {
        MockWebServer().use { server ->
            server.start()
            server.enqueue(
                MockResponse()
                    .setBody("partial")
                    .setHeader("Content-Length", "100")
            )
            val root = Files.createTempDirectory("webdav-download-test").toFile()
            try {
                val target = File(root, "snapshot.txt").apply { writeText("previous snapshot") }
                val config = WebDavConfig(server.url("/dav/").toString(), "sync", "", "")
                val client = WebDavClient(
                    config,
                    OkHttpClient.Builder().readTimeout(200, TimeUnit.MILLISECONDS).build()
                )

                val result = runCatching {
                    client.download("snapshot.txt", target, root)
                }

                assertTrue(result.isFailure)
                assertEquals("previous snapshot", target.readText())
                assertEquals(listOf("snapshot.txt"), root.listFiles()?.map { it.name })
            } finally {
                root.deleteRecursively()
            }
        }
    }

    @Test
    fun completedDownloadAtomicallyReplacesExistingFile() {
        MockWebServer().use { server ->
            server.start()
            // Longer than the header buffer, so the remaining body is copied as well.
            val snapshot = "#@/db_name\tzc\r\n#@/db_type\tuserdb\r\n#@/record_count\t9000\r\n" +
                "ni hao\t\u4f60\u597d\tc=1 d=1 t=1\r\n".repeat(9000)
            server.enqueue(MockResponse().setBody(snapshot))
            val root = Files.createTempDirectory("webdav-download-test").toFile()
            try {
                val target = File(root, "snapshot.txt").apply { writeText("previous snapshot") }
                val config = WebDavConfig(server.url("/dav/").toString(), "sync", "", "")

                WebDavClient(config).download("snapshot.txt", target, root)

                assertEquals(snapshot, target.readText())
                assertEquals(listOf("snapshot.txt"), root.listFiles()?.map { it.name })
            } finally {
                root.deleteRecursively()
            }
        }
    }

    @Test
    fun successfulResponseWithoutSnapshotHeaderPreservesExistingFile() {
        val type = "#@/db_type\tuserdb\n"
        val count = "#@/record_count\t0\n"
        val invalid = listOf(
            "",
            "<!DOCTYPE html><html><body>Sign in</body></html>\n",
            type,
            count,
            type + "#@/record_count\tmany\n",
            type + "#@/record_count\t0",
            "word\tcode\tc=1\n" + type + count
        )
        MockWebServer().use { server ->
            server.start()
            val root = Files.createTempDirectory("webdav-download-test").toFile()
            try {
                val target = File(root, "zc.userdb.tsv").apply { writeText("previous snapshot") }
                val config = WebDavConfig(server.url("/dav/").toString(), "sync", "", "")
                invalid.forEach { body ->
                    server.enqueue(MockResponse().setBody(body))
                    val result = runCatching {
                        WebDavClient(config).download("zc.userdb.tsv", target, root)
                    }
                    assertTrue("Accepted: $body", result.isFailure)
                    assertEquals("previous snapshot", target.readText())
                    assertEquals(listOf("zc.userdb.tsv"), root.listFiles()?.map { it.name })
                }
            } finally {
                root.deleteRecursively()
            }
        }
    }
}
