// SPDX-License-Identifier: GPL-3.0-only
#include "desktop.h"
#include "files.h"
#include "credentials.h"
#include "WanxiangWebDavPlan.h"
#include "WanxiangWebDavSchedule.h"
#include <curl/curl.h>
#include <libxml/parser.h>
#include <map>
#include <charconv>
#include <utime.h>
#include <memory>
#include <optional>
#include <strings.h>
#include <regex>
#include <set>
#include <sstream>

namespace wanxiang {
namespace {
using namespace weasel::webdav;
using Names = std::vector<string>;
using Doc = std::unique_ptr<xmlDoc, decltype(&xmlFreeDoc)>;
constexpr size_t maxSnapshot = 128ULL << 20;

struct Settings {
    string scheme, host, folder, account;
    std::optional<int> port;
    bool enabled;
    Schedule schedule;
    Names segments;
    explicit Settings(const YAML::Node &n)
        : scheme(n["scheme"].as<string>()), host(n["host"].as<string>()),
          folder(n["folder"].as<string>()), account(n["account"].as<string>()),
          enabled(n["enabled"].as<bool>()),
          schedule{static_cast<ScheduleMode>(n["mode"].as<unsigned>()), n["minutes"].as<unsigned>()} {
        check(scheme == "https" || scheme == "http", "请选择 https 或 http");
        check(std::regex_match(host, std::regex("([A-Za-z0-9][a-zA-Z0-9.-]*|\\[[a-fA-F0-9:]+\\])")) &&
                  host.size() <= 253,
              "服务器只填主机名或 IP，请分开填写协议、端口和目录");
        if (const auto configured = n["port"]; configured && !configured.IsNull()) {
            const auto value = configured.as<int>(0);
            check(value >= 1 && value <= 65535, "端口应在 1 到 65535 之间");
            port = value;
        }
        check(!folder.empty() && folder.front() != '/' && folder.back() != '/' && folder.size() <= 1024,
              "请填写相对目录，例如 home/rime-sync，首尾不加斜杠");
        check(!account.empty() && account.size() <= 256 &&
                  account.find_first_of(":\n\r") == string::npos && account.find('\0') == string::npos,
              "请填写有效的账号");
        check(ValidSchedule(schedule),
              "定时间隔应为 15 至 1440 分钟，每日时间应在 00:00 至 23:59 之间");
        std::istringstream path(folder);
        string part;
        while (std::getline(path, part, '/')) {
            check(safeName(part) && segments.size() < 32 && part.find('%') == string::npos,
                  "远端目录包含无效路径，请直接填写目录名");
            segments.push_back(part);
        }
    }
    string server() const {
        const int effective_port = port.value_or(scheme == "https" ? 443 : 80);
        return scheme + "://" + host + ":" + std::to_string(effective_port);
    }
    string key() const { return server() + "/" + EncodeSegment(account); }
    string json() const {
        return "{\"scheme\":" + quote(scheme) + ",\"host\":" + quote(host) +
               ",\"port\":" + (port ? std::to_string(*port) : "null") + ",\"folder\":" + quote(folder) +
               ",\"account\":" + quote(account) + ",\"enabled\":" + flag(enabled) +
               ",\"mode\":" + std::to_string(static_cast<unsigned>(schedule.mode)) +
               ",\"minutes\":" + std::to_string(schedule.minutes) + "}";
    }
};

struct Response {
    long code = 0;
    size_t limit = 0;
    string body;
    string tag;
    int64_t modified = 0;
    static size_t receive(char *ptr, size_t a, size_t b, void *data) noexcept {
        auto &r = *static_cast<Response *>(data);
        if (a * b > r.limit - r.body.size())
            return 0;
        try {
            r.body.append(ptr, a * b);
            return a * b;
        } catch (...) {
            return 0;
        }
    }
    static size_t header(char *ptr, size_t a, size_t b, void *data) noexcept {
        try {
            auto &r = *static_cast<Response *>(data);
            std::string_view line(ptr, a * b);
            if (line.substr(0, 5) == "HTTP/") {
                r.body.clear();
                r.tag.clear();
                r.modified = 0;
            }
            if (line.size() > 14 && !strncasecmp(ptr, "last-modified:", 14)) {
                r.modified = curl_getdate(string(line.substr(14)).c_str(), nullptr);
            }
            if (line.size() > 5 && !strncasecmp(ptr, "etag:", 5)) {
                line.remove_prefix(5);
                auto i = line.find_first_not_of(" \t\r\n");
                if (i != line.npos)
                    r.tag = string(line.substr(i, line.find_last_not_of(" \t\r\n") - i + 1));
            }
            return a * b;
        } catch (...) {
            return 0;
        }
    }
    void expect(const string &method, long status) const {
        check(code == status, method + " 返回 HTTP " + std::to_string(code));
    }
};
xmlNode *child(xmlNode *parent, const char *key) {
    if (parent)
        for (auto p = parent->children; p; p = p->next)
            if (p->type == XML_ELEMENT_NODE && xmlStrEqual(p->name, BAD_CAST key))
                return p;
    return nullptr;
}
string value(xmlNode *node) {
    auto content = node ? xmlNodeGetContent(node) : nullptr;
    if (!content)
        return {};
    string s(reinterpret_cast<const char *>(content));
    xmlFree(content);
    return s;
}
bool strong(const string &tag) {
    return StrongEtag(std::wstring(tag.begin(), tag.end())) &&
           tag.find_first_of("\r\n") == string::npos;
}
struct Entry {
    bool folder;
    string tag;
    string date;
    int64_t modified = 0, size = -1;
};
using Entries = std::map<string, Entry>;
struct Client {
    Settings config;
    string password;
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> handle{nullptr, &curl_easy_cleanup};
    Client(Settings s, string secret) : config(std::move(s)), password(std::move(secret)) {
        static const auto init = curl_global_init(CURL_GLOBAL_DEFAULT);
        check(init == CURLE_OK, "网络初始化失败");
        handle.reset(curl_easy_init());
        check(handle != nullptr, "网络初始化失败");
    }
    Response request(const string &method, const Names &path, bool folder, const string &body = {},
                     const string &guard = {}, bool selfOnly = false) {
        string url = config.server();
        for (auto &p : path)
            url += "/" + EncodeSegment(p);
        if (folder)
            url += "/";
        auto c = handle.get();
        curl_easy_reset(c);
        Response result;
        result.limit = method == "GET" ? maxSnapshot : 4ULL << 20;
        curl_easy_setopt(c, CURLOPT_URL, url.c_str());
        curl_easy_setopt(c, CURLOPT_CUSTOMREQUEST, method.c_str());
        curl_easy_setopt(c, CURLOPT_HTTPAUTH, CURLAUTH_BASIC | CURLAUTH_DIGEST);
        curl_easy_setopt(c, CURLOPT_USERNAME, config.account.c_str());
        curl_easy_setopt(c, CURLOPT_PASSWORD, password.c_str());
        curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 10L);
        curl_easy_setopt(c, CURLOPT_TIMEOUT, method == "GET" || method == "PUT" ? 120L : 25L);
        curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 0L);
        curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, &Response::receive);
        curl_easy_setopt(c, CURLOPT_WRITEDATA, &result);
        curl_easy_setopt(c, CURLOPT_HEADERFUNCTION, &Response::header);
        curl_easy_setopt(c, CURLOPT_HEADERDATA, &result);
        curl_slist *headers = nullptr;
        if (method == "PROPFIND") {
            headers = curl_slist_append(headers, selfOnly ? "Depth: 0" : "Depth: 1");
            headers = curl_slist_append(headers, "Content-Type: application/xml; charset=utf-8");
        }
        if (method == "PUT")
            headers =
                curl_slist_append(headers, "Content-Type: text/tab-separated-values; charset=utf-8");
        if (!guard.empty())
            headers = curl_slist_append(headers, guard.c_str());
        std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> keep(headers, &curl_slist_free_all);
        curl_easy_setopt(c, CURLOPT_HTTPHEADER, headers);
        if (!body.empty()) {
            curl_easy_setopt(c, CURLOPT_POSTFIELDS, body.data());
            curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(body.size()));
        }
        auto code = curl_easy_perform(c);
        check(code == CURLE_OK, method + " " + curl_easy_strerror(code));
        curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &result.code);
        return result;
    }
    Entries list(const Names &path, bool create = false, bool selfOnly = false) {
        const string query =
            R"(<D:propfind xmlns:D="DAV:"><D:prop><D:resourcetype/><D:getetag/><D:getlastmodified/><D:getcontentlength/></D:prop></D:propfind>)";
        auto reply = request("PROPFIND", path, true, query, {}, selfOnly);
        if (create && reply.code == 404) {
            Names here;
            for (auto &name : path) {
                here.push_back(name);
                if (here != path && request("PROPFIND", here, true, query).code == 207)
                    continue;
                auto made = request("MKCOL", here, true);
                if (made.code != 405)
                    made.expect("MKCOL", 201);
            }
            reply = request("PROPFIND", path, true, query);
        }
        reply.expect("PROPFIND", 207);
        check(reply.body.find("<!DOCTYPE") == string::npos, "服务器返回了无效目录");
        Doc doc(xmlReadMemory(reply.body.data(), int(reply.body.size()), nullptr, "UTF-8",
                              XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING),
                &xmlFreeDoc);
        auto root = doc ? xmlDocGetRootElement(doc.get()) : nullptr;
        check(root && !doc->intSubset && !doc->extSubset &&
                  xmlStrEqual(root->name, BAD_CAST "multistatus"),
              "无法读取 WebDAV 目录");
        Entries result;
        bool self = false;
        for (auto p = root->children; p; p = p->next) {
            if (!xmlStrEqual(p->name, BAD_CAST "response"))
                continue;
            auto href = RelativePath(path, value(child(p, "href")));
            if (!href || href->size() > 1)
                continue;
            if (!href->empty() && !safeName(href->front()))
                continue;
            Entry file{false, {}, {}};
            string size;
            bool readable = false;
            for (auto group = p->children; group; group = group->next) {
                if (!xmlStrEqual(group->name, BAD_CAST "propstat"))
                    continue;
                std::istringstream status(value(child(group, "status")));
                string protocol, code;
                auto prop = child(group, "prop");
                if (!prop || !(status >> protocol >> code) || code != "200")
                    continue;
                readable = true;
                if (child(child(prop, "resourcetype"), "collection"))
                    file.folder = true;
                if (auto tag = child(prop, "getetag"))
                    file.tag = value(tag);
                if (auto date = child(prop, "getlastmodified"))
                    file.date = value(date);
                if (auto length = child(prop, "getcontentlength"))
                    size = value(length);
            }
            check(readable, "无法读取 WebDAV 资源属性，请检查访问权限");
            if (href->empty()) {
                self = file.folder;
                continue;
            }
            auto name = href->front();
            if (!file.date.empty() && file.date.find_first_of("\r\n") == string::npos)
                file.modified = std::max<int64_t>(0, curl_getdate(file.date.c_str(), nullptr));
            int64_t bytes = 0;
            if (!size.empty() && std::from_chars(size.data(), size.data() + size.size(), bytes).ec == std::errc{} && bytes >= 0)
                file.size = bytes;
            check(result.size() < 4096 &&
                      result.emplace(name, file).second,
                  "远端目录过大或含重复文件");
        }
        check(self, "服务端返回的目录和设置不一致，请检查远端路径");
        return result;
    }
};

