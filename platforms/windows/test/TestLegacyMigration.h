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
  auto windows = wanxiang::ime::migratePatch(YAML::Load(R"(patch:
  style/horizontal: true
  style/layout/type: vertical
  style/fullscreen: true
  style/layout/border: 0
  style/layout/border_width: 1
  style/layout/hilite_padding: 4
  style/layout/hilite_padding_y: 7
  preset_color_schemes/local:
    style:
      vertical_text: true
      layout: {hilited_corner_radius: 2}
)"), "windows")["patch"];
  assert(windows["platform/windows/style/layout_type"].Scalar() == "vertical");
  assert(!windows["platform/windows/style/horizontal"] && !windows["platform/windows/style/fullscreen"]);
  assert(windows["platform/windows/style/layout/border_width"].as<int>() == 0);
  assert(windows["platform/windows/style/layout/hilite_padding_x"].as<int>() == 4);
  assert(windows["platform/windows/style/layout/hilite_padding_y"].as<int>() == 7);
  auto local = windows["preset_color_schemes/local"]["style"];
  assert(local["layout_type"].Scalar() == "vertical_text" && !local["vertical_text"]);
  assert(local["layout"]["round_corner"].as<int>() == 2);
  // The old Windows reader applied layout/type after the boolean switches.
  auto mixed = wanxiang::ime::migratePatch(YAML::Load(R"(patch:
  style:
    vertical_text: true
    fullscreen: false
    layout: {type: horizontal, hilited_corner_radius: 0, round_corner: 6}
  preset_color_schemes/a/style/layout/type: horizontal
  preset_color_schemes/a/style/text_orientation: vertical
  preset_color_schemes/a/style/fullscreen: true
  preset_color_schemes/b/style/layout/type: invalid
  preset_color_schemes/b/style/horizontal: false
  preset_color_schemes/b/style/fullscreen: true
  preset_color_schemes/c/style/layout/+: {type: horizontal+fullscreen, border_width: 0}
)"), "windows")["patch"];
  assert(mixed["platform/windows/style/layout_type"].Scalar() == "horizontal");
  assert(mixed["platform/windows/style/layout/round_corner"].as<int>() == 0);
  assert(mixed["preset_color_schemes/a/style/layout_type"].Scalar() == "vertical_text+fullscreen");
  assert(mixed["preset_color_schemes/b/style/layout_type"].Scalar() == "vertical+fullscreen");
  assert(mixed["preset_color_schemes/c/style/layout_type"].Scalar() == "horizontal+fullscreen");
  assert(mixed["preset_color_schemes/c/style/layout/border_width"].as<int>() == 0);
  assert(mixed["platform/windows/style/layout/corner_radius"].as<int>() == 6);
  assert(mixed.size() == 7);
  auto mac = wanxiang::ime::migratePatch(YAML::Load(R"(patch:
  personal_style:
    candidate_list_layout: stacked
    text_orientation: vertical
    fullscreen: true
    border_width: -2
  preset_color_schemes/local: {candidate_list_layout: linear, corner_radius: 3, name: Test}
  preset_color_schemes/other/candidate_list_layout: stacked
)"), "macos")["patch"];
  assert(mac["platform/macos/personal_style/layout_type"].Scalar() == "vertical_text+fullscreen");
  assert(mac["platform/macos/personal_style/layout/margin_x"].as<int>() == -2);
  assert(mac["preset_color_schemes/local"]["style"]["layout_type"].Scalar() == "horizontal");
  assert(mac["preset_color_schemes/local"]["style"]["layout"]["corner_radius"].as<int>() == 3);
  assert(mac["preset_color_schemes/other/style/layout_type"].Scalar() == "vertical");
  auto presets = wanxiang::ime::migratePatch(YAML::Load(R"(patch:
  style/candidate_list_layout: stacked
  style/vertical_width_percent: 120
  personal_style/fullscreen: true
  personal_style/vertical_width_percent: 140
  preset_color_schemes/+:
    custom:
      name: Test
      back_color: 0x010203
      custom_font_tag: keep
      candidate_list_layout: stacked
      fullscreen: true
      align_type: bottom
      vertical_text_left_to_right: true
      vertical_text_with_wrap: false
      vertical_auto_reverse: false
      preedit_type: preview
      candidate_abbreviate_length: 9
      border_height: -2
      font_point: 12
      style: {font_point: 16}
  preset_color_schemes/other/+: {comment_font_face: Foo, label_color: 0}
  preset_color_schemes/other/style/preedit_font_point: 15
  preset_color_schemes/other/label_font_italic: false
)"), "macos")["patch"];
  assert(presets["platform/macos/personal_style/layout_type"].Scalar() == "vertical+fullscreen");
  assert(presets["platform/macos/personal_style/vertical_width_percent"].as<int>() == 140);
  auto theme = presets["preset_color_schemes/+"]["custom"];
  assert(theme.size() == 4 && theme["name"].Scalar() == "Test");
  assert(theme["back_color"].Scalar() == "0x010203" && theme["custom_font_tag"].Scalar() == "keep");
  auto style = theme["style"];
  assert(style["layout_type"].Scalar() == "vertical+fullscreen");
  assert(style["layout"]["align_type"].Scalar() == "bottom");
  assert(style["layout"]["margin_y"].as<int>() == -2);
  assert(style["vertical_text_left_to_right"].as<bool>() && !style["vertical_text_with_wrap"].as<bool>());
  assert(!style["vertical_auto_reverse"].as<bool>() && style["preedit_type"].Scalar() == "preview");
  assert(style["candidate_abbreviate_length"].as<int>() == 9 && style["font_point"].as<int>() == 16);
  auto other = presets["preset_color_schemes/other/+"];
  assert(other["style"]["comment_font_face"].Scalar() == "Foo" && other["label_color"].as<int>() == 0);
  assert(presets["preset_color_schemes/other/style/preedit_font_point"].as<int>() == 15);
  assert(!presets["preset_color_schemes/other/style/label_font_italic"].as<bool>());
  assert(!presets["preset_color_schemes/other/style/style/preedit_font_point"]);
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
