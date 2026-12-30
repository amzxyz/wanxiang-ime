#include "stdafx.h"
#include "WeaselIPC.h"
#include "WeaselTSF.h"
#include <KeyEvent.h>
#include "CandidateList.h"
#include "LanguageBar.h"

namespace {
// Only register live, numbered auxiliary slots. Avoid global keyboard hooks,
// system hotkeys and either-Alt bindings (AltGr must keep working).
constexpr size_t kAltDown = 10, kAltUp = 11;
GUID PanelBindingId(size_t slot) {
  return {static_cast<DWORD>(0xc8276a30 + slot), 0x63d8, 0x4fa7,
          {0x84, 0x3b, 0x58, 0xd2, 0x8e, 0x68, 0x1c, 0xdf}};
}
TF_PRESERVEDKEY PanelBinding(size_t slot) {
  if (slot == kAltDown)
    return {VK_MENU, TF_MOD_LALT};
  if (slot == kAltUp)
    return {VK_MENU, TF_MOD_ON_KEYUP};
  return {static_cast<UINT>('0' + (slot + 1) % 10), TF_MOD_LALT};
}
}  // namespace

static weasel::KeyEvent prevKeyEvent;
static BOOL prevfEaten = FALSE;
static int keyCountToSimulate = 0;

// Returns whether the server supplied a new reply for _UpdateComposition.
bool WeaselTSF::_ProcessKeyEvent(ITfContext* context,
                                 WPARAM wParam,
                                 LPARAM lParam,
                                 BOOL* pfEaten) {
  // when _IsKeyboardDisabled don't eat the key,
  // when keyboard closable and keyboard closed, don't eat the key
  if ((_isToOpenClose && !_IsKeyboardOpen()) || _IsKeyboardDisabled()) {
    *pfEaten = FALSE;
    return false;
  }

  // if server connection is Not OK, don't eat it.
  if (!_EnsureServerConnected()) {
    *pfEaten = FALSE;
    return false;
  }
  weasel::KeyEvent ke;
  if (!GetKeyboardState(_lpbKeyState))
    ZeroMemory(_lpbKeyState, sizeof(_lpbKeyState));
  if (!ConvertKeyEvent(static_cast<UINT>(wParam), lParam, _lpbKeyState, ke)) {
    /* Unknown key event */
    *pfEaten = FALSE;
    return false;
  } else {
    // Some hosts only forward WM_SYSKEYDOWN for the digit. The displayed
    // revision is sufficient to select the slot without synthesising Alt.
    const KeyInfo info(lParam);
    if (_lastPanelDigit) {
      const bool duplicate = wParam == _lastPanelDigit &&
                             (info.isKeyUp || info.prevKeyState);
      if (info.isKeyUp || !duplicate)
        _lastPanelDigit = 0;
      if (duplicate) {
        *pfEaten = TRUE;
        return false;
      }
    }
    if (context && context == _pEditSessionContext &&
        IsLeftAltDigit(static_cast<UINT>(wParam), info, _lpbKeyState) &&
        _SelectAuxiliaryKey(static_cast<UINT>(wParam))) {
      *pfEaten = TRUE;
      return true;
    }
    // Swap up and down when the vertical list reverses.
    if (_cand->GetIsReposition() && !(ke.mask & (ibus::ALT_MASK | ibus::CONTROL_MASK))) {
      if (ke.keycode == ibus::Up)
        ke.keycode = ibus::Down;
      else if (ke.keycode == ibus::Down)
        ke.keycode = ibus::Up;
    }
    if (!keyCountToSimulate) {
      const auto editor = _CaptureEditorContext(context);
      *pfEaten =
          (BOOL)m_client.ProcessKeyEvent(ke, editor ? &*editor : nullptr);
    } else if (ke.keycode == ibus::Caps_Lock) {
      // The synthetic key must not reach Rime, but its real lock state must.
      m_client.FocusIn();
    }

    if (ke.keycode == ibus::Caps_Lock) {
      if (prevKeyEvent.keycode == ibus::Caps_Lock && prevfEaten == TRUE &&
          (ke.mask & ibus::RELEASE_MASK) && (!keyCountToSimulate)) {
        if ((GetKeyState(VK_CAPITAL) & 0x01)) {
          if (_committed || (!*pfEaten && _status.composing)) {
            keyCountToSimulate = 2;
            INPUT inputs[2];
            inputs[0].type = INPUT_KEYBOARD;
            inputs[0].ki = {VK_CAPITAL, 0, 0, 0, 0};
            inputs[1].type = INPUT_KEYBOARD;
            inputs[1].ki = {VK_CAPITAL, 0, KEYEVENTF_KEYUP, 0, 0};
            ::SendInput(sizeof(inputs) / sizeof(INPUT), inputs, sizeof(INPUT));
          }
        }
        *pfEaten = TRUE;
      }
      if (keyCountToSimulate)
        keyCountToSimulate--;
      if (_pLangBarButton)
        _pLangBarButton->RefreshCapsLock();
    }

    prevfEaten = *pfEaten;
    prevKeyEvent = ke;
  }
  return true;
}

