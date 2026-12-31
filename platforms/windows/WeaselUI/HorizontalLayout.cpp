#include "HorizontalLayout.h"
#include <vector>

using namespace weasel;

void HorizontalLayout::DoLayout() {
  int width = offsetX + real_margin_x, height = offsetY + real_margin_y;
  int w = offsetX + real_margin_x;

  /* calc mark_text sizes */
  int base_offset = _CalcMarkMetrics(false);

  // calc page indicator
  int pgw = 0, pgh = 0;
  _CalcPageIndicator(false, pgw, pgh);

  /* Preedit */
  if (!IsInlinePreedit() && !_context.preedit.str.empty()) {
    _LayoutInlineRect(_preeditSize, false, true, pgw, pgh, w, width, height,
                      _preeditRect);
  }

  /* Auxiliary */
  if (!_context.aux.str.empty()) {
    _LayoutInlineRect(_auxSize, false, false, pgw, pgh, w, width, height,
                      _auxiliaryRect);
  }

  int row_cnt = 0;
  int max_width_of_rows = 0;
  std::vector<int> height_of_rows(candidates_count);
  std::vector<int> row_of_candidate(candidates_count);
  std::vector<int> mintop_of_rows(candidates_count);
  std::vector<CandidateLineMetrics> row_lines;
  if (!_candidateTextLayouts.empty())
    row_lines.assign(candidates_count, _candidateLine);
  // only when there are candidates
  const auto& panel = _context.panel;
  const bool palette = panel.emoji && !panel.emoji_groups.empty();
  if (palette && candidates_count) {
    // The last page and a single-row category keep the full grid footprint.
    // Neither the category names nor a missing-glyph sequence widens a cell.
    const int columns = static_cast<int>(panel.columns);
    const int gap = MAX(2, static_cast<int>(4 * _pD2D->m_dpiScaleLayout));
    int cell = static_cast<int>(34 * _pD2D->m_dpiScaleLayout);
    for (int i = 0; i < candidates_count; ++i)
      cell = MAX(cell, static_cast<int>(_candidateTextSizes[i].cy) + 2 * gap);
    for (int i = 0; i < candidates_count; ++i) {
      const auto& text = _candidateTextSizes[i];
      const int x = w + (i % columns) * cell;
      const int y = height + (i / columns) * cell;
      row_of_candidate[i] = i / columns;
      _candidateRects[i].SetRect(x + gap / 2, y + gap / 2,
                                  x + cell - gap / 2, y + cell - gap / 2);
      const int left = x + MAX(0, (cell - text.cx) / 2);
      const int top = y + (cell - text.cy) / 2;
      _candidateLabelRects[i].SetRectEmpty();
      _candidateCommentRects[i].SetRectEmpty();
      _candidateTextRects[i].SetRect(left, top, left + text.cx, top + text.cy);
    }
    row_cnt = (candidates_count - 1) / columns;
    height += 3 * cell - offsetY;
    width = MAX(width, w + columns * cell);
  } else if (candidates_count) {
    w = offsetX + real_margin_x;
    for (auto i = 0; i < candidates_count && i < MAX_CANDIDATES_COUNT; ++i) {
      int current_cand_width = 0;
      if (i > 0)
        w += _style.candidate_spacing;
      if (id == i)
        w += base_offset;
      /* Label */
      const auto& labelSize = _candidateLabelSizes[i];
      _candidateLabelRects[i].SetRect(w, height, w + labelSize.cx,
                                      height + labelSize.cy);
      w += labelSize.cx;
      current_cand_width += labelSize.cx;

      /* Text */
      w += _style.hilite_spacing;
      const auto& textSize = _candidateTextSizes[i];
      _candidateTextRects[i].SetRect(w, height, w + textSize.cx,
                                     height + textSize.cy);
      w += textSize.cx;
      current_cand_width += (textSize.cx + _style.hilite_spacing);

      /* Comment */
      bool cmtFontNotTrans =
          (i == id && (_style.hilited_comment_text_color & 0xff000000)) ||
          (i != id && (_style.comment_text_color & 0xff000000));
      const bool has_comment =
          !comments.at(i).str.empty() && cmtFontValid && cmtFontNotTrans;
      if (has_comment) {
        const auto& commentSize = _candidateCommentSizes[i];
        w += _style.hilite_spacing;
        _candidateCommentRects[i].SetRect(w, height, w + commentSize.cx,
                                          height + commentSize.cy);
        w += commentSize.cx;
        current_cand_width += (commentSize.cx + _style.hilite_spacing);
      } else /* Used for highlighted candidate calculation below */
        _candidateCommentRects[i].SetRect(w, height, w, height + textSize.cy);

      int base_left = (i == id) ? _candidateLabelRects[i].left - base_offset
                                : _candidateLabelRects[i].left;
      // if not the first candidate of current row, and current candidate's
      // right > _style.max_width
      const bool row_start = _context.panel.expanded && i > 0 &&
                             i % _context.panel.columns == 0;
      if (row_start || (!_context.panel.expanded && _style.max_width > 0 &&
          (base_left > real_margin_x + offsetX) &&
          (_candidateCommentRects[i].right - offsetX + real_margin_x >
           _style.max_width))) {
        // max_width_of_rows current row
        max_width_of_rows =
            MAX(max_width_of_rows, _candidateCommentRects[i - 1].right);
        w = offsetX + real_margin_x + (i == id ? base_offset : 0);
        int ofx = w - _candidateLabelRects[i].left;
        int ofy = height_of_rows[row_cnt] + _style.candidate_spacing;
        // offset rects to next row
        _candidateLabelRects[i].OffsetRect(ofx, ofy);
        _candidateTextRects[i].OffsetRect(ofx, ofy);
        _candidateCommentRects[i].OffsetRect(ofx, ofy);
        // max width of next row, if it's the last candidate, make sure
        // max_width_of_rows calc right
        max_width_of_rows =
            MAX(max_width_of_rows, _candidateCommentRects[i].right);
        mintop_of_rows[row_cnt] = height;
        height += ofy;
        // re calc rect position, decrease offsetX for origin
        w += current_cand_width;
        row_cnt++;
      } else
        max_width_of_rows = MAX(max_width_of_rows, w);
      // calculate height of current row is the max of three rects
      mintop_of_rows[row_cnt] = height;
      if (!row_lines.empty()) {
        const auto& layouts = _candidateTextLayouts[i];
        auto& line = row_lines[row_cnt];
        line.Include(layouts.label.line);
        line.Include(layouts.text.line);
        if (has_comment)
          line.Include(layouts.comment.line);
        height_of_rows[row_cnt] = line.height();
      } else {
        height_of_rows[row_cnt] =
            MAX(height_of_rows[row_cnt], _candidateLabelRects[i].Height(),
                _candidateTextRects[i].Height(),
                _candidateCommentRects[i].Height());
      }
      // set row info of current candidate
      row_of_candidate[i] = row_cnt;
    }

    // reposition for alignment, exp when rect height not equal to
    // height_of_rows
    for (auto i = 0; i < candidates_count && i < MAX_CANDIDATES_COUNT; ++i) {
      int base_left = (i == id) ? _candidateLabelRects[i].left - base_offset
                                : _candidateLabelRects[i].left;
      const int height_of_current_raw = height_of_rows[row_of_candidate[i]];
      _candidateRects[i].SetRect(
          base_left, mintop_of_rows[row_of_candidate[i]],
          _candidateCommentRects[i].right,
          mintop_of_rows[row_of_candidate[i]] + height_of_current_raw);
      if (!row_lines.empty()) {
        const auto& layouts = _candidateTextLayouts[i];
        const int baseline = row_lines[row_of_candidate[i]].ascent;
        _candidateLabelRects[i].OffsetRect(
            0, baseline - layouts.label.line.ascent);
        _candidateTextRects[i].OffsetRect(0,
                                          baseline - layouts.text.line.ascent);
        _candidateCommentRects[i].OffsetRect(
            0, baseline - layouts.comment.line.ascent);
      } else if (_style.align_type != UIStyle::ALIGN_TOP) {
        int ol = 0, ot = 0, oc = 0;
        if (_style.align_type == UIStyle::ALIGN_CENTER) {
          ol = (height_of_current_raw - _candidateLabelRects[i].Height()) / 2;
          ot = (height_of_current_raw - _candidateTextRects[i].Height()) / 2;
          oc = (height_of_current_raw - _candidateCommentRects[i].Height()) / 2;
        } else if (_style.align_type == UIStyle::ALIGN_BOTTOM) {
          ol = (height_of_current_raw - _candidateLabelRects[i].Height());
          ot = (height_of_current_raw - _candidateTextRects[i].Height());
          oc = (height_of_current_raw - _candidateCommentRects[i].Height());
        }
        _candidateLabelRects[i].OffsetRect(0, ol);
        _candidateTextRects[i].OffsetRect(0, ot);
        _candidateCommentRects[i].OffsetRect(0, oc);
      }
    }
    height = mintop_of_rows[row_cnt] + height_of_rows[row_cnt] - offsetY;
    // Keep engine row/column indices intact. Reserve the mark in every cell
    // so changing focus cannot shift the text or any following column.
    if (panel.expanded) {
      const int cols = MIN(candidates_count, static_cast<int>(panel.columns));
      std::vector<int> widths(cols, 0), starts(cols, offsetX + real_margin_x);
      int pitch = static_cast<int>(54 * _pD2D->m_dpiScaleLayout);
      const int gap = _style.candidate_spacing;
      for (int i = 0; i < candidates_count; ++i) {
        const int col = i % cols;
        const int span = base_offset + _candidateRects[i].right -
                         _candidateLabelRects[i].left;
        widths[col] = MAX(widths[col], span);
        pitch = MAX(pitch, _candidateRects[i].Height() + gap);
      }
      for (int col = 1; col < cols; ++col)
        starts[col] = starts[col - 1] + widths[col - 1] + gap;
      max_width_of_rows = starts.back() + widths.back();
      const int first = mintop_of_rows[0];
      for (int i = 0; i < candidates_count; ++i) {
        const int col = i % cols;
        auto& cell = _candidateRects[i];
        const int top = first + (i / cols) * pitch;
        const int dx = starts[col] + base_offset - _candidateLabelRects[i].left;
        const int dy = top - cell.top + (pitch - gap - cell.Height()) / 2;
        _candidateLabelRects[i].OffsetRect(dx, dy);
        _candidateTextRects[i].OffsetRect(dx, dy);
        _candidateCommentRects[i].OffsetRect(dx, dy);
        cell.SetRect(starts[col], top, starts[col] + widths[col], top + pitch - gap);
      }
      height = _candidateRects[candidates_count - 1].bottom - offsetY;
    }
    width = MAX(width, max_width_of_rows);
  } else {
    // Only laid-out preedit or auxiliary text contributes trailing spacing.
    if ((!IsInlinePreedit() && !_context.preedit.str.empty()) ||
        !_context.aux.str.empty())
      height -= _style.spacing;
    height -= offsetY;
    width += _style.hilite_spacing + _style.border;
  }

  width += real_margin_x;
  height += real_margin_y;

  if (candidates_count) {
    width = MAX(width, _style.min_width);
    height = MAX(height, _style.min_height);
  }
  if (candidates_count && !palette && !panel.expanded) {
    for (auto i = 0; i < candidates_count && i < MAX_CANDIDATES_COUNT; ++i) {
      // make rightest candidate's rect right the same for better look
      if ((i < candidates_count - 1 &&
           row_of_candidate[i] < row_of_candidate[i + 1]) ||
          (i == candidates_count - 1))
        _candidateRects[i].right = width - real_margin_x;
    }
  }
  _highlightRect = _candidateRects[id];
  _UpdateStatusIconLayout(&width, &height);
  _contentSize.SetSize(width + offsetX, height + 2 * offsetY);
  _contentRect.SetRect(0, 0, _contentSize.cx, _contentSize.cy);

  // calc page indicator
  if (_pageEnabled && candidates_count && !_style.inline_preedit) {
    int _prex = _contentSize.cx - offsetX - real_margin_x +
                _style.hilite_padding_x - pgw;
    int _prey =
        (_preeditRect.top + _preeditRect.bottom) / 2 - _pagePrevSize.cy / 2;
    _prePageRect.SetRect(_prex, _prey, _prex + _pagePrevSize.cx,
                         _prey + _pagePrevSize.cy);
    _nextPageRect.SetRect(
        _prePageRect.right + _style.hilite_spacing, _prey,
        _prePageRect.right + _style.hilite_spacing + _pageNextSize.cx,
        _prey + _pageNextSize.cy);
    if (ShouldDisplayStatusIcon()) {
      _prePageRect.OffsetRect(-STATUS_ICON_SIZE, 0);
      _nextPageRect.OffsetRect(-STATUS_ICON_SIZE, 0);
    }
  }

  // prepare temp rect _bgRect for roundinfo calculation
  CopyRect(_bgRect, _contentRect);
  _bgRect.DeflateRect(offsetX + 1, offsetY + 1);
  // prepare round info for single row status, only for single row situation
  _PrepareRoundInfo();
  // readjust for multi rows
  if (row_cnt)  // row_cnt > 0, at least 2 candidates
  {
    _roundInfo[0].IsBottomLeftNeedToRound = !_roundInfo[0].Hemispherical;
    _roundInfo[candidates_count - 1].IsTopRightNeedToRound =
        !_roundInfo[candidates_count - 1].Hemispherical;
    for (auto i = 1; i < candidates_count; i++) {
      if (_roundInfo[i].Hemispherical) {
        if (row_of_candidate[i - 1] == row_of_candidate[i] - 1) {
          if (row_of_candidate[i] == row_cnt)
            _roundInfo[i].IsBottomLeftNeedToRound = true;
          if (row_of_candidate[i - 1] == 0)
            _roundInfo[i - 1].IsTopRightNeedToRound =
                _style.inline_preedit || !_roundInfo[i - 1].Hemispherical;
          else
            _roundInfo[i - 1].IsTopRightNeedToRound =
                !_roundInfo[i - 1].Hemispherical;
        }
      }
    }
  }

  // Precompute preedit sub-rectangles
  _PrecomputePreeditRects(_preeditRect, _context.preedit, _preeditBeforeRect,
                          _preeditHiliteRect, _preeditAfterRect);

  // Precompute auxiliary sub-rectangles
  _PrecomputePreeditRects(_auxiliaryRect, _context.aux, _auxBeforeRect,
                          _auxHiliteRect, _auxAfterRect);

  // truely draw content size calculation
  _contentRect.DeflateRect(offsetX, offsetY);
}
