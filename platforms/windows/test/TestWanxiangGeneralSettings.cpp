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
                LAYOUT_HORIZONTAL_FULLSCREEN, LAYOUT_VERTICAL_FULLSCREEN,
                LAYOUT_HORIZONTAL, LAYOUT_VERTICAL_TEXT_FULLSCREEN };
  enum Align { ALIGN_BOTTOM, ALIGN_CENTER, ALIGN_TOP };
  enum Antialias { DEFAULT, CLEARTYPE, GRAYSCALE, ALIASED };
  bool panel_shortcuts = true, auxiliary_end = true;
  bool show_paging = false, show_emoji_button = true;
  bool inline_preedit = false, ascii_tip_follow_cursor = false,
       paging_on_scroll = false, enhanced_position = false,
       display_tray_icon = true, click_to_capture = false;
  bool vertical_auto_reverse = false, vertical_text_left_to_right = false,
       vertical_text_with_wrap = false, vertical_right_to_left = false;
  Align align_type = ALIGN_BOTTOM;
  Antialias antialias_mode = DEFAULT;
  std::wstring label_text_format = L"%s.";
  std::wstring font_face = L"Base", label_font_face = L"Labels", comment_font_face = L"Comments";
  int font_point = 12, label_font_point = 10, comment_font_point = 9;
  int max_width = 100, max_height = 100, spacing = 0, candidate_spacing = 0;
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
  assert(behavior::VerticalMinWidth({}) == 144);
  assert(behavior::VerticalMinWidth({}, 16, 150) == 288);
  assert(behavior::VerticalMinWidth({{"vertical_min_width", "125%"}}, 16, 150) == 240);
  // Legacy "follow theme" and narrow presets now use the automatic floor.
  assert(behavior::VerticalMinWidth({{"vertical_min_width", "0"}}) == 144);
  assert(behavior::VerticalMinWidth({{"vertical_min_width", "0"}}, 18) == 216);
  assert(behavior::VerticalMinWidth({{"vertical_min_width", "112"}}, 15) == 180);
  assert(behavior::VerticalMinWidth({{"vertical_min_width", "176"}}, 12) == 176);
  assert(behavior::VerticalMinWidth({{"vertical_min_width", "-1"}}) == 144);
  auto after = before;
  after.options = {"schema", "ascii_mode"};
  after.global_ascii = true;
  after.duration = 800;
  after.force_notifications = true;
  after.overrides.erase("hover_type");
  after.overrides["inline_preedit"] = "true";
  after.overrides["vertical_min_width"] = "125%";
  after.overrides["panel_shortcuts"] = "false";
  after.overrides["show_paging"] = "true";
  after.overrides["show_emoji_button"] = "false";
  after.overrides["auxiliary_alignment"] = "end";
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
  assert(values["vertical_min_width"].as<std::string>() == "125%");
  assert(behavior::VerticalMinWidth(general::Read(patch).overrides, 18) == 270);
  assert(!values["panel_shortcuts"].as<bool>());
  assert(values["show_paging"].as<bool>() && !values["show_emoji_button"].as<bool>());
  assert(values["auxiliary_alignment"].as<std::string>() == "end");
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
  assert(!behavior::IsKey("inline_candidate_anchor"));
  assert(!behavior::Valid("inline_candidate_anchor", "caret"));

  // Resolved theme and schema values can differ. An explicit personal override
  // wins for each; absent fields retain the resolved values.
  Style light, dark;
  dark.inline_preedit = true;
  dark.hover_type = Style::HILITE;
  const auto decode = [](const std::string& str) { return std::wstring(str.begin(), str.end()); };
  const auto encode = [](const std::wstring& str) { return std::string(str.begin(), str.end()); };
  Style alignment;
  assert(behavior::Get(alignment, "auxiliary_alignment", encode) == "end");
  behavior::Apply({{"auxiliary_alignment", "follow"}}, alignment, decode);
  assert(!alignment.auxiliary_end);
  behavior::Apply({{"auxiliary_alignment", "end"}}, alignment, decode);
  assert(alignment.auxiliary_end);
  behavior::Apply(after.overrides, light, decode);
  behavior::Apply(after.overrides, dark, decode);
  assert(light.inline_preedit && dark.inline_preedit);
  assert(behavior::Get(light, "show_paging", encode) == "true");
  assert(behavior::Get(dark, "show_emoji_button", encode) == "false");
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

  const behavior::Values layout{{"layout_type", "horizontal"}, {"layout_align_type", "top"},
      {"vertical_text_with_wrap", "true"}, {"label_format", "[%s]"}, {"antialias_mode", "grayscale"}};
  for (auto* resolved : {&light, &dark}) {
    behavior::Apply(layout, *resolved, decode);
    behavior::NormalizeLayout(*resolved);
    assert(resolved->layout_type == Style::LAYOUT_HORIZONTAL);
    assert(resolved->align_type == Style::ALIGN_TOP);
    assert(resolved->vertical_text_with_wrap);
    assert(resolved->antialias_mode == Style::GRAYSCALE);
    assert(resolved->label_text_format == L"[%s]");
    for (const auto& entry : layout)
      assert(behavior::Get(*resolved, entry.first, encode) == entry.second);
  }
  for (const auto* mode : {"horizontal", "vertical", "vertical_text", "horizontal+fullscreen",
                           "vertical+fullscreen", "vertical_text+fullscreen"}) {
    Style candidate;
    behavior::Apply(behavior::Values{{"layout_type", mode}}, candidate, decode);
    assert(behavior::Get(candidate, "layout_type", encode) == mode);
  }
  assert(behavior::IsThemeBehavior("style/layout_type"));
  assert(behavior::IsThemeBehavior("style/layout/align_type"));
  assert(!behavior::Valid("label_format", "%n"));
  assert(!behavior::Valid("label_format", "%s%s"));
  assert(behavior::Valid("label_format", "%% %s"));
  for (const char* invalid : {"%d", "%", "%s%", "%s %s", "%200s"})
    assert(!behavior::ValidLabelFormat(invalid));
  assert(behavior::ValidLabelFormat("") && behavior::ValidLabelFormat("%s."));
  assert(behavior::FormatLabel(L"%s.", L"1") == L"1.");
  assert(behavior::FormatLabel(L"%% [%s]", L"%s") == L"% [%s]");
  assert(behavior::FormatLabel(L"", L"1").empty());
  // Unchecked formats, such as an unsaved preview, stay harmless text.
  assert(behavior::FormatLabel(L"%d%", L"1") == L"%d%");
  // Labels longer than the former 128-character buffer are kept in full.
  for (size_t length : {126, 127, 128, 4096}) {
    const std::wstring label(length, L'x');
    assert(behavior::FormatLabel(L"%s.", label) == label + L".");
  }
  namespace fonts = weasel::font_settings;
  dark.font_face = L"Dark";
  fonts::Values partial{{"label_font_point", "15"}};
  fonts::Apply(partial, light, decode);
  fonts::Apply(partial, dark, decode);
  assert(light.font_face == L"Base" && dark.font_face == L"Dark");
  assert(light.label_font_point == 15 && dark.label_font_point == 15);
  const auto original = theme::Parse("wanxiang_font_override: {font_point: 23, future: keep}");
  auto font_doc = theme::Parse("patch: {wanxiang_font_override/label_font_face: Labels, unrelated: true}");
  auto old_fonts = theme::ReadFontOverrides(original);
  auto new_fonts = old_fonts;
  new_fonts.erase("font_point");
  new_fonts["label_font_point"] = "15";
  theme::StoreFontChanges(font_doc, original, old_fonts, new_fonts);
  const auto output = theme::Member(font_doc, "patch");
  assert(theme::FontChangesMatch(output, old_fonts, new_fonts));
  assert(output["unrelated"].as<bool>());
  assert(output[fonts::kPath]["future"].as<std::string>() == "keep");
  assert(output[fonts::kPath]["label_font_face"].as<std::string>() == "Labels");
  assert(!theme::Member(output[fonts::kPath], "font_point").IsDefined());
  assert(!fonts::Valid("font_point", "0") && fonts::Valid("label_font_point", "0"));

  // Last recognized field reset removes the whole personal patch, including
  // flat/merge forms. Empty app maps and meaningful false/zero/empty scalars
  // are not generic cleanup targets.
  const auto personal = theme::Parse(R"(
wanxiang_font_override: {label_font_point: 0, label_font_face: ""}
wanxiang_behavior_override: {inline_preedit: false}
)");
  auto personal_doc = theme::Parse(R"(
patch:
  wanxiang_font_override/+: {label_font_point: 0}
  wanxiang_font_override/label_font_face: ""
  wanxiang_behavior_override: {inline_preedit: false}
  app_options/example.exe: {}
  wanxiang_font_override_extra: keep
)");
  const auto personal_fonts = theme::ReadFontOverrides(personal);
  const auto personal_general = general::Read(personal);
  assert(personal_fonts.size() == 2 && personal_general.overrides.size() == 1);
  assert(!theme::PruneEmptyPersonalOverrides(personal_doc));
  theme::StoreFontChanges(personal_doc, personal, personal_fonts, {});
  auto cleared = personal_general;
  cleared.overrides.clear();
  general::Store(personal_doc, personal, personal_general, cleared);
  assert(!theme::HasPersonalOverridePatch(personal_doc, fonts::kPath));
  assert(!theme::HasPersonalOverridePatch(personal_doc, behavior::kPath));
  assert(personal_doc["patch"]["app_options/example.exe"].IsMap());
  assert(personal_doc["patch"]["wanxiang_font_override_extra"].as<std::string>() == "keep");
  auto legacy = theme::Parse("patch: {wanxiang_font_override: {}, wanxiang_behavior_override: {}}");
  assert(theme::PruneEmptyPersonalOverrides(legacy));
  assert(!theme::HasPersonalOverridePatch(legacy, fonts::kPath));
  assert(!theme::HasPersonalOverridePatch(legacy, behavior::kPath));
  assert(!theme::PruneEmptyPersonalOverrides(legacy));
  auto manual = theme::Parse("patch: {wanxiang_font_override: {}, wanxiang_font_override/extra: keep}");
  assert(!theme::PruneEmptyPersonalOverrides(manual));
  assert(theme::HasPersonalOverridePatch(manual, fonts::kPath));

  // Rollback verification ignores compiler timestamps, not actual settings.
  const auto before_build = theme::Parse("style: {font_point: 19, layout: [1, 2]}\n__build_info: {stamp: 1}");
  const auto after_build = theme::Parse("__build_info: {stamp: 2}\nstyle: {layout: [1, 2], font_point: 19}");
  assert(!theme::SameConfig(before_build, after_build));
  assert(theme::SameConfig(before_build, after_build, true));
  assert(!theme::SameConfig(before_build, theme::Parse("style: {font_point: 20, layout: [1, 2]}"), true));
  assert(!theme::SameConfig(before_build, theme::Parse("style: {font_point: 19, layout: [2, 1]}"), true));

  const auto same = general::Read(theme::Parse("{}"));
  assert(same.duration == 1200 && !same.global_ascii);
  auto off = after;
  off.notifications = general::Notifications::Off;
  off.overrides.clear();
  auto reset = YAML::Clone(custom);
  general::Store(reset, patch, after, off);
  assert(general::Matches(theme::Member(reset, "patch"), after, off));
  assert(!theme::Member(theme::Member(reset, "patch"), "show_notifications").as<bool>());
  // Shared ASCII survives closing the last window. Clients with their own
  // ascii_mode policy do not inherit or publish to the global group.
  behavior::GlobalAsciiState shared;
  assert(!shared.Inherit(false).has_value());
  assert(!shared.Observe(false, true));
  shared.Reset(true);
  assert(!shared.Observe(true, true));
  assert(!shared.Inherit(false).has_value());
  assert(shared.Observe(false, false));
  assert(shared.Inherit(false) == false);
  assert(!shared.Inherit(true).has_value());
  assert(!shared.Observe(false, false));
  assert(!shared.Observe(true, true));
  assert(shared.Inherit(false) == false);
  assert(shared.Observe(false, true));
  assert(shared.Inherit(false) == true);
  assert(!shared.Observe(true, false));
  assert(shared.Inherit(false) == true);
  shared.Reset(false);
  assert(!shared.Inherit(false).has_value());
  assert(!shared.Observe(false, true));
  shared.Reset(true);
  assert(!shared.Inherit(false).has_value());
  std::cout << "Verified general settings, rule preservation, validation and behavior/app precedence\n";
}
