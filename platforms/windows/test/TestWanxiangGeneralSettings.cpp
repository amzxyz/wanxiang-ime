#include <WanxiangGeneralSettings.h>
#include <cassert>
#include <iostream>

namespace general = weasel::general;
namespace behavior = weasel::behavior;
namespace theme = weasel::theme;

struct Style {
  enum Preedit { COMPOSITION, PREVIEW, PREVIEW_ALL };
  enum Hover { NONE, SEMI_HILITE, HILITE };
  enum Layout { LAYOUT_VERTICAL, LAYOUT_VERTICAL_TEXT,
                LAYOUT_HORIZONTAL_FULLSCREEN, LAYOUT_VERTICAL_FULLSCREEN };
  bool inline_preedit = false, ascii_tip_follow_cursor = false,
       paging_on_scroll = false, enhanced_position = false,
       display_tray_icon = true, click_to_capture = false;
  Preedit preedit_type = COMPOSITION;
  Hover hover_type = NONE;
  Layout layout_type = LAYOUT_VERTICAL;
  int candidate_abbreviate_length = 20;
  int hilite_spacing = 0, hilite_padding_x = 5, hilite_padding_y = 9;
};
int main() {
  const auto built = theme::Parse(R"(
show_notifications: [ascii_mode, full_shape]
show_notifications_time: 1200
global_ascii: false
style: {font_point: 18, inline_preedit: false}
wanxiang_behavior_override: {inline_preedit: false, hover_type: semi_hilite, future: yes}
)");
  auto before = general::Read(built);
  assert(before.notifications == general::Notifications::Selected);
  assert(before.options.count("ascii_mode") && before.options.count("full_shape"));
  assert(before.overrides.at("inline_preedit") == "false");
  auto after = before;
  after.options = {"schema", "ascii_mode"};
  after.global_ascii = true;
  after.duration = 800;
  after.force_notifications = true;
  after.overrides.erase("hover_type");
  after.overrides["inline_preedit"] = "true";
  after.overrides["paging_on_scroll"] = "true";
  after.overrides["candidate_abbreviate_length"] = "0";
  auto custom = theme::Parse(R"(
patch:
  show_notifications/@0: full_shape
  app_options/cmd.exe/ascii_mode: true
  preset_color_schemes/custom: {name: Test}
  wanxiang_font_override: {font_point: 25}
  wanxiang_behavior_override/hover_type: semi_hilite
  wanxiang_behavior_override/enhanced_position: true
  wanxiang_behavior_override_extra: keep
)");
  general::Store(custom, built, before, after);
  const auto patch = theme::Member(custom, "patch");
  const auto values = theme::Member(patch, behavior::kPath);
  assert(values["inline_preedit"].as<bool>());
  assert(values["paging_on_scroll"].as<bool>());
  assert(values["candidate_abbreviate_length"].as<int>() == 0);
  assert(!theme::Member(values, "hover_type").IsDefined());
  assert(values["enhanced_position"].as<bool>());
  assert(values["future"].as<std::string>() == "yes");
  assert(!theme::Member(patch, "show_notifications/@0").IsDefined());
  assert(patch["app_options/cmd.exe/ascii_mode"].as<bool>());
  assert(patch["wanxiang_font_override"]["font_point"].as<int>() == 25);
  assert(patch["wanxiang_behavior_override_extra"].as<std::string>() == "keep");
  assert(general::Matches(patch, before, after));

  auto invalid = after;
  invalid.options.clear();
  assert(!general::Valid(invalid));
  invalid = after;
  invalid.duration = -1;
  assert(!general::Valid(invalid));
  invalid = after;
  invalid.overrides["hover_type"] = "unknown";
  assert(!general::Valid(invalid));
  assert(!behavior::IsThemeBehavior("style/layout/spacing"));
  assert(behavior::IsThemeBehavior("style/inline_preedit"));

  // Resolved theme and schema values can differ. An explicit personal override
  // wins for each; absent fields retain the resolved values.
  Style light, dark;
  dark.inline_preedit = true;
  dark.hover_type = Style::HILITE;
  behavior::Apply(after.overrides, light);
  behavior::Apply(after.overrides, dark);
  assert(light.inline_preedit && dark.inline_preedit);
  assert(light.paging_on_scroll && dark.paging_on_scroll);
  assert(!light.candidate_abbreviate_length && !dark.candidate_abbreviate_length);
  assert(light.hover_type == Style::NONE && dark.hover_type == Style::HILITE);
  behavior::ApplyAppInline(dark, false);
  assert(!dark.inline_preedit && dark.hilite_spacing == 5);
  behavior::ApplyAppInline(light, std::nullopt);
  assert(light.inline_preedit);
  light.layout_type = Style::LAYOUT_HORIZONTAL_FULLSCREEN;
  behavior::ApplyAppInline(light, true);
  assert(!light.inline_preedit);

  const auto same = general::Read(theme::Parse("{}"));
  assert(same.duration == 1200 && !same.global_ascii);
  auto off = after;
  off.notifications = general::Notifications::Off;
  off.overrides.clear();
  auto reset = YAML::Clone(custom);
  general::Store(reset, patch, after, off);
  assert(general::Matches(theme::Member(reset, "patch"), after, off));
  assert(!theme::Member(theme::Member(reset, "patch"), "show_notifications").as<bool>());
  std::cout << "Verified general settings, rule preservation, validation and behavior/app precedence\n";
}
