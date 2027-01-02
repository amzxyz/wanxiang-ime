// SPDX-License-Identifier: GPL-3.0-only
#include "panel-layout.h"
#include "PanelGeometry.h"
#include "WanxiangColorValue.h"
#include <yaml-cpp/yaml.h>

#include <pango/pangocairo.h>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>

namespace wanxiang::panel {
namespace {
constexpr const char *themeIds[] = {
#include "wanxiang-theme-ids.inc"
};
constexpr Palette palettes[] = {
#include "wanxiang-palettes.inc"
};

void color(cairo_t *c, int rgb, double opacity = 1) {
    cairo_set_source_rgba(c, (rgb >> 16) / 255., (rgb >> 8 & 255) / 255.,
                          (rgb & 255) / 255., opacity);
}

void rounded(cairo_t *c, Rect a, double radius) {
    const double r = std::min({radius, (a.w - 1) / 2., (a.h - 1) / 2.});
    const double q = std::numbers::pi / 2;
    const double x = a.x + .5, y = a.y + .5, w = a.w - 1, h = a.h - 1;
    cairo_new_sub_path(c);
    cairo_arc(c, x + w - r, y + r, r, -q, 0);
    cairo_arc(c, x + w - r, y + h - r, r, 0, q);
    cairo_arc(c, x + r, y + h - r, r, q, q * 2);
    cairo_arc(c, x + r, y + r, r, q * 2, q * 3);
    cairo_close_path(c);
}

void line(cairo_t *c, double x, double y, double u, double v, double width) {
    cairo_set_line_width(c, width);
    cairo_move_to(c, x, y);
    cairo_line_to(c, u, v);
    cairo_stroke(c);
}

// One path avoids overlapping antialiased outlines along the shared edge.
// The half-circle leaves the inline text and its caret outside the window.
void joinedOutline(cairo_t *c, const Frame &f, int radiusSetting) {
    const auto r = std::min<double>(radiusSetting, f.body.h / 2.);
    const double q = std::numbers::pi / 2;
    const double radius = f.strip.h / 2.;
    const double right = f.width - .5, bottom = f.height - .5;
    cairo_new_sub_path(c);
    cairo_arc(c, f.strip.x + .5 + radius, .5 + radius, radius, q, 3 * q);
    cairo_arc(c, right - r, .5 + r, r, -q, 0);
    cairo_arc(c, right - r, bottom - r, r, 0, q);
    cairo_arc(c, .5 + r, bottom - r, r, q, 2 * q);
    cairo_arc(c, .5 + r, f.body.y + .5 + r, r, 2 * q, 3 * q);
    cairo_close_path(c);
}

void background(cairo_t *c, const Frame &f, const Palette &p, int radius) {
    const auto r = f.strip;
    const bool joined = r.h && f.body.h && f.body.y == r.h;
    if (joined) {
        joinedOutline(c, f, radius);
        cairo_save(c);
        cairo_clip(c);
        color(c, p.bg);
        cairo_paint(c);
    } else if (f.body.h) {
        rounded(c, f.body, radius);
        color(c, p.bg);
        cairo_fill_preserve(c);
        color(c, p.muted, .24);
        cairo_set_line_width(c, 1);
        cairo_stroke(c);
    }
    if (!r.h) return;
    if (joined)
        cairo_rectangle(c, r.x, 0, r.w, r.h);
    else
        rounded(c, r, r.h / 2.);
    auto *gradient = cairo_pattern_create_linear(r.x, 0, r.x + r.w, 0);
    for (int stop : {0, 1}) {
        const int rgb = stop ? p.bg : p.selected;
        cairo_pattern_add_color_stop_rgb(gradient, stop, (rgb >> 16) / 255.,
                                          (rgb >> 8 & 255) / 255., (rgb & 255) / 255.);
    }
    cairo_set_source(c, gradient);
    cairo_pattern_destroy(gradient);
    if (joined) {
        cairo_fill(c);
        cairo_restore(c);
        color(c, p.muted, .20);
        line(c, r.x + r.h / 2., r.h + .5, f.width - 10, r.h + .5, 1);
        joinedOutline(c, f, radius);
        color(c, p.muted, .24);
    } else {
        cairo_fill_preserve(c);
        color(c, p.accent, .19);
    }
    cairo_set_line_width(c, 1);
    cairo_stroke(c);
}

class Text {
    PangoLayout *layout;
    PangoFontDescription *font = pango_font_description_new();
    double scale;
public:
    Text(cairo_t *c, const std::string &family, double scale)
        : layout(pango_cairo_create_layout(c)), scale(scale) {
        // The compositor may move this ARGB surface onto another display.
        // Do not bake a particular LCD subpixel order into its glyphs.
        auto *options = cairo_font_options_create();
        cairo_font_options_set_antialias(options, CAIRO_ANTIALIAS_GRAY);
        pango_cairo_context_set_font_options(pango_layout_get_context(layout), options);
        cairo_font_options_destroy(options);
        pango_font_description_set_family(font, (family.empty() ? defaultFontFamily() : family).c_str());
        pango_layout_set_single_paragraph_mode(layout, true);
        pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
    }
    ~Text() { g_object_unref(layout); pango_font_description_free(font); }
    int measure(const std::string &s, int size, int limit = -1) {
        if (s.empty()) return 0;
        pango_font_description_set_absolute_size(font, size * PANGO_SCALE);
        pango_layout_set_font_description(layout, font);
        pango_layout_set_width(layout, limit < 0 ? -1 : limit * PANGO_SCALE);
        pango_layout_set_text(layout, s.c_str(), -1);
        int w;
        pango_layout_get_pixel_size(layout, &w, nullptr);
        return w;
    }
    void draw(cairo_t *c, Rect box, const std::string &s, int size, int ink,
              bool center = false, int cursor = -1) {
        if (box.w <= 0 || s.empty()) return;
        const int w = measure(s, size, box.w);
        int h;
        pango_layout_get_pixel_size(layout, nullptr, &h);
        const auto snap = [this](double v) { return std::round(v * scale) / scale; };
        const double x = snap(box.x + (center ? (box.w - w) / 2. : 0));
        cairo_save(c);
        cairo_rectangle(c, box.x, box.y, box.w, box.h);
        cairo_clip(c);
        color(c, ink);
        cairo_move_to(c, x, snap(box.y + (box.h - h) / 2.));
        pango_cairo_show_layout(c, layout);
        if (cursor >= 0 && size_t(cursor) <= s.size()) {
            PangoRectangle pos{};
            pango_layout_get_cursor_pos(layout, cursor, &pos, nullptr);
            const auto cx = std::min(x + pos.x / double(PANGO_SCALE) + .5, box.x + box.w - 1.);
            line(c, cx, box.y + 4, cx, box.y + box.h - 4, 1.3);
        }
        cairo_restore(c);
    }
};

void icon(cairo_t *c, RimePanelAction a, Rect r, int ink, bool enabled, bool open) {
    const double x = r.x + r.w / 2., y = r.y + r.h / 2.;
    color(c, ink, enabled ? 1 : .24);
    if (a == RIME_PANEL_EMOJI) {
        cairo_arc(c, x, y, 9, 0, 2 * std::numbers::pi);
        cairo_set_line_width(c, 1.6);
        cairo_stroke(c);
        for (int d : {-3, 3}) line(c, x + d, y - 2, x + d, y - 1, 1.9);
        cairo_arc(c, x, y, 4.5, .48, std::numbers::pi - .48);
        cairo_stroke(c);
        if (open) line(c, x - 5, y + 12, x + 5, y + 12, 2);
        return;
    }
    if (a == RIME_PANEL_EXPAND || a == RIME_PANEL_COLLAPSE) {
        const int d = a == RIME_PANEL_EXPAND ? 1 : -1;
        line(c, x - 5, y - d * 2, x, y + d * 3, 1.8);
        line(c, x, y + d * 3, x + 5, y - d * 2, 1.8);
    } else {
        const int d = a == RIME_PANEL_PREVIOUS || a == RIME_PANEL_FOCUS_MAIN ? -1 : 1;
        line(c, x - d * 2, y - 5, x + d * 3, y, 1.8);
        line(c, x + d * 3, y, x - d * 2, y + 5, 1.8);
    }
}

// Cap long entries first so a long comment cannot squeeze out a short word.
void fit(std::vector<int> &widths, int space) {
    auto sorted = widths;
    std::sort(sorted.begin(), sorted.end());
    int n = sorted.size();
    for (auto w : sorted) {
        if (w > space / n) {
            for (int &v : widths) v = std::min(v, space / n);
            return;
        }
        space -= w;
        --n;
    }
}
int sum(const std::vector<int> &v) { return std::accumulate(v.begin(), v.end(), 0); }
} // namespace

const std::string &defaultFontFamily() {
    // Pick the system's Chinese sans family for digits and Latin text too.
    // Keep normal Pango fallback for missing characters and emoji.
    auto *map = pango_cairo_font_map_get_default();
    const auto serial = pango_font_map_get_serial(map);
    static thread_local unsigned lastSerial = 0;
    static thread_local std::string family;
    if (!family.empty() && serial == lastSerial) return family;
    family = "sans-serif";
    lastSerial = serial;
    auto *context = pango_font_map_create_context(map);
    auto *desc = pango_font_description_from_string("sans-serif 12");
    auto *set = pango_context_load_fontset(context, desc, pango_language_from_string("zh-cn"));
    if (set) {
        if (auto *font = pango_fontset_get_font(set, U'中')) {
            if (pango_font_has_char(font, U'中') && pango_font_has_char(font, U'1') &&
                pango_font_has_char(font, U'A')) {
                auto *match = pango_font_describe(font);
                if (const char *name = pango_font_description_get_family(match)) family = name;
                pango_font_description_free(match);
            }
            g_object_unref(font);
        }
        g_object_unref(set);
    }
    pango_font_description_free(desc);
    g_object_unref(context);
    return family;
}

Appearance loadAppearance(const std::string &directory, int index, bool preview) {
    if (directory.empty() || index < 0 || size_t(index) >= std::size(themeIds)) return {};
    try {
        auto doc = YAML::LoadFile(directory + "/build/wanxiang_ime.yaml");
        const auto platform = doc["platform"]["linux"]["style"];
        const auto common = doc["style"];
        const auto selected = platform.IsMap() ? platform["color_scheme"].as<std::string>("") : "";
        const auto id = preview ? themeIds[index] :
            selected.empty() ? common["color_scheme"].as<std::string>(themeIds[index]) : selected;
        auto theme = doc["preset_color_schemes"][id];
        if (!theme.IsMap()) return {};
        const auto local = theme["style"];
        Appearance result;
        auto colors = palettes[index];
        const auto format = theme["color_format"].as<std::string>("abgr");
        auto read = [&](const char *key, int &rgb) {
            unsigned value = 0;
            const auto order = format == "argb" || format == "rgb" ? weasel::COLOR_ARGB :
                               format == "rgba" ? weasel::COLOR_RGBA : weasel::COLOR_ABGR;
            if (weasel::ParseColorValue(theme[key].as<std::string>(""), order, &value))
                rgb = weasel::ARGB2ABGR(value) & 0xffffff;
        };
        read("back_color", colors.bg);
        read("text_color", colors.ink);
        read("candidate_text_color", colors.ink);
        read("comment_text_color", colors.muted);
        read("hilited_candidate_back_color", colors.selected);
        read("hilited_candidate_text_color", colors.activeInk);
        read("hilited_comment_text_color", colors.activeMuted);
        read("hilited_mark_color", colors.accent);
        result.palette = colors;
        for (const auto &style : {common, local, platform}) {
            if (!style.IsDefined() || !style.IsMap()) continue;
            auto size = [&](const char *key, int &px) {
                const double pt = style[key].as<double>(-1);
                if (std::isfinite(pt) && pt >= 0)
                    px = pt == 0 ? 0 : int(std::round(std::clamp(pt * 4 / 3, 8., 40.)));
            };
            const auto percent = style["vertical_width_percent"].as<double>(0);
            if (percent >= 100 && percent <= 200) result.verticalWidthPercent = int(std::round(percent));
            size("label_font_point", result.label);
            size("comment_font_point", result.comment);
            const auto layout = style["layout"];
            if (!layout.IsDefined() || !layout.IsMap()) continue;
            result.radius = std::clamp(layout["corner_radius"].as<int>(result.radius), 0, 32);
            result.highlightRadius = std::clamp(layout["round_corner"].as<int>(result.highlightRadius), 0, 32);
        }
        return result;
    } catch (const YAML::Exception &) { return {}; }
}

Model Model::copy(const RimePanelSnapshot &s, Style style) {
    Model m;
    m.style = style;
    m.columns = std::max<size_t>(1, s.columns);
    m.highlight = s.highlighted;
    m.previous = s.page_start > 0;
    m.next = s.has_next;
    m.expanded = s.expanded;
    m.expandable = s.can_expand;
    m.focused = s.auxiliary_focus;
    m.emoji = s.emoji_open;
    if (m.emoji && RIME_STRUCT_HAS_MEMBER(s, s.emoji_groups)) {
        m.group = s.emoji_group;
        m.previous |= m.group != 0;
        for (size_t i = 0; i < s.num_emoji_groups; ++i)
            m.groups.emplace_back(s.emoji_groups[i]);
    }
    for (size_t i = 0; i < s.num_candidates; ++i) {
        auto &w = s.candidates[i];
        m.main.push_back({w.text, !m.focused && w.index / m.columns == s.highlighted / m.columns
                           ? w.label : "", w.comment, w.index, bool(w.capabilities & RIME_PANEL_SELECTABLE)});
    }
    for (size_t i = 0; !m.emoji && i < s.num_aux; ++i) {
        auto &w = s.aux[i];
        m.aux.push_back({w.text, m.focused ? w.label : "", "", w.index,
                         bool(w.capabilities & RIME_PANEL_SELECTABLE)});
    }
    for (size_t i = 0; i < s.num_tips; ++i) {
        if (i) m.tips += "  ";
        m.tips += s.tips[i].text;
    }
    return m;
}

std::optional<Command> Frame::hit(int x, int y) const {
    for (const auto &t : targets)
        if (t.rect.contains(x, y)) return t.command;
    return {};
}

Rect Frame::place(const Bounds &work, const Bounds &caret, std::optional<int> inlineStart,
                  bool atEnd) const {
    namespace geom = weasel::panel;
    double sx, sy;
    cairo_surface_get_device_scale(image.get(), &sx, &sy);
    const int w = cairo_image_surface_get_width(image.get());
    const int h = cairo_image_surface_get_height(image.get());
    const int left = inlineStart.value_or(caret.left);
    const int x = geom::ClampLeft(work, work, w, left);
    const int center = caret.top + (caret.bottom - caret.top) / 2;
    // A caret can be shorter than the capsule, or as tall as the entire
    // entry. Keep the body at a stable height when the strip comes and goes.
    int below = caret.bottom + 2;
    if (inlineStart) {
        const int half = int(std::ceil(bandHeight * sy / 2));
        below = std::clamp(below, center + half, center + std::max(half, int(19 * sy)));
    }
    if (inlineStart && atEnd && strip.w) {
        // A standalone tip has no candidate row to align underneath it.
        const int y = body.h ? below - int(std::ceil(body.y * sy)) : center - h / 2;
        if (geom::CanAttach(caret.left - left, left, int(std::ceil(5 * sx)), x, y,
                            h, int(strip.x * sx), work.top, work.bottom))
            return {x, y, w, h};
    }
    const auto fallback = geom::PlaceVertically(work, work, h, below, caret.top - h - 2, false);
    return {x, fallback.top, w, h};
}

Model preview(Style style) {
    Model m;
    m.style = style;
    m.code = "dr";
    m.caret = 2;
    for (auto *s : {"段", "断", "短", "端", "锻", "缎"})
        m.main.push_back({s, std::to_string(m.main.size() + 1), "", m.main.size()});
    for (auto *s : {"当然", "等人", "多人"}) m.aux.push_back({s, "", "", m.aux.size()});
    m.columns = m.main.size();
    m.next = m.expandable = true;
    return m;
}

// The same rectangles drive drawing, hit testing and the settings preview.
Frame render(const Model &m, int maxWidth, double scale, int inlineAdvance) {
    Frame f;
    if (maxWidth < 180 || scale < .5 || scale > 4 || !std::isfinite(scale)) return f;
    maxWidth = std::min(maxWidth, 2400);
    const auto &appearance = m.style.appearance;
    const auto p = appearance.palette.value_or(palettes[std::clamp(m.style.theme, 0, int(std::size(palettes)) - 1)]);
    const int font = std::clamp(m.style.font, MinFontSize, MaxFontSize);
    const int small = weasel::panel::AuxiliaryPoints(font);
    const int labelSize = appearance.label ? appearance.label : small;
    const int commentSize = appearance.comment ? appearance.comment : small;
    const int row = std::max({font, labelSize, commentSize}) + 21, band = small + 15;
    f.bandHeight = band;
    const bool vertical = m.style.vertical && !m.emoji;
    const int n = m.main.size(), controls = m.emoji ? 3 : 4;
    const int buttons = controls * 31 + 8;
    const int slots = std::clamp<int>(m.columns, 1, 64);
    const int cols = vertical ? (n + slots - 1) / slots :
                     m.emoji ? slots : std::min(n, slots);
    const int rows = vertical ? std::min(n, slots) : (n + slots - 1) / slots;
    const bool footer = n && (vertical || m.emoji || rows > 1 || maxWidth < buttons + cols * 45);
    const int gutter = footer ? 0 : buttons;
    const int side = m.forget ? 1 : m.aux.size();
    const bool haveStrip = side || !m.tips.empty() || !m.code.empty();
    if ((!n && !haveStrip) || rows > 64 || cols > 64 ||
        cols * 26 + gutter + 10 > maxWidth) return f;

    auto *scratch = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
    cairo_surface_set_device_scale(scratch, scale, scale);
    auto *measure = cairo_create(scratch);
    Text text(measure, m.style.family, scale);
    cairo_destroy(measure);
    cairo_surface_destroy(scratch);
    const auto column = [&](int i) { return vertical ? i / slots : i % slots; };
    const auto rowAt = [&](int i) { return vertical ? i % slots : i / slots; };
    std::vector<int> widths(cols, m.emoji ? row : 0);
    for (int i = 0; i < n; ++i) {
        auto &a = m.main[i];
        if (m.emoji) continue;
        const int length = text.measure(a.text, font) + 22 +
            (a.label.empty() ? 0 : text.measure(a.label, labelSize) + 6) +
            (a.comment.empty() ? 0 : text.measure(a.comment, commentSize) + 6);
        auto &w = widths[column(i)];
        w = std::max(w, length);
    }
    if (vertical && cols == 1) {
        const int minimum = (std::max(144, font * 9) * appearance.verticalWidthPercent + 99) / 100;
        widths.front() = std::max(widths.front(), minimum - 10);
    }
    fit(widths, maxWidth - gutter - 10);
    int bodyW = n ? std::max(buttons + 10, sum(widths) + gutter + 10) : 0;
    const int bodyH = n ? rows * row + 10 + (footer ? 33 : 0) : 0;
    std::vector<int> groupWidths;
    for (auto &name : m.groups) groupWidths.push_back(text.measure(name, small) + 16);
    if (!groupWidths.empty()) {
        bodyW = std::min(maxWidth, std::max(bodyW, std::min(580, sum(groupWidths) + buttons + 14)));
        // Keep eight equal cells even on the last, partly filled page.
        if (cols) {
            for (int i = 0; i < cols; ++i)
                widths[i] = (bodyW - 10) * (i + 1) / cols - (bodyW - 10) * i / cols;
        }
        fit(groupWidths, bodyW - buttons - 14);
    }
    std::vector<int> auxWidths;
    if (m.forget) {
        auxWidths.push_back(6 * small + 16);
    } else {
        if (!m.tips.empty()) auxWidths.push_back(text.measure(m.tips, small) + 16);
        for (auto &a : m.aux)
            auxWidths.push_back(text.measure(a.text, small) + 22 +
                (a.label.empty() ? 0 : text.measure(a.label, small) + 5));
    }
    // Pinned inline input belongs to the application. Only use its line
    // when both ends are known and the whole capsule fits to the right.
    const bool inlineCode = m.code.empty() && inlineAdvance > 0;
    int codeWidth = m.code.empty() ? 0 : std::min(maxWidth / (side ? 2 : 1) - 16,
                                                   text.measure(m.code, small + 2) + 8);
    const int inset = inlineCode ? inlineAdvance + 12 : 0;
    const int arrow = side ? 25 : 0;
    const int available = maxWidth - inset - codeWidth - arrow - 10;
    if (haveStrip && (available < int(auxWidths.size()) * 22 ||
        (inlineCode && sum(auxWidths) > available))) return f;
    fit(auxWidths, available);
    const int bar = codeWidth + arrow + sum(auxWidths) + 10;
    // Keep an overhanging strip independent rather than widening the main
    // candidate row when the application reports a long inline composition.
    const bool join = haveStrip && n && bar + inset <= bodyW && bar >= band;
    const int header = haveStrip ? band + (n && !join ? 2 : 0) : 0;
    if (haveStrip) {
        const int shift = weasel::panel::TailShift(m.style.tail && codeWidth == 0,
                                                   bodyW, bar + inset);
        const int span = join ? bodyW - inset - shift : bar;
        f.strip = {inset + shift, 0, span, band};
    }
    f.body = {0, header, bodyW, bodyH};
    f.width = std::max(bodyW, f.strip.x + f.strip.w);
    f.height = header + bodyH;
    const int pixels = std::ceil(f.width * scale), lines = std::ceil(f.height * scale);
    if (!pixels || !lines || int64_t(pixels) * lines > 8000000) return {};
    f.image.reset(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, pixels, lines), cairo_surface_destroy);
    if (cairo_surface_status(f.image.get()) != CAIRO_STATUS_SUCCESS) return {};
    cairo_surface_set_device_scale(f.image.get(), scale, scale);
    auto *c = cairo_create(f.image.get());
    cairo_set_antialias(c, CAIRO_ANTIALIAS_BEST);
    cairo_set_tolerance(c, .025);
    cairo_set_line_cap(c, CAIRO_LINE_CAP_ROUND);

