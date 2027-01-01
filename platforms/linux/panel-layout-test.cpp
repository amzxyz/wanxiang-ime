// SPDX-License-Identifier: GPL-3.0-only
#include "panel-layout.h"

#include <algorithm>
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
} // namespace

int main() {
    for (int theme = 0; theme < 6; ++theme) {
        for (int scale : {1, 2}) {
            auto m = preview({theme});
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
