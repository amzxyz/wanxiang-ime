// SPDX-License-Identifier: GPL-3.0-or-later
import AppKit
import CoreText

// Own Swift values only. The C snapshot never escapes a single update.
struct DesktopPanel {
  enum Action { case select, highlight, auxiliary, previous, next, emoji, emojiGroup, expand, collapse, reset }
  struct Item {
    let index: Int, text: String, label: String, comment: String
  }

  let revision: UInt64
  let items: [Item], auxiliary: [Item], tips: [String]
  let focused: Bool, expanded: Bool, emoji: Bool, canExpand: Bool, hasNext: Bool
  let columns: Int, first: Int, highlighted: Int
  let emojiGroups: [String]
  let emojiGroup: Int
  var showsLibrary: Bool { emoji && !emojiGroups.isEmpty }

  var previewRange: Range<Int> {
    guard expanded, !items.isEmpty else { return items.indices }
    let row = min(items.count - 1, max(0, highlighted - first)) / columns
    let start = row * columns
    return start..<min(start + columns, items.count)
  }

  static func configure(_ session: RimeSessionId, shortcuts: Bool) {
    #if WANXIANG_PANEL
    let api = rime_get_api_stdbool()!
    if session != 0 && WXHasDesktopPanel(api) {
      _ = api.pointee.configure_panel(session, RIME_PANEL_ENABLED | (shortcuts ? RIME_PANEL_SHORTCUTS : 0))
    }
    #endif
  }

  static func read(_ session: RimeSessionId) -> Self? {
    #if WANXIANG_PANEL
    let api = rime_get_api_stdbool()!
    guard session != 0, WXHasDesktopPanel(api), let ptr = api.pointee.get_panel_snapshot(session) else { return nil }
    defer { api.pointee.free_panel_snapshot(ptr) }
    let s = ptr.pointee
    func copy(_ i: RimePanelItem) -> Item {
      Item(index: i.index, text: String(cString: i.text), label: String(cString: i.label),
           comment: String(cString: i.comment))
    }
    return Self(revision: s.revision, items: (0..<s.num_candidates).map { copy(s.candidates[$0]) },
                auxiliary: (0..<s.num_aux).map { copy(s.aux[$0]) },
                tips: (0..<s.num_tips).map { String(cString: s.tips[$0].text) },
                focused: s.auxiliary_focus != 0, expanded: s.expanded != 0,
                emoji: s.emoji_open != 0, canExpand: s.can_expand != 0, hasNext: s.has_next != 0,
                columns: max(1, s.columns), first: s.page_start, highlighted: s.highlighted,
                emojiGroups: (0..<s.num_emoji_groups).compactMap { i in
                  guard let name = s.emoji_groups[i] else { return nil }
                  return String(cString: name)
                }, emojiGroup: s.emoji_group)
    #else
    return nil
    #endif
  }

  func send(_ session: RimeSessionId, _ action: Action, _ index: Int = 0) -> Bool {
    #if WANXIANG_PANEL
    guard session != 0, index >= 0 else { return false }
    let key: RimePanelAction
    switch action {
    case .select: key = RIME_PANEL_SELECT_MAIN
    case .highlight: key = RIME_PANEL_HIGHLIGHT
    case .auxiliary: key = RIME_PANEL_SELECT_AUX
    case .previous: key = RIME_PANEL_PREVIOUS
    case .next: key = RIME_PANEL_NEXT
    case .emoji: key = RIME_PANEL_EMOJI
    case .emojiGroup: key = RIME_PANEL_EMOJI_GROUP
    case .expand: key = RIME_PANEL_EXPAND
    case .collapse: key = RIME_PANEL_COLLAPSE
    case .reset: key = RIME_PANEL_RESET
    }
    return rime_get_api_stdbool().pointee.panel_action(session, revision, key, index)
    #else
    return false
    #endif
  }
}

// Keep the candidate list, header and controls inside a single outer outline.
final class PanelSurface: NSView {
  func apply(_ theme: SquirrelTheme, joined: Bool) {
    wantsLayer = true
    layer?.cornerRadius = joined ? max(0, theme.cornerRadius) : 0
    layer?.masksToBounds = joined
    layer?.backgroundColor = joined && theme.backgroundColor.alphaComponent == 1 ? theme.backgroundColor.cgColor : nil
    layer?.borderColor = theme.borderColor?.cgColor
    layer?.borderWidth = joined && theme.borderColor != nil ? theme.borderLineWidth : 0
  }
}

