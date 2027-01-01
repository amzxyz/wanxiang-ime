#pragma once
#include "InlineFontPreview.h"
#include <PanelPalette.h>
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
    const float aux = (std::clamp)(em * .78f, 14.f, 21.f);
    const float pad = (std::clamp)(static_cast<float>(s.margin_x), 6.f, 40.f);
    const float gap = (std::clamp)(static_cast<float>(s.candidate_spacing), 4.f, 48.f);
    const float textHeight = (std::max)({em, label, comment}) * 1.4f;
    const float row = textHeight + (vertical ? gap : 16.f);
    const float header = embedded ? (std::max)(28.f, aux * 1.6f)
                                  : (std::max)(23.f, aux * 1.4f + 4.f);
    const float capTop = embedded ? 0.f : (std::max)(5.f, (34.f - header) * .5f);
    const float code = 2.4f * aux;
    const float capsule = 8.6f * aux;
    const float tools = vertical ? 42.f : (large ? 140.f : 108.f);
    const float readingWidth = large || vertical ? comment * 3.f : 0.f;
    const float cell = label * 1.25f + em + readingWidth + gap + 9.f;
    const float list = vertical ? (std::max)(static_cast<float>(s.min_width), cell + pad * 2)
                                : count * cell + pad * 2;
    const float w = (std::max)(code + capsule + 5.f, list + tools);
    const float y = header + (embedded ? 4.f : 2 * capTop + 1.f);
    const float h = y + (vertical ? count : 1) * row + 6.f;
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
      const auto& family = face.empty() ? s.font_face : face;
      auto& fmt = fonts_[{family, size}];
      if (!fmt) {
        fmt = font_preview::Format(write_.Get(), family, size);
        if (fmt) fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
      }
      if (fmt) rt->DrawText(value.c_str(), static_cast<UINT32>(value.size()), fmt.Get(),
          D2D1::RectF(x, top, x + dx, top + dy), paint(c),
          static_cast<D2D1_DRAW_TEXT_OPTIONS>(D2D1_DRAW_TEXT_OPTIONS_CLIP |
                                             D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT));
    };
    const float radius = (std::max)(0.f, static_cast<float>(s.round_corner_ex));
    const auto body = D2D1::RoundedRect(D2D1::RectF(.5f, embedded ? y : .5f, w-.5f, h-.5f),
                                        radius, radius);
    rt->FillRoundedRectangle(body, paint(s.back_color));
    if (s.border > 0) rt->DrawRoundedRectangle(body, paint(s.border_color));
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
    text(L"ub", 0, capTop, code, header, s.font_face, aux, codeInk);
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
    const float step = vertical ? w - tools : (w - tools) / count;
    const float px = (std::clamp)(static_cast<float>(s.hilite_padding_x), 0.f, pad);
    const float py = (std::clamp)(static_cast<float>(s.hilite_padding_y), 0.f, (row-textHeight)*.5f);
    for (int i = 0; i < count; ++i) {
      const float x = vertical ? 0 : i * step;
      const float top = y + 3 + (vertical ? i * row : 0);
      const float left = x + (vertical ? pad - px : 2.f);
      const float right = x + step - (vertical ? pad - px : 2.f);
      const float inset = (row-textHeight)*.5f - py;
      const float corner = static_cast<float>(s.round_corner);
      const auto box = D2D1::RoundedRect(D2D1::RectF(left, top+inset, right, top+row-inset),
                                         corner, corner);
      rt->FillRoundedRectangle(box, paint(i ? s.candidate_back_color : s.hilited_candidate_back_color));
      if (!i && (s.hilited_mark_color & 0xff000000u)) {
        if (s.mark_text.empty())
          line(left+4, top+row*.21f, left+4, top+row*.79f, s.hilited_mark_color, 3.f);
        else
          text(s.mark_text, left, top, 10, row, s.font_face, aux, s.hilited_mark_color);
      }
      const float origin = left + 8;
      const float number = label * 1.25f;
      text(behavior::FormatLabel(s.label_text_format, std::to_wstring(i+1)),
           origin, top, number, row, s.label_font_face, label,
           i ? s.label_text_color : s.hilited_label_text_color);
      text(words[i], origin + number, top, em+4, row, s.font_face, em,
           i ? s.candidate_text_color : s.hilited_candidate_text_color);
      if (large || vertical)
        text(readings[i], right - readingWidth - 4, top, readingWidth, row,
             s.comment_font_face, comment, i ? s.comment_text_color : s.hilited_comment_text_color);
    }
    const float toolStep = vertical ? (std::min)(36.f, (h-y)/4) : tools/4;
    const float cy = (y+h)/2;
    const float rail = w-tools;
    line(rail, vertical ? cy-toolStep*1.4f : y+9, rail,
         vertical ? cy+toolStep*1.4f : h-9, (s.candidate_text_color & 0xffffffu) | 0x26000000u);
    constexpr PanelCommand actions[] = {PanelCommand::Previous, PanelCommand::Next,
                                        PanelCommand::Emoji, PanelCommand::Expand};
    for (int i=0; i<4; ++i) {
      const float x = rail + (vertical ? tools*.5f : (i+.5f)*toolStep);
      const float z = cy + (vertical ? (i-1.5f)*toolStep : 0);
      const auto color = i ? static_cast<uint32_t>(s.text_color) :
                            (s.text_color & 0xffffffu) | 0x63000000u;
      panel::DrawControlGlyph(rt, paint(color), D2D1::Point2F(x, z), actions[i], 1.f);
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
