// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <yaml-cpp/yaml.h>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace wanxiang::ime {
// Preserve user themes and unknown patch entries. Old application names and
// private settings belong only to the frontend which created the file.
inline YAML::Node migratePatch(YAML::Node root, const std::string& os) {
  YAML::Node patch(YAML::NodeType::Map);
  // Rime accepts an empty file and a patch whose entries are all commented out.
  if (!root.IsDefined() || root.IsNull()) root = YAML::Node(YAML::NodeType::Map);
  if (!root.IsMap()) throw std::runtime_error("Invalid desktop customization");
  const YAML::Node source = root["patch"];
  if (source.IsDefined() && !source.IsNull() && !source.IsMap())
    throw std::runtime_error("Invalid desktop customization");
  for (auto entry : source) {
    auto key = entry.first.as<std::string>();
    const auto group = key.substr(0, key.find('/'));
    if (group == "app_options")
      key.insert(group.size(), "/" + os);
    else if (group != "preset_color_schemes" && group != "platform" &&
             group != "wanxiang_font_override" && group != "wanxiang_behavior_override")
      key = "platform/" + os + "/" + key;
    // Like Rime, the last of several identical keys wins.
    patch[key] = entry.second;
  }
  root["patch"] = patch;
  return root;
}

inline bool migrate(const std::filesystem::path& dir, const std::string& os) {
  namespace fs = std::filesystem;
  const auto target = dir / "wanxiang_ime.custom.yaml";
  const auto old = dir / (os == "windows" ? "weasel.custom.yaml" : "squirrel.custom.yaml");
  try {
    if (fs::exists(target) || !fs::exists(old)) return true;
    std::ifstream input(old, std::ios::binary);
    if (!input) return false;
    const auto root = migratePatch(YAML::Load(input), os);
    if (!root["patch"].size()) return true;  // Nothing to carry over.
    const auto data = YAML::Dump(root);
    const auto staging = dir / ".wanxiang-ime-migration";
    fs::remove_all(staging);  // Left behind by an interrupted migration.
    if (!fs::create_directory(staging)) return fs::exists(target);
    const auto temp = staging / target.filename();
    std::ofstream out(temp, std::ios::binary);
    out << data << '\n';
    out.close();
    std::error_code ec;
    // Publish without replacing a concurrently created customization.
    if (out) fs::create_hard_link(temp, target, ec);
    if (out && ec) fs::copy_file(temp, target, fs::copy_options::none, ec);
    fs::remove(temp, ec);
    fs::remove(staging, ec);
    return fs::is_regular_file(target);
  } catch (...) { return false; }
}
}  // namespace wanxiang::ime
