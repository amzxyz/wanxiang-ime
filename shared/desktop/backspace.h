// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <stdbool.h>
#include <string.h>
#include <stdint.h>
#include <rime_api.h>

// One per input context. A fresh press is authoritative even without a key-up.
typedef struct {
  bool stopped;
} WXBackspaceGuard;

// All three adapters have already converted the event to Rime's X11 key and
// modifier values. The Windows SDK exports rime_api.h without X11 headers.
static inline bool WXProcessDesktopKey(WXBackspaceGuard *guard,
                                       const RIME_FLAVORED(RimeApi) *api,
                                       RimeSessionId session, int key, int mask,
                                       bool repeat) {
  enum { WXBackspaceKey = 0xff08, WXCapsLockMask = 1 << 1 };
  bool had_input = false;
  if (key == WXBackspaceKey && (mask & ~WXCapsLockMask) == 0) {
    const char *input = api->get_input(session);
    had_input = input && *input;
    if (repeat && guard->stopped && input && !*input)
      return true;
  }
  guard->stopped = false;
  const bool handled = api->process_key(session, key, mask);
  if (handled && had_input) {
    // get_input points into the session. Never retain it across process_key.
    const char *remaining = api->get_input(session);
    guard->stopped = remaining && !*remaining;
  }
  return handled;
}

#ifdef RIME_EVO_PANEL
// Route a fresh arrow only at the end of the raw UTF-8 input. Leave
// selection, revision checking and commit handling to the panel API.
static inline bool WXRoutePanelArrow(const RIME_FLAVORED(RimeApi) *api,
                                     RimeSessionId session, int key, int mask,
                                     bool repeat) {
  enum { WXLeft = 0xff51, WXRight = 0xff53, WXLock = 2 };
  if ((key != WXLeft && key != WXRight) || (mask & ~WXLock) || !session ||
      !RIME_API_AVAILABLE(api, panel_action))
    return false;
  const char *input = api->get_input(session);
  if (!input || !*input || strlen(input) != api->get_caret_pos(session))
    return false;
  const RimePanelSnapshot *frame = api->get_panel_snapshot(session);
  if (!frame) return false;
  const bool eligible = !frame->expanded && !frame->emoji_open &&
                        frame->num_candidates && frame->num_aux;
  const bool focused = frame->auxiliary_focus != 0;
  const uint64_t revision = frame->revision;
  api->free_panel_snapshot(frame);
  const bool enter = key == WXRight;
  if (!eligible) return false;
  if (repeat || enter == focused) return enter;
  return api->panel_action(session, revision,
                           enter ? RIME_PANEL_FOCUS_AUX : RIME_PANEL_FOCUS_MAIN, 0);
}
#endif
