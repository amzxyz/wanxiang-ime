"""Run in temporary profiles. No desktop credentials or live input methods are accessed."""

import ctypes as c
import hashlib
import json
import os
import time
from http.server import HTTPServer, BaseHTTPRequestHandler
from pathlib import Path
import sys
import tempfile
from threading import Thread

import yaml

lib = c.CDLL(str(Path(sys.argv[1]).resolve()))
free = c.CDLL(None).free
free.argtypes = [c.c_void_p]
callback = c.CFUNCTYPE(c.c_bool, c.c_char_p, c.c_void_p)
lib.WXResources.argtypes = lib.WXChangeLocation.argtypes = [c.c_char_p] * 3 + [callback, c.c_void_p]
lib.WXWebDAV.argtypes = [c.c_char_p] * 3
lib.WXResources.restype = lib.WXChangeLocation.restype = lib.WXWebDAV.restype = c.c_void_p
lib.WXNextSync.argtypes = [c.c_char_p, c.c_int64]
lib.WXNextSync.restype = c.c_int64
lib.WXSyncDeadline.argtypes = lib.WXNextSync.argtypes
lib.WXSyncDeadline.restype = lib.WXLastScheduledSync.restype = c.c_int64
lib.WXLastScheduledSync.argtypes = [c.c_char_p]
lib.WXFinishScheduledSync.argtypes = [c.c_char_p, c.c_int64, c.c_int64, c.c_bool]
lib.WXFinishScheduledSync.restype = c.c_bool


def parse(ptr, fail=False):
    assert ptr
    try:
        value = json.loads(c.string_at(ptr))
        assert ("error" in value) == fail, value
        return value
    finally:
        free(ptr)


def resources(root):
    build = root / "build"
    build.mkdir()
    shared = root / "shared"
    shared.mkdir()
    (build / "default.yaml").write_text("schema_list: [{schema: demo}]")
    base = {"schema": {"schema_id": "demo", "name": "Demo"}, "build": {
        "$aux_code": {"type": "auxiliary", "aux": {"$test": []}},
        "$words": {"type": "dictionary", "packs": ["original"]},
        "$extra": {"type": "rewrite", "files": ["base.txt"]}}}
    path = "demo.schema.yaml"
    (shared / path).write_text(yaml.safe_dump(base))
    custom = root / "demo.custom.yaml"
    custom.write_text("patch:\n  menu/page_size: 9  # keep me\n")
    system = shared / "aux_code.yaml"
    system.write_text("default")
    local = root / "aux_code.yaml"
    local.write_text("private")
    reject = False

    @callback
    def rebuild(name, ctx):
        nonlocal reject
        if reject:
            reject = False
            return False
        doc = yaml.safe_load((shared / path).read_text())
        for key, value in yaml.safe_load(custom.read_text()).get("patch", {}).items():
            parts = key.split("/")
            if parts[0] != "build":
                continue
            obj = doc["build"][parts[1]]
            if key.endswith("/+"):
                obj[parts[2]].extend(value)
            else:
                obj[parts[2]] = value
        (build / path).write_text(yaml.safe_dump(doc))
        return True

    assert rebuild(None, None)
    (root / "resource_imports").mkdir()
    (root / "resource_imports/manifest.json").write_text("{}")
    for kind, symbol, field, file in [
        ("AUXILIARY", "$aux_code", "source", "own.yaml"),
        ("DICTIONARY", "$words", "packs", "new.dict.yaml"),
        ("REWRITE", "$extra", "files", "new.txt"),
    ]:
        incoming = root / file
        incoming.write_text("---\nname: new\nversion: '1'\n...\n词\tci\n")
        target = root / "resource_imports" / kind.lower() / file

        def run(action, fail=False):
            job = dict(scheme="demo", symbol=symbol, kind=kind, file=file,
                       action=action, paths=[str(incoming)])
            return parse(lib.WXResources(bytes(root), bytes(shared), json.dumps(job).encode(),
                                         rebuild, None), fail)

        assert len(run("list")["targets"]) == 3
        if field == "source":
            before = custom.read_text()
            custom.write_text(before + '  "build/$aux_code/source": manual.yaml\n')
            run("import", True)
            assert "manual.yaml" in custom.read_text() and not target.exists()
            custom.write_text(before)
        run("import")
        expected = str(target.relative_to(root)).removesuffix(".dict.yaml")
        assert expected in custom.read_text() and "# keep me" in custom.read_text()
        assert (field == "source") == ("/+" not in custom.read_text())
        assert system.read_text() == "default" and local.read_text() == "private"
        run("disable")
        assert expected not in custom.read_text() and target.exists()
        run("delete", True)
        assert not run("list")["bindings"][0]["enabled"]
        run("enable")
        before = custom.read_bytes(), target.read_bytes()
        incoming.write_text(incoming.read_text() + "新\txin\n")
        reject = True
        run("replace", True)
        assert before == (custom.read_bytes(), target.read_bytes())
        run("replace")
        assert target.read_bytes() == incoming.read_bytes()
        run("remove")
        assert target.is_file() and expected not in custom.read_text()
        assert yaml.safe_load(custom.read_text()) == {"patch": {"menu/page_size": 9}}
        assert system.read_text() == "default" and local.read_text() == "private"
        run("attach")
        run("remove")
        run("delete")
        assert incoming.is_file() and not target.exists() and run("list")["assets"] == []
    print("PASS 3 resource kinds, manual patches, reimport rollback, detach and explicit deletion")


