// SPDX-License-Identifier: GPL-3.0-or-later
#include <WanxiangColorValue.h>
#include <WanxiangThemeDocument.h>
#include "files.h"
#include <rime_api_stdbool.h>
#include <rime_api.h>
#include "ime_config.h"
#include "ime_migration.h"

extern "C" bool WXOpenDesktopConfig(RimeConfig *config) {
    return wanxiang::ime::openView(rime_get_api_stdbool(), config, "macos");
}
extern "C" bool WXMigrateDesktopConfig(const char *path) {
    return path && wanxiang::ime::migrate(path, "macos");
}

extern "C" char *WXThemeColors(const char *yaml) {
    using namespace wanxiang;
    using namespace weasel;
    return result([&] {
        const auto draft = theme::Import(yaml);
        const auto &node = draft.theme;
        const auto format = node["color_format"].as<string>("abgr");
        ColorFormat order = COLOR_ABGR;
        if (format == "argb" || format == "rgb") order = COLOR_ARGB;
        else if (format == "rgba") order = COLOR_RGBA;
        else check(format == "abgr" || format == "bgr", "不支持这种颜色格式");
        string json = "{\"name\":" + quote(node["name"].as<string>("")) + ",\"colors\":{";
        bool first = true;
        for (const auto &field : node) {
            auto key = field.first.as<string>();
            if (key.size() < 7 || key.substr(key.size() - 6) != "_color") continue;
            unsigned value = 0;
            check(field.second.IsScalar() && ParseColorValue(field.second.Scalar(), order, &value),
                  "无效的颜色值 " + key);
            if (key == "hilited_candidate_label_color") key = "hilited_label_color";
            if (!first) json += ",";
            json += quote(key) + ":" + quote(theme::ColorHex(value));
            first = false;
        }
        return json + "}}";
    });
}