// The panel measures, draws and positions the caret from one unwrapped line.
// An NSTextField cell can wrap the last syllable even at the string's measured width.
final class PanelEncoding: NSView {
  private let line: CTLine
  private let leftInset: CGFloat
  private let insertion: CGFloat
  private let caretColor: NSColor
  private let ascent: CGFloat, descent: CGFloat
  let naturalWidth: CGFloat

  init?(text: String, theme: SquirrelTheme, selection: NSRange, caret: Int) {
    guard !text.isEmpty else { return nil }
    let encoding = NSMutableAttributedString(string: text, attributes: theme.headerAttrs)
    if selection.location != NSNotFound, selection.length > 0, selection.length < encoding.length,
       NSMaxRange(selection) <= encoding.length {
      encoding.addAttribute(.underlineStyle, value: NSUnderlineStyle.single.rawValue, range: selection)
    }
    let run = CTLineCreateWithAttributedString(encoding as CFAttributedString)
    var above: CGFloat = 0, below: CGFloat = 0
    let advance = CGFloat(CTLineGetTypographicBounds(run, &above, &below, nil))
    let ink = CTLineGetBoundsWithOptions(run, .useGlyphPathBounds)
    let inset = ink.isNull ? 0 : max(0, -ink.minX)
    line = run
    leftInset = inset
    insertion = inset + CTLineGetOffsetForStringIndex(run, min(max(caret, 0), encoding.length), nil)
    naturalWidth = ceil(inset + (ink.isNull ? advance : max(advance, ink.maxX))) + 1  // End caret.
    ascent = above
    descent = below
    caretColor = theme.capsule.arrow
    super.init(frame: .zero)
    toolTip = text
    setAccessibilityElement(true)
    setAccessibilityRole(.staticText)
    setAccessibilityLabel("编辑文本")
    setAccessibilityValue(text)
  }

  required init?(coder: NSCoder) { return nil }

  private var scrollX: CGFloat {
    min(max(0, naturalWidth - bounds.width), max(0, insertion - bounds.midX))
  }
  var caretX: CGFloat { insertion - scrollX }

  override func draw(_ dirtyRect: NSRect) {
    guard let context = NSGraphicsContext.current?.cgContext else { return }
    context.saveGState()
    defer { context.restoreGState() }
    context.clip(to: bounds)
    context.textMatrix = .identity
    context.textPosition = CGPoint(x: leftInset - scrollX, y: bounds.midY + (descent - ascent) / 2)
    CTLineDraw(line, context)
    context.setFillColor(caretColor.cgColor)
    context.fill(CGRect(x: caretX, y: 0, width: 1, height: bounds.height))
  }
}

// The accessory and the editor are deliberately separate AppKit views.
// Buttons own their hit regions, accessibility names and captured revision.
final class PanelAccessory: NSView {
  private final class ActionButton: NSButton {
    var glyph: DesktopPanel.Action?
    var ink = NSColor.labelColor
    var selectedFill: NSColor?