class Dav(BaseHTTPRequestHandler):
    folders = {"/", "/home/", "/home/rime-sync/", "/home/rime-sync/phone/"}
    files = {}
    requests = []
    # After one successful request with this method, answer 503 until reset.
    fail_after = None
    down = False
    fault = None

    def log_message(self, *args):
        pass

    def etag(self, path):
        return '"' + hashlib.sha256(self.files[path]).hexdigest() + '"' if path in self.files else ""

    def reply(self, code, data=b""):
        self.requests.append((self.command, self.path))
        self.send_response(code)
        self.send_header("Content-Length", str(len(data)))
        if self.path in self.files and not (self.command == "PUT" and Dav.fault in ("race", "no-tag")):
            self.send_header("ETag", '"changed"' if Dav.fault == "tag" else self.etag(self.path))
            if Dav.fault == "date":
                self.send_header("Last-Modified", "Wed, 16 Nov 1994 12:45:26 GMT")
        self.end_headers()
        self.wfile.write(data)

    def transferred(self, code, data=b""):
        if self.command == Dav.fail_after:
            Dav.down = True
        self.reply(code, data)

    def do_PROPFIND(self):
        self.rfile.read(int(self.headers.get("Content-Length", 0)))
        if Dav.down:
            return self.reply(503)
        if self.path not in self.folders:
            return self.reply(404)
        body = '<d:multistatus xmlns:d="DAV:">'
        for p in sorted(self.folders | self.files.keys()):
            if not p.startswith(self.path) or "/" in p[len(self.path):].rstrip("/"):
                continue
            kind = "<d:collection/>" if p in self.folders else ""
            body += (f"<d:response><d:href>{p}</d:href><d:propstat><d:prop><d:resourcetype>{kind}"
                     f"</d:resourcetype><d:getetag>{self.etag(p)}</d:getetag>"
                     f"<d:getlastmodified>Tue, 15 Nov 1994 12:45:26 GMT</d:getlastmodified>"
                     f"<d:getcontentlength>{len(self.files.get(p, b''))}</d:getcontentlength></d:prop>"
                     "<d:status>HTTP/1.1 200 OK</d:status></d:propstat></d:response>")
        if Dav.fault == "split":
            body = body.replace("<d:propstat>", "<d:propstat><d:prop><d:getetag/></d:prop>"
                                "<d:status>HTTP/1.1 404 Not Found</d:status></d:propstat><d:propstat>")
            body = body.replace("<d:getetag>", "</d:prop><d:status>HTTP/1.1 200 OK</d:status>"
                                "</d:propstat><d:propstat><d:prop><d:getetag>")
        if Dav.fault == "denied":
            body = body.replace("200 OK", "403 Forbidden")
        self.reply(207, (body + "</d:multistatus>").encode())

    def do_MKCOL(self):
        if Dav.down:
            return self.reply(503)
        self.folders.add(self.path)
        self.reply(201)

    def do_GET(self):
        if Dav.down:
            return self.reply(503)
        data = self.files[self.path]
        self.transferred(200, data[:-1] if Dav.fault == "short" else data)

    def do_PUT(self):
        data = self.rfile.read(int(self.headers["Content-Length"]))
        if Dav.down:
            return self.reply(503)
        if self.path in self.files:
            assert self.headers["If-Match"] == self.etag(self.path)
        else:
            assert self.headers["If-None-Match"] == "*"
        self.files[self.path] = data + (b"other" if Dav.fault == "race" else b"")
        self.transferred(201)


