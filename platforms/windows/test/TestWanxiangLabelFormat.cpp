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
  std::cout << "PASS theme and schema label formats, invalid values keep the previous format\n";
}
