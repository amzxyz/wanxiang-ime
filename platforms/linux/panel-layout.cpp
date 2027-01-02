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

void argb(cairo_t *c, uint32_t value) {
    color(c, value & 0xffffff, (value >> 24) / 255.);
}

void stroke(cairo_t *c, uint32_t value, int width) {
    if (width > 0 && (value >> 24)) {
        cairo_save(c);
        if (width > 1) cairo_clip_preserve(c);
        argb(c, value);
        cairo_set_line_width(c, width == 1 ? 1 : 2 * width - 1);
        cairo_stroke(c);
        cairo_restore(c);
    } else {
        cairo_new_path(c);
    }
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

void background(cairo_t *c, const Frame &f, const Palette &p, const Appearance &style) {
    const int radius = style.radius;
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
        stroke(c, p.border, style.borderWidth);
    }
    if (!r.h) return;
    if (joined)
        cairo_rectangle(c, r.x, 0, r.w, r.h);
    else
        rounded(c, r, r.h / 2.);
    auto *gradient = cairo_pattern_create_linear(r.x, 0, r.x + r.w, 0);
    for (int stop : {0, 1}) {
        // Keep the unselected text readable even for a solid, dark selection.
        const int rgb = stop ? p.bg : (p.selected & 0xffffff);
        const auto channel = [&](int shift) {
            const double base = (p.bg >> shift) & 255;
            const double mix = ((p.selected >> 24) / 255.) * .22;
            return (base + (((rgb >> shift) & 255) - base) * mix) / 255.;
        };
        cairo_pattern_add_color_stop_rgb(gradient, stop, channel(16), channel(8), channel(0));
    }
    cairo_set_source(c, gradient);
    cairo_pattern_destroy(gradient);
    if (joined) {
        cairo_fill(c);
        cairo_restore(c);
        color(c, p.muted, .20);
        line(c, r.x + r.h / 2., r.h + .5, f.width - 10, r.h + .5, 1);
        joinedOutline(c, f, radius);
        stroke(c, p.border, style.borderWidth);
    } else {
        cairo_fill_preserve(c);
        color(c, p.accent(), .19);
        cairo_set_line_width(c, 1);
        cairo_stroke(c);
    }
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

int themeIndex(std::string_view option) {
    for (size_t i = 0; i < std::size(themeIds); ++i) {
        std::string_view id(themeIds[i]);
        if (id == option) return int(i);
        // Fcitx uses the original short enum names for the six capsule presets.
        if (id.starts_with("capsule_") && id.substr(8) == option) return int(i);
    }
    return -1;
}

static Appearance resolveAppearance(YAML::Node &doc, const std::string &id) {
    try {
        const auto platform = doc["platform"]["linux"]["style"];
        const auto common = doc["style"];
        auto theme = doc["preset_color_schemes"][id];
        if (!theme.IsMap()) return {};
        const auto local = theme["style"];
        Appearance result;
        const auto format = theme["color_format"].as<std::string>("abgr");
        const auto order = format == "argb" || format == "rgb" ? weasel::COLOR_ARGB :
                           format == "rgba" ? weasel::COLOR_RGBA : weasel::COLOR_ABGR;
        auto read = [&](const char *key, uint32_t fallback) {
            unsigned value = 0;
            return weasel::ParseColorValue(theme[key].as<std::string>(""), order, &value)
                ? weasel::ARGB2ABGR(value) : fallback;
        };
        auto rgb = [&](const char *key, int fallback) {
            return int(read(key, fallback) & 0xffffff);
        };
        // Resolve missing values from this theme, never from the last selected preset.
        Palette colors{};
        colors.bg = rgb("back_color", 0xffffff);
        const int text = rgb("text_color", 0);
        colors.ink = rgb("candidate_text_color", text);
        colors.label = rgb("label_color", colors.ink);
        colors.muted = rgb("comment_text_color", colors.label);
        colors.selected = read("hilited_candidate_back_color", read("hilited_back_color", 0xff000000u | colors.bg));
        colors.activeInk = rgb("hilited_candidate_text_color", rgb("hilited_text_color", text));
        colors.activeLabel = rgb("hilited_label_color", colors.activeInk);
        colors.activeMuted = rgb("hilited_comment_text_color", colors.activeLabel);
        colors.mark = read("hilited_mark_color", 0);
        colors.border = read("border_color", 0xff000000u | text);
        colors.activeBorder = read("hilited_candidate_border_color", 0);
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
            result.markText = style["mark_text"].as<std::string>(result.markText);
            const auto layout = style["layout"];
            if (!layout.IsDefined() || !layout.IsMap()) continue;
            result.borderWidth = std::clamp(layout["border_width"].as<int>(result.borderWidth), 0, 32);
            result.radius = std::clamp(layout["corner_radius"].as<int>(result.radius), 0, 32);
            result.highlightRadius = std::clamp(layout["round_corner"].as<int>(result.highlightRadius), 0, 32);
        }
        return result;
    } catch (const YAML::Exception &) { return {}; }
}

