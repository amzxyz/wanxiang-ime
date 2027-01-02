#include "WeaselPanel.h"
#include "FullScreenLayout.h"
#include "HorizontalLayout.h"
#include "VHorizontalLayout.h"
#include "VerticalLayout.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iterator>
#include <memory>
#include <resource.h>
#include <InputModeIcon.h>
#include <PanelGeometry.h>
#include <PanelControlGlyph.h>
#include <PanelPalette.h>
#include <PanelRegion.h>
#include <WanxiangBehavior.h>
#include <WeaselDpi.h>
#include <windowsx.h>
#include <wrl/client.h>

namespace fs = std::filesystem;

using namespace weasel;

#define DPI_SCALE(t) (int)(t * m_pD2D->m_dpiScaleLayout)
#define COLORTRANSPARENT(color) ((color & 0xff000000) == 0)
#define COLORNOTTRANSPARENT(color) ((color & 0xff000000) != 0)
#define TRANS_COLOR 0x00000000
#define HALF_ALPHA_COLOR(color) \
  ((((color & 0xff000000) >> 25) & 0xff) << 24) | (color & 0x00ffffff)

namespace {
constexpr UINT WM_WEASEL_REFRESH = WM_APP + 1;

// The inline strip and candidate list are separate surfaces
// in the same HWND, so focus and click handling stay in one TSF session.
int StripGap(const UIStyle& style, const PanelData& panel, int count, float scale) {
  const bool list = style.layout_type == UIStyle::LAYOUT_HORIZONTAL ||
                    style.layout_type == UIStyle::LAYOUT_VERTICAL;
  return count && list && !panel.expanded && !panel.emoji
             ? (std::max)(1, static_cast<int>(2 * scale)) : 0;
}

// Reserve exactly the same hit width before wrapping and during placement.
int PanelActionWidth(int available, int compact, int regular) {
  return (std::clamp)(available / 16, compact, regular);
}

}  // namespace

void LoadIconIfNeed(wstring& oicofile,
                    const wstring& icofile,
                    HICON& hIcon,
                    UINT id) {
  if (oicofile == icofile)
    return;
  if (!oicofile.empty() && hIcon)
    DestroyIcon(hIcon);
  oicofile = icofile;
  const int STATUS_ICON_SIZE = GetSystemMetrics(SM_CXICON);
  HINSTANCE hInstance = GetModuleHandle(NULL);
  if (!icofile.empty() && fs::exists(fs::path(icofile)))
    hIcon =
        (HICON)LoadImage(hInstance, icofile.c_str(), IMAGE_ICON,
                         STATUS_ICON_SIZE, STATUS_ICON_SIZE, LR_LOADFROMFILE);
  else
    hIcon = (HICON)LoadImage(hInstance, MAKEINTRESOURCE(id), IMAGE_ICON,
                             STATUS_ICON_SIZE, STATUS_ICON_SIZE, LR_SHARED);
}

// Custom schema icons are owned handles. Built-in theme icons remain shared.
static void LoadModeOverride(wstring& previous, const wstring& path,
                             HICON& icon) {
  if (previous == path)
    return;
  if (icon)
    DestroyIcon(icon);
  previous = path;
  const int size = GetSystemMetrics(SM_CXICON);
  icon = path.empty() ? nullptr
      : (HICON)LoadImageW(nullptr, path.c_str(), IMAGE_ICON, size, size,
                          LR_LOADFROMFILE);
}

WeaselPanel::WeaselPanel(UI& ui)
    : m_hWnd(nullptr),
      m_ctx(ui.ctx()),
      m_layout(nullptr),
      m_pD2D(nullptr),
      m_status(ui.status()),
      m_in_server(ui.InServer()),
      m_style(ui.style()),
      m_uiCallback(ui.uiCallback()),
      m_panelCallback(ui.panelCallback),
      m_ostyle(ui.ostyle()),
      m_candidateCount(0),
      m_lastCandidateCount(0),
      hide_candidates(false) {
  // Prepare shared graphics resources early to reduce first paint latency.
  m_pD2D = std::make_shared<D2D>(m_style);
  // The UI is linked into both the server EXE and TSF DLL. Resolve the
  // module containing this code rather than the foreground application's EXE.
  HMODULE hInstance = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                             GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         reinterpret_cast<LPCWSTR>(&LoadModeOverride),
                         &hInstance))
    hInstance = GetModuleHandle(nullptr);
  // Floating status tips can overlap any desktop content. Use a self-contained
  // white backing with black glyphs; tray/language-bar use system theme variants.
  m_iconAlpha =
      (HICON)LoadImage(hInstance, MAKEINTRESOURCE(IDI_EN_STATUS), IMAGE_ICON,
                       STATUS_ICON_SIZE, STATUS_ICON_SIZE, LR_SHARED);
  m_iconUpper =
      (HICON)LoadImage(hInstance, MAKEINTRESOURCE(IDI_EN_UPPER_STATUS),
                       IMAGE_ICON, STATUS_ICON_SIZE, STATUS_ICON_SIZE, LR_SHARED);
  m_iconEnabled =
      (HICON)LoadImage(hInstance, MAKEINTRESOURCE(IDI_ZH_STATUS), IMAGE_ICON,
                       STATUS_ICON_SIZE, STATUS_ICON_SIZE, LR_SHARED);
  m_iconFull =
      (HICON)LoadImage(hInstance, MAKEINTRESOURCE(IDI_FULL_SHAPE), IMAGE_ICON,
                       STATUS_ICON_SIZE, STATUS_ICON_SIZE, LR_SHARED);
  m_iconHalf =
      (HICON)LoadImage(hInstance, MAKEINTRESOURCE(IDI_HALF_SHAPE), IMAGE_ICON,
                       STATUS_ICON_SIZE, STATUS_ICON_SIZE, LR_SHARED);
  m_iconDisabled =
      (HICON)LoadImage(hInstance, MAKEINTRESOURCE(IDI_RELOAD), IMAGE_ICON,
                       STATUS_ICON_SIZE, STATUS_ICON_SIZE, LR_SHARED);
}

BOOL WeaselPanel::IsWindow() const {
  return ::IsWindow(m_hWnd);
}

HWND WeaselPanel::hwnd() const {
  return m_hWnd;
}

void WeaselPanel::_ClearTimers() {
  if (!m_hWnd)
    return;
  if (m_clickTimer) {
    ::KillTimer(m_hWnd, AUTOREV_TIMER);
    m_clickTimer = 0;
  }
  if (m_autoHideTimer) {
    ::KillTimer(m_hWnd, AUTOHIDE_TIMER);
    m_autoHideTimer = 0;
  }
}

void WeaselPanel::ShowWithTimeout(size_t millisec) {
  if (!m_hWnd)
    return;
  ShowWindow(SW_SHOWNA);
  // cancel existing auto-hide timer if any
  if (m_autoHideTimer) {
    ::KillTimer(m_hWnd, m_autoHideTimer);
    m_autoHideTimer = 0;
  }
  m_autoHideTimer =
      ::SetTimer(m_hWnd, AUTOHIDE_TIMER, static_cast<UINT>(millisec), NULL);
}

bool WeaselPanel::IsCountingDown() const {
  return m_autoHideTimer != 0;
}

void WeaselPanel::ShowWindow(int nCmdShow) {
  if (IsLoaderLockHeld())
    return;
  ThreadDpiAwarenessScope dpi_scope;
  ::ShowWindow(m_hWnd, nCmdShow);
  if (m_pD2D) {
    if (nCmdShow != SW_HIDE) {
      // ensure window resources exist when showing
      if (!m_pD2D->swapChain) {
        m_pD2D->AttachWindow(m_hWnd);
        if (!m_style.font_face.empty())
          m_pD2D->InitDirectWriteResources();
      }
    }
  }
}

void WeaselPanel::DestroyWindow() {
  // clear timers before releasing window resources
  _ClearTimers();

  if (m_pD2D) {
    if (IsLoaderLockHeld()) {
      D2D::DeferRelease(std::move(m_pD2D));
    } else {
      m_pD2D->ReleaseWindowResources();
    }
  }
  ::DestroyWindow(m_hWnd);
  m_hWnd = nullptr;
}

void WeaselPanel::ReleaseAllResources() {
  // ensure timers are killed before releasing window/device resources
  _ClearTimers();

  if (m_pD2D) {
    if (IsLoaderLockHeld()) {
      D2D::DeferRelease(std::move(m_pD2D));
      return;
    }
    m_pD2D->ReleaseWindowResources();
    // explicitly reset shared devices
    DeviceResources::Get().Reset();
    m_pD2D.reset();
  }
  D2D::ReleaseDeferred();
}

void WeaselPanel::MoveTo(const RECT& rc, const RECT& editor) {
  if (!m_hWnd || IsLoaderLockHeld())
    return;
  ThreadDpiAwarenessScope dpi_scope;

  const bool show_icon = m_layout && m_layout->ShouldDisplayStatusIcon();
  const bool viewChanged = !EqualRect(&editor, &m_editorBounds);
  const bool resized = (editor.right - editor.left) !=
                       (m_editorBounds.right - m_editorBounds.left);
  if (!viewChanged && EqualRect(&rc, &m_inputPos) && !show_icon)
    return;
  m_editorBounds = editor;
  if (viewChanged || m_ctx.empty() || std::abs(rc.left - m_inputPos.left) > 50 ||
      std::abs(rc.top - m_inputPos.top) > 50)
    m_sticky = false;

  // An edit session can return the caret before the first candidate layout.
  // Always keep the anchor so that the first Refresh can position the panel.
  m_inputPos = rc;
  const auto monitor = MonitorFromRect(&rc, MONITOR_DEFAULTTONEAREST);
  if (monitor &&
      monitor != MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST)) {
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (GetMonitorInfo(monitor, &info)) {
      // Enter the target monitor before measuring the candidates. Preserve
      // the raw caret rectangle across WM_DPICHANGED and the resize.
      m_movingToMonitor = true;
      const BOOL moved = SetWindowPos(
          m_hWnd, nullptr, info.rcWork.left, info.rcWork.top, 0, 0,
          SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);
      m_movingToMonitor = false;
      if (moved) {
        if (m_layout)
          Refresh();
        return;
      }
    }
  }

  if (m_layout && m_pD2D) {
    if (resized && (m_ctx.panel.revision || m_candidateCount)) {
      Refresh();
      return;
    }
    const bool was_reversed = m_istorepos;
    const bool wasBelow = m_stripBelow;
    const bool was_detached = m_shelf.IsRectEmpty() != FALSE;
    _Reposition();
    if (was_reversed != m_istorepos || wasBelow != m_stripBelow ||
        was_detached != (m_shelf.IsRectEmpty() != FALSE) ||
        !m_ctx.aux.empty() || show_icon)
      RedrawWindow();
  }
}