bool snapshot(const string &name) {
    return safeName(name) && SnapshotName(std::wstring(name.begin(), name.end()));
}
void validate(const string &data, const string &name) {
    constexpr std::string_view name_key = "#@/db_name\t";
    constexpr std::string_view suffix = ".userdb.tsv";
    const auto expected = std::string_view(name).substr(0, name.size() - suffix.size());
    const auto error = "快照格式或词典名不匹配，请检查 " + name;
    check(SnapshotHeader(data) && data.find('\0') == string::npos, error);

    // EVO treats separator lines as comments and can export without one.
    bool named = false;
    std::string_view remaining(data);
    while (!remaining.empty()) {
        const auto newline = remaining.find('\n');
        if (newline == remaining.npos)
            break;
        auto line = remaining.substr(0, newline);
        remaining.remove_prefix(newline + 1);
        if (!line.empty() && line.back() == '\r')
            line.remove_suffix(1);
        if (!line.empty() && line.front() != '#')
            break;
        if (line.substr(0, name_key.size()) == name_key) {
            check(!named && line.substr(name_key.size()) == expected, error);
            named = true;
        }
    }
    check(named, error);
}

string sync(Client &client, const fs::path &user, const fs::path &state) {
    const auto install = YAML::Load(read(user / "installation.yaml"));
    fs::path root = install["sync_dir"].as<string>((user / "sync").string());
    const auto id = install["installation_id"].as<string>();
    check(root.is_absolute() && safeName(id), "请检查本地同步目录和同步 ID");
    directory(root);
    directory(root / id);
    auto folder = client.config.segments;
    const auto cache = state / "versions.yaml";
    const auto identity =
        digest(client.config.key() + "/" + client.config.folder + "\n" + root.string() + "\n" + id);
    YAML::Node versions(YAML::NodeType::Map);
    if (regular(cache)) {
        const auto saved = YAML::Load(read(cache, 16 << 20));
        if (saved["key"].as<string>("") == identity)
            versions = YAML::Clone(saved["versions"]);
    }
    auto devices = client.list(folder, true);
    int downloads = 0, uploads = 0, conflicts = 0, failed = 0;
    string failure;
    std::map<string, std::set<string>> names;
    std::map<string, Entry> listed;
    std::map<string, string> spelling;
    auto unique = [&](const string &key) {
        auto folded = key;
        for (auto &c : folded)
            if (c >= 'A' && c <= 'Z') c += 32;
        check(spelling.emplace(folded, key).first->second == key, "同步路径仅大小写不同 " + key);
    };
    auto add = [&](const string &device, const string &name) {
        unique(device + "/" + name);
        names[device].insert(name);
        check(spelling.size() <= 4352, "快照文件过多");
    };
    unique(id);
    for (const auto &dir : fs::directory_iterator(root)) {
        auto device = dir.path().filename().string();
        if (!safeName(device) || !fs::is_directory(dir.symlink_status())) continue;
        unique(device);
        for (const auto &item : fs::directory_iterator(dir.path())) {
            const auto name = item.path().filename().string();
            if (snapshot(name) && regular(item.path())) add(device, name);
        }
    }
    size_t deviceCount = 0;
    for (const auto &[device, entry] : devices) {
        if (!entry.folder) continue;
        check(++deviceCount <= 256, "设备过多");
        unique(device);
        auto path = folder;
        path.push_back(device);
        for (const auto &[name, file] : client.list(path)) {
            if (file.folder || !snapshot(name)) continue;
            add(device, name);
            listed.emplace(device + "/" + name, file);
        }
    }
    check(names.size() <= 256, "设备过多");
    auto wide = [](const string &s) { return std::wstring(s.begin(), s.end()); };
    auto remember = [&](const string &key, const Entry &file, const string &hash) {
        versions[key]["tag"] = file.tag;
        versions[key]["hash"] = hash;
        versions[key]["modified"] = file.modified;
        versions[key]["size"] = file.size;
        YAML::Node saved;
        saved["key"] = identity;
        saved["versions"] = versions;
        write(cache, YAML::Dump(saved));
    };
    for (const auto &[device, files] : names) {
        auto path = folder;
        path.push_back(device);
        directory(root / device);
        bool created = devices.count(device) != 0;
        for (const auto &name : files) {
            const auto key = device + "/" + name;
            try {
                const auto dest = root / device / name;
                const bool present = regular(dest), exists = listed.count(key) != 0;
                auto request = path;
                request.push_back(name);
                auto file = exists ? listed.at(key) : Entry{};
                struct stat st{};
                string data;
                if (present) {
                    check(lstat(dest.c_str(), &st) == 0 && S_ISREG(st.st_mode), "本地快照已变化");
                    data = read(dest, maxSnapshot);
                    validate(data, name);
                }
                const LocalVersion local{present ? digest(data) : "", st.st_mtime};
                const RemoteVersion remote{wide(file.tag), wide(file.date), file.size, file.modified};
                auto old = versions[key];
                const auto tag = old["tag"].as<string>("");
                const auto hash = old["hash"].as<string>("");
                // A strong unchanged ETag can fill metadata absent from older caches and PUT responses.
                const bool same = strong(tag) && tag == file.tag;
                const SyncRecord record{hash, {wide(tag), {},
                    same && old["size"].as<int64_t>(-1) < 0 ? file.size : old["size"].as<int64_t>(-1),
                    same && !old["modified"].as<int64_t>(0) ? file.modified : old["modified"].as<int64_t>(0)}};
                const bool reliable = strong(file.tag) || file.modified > 0;
                auto plan = ChooseTransfer(present ? &local : nullptr, exists ? &remote : nullptr,
                                           !hash.empty() && reliable ? &record : nullptr);
                if (plan.transfer == Transfer::None) continue;
                auto condition = [](const Entry &entry) -> string {
                    if (strong(entry.tag)) return "If-Match: " + entry.tag;
                    if (entry.modified > 0) return "If-Unmodified-Since: " + entry.date;
                    return {};
                };
                auto fetch = [&](const Entry &entry) {
                    auto response = client.request("GET", request, false, {}, condition(entry));
                    response.expect("GET", 200);
                    check(!entry.folder &&
                          (entry.tag.empty() || response.tag.empty() || entry.tag == response.tag) &&
                          (entry.modified <= 0 || response.modified <= 0 || entry.modified == response.modified) &&
                          (entry.size < 0 || entry.size == static_cast<int64_t>(response.body.size())),
                          "下载时远端快照版本或长度已变化，请重试 " + key);
                    validate(response.body, name);
                    return response;
                };
                if (exists && (plan.transfer == Transfer::Download || plan.conflict)) {
                    auto response = fetch(file);
                    const auto other = digest(response.body);
                    if (other == local.digest) {
                        remember(key, file, other);
                        continue;
                    }
                    if (plan.conflict) {
                        ++conflicts;
                        check(file.modified > 0 || other == hash, "缺少远端修改时间，已保留两端快照 " + key);
                    }
                    if (plan.transfer == Transfer::Download) {
                        check(device != id, "远端已占用此同步 ID，请为每台设备设置不同的 ID");
                        check(present == regular(dest) && (!present || digest(read(dest, maxSnapshot)) == local.digest),
                              "本地快照已变化，请重试");
                        write(dest, response.body);
                        if (file.modified > 0) {
                            const auto t = static_cast<time_t>(file.modified);
                            struct utimbuf times{t, t};
                            utime(dest.c_str(), &times);
                        }
                        ++downloads;
                        remember(key, file, other);
                        continue;
                    }
                }
                if (!created) {
                    client.request("MKCOL", path, true).expect("MKCOL", 201);
                    created = true;
                }
                const auto guard = exists ? condition(file) : "If-None-Match: *";
                check(!guard.empty(), "服务器缺少安全覆盖条件 " + key);
                check(present && digest(read(dest, maxSnapshot)) == local.digest, "本地快照已变化，请重试");
                auto sent = client.request("PUT", request, false, data, guard);
                check(sent.code == 200 || sent.code == 201 || sent.code == 204,
                      "PUT 返回 HTTP " + std::to_string(sent.code));
                Entry uploaded{false, sent.tag, {}, 0, static_cast<int64_t>(data.size())};
                if (!strong(sent.tag)) {
                    // A concurrent writer may have replaced the file between PUT and PROPFIND.
                    uploaded = client.list(path).at(name);
                    check(fetch(uploaded).body == data, "上传后远端快照已变化，请重试 " + key);
                }
                ++uploads;
                remember(key, uploaded, local.digest);
            } catch (const std::exception &error) {
                if (!failed++) failure = error.what();
            }
        }
    }
    if (failed && !downloads && !uploads) throw std::runtime_error(failure);
    return "{\"downloaded\":" + std::to_string(downloads) + ",\"uploaded\":" + std::to_string(uploads) +
           ",\"conflicts\":" + std::to_string(conflicts) + ",\"failed\":" + std::to_string(failed) +
           ",\"detail\":" + quote(failure) + "}";
}
} // namespace
} // namespace wanxiang

