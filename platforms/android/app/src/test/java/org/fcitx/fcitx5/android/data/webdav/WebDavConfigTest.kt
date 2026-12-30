/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.data.webdav

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.net.URI

class WebDavConfigTest {
    @Test
    fun pastedAddressSuppliesProtocolPortAndEntireRemoteFolder() {
        val resolved = WebDavAddress(
            host = "http://nas.example.com:5005/home/%E8%B5%84%E6%96%99/rime-sync/",
            port = "443",
            directory = "old-folder"
        ).resolve()
        assertEquals(WebDavAddress("http", "nas.example.com", "5005", "home/资料/rime-sync"), resolved)
        assertEquals("http://nas.example.com:5005/", resolved?.origin)
    }

    @Test
    fun blankPortUsesTheProtocolDefault() {
        for ((scheme, defaultPort) in listOf("http" to 80, "https" to 443)) {
            val fields = WebDavAddress(scheme, "nas.example.com", directory = "home/rime-sync")
            val resolved = requireNotNull(fields.resolve())
            assertEquals("", resolved.port)
            assertEquals(defaultPort, URI(resolved.origin).toURL().defaultPort)
            assertEquals("5006", fields.copy(port = "5006").resolve()?.port)
        }
    }

    @Test
    fun remoteFolderMustBeRelativeAndPortMustBeValid() {
        val fields = WebDavAddress(host = "nas.example.com", port = "5006", directory = "home/rime-sync")
        assertEquals("home/rime-sync", fields.relativeDirectory())
        assertEquals("https://nas.example.com:5006/", fields.resolve()?.origin)
        assertEquals("home/rime-sync", fields.copy(directory = "home / rime-sync/").relativeDirectory())
        assertNull(fields.copy(directory = "/home/rime-sync").relativeDirectory())
        assertNull(fields.copy(directory = "../home/rime-sync").relativeDirectory())
        assertNull(fields.copy(port = "65536").resolve())
    }

    @Test
    fun rootUrlKeepsBasePathAndEncodesEverySegment() {
        val config = WebDavConfig(
            baseUrl = "https://example.com/dav/",
            remoteDir = "资料/rime sync",
            username = "user",
            password = "pass"
        )
        assertEquals(
            "https://example.com/dav/%E8%B5%84%E6%96%99/rime%20sync/",
            config.rootUrl
        )
    }

    @Test
    fun homeWithChineseFolderRoundTripsWithoutChangingTheServerRoot() {
        val config = WebDavConfig("https://nas.example.com:5006/", "home/万象拼音/rime sync", "", "")
        val file = "device/词.tsv"
        val url = config.fileUrl(file)
        assertEquals("https://nas.example.com:5006/home/%E4%B8%87%E8%B1%A1%E6%8B%BC%E9%9F%B3/rime%20sync/device/%E8%AF%8D.tsv", url)
        assertEquals(file, config.relativePathOf(url))
        assertEquals(file, config.relativePathOf(URI(url).rawPath.replace("%E4", "%e4")))
        assertNull(config.relativePathOf(url.replace("/home/", "/Home/")))
    }

    @Test
    fun emptyRemoteDirFallsBackToBaseUrl() {
        val config = WebDavConfig("https://example.com/dav", " / ", "", "")
        assertEquals("https://example.com/dav/", config.rootUrl)
    }

    @Test
    fun fileUrlAppendsEncodedRelativePath() {
        val config = WebDavConfig("https://example.com/dav/", "sync", "", "")
        assertEquals(
            "https://example.com/dav/sync/a%20b%2Bc.txt",
            config.fileUrl("a b+c.txt")
        )
    }

    @Test
    fun relativePathOfStripsTheConfiguredRoot() {
        val config = WebDavConfig("https://example.com/dav/", "sync", "", "")
        assertEquals(
            "sub/a.txt",
            config.relativePathOf("https://example.com/dav/sync/sub/a.txt")
        )
        assertEquals("a.txt", config.relativePathOf("/dav/sync/a.txt"))
        assertNull(config.relativePathOf("/dav/other/a.txt"))
        assertNull(config.relativePathOf("/dav/sync/"))
    }

    @Test
    fun relativePathOfPreservesLiteralPlus() {
        val config = WebDavConfig("https://example.com/dav/", "sync", "", "")
        assertEquals("a+b.txt", config.relativePathOf("/dav/sync/a+b.txt"))
        assertEquals("a+b.txt", config.relativePathOf("/dav/sync/a%2Bb.txt"))
    }

    @Test
    fun relativePathOfIgnoresPercentEscapeHexCaseOnly() {
        val config = WebDavConfig("https://example.com/dav/", "资料/sync", "", "")
        assertEquals(
            "device/file.txt",
            config.relativePathOf("/dav/%e8%b5%84%e6%96%99/sync/device/file.txt")
        )
        assertNull(config.relativePathOf("/dav/%e8%b5%84%e6%96%99/SYNC/device/file.txt"))
    }

    @Test
    fun relativePathOfAcceptsAnyEquivalentEscapingOfTheRoot() {
        // The second form is what Apache mod_dav returns for each folder.
        for ((folder, href) in listOf(
            "me@example.com" to "/dav/me@example.com/",
            "~me" to "/dav/~me/",
            "rime(备份)" to "/dav/rime(%e5%a4%87%e4%bb%bd)/",
            "a+b" to "/dav/a+b/"
        )) {
            val config = WebDavConfig("https://example.com/dav/", folder, "", "")
            for (root in listOf(href, URI(config.rootUrl).rawPath, "https://example.com$href")) {
                assertEquals(root, "Desk/zc.userdb.tsv", config.relativePathOf(root + "Desk/zc.userdb.tsv"))
                assertEquals(root, "Desk", config.relativePathOf(root + "Desk/"))
                assertNull(root, config.relativePathOf(root))
            }
        }
    }

    @Test
    fun relativePathOfOnlyMatchesWholeRootSegments() {
        val config = WebDavConfig("https://example.com/dav/", "sync", "", "")
        assertNull(config.relativePathOf("/dav/sync2/a.txt"))
        assertNull(config.relativePathOf("/dav%2Fsync/a.txt"))
        assertNull(config.relativePathOf("dav/sync/a.txt"))
        val origin = WebDavConfig("https://example.com/", "", "", "")
        assertEquals("sync/a.txt", origin.relativePathOf("/sync/a.txt"))
        assertNull(origin.relativePathOf("/"))
    }

    @Test
    fun relativePathOfRejectsTraversalAndEncodedSeparators() {
        val config = WebDavConfig("https://example.com/dav/", "sync", "", "")
        assertNull(config.relativePathOf("/dav/sync/../private.txt"))
        assertNull(config.relativePathOf("/dav/sync/%2e%2e/private.txt"))
        assertNull(config.relativePathOf("/dav/sync/%2e%2e%2fprivate.txt"))
    }

    @Test
    fun validatesSchemeAndHost() {
        assertTrue(WebDavConfig("https://example.com/dav/", "x", "", "").isValid())
        assertTrue(WebDavConfig("http://127.0.0.1:8080/", "x", "", "").isValid())
        assertFalse(WebDavConfig("example.com/dav", "x", "", "").isValid())
        assertFalse(WebDavConfig("ftp://example.com", "x", "", "").isValid())
        assertFalse(WebDavConfig("https://", "x", "", "").isValid())
    }
}
