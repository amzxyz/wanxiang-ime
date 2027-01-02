// SPDX-License-Identifier: GPL-3.0-only
#include "panel-layout.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace {
using namespace wanxiang::panel;

void check(bool ok, const char *reason) {
    if (!ok) throw std::runtime_error(reason);
}

void checkFrame(const Frame &frame) {
    check(bool(frame.image), "missing image");
    for (const auto &target : frame.targets) {
        const auto r = target.rect;
        check(r.w > 0 && r.h > 0 && r.x >= 0 && r.y >= 0 &&
              r.x + r.w <= frame.width && r.y + r.h <= frame.height,
              "target outside panel");
        check(frame.hit(r.x + r.w / 2, r.y + r.h / 2) == target.command,
              "overlapping hit targets");
    }
}

size_t count(const Frame &f, RimePanelAction action) {
    return std::count_if(f.targets.begin(), f.targets.end(),
                         [=](auto &t) { return t.command.action == action; });
}

void checkCorner(const Frame &f, Rect r, int scale) {
    auto *s = f.image.get();
    auto *data = cairo_image_surface_get_data(s);
    int partial = 0;
    for (int y = r.y * scale; y < (r.y + 10) * scale; ++y) {
        auto *row = reinterpret_cast<const uint32_t *>(data + y * cairo_image_surface_get_stride(s));
        for (int x = r.x * scale; x < (r.x + 10) * scale; ++x) {
            auto alpha = row[x] >> 24;
            if (x == r.x * scale && y == r.y * scale) check(!alpha, "opaque corner");
            if (alpha > 0 && alpha < 255) ++partial;
        }
    }
    check(partial >= 5 * scale, "binary clipping on a rounded edge");
}

void checkInlinePlacement() {
    const Bounds work{0, 0, 1920, 1080};
    const Bounds caret{150, 200, 151, 218};
    const int start = 100;
    for (double scale : {1., 1.25, 1.5, 1.75, 2.}) {
        const auto popup = [&](const Model &m, Bounds r, std::optional<int> left, bool atEnd) {
            auto frame = renderPopup(m, 900, scale, PopupAnchor{work, r, left, atEnd});
            checkFrame(frame);
            return frame;
        };
        Model tip;
        tip.tips = "无效日期";
        auto f = popup(tip, caret, start, true);
        const auto pos = f.window;
        check(!f.body.h && f.targets.empty() && pos.y + pos.h / 2 == 209 &&
              pos.x + f.strip.x * scale > caret.right, "standalone tip not beside N2999");
        check(popup(tip, caret, start, false).window.y > caret.bottom &&
              popup(tip, caret, std::nullopt, true).window.y > caret.bottom,
              "unsafe attachment without a confirmed end");
        const Bounds edge{1890, 200, 1891, 218};
        auto clamped = popup(tip, edge, 1840, true).window;
        check(clamped.y > edge.bottom && clamped.x + clamped.w <= work.right,
              "clamped tip covers the preedit");
        const Bounds bottom{150, 1060, 151, 1078};
        auto above = popup(tip, bottom, start, true).window;
        check(above.y + above.h <= bottom.top, "tip clipped at bottom");

        auto words = preview({});
        words.code.clear();
        for (bool vertical : {false, true}) {
            words.style.vertical = vertical;
            auto plain = words;
            plain.aux.clear();
            const auto bottomOfList = [scale](const Frame &frame) {
                return frame.window.y + int(std::ceil((frame.body.y + frame.body.h) * scale));
            };
            const auto ref = popup(plain, caret, start, true);
            const auto joined = popup(words, caret, start, true);
            check(joined.window.y < caret.bottom && joined.window.x == start &&
                  bottomOfList(joined) == bottomOfList(ref) && ref.window.y >= caret.bottom,
                  "candidate row jumped on a short line");
            for (const auto &frame : {popup(words, caret, std::nullopt, true),
                                      popup(words, caret, caret.left, true),
                                      popup(words, caret, start, false),
                                      popup(words, edge, 1840, true)}) {
                check(bottomOfList(frame) == bottomOfList(ref) && frame.body.y == 0 &&
                      frame.strip.y >= frame.body.h, "unsafe strip moved the list");
            }
            const auto above = popup(words, bottom, start, true);
            check(bottomOfList(above) == bottomOfList(popup(plain, bottom, start, true)),
                  "strip moved the list above the caret");
            const auto wl = renderPopup(words, 900, scale);
            checkFrame(wl);
            check(wl.body.y == 0 && wl.strip.y >= wl.body.h &&
                  count(wl, RIME_PANEL_SELECT_AUX) == 3, "compositor popup shifted the list");
        }
    }
}

