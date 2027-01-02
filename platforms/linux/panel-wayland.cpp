// SPDX-License-Identifier: GPL-3.0-only
#include "panel-window.h"
#include "waylandim_public.h"
#include "wl_surface.h"
#include "zwp_input_method_v2.h"

#include <fcitx/addoninfo.h>
#include <fcitx/addonmanager.h>
#include <fcitx/instance.h>
#include <wayland_public.h>
#include <linux/input-event-codes.h>
#include <sys/mman.h>
#include <unistd.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

// Fcitx ClassicUI receives pointer and touch events for *all* surfaces on
// this connection. It reads wl_surface's listener data as a WlSurface, and
// ignores surfaces whose WlSurface::userData() is null. Preserve that contract
// without pretending the input panel is a ClassicUI window.
namespace fcitx::wayland {
const wl_surface_listener WlSurface::listener{
    [](void *, wl_surface *, wl_output *) {},
    [](void *, wl_surface *, wl_output *) {},
#ifdef WL_SURFACE_PREFERRED_BUFFER_SCALE_SINCE_VERSION
    [](void *p, wl_surface *, int32_t scale) {
#ifndef WANXIANG_WL_SURFACE_V4
        static_cast<WlSurface *>(p)->preferredBufferScale()(scale);
#endif
    },
    [](void *, wl_surface *, uint32_t) {},
#endif
};

WlSurface::WlSurface(wl_surface *s) : version_(wl_surface_get_version(s)), data_(s) {
    wl_surface_add_listener(s, &listener, this);
}
void WlSurface::destructor(wl_surface *s) { wl_surface_destroy(s); }
} // namespace fcitx::wayland

