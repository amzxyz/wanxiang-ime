// SPDX-License-Identifier: GPL-3.0-only
#include <PanelWire.h>
#include <PanelGeometry.h>
#include <cassert>
#ifdef _WIN32
#include <PanelRegion.h>
#include <PanelPalette.h>
#include <KeyEvent.h>
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "d2d1.lib")
#endif

#ifdef _WIN32
static void TestCapsuleColors() {
  struct Style {
    unsigned back_color = 0xffffffffu, hilited_candidate_back_color = 0xff000000u;
    unsigned hilited_mark_color = 0xffffffffu, hilited_candidate_text_color = 0xffffffffu;
    unsigned candidate_text_color = 0xff000000u, text_color = 0xff000000u;
    unsigned auxiliary_back_color = 0, auxiliary_text_color = 0, auxiliary_mark_color = 0;
  } s;
  using weasel::panel::CapsuleColors;
  const auto original = CapsuleColors(s);
  assert(original.ink == 0xff000000u && original.arrow == original.ink);
  assert(static_cast<int>(original.stops[0].color.r * 255 + .5f) == 213);
  s.auxiliary_back_color = 0xffe0f0d0u;
  const auto tint = CapsuleColors(s);
  assert(tint.stops[0].color.g > tint.stops[0].color.r);
  assert(tint.stops[3].color.r > tint.stops[0].color.r);
  assert(tint.ink == original.ink && tint.arrow == original.arrow);
  s.auxiliary_text_color = 0xff302010u;
  assert(CapsuleColors(s).ink == s.auxiliary_text_color);
  s.auxiliary_mark_color = 0xff504020u;
  const auto edited = CapsuleColors(s);
  assert(edited.arrow == s.auxiliary_mark_color && edited.accent == original.accent);
  assert(edited.ink == s.auxiliary_text_color);
  s.auxiliary_text_color = s.auxiliary_mark_color = 0xffffffffu;
  const auto guarded = CapsuleColors(s);
  assert(guarded.ink == original.ink && guarded.arrow == original.arrow);
  s.auxiliary_back_color = s.auxiliary_text_color = s.auxiliary_mark_color = 0;
  assert(CapsuleColors(s).stops[0].color.r == original.stops[0].color.r);
}
#endif