// Header content is independent of both composition and transient service messages.
void WeaselPanel::_LayoutPanel(int available) {
  m_panelItems.clear();
  m_panelInfo.SetRectEmpty();
  m_inlineIndent = 0;
  m_stripGap = 0;
  m_stripBelow = false;
  m_headerHeight = 0;
  m_verticalControls = false;
  const auto& p = m_ctx.panel;
  // A composition owns its header even when the engine has no panel
  // snapshot. Transient status notifications must not switch a live list
  // back to the legacy selection background.
  const bool inlineMode = m_layout->IsInlinePreedit();
  auto& preedit = m_layout->GetPreeditRect();
  const bool encoding = !inlineMode && !m_ctx.preedit.empty() && !preedit.IsRectEmpty();
  const bool compact = encoding && m_ctx.aux.empty() &&
      (m_candidateCount || !m_layout->ShouldDisplayStatusIcon()) &&
      (m_style.layout_type == UIStyle::LAYOUT_VERTICAL ||
       m_style.layout_type == UIStyle::LAYOUT_HORIZONTAL);
  if (!p.revision && !compact)
    return;
  const bool info = p.revision && p.has_info();
  auto& size = m_layout->GetContentSize();
  auto& bg = m_layout->GetContentRect();
  const int gap = MAX(2, DPI_SCALE(5));
  const int target = MAX(18, DPI_SCALE(24));
  const int inset = MAX(gap, DPI_SCALE(abs(m_style.margin_x)));
  const auto measure = [&](const std::wstring& text) {
    CSize extent(0, 0);
    auto& format = m_pD2D->pPanelFormat ? m_pD2D->pPanelFormat : m_pD2D->pTextFormat;
    if (format && !text.empty())
      m_pD2D->GetTextSize(text, text.size(), format, &extent);
    return extent;
  };
  const int limit = MAX(available - 2 * m_layout->offsetX - 2 * inset,
                        target * 4 + gap);
  const int contentLeft = bg.left + inset;
  int x = contentLeft;
  int top = encoding ? preedit.top : bg.top + gap;
  const bool shelf = inlineMode && info && m_ctx.aux.empty() &&
                     !m_preview_mode && m_style.layout_type != UIStyle::LAYOUT_VERTICAL_TEXT;
  if (shelf) {
    m_stripGap = StripGap(m_style, p, m_candidateCount, m_pD2D->m_dpiScaleLayout);
    top = bg.top;
  }
  if (encoding) {
    x = preedit.right + gap;
  } else if (shelf && p.inline_offset > 0) {
    // The TSF advance starts at the visible body edge, before row padding.
    const int origin = m_candidateCount ? bg.left : contentLeft;
    const int after = MAX(contentLeft, origin + p.inline_offset + DPI_SCALE(8));
    // Only the arrow and one compact item have to fit after the code.
    // The toolbar buttons occupy the candidate row below.
    if (after + 2 * target <= contentLeft + limit) {
      x = after;
      m_inlineIndent = MAX(1, x - contentLeft);
    }
  }
  // A clipped composition, a wrapped run or insufficient remaining space
  // gets a separate header instead of overlaying editing text.
  if (encoding && info && x + (compact ? 2 : 4) * target >= contentLeft + limit) {
    x = contentLeft;
    top = preedit.bottom + gap;
  }
  const int headerStart = x;
  const bool sharedRow = encoding && top == preedit.top && m_candidateCount &&
                         m_ctx.aux.empty() && NOT_FULLSCREENLAYOUT(m_style) &&
                         m_style.layout_type != UIStyle::LAYOUT_VERTICAL_TEXT;
  const int h = compact ? MAX(DPI_SCALE(23), measure(L"字").cy + DPI_SCALE(4))
      : p.has_info() || sharedRow
          ? MAX(DPI_SCALE((encoding ? 36 : 28)), measure(L"字").cy + DPI_SCALE(6)) : 0;
  if (compact) {
    const auto band = panel::CompactHeader(preedit.Height(), h, DPI_SCALE(34), gap,
                                           top != preedit.top);
    m_headerHeight = band.height;
    top = bg.top + band.capsuleTop;
    const int dy = bg.top + band.codeTop - preedit.top;
    preedit.OffsetRect(0, dy);
    if (!p.revision && m_candidateCount) {
      for (auto* button : {&m_layout->GetPrepageRect(), &m_layout->GetNextpageRect()})
        if (!button->IsRectEmpty()) button->OffsetRect(0, dy);
    }
    for (auto* part : {&m_layout->GetPreeditBeforeRect(), &m_layout->GetPreeditHiliteRect(),
                       &m_layout->GetPreeditAfterRect()})
      if (!part->IsRectEmpty()) part->OffsetRect(0, dy);
  } else if (encoding && top == preedit.top) {
    top += MAX(0, (preedit.Height() - h) / 2);
  }
  if (info) {
    const int right = contentLeft + limit;
    const auto add = [&](std::wstring text, int width, bool active = false,
                         size_t index = 0) {
      width = MIN(width, right - x);
      if (width <= 0)
        return;
      m_panelItems.push_back({CRect(x, top, x + width, top + h), std::move(text),
                              PanelCommand::Auxiliary, index, active});
      x += width;
    };
    add(L"›", MIN(target, MAX(gap * 3, h * 4 / 5)));
    if (!p.tips.empty()) {
      const int reserve = p.auxiliary.empty() ? 0 : target + 3 * gap;
      add(p.tips, MIN(measure(p.tips).cx + 2 * gap, right - x - reserve));
      if (!p.auxiliary.empty())
        add(L"", gap * 2);
    }
    const int label = measure(L"0").cx + gap;
    for (size_t i = 0; i < p.auxiliary.size(); ++i) {
      const auto& word = p.auxiliary[i];
      std::wstring display = word.text;
      if (!word.comment.empty()) display += L" " + word.comment;
      const int width = measure(display).cx + label + 2 * gap;
      const int more = i + 1 < p.auxiliary.size() ? target : 0;
      if (x + width + more > right) {
        add(L"…", target, true, p.auxiliary.size() + i);
        break;
      }
      add(std::move(display), width, true, word.index);
    }
    m_panelInfo.SetRect(headerStart, top, x, top + h);
  }
  // When the panel itself draws the encoding, reserve the same line height
  // before the first auxiliary result arrives. No additional row is needed.
  if (compact && !m_candidateCount) {
    // A tip such as an invalid date has no list or divider underneath.
    const int bottom = bg.top + m_headerHeight;
    size.cy += bottom - bg.bottom;
    bg.bottom = bottom;
  } else if (compact || info || sharedRow) {
    const int rowBottom = top + h + gap;
    const int original = m_candidateCount ? m_layout->GetCandidateRect(0).top
                                         : bg.bottom - gap;
    // Keep the original candidate padding below the shared baseline.
    // Replace the old preedit spacing, which can be taller than the band.
    const int shift = compact
        ? bg.top + m_headerHeight + panel::CandidateMargin(
              m_layout->real_margin_y, DPI_SCALE(m_style.hilite_padding_y), DPI_SCALE(3)) - original
        : shelf && m_candidateCount ? h + m_stripGap : MAX(0, rowBottom - original);
    if (shift) {
      _ShiftCandidates(shift);
      bg.bottom += shift;
      size.cy += shift;
    }
  }
  if (!p.revision) return;  // no panel actions or extra toolbar width
  const auto buttons = m_style.panel_buttons(p);
  // A tall list needs only one column for the controls. A short list
  // keeps the horizontal strip instead of adding empty rows.
  m_verticalControls = m_candidateCount > 1 && !p.expanded &&
      m_style.layout_type == UIStyle::LAYOUT_VERTICAL &&
      m_layout->GetCandidateRect(m_candidateCount - 1).bottom -
          m_layout->GetCandidateRect(0).top >= buttons.count * target;
  const int rail = MAX(target, DPI_SCALE(36));
  const int actionWidth = m_verticalControls ? rail :
      PanelActionWidth(available, target, DPI_SCALE(40));
  const int pad = m_verticalControls ? MAX(gap, DPI_SCALE(m_style.hilite_padding_x)) : 0;
  const int tools = m_verticalControls ? rail + pad : buttons.count * actionWidth;
  int need = bg.right;
  for (int i = 0; i < m_candidateCount; ++i)
    need = MAX(need, m_layout->GetCandidateRect(i).right + inset + tools);
  const int listRight = need;
  need = MAX(need, x + inset);
  if (p.emoji && !p.emoji_groups.empty())
    need = MAX(need, bg.right + tools);
  size.cx += need - bg.right;
  // In compact vertical mode the strip and list share their trailing edge.
  // Grow the rows before positioning controls, just as VerticalLayout does
  // for min_width. Keep the text origin fixed and comments right-aligned.
  const bool matchTail = m_stripGap && p.align_end &&
                         m_style.layout_type == UIStyle::LAYOUT_VERTICAL;
  bg.right = m_stripGap && !matchTail ? listRight : need;
  if (matchTail && need > listRight) {
    const int extra = need - listRight;
    for (int i = 0; i < m_candidateCount; ++i) {
      m_layout->GetCandidateRect(i).right += extra;
      m_layout->GetCandidateCommentRect(i).OffsetRect(extra, 0);
    }
    m_layout->GetHighlightRect().right += extra;
  }
  if (!m_panelInfo.IsRectEmpty()) {
    const int dx = panel::TailShift(p.align_end && m_candidateCount,
                                   need - inset, m_panelInfo.right);
    for (auto& part : m_panelItems)
      part.rect.OffsetRect(dx, 0);
    m_panelInfo.left += dx;
    if (compact)
      m_panelInfo.right += dx;
    else
      m_panelInfo.right = m_stripGap ? m_panelInfo.right + dx + inset : bg.right;
    if (!m_candidateCount && shelf) {
      size.cy += m_panelInfo.bottom - bg.bottom;
      bg.bottom = m_panelInfo.bottom;
    }
  }
  if (!m_candidateCount)
    return;
  int start = bg.right - inset - tools + pad;
  const auto row = m_layout->GetCandidateRect(0);
  if (p.emoji && !p.emoji_groups.empty()) {
    // Wrap the category bar within the grid. Its hit rectangles are independent
    // of the emoji cells, including the blank cells on a short last page.
    const int count = static_cast<int>(p.emoji_groups.size());
    const int width = bg.Width() - 2 * inset;
    int labelWidth = DPI_SCALE(44);
    int labelHeight = target + gap;
    for (const auto& name : p.emoji_groups) {
      const auto extent = measure(name);
      labelWidth = MAX(labelWidth, extent.cx + 2 * gap);
      labelHeight = MAX(labelHeight, extent.cy + gap);
    }
    const int perRow = MAX(1, width / MAX(1, labelWidth));
    const int rows = (count + perRow - 1) / perRow;
    const int slots = (count + rows - 1) / rows;
    const int bottom = bg.bottom - gap;
    for (int i = 0; i < count; ++i) {
      const int col = i % slots;
      const int left = bg.left + inset;
      const int y0 = bottom + i / slots * labelHeight;
      m_panelItems.push_back({CRect(left + width * col / slots, y0,
                                    left + width * (col + 1) / slots, y0 + labelHeight),
                              p.emoji_groups[i], PanelCommand::EmojiGroup,
                              static_cast<size_t>(i), true});
    }
    bg.bottom += rows * labelHeight;
    size.cy += rows * labelHeight;
  }
  // Centre the visible controls as one column. Short lists shrink the pitch
  // before switching to the horizontal strip. Keep icon size independent.
  const int span = m_layout->GetCandidateRect(m_candidateCount - 1).bottom - row.top;
  const int height = m_verticalControls ? MIN(rail, span / buttons.count)
                                        : MIN(actionWidth, row.Height() + 2 * gap);
  int y = m_verticalControls ? row.top + (span - buttons.count * height) / 2
                             : row.CenterPoint().y - height / 2;
  for (int i = 0; i < buttons.count; ++i) {
    const auto action = buttons.actions[i];
    const bool enabled =
        action == PanelCommand::Previous ? p.first > 0 || p.emoji_group > 0 :
        action == PanelCommand::Next ? !m_ctx.cinfo.is_last_page :
        action == PanelCommand::Expand ? p.can_expand : true;
    m_panelItems.push_back({CRect(start, y, start + actionWidth, y + height),
                            {}, action, 0, enabled});
    if (m_verticalControls)
      y += height;
    else
      start += actionWidth;
  }
}