Appearance loadAppearance(const std::string &directory, int index) {
    if (directory.empty() || index < 0 || size_t(index) >= std::size(themeIds)) return {};
    try {
        auto doc = YAML::LoadFile(directory + "/build/wanxiang_ime.yaml");
        const auto platform = doc["platform"]["linux"]["style"];
        const auto selected = platform.IsMap() ? platform["color_scheme"].as<std::string>("") : "";
        return resolveAppearance(doc, selected.empty()
            ? doc["style"]["color_scheme"].as<std::string>(themeIds[index]) : selected);
    } catch (const YAML::Exception &) { return {}; }
}

std::vector<Appearance> loadPreviewAppearances(const std::string &directory) {
    std::vector<Appearance> result(std::size(themeIds));
    if (!directory.empty()) {
        try {
            auto doc = YAML::LoadFile(directory + "/build/wanxiang_ime.yaml");
            for (size_t i = 0; i < result.size(); ++i)
                result[i] = resolveAppearance(doc, themeIds[i]);
        } catch (const YAML::Exception &) {
            // An undeployed directory uses the same built-in palettes as the panel.
        }
    }
    return result;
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

// Decide the side before drawing, so paint and pointer targets use the same
// origin even when the first cursor update arrives after the candidates.
static bool place(Frame &f, const PopupAnchor &anchor, double scale, int w, int h) {
    namespace geom = weasel::panel;
    const auto &[work, caret, start, atEnd] = anchor;
    const int left = start.value_or(caret.left);
    const int x = geom::ClampLeft(work, work, w, left);
    const int center = caret.top + (caret.bottom - caret.top) / 2;
    int below = caret.bottom + 2;
    if (!f.code.w) {
        const int half = int(std::ceil(f.bandHeight * scale / 2));
        below = std::clamp(below, center + half, center + std::max(half, int(19 * scale)));
    }
    if (start && atEnd && !f.code.w && f.strip.w) {
        // Subtract the actual extra pixels, not an independently rounded band.
        const int extra = h - int(std::ceil(f.body.h * scale));
        const int y = f.body.h ? below - extra : center - h / 2;
        if (geom::CanAttach(caret.left - left, left, int(std::ceil(5 * scale)), x, y,
                            h, int(f.strip.x * scale), work.top, work.bottom)) {
            f.window = {x, y, w, h};
            return false;
        }
    }
    const auto fallback = geom::PlaceVertically(work, work, h, below, caret.top - h - 2, false);
    f.window = {x, fallback.top, w, h};
    return !fallback.above;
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
static Frame renderFrame(const Model &m, int maxWidth, double scale, int inlineAdvance,
                         const PopupAnchor *anchor, bool compositor) {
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
    const int n = m.main.size();
    // Measure and hit-test the same buttons. The library always has a way back.
    struct Button { RimePanelAction action; bool enabled; };
    Button controls[4];
    int controlCount = 0;
    if (m.style.showPaging) {
        controls[controlCount++] = {RIME_PANEL_PREVIOUS, m.previous};
        controls[controlCount++] = {RIME_PANEL_NEXT, m.next};
    }
    if (m.style.showEmojiButton || m.emoji)
        controls[controlCount++] = {RIME_PANEL_EMOJI, true};
    if (!m.emoji)
        controls[controlCount++] = {m.expanded ? RIME_PANEL_COLLAPSE : RIME_PANEL_EXPAND,
                                    m.expanded || m.expandable};
    const int buttons = controlCount * 31 + 8;
    const int slots = std::clamp<int>(m.columns, 1, 64);
    const int cols = vertical ? (n + slots - 1) / slots :
                     m.emoji ? slots : std::min(n, slots);
    const int rows = vertical ? std::min(n, slots) : (n + slots - 1) / slots;
    const bool footer = n && (vertical || m.emoji || rows > 1 || maxWidth < buttons + cols * 45);
    const int gutter = footer ? 0 : buttons;
    const int side = m.forget ? 1 : m.aux.size();
    const bool haveStrip = side || !m.tips.empty();
    const bool ownCode = !m.code.empty();
    if ((!n && !haveStrip && !ownCode) || rows > 64 || cols > 64 ||
        cols * 26 + gutter + 10 > maxWidth) return f;

    auto *scratch = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
    cairo_surface_set_device_scale(scratch, scale, scale);
    auto *measure = cairo_create(scratch);
    Text text(measure, m.style.family, scale);
    cairo_destroy(measure);
    cairo_surface_destroy(scratch);
    const auto column = [&](int i) { return vertical ? i / slots : i % slots; };
    const auto rowAt = [&](int i) { return vertical ? i % slots : i / slots; };
    const int markWidth = (p.mark >> 24) && !appearance.markText.empty() && !m.emoji
        ? text.measure(appearance.markText, font) + 3 : 0;
    std::vector<int> widths(cols, m.emoji ? row : 0);
    for (int i = 0; i < n; ++i) {
        auto &a = m.main[i];
        if (m.emoji) continue;
        const int length = text.measure(a.text, font) + 22 +
            (a.index == m.highlight ? markWidth : 0) +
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
    // The application owns inline preedit. For panel preedit reserve a
    // separate text box, aligned to the first label on plain panel paper.
    constexpr int codeLeft = 15, codeGap = 9, rightGap = 10;
    bool inlineCode = !ownCode && inlineAdvance > 0;
    const int arrow = side ? 25 : 0;
    const int codeWidth = ownCode ? std::min(text.measure(m.code, font) + 3,
        haveStrip ? maxWidth / 2 - codeLeft : maxWidth - codeLeft - rightGap) : 0;
    if (inlineCode && inlineAdvance + 12 + arrow + sum(auxWidths) + 10 > maxWidth)
        inlineCode = false;
    const int inset = ownCode ? codeLeft + codeWidth + codeGap : inlineCode ? inlineAdvance + 12 : 0;
    const int available = maxWidth - inset - arrow - 10 - (ownCode ? rightGap : 0);
    if (haveStrip && available < int(auxWidths.size()) * 22) return f;
    fit(auxWidths, available);
    const int bar = haveStrip ? arrow + sum(auxWidths) + 10 : 0;
    int header = 0;
    if (ownCode) {
        const auto layout = weasel::panel::CompactHeader(font + 4, band, 34, 5, false);
        header = layout.height;
        f.code = {codeLeft, layout.codeTop, codeWidth, font + 4};
        bodyW = std::max(bodyW, codeLeft + codeWidth + (haveStrip ? codeGap + bar : 0) + rightGap);
        if (haveStrip) {
            const int shift = weasel::panel::TailShift(m.style.tail, bodyW - rightGap, inset + bar);
            f.strip = {inset + shift, layout.capsuleTop, bar, band};
        }
        f.body = {0, 0, bodyW, header + bodyH};
    } else {
        // An overhanging inline strip must not widen the candidate row.
        const bool join = haveStrip && n && bar + inset <= bodyW && bar >= band;
        header = haveStrip ? band + (n && !join ? 2 : 0) : 0;
        if (haveStrip) {
            const int shift = weasel::panel::TailShift(m.style.tail, bodyW, bar + inset);
            f.strip = {inset + shift, 0, join ? bodyW - inset - shift : bar, band};
        }
        f.body = {0, header, bodyW, bodyH};
    }
    f.width = std::max(bodyW, f.strip.x + f.strip.w);
    f.height = header + bodyH;
    const int pixels = std::ceil(f.width * scale), lines = std::ceil(f.height * scale);
    if (!pixels || !lines || int64_t(pixels) * lines > 8000000) return {};
    const bool belowList = anchor ? place(f, *anchor, scale, pixels, lines) : compositor;
    if (belowList && !ownCode && haveStrip && n) {
        // No safe space beside the marked text. Keep the list against the
        // editor and put the strip on the far side, outside all row targets.
        f.strip = {weasel::panel::TailShift(m.style.tail, bodyW, bar), f.height - band, bar, band};
        f.body.y = header = 0;
    }
    f.image.reset(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, pixels, lines), cairo_surface_destroy);
    if (cairo_surface_status(f.image.get()) != CAIRO_STATUS_SUCCESS) return {};
    cairo_surface_set_device_scale(f.image.get(), scale, scale);
    auto *c = cairo_create(f.image.get());
    cairo_set_antialias(c, CAIRO_ANTIALIAS_BEST);
    cairo_set_tolerance(c, .025);
    cairo_set_line_cap(c, CAIRO_LINE_CAP_ROUND);

    background(c, f, p, appearance);
    if (ownCode) {
        text.draw(c, f.code, m.code, font, p.ink, false, m.caret);
        if (n) {
            color(c, p.muted, .20);
            line(c, 10, header - .5, bodyW - 10, header - .5, 1);
        }
    }
    if (haveStrip) {
        auto r = f.strip;
        int x = r.x + 5;
        if (side) {
            Rect a{x, r.y, arrow, band};
            const auto action = m.focused ? RIME_PANEL_FOCUS_MAIN : RIME_PANEL_FOCUS_AUX;
            icon(c, action, a, p.accent(), true, false);
            if (!m.forget && n) f.targets.push_back({a, {action}});
            x += arrow;
        }
        for (size_t i = 0; i < auxWidths.size(); ++i) {
            Rect a{x, r.y, auxWidths[i], band};
            if (m.forget) {
                text.draw(c, a, "忘记此候选", small, p.accent(), true);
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
                argb(c, p.selected);
                cairo_fill_preserve(c);
                stroke(c, p.activeBorder, appearance.borderWidth);
                if ((p.mark >> 24) && !markWidth) {
                    argb(c, p.mark);
                    line(c, x + 4, y + 7, x + 4, y + row - 7, 3);
                }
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
            if (active && markWidth && markWidth + 17 + font <= w) {
                text.draw(c, {left, y, markWidth, row}, appearance.markText, font, p.mark & 0xffffff);
                left += markWidth;
            }
            if (label && left + label + font + 7 <= x + w) {
                text.draw(c, {left, y, label, row}, a.label, labelSize, active ? p.activeLabel : p.label);
                left += label;
            }
            const int room = x + w - left - 7;
            text.draw(c, {left, y, room, row}, a.text, font, active ? p.activeInk : p.ink);
            left += text.measure(a.text, font) + 6;
            if (left + commentSize < x + w - 6)
                text.draw(c, {left, y, x + w - left - 6, row}, a.comment, commentSize, muted);
        }
        int x = bodyW - buttons;
        const int y = footer ? header + bodyH - 36 : header + 5;
        const int h = footer ? 32 : row;
        color(c, p.muted, .19);
        if (!footer) line(c, x - 2, y + 5, x - 2, y + h - 5, 1);
        else line(c, 9, y - 1, bodyW - 9, y - 1, 1);
        int gx = 6;
        for (size_t i = 0; i < groupWidths.size(); ++i) {
            Rect g{gx, y, groupWidths[i], h};
            text.draw(c, g, m.groups[i], small, i == m.group ? p.accent() : p.muted, true);
            if (i == m.group) {
                color(c, p.accent());
                line(c, gx + 5, y + h - 1, gx + g.w - 5, y + h - 1, 2);
            }
            f.targets.push_back({g, {RIME_PANEL_EMOJI_GROUP, i}});
            gx += g.w;
        }
        for (int i = 0; i < controlCount; ++i) {
            const auto [action, enabled] = controls[i];
            Rect a{x, y, 31, h};
            icon(c, action, a, action == RIME_PANEL_EMOJI && m.emoji ? p.accent() : p.ink,
                 enabled, m.emoji);
            if (enabled) f.targets.push_back({a, {action}});
            x += a.w;
        }
    }
    const bool ok = cairo_status(c) == CAIRO_STATUS_SUCCESS;
    cairo_destroy(c);
    cairo_surface_flush(f.image.get());
    if (!ok) return {};
    return f;
}
Frame render(const Model &m, int maxWidth, double scale, int inlineAdvance) {
    return renderFrame(m, maxWidth, scale, inlineAdvance, nullptr, false);
}

Frame renderPopup(const Model &m, int maxWidth, double scale, std::optional<PopupAnchor> anchor) {
    int advance = 0;
    if (anchor && anchor->atEnd && anchor->start && scale >= .5 && scale <= 4)
        advance = int(std::ceil((anchor->caret.left - *anchor->start) / scale));
    return renderFrame(m, maxWidth, scale, advance, anchor ? &*anchor : nullptr, !anchor);
}

} // namespace wanxiang::panel
