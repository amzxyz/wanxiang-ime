/* SPDX-License-Identifier: LGPL-2.1-or-later */
package org.fcitx.fcitx5.android.data.webdav

import okhttp3.Credentials
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.RequestBody.Companion.asRequestBody
import okhttp3.RequestBody.Companion.toRequestBody
import java.io.ByteArrayInputStream
import java.io.File
import java.io.IOException
import java.nio.charset.StandardCharsets
import java.text.ParseException
import java.text.SimpleDateFormat
import java.util.Locale
import java.util.TimeZone
import java.util.concurrent.TimeUnit
import javax.xml.parsers.DocumentBuilderFactory
import org.w3c.dom.Element
import org.w3c.dom.Node
import org.fcitx.fcitx5.android.data.RimeUserDictionaryFiles
import org.fcitx.fcitx5.android.utils.FileUtil

/** HTTP failure with the status code kept for user-facing messages. */
class WebDavException(val status: Int, message: String) : IOException(message)

/** Version observed by the preceding PROPFIND; every PUT must be conditional across devices. */
data class UploadPrecondition(
    val expectedEtag: String? = null,
    val expectedLastModified: Long = 0L,
    val requireMissing: Boolean = false
)

/**
 * Minimal WebDAV client covering what the Rime `sync` mirror needs:
 * PROPFIND (list / stat), MKCOL (create collection), PUT (upload) and GET (download).
 */
