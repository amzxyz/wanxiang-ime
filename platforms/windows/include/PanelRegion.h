// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <algorithm>
#include <windows.h>
#include <d2d1.h>
#include <wrl/client.h>

namespace weasel::panel {

// One outline, with the cap tangent to the top edge of the candidate body.
// Keep the hairline stroke inside the surface even on themes without padding.
inline HRESULT CreateOutline(ID2D1Factory* factory, const RECT& shelf,
                             const RECT& body, float radius, float inset,
                             Microsoft::WRL::ComPtr<ID2D1PathGeometry>& path) {
  if (!factory)
    return E_POINTER;
  if (shelf.right - shelf.left <= 2 * inset ||
      shelf.bottom - shelf.top <= 2 * inset)
    return E_INVALIDARG;
  HRESULT hr = factory->CreatePathGeometry(path.ReleaseAndGetAddressOf());
  if (FAILED(hr))
    return hr;
  Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
  hr = path->Open(sink.GetAddressOf());
  if (FAILED(hr))
    return hr;

  const bool tip = body.bottom <= body.top;
  const float top = shelf.top + inset, right = shelf.right - inset;
  const float base = tip ? shelf.bottom - inset : shelf.bottom + inset;
  const float cap = (std::min)(base - top, right - shelf.left - inset) * .5f;
  const float cx = shelf.left + inset + cap;
  const float left = body.left + inset, bottom = body.bottom - inset;
  const float corner = (std::max)(0.f, (std::min)({radius - inset,
      (right - left) * .5f, (bottom - base) * .5f}));
  const float upper = tip ? cap : (std::min)({corner, right - cx, cap});
  const auto line = [&](float x, float y) { sink->AddLine({x, y}); };
  const auto arc = [&](float x, float y, float r) {
    if (r > 0)
      sink->AddArc(D2D1::ArcSegment({x, y}, {r, r}, 0.f,
                   D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    else
      line(x, y);
  };
  sink->BeginFigure({cx, base}, D2D1_FIGURE_BEGIN_FILLED);
  arc(cx - cap, base - cap, cap);
  if (base - top > 2 * cap)
    line(cx - cap, top + cap);
  arc(cx, top, cap);
  line(right - upper, top);
  arc(right, top + upper, upper);
  if (tip) {
    if (base - top > 2 * cap)
      line(right, base - cap);
    arc(right - cap, base, cap);
  } else {
    line(right, bottom - corner);
    arc(right - corner, bottom, corner);
    line(left + corner, bottom);
    arc(left, bottom - corner, corner);
    const float join = (std::min)(corner, cx - left);
    line(left, base + join);
    arc(left + join, base, join);
  }
  sink->EndFigure(D2D1_FIGURE_END_CLOSED);
  return sink->Close();
}

// An HWND region has binary coverage. Keep it outside Direct2D's antialias
// fringe, but never extend into the composition to the left of the shelf.
// Ownership passes to the caller, then to Windows on successful SetWindowRgn.
inline HRGN CreateRegion(const RECT& shelf, const RECT& body, int radius) {
  const auto round = [](const RECT& r, int diameter, bool openRight = false) {
    constexpr int pad = 2;
    HRGN result = CreateRectRgnIndirect(&r);
    if (!result || diameter <= 2 * pad)
      return result;
    const int right = r.right + pad + 1 + (openRight ? diameter / 2 : 0);
    HRGN outer = CreateRoundRectRgn(r.left - pad, r.top - pad, right,
                                    r.bottom + pad + 1, diameter, diameter);
    if (!outer || CombineRgn(result, result, outer, RGN_AND) == ERROR) {
      DeleteObject(result);
      result = nullptr;
    }
    if (outer)
      DeleteObject(outer);
    return result;
  };
  const int cap = (std::min)(shelf.right - shelf.left, shelf.bottom - shelf.top);
  const bool separate = body.top > shelf.bottom || shelf.top > body.bottom;
  HRGN shape = round(shelf, cap, !separate && body.bottom > body.top);
  if (!shape || body.bottom <= body.top)
    return shape;
  HRGN lower = round(body, 2 * radius);
  bool ok = lower && CombineRgn(shape, shape, lower, RGN_OR) != ERROR;
  // Only a joined shelf squares off the body's top-right corner.
  if (ok && !separate)
    ok = SetRectRgn(lower, (std::max)(shelf.left, body.right - radius),
                    body.top, body.right, body.top + radius) &&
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
