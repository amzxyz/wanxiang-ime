// SPDX-License-Identifier: GPL-3.0-only
#include "wanxiang-panel.h"
#include "panel-window.h"
#include "rimeengine.h"

#include <fcitx/inputpanel.h>
#include <fcitx/userinterfacemanager.h>
#include <utility>

namespace fcitx::rime {
namespace wp = ::wanxiang::panel;

struct WanxiangPanel::Controller : std::enable_shared_from_this<Controller> {
    explicit Controller(RimeEngine &e) : engine(e) {
        auto &instance = *engine.instance();
        auto dispatch = [this](wp::Pointer p, int x, int y) { pointer(p, x, y); };
        x11 = wp::x11Window(instance, dispatch);
        wayland = wp::waylandWindow(instance, dispatch);
        auto watch = [&](EventType type, auto fn) {
            handlers.push_back(instance.watchEvent(type, EventWatcherPhase::Default,
                [this, fn](Event &ev) {
                    auto *ic = static_cast<InputContextEvent &>(ev).inputContext();
                    if (ic && owner.get() == ic) fn(*ic);
                }));
        };
        auto dismiss = [this](InputContext &) { hide(); };
        watch(EventType::InputContextFocusOut, dismiss);
        watch(EventType::InputContextDestroyed, dismiss);
        watch(EventType::InputContextCursorRectChanged, [this](InputContext &ic) {
            if (!ic.inputPanel().customInputPanelCallback()) hide();
            else if (frame.image && ic.cursorRect() != last) paint(ic);
        });
        watch(EventType::InputContextFlushUI, [this](InputContext &ic) {
            if (!ic.inputPanel().customInputPanelCallback()) hide();
        });
    }

    wp::Window *choose(InputContext &ic) const {
        const auto flags = ic.capabilityFlags();
        if (*engine.config().panelMode == PanelMode::System || !ic.hasFocus() ||
            flags.test(CapabilityFlag::ClientSideInputPanel) ||
            flags.test(CapabilityFlag::Password) || flags.test(CapabilityFlag::Sensitive) ||
            ic.inputPanel().customVirtualKeyboardCallback()) return nullptr;
        for (auto *w : {x11.get(), wayland.get()})
            if (w && w->accepts(ic)) return w;
        return nullptr;
    }

    void hide() {
        if (window) window->hide();
        window = nullptr;
        owner.unwatch();
        frame = {};
        model = {};
        pressed.reset();
        retry.reset();
    }

    void update(InputContext &ic, const RimePanelSnapshot &s) {
        auto *backend = choose(ic);
        if (!backend || !(s.num_candidates || s.num_aux || s.num_tips)) {
            if (owner.get() == &ic) hide();
            return;
        }
        if (owner.get() != &ic || window != backend || session != s.session_id) {
            hide();
            owner = ic.watch();
            start = ic.cursorRect();
            window = backend;
        }
        retry.reset();
        if (revision != s.revision) pressed.reset();
        session = s.session_id;
        revision = s.revision;
        const auto &cfg = engine.config();
        model = wp::Model::copy(s, {int(*cfg.panelTheme), *cfg.panelFontSize, *cfg.panelVertical,
                                    *cfg.auxiliaryAlignment == AuxiliaryAlignment::End,
                                    *cfg.panelFont, engine.panelAppearance(),
                                    *cfg.showPaging, *cfg.showEmojiButton});
        if (*cfg.panelMode == PanelMode::Compact && !model.focused) model.aux.clear();
        auto &panel = ic.inputPanel();
        if (!model.emoji) {
            model.code = panel.preedit().toString();
            model.caret = panel.preedit().cursor();
        }
        const auto &inlineText = panel.clientPreedit();
        caretAtEnd = !inlineText.empty() && inlineText.cursor() == int(inlineText.textLength());
        panel.setCustomInputPanelCallback([weak = weak_from_this()](InputContext *ctx) {
            if (auto self = weak.lock(); self && ctx && self->owner.get() == ctx)
                self->paint(*ctx);
        });
    }

    void paint(InputContext &ic) {
        last = ic.cursorRect();
        if (window && choose(ic) == window) {
            frame = window->show(ic, model, start, caretAtEnd);
            if (frame.image) return;
        }
        // No usable position or the display disappeared. Keep the standard
        // InputPanel intact and switch after Fcitx has returned from the callback.
        if (window) window->hide();
        frame = {};
        if (!retry)
            retry = engine.instance()->eventLoop().addDeferEvent([this](EventSource *) {
                auto *ctx = owner.get();
                if (ctx && ctx->hasFocus()) {
                    ctx->inputPanel().setCustomInputPanelCallback({});
                    ctx->updateUserInterface(UserInterfaceComponent::InputPanel);
                }
                hide();
                return false;
            });
    }

    void pointer(wp::Pointer p, int x, int y) {
        using enum wp::Pointer;
        auto *ic = owner.get();
        if (!ic || !ic->hasFocus() || !frame.image) return;
        auto *state = engine.state(ic);
        if (!state || state->session(false) != session) return;
        auto target = frame.hit(x, y);
        if (p == Down) {
            pressed = target;
            return;
        }
        const auto down = std::exchange(pressed, {});
        if (p == Cancel) return;
        if (p == Previous || p == Next) {
            if (p == Previous ? model.previous : model.next)
                state->panelAction(p == Previous ? RIME_PANEL_PREVIOUS : RIME_PANEL_NEXT, 0, revision);
            return;
        }
        if (p == Context || (model.forget && (!target || !target->forget))) {
            model.forget.reset();
            if (p == Context && target && target->action == RIME_PANEL_SELECT_MAIN &&
                !target->forget && !model.emoji)
                model.forget = target->index;
            paint(*ic);
            return;
        }
        if (!target || target != down) return;
        if (target->forget) {
            if (state->panelCurrent(revision)) state->deleteCandidate(int(target->index), true);
        } else {
            state->panelAction(target->action, target->index, revision);
        }
    }

    RimeEngine &engine;
    std::unique_ptr<wp::Window> x11, wayland;
    wp::Window *window = nullptr;
    std::vector<std::unique_ptr<HandlerTableEntryBase>> handlers;
    TrackableObjectReference<InputContext> owner;
    std::unique_ptr<EventSource> retry;
    RimeSessionId session = 0;
    uint64_t revision = 0;
    Rect start, last;
    bool caretAtEnd = false;
    wp::Model model;
    wp::Frame frame;
    std::optional<wp::Command> pressed;
};

WanxiangPanel::WanxiangPanel(RimeEngine &engine)
    : controller_(std::make_shared<Controller>(engine)) {}
WanxiangPanel::~WanxiangPanel() { hide(); }
bool WanxiangPanel::available(InputContext &ic) const { return controller_->choose(ic); }
void WanxiangPanel::update(InputContext &ic, const RimePanelSnapshot &s) {
    controller_->update(ic, s);
}
void WanxiangPanel::hide(InputContext *ic) {
    if (!ic || controller_->owner.get() == ic) controller_->hide();
}
} // namespace fcitx::rime
