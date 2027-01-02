// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#if defined(_WIN32) && !defined(YAML_CPP_STATIC_DEFINE)
#define YAML_CPP_STATIC_DEFINE
#endif
#include <yaml-cpp/yaml.h>
#include <filesystem>
#include <fstream>
#include <random>
#include <stdexcept>
#include <string>
#if defined(_WIN32)
#include <windows.h>
#endif

namespace wanxiang::ime {
namespace legacy {
// Normalize a group of style edits together. Old layout switches can arrive
// in any order, either in a nested map or as individual Rime patch paths.
inline YAML::Node style(const YAML::Node& input, bool mac) {
  YAML::Node out(YAML::NodeType::Map);
  YAML::Node fields(YAML::NodeType::Map);
  for (auto item : input) {
    auto key = item.first.as<std::string>();
    if (key == "layout" && item.second.IsMap()) {
      for (auto field : item.second)
        fields["layout/" + field.first.as<std::string>()] = field.second;
    } else fields[key] = item.second;
  }
  auto take = [&](const char* key) {
    auto value = fields[key];
    fields.remove(key);
    return value;
  };
  auto horizontal = take("horizontal");
  auto list = take("candidate_list_layout");
  auto type = take("layout/type");
  auto vertical = take("vertical_text");
  auto orientation = take("text_orientation");
  auto full = take("fullscreen");
  if (horizontal || list || type || vertical || orientation || full) {
    auto mode = fields["layout_type"].as<std::string>("horizontal");
    if (horizontal) mode = horizontal.as<bool>() ? "horizontal" : "vertical";
    if (list) mode = list.as<std::string>() == "linear" ? "horizontal" : "vertical";
    if (type) mode = type.as<std::string>();
    if (vertical.as<bool>(false) || orientation.as<std::string>("") == "vertical")
      mode = "vertical_text";
    if (full.as<bool>(false) && mode.find("+fullscreen") == std::string::npos)
      mode += "+fullscreen";
    fields["layout_type"] = mode;
  }
  auto rename = [&](const char* from, const char* to) {
    auto value = take(from);
    if (value && !fields[to]) fields[to] = value;
  };
  rename("layout/border", "layout/border_width");
  rename("layout/hilited_corner_radius", "layout/round_corner");
  if (auto padding = take("layout/hilite_padding")) {
    for (auto key : {"layout/hilite_padding_x", "layout/hilite_padding_y"})
      if (!fields[key]) fields[key] = padding;
  }
  if (mac) {
    rename("border_width", "layout/margin_x");
    rename("border_height", "layout/margin_y");
    rename("corner_radius", "layout/corner_radius");
    rename("hilited_corner_radius", "layout/round_corner");
    rename("align_type", "layout/align_type");
    if (auto hover = take("hover_highlight"); hover && !fields["hover_type"])
      fields["hover_type"] = hover.as<bool>() ? "semi_hilite" : "none";
  }
  for (auto field : fields) out[field.first.Scalar()] = field.second;
  return out;
}

inline bool flatStyle(const std::string& key) {
  for (auto name : {"candidate_list_layout", "candidate_format", "text_orientation",
                    "inline_preedit", "inline_candidate", "border_width", "border_height",
                    "corner_radius", "hilited_corner_radius", "line_spacing", "spacing",
                    "base_offset", "shadow_size", "alpha", "translucency", "mutual_exclusive",
                    "surrounding_extra_expansion", "show_paging", "memorize_size"})
    if (key == name) return true;
  return key.find("font_") != std::string::npos;
}

inline YAML::Node normalizedStyle(const YAML::Node& edits, bool mac) {
  YAML::Node normalized(YAML::NodeType::Map);
  for (auto field : style(edits, mac)) {
    auto key = field.first.Scalar();
    if (key.rfind("layout/", 0) == 0) normalized["layout"][key.substr(7)] = field.second;
    else normalized[key] = field.second;
  }
  return normalized;
}

inline void theme(YAML::Node node, bool mac) {
  if (!node.IsMap()) return;
  YAML::Node edits(YAML::NodeType::Map);
  for (auto field : node)
    if (mac && flatStyle(field.first.Scalar())) edits[field.first.Scalar()] = field.second;
  for (auto field : edits) node.remove(field.first.Scalar());
  if (node["style"].IsMap())
    for (auto field : node["style"]) edits[field.first.Scalar()] = field.second;
  if (!edits.size()) return;
  node["style"] = normalizedStyle(edits, mac);
}
}  // namespace legacy

inline YAML::Node migratePatch(YAML::Node root, const std::string& os) {
  if (!root.IsMap() || !root["patch"].IsMap())
    throw std::runtime_error("Invalid desktop customization");
  const bool mac = os == "macos";
  YAML::Node patch(YAML::NodeType::Map);
  YAML::Node groups(YAML::NodeType::Map);
  for (auto entry : root["patch"]) {
    auto key = entry.first.as<std::string>();
    auto value = entry.second;
    auto group = key.substr(0, key.find('/'));
    if (group == "preset_color_schemes") {
      if ((key == group || key == group + "/+") && value.IsMap()) {
        for (auto item : value) legacy::theme(item.second, mac);
      } else {
        const auto pos = key.find('/', group.size() + 1);
        if (pos == std::string::npos) legacy::theme(value, mac);
        else if (mac && legacy::flatStyle(key.substr(pos + 1))) key.insert(pos + 1, "style/");
        group = key.substr(0, pos) + "/style";
      }
    }
    if (group == "style" || group == "personal_style" ||
        group.rfind("preset_color_schemes/", 0) == 0) {
      if ((key == group || key == group + "/+") && value.IsMap()) {
        for (auto field : value) groups[group][field.first.Scalar()] = field.second;
        continue;
      }
      if (key.rfind(group + "/", 0) == 0) {
        groups[group][key.substr(group.size() + 1)] = value;
        continue;
      }
    }
    if (group == "app_options") key.insert(group.size(), "/" + os);
    else if (key.rfind("preset_color_schemes", 0) != 0 && group != "platform" &&
             group != "wanxiang_font_override" && group != "wanxiang_behavior_override")
      key = "platform/" + os + "/" + key;
    if (patch[key].IsDefined()) throw std::runtime_error("Duplicate customization");
    patch[key] = value;
  }
  for (auto item : groups) {
    auto prefix = item.first.Scalar() + "/";
    if (prefix.rfind("preset_color_schemes/", 0) != 0) prefix = "platform/" + os + "/" + prefix;
    for (auto field : legacy::style(item.second, mac)) {
      auto key = prefix + field.first.Scalar();
      if (key == "platform/macos/style/vertical_width_percent")
        key = "platform/macos/personal_style/vertical_width_percent";
      patch[key] = field.second;
    }
  }
  root["patch"] = patch;
  return root;
}

inline std::filesystem::path migrationStamp(const std::filesystem::path& dir,
                                            const std::string& os) {
  return dir / (".wanxiang-ime-migrated-" + os + "-v1");
}

// Publish only a complete file. A concurrent editor always wins. Unique staging
// directories also allow a retry after a crash without deleting unknown files.
inline void publishNew(const std::filesystem::path& target, const std::string& data) {
  namespace fs = std::filesystem;
  std::random_device nonce;
  const auto dir = target.parent_path() / (".wanxiang-ime-tmp-" +
      std::to_string(nonce()) + "-" + std::to_string(nonce()));
  const auto temp = dir / target.filename();
  if (!fs::create_directory(dir)) throw std::runtime_error("Cannot stage migration");
  struct Cleanup {
    const fs::path& file;
    const fs::path& folder;
    ~Cleanup() {
      std::error_code ignored;
      fs::remove(file, ignored);
      fs::remove(folder, ignored);
    }
  } cleanup{temp, dir};
  std::ofstream out(temp, std::ios::binary);
  out << data;
  out.close();
  if (!out) throw std::runtime_error("Cannot write migration");
#if defined(_WIN32)
  // MoveFileW refuses to replace the destination, including on FAT/exFAT.
  if (MoveFileW(temp.c_str(), target.c_str())) return;
#else
  std::error_code error;
  fs::create_hard_link(temp, target, error);
  if (!error) return;
#endif
  if (!fs::is_regular_file(fs::symlink_status(target)))
    throw std::runtime_error("Cannot publish desktop customization");
}

// Temporary upgrade bridge for pre-unified desktop settings. No runtime reader
// or writer depends on the marker or on the legacy filenames.
inline bool migrate(const std::filesystem::path& dir, const std::string& os) {
  namespace fs = std::filesystem;
  const auto stamp = migrationStamp(dir, os);
  const auto target = dir / "wanxiang_ime.custom.yaml";
  const auto old = dir / (os == "windows" ? "weasel.custom.yaml" : "squirrel.custom.yaml");
  try {
    if (fs::is_regular_file(fs::symlink_status(stamp)) || !fs::exists(old)) return true;
    const auto status = fs::symlink_status(target);
    if (!fs::exists(status)) {
      if (!fs::is_regular_file(old)) return false;
      std::ifstream input(old, std::ios::binary);
      if (!input) return false;
      const auto docs = YAML::LoadAll(input);
      if (input.bad() || docs.size() > 1) return false;
      if (!docs.empty() && !docs.front().IsNull()) {
        const auto& root = docs.front();
        if (!root.IsMap()) return false;
        const auto patch = root["patch"];
        if (patch.IsDefined() && !patch.IsNull()) {
          if (!patch.IsMap()) return false;
          if (patch.size()) publishNew(target, YAML::Dump(migratePatch(root, os)) + "\n");
        }
      }
    } else if (!fs::is_regular_file(status)) {
      return false;
    }
    // Kept outside build/ so a reset or redeploy cannot resurrect old edits.
    publishNew(stamp, "wanxiang_ime.custom.yaml\n");
    return true;
  } catch (...) { return false; }
}
}  // namespace wanxiang::ime
