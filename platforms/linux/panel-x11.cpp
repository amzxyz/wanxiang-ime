// SPDX-License-Identifier: GPL-3.0-only
#include "panel-window.h"
#include "PanelGeometry.h"

#include <cairo-xcb.h>
#include <fcitx/addonmanager.h>
#include <fcitx/instance.h>
#include <fcitx/inputpanel.h>
#include <xcb_public.h>
#include <xcb/randr.h>
#include <xcb/shape.h>
#include <algorithm>
#include <cmath>
#include <map>

namespace wanxiang::panel {
namespace {
namespace geom = weasel::panel;
struct Monitor { int left, top, right, bottom; };
using Hook = std::unique_ptr<fcitx::HandlerTableEntryBase>;

class Display {
    xcb_connection_t *conn;
    xcb_screen_t *screen;
    xcb_visualtype_t *visual = nullptr;
    xcb_window_t window = 0;
    xcb_colormap_t colormap = 0;
    std::vector<Monitor> monitors;
    std::shared_ptr<cairo_surface_t> image;
    double scale = 1;
    Dispatch dispatch;
    Hook filter, compositorChange;
    int randrEvent = -1;
    bool composited = false;
    double backdrop[3] = {};

    void refresh() {
        monitors.clear();
        auto *info = xcb_randr_get_monitors_reply(conn,
            xcb_randr_get_monitors(conn, screen->root, 1), nullptr);
        if (!info) return;
        for (auto i = xcb_randr_get_monitors_monitors_iterator(info); i.rem;
             xcb_randr_monitor_info_next(&i))
            monitors.push_back({i.data->x, i.data->y, i.data->x + i.data->width,
                                i.data->y + i.data->height});
        free(info);
    }
    bool event(xcb_generic_event_t *e) {
        const auto type = e->response_type & 127;
        if (type == randrEvent) {
            refresh();
            return false;
        }
        if (!window) return false;
        if (type == XCB_EXPOSE) {
            auto *ex = reinterpret_cast<xcb_expose_event_t *>(e);
            if (ex->window != window) return false;
            if (!ex->count && image) blit();
            return true;
        }
        if (type != XCB_BUTTON_PRESS && type != XCB_BUTTON_RELEASE) return false;
        auto *a = reinterpret_cast<xcb_button_press_event_t *>(e);
        if (a->event != window || !image) return false;
        const bool down = type == XCB_BUTTON_PRESS;
        const int x = std::floor(a->event_x / scale), y = std::floor(a->event_y / scale);
        if (a->detail == 1) dispatch(down ? Pointer::Down : Pointer::Up, x, y);
        else if (down && a->detail == 3) dispatch(Pointer::Context, x, y);
        else if (down && a->detail == 4) dispatch(Pointer::Previous, x, y);
        else if (down && a->detail == 5) dispatch(Pointer::Next, x, y);
        return true;
    }
    bool create() {
        auto *shape = xcb_get_extension_data(conn, &xcb_shape_id);
        if (!shape || !shape->present) return false;
        for (auto d = xcb_screen_allowed_depths_iterator(screen); d.rem; xcb_depth_next(&d)) {
            if (d.data->depth != 32) continue;
            for (auto v = xcb_depth_visuals_iterator(d.data); v.rem; xcb_visualtype_next(&v))
                if (v.data->_class == XCB_VISUAL_CLASS_TRUE_COLOR &&
                    v.data->red_mask == 0xff0000 && v.data->blue_mask == 0xff) {
                    visual = v.data;
                    break;
                }
        }
        if (!visual) return false;
        auto *ext = xcb_get_extension_data(conn, &xcb_randr_id);
        if (ext && ext->present) {
            auto *v = xcb_randr_query_version_reply(conn, xcb_randr_query_version(conn, 1, 5), nullptr);
            if (v && (v->major_version > 1 || (v->major_version == 1 && v->minor_version >= 5))) {
                randrEvent = ext->first_event + XCB_RANDR_SCREEN_CHANGE_NOTIFY;
                refresh();
            }
            free(v);
        }
        colormap = xcb_generate_id(conn);
        xcb_create_colormap(conn, XCB_COLORMAP_ALLOC_NONE, colormap, screen->root, visual->visual_id);
        const uint32_t values[] = {0, 0, 1, XCB_EVENT_MASK_EXPOSURE |
            XCB_EVENT_MASK_BUTTON_PRESS | XCB_EVENT_MASK_BUTTON_RELEASE, colormap};
        const auto id = xcb_generate_id(conn);
        auto *error = xcb_request_check(conn, xcb_create_window_checked(conn, 32, id, screen->root,
            0, 0, 1, 1, 0, XCB_WINDOW_CLASS_INPUT_OUTPUT, visual->visual_id, XCB_CW_BACK_PIXEL |
            XCB_CW_BORDER_PIXEL | XCB_CW_OVERRIDE_REDIRECT | XCB_CW_EVENT_MASK | XCB_CW_COLORMAP, values));
        if (error) { free(error); return false; }
        window = id;
        constexpr char title[] = "Wanxiang Input Panel";
        xcb_change_property(conn, XCB_PROP_MODE_REPLACE, window, XCB_ATOM_WM_NAME,
                            XCB_ATOM_STRING, 8, sizeof(title) - 1, title);
        return true;
    }
    void updateCompositor(xcb_atom_t atom) {
        auto *owner = xcb_get_selection_owner_reply(conn, xcb_get_selection_owner(conn, atom), nullptr);
        const bool next = owner && owner->owner;
        free(owner);
        if (composited == next) return;
        composited = next;
        xcb_shape_mask(conn, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_BOUNDING, window, 0, 0, XCB_NONE);
        xcb_shape_mask(conn, XCB_SHAPE_SO_SET, XCB_SHAPE_SK_INPUT, window, 0, 0, XCB_NONE);
        if (image) {
            shape();
            blit();
        }
    }

