// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <memory>
#include <rime_api.h>

namespace fcitx {
class InputContext;
namespace rime {
class RimeEngine;

class WanxiangPanel {
public:
    explicit WanxiangPanel(RimeEngine &);
    ~WanxiangPanel();
    bool available(InputContext &) const;
    void update(InputContext &, const RimePanelSnapshot &);
    void hide(InputContext *owner = nullptr);

private:
    struct Controller;
    std::shared_ptr<Controller> controller_;
};
} // namespace rime
} // namespace fcitx
