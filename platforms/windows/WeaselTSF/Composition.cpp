#include "stdafx.h"
#include "WeaselTSF.h"
#include "EditSession.h"
#include "ResponseParser.h"
#include "CandidateList.h"
#include <utility>
#include <WeaselDpi.h>

namespace {

bool IsCaretRect(const RECT& rect, const RECT& view) {
  return rect.right >= rect.left && rect.bottom > rect.top &&
         (IsRectEmpty(&view) ||
          (rect.left >= view.left && rect.left < view.right &&
           rect.bottom > view.top && rect.top < view.bottom));
}

HWND GetEditorWindow(ITfContextView* view) {
  HWND window = nullptr;
  if (FAILED(view->GetWnd(&window)) || !IsWindow(window))
    window = GetFocus();
  return window && IsWindow(window) ? window : nullptr;
}

RECT GetEditorBounds(ITfContextView* view, HWND root) {
  RECT bounds{};
  if (view->GetScreenExt(&bounds) == S_OK && !IsRectEmpty(&bounds))
    return weasel::ToPhysicalScreenRect(root, bounds);

  weasel::ThreadDpiAwarenessScope dpi_scope;
  bounds = {};
  if (root && !IsIconic(root))
    GetWindowRect(root, &bounds);
  return bounds;
}

RECT GetWindowCaret(HWND window, HWND root) {
  if (!window || !root)
    return {};
  GUITHREADINFO info{};
  info.cbSize = sizeof(info);
  const auto thread = GetWindowThreadProcessId(window, nullptr);
  if (!thread || !GetGUIThreadInfo(thread, &info) || !info.hwndCaret ||
      GetAncestor(info.hwndCaret, GA_ROOT) != root)
    return {};

  // The caret belongs to a client window, which can have a different
  // origin and DPI awareness from the top-level window.
  const auto& api = weasel::GetUser32DpiApi();
  weasel::ThreadDpiAwarenessScope caret_scope(
      api.get_window_context ? api.get_window_context(info.hwndCaret)
                             : nullptr);
  POINT start{info.rcCaret.left, info.rcCaret.top};
  POINT end{info.rcCaret.right, info.rcCaret.bottom};
  if (!ClientToScreen(info.hwndCaret, &start) ||
      !ClientToScreen(info.hwndCaret, &end))
    return {};
  if (end.x < start.x)
    std::swap(start.x, end.x);
  return weasel::ToPhysicalScreenRect(info.hwndCaret,
                                      {start.x, start.y, end.x, end.y});
}

}  // namespace

/* Start Composition */
class CStartCompositionEditSession : public CEditSession {
 public:
  CStartCompositionEditSession(com_ptr<WeaselTSF> pTextService,
                               com_ptr<ITfContext> pContext,
                               bool update_position)
      : CEditSession(pTextService, pContext),
        _updatePosition(update_position) {}

  /* ITfEditSession */
  STDMETHODIMP DoEditSession(TfEditCookie ec);

 private:
  bool _updatePosition;
};

STDMETHODIMP CStartCompositionEditSession::DoEditSession(TfEditCookie ec) {
  com_ptr<ITfInsertAtSelection> insert;
  com_ptr<ITfRange> range;
  com_ptr<ITfContextComposition> context_composition;
  com_ptr<ITfComposition> composition;
  if (FAILED(_pContext->QueryInterface(&insert)) ||
      insert->InsertTextAtSelection(ec, TF_IAS_QUERYONLY, nullptr, 0, &range) !=
          S_OK ||
      !range || FAILED(_pContext->QueryInterface(&context_composition)) ||
      context_composition->StartComposition(ec, range, _pTextService,
                                            &composition) != S_OK ||
      !composition) {
    if (_updatePosition)
      _pTextService->_FlushPendingUI();
    return E_FAIL;
  }

  _pTextService->_SetComposition(composition);
  range->Collapse(ec, TF_ANCHOR_END);
  TF_SELECTION selection{range, {TF_AE_NONE, FALSE}};
  _pContext->SetSelection(ec, 1, &selection);

  if (_updatePosition)
    _pTextService->_UpdateCompositionWindow(_pContext);
  return S_OK;
}

void WeaselTSF::_StartComposition(com_ptr<ITfContext> pContext,
                                  bool update_position) {
  com_ptr<CStartCompositionEditSession> session;
  session.Attach(
      new CStartCompositionEditSession(this, pContext, update_position));
  _cand->StartUI();
  HRESULT result = E_FAIL;
  const HRESULT request = pContext->RequestEditSession(
      _tfClientId, session, TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &result);
  if (update_position && (FAILED(request) || FAILED(result)))
    _FlushPendingUI();
}