def outcome(downloaded=0, uploaded=0, conflicts=0):
    return dict(downloaded=downloaded, uploaded=uploaded, conflicts=conflicts, failed=0, detail="")


def sync(root):
    profile = bytes(root)
    install = root / "installation.yaml"
    install.write_text("installation_id: desktop\nother: 12\n")
    local = root / "sync"
    (local / "desktop").mkdir(parents=True)
    backup = b"#@/db_name\tzc\n#@/db_type\tuserdb\n#@/record_count\t0\n#---\n"
    (local / "desktop/zc.userdb.tsv").write_bytes(backup)
    (local / "desktop/private.txt").write_text("ignored")
    peer = "/home/rime-sync/phone/zc.userdb.tsv"
    Dav.files[peer] = backup.replace(b"#---\n", b"").replace(b"\n", b"\r\n")
    Dav.files["/home/rime-sync/phone/private.txt"] = b"ignored"
    with HTTPServer(("127.0.0.1", 0), Dav) as server:
        Thread(target=server.serve_forever, daemon=True).start()

        def run(op, data=None, fail=False):
            return parse(lib.WXWebDAV(profile, op.encode(), json.dumps(data or {}).encode()), fail)

        config = dict(host="127.0.0.1", port=server.server_port, scheme="http", folder="home/rime-sync",
                      account="demo", password="local-fixture", enabled=True, mode=1, minutes=15)
        run("test", dict(config, folder="/home"), True)
        run("test", dict(config, folder="home/nonexistent"), True)
        assert "/home/nonexistent/" not in Dav.folders
        assert all(method == "PROPFIND" for method, _ in Dav.requests)
        run("test", config)
        Dav.fault = "split"
        run("test", config)
        Dav.fault = "denied"
        run("test", config, fail=True)
        Dav.fault = None
        assert run("load") == {}
        run("save", config)
        assert "password" not in run("load")
        assert "local-fixture" not in (root / ".webdav/settings.json").read_text()
        assert lib.WXNextSync(profile, 100) == 1000
        settings = root / ".webdav/settings.json"
        saved = int(settings.stat().st_mtime)
        due = saved + 900
        restart = saved + 86400 * 4
        assert lib.WXSyncDeadline(profile, restart) == due
        assert lib.WXSyncDeadline(profile, restart + 60) == due  # busy
        assert lib.WXFinishScheduledSync(profile, due, restart, True)
        assert not lib.WXFinishScheduledSync(profile, due, restart, True)
        assert lib.WXLastScheduledSync(profile) == restart
        assert lib.WXSyncDeadline(profile, restart) == restart + 900
        run("save", dict(config, mode=2, minutes=480))
        evening = int(time.mktime((2026, 1, 10, 17, 0, 0, 0, 0, -1)))
        os.utime(settings, (evening, evening))
        morning = int(time.mktime((2026, 1, 11, 8, 0, 0, 0, 0, -1)))
        assert lib.WXSyncDeadline(profile, morning + 3600) == morning
        assert lib.WXFinishScheduledSync(profile, morning, morning + 3600, False)
        assert lib.WXLastScheduledSync(profile) == -(morning + 3600)
        assert lib.WXSyncDeadline(profile, morning + 3600) > morning + 3600
        run("save", config)
        assert not lib.WXLastScheduledSync(profile)
        assert run("sync") == outcome(1, 1)
        assert (local / "phone/zc.userdb.tsv").read_bytes() == Dav.files[peer]
        assert not (local / "phone/private.txt").exists()
        assert run("sync") == outcome()
        assert all("private" not in p for _, p in Dav.requests)
        Dav.fault = "split"
        Dav.requests.clear()
        assert run("sync") == outcome()
        assert all(method == "PROPFIND" for method, _ in Dav.requests)
        Dav.fault = "denied"
        run("sync", fail=True)
        Dav.fault = None
        (local / "desktop/zc.userdb.tsv").write_bytes(backup + b"\n")
        assert run("sync")["uploaded"] == 1
        # A missing peer copy is repaired in either direction without propagating deletes.
        cached = local / "phone/zc.userdb.tsv"
        del Dav.files[peer]
        assert run("sync") == outcome(uploaded=1)
        cached.unlink()
        assert run("sync") == outcome(downloaded=1)
        # Both changed. A newer local wins, then a newer remote wins.
        cached.write_bytes(backup + b"left")
        Dav.files[peer] = backup + b"right"
        assert run("sync") == outcome(uploaded=1, conflicts=1)
        assert Dav.files[peer] == cached.read_bytes()
        cached.write_bytes(backup + b"older")
        os.utime(cached, (100, 100))
        Dav.files[peer] = backup + b"newer"
        assert run("sync") == outcome(downloaded=1, conflicts=1)
        assert cached.read_bytes() == Dav.files[peer]
        assert run("sync") == outcome()
        versions = root / ".webdav/versions.yaml"
        previous = cached.read_bytes(), versions.read_bytes()
        Dav.files[peer] = backup + b"changed"
        for Dav.fault in ("tag", "date", "short"):
            assert "下载时远端" in run("sync", fail=True)["error"]
            assert (cached.read_bytes(), versions.read_bytes()) == previous
        Dav.fault = None
        assert run("sync") == outcome(downloaded=1)
        cached.write_bytes(backup + b"local")
        previous = versions.read_bytes()
        Dav.fault = "race"
        assert "上传后远端" in run("sync", fail=True)["error"]
        assert versions.read_bytes() == previous
        Dav.fault = "no-tag"
        assert run("sync") == outcome(uploaded=1, conflicts=1)
        Dav.fault = None
        assert run("sync") == outcome()
        Dav.files["/home/rime-sync/desktop/zc.userdb.tsv"] = b"collision"
        run("sync", fail=True)
        run("disable")
        assert not lib.WXNextSync(profile, 100)
        assert not lib.WXSyncDeadline(profile, restart)
        server.shutdown()
    reload = callback(lambda *_: True)
    parse(lib.WXChangeLocation(profile, bytes(local), b"bad/name", reload, None), True)
    parse(lib.WXChangeLocation(profile, bytes(local), b"phone", reload, None), True)
    parse(lib.WXChangeLocation(profile, bytes(local), b"new", callback(lambda *_: False), None), True)
    assert (local / "desktop").exists() and not (local / "new").exists()
    parse(lib.WXChangeLocation(profile, bytes(local), b"new", reload, None))
    assert (local / "new/zc.userdb.tsv").is_file() and not (local / "desktop").exists()
    assert yaml.safe_load(install.read_text())["other"] == 12
    # The macOS settings page passes the same directory without the trailing slash.
    for index, (stored, given) in enumerate((("/", ""), ("//", ""), ("", "/"))):
        value = yaml.safe_load(install.read_text())
        old, new = value["installation_id"], f"slash{index}"
        install.write_text(yaml.safe_dump(dict(value, sync_dir=str(local) + stored)))
        parse(lib.WXChangeLocation(profile, (str(local) + given).encode(), new.encode(), reload, None))
        assert (local / new / "zc.userdb.tsv").is_file() and not (local / old).exists()
        assert yaml.safe_load(install.read_text())["installation_id"] == new
    parse(lib.WXChangeLocation(profile, (str(local) + "-other/").encode(), b"moved", reload, None), True)
    assert (local / new).exists()
    print("PASS WebDAV two profiles, CRLF, TSV only, incremental and conditional writes, ID rollback")