STDMETHODIMP WeaselTSF::OnSetFocus(BOOL fForeground) {
  if (fForeground) {
    m_client.FocusIn();
    if (_pLangBarButton)
      _pLangBarButton->RefreshCapsLock();
  } else {
    _UpdatePanelKeys(nullptr);
    _lastPanelDigit = 0;
    _pendingDownKey = _pendingUpKey = 0;
    _InvalidateEditorContext(true);
    m_client.FocusOut();
    _AbortComposition();
  }

  return S_OK;
}

/* Some apps sends strange OnTestKeyDown/OnKeyDown combinations:
 *  Some sends OnKeyDown() only. (QQ2012)
 *  Some sends multiple OnTestKeyDown() for a single key event. (MS WORD 2010
 * x64)
 *
 * Deduplicate only the same virtual key. A tested Alt may have no matching
 * OnKeyDown before the first number arrives.
 */

STDMETHODIMP WeaselTSF::OnTestKeyDown(ITfContext* pContext,
                                      WPARAM wParam,
                                      LPARAM lParam,
                                      BOOL* pfEaten) {
  _pendingUpKey = 0;
  if (_pendingDownKey && _pendingDownKey == wParam) {
    *pfEaten = TRUE;
    return S_OK;
  }
  _pendingDownKey = 0;
  if (_ProcessKeyEvent(pContext, wParam, lParam, pfEaten))
    _UpdateComposition(pContext);
  if (*pfEaten)
    _pendingDownKey = wParam;
  return S_OK;
}

STDMETHODIMP WeaselTSF::OnKeyDown(ITfContext* pContext,
                                  WPARAM wParam,
                                  LPARAM lParam,
                                  BOOL* pfEaten) {
  _pendingUpKey = 0;
  if (_pendingDownKey && _pendingDownKey == wParam) {
    _pendingDownKey = 0;
    *pfEaten = TRUE;
  } else {
    _pendingDownKey = 0;
    if (_ProcessKeyEvent(pContext, wParam, lParam, pfEaten))
      _UpdateComposition(pContext);
  }
  return S_OK;
}

STDMETHODIMP WeaselTSF::OnTestKeyUp(ITfContext* pContext,
                                    WPARAM wParam,
                                    LPARAM lParam,
                                    BOOL* pfEaten) {
  _pendingDownKey = 0;
  if (_pendingUpKey && _pendingUpKey == wParam) {
    *pfEaten = TRUE;
    return S_OK;
  }
  _pendingUpKey = 0;
  if (_ProcessKeyEvent(pContext, wParam, lParam, pfEaten))
    _UpdateComposition(pContext);
  if (*pfEaten)
    _pendingUpKey = wParam;
  return S_OK;
}

