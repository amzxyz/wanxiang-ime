#pragma once
#include <map>
#include <optional>
#include <string>

namespace weasel::behavior {
using Values = std::map<std::string, std::string>;
inline constexpr const char* kPath = "wanxiang_behavior_override";
inline constexpr const char* kBooleanKeys[] = {
    "inline_preedit", "ascii_tip_follow_cursor", "paging_on_scroll",
    "enhanced_position", "display_tray_icon", "click_to_capture"};

inline bool IsBoolean(const std::string& key) {
  for (auto name : kBooleanKeys) if (key == name) return true;
  return false;
}
inline bool IsKey(const std::string& key) {
  return IsBoolean(key) || key == "preedit_type" || key == "hover_type" ||
      key == "candidate_abbreviate_length";
}
inline bool IsThemeBehavior(const std::string& path) {
  return path.rfind("style/", 0) == 0 && IsKey(path.substr(6));
}
inline bool ParseNumber(const std::string& value, int maximum, int& output) {
  if (value.empty() || value.size() > 6) return false;
  int number = 0;
  for (char c : value) {
    if (c < '0' || c > '9') return false;
    number = number * 10 + c - '0';
    if (number > maximum) return false;
  }
  output = number;
  return true;
}
inline bool Valid(const std::string& key, const std::string& value) {
  if (IsBoolean(key)) return value == "true" || value == "false";
  if (key == "preedit_type")
    return value == "composition" || value == "preview" || value == "preview_all";
  if (key == "hover_type")
    return value == "none" || value == "semi_hilite" || value == "hilite";
  int number = 0;
  return key == "candidate_abbreviate_length" && ParseNumber(value, 4096, number);
}

template<class Style>
inline void Apply(const Values& values, Style& style) {
  const auto boolean = [&](const char* key, bool& target) {
    const auto it = values.find(key);
    if (it != values.end() && Valid(it->first, it->second))
      target = it->second == "true";
  };
  boolean("inline_preedit", style.inline_preedit);
  boolean("ascii_tip_follow_cursor", style.ascii_tip_follow_cursor);
  boolean("paging_on_scroll", style.paging_on_scroll);
  boolean("enhanced_position", style.enhanced_position);
  boolean("display_tray_icon", style.display_tray_icon);
  boolean("click_to_capture", style.click_to_capture);
  const auto preedit = values.find("preedit_type");
  if (preedit != values.end() && Valid(preedit->first, preedit->second))
    style.preedit_type = preedit->second == "preview" ? Style::PREVIEW :
                         preedit->second == "preview_all" ? Style::PREVIEW_ALL :
                         Style::COMPOSITION;
  const auto hover = values.find("hover_type");
  if (hover != values.end() && Valid(hover->first, hover->second))
    style.hover_type = hover->second == "hilite" ? Style::HILITE :
                       hover->second == "semi_hilite" ? Style::SEMI_HILITE : Style::NONE;
  const auto length = values.find("candidate_abbreviate_length");
  if (length != values.end())
    ParseNumber(length->second, 4096, style.candidate_abbreviate_length);
}

template<class Style>
inline bool FullscreenDisablesInline(const Style& style) {
  return style.layout_type == Style::LAYOUT_HORIZONTAL_FULLSCREEN ||
         style.layout_type == Style::LAYOUT_VERTICAL_FULLSCREEN;
}
template<class Style>
inline void NormalizeInline(Style& style) {
  if (FullscreenDisablesInline(style)) style.inline_preedit = false;
  if (!style.inline_preedit) {
    const int padding = style.layout_type == Style::LAYOUT_VERTICAL_TEXT ?
        style.hilite_padding_y : style.hilite_padding_x;
    if (style.hilite_spacing < padding) style.hilite_spacing = padding;
  }
}
template<class Style>
inline void ApplyAppInline(Style& style, std::optional<bool> app) {
  if (app.has_value()) style.inline_preedit = *app;
  NormalizeInline(style);
}
}  // namespace weasel::behavior