/* End Composition */
class CEndCompositionEditSession : public CEditSession {
 public:
  CEndCompositionEditSession(com_ptr<WeaselTSF> pTextService,
                             com_ptr<ITfContext> pContext,
                             com_ptr<ITfComposition> pComposition,
                             BOOL clear = TRUE)
      : CEditSession(pTextService, pContext), _clear(clear) {
    _pComposition = pComposition;
  }

  /* ITfEditSession */
  STDMETHODIMP DoEditSession(TfEditCookie ec);

 private:
  com_ptr<ITfComposition> _pComposition;
  BOOL _clear;
};

STDMETHODIMP CEndCompositionEditSession::DoEditSession(TfEditCookie ec) {
  /* Clear the dummy text we set before, if any. */
  if (_pComposition == nullptr)
    return S_OK;
  // Avoid null pointer dereference
  if (!_pTextService || !_pContext)
    return S_OK;

  _pTextService->_ClearCompositionDisplayAttributes(ec, _pContext);

  com_ptr<ITfRange> pCompositionRange;
  if (_clear && _pComposition->GetRange(&pCompositionRange) == S_OK)
    pCompositionRange->SetText(ec, 0, L"", 0);

  // Drop ownership before EndComposition(). Some applications notify
  // OnCompositionTerminated synchronously while the old composition ends.
  // Keeping it as the current composition makes that normal notification
  // look like an external abort and can clear a new Rime composition during
  // auto-commit.
  if (_pTextService && _pTextService->_IsCurrentComposition(_pComposition))
    _pTextService->_FinalizeComposition();
  _pComposition->EndComposition(ec);
  return S_OK;
}

void WeaselTSF::_EndComposition(com_ptr<ITfContext> pContext,
                                BOOL clear,
                                BOOL endUI) {
  CEndCompositionEditSession* pEditSession;
  HRESULT hr;
  com_ptr<ITfComposition> pComposition = _pComposition;

  if (endUI)
    _cand->EndUI();
  if ((pEditSession = new CEndCompositionEditSession(
           this, pContext, pComposition, clear)) != NULL) {
    pContext->RequestEditSession(_tfClientId, pEditSession,
                                 TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hr);
    pEditSession->Release();
  }
}

/* Get Text Extent */
class CGetTextExtentEditSession : public CEditSession {
 public:
  CGetTextExtentEditSession(com_ptr<WeaselTSF> pTextService,
                            com_ptr<ITfContext> pContext,
                            com_ptr<ITfContextView> pContextView,
                            com_ptr<ITfComposition> pComposition,
                            bool enhancedPosition)
      : CEditSession(pTextService, pContext) {
    _pContextView = pContextView;
    _pComposition = pComposition;
    _enhancedPosition = enhancedPosition;
  }

  /* ITfEditSession */
  STDMETHODIMP DoEditSession(TfEditCookie ec);

 private:
  com_ptr<ITfContextView> _pContextView;
  com_ptr<ITfComposition> _pComposition;
  bool _enhancedPosition;
};

STDMETHODIMP CGetTextExtentEditSession::DoEditSession(TfEditCookie ec) {
  if (!_pTextService->_IsCurrentComposition(_pComposition))
    return S_OK;

  const HWND window = GetEditorWindow(_pContextView);
  const HWND root = window ? GetAncestor(window, GA_ROOT) : nullptr;
  const RECT view = GetEditorBounds(_pContextView, root);
  const auto update_position = [&](ITfRange* range, TfAnchor anchor) {
    RECT rect{};
    BOOL clipped = FALSE;
    if (!range || FAILED(range->Collapse(ec, anchor)) ||
        _pContextView->GetTextExt(ec, range, &rect, &clipped) != S_OK ||
        clipped || !IsCaretRect(rect, RECT{}))
      return false;
    rect = weasel::ToPhysicalScreenRect(root, rect);
    if (!IsCaretRect(rect, view))
      return false;
    _pTextService->_SetCompositionPosition(rect);
    return true;
  };

  com_ptr<ITfRange> range;
  if (_pComposition->GetRange(&range) == S_OK &&
      update_position(range, TF_ANCHOR_START))
    return S_OK;

  TF_SELECTION selection{};
  ULONG count = 0;
  if (_pContext->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &selection,
                              &count) == S_OK &&
      count == 1) {
    com_ptr<ITfRange> caret;
    caret.Attach(selection.range);
    if (update_position(caret, TF_ANCHOR_END))
      return S_OK;
  }

  const RECT caret = GetWindowCaret(window, root);
  if (IsCaretRect(caret, view)) {
    _pTextService->_SetCompositionPosition(caret);
  } else if (_enhancedPosition && !IsRectEmpty(&view)) {
    _pTextService->_SetCompositionPosition(
        {view.left, view.top, view.left, view.top});
  } else {
    // This host cannot supply an anchor yet. Keep candidates usable, and
    // let the existing layout-change notification retry the position.
    _pTextService->_FlushPendingUI();
  }
  return S_OK;
}