namespace wanxiang::panel {
namespace {
using Hook = std::unique_ptr<fcitx::HandlerTableEntryBase>;

// Each commit has its own immutable storage. The server keeps its mapping
// after commit, so no client buffer or fd survives unmap or a focus change.
wl_buffer *copyBuffer(wl_shm *shm, cairo_surface_t *image) {
    const int w = cairo_image_surface_get_width(image);
    const int h = cairo_image_surface_get_height(image);
    const int stride = cairo_image_surface_get_stride(image);
    const int size = stride * h;
    const int fd = memfd_create("wanxiang-panel", MFD_CLOEXEC);
    if (fd < 0) return nullptr;
    auto *data = ftruncate(fd, size) ? MAP_FAILED :
        mmap(nullptr, size, PROT_WRITE, MAP_SHARED, fd, 0);
    if (data == MAP_FAILED) { close(fd); return nullptr; }
    std::memcpy(data, cairo_image_surface_get_data(image), size);
    munmap(data, size);
    auto *pool = wl_shm_create_pool(shm, fd, size);
    close(fd);
    if (!pool) return nullptr;
    auto *buffer = wl_shm_pool_create_buffer(pool, 0, w, h, stride, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    return buffer;
}

struct Seat {
    wl_seat *seat;
    wl_pointer *pointer = nullptr;
    wl_surface *&surface;
    Dispatch dispatch;
    int x = 0, y = 0;
    bool over = false;

    Seat(wl_seat *s, wl_surface *&target, Dispatch fn)
        : seat(s), surface(target), dispatch(std::move(fn)) {
        static const wl_seat_listener listener{
            [](void *p, wl_seat *, uint32_t caps) {
                static_cast<Seat *>(p)->setPointer(caps & WL_SEAT_CAPABILITY_POINTER);
            }, [](void *, wl_seat *, const char *) {}
        };
        wl_seat_add_listener(seat, &listener, this);
    }
    ~Seat() { setPointer(false); wl_seat_release(seat); }

    void setPointer(bool enabled) {
        if (enabled == bool(pointer)) return;
        over = false;
        if (!enabled) {
            wl_pointer_release(pointer);
            pointer = nullptr;
            return;
        }
        // Bind seat v5. Ignore events for surfaces owned by other Fcitx UIs.
        static const wl_pointer_listener events{
            [](void *p, wl_pointer *, uint32_t, wl_surface *s, wl_fixed_t x, wl_fixed_t y) {
                auto &self = *static_cast<Seat *>(p);
                self.over = s && s == self.surface;
                self.x = wl_fixed_to_int(x);
                self.y = wl_fixed_to_int(y);
            },
            [](void *p, wl_pointer *, uint32_t, wl_surface *) {
                auto &self = *static_cast<Seat *>(p);
                if (self.over) self.dispatch(Pointer::Cancel, 0, 0);
                self.over = false;
            },
            [](void *p, wl_pointer *, uint32_t, wl_fixed_t x, wl_fixed_t y) {
                auto &self = *static_cast<Seat *>(p);
                self.x = wl_fixed_to_int(x);
                self.y = wl_fixed_to_int(y);
            },
            [](void *p, wl_pointer *, uint32_t, uint32_t, uint32_t button, uint32_t state) {
                auto &self = *static_cast<Seat *>(p);
                if (!self.over) return;
                bool down = state == WL_POINTER_BUTTON_STATE_PRESSED;
                if (button == BTN_LEFT)
                    self.dispatch(down ? Pointer::Down : Pointer::Up, self.x, self.y);
                else if (button == BTN_RIGHT && down)
                    self.dispatch(Pointer::Context, self.x, self.y);
            },
            [](void *p, wl_pointer *, uint32_t, uint32_t axis, wl_fixed_t value) {
                auto &self = *static_cast<Seat *>(p);
                if (self.over && axis == WL_POINTER_AXIS_VERTICAL_SCROLL && value)
                    self.dispatch(value > 0 ? Pointer::Next : Pointer::Previous, self.x, self.y);
            },
            [](void *, wl_pointer *) {},
            [](void *, wl_pointer *, uint32_t) {},
            [](void *, wl_pointer *, uint32_t, uint32_t) {},
            [](void *, wl_pointer *, uint32_t, int32_t) {}
        };
        pointer = wl_seat_get_pointer(seat);
        if (pointer) wl_pointer_add_listener(pointer, &events, this);
    }
};

class Display {
    wl_display *display;
    wl_registry *registry;
    wl_shm *shm = nullptr;
    wl_compositor *compositor = nullptr;
    uint32_t shmId = 0, compositorId = 0;
    std::unique_ptr<fcitx::wayland::WlSurface> surfaceOwner;
    wl_surface *surface = nullptr;
    zwp_input_popup_surface_v2 *popup = nullptr;
    zwp_input_method_v2 *owner = nullptr;
    std::map<uint32_t, std::unique_ptr<Seat>> seats;
    Dispatch dispatch;
    int preferredScale = 0;

    void add(uint32_t name, const char *iface, uint32_t version) {
        if (!shm && !strcmp(iface, wl_shm_interface.name)) {
            shmId = name;
            shm = static_cast<wl_shm *>(wl_registry_bind(registry, name, &wl_shm_interface, 1));
        } else if (!compositor && !strcmp(iface, wl_compositor_interface.name) && version >= 4) {
            compositorId = name;
            const uint32_t level = std::min({version, uint32_t(wl_compositor_interface.version),
                                             std::min(fcitx::wayland::WlSurface::version, 6u)});
            compositor = static_cast<wl_compositor *>(wl_registry_bind(
                registry, name, &wl_compositor_interface, level));
        } else if (!strcmp(iface, wl_seat_interface.name) && version >= 5) {
            auto *s = static_cast<wl_seat *>(wl_registry_bind(registry, name, &wl_seat_interface, 5));
            if (s) seats[name] = std::make_unique<Seat>(s, surface, dispatch);
        }
    }
    void remove(uint32_t name) {
        seats.erase(name);
        if (shm && name == shmId) { hide(); wl_shm_destroy(shm); shm = nullptr; }
        if (compositor && name == compositorId) {
            hide();
            wl_compositor_destroy(compositor);
            compositor = nullptr;
        }
    }
public:
    Display(wl_display *d, Dispatch fn) : display(d), registry(wl_display_get_registry(d)),
                                         dispatch(std::move(fn)) {
        static const wl_registry_listener listener{
            [](void *p, wl_registry *, uint32_t n, const char *i, uint32_t v) {
                static_cast<Display *>(p)->add(n, i, v);
            },
            [](void *p, wl_registry *, uint32_t n) { static_cast<Display *>(p)->remove(n); }
        };
        wl_registry_add_listener(registry, &listener, this);
        // Fcitx dispatches the registry asynchronously. No roundtrip on a key event.
    }
    ~Display() {
        hide();
        seats.clear();
        if (compositor) wl_compositor_destroy(compositor);
        if (shm) wl_shm_destroy(shm);
        wl_registry_destroy(registry);
    }
    bool ready() const { return shm && compositor && !wl_display_get_error(display); }
    void hide() {
        for (auto &[_, s] : seats) s->over = false;
        if (popup) zwp_input_popup_surface_v2_destroy(popup);
        surfaceOwner.reset();
        popup = nullptr;
        surface = nullptr;
        owner = nullptr;
        preferredScale = 0;
    }
    Frame show(zwp_input_method_v2 *im, const Model &m, double scale) {
        if (!im || !ready()) return {};
        if (owner != im) {
            hide();
            surface = wl_compositor_create_surface(compositor);
            if (!surface) return {};
            surfaceOwner = std::make_unique<fcitx::wayland::WlSurface>(surface);
#ifndef WANXIANG_WL_SURFACE_V4
            surfaceOwner->preferredBufferScale().connect([this](int32_t value) {
                preferredScale = std::clamp(value, 1, 4);
            });
#endif
            // The compositor, not a global screen coordinate, anchors this role.
            popup = zwp_input_method_v2_get_input_popup_surface(im, surface);
            if (!popup) { hide(); return {}; }
            static const zwp_input_popup_surface_v2_listener listener{
                [](void *, zwp_input_popup_surface_v2 *, int32_t, int32_t, int32_t, int32_t) {}
            };
            zwp_input_popup_surface_v2_add_listener(popup, &listener, this);
            owner = im;
        }
        const int ratio = preferredScale ? preferredScale : int(std::ceil(std::clamp(scale, 1., 4.)));
        auto f = renderPopup(m, 840, ratio);
        if (!f.image) return {};
        auto *buffer = copyBuffer(shm, f.image.get());
        if (!buffer) return {};
        auto *region = wl_compositor_create_region(compositor);
        if (!region) { wl_buffer_destroy(buffer); return {}; }
        for (auto r : {f.body, f.strip})
            if (r.w && r.h) wl_region_add(region, r.x, r.y, r.w, r.h);
        wl_surface_set_input_region(surface, region);
        wl_region_destroy(region);
        wl_surface_set_buffer_scale(surface, ratio);
        wl_surface_attach(surface, buffer, 0, 0);
        wl_surface_damage_buffer(surface, 0, 0, f.width * ratio, f.height * ratio);
        wl_surface_commit(surface);
        wl_buffer_destroy(buffer);
        return f;
    }
};

class Wayland final : public Window {
    fcitx::AddonInstance &frontend;
    std::map<std::string, std::unique_ptr<Display>> displays;
    Hook created, closed;
    Display *find(fcitx::InputContext &ic) const {
        if (ic.frontendName() != "wayland_v2") return nullptr;
        auto it = displays.find(ic.display());
        return it == displays.end() ? nullptr : it->second.get();
    }
    zwp_input_method_v2 *method(fcitx::InputContext &ic) const {
        return fcitx::wayland::rawPointer(frontend.call<fcitx::IWaylandIMModule::getInputMethodV2>(&ic));
    }
public:
    Wayland(fcitx::AddonInstance &module, fcitx::AddonInstance &im, Dispatch fn) : frontend(im) {
        created = module.call<fcitx::IWaylandModule::addConnectionCreatedCallback>(
            [this, fn](const auto &, auto *display, fcitx::FocusGroup *group) {
                displays[group->display()] = std::make_unique<Display>(display, fn);
            });
        closed = module.call<fcitx::IWaylandModule::addConnectionClosedCallback>(
            [this](const std::string &name, auto *) { displays.erase("wayland:" + name); });
    }
    bool accepts(fcitx::InputContext &ic) const override {
        auto *d = find(ic);
        return d && d->ready() && method(ic);
    }
    Frame show(fcitx::InputContext &ic, const Model &m, const fcitx::Rect &, bool) override {
        if (auto *d = find(ic)) return d->show(method(ic), m, ic.scaleFactor());
        return {};
    }
    void hide() override { for (auto &[_, d] : displays) d->hide(); }
};
} // namespace

std::unique_ptr<Window> waylandWindow(fcitx::Instance &instance, Dispatch fn) {
    auto *wl = instance.addonManager().addon("wayland", false);
    auto *im = instance.addonManager().addon("waylandim", false);
    if (!wl || !im || !im->addonInfo()) return {};
    // waylandim exports a C++ wrapper, not an installed stable C ABI. Limit
    // the bridge to the audited Fcitx release family, never guess its layout.
    const auto &v = im->addonInfo()->version();
    if (v.major() != 5 || v.minor() != 1 || v.patch() < 12 || v.patch() > 25 ||
        v.isPreRelease() || v.toString() != fcitx::Instance::version()) return {};
#ifdef WANXIANG_WL_SURFACE_V4
    if (v.patch() != 12) return {};
#else
    if (v.patch() == 12) return {};
#endif
    return std::make_unique<Wayland>(*wl, *im, std::move(fn));
}
} // namespace wanxiang::panel
