// SPDX-License-Identifier: GPL-3.0-only
#include "desktop.h"
#include "files.h"
#include "WanxiangWebDavSchedule.h"

extern "C" int64_t WXNextSync(const char *user, int64_t after) {
    using namespace weasel::webdav;
    using namespace wanxiang;
    try {
        const auto base = fs::path(user) / ".webdav";
        if (!fs::is_directory(fs::symlink_status(base)) || !regular(base / "settings.json"))
            return 0;
        const auto settings = YAML::Load(read(base / "settings.json", 16384));
        if (!settings["enabled"].as<bool>())
            return 0;
        Schedule schedule{static_cast<ScheduleMode>(settings["mode"].as<unsigned>()),
                          settings["minutes"].as<unsigned>()};
        return NextScheduledSync(schedule, after);
    } catch (...) {
        return 0;
    }
}

// Settings are atomically replaced on save. Bind the completion record to
// that generation, without storing any URL, account or credential.
namespace {
using namespace wanxiang;
struct ScheduleState {
    fs::path root;
    string generation;
    int64_t saved = 0, last = 0;
    explicit ScheduleState(const char *user) : root(fs::path(user) / ".webdav") {
        const auto file = root / "settings.json";
        struct stat st{};
        check(fs::is_directory(fs::symlink_status(root)) && regular(file) &&
              lstat(file.c_str(), &st) == 0 && S_ISREG(st.st_mode), "无定时配置");
        saved = st.st_mtime;
        generation = std::to_string(st.st_ino) + "-" + std::to_string(saved);
        const auto record = root / "schedule.yaml";
        if (!regular(record)) return;
        try {
            const auto node = YAML::Load(read(record, 1024));
            if (node["generation"].as<string>("") == generation) {
                const auto stamp = node["finished"].as<int64_t>(0);
                if (stamp > 0) last = node["success"].as<bool>(false) ? stamp : -stamp;
            }
        } catch (...) { /* An interrupted or damaged record is not a new baseline. */ }
    }
    int64_t deadline(const char *user, int64_t now) const {
        const auto completed = last < 0 ? -last : last;
        return WXNextSync(user, std::max(saved > now ? now : saved,
                                        completed > now ? int64_t(0) : completed));
    }
};
}

extern "C" int64_t WXSyncDeadline(const char *user, int64_t now) {
    try { return ScheduleState(user).deadline(user, now); } catch (...) { return 0; }
}

extern "C" int64_t WXLastScheduledSync(const char *user) {
    try { return ScheduleState(user).last; } catch (...) { return 0; }
}

extern "C" bool WXFinishScheduledSync(const char *user, int64_t due, int64_t finished, bool success) {
    if (due <= 0 || finished < due) return false;
    try {
        using namespace wanxiang;
        const auto root = fs::path(user) / ".webdav";
        if (!fs::is_directory(fs::symlink_status(root))) return false;
        Lock lock(root / "lock");
        ScheduleState state(user);
        if (state.deadline(user, finished) != due) return false;
        YAML::Node node;
        node["generation"] = state.generation;
        node["finished"] = finished;
        node["success"] = success;
        write(root / "schedule.yaml", YAML::Dump(node));
        return true;
    } catch (...) { return false; }
}