class WebDavClient(
    private val config: WebDavConfig,
    private val client: OkHttpClient = defaultClient()
) {
    data class Entry(
        val path: String,
        val isDirectory: Boolean,
        val size: Long,
        val lastModified: Long,
        val etag: String?
    )

    /** Check the collection selected for synchronization. */
    fun checkConnection() {
        val url = config.rootUrl
        val request = authorized(
            Request.Builder().url(url).method("PROPFIND", PROPFIND_BODY)
                .header("Depth", "0")
        )
        client.newCall(request).execute().use { response ->
            if (response.code !in 200..299) throw failure("PROPFIND", url, response.code, response.message)
            val entries = parseMultiStatus(response.body?.string().orEmpty(), includeRoot = true)
            check(entries.any { it.path.isEmpty() && it.isDirectory }) { "未找到指定的 WebDAV 目录" }
        }
    }

    /** Depth: 1 listing of [relativeDir]; a missing collection is reported as empty. */
    fun list(relativeDir: String): List<Entry> {
        val url = config.directoryUrl(relativeDir)
        val request = authorized(
            Request.Builder().url(url).method("PROPFIND", PROPFIND_BODY).header("Depth", "1")
        )
        client.newCall(request).execute().use { response ->
            if (response.code == 404) return emptyList()
            if (response.code !in 200..299) throw failure("PROPFIND", url, response.code, response.message)
            return parseMultiStatus(response.body?.string().orEmpty(), includeRoot = true)
                .filter { it.path.isNotEmpty() }
        }
    }

    /** Read completed snapshots directly inside each device collection. */
    fun listSnapshots(): List<Entry> = list("").asSequence()
        .filter { it.isDirectory && RimeUserDictionaryFiles.validSyncId(it.path) }
        .map { it.path }
        .distinct()
        .flatMap { device ->
            list(device).asSequence().filter {
                !it.isDirectory && it.path.substringBefore('/') == device &&
                    RimeUserDictionaryFiles.isSyncSnapshotPath(it.path)
            }
        }.toList()

    /** PROPFIND Depth: 0 for a single file, `null` when it does not exist. */
    fun stat(relativePath: String): Entry? {
        val url = config.fileUrl(relativePath)
        val request = authorized(
            Request.Builder().url(url).method("PROPFIND", PROPFIND_BODY).header("Depth", "0")
        )
        client.newCall(request).execute().use { response ->
            if (response.code == 404) return null
            if (response.code !in 200..299) throw failure("PROPFIND", url, response.code, response.message)
            return parseMultiStatus(response.body?.string().orEmpty()).singleOrNull {
                it.path == relativePath && !it.isDirectory
            } ?: throw WebDavException(0, "WebDAV 返回的文件路径不匹配")
        }
    }

    /** MKCOL the collection and every parent directory of [relativeDir]. */
    fun ensureDirectory(relativeDir: String) {
        createCollection(config.rootUrl)
        var current = ""
        relativeDir.trim().trim('/').split('/').filter { it.isNotEmpty() }.forEach { segment ->
            current = if (current.isEmpty()) segment else "$current/$segment"
            createCollection(config.directoryUrl(current))
        }
    }

    fun upload(local: File, relativePath: String, precondition: UploadPrecondition): Entry {
        val url = config.fileUrl(relativePath)
        val builder = Request.Builder().url(url)
        when {
            precondition.requireMissing -> builder.header("If-None-Match", "*")
            !precondition.expectedEtag.isNullOrBlank() && !precondition.expectedEtag.startsWith("W/") ->
                builder.header("If-Match", precondition.expectedEtag)
            precondition.expectedLastModified > 0L -> builder.header(
                "If-Unmodified-Since",
                formatHttpDate(precondition.expectedLastModified)
            )
            else -> throw WebDavException(0, "Cannot safely update a remote file without a version")
        }
        val request = authorized(builder.put(local.asRequestBody(OCTET_STREAM)))
        val uploadedTag = client.newCall(request).execute().use { response ->
            if (response.code !in setOf(200, 201, 204)) throw failure("PUT", url, response.code, response.message)
            response.header("ETag")?.trim()
        }
        val current = checkNotNull(stat(relativePath)) { "上传后未找到远端快照，请重新同步" }
        check(current.size < 0 || current.size == local.length()) { "上传后远端快照长度不符，请重新同步" }
        // PROPFIND may observe a different writer's version. Bind it to PUT or compare the bytes.
        if (uploadedTag != null && uploadedTag.startsWith('"') && uploadedTag.endsWith('"') &&
            uploadedTag.length >= 2 && !current.etag.isNullOrBlank()
        ) {
            check(uploadedTag == current.etag) { "上传后远端快照版本已变化，请重新同步" }
        } else {
            val observed = RemoteSnapshot(current.size, current.lastModified, current.etag)
            download(relativePath, local, requireNotNull(local.parentFile), observed, verifyOnly = true,
                mismatchMessage = "上传后远端快照内容不符，请重新同步")
        }
        return current
    }

    fun download(
        relativePath: String,
        target: File,
        trustedRoot: File,
        observed: RemoteSnapshot? = null,
        verifyOnly: Boolean = false,
        mismatchMessage: String = "远端已有同一同步 ID 的不同快照，请为每台设备设置不同的 ID",
        beforePublish: () -> Unit = {}
    ) {
        val url = config.fileUrl(relativePath)
        val builder = Request.Builder().url(url).get().header("Accept-Encoding", "identity")
        val tag = observed?.etag
        if (!tag.isNullOrBlank() && !tag.startsWith("W/")) {
            builder.header("If-Match", tag)
        } else if (observed != null && observed.lastModified > 0L) {
            builder.header("If-Unmodified-Since", formatHttpDate(observed.lastModified))
        }
        val request = authorized(builder)
        client.newCall(request).execute().use { response ->
            if (response.code != 200) throw failure("GET", url, response.code, response.message)
            val actualTag = response.header("ETag")
            check(tag.isNullOrBlank() || actualTag.isNullOrBlank() || tag == actualTag) {
                "远端快照版本已变化，请重新同步"
            }
            val modified = parseHttpDate(response.header("Last-Modified"))
            if (observed != null && observed.lastModified > 0 && modified > 0) {
                check(observed.lastModified == modified) { "远端快照修改时间已变化，请重新同步" }
            }
            val expectedSize = observed?.size ?: -1L
            val body = response.body ?: throw WebDavException(response.code, "GET $url returned no body")
            // Keep the previous snapshot intact until the whole response has arrived and its
            // atomic replacement succeeds. The root is also checked by the engine before this
            // call, then used here to reject redirected paths and unsafe temporary files.
            // A login page or other non-snapshot body fails here, before the replacement.
            if (verifyOnly) {
                fun digest(input: java.io.InputStream): ByteArray = input.use {
                    val hash = java.security.MessageDigest.getInstance("SHA-256")
                    val buffer = ByteArray(65536)
                    while (true) {
                        val n = it.read(buffer)
                        if (n < 0) break
                        hash.update(buffer, 0, n)
                    }
                    hash.digest()
                }
                check(target.isFile && (expectedSize < 0 || target.length() == expectedSize) &&
                    digest(body.byteStream()).contentEquals(digest(target.inputStream()))) {
                    mismatchMessage
                }
                beforePublish()
                return
            }
            FileUtil.writeAtomically(target, trustedRoot) { output ->
                body.byteStream().use { input ->
                    val header = RimeUserDictionaryFiles.readSnapshotHeader(input)
                    output.write(header)
                    val bytes = header.size + input.copyTo(output)
                    check(expectedSize < 0 || bytes == expectedSize) { "远端快照长度不符，请重新同步" }
                }
                beforePublish()
            }
        }
    }

    private fun createCollection(url: String) {
        val request = authorized(Request.Builder().url(url).method("MKCOL", EMPTY_BODY))
        client.newCall(request).execute().use { response ->
            when (response.code) {
                200, 201, 204, 301, 302, 405 -> Unit
                else -> throw failure("MKCOL", url, response.code, response.message)
            }
        }
    }

    private fun authorized(builder: Request.Builder): Request {
        if (config.username.isNotBlank()) {
            builder.header(
                "Authorization",
                Credentials.basic(config.username, config.password, StandardCharsets.UTF_8)
            )
        }
        return builder.build()
    }

    private fun failure(method: String, url: String, code: Int, message: String): WebDavException =
        WebDavException(code, "$method $url -> $code ${message.trim()}")

    private fun formatHttpDate(timestamp: Long): String =
        SimpleDateFormat("EEE, dd MMM yyyy HH:mm:ss 'GMT'", Locale.US).apply {
            timeZone = TimeZone.getTimeZone("GMT")
        }.format(java.util.Date(timestamp))

    // region PROPFIND parsing

    private fun parseMultiStatus(xml: String, includeRoot: Boolean = false): List<Entry> {
        if (xml.isBlank()) throw WebDavException(0, "WebDAV 返回空响应")
        val document = runCatching {
            DocumentBuilderFactory.newInstance().apply {
                isNamespaceAware = true
                isExpandEntityReferences = false
                runCatching { setFeature("http://apache.org/xml/features/disallow-doctype-decl", true) }
                runCatching { setFeature("http://xml.org/sax/features/external-general-entities", false) }
                runCatching { setFeature("http://xml.org/sax/features/external-parameter-entities", false) }
            }.newDocumentBuilder().parse(ByteArrayInputStream(xml.toByteArray(StandardCharsets.UTF_8)))
        }.getOrElse { throw WebDavException(0, "Cannot parse PROPFIND response: ${it.message}") }

        val root = document.documentElement
        check(root.namespaceURI == DAV_NS && root.localName == "multistatus") { "无效的 WebDAV 目录响应" }
        val responses = document.getElementsByTagNameNS(DAV_NS, "response")
        val entries = mutableListOf<Entry>()
        for (index in 0 until responses.length) {
            val response = responses.item(index) as? Element ?: continue
            val href = childText(response, "href") ?: continue
            val path = config.relativePathOf(href, includeRoot) ?: continue
            val props = successfulProps(response)
            check(props.isNotEmpty()) { "无法读取 WebDAV 资源属性，请检查访问权限" }
            fun property(name: String) = props.firstNotNullOfOrNull { childText(it, name) }
            val isDirectory = props.any { it.getElementsByTagNameNS(DAV_NS, "collection").length > 0 }
            val size = property("getcontentlength")?.toLongOrNull() ?: -1L
            val lastModified = parseHttpDate(property("getlastmodified"))
            val etag = property("getetag")?.trim()
            entries.add(Entry(path, isDirectory, size, lastModified, etag))
        }
        return entries
    }

    private fun successfulProps(response: Element): List<Element> = buildList {
        val propstats = response.getElementsByTagNameNS(DAV_NS, "propstat")
        for (index in 0 until propstats.length) {
            val propstat = propstats.item(index) as? Element ?: continue
            val status = childText(propstat, "status").orEmpty()
            if (status.trim().split(Regex("\\s+"), limit = 3).getOrNull(1) != "200") continue
            val prop = propstat.getElementsByTagNameNS(DAV_NS, "prop").item(0)
            if (prop is Element) add(prop)
        }
    }

    private fun childText(parent: Node?, localName: String): String? {
        if (parent == null) return null
        val children = parent.childNodes
        for (index in 0 until children.length) {
            val child = children.item(index) as? Element ?: continue
            if (child.localName == localName) return child.textContent
        }
        return null
    }

    private fun parseHttpDate(value: String?): Long {
        if (value.isNullOrBlank()) return 0L
        val formats = listOf(
            "EEE, dd MMM yyyy HH:mm:ss zzz",
            "EEE, dd MMM yyyy HH:mm:ss 'GMT'",
            "yyyy-MM-dd'T'HH:mm:ss'Z'"
        )
        formats.forEach { pattern ->
            val format = SimpleDateFormat(pattern, Locale.US).apply {
                timeZone = TimeZone.getTimeZone("GMT")
                isLenient = true
            }
            try {
                return format.parse(value.trim())?.time ?: 0L
            } catch (_: ParseException) {
                // try the next pattern
            }
        }
        return 0L
    }

    // endregion

    companion object {
        private const val DAV_NS = "DAV:"
        private val XML_MEDIA = "application/xml; charset=utf-8".toMediaType()
        private val OCTET_STREAM = "application/octet-stream".toMediaType()
        private val PROPFIND_BODY = ("""
            <?xml version="1.0" encoding="utf-8"?>
            <d:propfind xmlns:d="DAV:">
              <d:prop>
                <d:resourcetype/>
                <d:getcontentlength/>
                <d:getlastmodified/>
                <d:getetag/>
              </d:prop>
            </d:propfind>
        """.trimIndent()).toRequestBody(XML_MEDIA)
        private val EMPTY_BODY = "".toRequestBody(null)

        fun defaultClient(): OkHttpClient = OkHttpClient.Builder()
            .connectTimeout(30, TimeUnit.SECONDS)
            .readTimeout(120, TimeUnit.SECONDS)
            .writeTimeout(120, TimeUnit.SECONDS)
            .followRedirects(true)
            .build()
    }
}