void WeaselPanel::_DrawPanel() {
  ID2D1RenderTarget* dc = m_pD2D->dc.Get();
  const auto& p = m_ctx.panel;
  if (m_headerHeight && m_candidateCount) {
    const auto& box = m_layout->GetContentRect();
    const float pad = static_cast<float>(DPI_SCALE(10));
    const float y = m_istorepos ? box.bottom - m_headerHeight + .5f
                               : box.top + m_headerHeight - .5f;
    m_pD2D->SetBrushColor((m_style.candidate_text_color & 0xffffffu) | 0x20000000u);
    dc->DrawLine({box.left + pad, y}, {box.right - pad, y}, m_pD2D->m_pBrush.Get(), 1.f);
  }
  if (m_panelItems.empty()) return;
  const auto palette = panel::CapsuleColors(m_style, !m_panelInfo.IsRectEmpty());
  const auto accent = palette.accent;
  const auto stripInk = palette.ink;
  const auto arrowInk = palette.arrow;
  if (!m_panelInfo.IsRectEmpty()) {
    auto r = m_panelInfo;
    r.left += _DetachedShift();
    if (m_istorepos)
      r.OffsetRect(0, m_offsety_panel);
    const bool attached = !m_shelf.IsRectEmpty();
    const bool separate = attached && m_stripGap > 0;
    const bool joined = attached && m_candidateCount && !separate;
    if (separate) {
      _HighlightRect(m_body, static_cast<float>(m_bodyRadius),
                     DPI_SCALE(m_style.border), m_style.back_color,
                     0, m_style.border_color, IsToRoundStruct{});
    }
    const RECT body = joined ? static_cast<const RECT&>(m_body) : RECT{};
    const bool border = attached && m_style.border > 0 &&
                        COLORNOTTRANSPARENT(m_style.border_color);
    const float stroke = border ? MAX(1, MIN(DPI_SCALE(m_style.border),
                                            r.Height() / 2, r.Width() / 2))
                                : 1.f;
    ComPtr<ID2D1PathGeometry> outline;
    const auto hr = panel::CreateOutline(
        m_pD2D->d2Factory.Get(), r, body, static_cast<float>(m_bodyRadius),
        attached ? stroke / 2 : 0.f, outline);
    // Clip only at the shared pixel row. The outer edge stays antialiased.
    const auto fill = [&](const RECT& rect, ID2D1Brush* brush) {
      const auto clip = D2D1::RectF(rect.left, rect.top, rect.right, rect.bottom);
      if (FAILED(hr)) {
        dc->FillRectangle(clip, brush);
        return;
      }
      dc->PushAxisAlignedClip(clip, D2D1_ANTIALIAS_MODE_ALIASED);
      dc->FillGeometry(outline.Get(), brush);
      dc->PopAxisAlignedClip();
    };
    auto* solid = m_pD2D->m_pBrush.Get();
    if (joined) {
      m_pD2D->SetBrushColor(m_style.back_color);
      fill(body, solid);
    }
    ComPtr<ID2D1GradientStopCollection> collection;
    ComPtr<ID2D1LinearGradientBrush> brush;
    const float end = static_cast<float>(r.right);
    if (SUCCEEDED(dc->CreateGradientStopCollection(palette.stops, 4u, D2D1_GAMMA_2_2,
            D2D1_EXTEND_MODE_CLAMP, collection.GetAddressOf())) &&
        SUCCEEDED(dc->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(
            D2D1::Point2F(r.left, 0), D2D1::Point2F(end, 0)), collection.Get(),
            brush.GetAddressOf()))) {
      fill(r, brush.Get());
    } else {
      solid->SetColor(palette.stops[0].color);
      fill(r, solid);
    }
    if (attached && SUCCEEDED(hr)) {
      const auto hairline = (m_style.candidate_text_color & 0xffffffu) | 0x20000000u;
      m_pD2D->SetBrushColor(border ? m_style.border_color : hairline);
      dc->DrawGeometry(outline.Get(), solid, stroke);
      if (joined) {
        m_pD2D->SetBrushColor(hairline);
        const float y = r.bottom + .5f;
        dc->DrawLine({r.left + r.Height() * .5f, y}, {r.right - stroke, y}, solid);
      }
    }
  }
  auto& format = m_pD2D->pPanelFormat ? m_pD2D->pPanelFormat : m_pD2D->pTextFormat;
  const auto draw = [&](const std::wstring& text, CRect r, uint32_t ink) {
    if (r.IsRectEmpty() || text.empty())
      return;
    CSize extent(0, 0);
    m_pD2D->GetTextSize(text, text.size(), format, &extent);
    const auto clip = D2D1::RectF(static_cast<float>(r.left), static_cast<float>(r.top),
                                  static_cast<float>(r.right), static_cast<float>(r.bottom));
    dc->PushAxisAlignedClip(clip, D2D1_ANTIALIAS_MODE_ALIASED);
    const int left = r.left + MAX(0, (r.Width() - extent.cx) / 2);
    const int top = r.top + (r.Height() - extent.cy) / 2;
    r.SetRect(left, top, left + extent.cx + 1, top + extent.cy + 1);
    _TextOut(r, text, text.length(), ink, format);
    dc->PopAxisAlignedClip();
  };
  const auto buttons = m_style.panel_buttons(p);
  for (const auto& item : m_panelItems) {
    auto r = _PanelRect(item);
    auto ink = static_cast<uint32_t>(m_style.text_color);
    if (item.command == PanelCommand::EmojiGroup) {
      const bool active = item.index == p.emoji_group;
      if (active) {
        m_pD2D->SetBrushColor(m_style.hilited_candidate_back_color);
        auto pill = D2D1::RoundedRect(
            D2D1::RectF(r.left + 1.f, r.top + 1.f, r.right - 1.f, r.bottom - 1.f),
            r.Height() / 2.f, r.Height() / 2.f);
        dc->FillRoundedRectangle(pill, m_pD2D->m_pBrush.Get());
      }
      if (format)
        draw(item.text, r, active ? m_style.hilited_candidate_text_color
                                  : m_style.candidate_text_color);
      continue;
    }
    if (item.command != PanelCommand::Auxiliary) {
      if (m_verticalControls && item.command == buttons.actions[0]) {
        const float x = r.left + .5f;
        const float top = r.top + r.Height() * .24f;
        const float bottom = r.top + r.Height() * (buttons.count - .24f);
        m_pD2D->SetBrushColor((m_style.candidate_text_color & 0xffffffu) | 0x26000000u);
        dc->DrawLine({x, top}, {x, bottom}, m_pD2D->m_pBrush.Get());
      }
      if (COLORTRANSPARENT(ink))
        ink = m_style.candidate_text_color;
      if (!item.enabled)
        ink = (ink & 0xffffff) | 0x63000000;
      else if (item.command == PanelCommand::Emoji && p.emoji) {
        // The selection mark may be white on a white toolbar. Use the
        // selected candidate's foreground and background together.
        if (COLORNOTTRANSPARENT(m_style.hilited_candidate_back_color)) {
          const auto center = r.CenterPoint();
          const float radius = MIN(r.Width(), r.Height()) * .49f;
          m_pD2D->SetBrushColor(m_style.hilited_candidate_back_color);
          dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(
              static_cast<float>(center.x), static_cast<float>(center.y)),
              radius, radius), m_pD2D->m_pBrush.Get());
          ink = m_style.hilited_candidate_text_color;
        }
      }
      m_pD2D->SetBrushColor(ink);
      const auto mid = r.CenterPoint();
      const float scale = MIN(static_cast<float>(MIN(r.Width(), r.Height())) / 24.f,
                              m_pD2D->m_dpiScaleLayout * 1.2f);
      panel::DrawControlGlyph(dc, m_pD2D->m_pBrush.Get(),
          D2D1::Point2F(static_cast<float>(mid.x), static_cast<float>(mid.y)),
          item.command, scale);
      continue;
    }
    if (!format)
      continue;
    ink = stripInk;
    if (!item.enabled && item.text.empty()) {
      const float x = r.CenterPoint().x + .5f;
      const float pad = r.Height() * .25f;
      m_pD2D->SetBrushColor((m_style.candidate_text_color & 0xffffffu) | 0x38000000u);
      dc->DrawLine({x, r.top + pad}, {x, r.bottom - pad}, m_pD2D->m_pBrush.Get());
      continue;
    }
    if (!item.enabled && item.text == L"›") {
      const auto mid = r.CenterPoint();
      const auto dx = 2.5f * m_pD2D->m_dpiScaleLayout;
      const auto dy = 4.5f * m_pD2D->m_dpiScaleLayout;
      const auto tip = D2D1::Point2F(mid.x + dx, static_cast<float>(mid.y));
      const float radius = .8f * m_pD2D->m_dpiScaleLayout;
      auto* brush = m_pD2D->m_pBrush.Get();
      m_pD2D->SetBrushColor(arrowInk);
      for (const float sign : {-1.f, 1.f}) {
        const auto end = D2D1::Point2F(mid.x - dx, mid.y + dy * sign);
        dc->DrawLine(end, tip, brush, 2 * radius);
        dc->FillEllipse(D2D1::Ellipse(end, radius, radius), brush);
      }
      dc->FillEllipse(D2D1::Ellipse(tip, radius, radius), brush);
      continue;
    }
    if (item.enabled && item.index < p.auxiliary.size()) {
      if (p.focused && item.index == 0 && r.Width() > DPI_SCALE(10)) {
        const float radius = 5.f * m_pD2D->m_dpiScaleLayout;
        const auto pill = D2D1::RoundedRect(
            D2D1::RectF(r.left + 1.f, r.top + 2.f, r.right - 1.f, r.bottom - 2.f),
            radius, radius);
        m_pD2D->SetBrushColor(m_style.hilited_candidate_back_color);
        dc->FillRoundedRectangle(pill, m_pD2D->m_pBrush.Get());
        ink = m_style.hilited_candidate_text_color;
        const float x = r.left + radius * .6f;
        m_pD2D->SetBrushColor(accent);
        dc->DrawLine({x, r.top + radius}, {x, r.bottom - radius},
                     m_pD2D->m_pBrush.Get(), radius * .4f);
      }
      CSize label(0, 0);
      m_pD2D->GetTextSize(L"0", 1, format, &label);
      auto number = r;
      number.right = r.left + label.cx + DPI_SCALE(5);
      r.left = number.right;
      if (p.focused)
        draw(p.auxiliary[item.index].label, number, ink);
    }
    draw(item.text, r, ink);
  }
}

int WeaselPanel::_DetachedShift() const {
  return m_shelf.IsRectEmpty() && !(m_ctx.panel.align_end && m_candidateCount)
             ? -m_inlineIndent : 0;
}

CRect WeaselPanel::_PanelRect(const PanelItem& item) const {
  auto rect = item.rect;
  if (item.command == PanelCommand::Auxiliary)
    rect.OffsetRect(_DetachedShift(), 0);
  if (m_istorepos && m_candidateCount) {
    int dy = m_offsetys[0];
    if (item.command == PanelCommand::Auxiliary)
      dy = m_offsety_panel;
    else if (m_verticalControls) {
      const auto last = m_candidateCount - 1;
      dy = m_layout->GetCandidateRect(last).top + m_offsetys[last] -
           m_layout->GetCandidateRect(0).top;
    }
    rect.OffsetRect(0, dy);
  }
  return rect;
}

std::optional<PanelRequest> WeaselPanel::_HitPanel(CPoint point) {
  const auto& p = m_ctx.panel;
  for (const auto& item : m_panelItems) {
    if (!_PanelRect(item).PtInRect(point))
      continue;
    if (!item.enabled)
      return {};
    return PanelRequest{p.revision, item.command, item.index};
  }
  for (int i = 0; i < m_candidateCount; ++i)
    if (_GetInflatedCandRect(i).PtInRect(point))
      return PanelRequest{p.revision, PanelCommand::Select, p.first + i};
  return {};
}

void WeaselPanel::_PanelOverflow(size_t from, uint64_t revision) {
  HMENU menu = CreatePopupMenu();
  if (!menu)
    return;
  const auto& items = m_ctx.panel.auxiliary;
  for (size_t i = from; i < items.size(); ++i)
    AppendMenuW(menu, MF_STRING, i + 1, items[i].text.c_str());
  POINT where{};
  GetCursorPos(&where);
  const UINT selected = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY,
      where.x, where.y, 0, m_hWnd, nullptr);
  DestroyMenu(menu);
  if (selected && m_panelCallback && m_ctx.panel.revision == revision)
    m_panelCallback({revision, PanelCommand::Auxiliary, selected - 1});
}