/* Composition Window Handling */
BOOL WeaselTSF::_UpdateCompositionWindow(com_ptr<ITfContext> pContext) {
  com_ptr<ITfContextView> pContextView;
  if (pContext->GetActiveView(&pContextView) != S_OK || !pContextView) {
    _FlushPendingUI();
    return FALSE;
  }
  com_ptr<CGetTextExtentEditSession> pEditSession;
  pEditSession.Attach(
      new CGetTextExtentEditSession(this, pContext, pContextView, _pComposition,
                                    _cand->style().enhanced_position));
  HRESULT result = E_FAIL;
  const HRESULT request = pContext->RequestEditSession(
      _tfClientId, pEditSession, TF_ES_ASYNCDONTCARE | TF_ES_READ, &result);
  if (SUCCEEDED(request) && SUCCEEDED(result))
    return TRUE;
  _FlushPendingUI();
  return FALSE;
}

void WeaselTSF::_SetCompositionPosition(const RECT& rc) {
  m_client.UpdateInputPosition(rc);
  _cand->UpdateInputPosition(rc);
  _FlushPendingUI();
}

void WeaselTSF::_FlushPendingUI() {
  if (!_pendingUIContext)
    return;
  auto context = std::move(_pendingUIContext);
  auto status = _pendingUIStatus;
  _UpdateUI(*context, status);
}

/* Inline Preedit */
class CInlinePreeditEditSession : public CEditSession {
 public:
  CInlinePreeditEditSession(com_ptr<WeaselTSF> pTextService,
                            com_ptr<ITfContext> pContext,
                            com_ptr<ITfComposition> pComposition,
                            const std::shared_ptr<weasel::Context> context)
      : CEditSession(pTextService, pContext),
        _pComposition(pComposition),
        _context(context) {}

  /* ITfEditSession */
  STDMETHODIMP DoEditSession(TfEditCookie ec);

 private:
  com_ptr<ITfComposition> _pComposition;
  const std::shared_ptr<weasel::Context> _context;
};

STDMETHODIMP CInlinePreeditEditSession::DoEditSession(TfEditCookie ec) {
  std::wstring preedit = _context->preedit.str;

  com_ptr<ITfRange> pRangeComposition;
  if (_pComposition == nullptr)
    return E_FAIL;
  if ((_pComposition->GetRange(&pRangeComposition)) != S_OK)
    return E_FAIL;

  if ((pRangeComposition->SetText(ec, 0, preedit.c_str(),
                                  static_cast<LONG>(preedit.length()))) != S_OK)
    return E_FAIL;

  /* TODO: Check the availability and correctness of these values */
  int sel_cursor = -1;
  for (size_t i = 0; i < _context->preedit.attributes.size(); i++) {
    if (_context->preedit.attributes.at(i).type == weasel::HIGHLIGHTED) {
      sel_cursor = _context->preedit.attributes.at(i).range.cursor;
      break;
    }
  }

  _pTextService->_SetCompositionDisplayAttributes(ec, _pContext,
                                                  pRangeComposition);

  /* Set caret */
  LONG cch;
  TF_SELECTION tfSelection;
  if (sel_cursor < 0) {
    pRangeComposition->Collapse(ec, TF_ANCHOR_END);
  } else {
    pRangeComposition->Collapse(ec, TF_ANCHOR_START);
    pRangeComposition->ShiftStart(ec, sel_cursor, &cch, NULL);
  }
  tfSelection.range = pRangeComposition;
  tfSelection.style.ase = TF_AE_NONE;
  tfSelection.style.fInterimChar = FALSE;
  _pContext->SetSelection(ec, 1, &tfSelection);

  return S_OK;
}

