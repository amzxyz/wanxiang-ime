/* SPDX-License-Identifier: GPL-3.0-or-later */
// Text layout shared by the IMK panel and the settings preview.
// Derived from SquirrelPanel.swift, Leo Liu, 2024.
import AppKit

extension SquirrelView {
  static func candidateIndex(_ index: Int, count: Int, reversed: Bool) -> Int {
    reversed && (0..<count).contains(index) ? count - 1 - index : index
  }

  func render(preedit: String, selection selRange: NSRange, candidates: [String], comments: [String], labels: [String],
              highlighted requestedIndex: Int, reversed: Bool, page: Int, lastPage: Bool, size: NSSize,
              inputController: SquirrelInputController? = nil) {
    let theme = currentTheme
    let panel = inputController?.desktopPanel
    let index = panel?.focused == true ? -1 : requestedIndex
    panelHighlight = panel != nil
    let linear = theme.linear || panel?.expanded == true
    let vertical = theme.vertical && panel?.expanded != true
    let text = NSMutableAttributedString()
    let preeditRange: NSRange
    let highlightedPreeditRange: NSRange

    if !preedit.isEmpty {
      preeditRange = NSRange(location: 0, length: preedit.utf16.count)
      highlightedPreeditRange = selRange

      let line = NSMutableAttributedString(string: preedit)
      line.addAttributes(theme.preeditAttrs, range: preeditRange)
      line.addAttributes(theme.preeditHighlightedAttrs, range: selRange)
      text.append(line)

      text.addAttribute(.paragraphStyle, value: theme.preeditParagraphStyle, range: NSRange(location: 0, length: text.length))
      if !candidates.isEmpty {
        text.append(NSAttributedString(string: "\n", attributes: theme.preeditAttrs))
      }
    } else {
      preeditRange = .empty
      highlightedPreeditRange = .empty
    }

    var candidateRanges = [NSRange]()
    for row in candidates.indices {
      let i = Self.candidateIndex(row, count: candidates.count, reversed: reversed)
      let attrs = i == index ? theme.highlightedAttrs : theme.attrs
      var labelAttrs = i == index ? theme.labelHighlightedAttrs : theme.labelAttrs
      if let panel, panel.focused || (i + panel.first) / panel.columns != panel.highlighted / panel.columns {
        labelAttrs[.foregroundColor] = NSColor.clear
      }
      var commentAttrs = i == index ? theme.commentHighlightedAttrs : theme.commentAttrs

      let label = if theme.candidateFormat.contains(/\[label\]/) {
        if labels.count > 1 && i < labels.count {
          labels[i]
        } else if labels.count == 1 && i < labels.first!.count {
          String(labels.first![labels.first!.index(labels.first!.startIndex, offsetBy: i)])
        } else {
          "\(i+1)"
        }
      } else {
        ""
      }

      let candidate = theme.displayCandidate(candidates[i].precomposedStringWithCanonicalMapping)
      let comment = comments.indices.contains(i) ? comments[i].precomposedStringWithCanonicalMapping : ""

      let line = NSMutableAttributedString(string: theme.candidateFormat, attributes: labelAttrs)
      let candidateText = NSMutableAttributedString(string: candidate, attributes: attrs)
      if candidate.count <= 5 {
        preventLineBreaks(in: candidateText)
      }
      // Apply semantic accent/warning colors only for non-highlighted rows
      if let inputController, !inputController.specialCommentIndices.isEmpty && i != index {
        if let accent = inputController.specialCommentIndices[.commentHighlight], accent.contains(i) {
          commentAttrs[.foregroundColor] = theme.accentCommentTextColor
        } else if let warning = inputController.specialCommentIndices[.commentWarning], warning.contains(i) {
          commentAttrs[.foregroundColor] = theme.warningCommentTextColor
        }
      }
      let labelText = NSAttributedString(string: label, attributes: labelAttrs)
      let commentText = NSAttributedString(string: comment, attributes: commentAttrs)
      replace(placeholder: "[label]", in: line, with: labelText)
      let labeledLine = line.copy() as! NSAttributedString
      replace(placeholder: "[candidate]", in: line, with: candidateText)
      replace(placeholder: "[comment]", in: line, with: commentText)

      if line.length <= 10 {
        preventLineBreaks(in: line)
      }

      let rowBreak = panel.map { $0.expanded && row % $0.columns == 0 } ?? false
      let lineSeparator = NSAttributedString(string: linear && !rowBreak ? "  " : "\n", attributes: attrs)
      if row > 0 {
        text.append(lineSeparator)
      }
      let str = lineSeparator.mutableCopy() as! NSMutableAttributedString
      if vertical {
        str.addAttribute(.verticalGlyphForm, value: 1, range: NSRange(location: 0, length: str.length))
      }
      separatorWidth = str.boundingRect(with: .zero).width

      let paragraphStyleCandidate = (row == 0 ? theme.firstParagraphStyle : theme.paragraphStyle).mutableCopy() as! NSMutableParagraphStyle
      if linear {
        paragraphStyleCandidate.paragraphSpacingBefore -= theme.linespace
        paragraphStyleCandidate.lineSpacing = theme.linespace
      }
      if !linear, let labelEnd = labeledLine.string.firstMatch(of: /\[(candidate|comment)\]/)?.range.lowerBound {
        let labelString = labeledLine.attributedSubstring(from: NSRange(location: 0, length: labelEnd.utf16Offset(in: labeledLine.string)))
        let labelWidth = labelString.boundingRect(with: .zero, options: [.usesLineFragmentOrigin]).width
        paragraphStyleCandidate.headIndent = labelWidth
      }
      line.addAttribute(.paragraphStyle, value: paragraphStyleCandidate, range: NSRange(location: 0, length: line.length))

      candidateRanges.append(NSRange(location: text.length, length: line.length))
      text.append(line)
    }

    let storage = textContentStorage
    storage.performEditingTransaction {
      storage.attributedString = text
    }
    textView.setLayoutOrientation(vertical ? .vertical : .horizontal)

    textContainer.widthTracksTextView = false
    textContainer.heightTracksTextView = false
    textContainer.size = size
    textLayoutManager.ensureLayout(for: textLayoutManager.documentRange)
    textView.scrollToBeginningOfDocument(nil)
    drawView(candidateRanges: candidateRanges,
             hilightedIndex: Self.candidateIndex(index, count: candidates.count, reversed: reversed),
             preeditRange: preeditRange, highlightedPreeditRange: highlightedPreeditRange,
             canPageUp: panel == nil && page > 0, canPageDown: panel == nil && !lastPage)
  }
}