    // Same geometry as Windows PanelControlGlyph. Only the icon is scaled.
    override func draw(_ dirtyRect: NSRect) {
      guard let glyph else { super.draw(dirtyRect); return }
      let side = min(bounds.width, bounds.height)
      let unit = min(side / 24, 1.2) * 0.9
      func point(_ x: CGFloat, _ y: CGFloat) -> NSPoint {
        NSPoint(x: bounds.midX + x * unit, y: bounds.midY + (isFlipped ? y : -y) * unit)
      }
      func circle(_ center: NSPoint, _ radius: CGFloat) -> NSBezierPath {
        NSBezierPath(ovalIn: NSRect(x: center.x - radius, y: center.y - radius,
                                   width: radius * 2, height: radius * 2))
      }
      if let fill = selectedFill {
        fill.setFill()
        circle(point(0, 0), side * 0.49).fill()
      }
      ink.withAlphaComponent(isEnabled ? (cell?.isHighlighted == true ? 0.65 : 1) : 0.39).set()
      let path = NSBezierPath()
      path.lineWidth = 1.65 * unit
      if glyph == .emoji {
        path.append(circle(point(0, 0), 8 * unit))
        circle(point(-2.7, -2), unit).fill()
        circle(point(2.7, -2), unit).fill()
        path.move(to: point(-3.5, 1.5))
        path.line(to: point(-2, 3))
        path.line(to: point(0, 3.6))
        path.line(to: point(2, 3))
        path.line(to: point(3.5, 1.5))
      } else {
        let vertical = glyph == .expand || glyph == .collapse
        let tip: CGFloat = glyph == .previous || glyph == .collapse ? -2.5 : 2.5
        path.move(to: vertical ? point(-5, -tip) : point(-tip, -5))
        path.line(to: vertical ? point(0, tip) : point(tip, 0))
        path.line(to: vertical ? point(5, -tip) : point(-tip, 5))
      }
      path.stroke()
    }
    var run: (() -> Void)?
    @objc func invoke() { run?() }
  }
  private var editorRect = NSRect.zero
  private var caretOffset: CGFloat = 0
  private weak var editorController: SquirrelInputController?
  override func hitTest(_ point: NSPoint) -> NSView? {
    if !isHidden && editorRect.contains(convert(point, from: superview)) { return self }
    return super.hitTest(point)
  }
  override func mouseUp(with event: NSEvent) {
    let pt = convert(event.locationInWindow, from: nil)
    guard editorRect.contains(pt), abs(pt.x - caretOffset) > 1 else { return }
    _ = editorController?.moveCaret(forward: pt.x < caretOffset)
  }
  private var start: CGFloat = 0
  private var divider: CGFloat?
  private var base = NSColor.windowBackgroundColor
  private var accent = NSColor.controlAccentColor
  private var gradient: NSGradient?
  private var hasInfo = false
  private var drawsHeader = false
  private var attached = false
  private var hasList = false
  private var capsuleEnd: CGFloat = 0
  private var toolbarStacked = false
  private var focusPill: NSRect?
  private var focusFill = NSColor.selectedTextBackgroundColor
  private var focusMark = NSColor.controlAccentColor
  private var headerBelow = false
  private var separatorInk = NSColor.separatorColor
  static let railWidth: CGFloat = 40
  private static func controlSpecs(_ panel: DesktopPanel, theme: SquirrelTheme) -> [(String, DesktopPanel.Action, Bool)] {
    var specs: [(String, DesktopPanel.Action, Bool)] = []
    if theme.showPaging {
      specs.append(("上一页", .previous, panel.first > 0 || panel.emojiGroup > 0))
      specs.append(("下一页", .next, panel.hasNext))
    }
    if theme.showEmojiButton || panel.emoji {
      specs.append((panel.emoji ? "退出表情库" : "表情库", .emoji, true))
    }
    specs.append((panel.expanded ? "收起" : "展开", panel.expanded ? .collapse : .expand,
                  panel.canExpand || panel.expanded))
    return specs
  }

  static func toolsWidth(_ panel: DesktopPanel, theme: SquirrelTheme) -> CGFloat {
    CGFloat(controlSpecs(panel, theme: theme).count) * 26
  }

  private var callbacks: [() -> Void] = []
  private var overflow = NSMenu()

  override var isFlipped: Bool { true }

  private func clear() {
    subviews.forEach { $0.removeFromSuperview() }
    callbacks.removeAll()
    overflow = NSMenu()
    focusPill = nil
    divider = nil
    attached = false
    hasList = false
    editorRect = .zero
    editorController = nil
    needsDisplay = true
  }

  private func button(_ name: String, frame: NSRect, enabled: Bool = true,
                      action: @escaping () -> Void) -> ActionButton {
    let b = ActionButton(frame: frame)
    b.title = ""
    b.target = b
    b.action = #selector(ActionButton.invoke)
    b.run = action
    b.isBordered = false
    b.isEnabled = enabled
    b.setAccessibilityLabel(name)
    b.toolTip = name
    addSubview(b)
    return b
  }