int main() {
#ifdef _WIN32
  TestCapsuleColors();
#endif
  using namespace weasel;
  for (bool paging : {false, true}) {
    for (bool emoji : {false, true}) {
      for (bool expanded : {false, true}) {
        const PanelButtons buttons(paging, emoji, expanded);
        int n = 0;
        if (paging) {
          assert(buttons.actions[n++] == PanelCommand::Previous);
          assert(buttons.actions[n++] == PanelCommand::Next);
        }
        if (emoji) assert(buttons.actions[n++] == PanelCommand::Emoji);
        assert(buttons.actions[n++] == (expanded ? PanelCommand::Collapse : PanelCommand::Expand));
        assert(n == buttons.count);
      }
    }
  }
  static_assert(panel::AuxiliaryPoints(18) == 12);
  static_assert(panel::AuxiliaryPoints(22) == 15);
  static_assert(panel::AuxiliaryPoints(6) <= 6);
  const auto line = panel::CandidateLineHeight(13 * 4.f / 3.f);
  assert(line == 21);
  const auto horizontal = panel::PreviewRows(1, line, 15, 8, 5, true);
  assert(horizontal.firstTop == 3 && horizontal.height == 37 && horizontal.highlightHeight == 31);
  const auto column = panel::PreviewRows(5, line, 16, 10, 6, false);
  assert(column.firstTop == 4 && column.pitch == 37);
  assert(column.height - column.firstTop - 4 * column.pitch - column.highlightHeight == 4);
  const auto tight = panel::PreviewRows(1, line, 0, 0, 5, false);
  assert(tight.firstTop == 3 && tight.height == tight.highlightHeight + 3);
  assert(panel::PreviewRows(1, line, 0, 0, 5, true).firstTop == 0);
  constexpr auto narrow = panel::CompactHeader(21, 23, 34, 5, false);
  static_assert(narrow.height == 34 && narrow.codeTop == 6 && narrow.capsuleTop == 5);
  for (int dpi : {96, 120, 144, 168, 192, 288}) {
    const int pad = 5 * dpi / 96;
    for (int code : {16, 24, 48, 96}) {
      const int text = code * dpi / 96, cap = 23 * dpi / 96;
      for (bool stacked : {false, true}) {
        const auto band = panel::CompactHeader(text, cap, 34 * dpi / 96, pad, stacked);
        assert(band.codeTop >= pad && band.capsuleTop >= pad);
        assert(band.height >= band.codeTop + text + pad);
        assert(band.height >= band.capsuleTop + cap + pad);
        if (stacked) assert(band.capsuleTop >= band.codeTop + text + pad);
        else assert(std::abs(2 * (band.codeTop - band.capsuleTop) + text - cap) <= 1);
      }
    }
  }
  struct Bounds { long left, top, right, bottom; };
  for (int dpi : {96, 120, 144, 168, 192, 288}) {
    const int header = 27 * dpi / 96;
    for (int padding : {0, 2, 17}) {
      const int plain = panel::InlineTop(250, padding, 0);
      for (int gap : {0, 2 * dpi / 96, 4 * dpi / 96, 25}) {
        const int joined = panel::InlineTop(250, padding, header, gap);
        assert(joined + padding + header + gap == plain + padding);
      }
    }
  }
  {
    const Bounds work{-1920, 0, 0, 1040};
    const Bounds caret{-110, 570, -109, 592};
    const auto view = panel::EditorArea(work, Bounds{-770, 100, -90, 600}, caret);
    assert(panel::ClampLeft(work, view, 470, -116) == -560);
    assert(panel::ClampLeft(work, view, 470, -900) == -770);
    assert(panel::ClampLeft(work, view, 680, -116) == -770);
    assert(panel::ClampLeft(work, view, 720, -116) == -720);
    // Even though there is space on the screen below the document, flip
    // above its final line. Keep the row anchored when the shelf changes.
    for (int height : {48, 76, 200}) {
      const auto last = panel::PlaceVertically(work, view, height, 592, 564 - height, false);
      assert(last.above && last.top + height == 564);
      const auto first = panel::PlaceVertically(work, view, height, 124, 94 - height, true);
      assert(!first.above && first.top == 124);
    }
    const Bounds field{-700, 565, -90, 598};
    const auto outside = panel::PlaceVertically(work, field, 80, 592, 484, false);
    assert(!outside.above && outside.top == 592);
    assert(panel::ClampLeft(work, field, 450, -115) == -540);
    assert(panel::EditorArea(work, Bounds{}, caret).left == work.left);
    assert(panel::EditorArea(work, Bounds{-850, 0, -500, 900}, caret).right == 0);
    const auto clipped = panel::EditorArea(work, Bounds{-420, 110, 170, 1200}, caret);
    assert(clipped.right == work.right && clipped.bottom == work.bottom);
    // A live window resize shouldn't leave the panel at its old X position.
    for (int width = 800; width >= 300; --width) {
      const Bounds resized{-900, 50, -900 + width, 700};
      const int x = panel::ClampLeft(work, resized, 300, -625);
      assert(x >= resized.left && x + 300 <= resized.right);
    }
  }
  for (int scale : {1, 2, 3}) {
    const Bounds first{-400, 50, -400 + 10 * scale, 50 + 20 * scale};
    Bounds full = first;
    full.right += 23 * scale;
    const int end = panel::InlineAdvance(first, full);
    assert(end == 33 * scale);
    const int padding = 12 * scale;
    const Bounds monitor{-1200, 0, 1200, 900};
    const Bounds field{first.left, 0, 1200, 800};
    const int right = padding + 220 * scale;
    const int x = panel::InlineWindowLeft(monitor, field, first.left, padding, right, right);
    assert(x + padding == first.left);
    assert(panel::InlineWindowLeft(monitor, field, first.left, 0, 220 * scale, 0) == first.left);
    // Clamp to the furthest visible edge, even when a following strip
    // extends past a short list. Shadows can fall outside the text field.
    const int tail = right + 35 * scale;
    assert(panel::InlineWindowLeft(monitor, field, 1195, padding, right, tail) + tail == field.right);
    assert(panel::InlineWindowLeft(monitor, field, 1195, padding, right, 0) + right == field.right);
    const int y = first.bottom - 28 * scale;
    const int gap = 8 * scale;
    const int follow = padding + end + gap;
    // A compact tail, a following strip, and the same positions on a
    // secondary monitor all leave the entire input range unobstructed.
    assert(panel::CanAttach(end, first.left, gap, x, y, 82 * scale, follow, 0, 500));
    assert(panel::CanAttach(end, first.left, gap, x, y, 82 * scale, follow + 50, 0, 500));
    assert(!panel::CanAttach(end, first.left, gap, x - 1, y, 82 * scale, follow, 0, 500));
    assert(!panel::CanAttach(end, first.left, gap, x, y, 82 * scale, follow, 0, 95));
    assert(!panel::CanAttach(end, first.left, gap, x, -1, 82 * scale, follow, 0, 500));
    assert(!panel::CanAttach(0, first.left, gap, x, y, 82 * scale, follow, 0, 500));
    full.bottom += 20 * scale;
    assert(panel::InlineAdvance(first, full) == 0);  // wrapped
    full = first;
    full.left = full.right;  // empty selection at the moving caret
    assert(panel::InlineAdvance(first, full) == 0);
  }
  static_assert(panel::TailShift(false, 700, 450) == 0);
  static_assert(panel::TailShift(true, 700, 450) == 250);
  static_assert(panel::TailShift(true, 400, 450) == 0);
#ifdef _WIN32
  // Exercise the actual TSF converter with and without a preceding Alt-down.
  {
    BYTE state[256]{};
    KeyEvent key;
    const KeyInfo systemKey(1u << 29);
    assert(!IsLeftAltDigit('1', 0, state));
    assert(IsLeftAltDigit('1', systemKey, state));
    assert(ConvertKeyEvent('1', systemKey, state, key));
    assert(key.keycode == '1' && key.mask == ibus::ALT_MASK);
    assert(!IsLeftAltDigit('1', (1u << 29) | (1u << 31), state));
    assert(!IsLeftAltDigit(VK_NUMPAD1, systemKey, state));
    assert(ConvertKeyEvent(VK_MENU, 0, state, key) && key.keycode == ibus::Alt_L);
    assert(ConvertKeyEvent(VK_MENU, 1u << 24, state, key) && key.keycode == ibus::Alt_R);
    state[VK_LMENU] = 0x80;
    assert(IsLeftAltDigit('0', 0, state));
    for (int mod : {VK_RMENU, VK_CONTROL, VK_SHIFT, VK_LWIN, VK_RWIN}) {
      state[mod] = 0x80;
      assert(!IsLeftAltDigit('1', systemKey, state));
      state[mod] = 0;
    }
  }
  Microsoft::WRL::ComPtr<ID2D1Factory> factory;
  assert(SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,
                                    factory.GetAddressOf())));
  for (int height : {54, 270}) {  // horizontal row and vertical list
    const RECT body{0, 28, 600, 28 + height};
    for (int left : {54, 320}) {  // follow composition and compact end
      const RECT shelf{left, 0, 600, 28};
      Microsoft::WRL::ComPtr<ID2D1PathGeometry> outline;
      assert(SUCCEEDED(panel::CreateOutline(factory.Get(), shelf, body, 12, .5f, outline)));
      const auto inside = [&](float x, float y) {
        BOOL hit = FALSE;
        assert(SUCCEEDED(outline->FillContainsPoint({x, y}, nullptr, .05f, &hit)));
        return hit != FALSE;
      };
      assert(!inside(left + 1.f, 1.f) && inside(left + 1.f, 14.5f));
      assert(!inside(left + 2.f, 5.f) && inside(left + 5.f, 5.f));
      assert(inside(595, 28) && inside(25, 33) && !inside(25, 25));
      HRGN shape = panel::CreateRegion(shelf, body, 12);
      assert(shape);
      for (int y = 0; y < 28; ++y)
        for (int x = left; x < left + 16; ++x)
          if (inside(x + .5f, y + .5f))
            assert(PtInRegion(shape, x, y));
      assert(!PtInRegion(shape, left - 1, 14));  // editor receives the click
      assert(!PtInRegion(shape, left, 0));       // rounded entry
      assert(PtInRegion(shape, left + 9, 14));   // marker
      assert(PtInRegion(shape, left + 60, 14));  // auxiliary candidate
      assert(PtInRegion(shape, 598, 27) && PtInRegion(shape, 598, 28));
      assert(PtInRegion(shape, 20, 48));         // main candidate
      assert(!PtInRegion(shape, 20, 29 + height));
      DeleteObject(shape);
    }
  }
  HRGN tip = panel::CreateRegion({54, 0, 204, 28}, {0, 28, 204, 28}, 0);
  assert(tip && PtInRegion(tip, 80, 14) && !PtInRegion(tip, 80, 30));
  DeleteObject(tip);
  // A long auxiliary strip must not create a wide, clickable blank list.
  HRGN split = panel::CreateRegion({60, 0, 330, 28}, {0, 32, 146, 240}, 10);
  assert(split && PtInRegion(split, 300, 14) && PtInRegion(split, 78, 60));
  assert(!PtInRegion(split, 30, 14) && !PtInRegion(split, 78, 30));
  assert(!PtInRegion(split, 300, 60));
  DeleteObject(split);
  // A fallback strip below the list must keep its own rounded hit region.
  HRGN below = panel::CreateRegion({60, 56, 330, 84}, {0, 0, 146, 54}, 10);
  assert(below && PtInRegion(below, 78, 25) && PtInRegion(below, 300, 70));
  assert(!PtInRegion(below, 78, 55) && !PtInRegion(below, 60, 56));
  assert(!PtInRegion(below, 300, 25) && !PtInRegion(below, 30, 70));
  DeleteObject(below);
  // A horizontal list can extend past both ends of the independent strip.
  for (int left : {64, 440}) {
    HRGN row = panel::CreateRegion({left, 0, left + 200, 28}, {0, 32, 640, 86}, 10);
    assert(row && PtInRegion(row, left + 60, 14));
    assert(!PtInRegion(row, left - 1, 14) && !PtInRegion(row, left + 201, 14));
    assert(!PtInRegion(row, left + 60, 30));
    assert(PtInRegion(row, 22, 55) && PtInRegion(row, 615, 55));
    DeleteObject(row);
  }
