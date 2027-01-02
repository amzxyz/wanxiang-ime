// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace weasel::panel {

// Device-independent point sizes. Both measurement and rendering use this face.
constexpr int AuxiliaryPoints(int main) {
  return (std::min)(main, (std::max)(8, (main * 2 + 1) / 3));
}

// The horizontal layout uses a stable line box regardless of fallback glyphs.
inline int CandidateLineHeight(float em) {
  return static_cast<int>(std::ceil(em * 1.2f));
}

// Margins run from the text line to the panel edge. The highlight expands
// into that margin. Only a divider needs additional clearance.
inline int CandidateMargin(int margin, int padding, int clearance = 0) {
  return (std::max)(std::abs(margin), padding + clearance);
}

struct CandidateRows {
  int firstTop, pitch, highlightHeight, height;
};

inline CandidateRows PreviewRows(int count, int line, int spacing,
                                 int margin, int padding, bool embedded) {
  const int top = CandidateMargin(margin, padding, embedded ? 0 : 3);
  const int bottom = CandidateMargin(margin, padding);
  const int pitch = line + (std::max)(spacing, padding * 2);
  return {top - padding, pitch, line + 2 * padding,
          top + line + (count - 1) * pitch + bottom};
}

// A non-inline composition and its capsule share one band. Measure both
// before positioning either, including when only the composition is present.
struct HeaderBand {
  int height, codeTop, capsuleTop;
};
constexpr HeaderBand CompactHeader(int code, int capsule, int minimum,
                                   int padding, bool stacked) {
  const int content = stacked ? code + padding + capsule : (std::max)(code, capsule);
  const int height = (std::max)(minimum, content + 2 * padding);
  const int first = (height - content) / 2;
  return {height, stacked ? first : (height - code) / 2,
          stacked ? first + code + padding : (height - capsule) / 2};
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

// The content rectangle includes neither shadow nor border padding. Anchor
// the same edge of the candidate body with or without an inline header.
constexpr int InlineTop(int textBottom, int contentTop, int headerHeight,
                        int stripGap = 0) {
  return textBottom - contentTop - headerHeight - stripGap;
}

// GetScreenExt may report a stale view, a single-line field, or a window
// spanning multiple displays. Work entirely in physical screen coordinates.
template <class Rect>
Rect EditorArea(Rect work, const Rect& editor, const Rect& caret) {
  const Rect clipped{(std::max)(work.left, editor.left),
                     (std::max)(work.top, editor.top),
                     (std::min)(work.right, editor.right),
                     (std::min)(work.bottom, editor.bottom)};
  if (clipped.left >= clipped.right || clipped.top >= clipped.bottom ||
      caret.left < clipped.left || caret.left >= clipped.right ||
      caret.bottom <= clipped.top || caret.top >= clipped.bottom)
    return work;
  return clipped;
}

// Keep the horizontal constraint even for a single-line field. The panel
// must fit to stay inside the editor, e.g. an unbreakable word may be wider.
template <class Rect>
int ClampLeft(const Rect& work, const Rect& editor, int width, int x) {
  const auto& area = width <= editor.right - editor.left ? editor : work;
  const int left = area.left;
  const int right = area.right - width;
  return std::clamp(x, left, (std::max)(left, right));
}

// Align the visible panel body to the start of the composition. Clamp its
// visible span (including an overhanging strip), not the transparent HWND
// padding. Convert to window coordinates only after clamping.
template <class Rect>
int InlineWindowLeft(const Rect& work, const Rect& editor, int start,
                     int bodyLeft, int bodyRight, int stripRight) {
  const int width = (std::max)(bodyRight, stripRight) - bodyLeft;
  return ClampLeft(work, editor, width, start) - bodyLeft;
}

struct Placement {
  int top;
  bool above;
};

template <class Rect>
Placement PlaceVertically(const Rect& work, const Rect& editor, int height,
                          int below, int above, bool preferAbove) {
  const auto fits = [height](const Rect& area, int y) {
    return y >= area.top && y + height <= area.bottom;
  };
  // Only use the monitor if neither side fits inside the text view. Don't
  // clamp onto the line being edited just to stay within a single-line field.
  const auto& area = fits(editor, below) || fits(editor, above) ? editor : work;
  const int top = area.top, bottom = area.bottom - height;
  const bool flip = (preferAbove && fits(area, above)) || below > bottom;
  return {std::clamp(flip ? above : below, top, (std::max)(top, bottom)), flip};
}

// Only the upper part may share a line with application text. Check the
// *clamped* horizontal position, not the requested one, on narrow monitors.
inline bool CanAttach(int advance, int start, int gap, int windowX, int windowY,
                      int height, int headerLeft, int workTop, int workBottom) {
  return advance > 0 && windowX + headerLeft >= start + advance + gap &&
         windowY >= workTop && windowY + height <= workBottom;
}
}  // namespace weasel::panel