  func controls(_ panel: DesktopPanel, theme: SquirrelTheme, stacked: Bool, controller: SquirrelInputController?) {
    clear()
    drawsHeader = false
    toolbarStacked = stacked
    separatorInk = (theme.attrs[.foregroundColor] as? NSColor ?? .labelColor).withAlphaComponent(0.13)
    base = theme.backgroundColor.withAlphaComponent(1)
    let specs = Self.controlSpecs(panel, theme: theme)
    let count = CGFloat(specs.count)
    let pitch = stacked ? min(36, floor(bounds.height / count)) : bounds.width / count
    for (i, spec) in specs.enumerated() {
      let offset = CGFloat(i) * pitch
      let frame = stacked
        ? NSRect(x: 4, y: (bounds.height - count * pitch) / 2 + offset, width: bounds.width - 4, height: pitch)
        : NSRect(x: offset, y: panel.expanded ? 0 : max(0, (bounds.height - 36) / 2),
                 width: pitch, height: min(bounds.height, 36))
      let b = button(spec.0, frame: frame, enabled: spec.2) { [weak controller] in
        controller?.performPanel(panel, spec.1)
      }
      b.glyph = spec.1
      if spec.1 == .emoji && panel.emoji, let fill = theme.highlightedBackColor, fill.alphaComponent > 0 {
        b.selectedFill = fill
      }
      let attrs = b.selectedFill == nil ? theme.attrs : theme.highlightedAttrs
      b.ink = attrs[.foregroundColor] as? NSColor ?? .labelColor
    }
  }

  // This view replaces the main text rows while the library is open. A fixed
  // three-row grid keeps the category buttons stationary across short pages.
  static func emojiCell(_ theme: SquirrelTheme) -> CGFloat {
    max(36, ceil(theme.font.ascender - theme.font.descender) + 10)
  }

  static func groupHeight(_ panel: DesktopPanel, _ theme: SquirrelTheme) -> CGFloat {
    guard panel.showsLibrary else { return 0 }
    let rows = (panel.emojiGroups.count + 6) / 7
    return CGFloat(rows) * max(28, ceil(theme.auxiliaryFont.ascender - theme.auxiliaryFont.descender) + 8)
  }

  func library(_ panel: DesktopPanel, theme: SquirrelTheme, gridWidth: CGFloat,
               controller: SquirrelInputController?) {
    clear()
    drawsHeader = false
    base = theme.backgroundColor.withAlphaComponent(1)
    let footer = Self.groupHeight(panel, theme)
    let gridHeight = bounds.height - footer
    let cellWidth = gridWidth / CGFloat(panel.columns)
    let cellHeight = gridHeight / 3
    func add(_ text: String, rect: NSRect, selected: Bool, group: Bool, action: @escaping () -> Void) {
      let b = button(text, frame: rect.insetBy(dx: 2, dy: 2), action: action)
      b.title = text
      b.font = group ? theme.auxiliaryFont : theme.font
      b.contentTintColor = (selected ? theme.highlightedAttrs : theme.attrs)[.foregroundColor] as? NSColor
      b.wantsLayer = true
      b.layer?.cornerRadius = group ? b.bounds.height / 2 : 7
      b.layer?.masksToBounds = true
      if selected {
        b.layer?.backgroundColor = (theme.highlightedBackColor ?? NSColor.selectedTextBackgroundColor).cgColor
      }
    }
    for (i, item) in panel.items.enumerated() {
      let rect = NSRect(x: CGFloat(i % panel.columns) * cellWidth, y: CGFloat(i / panel.columns) * cellHeight,
                        width: cellWidth, height: cellHeight)
      add(item.text, rect: rect, selected: item.index == panel.highlighted, group: false) { [weak controller] in
        controller?.performPanel(panel, .select, item.index)
      }
    }
    let rows = (panel.emojiGroups.count + 6) / 7
    let slots = (panel.emojiGroups.count + rows - 1) / rows
    let width = bounds.width / CGFloat(slots), height = footer / CGFloat(rows)
    for (i, name) in panel.emojiGroups.enumerated() {
      let rect = NSRect(x: CGFloat(i % slots) * width, y: gridHeight + CGFloat(i / slots) * height,
                        width: width, height: height)
      add(name, rect: rect, selected: i == panel.emojiGroup, group: true) { [weak controller] in
        controller?.performPanel(panel, .emojiGroup, i)
      }
    }
  }