private extension SquirrelView {
  func replace(placeholder: String, in text: NSMutableAttributedString, with replacement: NSAttributedString) {
    let string = text.string
    for range in string.ranges(of: placeholder).reversed() {
      text.replaceCharacters(in: convert(range: range, in: string), with: replacement)
    }
  }

  func preventLineBreaks(in text: NSMutableAttributedString) {
    let string = text.string
    let range = convert(range: string.dropFirst().startIndex..<string.endIndex, in: string)
    text.addAttribute(.noBreak, value: true, range: range)
  }

  func convert(range: Range<String.Index>, in string: String) -> NSRange {
    let startPos = range.lowerBound.utf16Offset(in: string)
    let endPos = range.upperBound.utf16Offset(in: string)
    return NSRange(location: startPos, length: endPos - startPos)
  }
}

// The expanded list uses the same formatted strings as the normal list.
// Measure columns once and use the same rectangles for drawing and hit testing.
final class ExpandedCandidates: NSView {
  override var isFlipped: Bool { true }
  private(set) var cells: [NSRect] = []
  private var labels: [NSAttributedString] = []
  private var selected = -1
  private var palette = SquirrelTheme()

  func prepare(_ strings: [NSAttributedString], columns: Int, highlighted: Int,
               theme: SquirrelTheme, limit: CGFloat) -> NSSize {
    selected = highlighted
    palette = theme
    cells.removeAll(keepingCapacity: true)
    labels = strings.map { source in
      let line = NSMutableAttributedString(attributedString: source)
      let style = NSMutableParagraphStyle()
      style.lineBreakMode = .byTruncatingTail
      let range = NSRange(location: 0, length: line.length)
      line.addAttribute(.paragraphStyle, value: style, range: range)
      line.removeAttribute(.verticalGlyphForm, range: range)
      return line
    }
    let count = min(max(1, columns), labels.count)
    guard count > 0 else { return .zero }
    let gap: CGFloat = 8
    var widths = Array(repeating: CGFloat(38), count: count)
    var pitch: CGFloat = 54
    for (i, line) in labels.enumerated() {
      let size = line.size()
      widths[i % count] = max(widths[i % count], ceil(size.width) + 22)
      pitch = max(pitch, ceil(size.height) + 16)
    }
    // Share remaining width between long columns without stretching short ones.
    var room = max(CGFloat(count) * 38, limit - CGFloat(count + 1) * gap)
    for (n, col) in widths.indices.sorted(by: { widths[$0] < widths[$1] }).enumerated() {
      widths[col] = min(widths[col], floor(room / CGFloat(count - n)))
      room -= widths[col]
    }
    var x = gap
    let starts = widths.map { width -> CGFloat in
      defer { x += width + gap }
      return x
    }
    for i in labels.indices {
      let col = i % count
      cells.append(NSRect(x: starts[col], y: CGFloat(i / count) * pitch + gap / 2,
                          width: widths[col], height: pitch - gap))
    }
    needsDisplay = true
    return NSSize(width: x, height: CGFloat((labels.count + count - 1) / count) * pitch)
  }

  override func draw(_ dirtyRect: NSRect) {
    palette.backgroundColor.setFill()
    bounds.fill()
    for (i, cell) in cells.enumerated() where cell.intersects(dirtyRect) {
      if let color = i == selected ? palette.highlightedBackColor : palette.candidateBackColor {
        color.setFill()
        let radius = palette.hilitedCornerRadius
        NSBezierPath(roundedRect: cell, xRadius: radius, yRadius: radius).fill()
      }
      if i == selected, let edge = palette.highlightedBorderColor, palette.borderLineWidth > 0 {
        let inset = palette.borderLineWidth / 2
        let radius = max(0, palette.hilitedCornerRadius - inset)
        let outline = NSBezierPath(roundedRect: cell.insetBy(dx: inset, dy: inset), xRadius: radius, yRadius: radius)
        outline.lineWidth = palette.borderLineWidth
        edge.setStroke()
        outline.stroke()
      }
      if i == selected && palette.selectionMark.alphaComponent > 0 {
        palette.selectionMark.setFill()
        NSBezierPath(roundedRect: NSRect(x: cell.minX + 3, y: cell.midY - 9, width: 3, height: 18),
                     xRadius: 1.5, yRadius: 1.5).fill()
      }
      let line = labels[i]
      let height = ceil(line.size().height)
      line.draw(in: NSRect(x: cell.minX + 12, y: floor(cell.midY - height / 2),
                           width: cell.width - 20, height: height))
    }
  }
}