extern "C" char *WXWebDAV(const char *user, const char *operation, const char *request) {
    using namespace wanxiang;
    return result([&]() -> string {
        const fs::path state = fs::path(user) / ".webdav", file = state / "settings.json";
        const string op = operation;
        if (op == "load" && !fs::exists(fs::symlink_status(state)))
            return "{}";
        directory(state);
        const bool exists = regular(file);
        if (op == "load")
            return exists ? Settings(YAML::Load(read(file, 16384))).json() : "{}";
        Lock lock(state / "lock");
        const auto params = YAML::Load(request);
        if (op == "disable") {
            if (exists) {
                auto stored = Settings(YAML::Load(read(file, 16384)));
                stored.enabled = false;
                stored.schedule = {};
                write(file, stored.json());
            }
            return "{}";
        }
        const bool syncing = op == "sync";
        Settings config(syncing ? YAML::Load(read(file, 16384)) : params);
        check(!syncing || config.enabled, "未启用 WebDAV");
        string secret = params["password"].as<string>("");
        check(secret.find('\0') == string::npos && secret.size() < 4096, "密码格式无效");
        if (secret.empty()) {
            check(exists && Settings(YAML::Load(read(file, 16384))).key() == config.key(),
                  "账号或服务器已变化，请重新填写密码");
            secret = credential(config.key(), nullptr);
        } else if (op == "save")
            credential(config.key(), &secret);
        if (op == "save") {
            write(file, config.json());
            return "{}";
        }
        Client client(config, secret);
        if (op == "test") {
            client.list(config.segments, false, true);
            return "{}";
        }
        check(syncing, "未知 WebDAV 操作");
        return sync(client, user, state);
    });
}
