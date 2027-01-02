// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "../../../shared/desktop/ime_migration.h"
#include <cassert>
#include <iterator>

inline void TestLegacyMigration(const std::filesystem::path& root) {
  namespace fs = std::filesystem;
  auto read = [](const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
  };
  for (std::string os : {"windows", "macos"}) {
    const auto dir = root / os;
    fs::create_directories(dir);
    const auto legacy = dir / (os == "windows" ? "weasel.custom.yaml" : "squirrel.custom.yaml");
    const auto stamp = wanxiang::ime::migrationStamp(dir, os);
    const auto target = dir / "wanxiang_ime.custom.yaml";
    const auto scheme = dir / "wanxiang.custom.yaml";
    auto run = [&] { return wanxiang::ime::migrate(dir, os); };
    assert(run() && !fs::exists(stamp));
    for (auto empty : {"", "# comment", "patch:", "patch: {}"}) {
      std::ofstream(legacy) << empty;
      assert(run() && !fs::exists(target) && fs::remove(stamp));
    }
    std::ofstream(legacy) << "patch: [bad";
    assert(!run() && !fs::exists(target) && !fs::exists(stamp));
    const auto stale = dir / ".wanxiang-ime-migration";
    fs::create_directory(stale);
    std::ofstream(stale / target.filename()) << "incomplete";
    std::ofstream(scheme) << "untouched";
    std::ofstream(legacy) << R"(patch:
  style/font_point: 17
  style/layout/corner_radius: 0
  style/vertical_width_percent: 125
  app_options/example/ascii_mode: false
  preset_color_schemes/mine: {name: custom}
  future_key: hello
)";
    const auto before = read(legacy);
    assert(run() && read(legacy) == before && read(scheme) == "untouched");
    const auto patch = YAML::Load(read(target))["patch"];
    const auto prefix = "platform/" + os + "/";
    assert(!patch["app_options/" + os + "/example/ascii_mode"].as<bool>());
    assert(patch[prefix + "style/layout/corner_radius"].as<int>() == 0);
    assert(patch[prefix + "style/font_point"].as<int>() == 17);
    assert(patch[prefix + (os == "macos" ? "personal_style/" : "style/") +
                 "vertical_width_percent"].as<int>() == 125);
    assert(patch[prefix + "future_key"].as<std::string>() == "hello");
    assert(patch["preset_color_schemes/mine"]["name"].as<std::string>() == "custom");
    assert(fs::remove(target) && run() && !fs::exists(target));
    assert(fs::remove(stamp));
    std::ofstream(target) << "# existing";
    assert(run() && read(target) == "# existing" && fs::exists(stamp));
  }
}