void checkPanelPreedit() {
    for (double scale : {1., 1.25, 2.}) {
        auto m = preview({});
        const auto normal = render(m, 840, scale);
        checkFrame(normal);
        const auto code = normal.code;
        check(code.x >= 10 && code.y >= 4 && code.w > 0 && normal.strip.y >= 4 &&
              code.x + code.w + 6 <= normal.strip.x, "preedit inside auxiliary capsule");
        check(!normal.hit(code.x + code.w / 2, code.y + code.h / 2),
              "preedit intercepted as an auxiliary choice");
        m.style.tail = true;
        auto tail = render(m, 840, scale);
        checkFrame(tail);
        check(tail.code.x == code.x && tail.strip.x > normal.strip.x &&
              tail.strip.x + tail.strip.w < tail.body.w, "tail alignment moved the code");
        m.aux.clear();
        auto plain = render(m, 840, scale);
        checkFrame(plain);
        check(!plain.strip.w && plain.code.x == code.x && plain.height == normal.height,
              "empty auxiliary capsule changed panel height");
        m.code.assign(96, 'a');
        m.tips = "无效日期";
        m.caret = m.code.size();
        auto longCode = render(m, 480, scale);
        checkFrame(longCode);
        check(longCode.code.x + longCode.code.w < longCode.strip.x && longCode.width <= 480,
              "long code overlaps a tip");
    }
}

void checkThemeDetails() {
    auto m = preview({});
    auto &appearance = m.style.appearance;
    appearance.palette = Palette{0xffffff, 0, 0, 0, 0, 0, 0,
                                 0xffeeeeee, 0xffee0011, 0, 0xff0022ff};
    const auto pixel = [](const Frame &f, int x, int y) {
        auto *surface = f.image.get();
        cairo_surface_flush(surface);
        auto *row = cairo_image_surface_get_data(surface) + y * cairo_image_surface_get_stride(surface);
        return reinterpret_cast<const uint32_t *>(row)[x];
    };
    for (bool joined : {false, true}) {
        if (!joined) { m.code.clear(); m.aux.clear(); }
        else m = preview(m.style);
        appearance.borderWidth = 1;
        appearance.palette->mark = 0;
        auto plain = render(m, 840, 1);
        const int x = plain.body.w / 2, bottom = plain.body.y + plain.body.h - 1;
        const auto first = std::find_if(plain.targets.begin(), plain.targets.end(), [](const auto &target) {
            return target.command.action == RIME_PANEL_SELECT_MAIN;
        });
        check(first != plain.targets.end(), "missing first candidate");
        const int y = first->rect.y + first->rect.h / 2;
        check(pixel(plain, x, bottom) == 0xffee0011 && pixel(plain, x, bottom - 1) != 0xffee0011,
              "one-pixel panel border");
        check(pixel(plain, 5, y) == 0xff0022ff, "selected candidate outline");
        check(pixel(plain, 9, y) == 0xffeeeeee, "unexpected selection mark");
        appearance.palette->mark = 0xff008833;
        auto marked = render(m, 840, 1);
        check(pixel(marked, 9, y) == 0xff008833, "selection mark ignored");
        appearance.borderWidth = 0;
        auto borderless = render(m, 840, 1);
        check(pixel(borderless, x, bottom) != 0xffee0011 && pixel(borderless, 5, y) != 0xff0022ff,
              "border_width zero still draws an outline");
    }
}

void checkFonts() {
    check(!defaultFontFamily().empty(), "empty automatic font");
    auto m = preview({});
    m.main = {{"Mix 123 中文", "", "", 0}};
    m.aux.clear();
    m.code.clear();
    m.highlight = 1; // Sample ordinary text, without the accent or selection.
    for (double scale : {1., 1.25, 1.5, 2.}) {
        int previousHeight = 0;
        for (int size : {MinFontSize, DefaultFontSize, MaxFontSize}) {
            m.style.font = size;
            auto f = render(m, 800, scale);
            checkFrame(f);
            const auto r = f.targets.front().rect;
            check(r.h > previousHeight, "font size not applied");
            previousHeight = r.h;
            auto *s = f.image.get();
            const auto *data = cairo_image_surface_get_data(s);
            // Morandi paper and ink both have channel spreads below 28.
            // A grayscale glyph mixes those colors without RGB fringes.
            for (int y = (r.y + 2) * scale; y < (r.y + r.h - 2) * scale; ++y) {
                auto *row = reinterpret_cast<const uint32_t *>(data + y * cairo_image_surface_get_stride(s));
                for (int x = (r.x + 6) * scale; x < (r.x + r.w - 6) * scale; ++x) {
                    const auto pixel = row[x];
                    auto [lo, hi] = std::minmax({pixel >> 16 & 255, pixel >> 8 & 255, pixel & 255});
                    check(hi - lo <= 28, "subpixel color on text");
                }
            }
        }
    }
    m.style.family = "Wanxiang missing font";
    checkFrame(render(m, 450, 1.25));
}
} // namespace