    background(c, f, p, m.style.appearance.radius);
    if (haveStrip) {
        auto r = f.strip;
        int x = r.x + 5;
        if (codeWidth) {
            text.draw(c, {x + 3, 0, codeWidth - 3, band}, m.code, small + 2, p.ink, false, m.caret);
            x += codeWidth;
            if (m.style.tail) x += std::max(0, bodyW - bar);
        }
        if (side) {
            Rect a{x, 0, arrow, band};
            const auto action = m.focused ? RIME_PANEL_FOCUS_MAIN : RIME_PANEL_FOCUS_AUX;
            icon(c, action, a, p.accent, true, false);
            if (!m.forget && n) f.targets.push_back({a, {action}});
            x += arrow;
        }
        for (size_t i = 0; i < auxWidths.size(); ++i) {
            Rect a{x, 0, auxWidths[i], band};
            if (m.forget) {
                text.draw(c, a, "忘记此候选", small, p.accent, true);
                f.targets.push_back({a, {RIME_PANEL_SELECT_MAIN, *m.forget, true}});
            } else if (i == 0 && !m.tips.empty()) {
                text.draw(c, a, m.tips, small, p.muted, true);
            } else {
                const auto &word = m.aux[m.tips.empty() ? i : i - 1];
                auto label = word.label.empty() ? word.text : word.label + "  " + word.text;
                text.draw(c, a, label, small, p.ink, true);
                if (word.selectable) f.targets.push_back({a, {RIME_PANEL_SELECT_AUX, word.index}});
            }
            x += a.w;
        }
    }
    if (n) {
        for (int i = 0; i < n; ++i) {
            auto &a = m.main[i];
            const int j = column(i);
            const int x = std::accumulate(widths.begin(), widths.begin() + j, 5);
            const int y = header + 5 + rowAt(i) * row, w = widths[j];
            const bool active = !m.focused && a.index == m.highlight;
            if (active) {
                rounded(c, {x, y, w, row}, m.style.appearance.highlightRadius);
                color(c, p.selected);
                cairo_fill(c);
                color(c, p.accent);
                line(c, x + 4, y + 7, x + 4, y + row - 7, 3);
            }
            if (a.selectable)
                f.targets.push_back({{x, y, w, row}, {RIME_PANEL_SELECT_MAIN, a.index}});
            if (m.emoji) {
                text.draw(c, {x, y, w, row}, a.text, font + 2, p.ink, true);
                continue;
            }
            const int muted = active ? p.activeMuted : p.muted;
            const int label = a.label.empty() ? 0 : text.measure(a.label, labelSize) + 6;
            int left = x + 10;
            if (label && label + 17 + font <= w) {
                text.draw(c, {left, y, label, row}, a.label, labelSize, muted);
                left += label;
            }
            const int room = x + w - left - 7;
            text.draw(c, {left, y, room, row}, a.text, font, active ? p.activeInk : p.ink);
            left += text.measure(a.text, font) + 6;
            if (left + commentSize < x + w - 6)
                text.draw(c, {left, y, x + w - left - 6, row}, a.comment, commentSize, muted);
        }
        int x = bodyW - buttons;
        const int y = footer ? f.height - 36 : header + 5;
        const int h = footer ? 32 : row;
        color(c, p.muted, .19);
        if (!footer) line(c, x - 2, y + 5, x - 2, y + h - 5, 1);
        else line(c, 9, y - 1, bodyW - 9, y - 1, 1);
        int gx = 6;
        for (size_t i = 0; i < groupWidths.size(); ++i) {
            Rect g{gx, y, groupWidths[i], h};
            text.draw(c, g, m.groups[i], small, i == m.group ? p.accent : p.muted, true);
            if (i == m.group) {
                color(c, p.accent);
                line(c, gx + 5, y + h - 1, gx + g.w - 5, y + h - 1, 2);
            }
            f.targets.push_back({g, {RIME_PANEL_EMOJI_GROUP, i}});
            gx += g.w;
        }
        auto button = [&](RimePanelAction action, bool enabled) {
            Rect a{x, y, 31, h};
            icon(c, action, a, action == RIME_PANEL_EMOJI && m.emoji ? p.accent : p.ink,
                 enabled, m.emoji);
            if (enabled) f.targets.push_back({a, {action}});
            x += a.w;
        };
        button(RIME_PANEL_PREVIOUS, m.previous);
        button(RIME_PANEL_NEXT, m.next);
        button(RIME_PANEL_EMOJI, true);
        if (!m.emoji)
            button(m.expanded ? RIME_PANEL_COLLAPSE : RIME_PANEL_EXPAND, m.expanded || m.expandable);
    }
    const bool ok = cairo_status(c) == CAIRO_STATUS_SUCCESS;
    cairo_destroy(c);
    cairo_surface_flush(f.image.get());
    if (!ok) return {};
    return f;
}
} // namespace wanxiang::panel
