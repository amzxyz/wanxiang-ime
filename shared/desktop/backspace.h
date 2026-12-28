// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <stdbool.h>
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
