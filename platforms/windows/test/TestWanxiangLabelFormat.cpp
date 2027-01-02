// Load label formats through the real theme and schema style parser.
#include <windows.h>
#include <RimeWithWeasel.h>
#include <cassert>
#include <iostream>

static void Load(weasel::UIStyle& style, const std::string& yaml, bool initialize,
                 const std::string& theme = {}) {
  RimeConfig config = {};
  assert(rime_get_api()->config_load_string(&config, yaml.c_str()));
  LoadWeaselUIStyle(&config, style, initialize, theme);
  rime_get_api()->config_close(&config);
}

int main() {
  const std::string invalid[] = {"%d", "%n", "%s%s", "%s%", "%", "%200s", std::string(65, 'x')};
  for (const auto& format : invalid) {
    const auto quoted = "\"" + format + "\"";
    weasel::UIStyle style;
    const auto initial = style.label_text_format;
    Load(style, "style: {label_format: " + quoted + "}", true);
    assert(style.label_text_format == initial);

    // A schema or theme cannot replace the valid value resolved before it.
    Load(style, "style: {label_format: \"[%s]\"}", true);
    assert(style.label_text_format == L"[%s]");
    Load(style, "style: {label_format: " + quoted + "}", false);
    assert(style.label_text_format == L"[%s]");
    Load(style, "style: {label_format: \"(%s)\"}\npreset_color_schemes: {demo: {name: Demo, style: {label_format: " +
                    quoted + "}}}", true, "demo");
    assert(style.label_text_format == L"(%s)");
  }
  for (const auto* format : {"%s", "%s)", "%% %s", "", "No."}) {
    weasel::UIStyle style;
    Load(style, std::string("style: {label_format: \"") + format + "\"}", false);
    const std::string text(format);
    assert(style.label_text_format == std::wstring(text.begin(), text.end()));
  }
  weasel::UIStyle themed;
  Load(themed, "style: {label_format: \"%s.\"}\npreset_color_schemes: {demo: {name: Demo, style: {label_format: \"<%s>\"}}}",
       true, "demo");
  assert(themed.label_text_format == L"<%s>");

  // The bundled configuration always sets layout_type. It must not undo the
  // older switches, whether they come from the user, a theme or a schema.
  using Style = weasel::UIStyle;
  const struct { const char* yaml; Style::LayoutType layout; } layouts[] = {
      {"layout_type: horizontal", Style::LAYOUT_HORIZONTAL},
      {"layout_type: vertical", Style::LAYOUT_VERTICAL},
      {"layout_type: horizontal, horizontal: false", Style::LAYOUT_VERTICAL},
      {"layout_type: horizontal, vertical_text: true", Style::LAYOUT_VERTICAL_TEXT},
      {"layout_type: horizontal, text_orientation: vertical", Style::LAYOUT_VERTICAL_TEXT},
      {"layout_type: horizontal, fullscreen: true", Style::LAYOUT_HORIZONTAL_FULLSCREEN},
      {"layout_type: vertical, fullscreen: true", Style::LAYOUT_VERTICAL_FULLSCREEN},
      {"layout_type: horizontal+fullscreen, fullscreen: true", Style::LAYOUT_HORIZONTAL_FULLSCREEN},
      {"layout_type: vertical_text, fullscreen: true", Style::LAYOUT_VERTICAL_TEXT_FULLSCREEN},
      {"layout_type: horizontal, vertical_text: true, fullscreen: true", Style::LAYOUT_VERTICAL_TEXT_FULLSCREEN},
      {"layout_type: horizontal, vertical_text: true, layout: {type: vertical}", Style::LAYOUT_VERTICAL},
  };
  for (const auto& item : layouts) {
    Style style;
    Load(style, std::string("style: {") + item.yaml + "}", true);
    assert(style.layout_type == item.layout);
  }
  Style layered;
  Load(layered, "style: {layout_type: horizontal}", true);
  Load(layered, "style: {vertical_text: true}", false);
  assert(layered.layout_type == Style::LAYOUT_VERTICAL_TEXT);
  std::cout << "PASS theme and schema label formats, invalid values keep the previous format, layout switches\n";
}
