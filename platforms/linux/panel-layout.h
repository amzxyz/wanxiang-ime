// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cairo.h>
#include <rime_api.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wanxiang::panel {

inline constexpr int MinFontSize = 14, DefaultFontSize = 20, MaxFontSize = 28;
const std::string &defaultFontFamily();

struct Palette {
    int bg, ink, muted, activeInk, activeMuted, label, activeLabel;
    uint32_t selected, border, mark, activeBorder; // ARGB, including transparent strokes.
    int accent() const { return mark >> 24 ? int(mark & 0xffffff) : ink; }
};

struct Appearance {
    std::optional<Palette> palette;
    int label = 0, comment = 0;
    int radius = 11, highlightRadius = 7, borderWidth = 1;
    std::string markText;
    int verticalWidthPercent = 100;
};

struct Style {
    int theme = 0;
    int font = DefaultFontSize;
    bool vertical = false;
    bool tail = false;
    std::string family;
    Appearance appearance{};
    bool showPaging = false;
    bool showEmojiButton = true;
};

// Resolve the deployed theme once when preferences change, never per keystroke.
Appearance loadAppearance(const std::string &directory, int index);
int themeIndex(std::string_view option);
std::vector<Appearance> loadPreviewAppearances(const std::string &directory);

struct Word {
    std::string text, label, comment;
    size_t index = 0;
    bool selectable = true;
};

// The engine owns its snapshot only until free_panel_snapshot(). Never keep
// pointers into it while Fcitx batches updates or the compositor is drawing.
struct Model {
    Style style;
    std::vector<Word> main, aux;
    std::vector<std::string> groups;
    std::string code, tips;
    int caret = -1;
    size_t columns = 1, highlight = 0, group = 0;
    bool previous = false, next = false, expanded = false, expandable = false;
    bool focused = false, emoji = false;
    std::optional<size_t> forget;
    static Model copy(const RimePanelSnapshot &, Style);
};

struct Rect {
    int x, y, w, h;
    bool contains(int px, int py) const {
        return px >= x && py >= y && px < x + w && py < y + h;
    }
};

struct Command {
    RimePanelAction action;
    size_t index = 0;
    bool forget = false;
    bool operator==(const Command &) const = default;
};

struct Target {
    Rect rect;
    Command command;
};

// Absolute desktop coordinates are device pixels, including on scaled X11.
struct Bounds { int left, top, right, bottom; };
struct PopupAnchor {
    Bounds work, caret;
    std::optional<int> start;
    bool atEnd;
};

// Geometry and pointer positions are logical pixels. Only the backing image
// uses device pixels. Empty margins between the two surfaces pass through.
struct Frame {
    std::shared_ptr<cairo_surface_t> image;
    int width = 0, height = 0;
    int bandHeight = 0;
    Rect code{}, strip{}, body{};
    std::vector<Target> targets;
    std::optional<Command> hit(int x, int y) const;
    Rect window{}; // Device pixels, only for explicitly positioned popups.
};

Frame render(const Model &, int maxWidth, double scale, int inlineAdvance = 0);
// Without a global anchor the compositor places the popup at the cursor.
Frame renderPopup(const Model &, int maxWidth, double scale,
                  std::optional<PopupAnchor> anchor = std::nullopt);
Model preview(Style style);

} // namespace wanxiang::panel