static void checkControls() {
    auto m = preview({});
    m.previous = true;
    const auto defaults = render(m, 840, 1);
    check(!count(defaults, RIME_PANEL_PREVIOUS) && !count(defaults, RIME_PANEL_NEXT) &&
          count(defaults, RIME_PANEL_EMOJI) && count(defaults, RIME_PANEL_EXPAND), "default controls");
    for (bool paging : {false, true}) {
        for (bool emoji : {false, true}) {
            m.style.showPaging = paging;
            m.style.showEmojiButton = emoji;
            for (bool vertical : {false, true}) {
                m.style.vertical = vertical;
                auto frame = render(m, 840, 1.25);
                checkFrame(frame);
                check(count(frame, RIME_PANEL_PREVIOUS) == paging && count(frame, RIME_PANEL_NEXT) == paging &&
                      count(frame, RIME_PANEL_EMOJI) == emoji && count(frame, RIME_PANEL_EXPAND) == 1,
                      "button visibility and hit regions");
                if (!vertical)
                    check(frame.body.w == defaults.body.w + (paging ? 62 : 0) - (emoji ? 0 : 31),
                          "hidden buttons must not reserve width");
            }
        }
    }
    m.style.showPaging = m.style.showEmojiButton = false;
    m.expanded = true;
    check(count(render(m, 840, 1), RIME_PANEL_COLLAPSE), "collapse missing");
    m.emoji = true;
    check(count(render(m, 840, 1), RIME_PANEL_EMOJI), "library exit missing");
}

int main() {
    checkControls();
    checkFonts();
    checkThemeDetails();
    checkPanelPreedit();
    checkInlinePlacement();
    for (int theme = 0; theme < 6; ++theme) {
        for (int scale : {1, 2}) {
            auto m = preview({theme});
            m.style.showPaging = true;
            m.code.clear();
            auto f = render(m, 840, scale, 35);
            checkFrame(f);
            checkCorner(f, f.strip, scale);
            checkCorner(f, f.body, scale);
            check(f.strip.x >= 35 && !f.hit(14, 9), "inline editor obstructed");
            check(count(f, RIME_PANEL_SELECT_AUX) == 3 && count(f, RIME_PANEL_SELECT_MAIN) == 6,
                  "changed candidate counts");
            check(!count(f, RIME_PANEL_PREVIOUS) && count(f, RIME_PANEL_NEXT), "paging");
            m.style.tail = true;
            auto tail = render(m, 840, scale, 35);
            checkFrame(tail);
            check(f.strip.h == f.body.y && f.strip.x + f.strip.w == f.body.w,
                  "shared edge between the strip and main row");
            check(tail.strip.x >= f.strip.x && tail.strip.x + tail.strip.w == tail.width &&
                  tail.targets.front().rect.w == f.targets.front().rect.w, "tail alignment");
            auto *image = f.image.get();
            const auto alpha = [=](int x, int y) {
                auto *row = cairo_image_surface_get_data(image) +
                            y * scale * cairo_image_surface_get_stride(image);
                return reinterpret_cast<const uint32_t *>(row)[x * scale] >> 24;
            };
            check(!alpha(f.strip.x + 2, 3) && alpha(f.strip.x + 2, f.strip.h / 2) > 240,
                  "semicircular leading edge");
            check(alpha(f.width - 5, f.body.y - 1) > 240 && alpha(f.width - 5, f.body.y) > 240,
                  "transparent seam at right edge");
            m.style.vertical = true;
            auto v = render(m, 840, scale);
            checkFrame(v);
            check(v.body.h > f.body.h, "vertical candidates");
        }
    }

    RimePanelSnapshot snapshot{};
    RimePanelItem item{};
    item.index = 17;
    item.label = "6";
    item.text = "candidate";
    item.comment = "";
    item.capabilities = RIME_PANEL_SELECTABLE;
    snapshot.columns = 6;
    snapshot.highlighted = 17;
    snapshot.page_start = 12;
    snapshot.num_candidates = 1;
    snapshot.candidates = &item;
    RimePanelTip tip{};
    tip.text = "read only";
    snapshot.num_tips = 1;
    snapshot.tips = &tip;
    auto model = Model::copy(snapshot, {});
    model.style.showPaging = true;
    auto f = render(model, 480, 1.25);
    checkFrame(f);
    check(!f.hit(23, 9) && count(f, RIME_PANEL_PREVIOUS), "tip or first page routing");
    check(f.hit(12, f.body.y + 10) == Command{RIME_PANEL_SELECT_MAIN, 17},
          "lost absolute index");
    model.forget = 17;
    f = render(model, 480, 1);
    checkFrame(f);
    check(f.hit(46, 10) == Command{RIME_PANEL_SELECT_MAIN, 17, true}, "forget confirmation");

    model.forget.reset();
    model.tips.clear();
    model.emoji = true;
    model.groups = {"脸", "手", "动物", "食物"};
    model.columns = 8;
    model.main.resize(17, model.main.front());
    auto grid = render(model, 680, 1);
    checkFrame(grid);
    check(count(grid, RIME_PANEL_EMOJI_GROUP) == 4 && count(grid, RIME_PANEL_SELECT_MAIN) == 17,
          "emoji navigation");
    model.main.resize(1);
    auto last = render(model, 680, 1);
    checkFrame(last);
    check(grid.body.w == last.body.w && !last.hit(last.body.w - 15, 12),
          "partial last row of emoji");
    check(!render(model, 100, 1).image && !render({}, 800, 1).image, "fallback");
}