def resume_after_failure(root, method):
    root.mkdir()
    (root / "installation.yaml").write_text("installation_id: desktop\n")
    folder = f"home/resume-{method.lower()}"
    remote = f"/{folder}/"
    Dav.folders |= {remote, remote + "desktop/", remote + "phone/"}
    (root / "sync/desktop").mkdir(parents=True)
    upload = method == "PUT"
    device = "desktop" if upload else "phone"
    names = ["one.userdb.tsv", "two.userdb.tsv"]

    def content(name, revision):
        db = name.removesuffix(".userdb.tsv")
        return f"#@/db_name\t{db}\n#@/db_type\tuserdb\n#@/record_count\t0\n#---\n{revision}\n".encode()

    def change(revision):
        for name in names:
            if upload:
                (root / "sync/desktop" / name).write_bytes(content(name, revision))
            else:
                Dav.files[remote + "phone/" + name] = content(name, revision)

    def arrived(revision):
        done = 0
        for name in names:
            local = root / "sync" / device / name
            data = Dav.files.get(remote + device + "/" + name) if upload else (
                local.read_bytes() if local.exists() else None)
            done += data == content(name, revision)
        return done

    with HTTPServer(("127.0.0.1", 0), Dav) as server:
        Thread(target=server.serve_forever, daemon=True).start()

        def run(op, data=None, fail=False):
            return parse(lib.WXWebDAV(bytes(root), op.encode(), json.dumps(data or {}).encode()), fail)

        run("save", dict(host="127.0.0.1", port=server.server_port, scheme="http", folder=folder,
                         account="demo", password="local-fixture", enabled=True, mode=0, minutes=0))
        change("first")
        Dav.fail_after = method
        try:
            partial = run("sync")
            assert partial["failed"] == 1
            error = partial["detail"]
        finally:
            Dav.fail_after, Dav.down = None, False
        assert error == f"{method} 返回 HTTP 503", error
        assert arrived("first") == 1
        change("second")
        expected = outcome(0 if upload else 2, 2 if upload else 0)
        assert run("sync") == expected
        assert arrived("second") == 2
        assert run("sync") == outcome()
        server.shutdown()
    print(f"PASS WebDAV {'upload' if upload else 'download'} resumes after a partial sync")