  static func measuredWidth(_ panel: DesktopPanel, theme: SquirrelTheme, encoding: PanelEncoding? = nil) -> CGFloat {
    let tips = (panel.tips.joined(separator: "  ") as NSString).size(withAttributes: theme.auxiliaryAttrs).width
    let words = panel.auxiliary.reduce(CGFloat(0)) { $0 + width($1, theme) }
    let editor = encoding.map { $0.naturalWidth + 16 } ?? 0
    if words == 0 && tips == 0 { return editor }
    return ceil(editor + tips + words + 34 + (words > 0 && tips > 0 ? 16 : 0) + (encoding == nil ? 0 : 5))
  }

  private static func title(_ item: DesktopPanel.Item, _ theme: SquirrelTheme, focused: Bool) -> NSAttributedString {
    var attrs = theme.auxiliaryLabelAttrs
    if !focused { attrs[.foregroundColor] = NSColor.clear }
    let result = NSMutableAttributedString(string: item.label, attributes: attrs)
    result.append(NSAttributedString(string: " " + item.text, attributes: theme.auxiliaryAttrs))
    if !item.comment.isEmpty {
      result.append(NSAttributedString(string: " " + item.comment, attributes: theme.auxiliaryCommentAttrs))
    }
    return result
  }

  private static func width(_ item: DesktopPanel.Item, _ theme: SquirrelTheme) -> CGFloat {
    ceil(title(item, theme, focused: true).size().width + 12)
  }

  @objc private func chooseExtra(_ sender: NSMenuItem) {
    if callbacks.indices.contains(sender.tag) { callbacks[sender.tag]() }
  }

