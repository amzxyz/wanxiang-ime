// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <algorithm>
#include <cstdlib>

namespace weasel::panel {

// Device-independent point sizes. Both measurement and rendering use this face.
constexpr int AuxiliaryPoints(int main) {
  return (std::min)(main, (std::max)(8, (main * 2 + 1) / 3));
}

// Only translate the group. Never stretch the gaps or change target widths.
constexpr int TailShift(bool compact, int right, int contentEnd) {
  return compact ? (std::max)(0, right - contentEnd) : 0;
}

// Both TSF rectangles must describe the same, complete line in physical pixels.
// Some hosts report the *caret* even for a collapsed range at the end.
template <class Rect>
int InlineAdvance(const Rect& first, const Rect& full) {
  const auto tolerance = (first.bottom - first.top) / 4;
  if (first.bottom <= first.top || full.bottom <= full.top ||
      full.right <= first.left || full.right < first.right ||
      std::abs(full.left - first.left) > tolerance ||
      std::abs(full.top - first.top) > tolerance ||
      std::abs(full.bottom - first.bottom) > tolerance)
    return 0;
  return static_cast<int>(full.right - first.left);
}

// Only the upper part may share a line with application text. Check the
// *clamped* horizontal position, not the requested one, on narrow monitors.
inline bool CanAttach(int advance, int start, int gap, int windowX, int windowY,
                      int height, int headerLeft, int workTop, int workBottom) {
  return advance > 0 && windowX + headerLeft >= start + advance + gap &&
         windowY >= workTop && windowY + height <= workBottom;
}
}  // namespace weasel::panel
