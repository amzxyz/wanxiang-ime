#pragma once
#include "InlineFontPreview.h"
#include <PanelPalette.h>
#include <PanelGeometry.h>
#include <PanelControlGlyph.h>
#include <WanxiangBehavior.h>

namespace weasel::theme_preview {
using Microsoft::WRL::ComPtr;

inline bool Vertical(const UIStyle& s) {
  return s.layout_type == UIStyle::LAYOUT_VERTICAL ||
         s.layout_type == UIStyle::LAYOUT_VERTICAL_FULLSCREEN;
}

// One render target for the gallery, rebound to the visible owner-drawn
// controls. Never create an input session or floating candidate HWND here.
class Gallery {
 public:
  void Reset() { fonts_.clear(); }

  bool Draw(HDC dc, RECT rect, const UIStyle& s, COLORREF canvas, COLORREF ink,
            bool large, int dpi) {
    if (!RectVisible(dc, &rect)) return true;
    if (!write_) write_ = font_preview::Factory();
    if (!write_) return false;
    if (!target_) {
      ComPtr<ID2D1Factory> factory;
      if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf())))
        return false;
      const auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
          D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96, 96);
      if (FAILED(factory->CreateDCRenderTarget(&props, target_.GetAddressOf()))) return false;
    }
    if (FAILED(target_->BindDC(dc, &rect))) return false;
    ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(target_->CreateSolidColorBrush(font_preview::Color(ink), brush.GetAddressOf())))
      return false;
    const bool vertical = Vertical(s);
    const bool embedded = s.inline_preedit;
    const int count = vertical ? (large ? 5 : 4) : (large ? 4 : 2);
    const float em = (std::clamp)(s.font_point, 8, 200) * 4.f / 3.f;
    const float label = (std::clamp)(s.label_font_point, 0, 200) * 4.f / 3.f;
    const float comment = (std::clamp)(s.comment_font_point, 0, 200) * 4.f / 3.f;
    const auto format = [&](const std::wstring& face, float size) {
      const auto& family = face.empty() ? s.font_face : face;
      auto& fmt = fonts_[{family, size}];
      if (!fmt) {
        fmt = font_preview::Format(write_.Get(), family, size);
        if (fmt) fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
      }
      return fmt.Get();
    };
    const auto measure = [&](const std::wstring& value, const std::wstring& face, float size) {
      DWRITE_TEXT_METRICS metrics{};
      ComPtr<IDWriteTextLayout> layout;
      if (size > 0) {
        auto* fmt = format(face, size);
        if (fmt && SUCCEEDED(write_->CreateTextLayout(value.c_str(), static_cast<UINT32>(value.size()),
            fmt, 16384.f, 16384.f, layout.GetAddressOf())))
          layout->GetMetrics(&metrics);
      }
      return metrics;
    };
    const float aux = panel::AuxiliaryPoints((std::clamp)(s.font_point, 8, 200)) * 4.f / 3.f;
    const int px = (std::max)(0, s.hilite_padding_x);
    const int py = (std::max)(0, s.hilite_padding_y);
    const float pad = static_cast<float>(panel::CandidateMargin(s.margin_x, px));
    const float gap = static_cast<float>((std::max)(s.candidate_spacing, 2 * px));
    // Match the popup's stable single-line horizontal box. A vertical list
    // uses the natural DirectWrite metrics (or the configured line height).
    const float largest = (std::max)({em, label, comment});
    int lineHeight = panel::CandidateLineHeight(largest);
    if (vertical) {
      const float natural = s.linespacing && s.baseline ? largest * s.linespacing / 100.f
          : (std::max)({measure(L"手", s.font_face, em).height,
                        measure(L"1", s.label_font_face, label).height,
                        measure(L"shǒu", s.comment_font_face, comment).height});
      if (natural > 0) lineHeight = static_cast<int>(std::ceil(natural));
    }
    const auto rows = panel::PreviewRows(vertical ? count : 1, lineHeight,
        s.candidate_spacing, s.margin_y, py, embedded);
    const float row = static_cast<float>(rows.highlightHeight);
    const int capHeight = (std::max)(embedded ? 28 : 23,
        panel::CandidateLineHeight(aux) + (embedded ? 6 : 4));
    const auto band = panel::CompactHeader(panel::CandidateLineHeight(em), capHeight, 34, 5, false);
    const float header = static_cast<float>(capHeight);
    const float capTop = embedded ? 0.f : static_cast<float>(band.capsuleTop);
    const float code = 2.4f * em;
    const bool marked = (s.hilited_mark_color & 0xff000000u) != 0;
    const float markWidth = marked && !s.mark_text.empty()
        ? std::ceil(measure(s.mark_text, s.font_face, em).widthIncludingTrailingWhitespace) : 0.f;
    const float capsule = 8.6f * aux;
    const PanelButtons buttons(s.show_paging, s.show_emoji_button);
    const float tools = vertical ? 42.f : (large ? 35.f : 27.f) * buttons.count;
    const float readingWidth = large || vertical ? comment * 3.f : 0.f;
    const float number = label * 1.4f;
    const float space = static_cast<float>(s.hilite_spacing);
    const float cell = number + em + 4.f + readingWidth + (readingWidth ? 2 : 1) * space;
    const float list = (vertical ? cell : count * cell + (count - 1) * gap)
                       + pad * 2 + markWidth;
    const float w = (std::max)({code + capsule + 5.f, list + tools, static_cast<float>(s.min_width)});
    const float y = embedded ? header + 4.f : static_cast<float>(band.height);
    const float h = y + rows.height;
    const float width = static_cast<float>(rect.right - rect.left);
    const float height = static_cast<float>(rect.bottom - rect.top);
    const float scale = (std::min)({width / w, height / h, dpi / 96.f * (large ? 1.08f : 1.f)});
    if (scale <= 0) return false;
    auto* rt = target_.Get();
    rt->BeginDraw();
    rt->Clear(font_preview::Color(canvas));
    rt->SetTransform(D2D1::Matrix3x2F(scale, 0, 0, scale,
        (width - w * scale) * .5f, (height - h * scale) * .5f));
    rt->SetTextAntialiasMode(static_cast<unsigned>(s.antialias_mode) <= 3
        ? static_cast<D2D1_TEXT_ANTIALIAS_MODE>(s.antialias_mode) : D2D1_TEXT_ANTIALIAS_MODE_DEFAULT);
    const auto paint = [&](uint32_t c) {
      auto color = font_preview::Color(c);
      color.a = (c >> 24) / 255.f;
      brush->SetColor(color);
      return brush.Get();
    };
    const auto line = [&](float x, float top, float a, float b, uint32_t c, float stroke = 1.f) {
      rt->DrawLine(D2D1::Point2F(x, top), D2D1::Point2F(a, b), paint(c), stroke);
    };
    const auto text = [&](const std::wstring& value, float x, float top, float dx, float dy,
                          const std::wstring& face, float size, uint32_t c) {
      if (size <= 0 || dx <= 0 || value.empty()) return;
      auto* fmt = format(face, size);
      if (fmt) rt->DrawText(value.c_str(), static_cast<UINT32>(value.size()), fmt,
          D2D1::RectF(x, top, x + dx, top + dy), paint(c),
          static_cast<D2D1_DRAW_TEXT_OPTIONS>(D2D1_DRAW_TEXT_OPTIONS_CLIP |
                                             D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT));
    };
    const auto box = [&](D2D1_RECT_F rect, float radius, uint32_t fill, uint32_t border) {
      rt->FillRoundedRectangle(D2D1::RoundedRect(rect, radius, radius), paint(fill));
      if (s.border <= 0 || !(border >> 24)) return;
      const float stroke = (std::min)({static_cast<float>(s.border),
          (rect.right - rect.left) / 2, (rect.bottom - rect.top) / 2});
      if (stroke <= 0) return;
      const float inset = stroke / 2;
      rect.left += inset; rect.top += inset; rect.right -= inset; rect.bottom -= inset;
      radius = (std::max)(0.f, radius - inset);
      rt->DrawRoundedRectangle(D2D1::RoundedRect(rect, radius, radius), paint(border), stroke);
    };
    box(D2D1::RectF(0, embedded ? y : 0.f, w, h), static_cast<float>(s.round_corner_ex),
        s.back_color, s.border_color);
    const auto colors = panel::CapsuleColors(s);
    const float start = s.auxiliary_end ? w - capsule - (embedded ? 0.f : 5.f) : code;
    const float capRadius = header / 2;
    const auto cap = D2D1::RoundedRect(D2D1::RectF(start, capTop, start + capsule, capTop + header),
                                       capRadius, capRadius);
    ComPtr<ID2D1GradientStopCollection> stops;
    ComPtr<ID2D1LinearGradientBrush> gradient;
    if (SUCCEEDED(rt->CreateGradientStopCollection(colors.stops, 4, D2D1_GAMMA_2_2,
          D2D1_EXTEND_MODE_CLAMP, stops.GetAddressOf())) &&
        SUCCEEDED(rt->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(
          D2D1::Point2F(start, 0), D2D1::Point2F(start + capsule, 0)),
          stops.Get(), gradient.GetAddressOf())))
      rt->FillRoundedRectangle(cap, gradient.Get());
    else {
      brush->SetColor(colors.stops[0].color);
      rt->FillRoundedRectangle(cap, brush.Get());
    }
    const uint32_t codeInk = embedded ? (0xff000000u | ink) : s.text_color;
    text(L"ub", 0, 0, code, embedded ? header : y, s.font_face, em, codeInk);
    if (embedded) line(code*.21f, header-3, code*.79f, header-3, codeInk);
    else line(10, y - 1, w - 10, y - 1, (s.candidate_text_color & 0xffffffu) | 0x20000000u);
    const float mid = capTop + header / 2;
    for (float side : {-1.f, 1.f})
      line(start+9, mid+side*4, start+13, mid, colors.arrow, 1.8f);
    // Separate cells keep the emoji visible even with wide custom fonts.
    const float first = start + 1.5f * aux;
    const float wordWidth = 2.6f * aux;
    text(L"设备", first, capTop, wordWidth, header, s.font_face, aux, colors.ink);
    text(L"上班", first + wordWidth, capTop, wordWidth, header, s.font_face, aux, colors.ink);
    text(L"\u270B\uFE0F", first + 2 * wordWidth, capTop, 1.5f * aux, header,
         L"Segoe UI Emoji", aux, colors.ink);
    const wchar_t* words[] = {L"手", L"收", L"首", L"受", L"守"};
    const wchar_t* readings[] = {L"shǒu", L"shōu", L"shǒu", L"shòu", L"shǒu"};
    const float step = vertical ? w - tools - 2 * pad
        : (w - tools - 2 * pad - markWidth + gap) / count;
    for (int i = 0; i < count; ++i) {
      const float x = pad + (vertical ? 0.f : i * step + (i ? markWidth : 0.f));
      const float top = y + rows.firstTop + (vertical ? i * rows.pitch : 0);
      const float left = x - px;
      const float right = x + step + px - (vertical ? 0.f : gap - (i ? 0.f : markWidth));
      box(D2D1::RectF(left, top, right, top + row), static_cast<float>(s.round_corner),
          i ? s.candidate_back_color : s.hilited_candidate_back_color,
          i ? s.candidate_border_color : s.hilited_candidate_border_color);
      if (!i && marked) {
        if (s.mark_text.empty()) {
          const float bar = (std::min)(row * .618f, static_cast<float>(lineHeight));
          rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(left, top + (row-bar)/2,
              left + 3, top + (row+bar)/2), 1.5f, 1.5f), paint(s.hilited_mark_color));
        } else {
          text(s.mark_text, x, top, markWidth, row, s.font_face, em, s.hilited_mark_color);
        }
      }
      const float origin = x + (!i || vertical ? markWidth : 0.f);
      text(behavior::FormatLabel(s.label_text_format, std::to_wstring(i+1)),
           origin, top, number, row, s.label_font_face, label,
           i ? s.label_text_color : s.hilited_label_text_color);
      text(words[i], origin + number + space, top, em+4, row, s.font_face, em,
           i ? s.candidate_text_color : s.hilited_candidate_text_color);
      if (large || vertical)
        text(readings[i], right - readingWidth - px, top, readingWidth, row,
             s.comment_font_face, comment, i ? s.comment_text_color : s.hilited_comment_text_color);
    }
    const float toolStep = vertical ? (std::min)(36.f, (h-y)/buttons.count) : tools/buttons.count;
    const float halfRail = toolStep * (buttons.count * .5f - .24f);
    const float cy = (y+h)/2;
    const float rail = w-tools;
    line(rail, vertical ? cy-halfRail : y+9, rail,
         vertical ? cy+halfRail : h-9, (s.candidate_text_color & 0xffffffu) | 0x26000000u);
    for (int i=0; i<buttons.count; ++i) {
      const auto action = buttons.actions[i];
      const float x = rail + (vertical ? tools*.5f : (i+.5f)*toolStep);
      const float z = cy + (vertical ? (i+.5f-buttons.count*.5f)*toolStep : 0);
      const auto color = action == PanelCommand::Previous
          ? (s.text_color & 0xffffffu) | 0x63000000u : static_cast<uint32_t>(s.text_color);
      panel::DrawControlGlyph(rt, paint(color), D2D1::Point2F(x, z), action, 1.f);
    }
    if (SUCCEEDED(rt->EndDraw())) return true;
    target_.Reset();
    return false;
  }

 private:
  ComPtr<IDWriteFactory2> write_;
  ComPtr<ID2D1DCRenderTarget> target_;
  std::map<std::pair<std::wstring, float>, ComPtr<IDWriteTextFormat1>> fonts_;
};
}  // namespace weasel::theme_preview