BOOL WeaselTSF::_ShowInlinePreedit(
    com_ptr<ITfContext> pContext,
    const std::shared_ptr<weasel::Context> context) {
  com_ptr<CInlinePreeditEditSession> pEditSession;
  pEditSession.Attach(
      new CInlinePreeditEditSession(this, pContext, _pComposition, context));
  if (pEditSession != NULL) {
    HRESULT hr;
    pContext->RequestEditSession(_tfClientId, pEditSession,
                                 TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hr);
  }
  return TRUE;
}

/* Update Composition */
class CInsertTextEditSession : public CEditSession {
 public:
  CInsertTextEditSession(com_ptr<WeaselTSF> pTextService,
                         com_ptr<ITfContext> pContext,
                         com_ptr<ITfComposition> pComposition,
                         const std::wstring& text)
      : CEditSession(pTextService, pContext),
        _text(text),
        _pComposition(pComposition) {}

  /* ITfEditSession */
  STDMETHODIMP DoEditSession(TfEditCookie ec);

 private:
  std::wstring _text;
  com_ptr<ITfComposition> _pComposition;
};

STDMETHODIMP CInsertTextEditSession::DoEditSession(TfEditCookie ec) {
  com_ptr<ITfRange> pRange;
  TF_SELECTION tfSelection;
  HRESULT hRet = S_OK;

  if (_pComposition == nullptr)
    return E_FAIL;
  if (FAILED(_pComposition->GetRange(&pRange)))
    return E_FAIL;

  if (FAILED(pRange->SetText(ec, 0, _text.c_str(),
                             static_cast<LONG>(_text.length()))))
    return E_FAIL;

  /* update the selection to an insertion point just past the inserted text. */
  pRange->Collapse(ec, TF_ANCHOR_END);

  tfSelection.range = pRange;
  tfSelection.style.ase = TF_AE_NONE;
  tfSelection.style.fInterimChar = FALSE;

  _pContext->SetSelection(ec, 1, &tfSelection);

  return hRet;
}

BOOL WeaselTSF::_InsertText(com_ptr<ITfContext> pContext,
                            const std::wstring& text) {
  CInsertTextEditSession* pEditSession;
  HRESULT hr;

  if ((pEditSession = new CInsertTextEditSession(this, pContext, _pComposition,
                                                 text)) != NULL) {
    pContext->RequestEditSession(_tfClientId, pEditSession,
                                 TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hr);
    pEditSession->Release();
  }

  return TRUE;
}

void WeaselTSF::_UpdateComposition(com_ptr<ITfContext> pContext) {
  HRESULT hr;

  _pEditSessionContext = pContext;

  _pEditSessionContext->RequestEditSession(
      _tfClientId, this, TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hr);
  _async_edit = !!(hr == TF_S_ASYNC);
}

/* Composition State */
STDMETHODIMP WeaselTSF::OnCompositionTerminated(TfEditCookie ecWrite,
                                                ITfComposition* pComposition) {
  // NOTE:
  // This will be called when an edit session ended up with an empty composition
  // string, Even if it is closed normally. Silly M$.

  // EndComposition() may generate this callback for the composition we just
  // closed. Only an active, matching composition is an external termination.
  if (!_IsCurrentComposition(pComposition))
    return S_OK;

  // A host may terminate the empty TSF composition used for a non-inline
  // preedit. Keep Rime's composing state; the next key will create a fresh
  // TSF composition. Only an inactive Rime session should be aborted here.
  if (_status.composing) {
    _FinalizeComposition();
    return S_OK;
  }

  _AbortComposition();
  return S_OK;
}

void WeaselTSF::_AbortComposition(bool clear) {
  _pendingUIContext.reset();
  m_client.ClearComposition();
  if (_IsComposing()) {
    _EndComposition(_pEditSessionContext, clear);
  } else {
    // The host may terminate the TSF composition before focus-loss cleanup.
    // End the candidate UI even when the composition pointer is already gone.
    _cand->EndUI();
  }
  _committed = TRUE;
  _cand->Destroy();
}

void WeaselTSF::_FinalizeComposition() {
  _pComposition = nullptr;
}

void WeaselTSF::_SetComposition(com_ptr<ITfComposition> pComposition) {
  _pComposition = pComposition;
}

BOOL WeaselTSF::_IsComposing() {
  return _pComposition != NULL;
}

BOOL WeaselTSF::_IsCurrentComposition(ITfComposition* pComposition) {
  return _pComposition != nullptr && _pComposition == pComposition;
}
