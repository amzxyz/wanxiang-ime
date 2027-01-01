#pragma once
#include <windows.h>
#include <d2d1.h>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace weasel::panel {
// ABGR ink and Direct2D stops shared by the popup and theme gallery.
struct CapsulePalette {
  uint32_t accent, ink, arrow;
  D2D1_GRADIENT_STOP stops[4];
};

template<class Style>
inline CapsulePalette CapsuleColors(const Style& style, bool visible = true) {
  const auto color = [](uint32_t value) {
    return D2D1::ColorF(GetRValue(value) / 255.f, GetGValue(value) / 255.f,
                        GetBValue(value) / 255.f, 1.f);
  };
  const auto b = color(style.back_color);
  const auto h = color(style.hilited_candidate_back_color);
  const uint32_t accent = (style.hilited_mark_color & 0xff000000u)
      ? style.hilited_mark_color : style.hilited_candidate_text_color;
  if (!visible) return {accent, static_cast<uint32_t>(style.text_color), accent, {}};
  const auto mix = [](D2D1_COLOR_F a, D2D1_COLOR_F z, float v) {
    return D2D1::ColorF(a.r + (z.r - a.r) * v, a.g + (z.g - a.g) * v,
                        a.b + (z.b - a.b) * v, 1.f);
  };
  uint32_t stripInk = style.text_color, arrowInk = accent;
  // Preserve the theme's selection hue. Neutral selections get more of
  // the mark colour, especially on charcoal backgrounds.
  const bool dark = .299f * b.r + .587f * b.g + .114f * b.b < .5f;
  const auto distance = [](D2D1_COLOR_F a, D2D1_COLOR_F z) {
    return (std::max)({std::abs(a.r - z.r), std::abs(a.g - z.g),
                       std::abs(a.b - z.b)});
  };
  const auto selected = mix(b, h, ((style.hilited_candidate_back_color >> 24) & 255) / 255.f);
  const auto mark = color(accent);
  const auto ink = color(style.candidate_text_color);
  const auto source = distance(b, mark) >= .20f ? mark : ink;
  const float delta = distance(b, selected);
  const float weight = (std::min)(1.f, (dark ? .22f : .14f) / (delta + .001f));
  const auto baseTint = mix(b, selected, weight);
  const float boost = (std::max)(0.f, 1.f - delta / .28f);
  auto tint = mix(baseTint, source, dark ? .09f + .20f * boost
                                              : .03f + .12f * boost);
  // Only the first stop is configurable. Keep the falloff tied to the
  // window surface. A translucent tint is composited before measuring it.
  const uint32_t back = style.auxiliary_back_color;
  if (back >> 24)
    tint = mix(b, color(back), (back >> 24) / 255.f);
  // A selection foreground (often white on blue) may disappear on a
  // pale strip. Check the actual strip instead of reusing it blindly.
  const auto luminance = [](D2D1_COLOR_F c) {
    const auto linear = [](float v) {
      return v <= .04045f ? v / 12.92f : std::pow((v + .055f) / 1.055f, 2.4f);
    };
    return .2126f * linear(c.r) + .7152f * linear(c.g) + .0722f * linear(c.b);
  };
  const float paper = luminance(b);
  float edge = luminance(tint);
  const auto contrast = [&](uint32_t value) {
    const float l = luminance(color(value));
    const float low = (std::min)(paper, edge), high = (std::max)(paper, edge);
    return l < low ? (low + .05f) / (l + .05f)
         : l > high ? (l + .05f) / (high + .05f) : 1.f;
  };
  if (contrast(stripInk) < 4.5f && contrast(style.candidate_text_color) > contrast(stripInk))
    stripInk = style.candidate_text_color;
  // Evaluate custom ink against both ends after applying its opacity.
  // Never use the arrow override for the selected item's focus bar.
  const auto readable = [&](uint32_t value, float minimum) {
    if (!(value >> 24)) return false;
    if ((value >> 24) == 255) return contrast(value) >= minimum;
    const auto foreground = color(value);
    const float alpha = (value >> 24) / 255.f;
    const auto ratio = [&](D2D1_COLOR_F surface) {
      const float a = luminance(surface);
      const float z = luminance(mix(surface, foreground, alpha));
      return ((std::max)(a, z) + .05f) / ((std::min)(a, z) + .05f);
    };
    return contrast(value) >= minimum && ratio(b) >= minimum && ratio(tint) >= minimum;
  };
  if (readable(style.auxiliary_text_color, 4.f))
    stripInk = style.auxiliary_text_color;
  if (contrast(stripInk) < 4.f) {
    const uint32_t neutral = paper > .179f ? 0xff000000u : 0xffffffffu;
    if (contrast(neutral) > contrast(stripInk))
      stripInk = neutral;
    for (int step = 0; step < 6 && contrast(stripInk) < 4.f; ++step) {
      tint = mix(b, tint, .65f);
      edge = luminance(tint);
    }
  }
  if (contrast(arrowInk) < 3.f)
    arrowInk = (style.hilited_candidate_back_color & 0xff000000u) &&
                   contrast(style.hilited_candidate_back_color) >= 3.f
        ? (style.hilited_candidate_back_color | 0xff000000u) : stripInk;
  if (readable(style.auxiliary_mark_color, 3.f))
    arrowInk = style.auxiliary_mark_color;
  return {accent, stripInk, arrowInk, {
      {0.f, tint}, {.18f, mix(b, tint, .86f)},
      {.58f, mix(b, tint, .39f)}, {1.f, mix(b, tint, .06f)}}};
}
}  // namespace weasel::panel