bool WeaselPanel::_ResizeWindow() {
  // SetWindowPos can re-enter Refresh() and replace the owning layout.
  const CSize size = m_layout->GetContentSize();
  const unsigned generation = m_layoutGeneration;
  const HWND hwnd = m_hWnd;
  // Reject invalid signed dimensions before OnResize converts them to UINT.
  if (size.cx <= 0 || size.cy <= 0) {
    DEBUG << "Skipping invalid candidate window size: " << size.cx << "x"
          << size.cy;
    return false;
  }
  RECT client_rect{};
  GetClientRect(m_hWnd, &client_rect);
  const int client_width = client_rect.right - client_rect.left;
  const int client_height = client_rect.bottom - client_rect.top;
  if (m_lastWindowWidth == size.cx && m_lastWindowHeight == size.cy &&
      client_width == size.cx && client_height == size.cy &&
      m_pD2D->IsReady()) {
    return true;
  }
  if (!SetWindowPos(hwnd, 0, 0, 0, size.cx, size.cy,
                    SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOREDRAW))
    return false;
  if (!m_hWnd || m_hWnd != hwnd || !m_pD2D)
    return false;
  if (generation != m_layoutGeneration) {
    // The outer SetWindowPos may have overwritten the nested refresh's size.
    if (!m_refreshPending)
      m_refreshPending = !!PostMessage(hwnd, WM_WEASEL_REFRESH, 0, 0);
    return false;
  }
  if (!m_pD2D->OnResize(size.cx, size.cy))
    return false;
  m_lastWindowWidth = size.cx;
  m_lastWindowHeight = size.cy;
  return true;
}

void WeaselPanel::_CreateLayout() {
  the<Layout> layout;
  if (m_ctx.panel.expanded) {
    layout = std::make_unique<HorizontalLayout>(m_style, m_ctx, m_status, m_pD2D);
  } else if (m_style.layout_type == UIStyle::LAYOUT_VERTICAL_TEXT ||
             m_style.layout_type == UIStyle::LAYOUT_VERTICAL_TEXT_FULLSCREEN) {
    layout =
        std::make_unique<VHorizontalLayout>(m_style, m_ctx, m_status, m_pD2D);
  } else {
    if (m_style.layout_type == UIStyle::LAYOUT_VERTICAL ||
        m_style.layout_type == UIStyle::LAYOUT_VERTICAL_FULLSCREEN) {
      layout =
          std::make_unique<VerticalLayout>(m_style, m_ctx, m_status, m_pD2D);
    } else if (m_style.layout_type == UIStyle::LAYOUT_HORIZONTAL ||
               m_style.layout_type == UIStyle::LAYOUT_HORIZONTAL_FULLSCREEN) {
      layout =
          std::make_unique<HorizontalLayout>(m_style, m_ctx, m_status, m_pD2D);
    }
  }
  if (IS_FULLSCREENLAYOUT(m_style)) {
    layout = std::make_unique<FullScreenLayout>(
        m_style, m_ctx, m_status, m_inputPos, std::move(layout), m_pD2D);
  }
  m_layout = std::move(layout);
  ++m_layoutGeneration;
}

void WeaselPanel::_UpdateHideCandidates() {
  bool should_show_icon =
      (m_status.ascii_mode || !m_status.composing || !m_ctx.aux.empty());
  m_candidateCount = MIN((int)m_ctx.cinfo.candies.size(), MAX_CANDIDATES_COUNT);
  // When candidate list vanishes, release sticky top/bottom placement state.
  if (m_lastCandidateCount > 0 && m_candidateCount == 0) {
    m_sticky = false;
  }
  m_lastCandidateCount = m_candidateCount;
  // check if to hide candidates window
  // show tips status, two kind of situation: 1) only aux strings, don't care
  // icon status; 2)only icon(ascii mode switching)
  bool show_tips =
      m_in_server &&
      ((!m_ctx.aux.empty() && m_ctx.cinfo.empty() && m_ctx.preedit.empty()) ||
       (m_ctx.empty() && should_show_icon));
  // show schema menu status: schema_id == L".default"
  bool show_schema_menu = m_status.schema_id == L".default";
  bool margin_negative =
      (DPI_SCALE(m_style.margin_x) < 0 || DPI_SCALE(m_style.margin_y) < 0);
  // when to hide_cadidates?
  // 1. margin_negative, and not in show tips mode( ascii switching /
  // half-full switching / simp-trad switching / error tips), and not in
  // schema menu
  // 2. inline preedit without candidates
  bool inline_no_candidates =
      (m_style.inline_preedit && m_candidateCount == 0) && !show_tips &&
      !m_ctx.panel.has_info();
  hide_candidates = inline_no_candidates ||
                    (margin_negative && !show_tips && !show_schema_menu);
}

void WeaselPanel::Refresh() {
  if (!m_hWnd || IsLoaderLockHeld())
    return;
  ThreadDpiAwarenessScope dpi_scope;
  if (!m_pD2D)
    m_pD2D = std::make_shared<D2D>(m_style);
  m_pD2D->AttachWindow(m_hWnd);
  if (!m_style.font_face.empty() &&
      (m_ostyle != m_style || !m_pD2D->pTextFormat))
    m_pD2D->InitDirectWriteResources();
  m_ostyle = m_style;
  _UpdateHideCandidates();
  auto hr = m_pD2D->direct3dDevice
                ? m_pD2D->direct3dDevice->GetDeviceRemovedReason()
                : DXGI_ERROR_DEVICE_REMOVED;
  if (hr != S_OK) {
    DEBUG << "Device removed detected: " << HRESULTToString(hr);
    DeviceResources::Get().Reset();
    if (m_pD2D->swapChain)  // only reinit window resources if attached
      m_pD2D->InitDirect2D();
  }
  // Measure and paint the composition with the same compact font.
  // Keep character wrapping for long codes and restore normal size for notices.
  if ((m_style.layout_type == UIStyle::LAYOUT_VERTICAL ||
       m_style.layout_type == UIStyle::LAYOUT_HORIZONTAL) && m_pD2D->pPreeditFormat) {
    const int points = m_style.font_point;
    const bool code = !(m_style.inline_preedit && (m_style.client_caps & INLINE_PREEDIT_CAPABLE)) &&
                      !m_ctx.preedit.empty() && m_ctx.aux.empty() &&
                      (m_candidateCount || m_status.composing);
    const int size = code ? MIN(points, MAX(10, (points * 4 + 2) / 5)) : points;
    auto& format = m_pD2D->pPreeditFormat;
    if (format->GetFontSize() != size * m_pD2D->m_dpiScaleFontPoint) {
      auto next = m_pD2D->GetOrCreateTextFormat(m_style.font_face, size,
                                                 format->GetWordWrapping());
      if (next) format = next;
    }
  }
  _CreateLayout();
  int available = GetSystemMetrics(SM_CXSCREEN);
  if ((m_ctx.panel.revision || m_candidateCount) && !m_preview_mode &&
      NOT_FULLSCREENLAYOUT(m_style)) {
    MONITORINFO monitor{sizeof(MONITORINFO)};
    if (GetMonitorInfo(MonitorFromRect(&m_inputPos, MONITOR_DEFAULTTONEAREST),
                       &monitor)) {
      const RECT view = panel::EditorArea(monitor.rcWork, m_editorBounds, m_inputPos);
      available = view.right - view.left;
    }
    if (m_style.layout_type == UIStyle::LAYOUT_HORIZONTAL &&
        !m_ctx.panel.expanded && m_candidateCount) {
      // Reserve the visible actions before HorizontalLayout wraps the rows.
      auto& style = m_layout->_style;
      const int target = MAX(18, DPI_SCALE(24));
      const int inset = MAX(2, DPI_SCALE(5), std::abs(style.margin_x));
      const int tools = m_ctx.panel.revision
          ? m_style.panel_buttons(m_ctx.panel).count *
                PanelActionWidth(available, target, DPI_SCALE(40)) : 0;
      const int width = available - 2 * m_layout->offsetX - tools -
                        MAX(0, inset - m_layout->real_margin_x);
      if (width >= 2 * target + 2 * m_layout->real_margin_x) {
        style.max_width = style.max_width > 0 ? MIN(style.max_width, width) : width;
        style.min_width = MIN(style.min_width, width);
      }
    }
  }
  m_layout->DoLayout();
  _LayoutPanel(available);
  if (!_ResizeWindow())
    return;
  if (m_preview_mode) {
    _SetInlineShape(false);
    if (!m_preview_positioned && !m_preview_detached)
      RepositionPreview();
  } else {
    _Reposition();
  }
  RedrawWindow();
}

