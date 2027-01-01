#pragma once
#include <windows.h>
#include <d2d1.h>
#include <iterator>
#include <PanelWire.h>

namespace weasel::panel {
// Scale only the glyph around its center. Button rectangles stay unchanged.
inline void DrawControlGlyph(ID2D1RenderTarget* dc, ID2D1Brush* brush,
                             D2D1_POINT_2F mid, PanelCommand command, float scale) {
  const float unit = scale * .90f;
  if (unit <= 0 || !brush)
    return;
  const auto point = [&](float x, float y) {
    return D2D1::Point2F(mid.x + x * unit, mid.y + y * unit);
  };
  const float stroke = 1.65f * unit;
  if (command == PanelCommand::Emoji) {
    dc->DrawEllipse(D2D1::Ellipse(point(0, 0), 8 * unit, 8 * unit), brush, stroke);
    for (const float x : {-2.7f, 2.7f})
      dc->FillEllipse(D2D1::Ellipse(point(x, -2), unit, unit), brush);
    const D2D1_POINT_2F smile[] = {
        point(-3.5f, 1.5f), point(-2, 3), point(0, 3.6f),
        point(2, 3), point(3.5f, 1.5f)};
    for (size_t i = 1; i < std::size(smile); ++i)
      dc->DrawLine(smile[i - 1], smile[i], brush, stroke);
    return;
  }
  const bool vertical = command == PanelCommand::Expand || command == PanelCommand::Collapse;
  const float sign = command == PanelCommand::Previous || command == PanelCommand::Collapse
                         ? -1.f : 1.f;
  for (const float side : {-5.f, 5.f}) {
    const auto base = vertical ? point(side, -2.5f * sign) : point(-2.5f * sign, side);
    const auto tip = vertical ? point(0, 2.5f * sign) : point(2.5f * sign, 0);
    dc->DrawLine(base, tip, brush, stroke);
  }
}
}  // namespace weasel::panel