  func header(_ panel: DesktopPanel, theme: SquirrelTheme, encoding: PanelEncoding? = nil,
              attached: Bool, below: Bool = false, controller: SquirrelInputController?) {
    clear()
    self.attached = attached
    headerBelow = below
    separatorInk = (theme.attrs[.foregroundColor] as? NSColor ?? .labelColor).withAlphaComponent(0.13)
    hasList = !panel.items.isEmpty
    drawsHeader = true
    base = theme.backgroundColor.withAlphaComponent(1)
    gradient = theme.capsule.gradient
    accent = theme.capsule.arrow
    hasInfo = !panel.tips.isEmpty || !panel.auxiliary.isEmpty
    let h = bounds.height
    let natural = hasInfo ? Self.measuredWidth(panel, theme: theme) : 0
    var afterEdit: CGFloat = 0
    if let encoding {
      let reserve = hasInfo ? min(60, natural + 5) : 0
      let editWidth = min(encoding.naturalWidth, max(0, bounds.width - 16 - reserve))
      let fontHeight = min(h, ceil(theme.headerFont.ascender - theme.headerFont.descender) + 2)
      encoding.frame = NSRect(x: 8, y: (h - fontHeight) / 2, width: editWidth, height: fontHeight)
      addSubview(encoding)
      afterEdit = encoding.frame.maxX + 8
      if controller != nil && NSApp.squirrelAppDelegate.panel?.preeditType == "composition" {
        editorRect = encoding.frame
        editorController = controller
        caretOffset = editorRect.minX + encoding.caretX
      }
    }
    guard hasInfo else { return }
    let edge = bounds.width - (attached ? 0 : 5)
    start = !attached && hasList && theme.auxiliaryAlignment == "end" ? max(afterEdit, edge - natural) : afterEdit
    capsuleEnd = min(edge, start + natural)
    var x = start + 22
    if !panel.tips.isEmpty {
      let tips = NSAttributedString(string: panel.tips.joined(separator: "  "), attributes: theme.auxiliaryAttrs)
      let width = min(ceil(tips.size().width), max(0, capsuleEnd - x - (panel.auxiliary.isEmpty ? 8 : 50)))
      let label = NSTextField(labelWithAttributedString: tips)
      let lineHeight = min(h, ceil(tips.size().height) + 2)
      label.frame = NSRect(x: x, y: (h - lineHeight) / 2, width: width, height: lineHeight)
      label.lineBreakMode = .byTruncatingTail
      label.toolTip = tips.string
      addSubview(label)
      x += width
      if !panel.auxiliary.isEmpty { divider = x + 8; x += 16 }
    }
    for (i, item) in panel.auxiliary.enumerated() {
      let width = Self.width(item, theme)
      let action = { [weak controller] in controller?.performPanel(panel, .auxiliary, item.index); return () }
      if x + width > capsuleEnd - (i + 1 < panel.auxiliary.count ? 28 : 2) || !callbacks.isEmpty {
        let entry = NSMenuItem(title: item.text, action: #selector(chooseExtra(_:)), keyEquivalent: "")
        entry.target = self
        entry.tag = callbacks.count
        callbacks.append(action)
        overflow.addItem(entry)
        continue
      }
      let b = button(item.text, frame: NSRect(x: x, y: 0, width: width, height: h), action: action)
      let title = Self.title(item, theme, focused: panel.focused)
      if panel.focused && i == 0 {
        let selected = NSMutableAttributedString(attributedString: title)
        selected.addAttribute(.foregroundColor, value: theme.highlightedAttrs[.foregroundColor] ?? NSColor.labelColor,
                              range: NSRange(location: 0, length: selected.length))
        b.attributedTitle = selected
        focusPill = b.frame.insetBy(dx: 1, dy: attached ? 2 : 6)
        focusFill = theme.highlightedBackColor ?? .selectedTextBackgroundColor
        focusMark = theme.selectionAccent
      } else {
        b.attributedTitle = title
      }
      x += width
    }
    if !callbacks.isEmpty {
      let b = button("更多辅助候选", frame: NSRect(x: capsuleEnd - 28, y: 0, width: 28, height: h)) { [weak self] in
        guard let self else { return }
        self.overflow.popUp(positioning: nil, at: NSPoint(x: self.bounds.maxX, y: self.bounds.maxY), in: self)
      }
      b.title = "…"
    }
  }

  override func draw(_ dirtyRect: NSRect) {
    base.setFill()
    if !attached { bounds.fill() }
    let pixel = 1 / max(1, window?.backingScaleFactor ?? 1)
    separatorInk.setFill()
    if !drawsHeader {
      if toolbarStacked { NSRect(x: 0, y: 9, width: pixel, height: max(0, bounds.height - 18)).fill() }
      return
    }
    if !attached && hasList {
      NSRect(x: 10, y: headerBelow ? 0 : bounds.height - pixel, width: max(0, bounds.width - 20), height: pixel).fill()
    }
    guard hasInfo, start < capsuleEnd else { return }
    let inset: CGFloat = attached ? 0 : 5
    let region = NSRect(x: start, y: inset, width: capsuleEnd - start, height: bounds.height - 2 * inset)
    let path = NSBezierPath(roundedRect: region, xRadius: region.height / 2, yRadius: region.height / 2)
    NSGraphicsContext.saveGraphicsState()
    path.addClip()
    base.setFill()
    bounds.fill()
    gradient?.draw(from: NSPoint(x: start, y: 0), to: NSPoint(x: region.maxX, y: 0), options: .drawsAfterEndingLocation)
    if let pill = focusPill {
      focusFill.setFill()
      NSBezierPath(roundedRect: pill, xRadius: 5, yRadius: 5).fill()
      focusMark.setFill()
      NSBezierPath(roundedRect: NSRect(x: pill.minX + 2, y: pill.minY + 4, width: 2,
                                      height: max(0, pill.height - 8)), xRadius: 1, yRadius: 1).fill()
    }
    accent.setStroke()
    let arrow = NSBezierPath()
    arrow.move(to: NSPoint(x: start + 9, y: bounds.midY - 4.5))
    arrow.line(to: NSPoint(x: start + 14, y: bounds.midY))
    arrow.line(to: NSPoint(x: start + 9, y: bounds.midY + 4.5))
    arrow.lineWidth = 1.7
    arrow.stroke()
    if let divider {
      NSColor.separatorColor.setFill()
      NSRect(x: divider, y: 6, width: 1, height: bounds.height - 12).fill()
    }
    NSGraphicsContext.restoreGraphicsState()
  }
}