void WeaselPanel::RepositionPreview() {
  if (!m_hWnd || !m_preview_mode || m_preview_detached || !m_parent ||
      !m_layout)
    return;
  ThreadDpiAwarenessScope dpi_scope;
  RECT parent_rect{};
  if (!GetWindowRect(m_parent, &parent_rect))
    return;
  const int width = m_layout->GetContentSize().cx;
  const int height = m_layout->GetContentSize().cy;
  const int x =
      parent_rect.left + (parent_rect.right - parent_rect.left - width) / 2;
  const int y = parent_rect.top - height;
  SetWindowPos(m_hWnd, HWND_TOP, x, y, 0, 0,
               SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
  m_preview_positioned = true;
}

BOOL WeaselPanel::Create(HWND parent, bool preview_mode) {
  if (IsLoaderLockHeld())
    return FALSE;
  D2D::ReleaseDeferred();
  if (m_hWnd)
    return !!m_hWnd;
  m_parent = parent;
  m_preview_mode = preview_mode;
  m_preview_positioned = false;
  m_preview_detached = false;
  m_hoverIndex = -1;
  POINT cursor_pos = {0, 0};
  if (::GetCursorPos(&cursor_pos)) {
    m_lastCursorPos = CPoint(cursor_pos.x, cursor_pos.y);
  } else {
    m_lastCursorPos = CPoint(-1, -1);
  }
  HINSTANCE hInstance = GetModuleHandle(nullptr);
  WNDCLASS wc = {};
  wc.lpfnWndProc = WeaselPanel::WindowProc;
  wc.hInstance = hInstance;
  wc.hCursor = LoadCursor(NULL, IDC_ARROW);
  wc.lpszClassName = L"WanxiangPanel";
  ATOM atom = RegisterClass(&wc);
  if (!atom && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
    return FALSE;
  }
  ThreadDpiAwarenessScope dpi_scope;
  RECT owner{};
  if (parent)
    GetWindowRect(parent, &owner);
  m_inputPos = {owner.left, owner.top, owner.left, owner.top};
  const DWORD ex_style = WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE |
                         (m_preview_mode ? 0 : WS_EX_TOPMOST) |
                         WS_EX_NOREDIRECTIONBITMAP;
  m_hWnd = CreateWindowEx(ex_style, L"WanxiangPanel", L"WanxiangPanel",
                          WS_POPUP | WS_CLIPSIBLINGS, owner.left, owner.top, 10,
                          10, parent, nullptr, hInstance, this);
  if (m_hWnd) {
    if (!m_pD2D) {
      DEBUG << "m_style.font_face: " << m_style.font_face;
      m_pD2D = std::make_shared<D2D>(m_style);
    }
    m_pD2D->AttachWindow(m_hWnd);
    if (!m_style.font_face.empty())
      m_pD2D->InitDirectWriteResources();
    m_ostyle = m_style;
  }
  return !!m_hWnd;
}

void WeaselPanel::_UpdateOffsetY(CRect& arc, CRect& prc) {
  if (m_istorepos) {
    std::vector<CRect> rects(m_candidateCount);
    std::vector<int> btmys(m_candidateCount);
    for (int i = 0; i < m_candidateCount && i < MAX_CANDIDATES_COUNT; ++i) {
      rects[i] = m_layout->GetCandidateRect(i);
      btmys[i] = rects[i].bottom;
    }
    m_offsety_preedit = m_candidateCount && !m_layout->IsInlinePreedit() &&
                                !m_ctx.preedit.str.empty()
                            ? rects.back().bottom - prc.bottom
                            : 0;
    m_offsety_aux = m_candidateCount && !m_ctx.aux.str.empty()
                        ? rects.back().bottom - arc.bottom
                        : 0;
    int base_gap =
        !m_ctx.aux.str.empty()
            ? arc.Height() + DPI_SCALE(m_style.spacing)
            : (!m_layout->IsInlinePreedit() && !m_ctx.preedit.str.empty()
                   ? prc.Height() + DPI_SCALE(m_style.spacing)
                   : 0);
    m_offsety_panel = 0;
    if (m_headerHeight && m_candidateCount) {
      const auto& box = m_layout->GetContentRect();
      m_offsety_preedit = m_offsety_panel = box.Height() - m_headerHeight;
      // Mirror the actual gap above the first row, including its highlight
      // padding. A theme can have a smaller outer margin than this gap.
      base_gap = rects.front().top - box.top - (box.bottom - rects.back().bottom);
    } else if (m_candidateCount && !m_panelInfo.IsRectEmpty()) {
      const bool encoding = !m_layout->IsInlinePreedit() && !m_ctx.preedit.empty();
      const int headerTop = encoding ? MIN(prc.top, m_panelInfo.top) : m_panelInfo.top;
      const int headerBottom = encoding ? MAX(prc.bottom, m_panelInfo.bottom) : m_panelInfo.bottom;
      m_offsety_panel = rects.back().bottom - headerBottom;
      if (encoding) m_offsety_preedit = m_offsety_panel;
      base_gap = MAX(base_gap, rects.front().top - headerTop);
    }
    for (int i = 0; i < m_candidateCount && i < MAX_CANDIDATES_COUNT; ++i) {
      m_offsetys[i] = i == 0 ? btmys.back() - base_gap - rects[i].bottom
                             : rects[i - 1].top + m_offsetys[i - 1] -
                                   DPI_SCALE(m_style.candidate_spacing) -
                                   rects[i].bottom;
    }
  }
}

void WeaselPanel::DoPaint() {
  if (IsLoaderLockHeld() || !m_pD2D || !m_layout)
    return;
  if (!m_pD2D->IsReady()) {
    m_pD2D->InitDirect2D();
    if (!m_pD2D->IsReady())
      return;
  }
  auto hr = m_pD2D->direct3dDevice
                ? m_pD2D->direct3dDevice->GetDeviceRemovedReason()
                : DXGI_ERROR_DEVICE_REMOVED;
  if (FAILED(hr)) {
    DEBUG << HRESULTToString(hr);
    m_pD2D->InitDirect2D();
    if (!m_pD2D->IsReady())
      return;
  }
  m_pD2D->dc->BeginDraw();
  m_pD2D->dc->Clear(D2D1::ColorF({0.0f, 0.0f, 0.0f, 0.0f}));
  if (!hide_candidates) {
    const bool should_draw_background = m_ctx.panel.has_info() ||
        ((!m_ctx.empty() && !m_style.inline_preedit) ||
         (m_style.inline_preedit && (m_candidateCount || !m_ctx.aux.empty())));
    if (should_draw_background && m_shelf.IsRectEmpty()) {
      _HighlightRect(m_layout->GetContentRect(), DPI_SCALE(m_style.round_corner_ex),
                     DPI_SCALE(m_style.border), m_style.back_color,
                     m_style.shadow_color, m_style.border_color, IsToRoundStruct{});
    }
    CRect& prc = m_layout->GetPreeditRect();
    CRect& arc = m_layout->GetAuxiliaryRect();
    // if vertical auto reverse triggered
    _UpdateOffsetY(arc, prc);
    _DrawPanel();
    if (!m_layout->IsInlinePreedit() && !m_ctx.preedit.empty()) {
      _DrawPreedit(m_ctx.preedit, true);
    }
    if (!m_ctx.aux.empty()) {
      _DrawPreedit(m_ctx.aux, false);
    }
    if (m_candidateCount) {
      _DrawCandidates();
    }
    if (!m_headerHeight && m_layout->ShouldDisplayStatusIcon()) {
      ComPtr<ID2D1Bitmap1> pBitmap;
      LoadModeOverride(m_current_ascii_icon, m_style.current_ascii_icon,
                       m_customAscii);
      LoadModeOverride(m_current_zhung_icon, m_style.current_zhung_icon,
                       m_customChinese);
#define LOADICON(x, icon, id) LoadIconIfNeed(m_##x, m_style.##x, icon, id)
      LOADICON(current_full_icon, m_iconFull, IDI_FULL_SHAPE);
      LOADICON(current_half_icon, m_iconHalf, IDI_HALF_SHAPE);
#undef LOADICON

      const HICON ascii = m_customAscii ? m_customAscii : m_iconAlpha;
      const HICON chinese = m_customChinese ? m_customChinese : m_iconEnabled;
      HICON ico =
          m_status.disabled ? m_iconDisabled
          : m_status.ascii_mode
              ? (m_status.caps_lock ? m_iconUpper : ascii)
              : (m_status.type == SCHEMA
                     ? chinese
                     : (m_status.full_shape ? m_iconFull : m_iconHalf));
      HRESULT hrIcon = m_pD2D->GetCachedBmpFromIcon(ico, pBitmap);
      // Draw the bitmap
      if (SUCCEEDED(hrIcon) && pBitmap) {
        auto iconRect = m_layout->GetStatusIconRect();
        if (m_istorepos)
          iconRect.OffsetRect(0, m_offsety_preedit);
        D2D1_RECT_F iconRectf = D2D1::RectF(iconRect.left, iconRect.top,
                                            iconRect.right, iconRect.bottom);
        m_pD2D->dc->DrawBitmap(pBitmap.Get(), iconRectf);
      }
    }
  }

  auto hrEnd = m_pD2D->dc->EndDraw();
  if (FAILED(hrEnd)) {
    DEBUG << "EndDraw failed: " << HRESULTToString(hrEnd);
    DeviceResources::Get().Reset();
    m_pD2D->InitDirect2D();
    return;
  }
  // Make the swap chain available to the composition engine
  HRESULT hrPresent = m_pD2D->swapChain->Present(1, 0);  // sync
  if (hrPresent == DXGI_ERROR_DEVICE_REMOVED ||
      hrPresent == DXGI_ERROR_DEVICE_RESET) {
    DEBUG << "Device lost during Present: " << HRESULTToString(hrPresent);
    DeviceResources::Get().Reset();
    m_pD2D->InitDirect2D();
  } else if (FAILED(hrPresent)) {
    DEBUG << "Present failed: " << HRESULTToString(hrPresent);
    DeviceResources::Get().Reset();
    m_pD2D->InitDirect2D();
  }
}

bool WeaselPanel::_DrawPreedit(const Text& text, bool isPreedit) {
  bool drawn = false;
  wstring const& t = text.str;
  PtTextFormat& pTextFormat = m_pD2D->pPreeditFormat;

  if (!t.empty()) {
    const TextRange& range = m_layout->GetPreeditRange();
    if (range.start < range.end) {
      auto before_str = t.substr(0, range.start);
      auto hilited_str = t.substr(range.start, range.end - range.start);
      auto after_str = t.substr(range.end);

      // Use precomputed rectangles - make copies when we need to modify them
      CRect rc_before = isPreedit ? m_layout->GetPreeditBeforeRect()
                                  : m_layout->GetAuxBeforeRect();
      CRect rc_hi = isPreedit ? m_layout->GetPreeditHiliteRect()
                              : m_layout->GetAuxHiliteRect();
      CRect rc_after = isPreedit ? m_layout->GetPreeditAfterRect()
                                 : m_layout->GetAuxAfterRect();

      // Apply m_istorepos offset if needed
      if (m_istorepos) {
        int offsetY = isPreedit ? m_offsety_preedit : m_offsety_aux;
        rc_before.OffsetRect(0, offsetY);
        rc_hi.OffsetRect(0, offsetY);
        rc_after.OffsetRect(0, offsetY);
      }

      // Use DPI_SCALE macro for consistency with other code
      auto padx = DPI_SCALE(m_style.hilite_padding_x);
      auto pady = DPI_SCALE(m_style.hilite_padding_y);

      if (range.start > 0 && !rc_before.IsRectNull()) {
        _TextOut(rc_before, before_str, before_str.length(), m_style.text_color,
                 pTextFormat);
      }
      if (!rc_hi.IsRectNull()) {
        if (isPreedit && m_headerHeight) {
          // A full-run selection is already identified by the header. Keep
          // a thin underline only for an actual segment inside the run.
          _TextOut(rc_hi, hilited_str, hilited_str.length(), m_style.text_color, pTextFormat);
          if (range.start > 0 || range.end < static_cast<int>(t.size())) {
            const float y = rc_hi.bottom - .5f;
            m_pD2D->dc->DrawLine({static_cast<float>(rc_hi.left), y},
                {static_cast<float>(rc_hi.right), y}, m_pD2D->m_pBrush.Get(), 1.f);
          }
        } else {
          CRect rc_hib = rc_hi;
          rc_hib.InflateRect(padx, pady);
          const IsToRoundStruct& roundInfo = m_layout->GetTextRoundInfo();
          _HighlightRect(rc_hib, DPI_SCALE(m_style.round_corner),
                         DPI_SCALE(m_style.border), m_style.hilited_back_color,
                         m_style.hilited_shadow_color, 0, roundInfo);
          _TextOut(rc_hi, hilited_str, hilited_str.length(),
                   m_style.hilited_text_color, pTextFormat);
        }
      }
      if (range.end < static_cast<int>(t.length()) && !rc_after.IsRectNull()) {
        // zzz[yyy]xxx
        _TextOut(rc_after, after_str, after_str.length(), m_style.text_color,
                 pTextFormat);
      }
    } else {
      // No highlighted text, use the base rectangle from layout
      CRect rcText =
          isPreedit ? m_layout->GetPreeditRect() : m_layout->GetAuxiliaryRect();

      // Apply m_istorepos offset if needed
      if (m_istorepos) {
        int offsetY = isPreedit ? m_offsety_preedit : m_offsety_aux;
        rcText.OffsetRect(0, offsetY);
      }

      _TextOut(rcText, t.c_str(), t.length(), m_style.text_color, pTextFormat);
    }
    if (!m_ctx.panel.revision && m_style.show_paging && m_candidateCount && !m_style.inline_preedit &&
        COLORNOTTRANSPARENT(m_style.prevpage_color) &&
        COLORNOTTRANSPARENT(m_style.nextpage_color)) {
      const std::wstring pre = L"<";
      const std::wstring next = L">";
      CRect prc = m_layout->GetPrepageRect();
      if (m_istorepos)
        prc.OffsetRect(0, m_offsety_preedit);
      // clickable color / disabled color
      int color =
          m_ctx.cinfo.currentPage ? m_style.prevpage_color : m_style.text_color;
      _TextOut(prc, pre.c_str(), pre.length(), color, pTextFormat);

      CRect nrc = m_layout->GetNextpageRect();
      if (m_istorepos)
        nrc.OffsetRect(0, m_offsety_preedit);
      // clickable color / disabled color
      color = m_ctx.cinfo.is_last_page ? m_style.text_color
                                       : m_style.nextpage_color;
      _TextOut(nrc, next.c_str(), next.length(), color, pTextFormat);
    }
    drawn = true;
  }
  return drawn;
}

CRect WeaselPanel::_GetInflatedCandRect(int i) {
  CRect rc;
  if (!m_layout || i < 0 || i >= m_candidateCount ||
      i >= MAX_CANDIDATES_COUNT) {
    rc.SetRectEmpty();
    return rc;
  }
  rc = m_layout->GetCandidateRect(i);
  if (m_istorepos)
    rc.OffsetRect(0, m_offsetys[i]);
  const auto padx = DPI_SCALE(m_style.hilite_padding_x);
  const auto pady = DPI_SCALE(m_style.hilite_padding_y);
  rc.InflateRect(padx, pady);
  return rc;
}

bool WeaselPanel::_DrawCandidates() {
  bool drawn = false;
  if (m_candidateCount <= 0)
    return false;
  const int highlighted = (!m_ctx.panel.focused && m_ctx.cinfo.highlighted >= 0 &&
                           m_ctx.cinfo.highlighted < m_candidateCount)
                              ? m_ctx.cinfo.highlighted
                              : -1;
  const vector<Text>& candidates(m_ctx.cinfo.candies);
  const vector<Text>& comments(m_ctx.cinfo.comments);
  const vector<Text>& labels(m_ctx.cinfo.labels);
  PtTextFormat& txtFormat = m_pD2D->pTextFormat;
  PtTextFormat& labeltxtFormat = m_pD2D->pLabelFormat;
  PtTextFormat& commenttxtFormat = m_pD2D->pCommentFormat;
  auto padx = DPI_SCALE(m_style.hilite_padding_x);
  auto pady = DPI_SCALE(m_style.hilite_padding_y);
  const auto hilitefunc = [&](int i, uint32_t back_color, uint32_t shadow_color,
                              uint32_t border_color, uint32_t border = 0) {
    auto rect = _GetInflatedCandRect(i);
    const IsToRoundStruct& roundInfo = m_layout->GetRoundInfo(i);
    _HighlightRect(rect, DPI_SCALE(m_style.round_corner), DPI_SCALE(border),
                   back_color, shadow_color, border_color, roundInfo);
  };
  for (auto i = 0; i < m_candidateCount; i++) {
    if (i == m_hoverIndex)
      continue;
    bool hilited = (i == highlighted);
    int shadow_color = hilited ? m_style.hilited_candidate_shadow_color
                               : m_style.candidate_shadow_color;
    if (COLORNOTTRANSPARENT(shadow_color))
      hilitefunc(i, 0, shadow_color, 0);
    drawn = true;
  }
  if (m_hoverIndex >= 0 && m_hoverIndex < m_candidateCount) {
    hilitefunc(m_hoverIndex,
               HALF_ALPHA_COLOR(m_style.hilited_candidate_back_color),
               HALF_ALPHA_COLOR(m_style.hilited_candidate_shadow_color),
               HALF_ALPHA_COLOR(m_style.hilited_candidate_border_color));
  }
  // draw highlighted background and text
  const auto drawText = [&](int i, const vector<Text>& texts, int color,
                            PtTextFormat& textFormat, CRect rc) {
    if (i < 0 || i >= (int)texts.size())
      return;
    const auto& text = texts[i].str;
    if (COLORTRANSPARENT(color) || rc.IsRectNull() || text.empty() ||
        !textFormat.Get())
      return;
    if (m_istorepos)
      rc.OffsetRect(0, m_offsetys[i]);
    _TextOut(rc, text, text.length(), color, textFormat);
  };
  for (auto i = 0; i < m_candidateCount; i++) {
    bool hilited = (i == highlighted);
    int label_text_color =
        hilited ? m_style.hilited_label_text_color : m_style.label_text_color;
    const auto& panel = m_ctx.panel;
    if ((panel.emoji && !panel.emoji_groups.empty()) || panel.focused ||
        (panel.expanded && highlighted >= 0 &&
        i / panel.columns != highlighted / panel.columns))
      label_text_color = 0;
    int candidate_text_color = hilited ? m_style.hilited_candidate_text_color
                                       : m_style.candidate_text_color;
    int comment_text_color = hilited ? m_style.hilited_comment_text_color
                                     : m_style.comment_text_color;
    int back_color = hilited ? m_style.hilited_candidate_back_color
                             : m_style.candidate_back_color;
    int border_color = hilited ? m_style.hilited_candidate_border_color
                               : m_style.candidate_border_color;
    hilitefunc(i, back_color, 0, border_color, m_style.border);
    if (const auto* layouts = m_layout->GetCandidateTextLayouts(i)) {
      const auto draw_layout = [&](const CandidateTextLayout& text,
                                   const CRect& rect, uint32_t color) {
        if (text.layout && COLORNOTTRANSPARENT(color) && rect.Width() > 0)
          m_pD2D->DrawTextLayout(text.layout, rect.left + text.left_inset,
                                 rect.top + text.top_inset, color);
      };
      draw_layout(layouts->label, m_layout->GetCandidateLabelRect(i),
                  label_text_color);
      const bool clipEmoji = panel.emoji && !panel.emoji_groups.empty();
      if (clipEmoji) {
        const auto& cell = m_layout->GetCandidateRect(i);
        m_pD2D->dc->PushAxisAlignedClip(
            D2D1::RectF(static_cast<float>(cell.left), static_cast<float>(cell.top),
                        static_cast<float>(cell.right), static_cast<float>(cell.bottom)),
            D2D1_ANTIALIAS_MODE_ALIASED);
      }
      draw_layout(layouts->text, m_layout->GetCandidateTextRect(i),
                  candidate_text_color);
      if (clipEmoji)
        m_pD2D->dc->PopAxisAlignedClip();
      draw_layout(layouts->comment, m_layout->GetCandidateCommentRect(i),
                  comment_text_color);
      drawn = true;
      continue;
    }
    if (i >= 0 && i < (int)labels.size()) {
      auto rc = m_layout->GetCandidateLabelRect(i);
      auto label = behavior::FormatLabel(m_style.label_text_format, labels[i].str);
      if (!COLORTRANSPARENT(label_text_color) && !rc.IsRectNull() &&
          !label.empty() && labeltxtFormat.Get()) {
        if (m_istorepos)
          rc.OffsetRect(0, m_offsetys[i]);
        _TextOut(rc, label, label.length(), label_text_color, labeltxtFormat);
      }
    }
    drawText(i, candidates, candidate_text_color, txtFormat,
             m_layout->GetCandidateTextRect(i));
    drawText(i, comments, comment_text_color, commenttxtFormat,
             m_layout->GetCandidateCommentRect(i));
    drawn = true;
  }
  // draw highlight mark
  if (COLORNOTTRANSPARENT(m_style.hilited_mark_color) && highlighted >= 0) {
    CRect rc = _GetInflatedCandRect(highlighted);
    if (!m_style.mark_text.empty()) {
      int vgap =
          m_layout->mark_height ? (rc.Height() - m_layout->mark_height) / 2 : 0;
      int hgap =
          m_layout->mark_width ? (rc.Width() - m_layout->mark_width) / 2 : 0;
      CRect hlRc;
      if (m_style.layout_type == UIStyle::LAYOUT_VERTICAL_TEXT ||
          m_style.layout_type == UIStyle::LAYOUT_VERTICAL_TEXT_FULLSCREEN)
        hlRc = CRect(rc.left + hgap, rc.top + pady,
                     rc.left + hgap + m_layout->mark_width,
                     rc.top + pady + m_layout->mark_height);
      else
        hlRc = CRect(rc.left + padx, rc.top + vgap,
                     rc.left + padx + m_layout->mark_width, rc.bottom - vgap);
      _TextOut(hlRc, m_style.mark_text.c_str(), m_style.mark_text.length(),
               m_style.hilited_mark_color, txtFormat);
    } else {
      int height = MIN(rc.Height() - pady * 2,
                       rc.Height() - DPI_SCALE(m_style.round_corner) * 2);
      int width = MIN(rc.Width() - padx * 2,
                      rc.Width() - DPI_SCALE(m_style.round_corner) * 2);
      width = MIN(width, static_cast<int>(rc.Width() * 0.618));
      height = MIN(height, static_cast<int>(rc.Height() * 0.618));
      if (m_bar_scale != 1.0f) {
        width = static_cast<int>(width * m_bar_scale);
        height = static_cast<int>(height * m_bar_scale);
      }

      CRect mkrc;
      int mark_radius;
      if (m_style.layout_type == UIStyle::LAYOUT_VERTICAL_TEXT ||
          m_style.layout_type == UIStyle::LAYOUT_VERTICAL_TEXT_FULLSCREEN) {
        int x = rc.left + (rc.Width() - width) / 2;
        mkrc = CRect(x, rc.top, x + width, rc.top + m_layout->mark_height);
        mark_radius = mkrc.Height() / 2;
      } else {
        int y = rc.top + (rc.Height() - height) / 2;
        mkrc = CRect(rc.left, y, rc.left + m_layout->mark_width, y + height);
        mark_radius = mkrc.Width() / 2;
      }
      IsToRoundStruct roundInfo;
      _HighlightRect(mkrc, mark_radius, 0, m_style.hilited_mark_color, 0, 0,
                     roundInfo);
    }
  }
  return drawn;
}

void WeaselPanel::_TextOut(CRect& rc,
                           const wstring& text,
                           size_t cch,
                           uint32_t color,
                           PtTextFormat& pTextFormat) {
  if (!pTextFormat.Get() || !m_pD2D || !m_pD2D->m_pWriteFactory)
    return;
  m_pD2D->SetBrushColor(color);

  ComPtr<IDWriteTextLayout> pTextLayout;
  HRESULT hr = m_pD2D->m_pWriteFactory->CreateTextLayout(
      text.c_str(), cch, pTextFormat.Get(), rc.Width(), rc.Height(),
      reinterpret_cast<IDWriteTextLayout**>(pTextLayout.GetAddressOf()));
  if (FAILED(hr) || !pTextLayout)
    return;
  if (m_style.layout_type == UIStyle::LAYOUT_VERTICAL_TEXT ||
      m_style.layout_type == UIStyle::LAYOUT_VERTICAL_TEXT_FULLSCREEN) {
    DWRITE_FLOW_DIRECTION flow = m_style.vertical_text_left_to_right
                                     ? DWRITE_FLOW_DIRECTION_LEFT_TO_RIGHT
                                     : DWRITE_FLOW_DIRECTION_RIGHT_TO_LEFT;
    pTextLayout->SetReadingDirection(DWRITE_READING_DIRECTION_TOP_TO_BOTTOM);
    pTextLayout->SetFlowDirection(flow);
  } else {
    pTextLayout->SetReadingDirection(DWRITE_READING_DIRECTION_LEFT_TO_RIGHT);
    pTextLayout->SetFlowDirection(DWRITE_FLOW_DIRECTION_TOP_TO_BOTTOM);
  }
  float offsetx = (float)rc.left;
  float offsety = (float)rc.top;

  DWRITE_OVERHANG_METRICS omt;
  pTextLayout->GetOverhangMetrics(&omt);
  if (m_style.layout_type != UIStyle::LAYOUT_VERTICAL_TEXT &&
      m_style.layout_type != UIStyle::LAYOUT_VERTICAL_TEXT_FULLSCREEN &&
      omt.left > 0)
    offsetx += omt.left;
  if ((m_style.layout_type == UIStyle::LAYOUT_VERTICAL_TEXT ||
       m_style.layout_type == UIStyle::LAYOUT_VERTICAL_TEXT_FULLSCREEN) &&
      omt.top > 0)
    offsety += omt.top;

  m_pD2D->DrawTextLayout(pTextLayout, offsetx, offsety, color);
  // draw rectangle for debug
  // m_pD2D->dc->DrawRectangle(
  //     D2D1::RectF((float)rc.left, (float)rc.top, (float)rc.right,
  //                 (float)rc.bottom),
  //     m_pD2D->m_pBrush.Get(), 1.0f); // 1.0f is the border width
}

void WeaselPanel::_HighlightRect(const RECT& rect,
                                 float radius,
                                 uint32_t border,
                                 uint32_t back_color,
                                 uint32_t shadow_color,
                                 uint32_t border_color,
                                 const IsToRoundStruct& roundInfo) {
  if (roundInfo.Hemispherical) {
    radius = DPI_SCALE(m_style.round_corner_ex) - DPI_SCALE(border) / 2.0f;
    if (radius < 0.0f)
      radius = 0.0f;
  }
  // draw shadow
  if (COLORNOTTRANSPARENT(shadow_color) && DPI_SCALE(m_style.shadow_radius))
    m_pD2D->FillGeometry(rect, shadow_color, radius, roundInfo, true);
  // draw back color
  if (COLORNOTTRANSPARENT(back_color))
    m_pD2D->FillGeometry(rect, back_color, radius, roundInfo);
  // draw border
  if (COLORNOTTRANSPARENT(border_color) && border) {
    float hb = -(float)border / 2;
    ComPtr<ID2D1PathGeometry> pGeometry;
    HR(m_pD2D->CreateRoundedRectanglePath(rect, radius + hb, roundInfo,
                                          pGeometry));
    m_pD2D->SetBrushColor(border_color);
    m_pD2D->dc->DrawGeometry(pGeometry.Get(), m_pD2D->m_pBrush.Get(), border);
  }
}

void WeaselPanel::_ShiftCandidates(int dy) {
  for (int i = 0; i < m_candidateCount; ++i) {
    m_layout->GetCandidateRect(i).OffsetRect(0, dy);
    m_layout->GetCandidateLabelRect(i).OffsetRect(0, dy);
    m_layout->GetCandidateTextRect(i).OffsetRect(0, dy);
    m_layout->GetCandidateCommentRect(i).OffsetRect(0, dy);
  }
  m_layout->GetHighlightRect().OffsetRect(0, dy);
}

// If TSF cannot locate the marked range, keep the candidates next to the
// editor. Move the separate strip and its hit targets to the far side.
void WeaselPanel::_PlaceStripBelow(bool below) {
  if (below == m_stripBelow)
    return;
  const int direction = below ? 1 : -1;
  const int stripDy = direction * (m_layout->GetContentRect().Height() - m_panelInfo.Height());
  const int bodyDy = -direction * (m_panelInfo.Height() + m_stripGap);
  m_panelInfo.OffsetRect(0, stripDy);
  _ShiftCandidates(bodyDy);
  for (auto& part : m_panelItems)
    part.rect.OffsetRect(0, part.command == PanelCommand::Auxiliary ? stripDy : bodyDy);
  m_stripBelow = below;
}

// DirectComposition makes unpainted pixels transparent, but the HWND would
// still intercept clicks in the editor. Give it the same outline as the paint
// geometry. Windows owns an HRGN only after SetWindowRgn succeeds.
bool WeaselPanel::_SetInlineShape(bool attach) {
  if (!attach) {
    if (!m_shelf.IsRectEmpty()) {
      SetWindowRgn(m_hWnd, nullptr, FALSE);
      m_shelf.SetRectEmpty();
    }
    return false;
  }
  CRect body = m_layout->GetContentRect();
  if (m_stripBelow)
    body.bottom = m_panelInfo.top - m_stripGap;
  else
    body.top = m_panelInfo.bottom + m_stripGap;
  const int limit = MAX(0, MIN(body.Width(), body.Height()) / 2);
  const int radius = std::clamp(DPI_SCALE(m_style.round_corner_ex), 0, limit);
  if (m_shelf == m_panelInfo && m_body == body && m_bodyRadius == radius)
    return true;
  HRGN shape = panel::CreateRegion(m_panelInfo, body, radius);
  if (!shape || !SetWindowRgn(m_hWnd, shape, FALSE)) {
    if (shape)
      DeleteObject(shape);
    return _SetInlineShape(false);
  }
  m_shelf = m_panelInfo;
  m_body = body;
  m_bodyRadius = radius;
  return true;
}

void WeaselPanel::_Reposition() {
  if (!m_layout || !m_hWnd || !m_pD2D || IsLoaderLockHeld())
    return;

  MONITORINFO info{};
  info.cbSize = sizeof(info);
  RECT anchor = m_inputPos;
  if (m_style.ascii_tip_follow_cursor && m_ctx.empty() && !m_status.composing &&
      m_layout->ShouldDisplayStatusIcon()) {
    POINT mouse{};
    if (GetCursorPos(&mouse))
      anchor = {mouse.x - STATUS_ICON_SIZE, mouse.y - STATUS_ICON_SIZE, mouse.x,
                mouse.y};
  }
  const auto monitor = MonitorFromRect(&anchor, MONITOR_DEFAULTTONEAREST);
  if (!monitor || !GetMonitorInfo(monitor, &info))
    return;

  CRect window;
  if (!GetWindowRect(m_hWnd, &window))
    return;
  const bool useEditor = (m_ctx.panel.revision || m_candidateCount) &&
                         NOT_FULLSCREENLAYOUT(m_style);
  const RECT view = useEditor
                        ? panel::EditorArea(info.rcWork, m_editorBounds, anchor)
                        : info.rcWork;
  const int gap = (std::max)(1, DPI_SCALE(6));
  LONG x = anchor.left;
  LONG below = anchor.bottom + gap;
  LONG above = anchor.top - window.Height() - gap;
  if (DPI_SCALE(m_style.shadow_radius)) {
    x -=
        (m_style.shadow_offset_x >= 0 || COLORTRANSPARENT(m_style.shadow_color))
            ? m_layout->offsetX
            : m_layout->offsetX / 2;
    below -=
        (m_style.shadow_offset_y > 0 || COLORTRANSPARENT(m_style.shadow_color))
            ? m_layout->offsetY
            : m_layout->offsetY / 2;
    if (m_style.shadow_offset_y > 0)
      above -= DPI_SCALE(m_style.shadow_offset_y);
    above +=
        (m_style.shadow_offset_y < 0 || COLORTRANSPARENT(m_style.shadow_color))
            ? m_layout->offsetY
            : m_layout->offsetY / 2;
  }
  if (m_style.layout_type == UIStyle::LAYOUT_VERTICAL_TEXT &&
      !m_style.vertical_text_left_to_right) {
    x += m_layout->offsetX - window.Width();
    if (m_style.shadow_offset_x < 0)
      x += m_layout->offsetX;
  }
  // Keep row margins and highlight padding inside the visible window.
  const bool inlineText = m_layout->IsInlinePreedit() &&
                          (m_ctx.panel.revision || m_candidateCount) &&
                          m_style.layout_type != UIStyle::LAYOUT_VERTICAL_TEXT;
  if (inlineText && !m_candidateCount && m_inlineIndent > 0)
    x = anchor.left - (m_panelInfo.left - m_inlineIndent);
  const int contentTop = m_layout->GetContentRect().top;
  if (inlineText && m_candidateCount && m_ctx.aux.empty())
    below = panel::InlineTop(anchor.bottom, contentTop, 0);
  const int sharedY =
      panel::InlineTop(anchor.bottom, contentTop, m_panelInfo.Height(), m_stripGap);
  const LONG desiredX = x;
  const auto placeLeft = [&](const RECT& area) -> LONG {
    if (inlineText && m_candidateCount) {
      const auto& body = m_layout->GetContentRect();
      return panel::InlineWindowLeft(info.rcWork, area, anchor.left,
                                     body.left, body.right,
                                     m_panelInfo.IsRectEmpty() ? body.right : m_panelInfo.right);
    }
    return panel::ClampLeft(info.rcWork, area, window.Width(), desiredX);
  };
  x = placeLeft(view);
  const bool keepAbove = m_sticky && above >= view.top;
  // A single-line editor describes its text viewport, not the usable
  // popup area. Keep the marked range clear, even after horizontal clamping.
  const auto fits = [&](LONG left, const RECT& area) {
    return panel::CanAttach(m_ctx.panel.inline_offset, anchor.left, DPI_SCALE(8),
                            left, sharedY, window.Height(), m_panelInfo.left,
                            area.top, area.bottom);
  };
  bool shareLine = false;
  if (m_inlineIndent > 0 && !keepAbove) {
    shareLine = fits(x, view);
    if (!shareLine) {
      const LONG screenX = placeLeft(info.rcWork);
      if (fits(screenX, info.rcWork)) {
        x = screenX;
        shareLine = true;
      }
    }
  }
  const auto fallback = panel::PlaceVertically(info.rcWork, view, window.Height(),
                                               below, above, m_sticky);
  const bool shape = inlineText && m_ctx.aux.empty() && !m_panelInfo.IsRectEmpty();
  _PlaceStripBelow(shape && m_stripGap && !shareLine && !fallback.above);
  const bool shaped = _SetInlineShape(shape);
  const auto placement = shareLine && shaped
      ? panel::Placement{sharedY, false} : fallback;
  m_sticky = placement.above;
  m_istorepos = m_sticky && !shaped && !m_ctx.panel.expanded && m_style.vertical_auto_reverse &&
                m_style.layout_type == UIStyle::LAYOUT_VERTICAL;
  SetWindowPos(m_hWnd, HWND_TOPMOST, x, placement.top, 0, 0,
               SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOREDRAW);
}

static HBITMAP CopyDCToBitmap(HDC hDC, LPRECT lpRect) {
  if (!hDC || !lpRect || IsRectEmpty(lpRect))
    return NULL;
  int nWidth = lpRect->right - lpRect->left;
  int nHeight = lpRect->bottom - lpRect->top;
  HDC hMemDC = CreateCompatibleDC(hDC);
  if (!hMemDC)
    return NULL;
  HBITMAP hBitmap = CreateCompatibleBitmap(hDC, nWidth, nHeight);
  if (!hBitmap) {
    DeleteDC(hMemDC);
    return NULL;
  }
  HBITMAP hOldBitmap = (HBITMAP)SelectObject(hMemDC, hBitmap);
  StretchBlt(hMemDC, 0, 0, nWidth, nHeight, hDC, lpRect->left, lpRect->top,
             nWidth, nHeight, SRCCOPY);
  SelectObject(hMemDC, hOldBitmap);
  DeleteDC(hMemDC);
  return hBitmap;
}

void WeaselPanel::_CaptureRect(CRect& rect) {
  HDC ScreenDC = ::GetDC(NULL);
  RECT rc_screen = rect;
  ::MapWindowPoints(m_hWnd, HWND_DESKTOP, reinterpret_cast<LPPOINT>(&rc_screen),
                    2);
  // capture input window
  if (::OpenClipboard(m_hWnd)) {
    HBITMAP bmp = CopyDCToBitmap(ScreenDC, &rc_screen);
    EmptyClipboard();
    HANDLE result = SetClipboardData(CF_BITMAP, bmp);
    CloseClipboard();
    if (!result && bmp) {
      DeleteObject(bmp);
    }
  }
  ::ReleaseDC(NULL, ScreenDC);
}

void WeaselPanel::OnDestroy() {
  // ensure timers are cleared and then reset state
  _ClearTimers();
  if (GetCapture() == m_hWnd)
    ReleaseCapture();

  m_hoverIndex = -1;
  m_layout.reset();
  ++m_layoutGeneration;
  // The next HWND starts with a small placeholder size.
  m_refreshPending = false;
  m_lastWindowWidth = -1;
  m_lastWindowHeight = -1;
  m_sticky = false;
  m_shelf.SetRectEmpty();
  m_editorBounds = {};
  m_dragging = false;
}

HRESULT WeaselPanel::OnScroll(UINT uMsg, WPARAM wParam, LPARAM lParam) {
  if (m_preview_mode)
    return 0;
  int delta = GET_WHEEL_DELTA_WPARAM(wParam);
  if (m_uiCallback && delta != 0) {
    bool scroll_down = delta < 0;
    const auto& panel = m_ctx.panel;
    if (m_panelCallback && panel.revision && (panel.expanded || m_style.paging_on_scroll)) {
      const int next = m_ctx.cinfo.highlighted + (scroll_down ? 1 : -1);
      if (!panel.emoji && !m_style.paging_on_scroll && next >= 0 && next < m_candidateCount)
        m_panelCallback({panel.revision, PanelCommand::Highlight, panel.first + next});
      else
        m_panelCallback({panel.revision, scroll_down ? PanelCommand::Next :
                         PanelCommand::Previous, 0});
      return 0;
    }
    m_uiCallback(NULL, NULL, NULL, &scroll_down);
  }
  return 0;
}

LRESULT WeaselPanel::OnMouseMove(UINT uMsg, WPARAM wParam, LPARAM lParam) {
  if (m_preview_mode) {
    if (m_dragging) {
      POINT point{};
      GetCursorPos(&point);
      const int dx = point.x - m_drag_start.x;
      const int dy = point.y - m_drag_start.y;
      SetWindowPos(m_hWnd, nullptr, m_drag_window.left + dx,
                   m_drag_window.top + dy, 0, 0,
                   SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER);
    }
    return 0;
  }
  if (m_style.hover_type == UIStyle::NONE)
    return 0;
  CPoint point(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
  bool hovered = false;
  bool hover_index_change = false;
  CPoint ptScreen = point;
  ClientToScreen(m_hWnd, &ptScreen);
  if (ptScreen == m_lastCursorPos)
    return 0;
  m_lastCursorPos = ptScreen;
  for (int i = 0; i < m_candidateCount; i++) {
    CRect rect = _GetInflatedCandRect(i);
    if (rect.PtInRect(point)) {
      hovered = true;
      if (i != m_ctx.cinfo.highlighted) {
        if (m_style.hover_type == UIStyle::HoverType::HILITE) {
          if (m_panelCallback && m_ctx.panel.revision) {
            m_panelCallback({m_ctx.panel.revision, PanelCommand::Highlight,
                             m_ctx.panel.first + i});
            return 0;
          }
          if (m_uiCallback) {
            size_t hover_index = i;
            m_uiCallback(nullptr, &hover_index, nullptr, nullptr);
          }
        } else if (m_hoverIndex != i) {
          m_hoverIndex = i;
          hover_index_change = true;
        }
      } else if (m_style.hover_type == UIStyle::HoverType::SEMI_HILITE &&
                 m_hoverIndex != -1) {
        m_hoverIndex = -1;
        hover_index_change = true;
      }
    }
  }
  if (!hovered && m_hoverIndex >= 0) {
    m_hoverIndex = -1;
    hover_index_change = true;
  }
  if (hover_index_change)
    RedrawWindow();
  return 0;
}

LRESULT WeaselPanel::OnMouseActive(UINT uMsg, WPARAM wParam, LPARAM lParam) {
  return MA_NOACTIVATE;
}

LRESULT WeaselPanel::OnLeftClickUp(UINT uMsg, WPARAM wParam, LPARAM lParam) {
  if (m_preview_mode) {
    if (m_dragging) {
      m_dragging = false;
      ReleaseCapture();
      // A click without a drag reattaches the preview to its parent dialog.
      POINT point{};
      GetCursorPos(&point);
      const int dx = point.x - m_drag_start.x;
      const int dy = point.y - m_drag_start.y;
      const int cx = GetSystemMetrics(SM_CXDRAG);
      const int cy = GetSystemMetrics(SM_CYDRAG);
      if (dx > -cx && dx < cx && dy > -cy && dy < cy) {
        m_preview_detached = false;
        RepositionPreview();
      }
    }
    return 0;
  }
  if (m_panelPress || (m_ctx.panel.revision && m_panelCallback)) {
    auto pressed = m_panelPress;
    m_panelPress.reset();
    if (!pressed || hide_candidates || !m_panelCallback)
      return 0;
    auto hit = _HitPanel(CPoint(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)));
    if (!hit || hit->revision != pressed->revision ||
        hit->command != pressed->command || hit->index != pressed->index)
      return 0;
    if (hit->command == PanelCommand::Auxiliary &&
        hit->index >= m_ctx.panel.auxiliary.size())
      _PanelOverflow(hit->index - m_ctx.panel.auxiliary.size(), hit->revision);
    else
      m_panelCallback(*hit);
    return 0;
  }
  if (hide_candidates || m_candidateCount <= 0)
    return 0;
  const int highlighted = (m_ctx.cinfo.highlighted >= 0 &&
                           m_ctx.cinfo.highlighted < m_candidateCount)
                              ? m_ctx.cinfo.highlighted
                              : -1;
  if (highlighted < 0)
    return 0;
  CPoint point(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));

  ::KillTimer(m_hWnd, AUTOREV_TIMER);
  m_bar_scale = 1.0;
  m_clickTimer = 0;

  auto rect = _GetInflatedCandRect(highlighted);
  if (rect.PtInRect(point)) {
    size_t i = (size_t)highlighted;
    if (m_uiCallback) {
      m_uiCallback(&i, nullptr, nullptr, nullptr);
      if (!m_status.composing)
        DestroyWindow();
    }
  } else {
    RedrawWindow();
  }
  return 0;
}

