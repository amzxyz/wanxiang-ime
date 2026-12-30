// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <algorithm>
#include <windows.h>

namespace weasel::panel {

// Match the two Direct2D paths in window-local physical pixels. Joining the
// corners on the right leaves no one-pixel mouse gap at the shared baseline.
// Ownership passes to the caller, then to Windows on successful SetWindowRgn.
inline HRGN CreateRegion(const RECT& shelf, const RECT& body, int radius) {
  const auto round = [](const RECT& r, int diameter) {
    return CreateRoundRectRgn(r.left, r.top, r.right + 1, r.bottom + 1,
                              diameter, diameter);
  };
  const int cap = (std::min)(shelf.right - shelf.left, shelf.bottom - shelf.top);
  HRGN shape = round(shelf, cap);
  if (!shape || body.bottom <= body.top)
    return shape;
  HRGN lower = round(body, 2 * radius);
  const bool ok = lower && CombineRgn(shape, shape, lower, RGN_OR) != ERROR &&
      SetRectRgn(lower, body.right - (std::max)(cap / 2, radius),
                 body.top - cap / 2, body.right, body.top + radius) &&
      CombineRgn(shape, shape, lower, RGN_OR) != ERROR;
  if (lower)
    DeleteObject(lower);
  if (!ok) {
    DeleteObject(shape);
    return nullptr;
  }
  return shape;
}
}  // namespace weasel::panel
