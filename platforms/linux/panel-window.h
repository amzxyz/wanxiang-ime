// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "panel-layout.h"
#include <fcitx-utils/rect.h>
#include <fcitx/inputcontext.h>
#include <functional>

namespace fcitx { class Instance; }
namespace wanxiang::panel {
enum class Pointer { Down, Up, Context, Previous, Next, Cancel };
using Dispatch = std::function<void(Pointer, int, int)>;

// Borrow the display and event loop from Fcitx. Never open a competing IM
// connection, take the keyboard focus or dispatch the host's queue.
class Window {
public:
    virtual ~Window() = default;
    virtual bool accepts(fcitx::InputContext &) const = 0;
    virtual Frame show(fcitx::InputContext &, const Model &, const fcitx::Rect &start,
                       bool caretAtEnd) = 0;
    virtual void hide() = 0;
};

std::unique_ptr<Window> x11Window(fcitx::Instance &, Dispatch);
std::unique_ptr<Window> waylandWindow(fcitx::Instance &, Dispatch);
} // namespace wanxiang::panel
