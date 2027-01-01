// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <fcitx-config/iniparser.h>
#include "files.h"
#include "ime_config.h"
#include <chrono>
#include <cmath>
#include <map>

namespace fcitx::rime {
using DesktopValues = std::map<std::string, std::string>;

inline DesktopValues desktopValues(const RimeEngineConfig &cfg) {
    return {{"style/color_scheme", desktopThemeIds[int(*cfg.panelTheme)]},
            {"style/font_face", *cfg.panelFont},
            {"style/font_point", std::to_string(*cfg.panelFontSize * .75)},
            {"style/layout_type", *cfg.panelVertical ? "vertical" : "horizontal"},
            {"style/auxiliary_alignment", *cfg.auxiliaryAlignment == AuxiliaryAlignment::End ? "end" : "follow"},
            {"style/panel_shortcuts", *cfg.panelShortcuts ? "true" : "false"},
            {"style/inline_preedit", *cfg.preeditMode == PreeditMode::No ? "false" : "true"},
            {"preedit_mode", *cfg.preeditMode == PreeditMode::CommitPreview ? "preview" : "composition"}};
}

inline constexpr std::pair<const char *, const char *> desktopKeys[] = {
    {"panel_theme", "style/color_scheme"}, {"panel_font", "style/font_face"},
    {"panel_font_size", "style/font_point"}, {"panel_vertical", "style/layout_type"},
    {"auxiliary_alignment", "style/auxiliary_alignment"}, {"panel_shortcuts", "style/panel_shortcuts"},
    {"PreeditMode", "style/inline_preedit"}, {"PreeditMode", "preedit_mode"}
};

inline void saveDesktop(const DesktopValues &before, const DesktopValues &after,
                        rime_api_t *api = nullptr) {
    if (before == after) return;
    const auto dir = wanxiangUserDataDir();
    wanxiang::Lock lock(dir / ".wanxiang-ime.lock");
    const auto file = dir / "wanxiang_ime.custom.yaml";
    const bool exists = wanxiang::regular(file);
    const auto old = exists ? wanxiang::read(file) : std::string();
    auto doc = YAML::Load(old);
    if (!doc.IsNull() && !doc.IsMap()) throw std::runtime_error("Invalid desktop configuration");
    auto patch = doc["patch"];
    if (patch.IsDefined() && !patch.IsNull() && !patch.IsMap())
        throw std::runtime_error("Invalid desktop patch");
    for (const auto &[key, value] : after) {
        if (auto it = before.find(key); it != before.end() && it->second == value) continue;
        doc["patch"]["platform/linux/" + key] = value;
    }
    if (exists != wanxiang::regular(file) || (exists && old != wanxiang::read(file)))
        throw std::runtime_error("Desktop settings changed externally");
    const auto compiled = dir / "build/wanxiang_ime.yaml";
    const bool built = api && wanxiang::regular(compiled);
    const auto prior = built ? wanxiang::read(compiled) : std::string();
    const auto next = YAML::Dump(doc) + "\n";
    wanxiang::write(file, next);
    if (!api) return; // first-run migration precedes engine initialization
    try {
        // EVO may skip the second deployment when two edits share a timestamp.
        for (int attempt = 0; attempt < 3; ++attempt) {
            if (wanxiang::read(file) != next) throw std::runtime_error("Concurrent desktop edit");
            if (attempt) std::filesystem::last_write_time(file,
                std::filesystem::last_write_time(file) + std::chrono::seconds(2));
            if (!api->deploy_config_file("wanxiang_ime.yaml", "config_version")) break;
            auto output = YAML::Load(wanxiang::read(compiled));
            auto os = output["platform"]["linux"];
            bool ok = true;
            for (const auto &[key, value] : after) {
                if (auto it = before.find(key); it != before.end() && it->second == value) continue;
                const auto actual = key.starts_with("style/") ? os["style"][key.substr(6)] : os[key];
                if (!actual.IsScalar() || actual.Scalar() != value) ok = false;
            }
            if (ok) return;
        }
        throw std::runtime_error("Cannot verify deployed desktop settings");
    } catch (...) {
        if (wanxiang::regular(file) && wanxiang::read(file) == next) {
            if (exists) wanxiang::write(file, old);
            else std::filesystem::remove(file);
            if (built) wanxiang::write(compiled, prior);
            else if (wanxiang::regular(compiled)) std::filesystem::remove(compiled);
        }
        throw;
    }
}

inline void importLegacyDesktop(const RimeEngineConfig &cfg) {
    const auto dir = wanxiangUserDataDir();
    if (wanxiang::regular(dir / "wanxiang_ime.custom.yaml")) return;
    RawConfig old;
    readAsIni(old, kAddonConfigPath);
    const auto values = desktopValues(cfg);
    DesktopValues edits;
    for (const auto &[field, key] : desktopKeys)
        if (old.get(field)) edits[key] = values.at(key);
    saveDesktop({}, edits);
}

inline void readDesktop(rime_api_t *api, RimeConfig *config, RimeEngineConfig &cfg) {
    const auto get = [&](const std::string &path) {
        return api->config_get_cstring(config, path.c_str());
    };
    const auto selected = get("style/color_scheme");
    const std::string id = selected ? selected : "";
    for (size_t i = 0; i < std::size(desktopThemeIds); ++i)
        if (id == desktopThemeIds[i]) cfg.panelTheme.setValue(static_cast<PanelTheme>(i));
    const auto style = [&](const std::string &key) {
        const auto preset = "preset_color_schemes/" + id + "/style/" + key;
        return get(preset) ? preset : "style/" + key;
    };
    double points = 0;
    if (api->config_get_double(config, style("font_point").c_str(), &points) && std::isfinite(points))
        cfg.panelFontSize.setValue(int(std::round(std::clamp(points * 4 / 3, 14., 28.))));
    if (auto family = get(style("font_face"))) {
        std::string name(family);
        // DirectWrite code ranges aren't valid Pango family names.
        if (name.find(':') == std::string::npos) cfg.panelFont.setValue(name);
    }
    if (auto layout = get(style("layout_type")))
        cfg.panelVertical.setValue(std::string_view(layout).starts_with("vertical"));
    if (auto align = get(style("auxiliary_alignment")))
        cfg.auxiliaryAlignment.setValue(std::string_view(align) == "end" ?
                                       AuxiliaryAlignment::End : AuxiliaryAlignment::Follow);
    Bool value{};
    if (api->config_get_bool(config, style("panel_shortcuts").c_str(), &value))
        cfg.panelShortcuts.setValue(value != 0);
    if (api->config_get_bool(config, style("inline_preedit").c_str(), &value)) {
        auto mode = get("preedit_mode");
        cfg.preeditMode.setValue(!value ? PreeditMode::No :
            mode && std::string_view(mode) == "preview" ? PreeditMode::CommitPreview : PreeditMode::ComposingText);
    }
}
} // namespace fcitx::rime