def default_webdav_ports(root):
    root.mkdir()
    profile = bytes(root)

    def run(op, data=None, fail=False):
        return parse(lib.WXWebDAV(profile, op.encode(), json.dumps(data or {}).encode()), fail)

    config = dict(host="example.com", folder="home/rime-sync", account="demo",
                  password="port-fixture", enabled=True, mode=0, minutes=0)
    for scheme, default_port in (("http", 80), ("https", 443)):
        run("save", dict(config, scheme=scheme, port=default_port))
        assert run("load")["port"] == default_port
        # Clearing the default port should reuse the saved password for the same endpoint.
        run("save", dict(config, scheme=scheme, password=""))
        assert run("load")["port"] is None
        run("save", dict(config, scheme=scheme, port=5006))
        assert run("load")["port"] == 5006
        for invalid in (0, 65536, "invalid"):
            run("save", dict(config, scheme=scheme, port=invalid), fail=True)
        assert run("load")["port"] == 5006
    print("PASS WebDAV implicit HTTP and HTTPS ports, credential reuse and custom port validation")


with tempfile.TemporaryDirectory() as path:
    resources(Path(path))
    sync(Path(path))
    resume_after_failure(Path(path) / "resume-upload", "PUT")
    resume_after_failure(Path(path) / "resume-download", "GET")
    default_webdav_ports(Path(path) / "ports")