STDMETHODIMP WeaselTSF::OnKeyUp(ITfContext* pContext,
                                WPARAM wParam,
                                LPARAM lParam,
                                BOOL* pfEaten) {
  _pendingDownKey = 0;
  if (_pendingUpKey && _pendingUpKey == wParam) {
    _pendingUpKey = 0;
    *pfEaten = TRUE;
  } else {
    _pendingUpKey = 0;
    if (_ProcessKeyEvent(pContext, wParam, lParam, pfEaten) && !_async_edit)
      _UpdateComposition(pContext);
  }
  return S_OK;
}

bool WeaselTSF::_SelectAuxiliaryKey(UINT key) {
  weasel::PanelRequest request;
  if (!_numberedSlots || !_status.composing ||
      !_cand->CurrentPanel().auxiliary_shortcut(key, request) ||
      request.revision != _panelKeyRevision ||
      !m_client.PanelAction(request))
    return false;
  _lastPanelDigit = key;
  return true;
}

STDMETHODIMP WeaselTSF::OnPreservedKey(ITfContext* pContext,
                                       REFGUID rguid,
                                       BOOL* pfEaten) {
  *pfEaten = FALSE;
  if (!_registeredPanelKeys || !_status.composing || !pContext ||
      pContext != _pEditSessionContext || (_isToOpenClose && !_IsKeyboardOpen()) ||
      _IsKeyboardDisabled())
    return S_OK;
  for (size_t slot = 0; slot <= kAltUp; ++slot) {
    if (!(_registeredPanelKeys & (1u << slot)) ||
        !IsEqualGUID(rguid, PanelBindingId(slot)))
      continue;
    if (slot < kAltDown) {
      const auto digit = PanelBinding(slot).uVKey;
      if (_lastPanelDigit == digit) {
        *pfEaten = TRUE;
        return S_OK;
      }
      *pfEaten = _SelectAuxiliaryKey(digit);
    } else {
      _lastPanelDigit = 0;
      const auto mask = slot == kAltUp ? ibus::RELEASE_MASK : 0;
      *pfEaten = m_client.ProcessKeyEvent(weasel::KeyEvent(ibus::Alt_L, mask));
    }
    if (*pfEaten)
      _UpdateComposition(pContext);
    break;
  }
  return S_OK;
}

BOOL WeaselTSF::_InitKeyEventSink() {
  com_ptr<ITfKeystrokeMgr> pKeystrokeMgr;
  HRESULT hr;

  if (_pThreadMgr->QueryInterface(&pKeystrokeMgr) != S_OK)
    return FALSE;

  hr = pKeystrokeMgr->AdviseKeyEventSink(_tfClientId, (ITfKeyEventSink*)this,
                                         TRUE);

  return (hr == S_OK);
}

void WeaselTSF::_UninitKeyEventSink() {
  com_ptr<ITfKeystrokeMgr> pKeystrokeMgr;

  if (_pThreadMgr->QueryInterface(&pKeystrokeMgr) != S_OK)
    return;

  pKeystrokeMgr->UnadviseKeyEventSink(_tfClientId);
}

void WeaselTSF::_UpdatePanelKeys(const weasel::PanelData* panel) {
  const size_t count = panel ? panel->numbered_slots() : 0;
  _panelKeyRevision = count ? panel->revision : 0;
  if (_numberedSlots == count)
    return;
  _numberedSlots = count;
  com_ptr<ITfKeystrokeMgr> manager;
  if (!_pThreadMgr || _pThreadMgr->QueryInterface(&manager) != S_OK)
    return;
  for (size_t i = 0; i <= kAltUp; ++i) {
    const DWORD bit = 1u << i;
    const bool wanted = i < count || (count && i >= kAltDown);
    if (wanted == ((_registeredPanelKeys & bit) != 0))
      continue;
    const auto id = PanelBindingId(i);
    const auto key = PanelBinding(i);
    if (wanted) {
      if (manager->PreserveKey(_tfClientId, id, &key, nullptr, 0) == S_OK)
        _registeredPanelKeys |= bit;
    } else {
      manager->UnpreserveKey(id, &key);
      _registeredPanelKeys &= ~bit;
    }
  }
}