#endif
  PanelData p;
  p.revision = (uint64_t{1} << 46) + 7;
  p.columns = 5;
  p.first = 15;
  p.focused = p.expanded = p.align_end = true;
  p.tips = L"无效日期\n\"a\\n\". =\r";
  p.auxiliary = {{L"👨‍👩‍👧‍👦", L"1", L"家庭", 0}, {L"a b", L"2", L"\\", 1}};
  const auto wire = EncodePanel(p);
  assert(wire.find_first_of(L"\r\n") == std::wstring::npos);
  const auto q = DecodePanel(wire);
  assert(q.revision == p.revision && q.focused && q.expanded && q.align_end);
  assert(q.first == 15 && q.columns == 5 && q.tips == p.tips);
  assert(q.auxiliary.size() == 2 && q.auxiliary[0].text == p.auxiliary[0].text);
  assert(q.auxiliary[1].comment == L"\\" && q.auxiliary[1].index == 1);
  assert(!DecodePanel(wire.substr(0, wire.size() - 1)).revision);
  assert(!DecodePanel(wire + L" corrupt").revision);
  PanelRequest out;
  // The TSF preserved key may arrive without an Alt down event. Resolve
  // against the visible revision and item index, never the Chinese menu.
  auto keys = q;
  keys.focused = false;
  keys.auxiliary[0].index = 15;
  assert(keys.numbered_slots() == 2);
  assert(keys.auxiliary_shortcut('1', out) && out.index == 15);
  assert(out.command == PanelCommand::Auxiliary && out.revision == q.revision);
  assert(keys.auxiliary_shortcut('2', out) && out.index == 1);
  assert(!keys.auxiliary_shortcut('3', out));
  assert(!keys.auxiliary_shortcut('0', out));
  assert(!keys.auxiliary_shortcut(0x61, out)); // numpad 1
  keys.auxiliary[0].label.clear();
  assert(!keys.auxiliary_shortcut('1', out));
  keys.auxiliary.clear();
  for (size_t i = 0; i < 10; ++i)
    keys.auxiliary.push_back({L"x", std::to_wstring((i + 1) % 10), L"", i});
  assert(keys.auxiliary_shortcut('0', out) && out.index == 9);
  keys.emoji = true;
  assert(!keys.auxiliary_shortcut('1', out));
  keys.emoji = false;
  keys.revision = 0;
  assert(!keys.auxiliary_shortcut('1', out));
  assert(DecodePanelRequest(EncodePanelRequest({p.revision, PanelCommand::Select, 27}), out));
  assert(out.revision == p.revision && out.index == 27 && out.command == PanelCommand::Select);
  p.auxiliary.clear();
  p.emoji = true;
  p.focused = false;
  p.emoji_group = 1;
  p.emoji_groups = {L"笑脸", L"手势", L"旗帜", L"组合 \"a\""};
  const auto groups = EncodePanel(p);
  const auto library = DecodePanel(groups);
  assert(library.emoji && library.expanded && library.auxiliary.empty());
  assert(library.emoji_group == 1 && library.emoji_groups == p.emoji_groups);
  assert(!DecodePanel(groups.substr(0, groups.size() - 1)).revision);
  p.emoji_group = p.emoji_groups.size();
  assert(!DecodePanel(EncodePanel(p)).revision);
  assert(DecodePanelRequest(EncodePanelRequest(
      {p.revision, PanelCommand::EmojiGroup, 13}), out));
  assert(out.command == PanelCommand::EmojiGroup && out.index == 13);
  assert(!DecodePanelRequest(L"1 0 0 0", out));
  assert(!DecodePanelRequest(L"1 1 999 0", out));
  assert(!DecodePanelRequest(L"1 1 1 0 extra", out));
}