LRESULT WeaselPanel::OnLeftClickDown(UINT uMsg, WPARAM wParam, LPARAM lParam) {
  if (m_preview_mode) {
    GetCursorPos(&m_drag_start);
    GetWindowRect(m_hWnd, &m_drag_window);
    m_dragging = true;
    m_preview_detached = true;
    SetCapture(m_hWnd);
    return 0;
  }
  m_panelPress.reset();
  if (hide_candidates || (m_candidateCount <= 0 && !m_ctx.panel.has_info()))
    return 0;
  const int highlighted = (m_ctx.cinfo.highlighted >= 0 &&
                           m_ctx.cinfo.highlighted < m_candidateCount)
                              ? m_ctx.cinfo.highlighted
                              : -1;
  CPoint point(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
  auto padx = DPI_SCALE(m_style.hilite_padding_x);
  auto pady = DPI_SCALE(m_style.hilite_padding_y);
  // capture
  if (m_style.click_to_capture) {
    CRect rcw;
    GetClientRect(m_hWnd, &rcw);
    auto recth = highlighted >= 0 ? _GetInflatedCandRect(highlighted) : CRect();
    if (recth.PtInRect(point))
      _CaptureRect(recth);
    else {
      CRect crc(rcw);
      // if shadow_color transparent, decrease the capture rectangle size
      if (COLORTRANSPARENT(m_style.shadow_color) &&
          DPI_SCALE(m_style.shadow_radius) != 0) {
        int shadow_gap =
            (m_style.shadow_offset_x == 0 && m_style.shadow_offset_y == 0)
                ? 2 * DPI_SCALE(m_style.shadow_radius)
                : DPI_SCALE(m_style.shadow_radius) +
                      DPI_SCALE(m_style.shadow_radius) / 2;
        int ofx = padx + abs(DPI_SCALE(m_style.shadow_offset_x)) + shadow_gap >
                          abs(DPI_SCALE(m_style.margin_x))
                      ? padx + abs(DPI_SCALE(m_style.shadow_offset_x)) +
                            shadow_gap - abs(DPI_SCALE(m_style.margin_x))
                      : 0;
        int ofy = pady + abs(DPI_SCALE(m_style.shadow_offset_y)) + shadow_gap >
                          abs(DPI_SCALE(m_style.margin_y))
                      ? pady + abs(DPI_SCALE(m_style.shadow_offset_y)) +
                            shadow_gap - abs(DPI_SCALE(m_style.margin_y))
                      : 0;
        crc.DeflateRect(m_layout->offsetX - ofx, m_layout->offsetY - ofy);
      }
      _CaptureRect(crc);
    }
  }
  if (m_ctx.panel.revision && m_panelCallback) {
    m_panelPress = _HitPanel(point);
    return 0;
  }
  // page buttons, and click to select
  {
    if (!m_ctx.panel.revision && m_style.show_paging && m_candidateCount && !m_style.inline_preedit &&
        COLORNOTTRANSPARENT(m_style.prevpage_color) &&
        COLORNOTTRANSPARENT(m_style.nextpage_color)) {
      // click prepage
      if (m_ctx.cinfo.currentPage != 0) {
        CRect prc = m_layout->GetPrepageRect();
        if (m_istorepos)
          prc.OffsetRect(0, m_offsety_preedit);
        if (prc.PtInRect(point)) {
          bool nextPage = false;
          if (m_uiCallback)
            m_uiCallback(NULL, NULL, &nextPage, NULL);
          return 0;
        }
      }
      // click nextpage
      if (!m_ctx.cinfo.is_last_page) {
        CRect prc = m_layout->GetNextpageRect();
        if (m_istorepos)
          prc.OffsetRect(0, m_offsety_preedit);
        if (prc.PtInRect(point)) {
          bool nextPage = true;
          if (m_uiCallback)
            m_uiCallback(NULL, NULL, &nextPage, NULL);
          return 0;
        }
      }
    }
    // select by click relative actions
    for (size_t i = 0; i < m_candidateCount && i < MAX_CANDIDATES_COUNT; ++i) {
      auto rect = _GetInflatedCandRect(i);
      if (rect.PtInRect(point)) {
        m_bar_scale = 0.8f;
        //  modify highlighted
        if (i != m_ctx.cinfo.highlighted) {
          if (m_uiCallback)
            m_uiCallback(NULL, &i, NULL, NULL);
        } else {
          RedrawWindow();
        }
        m_clickTimer = ::SetTimer(m_hWnd, AUTOREV_TIMER, 1000, NULL);
        return 0;
      }
    }
  }
  return 0;
}

LRESULT CALLBACK WeaselPanel::WindowProc(HWND hwnd,
                                         UINT uMsg,
                                         WPARAM wParam,
                                         LPARAM lParam) {
  if (uMsg == WM_NCCREATE) {
    auto self = static_cast<WeaselPanel*>(
        reinterpret_cast<LPCREATESTRUCT>(lParam)->lpCreateParams);
    SetWindowLongPtr(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
  }
  auto self =
      reinterpret_cast<WeaselPanel*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
  if (self)
    return self->MsgHandler(hwnd, uMsg, wParam, lParam);
  return DefWindowProc(hwnd, uMsg, wParam, lParam);
}

LRESULT WeaselPanel::MsgHandler(HWND hwnd,
                                UINT uMsg,
                                WPARAM wParam,
                                LPARAM lParam) {
  switch (uMsg) {
    case WM_WEASEL_REFRESH:
      m_refreshPending = false;
      Refresh();
      return 0;
    case WM_PAINT:
      DoPaint();
      break;
    case WM_SETTINGCHANGE:
    case WM_THEMECHANGED:
    case WM_SYSCOLORCHANGE:
      if (::IsWindowVisible(hwnd))
        RedrawWindow();
      break;
    case WM_DESTROY:
      OnDestroy();
      return 0;
    case WM_NCDESTROY:
      SetWindowLongPtr(hwnd, GWLP_USERDATA, 0);
      return DefWindowProc(hwnd, uMsg, wParam, lParam);
    case WM_NCHITTEST:
      // A detached panel may extend over the input line by its transparent
      // shadow allowance. Let the editor handle clicks in that margin.
      if (m_layout && m_layout->IsInlinePreedit() && m_ctx.panel.revision &&
          m_shelf.IsRectEmpty() && !m_preview_mode) {
        POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        if (ScreenToClient(hwnd, &point) &&
            !m_layout->GetContentRect().PtInRect(point))
          return HTTRANSPARENT;
      }
      break;
    case WM_MOUSEMOVE:
      OnMouseMove(uMsg, wParam, lParam);
      break;
    case WM_MOUSEACTIVATE:
      return OnMouseActive(uMsg, wParam, lParam);
    case WM_MOUSEWHEEL:
      return OnScroll(uMsg, wParam, lParam);
    case WM_LBUTTONUP:
      return OnLeftClickUp(uMsg, wParam, lParam);
    case WM_LBUTTONDOWN:
      return OnLeftClickDown(uMsg, wParam, lParam);
    case WM_DPICHANGED:
      if (m_movingToMonitor || IsLoaderLockHeld())
        return 0;
      if (lParam) {
        const auto* rc = reinterpret_cast<const RECT*>(lParam);
        ::SetWindowPos(hwnd, nullptr, rc->left, rc->top, rc->right - rc->left,
                       rc->bottom - rc->top,
                       SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);
      }
      if (m_pD2D) {
        m_pD2D->InitDpiInfo();
        if (!m_style.font_face.empty())
          m_pD2D->InitDirectWriteResources();
      }
      Refresh();
      return 0;
    case WM_TIMER:
      if (wParam == AUTOREV_TIMER) {
        ::KillTimer(m_hWnd, AUTOREV_TIMER);
        m_clickTimer = 0;
        m_bar_scale = 1.0f;
        InvalidateRect(m_hWnd, nullptr, TRUE);
        return 0;
      } else if (wParam == AUTOHIDE_TIMER) {
        ::KillTimer(m_hWnd, AUTOHIDE_TIMER);
        m_autoHideTimer = 0;
        // hide the panel on auto-hide
        ShowWindow(SW_HIDE);
        return 0;
      }
  }
  return DefWindowProc(hwnd, uMsg, wParam, lParam);
}