    void shape() {
        // Shape the actual ink, not the enclosing rectangle. The editor below
        // the inline cutout remains clickable, including without a compositor.
        auto *s = image.get();
        auto *data = cairo_image_surface_get_data(s);
        const int w = cairo_image_surface_get_width(s), h = cairo_image_surface_get_height(s);
        std::vector<xcb_rectangle_t> spans;
        for (int y = 0; y < h; ++y) {
            auto *row = reinterpret_cast<const uint32_t *>(data + y * cairo_image_surface_get_stride(s));
            int l = 0, r = w;
            const uint32_t alpha = composited ? 0x01000000u : 0x80000000u;
            while (l < r && row[l] < alpha) ++l;
            while (r > l && row[r - 1] < alpha) --r;
            if (r == l) continue;
            if (!spans.empty() && spans.back().x == l && spans.back().width == r - l &&
                spans.back().y + spans.back().height == y)
                ++spans.back().height;
            else spans.push_back({int16_t(l), int16_t(y), uint16_t(r - l), 1});
        }
        // With a compositor, X Shape only controls hit testing. Clipping
        // *visible* pixels here would throw away the antialias coverage.
        xcb_shape_rectangles(conn, XCB_SHAPE_SO_SET,
            composited ? XCB_SHAPE_SK_INPUT : XCB_SHAPE_SK_BOUNDING,
            XCB_CLIP_ORDERING_YX_BANDED, window, 0, 0, spans.size(), spans.data());
    }
    bool blit() {
        auto *s = image.get();
        auto *dst = cairo_xcb_surface_create(conn, window, visual, cairo_image_surface_get_width(s),
                                              cairo_image_surface_get_height(s));
        cairo_surface_set_device_scale(dst, scale, scale);
        auto *cr = cairo_create(dst);
        cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
        cairo_set_source_surface(cr, s, 0, 0);
        cairo_paint(cr);
        if (!composited) {
            // A bare X server displays premultiplied ARGB as opaque RGB.
            // Fill missing coverage behind the outline before the binary
            // shape clips it. Otherwise fractional edge pixels turn black.
            cairo_set_operator(cr, CAIRO_OPERATOR_DEST_OVER);
            cairo_set_source_rgb(cr, backdrop[0], backdrop[1], backdrop[2]);
            cairo_paint(cr);
        }
        cairo_surface_flush(dst);
        bool ok = cairo_status(cr) == CAIRO_STATUS_SUCCESS;
        cairo_destroy(cr);
        cairo_surface_destroy(dst);
        xcb_flush(conn);
        return ok;
    }
public:
    Display(fcitx::AddonInstance &module, const std::string &name, xcb_connection_t *c,
            int number, Dispatch fn) : conn(c), dispatch(std::move(fn)) {
        auto it = xcb_setup_roots_iterator(xcb_get_setup(c));
        for (int i = 0; i < number && it.rem; ++i) xcb_screen_next(&it);
        if (!it.rem) return;
        screen = it.data;
        if (!create()) return;
        const auto cm = "_NET_WM_CM_S" + std::to_string(number);
        const auto atom = module.call<fcitx::IXCBModule::atom>(name, cm, false);
        if (atom) {
            updateCompositor(atom);
            compositorChange = module.call<fcitx::IXCBModule::addSelection>(
                name, cm, [this](xcb_atom_t a) { updateCompositor(a); });
        }
        filter = module.call<fcitx::IXCBModule::addEventFilter>(name,
                [this](auto *, auto *e) { return event(e); });
    }
    ~Display() {
        compositorChange.reset();
        filter.reset();
        if (window) xcb_destroy_window(conn, window);
        if (colormap) xcb_free_colormap(conn, colormap);
        xcb_flush(conn);
    }
    bool valid() const { return window && filter && !xcb_connection_has_error(conn); }
    void hide() {
        if (image) {
            xcb_unmap_window(conn, window);
            xcb_flush(conn);
            image.reset();
        }
    }
    Frame show(fcitx::InputContext &ic, const Model &m, const fcitx::Rect &start, bool atEnd) {
        const auto &r = ic.cursorRect();
        Monitor work{0, 0, screen->width_in_pixels, screen->height_in_pixels};
        for (auto a : monitors)
            if (r.left() >= a.left && r.left() < a.right && r.top() >= a.top && r.top() < a.bottom)
                work = a;
        if (r.height() <= 0 || r.left() < work.left || r.left() >= work.right ||
            r.top() >= work.bottom || r.bottom() < work.top) return {};
        scale = std::clamp(ic.scaleFactor(), 1., 4.);
        const int limit = std::floor((work.right - work.left) / scale);
        const bool sameLine = start.height() > 0 && std::abs(start.top() - r.top()) <= 2 &&
            std::abs(start.bottom() - r.bottom()) <= 2 && start.left() >= work.left &&
            start.left() <= r.left() && !ic.inputPanel().clientPreedit().empty();
        const int left = sameLine ? start.left() : r.left();
        const int advance = atEnd ? int(std::ceil((r.left() - left) / scale)) : 0;
        auto f = render(m, limit, scale, advance);
        if (!f.image && advance) f = render(m, limit, scale);
        if (!f.image) return {};
        const int w = cairo_image_surface_get_width(f.image.get());
        const int h = cairo_image_surface_get_height(f.image.get());
        const int x = geom::ClampLeft(work, work, w, left);
        // Some GTK entries report the entire field height as the cursor.
        // Keep the compact strip level with the text in those tall fields.
        const int below = sameLine ? std::min(r.bottom() + 2,
            r.top() + r.height() / 2 + int(19 * scale)) : r.bottom() + 2;
        int y = geom::PlaceVertically(work, work, h, below, r.top() - h - 2, false).top;
        const int attached = below - int(std::ceil(f.body.y * scale));
        if (advance > 0 && m.code.empty() && f.strip.w && f.body.h && r.height() >= f.strip.h * scale - 3 &&
            geom::CanAttach(r.left() - left, left, 5, x, attached, h, int(f.strip.x * scale),
                            work.top, work.bottom))
            y = attached;
        if (h > work.bottom - work.top || x < INT16_MIN || x > INT16_MAX ||
            y < INT16_MIN || y > INT16_MAX) return {};
        const uint32_t values[] = {uint32_t(x), uint32_t(y), uint32_t(w), uint32_t(h),
                                   XCB_STACK_MODE_ABOVE};
        xcb_configure_window(conn, window, XCB_CONFIG_WINDOW_X | XCB_CONFIG_WINDOW_Y |
            XCB_CONFIG_WINDOW_WIDTH | XCB_CONFIG_WINDOW_HEIGHT | XCB_CONFIG_WINDOW_STACK_MODE, values);
        const bool first = !image;
        image = f.image;
        // Sample our own flat panel fill only, never the application below.
        const auto area = f.body.h ? f.body : f.strip;
        const int sx = int((area.x + area.w / 2) * scale);
        const int sy = int((area.y + 2) * scale);
        auto *data = cairo_image_surface_get_data(image.get());
        const uint32_t bg = reinterpret_cast<const uint32_t *>(
            data + sy * cairo_image_surface_get_stride(image.get()))[sx];
        for (int i = 0; i < 3; ++i) backdrop[i] = ((bg >> (16 - 8 * i)) & 255) / 255.;
        shape();
        if (first) xcb_map_window(conn, window);
        if (!blit()) return {};
        return f;
    }
};

class X11 final : public Window {
    std::map<std::string, std::unique_ptr<Display>> displays;
    Hook created, closed;
    Display *find(fcitx::InputContext &ic) const {
        if (ic.capabilityFlags().test(fcitx::CapabilityFlag::RelativeRect)) return nullptr;
        auto it = displays.find(ic.display());
        return it == displays.end() ? nullptr : it->second.get();
    }
public:
    X11(fcitx::AddonInstance &xcb, Dispatch fn) {
        created = xcb.call<fcitx::IXCBModule::addConnectionCreatedCallback>(
            [this, &xcb, fn](const auto &name, auto *conn, int screen, fcitx::FocusGroup *group) {
                displays[group->display()] = std::make_unique<Display>(xcb, name, conn, screen, fn);
            });
        closed = xcb.call<fcitx::IXCBModule::addConnectionClosedCallback>(
            [this](const std::string &name, auto *) { displays.erase("x11:" + name); });
    }
    bool accepts(fcitx::InputContext &ic) const override {
        auto *d = find(ic);
        return d && d->valid() && ic.cursorRect().height() > 0;
    }
    Frame show(fcitx::InputContext &ic, const Model &m, const fcitx::Rect &start, bool atEnd) override {
        if (auto *d = find(ic)) return d->show(ic, m, start, atEnd);
        return {};
    }
    void hide() override { for (auto &[_, d] : displays) d->hide(); }
};
} // namespace
std::unique_ptr<Window> x11Window(fcitx::Instance &instance, Dispatch fn) {
    if (auto *xcb = instance.addonManager().addon("xcb", false))
        return std::make_unique<X11>(*xcb, std::move(fn));
    return {};
}
} // namespace wanxiang::panel
