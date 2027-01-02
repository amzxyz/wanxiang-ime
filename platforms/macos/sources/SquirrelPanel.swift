//
//  SquirrelPanel.swift
//  Squirrel
//
//  Created by Leo Liu on 5/10/24.
//

import AppKit

final class SquirrelPanel: NSPanel {
  private let view: SquirrelView
  private let back: NSView
  private let top = PanelAccessory(frame: .zero)
  // A separate non-activating child keeps the gap and marked text outside
  // the input window's hit region, including when the strip is wider.
  private let stripContent = PanelAccessory(frame: .zero)
  private lazy var strip: NSPanel = {
    let window = NSPanel(contentRect: .zero, styleMask: [.borderless, .nonactivatingPanel],
                         backing: .buffered, defer: true)
    window.isOpaque = false
    window.backgroundColor = .clear
    window.hasShadow = false
    window.level = self.level
    window.contentView = self.stripContent
    return window
  }()
  private func hideStrip() {
    guard stripContent.window != nil else { return }
    if strip.parent === self { removeChildWindow(strip) }
    strip.orderOut(nil)
  }
  private let commands = PanelAccessory(frame: .zero)
  private let grid = ExpandedCandidates(frame: .zero)
  private let library = PanelAccessory(frame: .zero)
  var auxiliaryOffset: CGFloat = 0
  private var snapshot: DesktopPanel? { inputController?.desktopPanel }
  private var hasAccessory: Bool {
    guard let s = snapshot else { return false }
    return !s.tips.isEmpty || !s.auxiliary.isEmpty
  }
  var panelShortcuts: Bool { view.currentTheme.panelShortcuts }
  var inputController: SquirrelInputController?

  var position: NSRect
  private var screenRect: NSRect = .zero
  private var maxHeight: CGFloat = 0

  private var statusMessage: String = ""
  private var deferStatusWhileTyping = false
  private var statusTimer: Timer?

  private var preedit: String = ""
  private var selRange: NSRange = .empty
  private var caretPos: Int = 0
  private var candidates: [String] = .init()
  private var comments: [String] = .init()
  private var labels: [String] = .init()
  private var index: Int = 0
  private var cursorIndex: Int = 0
  private var reversed = false
  private var pressedIndex: Int?
  private var pressedRevision: UInt64?
  private var scrollDirection: CGVector = .zero
  private var scrollTime: Date = .distantPast
  private var page: Int = 0
  private var lastPage: Bool = true
  private var pagingUp: Bool?

  init(position: NSRect) {
    self.position = position
    self.view = SquirrelView(frame: position)
    self.back = Self.makeBackgroundView()
    super.init(contentRect: position, styleMask: .nonactivatingPanel, backing: .buffered, defer: true)
    self.level = .init(Int(CGShieldingWindowLevel()))
    self.hasShadow = true
    self.isOpaque = false
    self.backgroundColor = .clear
    back.wantsLayer = true
    back.layer?.mask = view.shape
    let contentView = PanelSurface()
    contentView.addSubview(back)
    contentView.addSubview(view)
    contentView.addSubview(view.textView)
    contentView.addSubview(top)
    grid.isHidden = true
    contentView.addSubview(grid)
    library.isHidden = true
    contentView.addSubview(library)
    contentView.addSubview(commands)
    self.contentView = contentView
  }

  var linear: Bool {
    view.currentTheme.linear
  }
  var vertical: Bool {
    snapshot?.expanded == true ? false : view.currentTheme.vertical
  }
  var inlinePreedit: Bool {
    view.currentTheme.inlinePreedit
  }
  var inlineAnchor: String { view.currentTheme.inlineAnchor }
  var preeditType: String { view.currentTheme.preeditType }
  var inlineCandidate: Bool {
    view.currentTheme.inlineCandidate
  }

  // The display order is independent of Rime's page-local indices.
  private func hitTestCandidate() -> (Int?, Int?, Bool?) {
    if !grid.isHidden {
      let point = grid.convert(convertPoint(fromScreen: NSEvent.mouseLocation), from: nil)
      return (grid.cells.firstIndex { $0.contains(point) }, nil, nil)
    }
    let (row, preedit, paging) = view.click(at: mousePosition())
    return (row.map { SquirrelView.candidateIndex($0, count: candidates.count, reversed: reversed) }, preedit, paging)
  }

  private func scroll(up: Bool) {
    let previous = up != reversed
    if snapshot?.expanded != true && view.currentTheme.scrollBehavior == "candidate" {
      inputController?.moveHighlight(previous: previous)
    } else {
      _ = inputController?.page(up: previous)
    }
  }

  // swiftlint:disable:next cyclomatic_complexity
  override func sendEvent(_ event: NSEvent) {
    if [.leftMouseDown, .leftMouseUp, .mouseMoved].contains(event.type),
       [top, commands, library].contains(where: { !$0.isHidden && $0.bounds.contains($0.convert(event.locationInWindow, from: nil)) }) {
      pressedIndex = nil
      pagingUp = nil
      super.sendEvent(event)
      return
    }
    switch event.type {
    case .leftMouseDown:
      let (index, _, pagingUp) = hitTestCandidate()
      if let pagingUp {
        self.pagingUp = pagingUp
      } else {
        self.pagingUp = nil
      }
      pressedIndex = index
      pressedRevision = snapshot?.revision
    case .leftMouseUp:
      defer { pressedIndex = nil; pressedRevision = nil }
      guard pressedRevision == snapshot?.revision else { return }
      let (index, preeditIndex, pagingUp) = hitTestCandidate()

      if let pagingUp, pagingUp == self.pagingUp {
        _ = inputController?.page(up: pagingUp)
      } else {
        self.pagingUp = nil
      }
      if preeditType == "composition", let preeditIndex, preeditIndex >= 0 && preeditIndex < preedit.utf16.count {
        if preeditIndex < caretPos {
          _ = inputController?.moveCaret(forward: true)
        } else if preeditIndex > caretPos {
          _ = inputController?.moveCaret(forward: false)
        }
      }
      if let index, index == pressedIndex && index >= 0 && index < candidates.count {
        _ = inputController?.selectCandidate(index)
      }
    case .mouseEntered:
      acceptsMouseMovedEvents = true
    case .mouseExited:
      acceptsMouseMovedEvents = false
      if cursorIndex != index {
        update(preedit: preedit, selRange: selRange, caretPos: caretPos, candidates: candidates, comments: comments, labels: labels, highlighted: index, page: page, lastPage: lastPage, update: false)
      }
      pagingUp = nil
    case .mouseMoved:
      guard view.currentTheme.hoverHighlight else { break }
      let (index, _, _) = hitTestCandidate()
      if let index, cursorIndex != index && candidates.indices.contains(index) {
        if view.currentTheme.hoverType == "hilite" {
          inputController?.highlightCandidate(index)
          break
        }
        update(preedit: preedit, selRange: selRange, caretPos: caretPos, candidates: candidates, comments: comments, labels: labels, highlighted: index, page: page, lastPage: lastPage, update: false)
      }
    case .scrollWheel:
      guard snapshot?.expanded == true || view.currentTheme.pagingOnScroll else { break }
      if snapshot?.expanded == true && !event.hasPreciseScrollingDeltas && event.scrollingDeltaY != 0 {
        scroll(up: event.scrollingDeltaY > 0)
        return
      }
      if event.phase == .began {
        scrollDirection = .zero
      } else if event.phase == .ended || (event.phase == .init(rawValue: 0) && event.momentumPhase != .init(rawValue: 0)) {
        if abs(scrollDirection.dx) > abs(scrollDirection.dy) && abs(scrollDirection.dx) > 10 {
          scroll(up: (scrollDirection.dx < 0) == vertical)
        } else if abs(scrollDirection.dx) < abs(scrollDirection.dy) && abs(scrollDirection.dy) > 10 {
          scroll(up: scrollDirection.dy > 0)
        }
        scrollDirection = .zero
      } else if event.phase == .init(rawValue: 0) && event.momentumPhase == .init(rawValue: 0) {
        if scrollTime.timeIntervalSinceNow < -1 {
          scrollDirection = .zero
        }
        scrollTime = .now
        if (scrollDirection.dy >= 0 && event.scrollingDeltaY > 0) || (scrollDirection.dy <= 0 && event.scrollingDeltaY < 0) {
          scrollDirection.dy += event.scrollingDeltaY
        } else {
          scrollDirection = .zero
        }
        if abs(scrollDirection.dy) > 10 {
          scroll(up: scrollDirection.dy > 0)
          scrollDirection = .zero
        }
      } else {
        scrollDirection.dx += event.scrollingDeltaX
        scrollDirection.dy += event.scrollingDeltaY
      }
    default:
      break
    }
    super.sendEvent(event)
  }

  func hide(discardStatus: Bool = true) {
    if discardStatus { statusMessage = "" }
    statusTimer?.invalidate()
    statusTimer = nil
    hideStrip()
    orderOut(nil)
    pressedIndex = nil
    reversed = false
    maxHeight = 0
  }

  // swiftlint:disable:next cyclomatic_complexity function_parameter_count
  func update(preedit: String, selRange: NSRange, caretPos: Int, candidates: [String], comments: [String], labels: [String], highlighted index: Int, page: Int, lastPage: Bool, update: Bool) {
    if update {
      self.preedit = preedit
      self.selRange = selRange
      self.caretPos = caretPos
      self.candidates = candidates
      self.comments = comments
      self.labels = labels
      self.index = index
      self.page = page
      self.lastPage = lastPage
    }
    cursorIndex = index

    if !candidates.isEmpty || !preedit.isEmpty || hasAccessory {
      if !deferStatusWhileTyping { statusMessage = "" }
      statusTimer?.invalidate()
      statusTimer = nil
    } else {
      if !statusMessage.isEmpty {
        show(status: statusMessage)
        statusMessage = ""
      } else if statusTimer == nil {
        hide()
      }
      return
    }

    currentScreen()
    renderCandidates()
    show(candidatesVisible: true)
  }

  private func renderCandidates() {
    let theme = view.currentTheme
    let height = vertical ? screenRect.width - theme.edgeInset.width * 2 : screenRect.height - theme.edgeInset.height * 2
    view.render(preedit: snapshot == nil ? preedit : "", selection: snapshot == nil ? selRange : .empty, candidates: candidates, comments: comments, labels: labels,
                highlighted: cursorIndex, reversed: reversed, page: page, lastPage: lastPage,
                size: NSSize(width: maxTextWidth(), height: height), inputController: inputController)
  }

  func updateStatus(long longMessage: String, short shortMessage: String, deferWhileTyping: Bool) {
    deferStatusWhileTyping = deferWhileTyping
    let theme = view.currentTheme
    switch theme.statusMessageType {
    case .mix:
      statusMessage = shortMessage.isEmpty ? longMessage : shortMessage
    case .long:
      statusMessage = longMessage
    case .short:
      if !shortMessage.isEmpty {
        statusMessage = shortMessage
      } else if let initial = longMessage.first {
        statusMessage = String(initial)
      } else {
        statusMessage = ""
      }
    }
  }

  func load(config: SquirrelConfig, forDarkMode isDark: Bool) {
    if isDark {
      view.darkTheme = SquirrelTheme()
      view.darkTheme.load(config: config, dark: true)
    } else {
      view.lightTheme = SquirrelTheme()
      view.lightTheme.load(config: config, dark: isDark)
    }
  }
}

private extension SquirrelPanel {
  func mousePosition() -> NSPoint {
    var point = NSEvent.mouseLocation
    point = self.convertPoint(fromScreen: point)
    return view.convert(point, from: nil)
  }

  func currentScreen() {
    if let screen = NSScreen.main {
      screenRect = screen.frame
    }
    for screen in NSScreen.screens where screen.frame.contains(position.origin) {
      screenRect = screen.frame
      break
    }
  }

  func maxTextWidth() -> CGFloat {
    let theme = view.currentTheme
    let font: NSFont = theme.font
    if vertical && !theme.verticalWrap { return 100_000 }
    let fontScale = font.pointSize / 12
    let textWidthRatio = min(1, 1 / (vertical ? 4 : 3) + fontScale / 12)
    let maxWidth = if vertical {
      screenRect.height * textWidthRatio - theme.edgeInset.height * 2
    } else {
      screenRect.width * textWidthRatio - theme.edgeInset.width * 2
    }
    return maxWidth
  }

  // swiftlint:disable:next cyclomatic_complexity
  func show(candidatesVisible: Bool = false) {
    currentScreen()
    let theme = view.currentTheme
    if theme.native || view.darkTheme.available {
      self.appearance = NSApp.effectiveAppearance
    } else {
      // user configured only a light theme, set window appearance to light.
      self.appearance = NSAppearance(named: .aqua)
    }

    view.textView.textContainerInset = theme.edgeInset

    var textWidth = maxTextWidth()
    // Measure natural text height before constraining the panel.
    view.textContainer.size = NSSize(width: textWidth, height: .greatestFiniteMagnitude)

    // Do not let NSTextView shrink the container to the current view width; it can loop or hide text.
    view.textContainer.widthTracksTextView = false
    view.textContainer.heightTracksTextView = false

    view.textLayoutManager.ensureLayout(for: view.textLayoutManager.documentRange)
    view.textView.bounds.origin = .zero

    var contentRect = view.contentRect

    // Compute the largest size possible for a giant panel
    var naturalPanelSize = NSSize.zero
    if vertical {
      naturalPanelSize.width = contentRect.height + theme.edgeInset.height * 2
      naturalPanelSize.height = contentRect.width + theme.edgeInset.width * 2 + view.pagingOffset
    } else {
      naturalPanelSize.width = contentRect.width + theme.edgeInset.width * 2 + view.pagingOffset
      naturalPanelSize.height = contentRect.height + theme.edgeInset.height * 2
    }

    let frameData = candidatesVisible ? snapshot : nil
    let toolsWidth = frameData.map { PanelAccessory.toolsWidth($0, theme: theme) } ?? 0
    let libraryOpen = frameData?.showsLibrary == true
    var groupHeight: CGFloat = 0
    if let data = frameData, libraryOpen {
      groupHeight = PanelAccessory.groupHeight(data, theme)
      let cell = PanelAccessory.emojiCell(theme)
      naturalPanelSize = NSSize(width: CGFloat(data.columns) * cell, height: 3 * cell + groupHeight)
    }

    let maxAllowedWidth = screenRect.width * 0.95
    let maxAllowedHeight = screenRect.height * 0.95

    let gridOpen = frameData?.expanded == true && !libraryOpen && !candidates.isEmpty
    if gridOpen, let data = frameData, let text = view.textContentStorage.attributedString {
      let lines = view.candidateRanges.map { text.attributedSubstring(from: $0) }
      naturalPanelSize = grid.prepare(lines, columns: data.columns, highlighted: data.focused ? -1 : cursorIndex,
                                      theme: theme, limit: maxAllowedWidth - toolsWidth)
    }

    let requiresFullScreen = (candidatesVisible && theme.fullscreen && naturalPanelSize.width > 0 && naturalPanelSize.height > 0)
      || naturalPanelSize.width > maxAllowedWidth || naturalPanelSize.height > maxAllowedHeight

    if requiresFullScreen && !libraryOpen && !gridOpen {
      // Expand line length before fullscreen scaling to avoid wasting screen space on narrow text.
      let area = contentRect.width * contentRect.height
      let screenRatio = maxAllowedWidth / maxAllowedHeight

      let optimalTextWidth: CGFloat
      if vertical {
        // Width = screen height in vertical mode
        optimalTextWidth = sqrt(area / screenRatio)
      } else {
        optimalTextWidth = sqrt(area * screenRatio)
      }

      // If there's extra room for text, tighten the layout
      if optimalTextWidth > textWidth {
        textWidth = optimalTextWidth
        view.textContainer.size = NSSize(width: textWidth, height: .greatestFiniteMagnitude)
        view.textLayoutManager.ensureLayout(for: view.textLayoutManager.documentRange)

        contentRect = view.contentRect

        if vertical {
          naturalPanelSize.width = contentRect.height + theme.edgeInset.height * 2
          naturalPanelSize.height = contentRect.width + theme.edgeInset.width * 2 + view.pagingOffset
        } else {
          naturalPanelSize.width = contentRect.width + theme.edgeInset.width * 2 + view.pagingOffset
          naturalPanelSize.height = contentRect.height + theme.edgeInset.height * 2
        }
      }
    }

    let stackControls = libraryOpen || (!linear && !vertical && frameData?.expanded != true && naturalPanelSize.height >= toolsWidth)
    let toolbarWidth: CGFloat = frameData != nil && !candidates.isEmpty ? (stackControls ? PanelAccessory.railWidth : toolsWidth) : 0
    let infoHeight = ceil(theme.auxiliaryFont.ascender - theme.auxiliaryFont.descender) + 4
    let editHeight = preedit.isEmpty ? 0 : ceil(theme.headerFont.ascender - theme.headerFont.descender)
    let headerHeight: CGFloat = frameData != nil && (!preedit.isEmpty || hasAccessory)
      ? (preedit.isEmpty ? max(26, infoHeight) : max(34, max(infoHeight, editHeight) + 10)) : 0
    let separate = headerHeight > 0 && preedit.isEmpty && hasAccessory && !vertical &&
                   !requiresFullScreen && !libraryOpen && frameData?.expanded != true
    let gap: CGFloat = separate && !candidates.isEmpty ? 2 : 0
    var listWidth: CGFloat = 0
    let inlineRow = headerHeight > 0 && hasAccessory && preedit.isEmpty &&
                    auxiliaryOffset > 0 && !vertical && !requiresFullScreen
    var naturalHeader: CGFloat = 0
    var attachedStart: CGFloat?
    let encoding = frameData == nil ? nil : PanelEncoding(text: preedit, theme: theme, selection: selRange, caret: caretPos)
    if let data = frameData {
      var mainWidth = vertical ? naturalPanelSize.height : naturalPanelSize.width
      var mainHeight = vertical ? naturalPanelSize.width : naturalPanelSize.height
      if candidates.isEmpty { mainWidth = 0; mainHeight = 0 }
      let maxWidth = vertical ? maxAllowedHeight : maxAllowedWidth
      naturalHeader = PanelAccessory.measuredWidth(data, theme: theme, encoding: encoding)
      if !candidates.isEmpty && !data.expanded && !libraryOpen {
        mainWidth = max(mainWidth, min(theme.minimumListWidth, maxWidth - toolbarWidth))
      }
      listWidth = mainWidth + toolbarWidth
      let indent = inlineRow && separate ? auxiliaryOffset + 8 : 0
      let headerWidth = naturalHeader + indent <= maxWidth ? naturalHeader + indent : min(maxWidth, naturalHeader)
      let width = max(mainWidth + toolbarWidth, headerHeight > 0 ? headerWidth : 0, 60)
      let height = max(mainHeight, candidates.isEmpty ? 0 : 36) + headerHeight + gap
      naturalPanelSize = vertical ? NSSize(width: height, height: width) : NSSize(width: width, height: height)
    }
    var panelRect = NSRect.zero

    if requiresFullScreen || naturalPanelSize.width > maxAllowedWidth || naturalPanelSize.height > maxAllowedHeight {
      let scaleX = maxAllowedWidth / naturalPanelSize.width
      let scaleY = maxAllowedHeight / naturalPanelSize.height
      let scale = min(scaleX, scaleY)

      panelRect.size = NSSize(width: naturalPanelSize.width * scale, height: naturalPanelSize.height * scale)

      panelRect.origin = NSPoint(
        x: screenRect.minX + (screenRect.width - panelRect.width) / 2,
        y: screenRect.minY + (screenRect.height - panelRect.height) / 2
      )

      maxHeight = 0
    } else {
      if theme.memorizeSize && (vertical && position.midY < screenRect.midY) ||
          (vertical && position.minX + max(contentRect.width, maxHeight) + theme.edgeInset.width * 2 > screenRect.maxX) {
        if contentRect.width >= maxHeight {
          maxHeight = contentRect.width
        } else {
          contentRect.size.width = maxHeight
          if vertical {
            naturalPanelSize.height = contentRect.width + theme.edgeInset.width * 2 + view.pagingOffset
          } else {
            naturalPanelSize.width = contentRect.width + theme.edgeInset.width * 2 + view.pagingOffset
          }
        }
      }

      panelRect.size = naturalPanelSize

      if vertical {
        // Anchor vertical panels on one side of the cursor to avoid jumping while typing.
        if position.midY >= screenRect.midY {
          panelRect.origin.y = position.minY - SquirrelTheme.offsetHeight - panelRect.height + view.pagingOffset
        } else {
          panelRect.origin.y = position.maxY + SquirrelTheme.offsetHeight
        }
        panelRect.origin.x = position.minX - panelRect.width - SquirrelTheme.offsetHeight
        if view.preeditRange.length > 0, let preeditTextRange = view.convert(range: view.preeditRange) {
          let preeditRect = view.contentRect(range: preeditTextRange)
          panelRect.origin.x += preeditRect.height + theme.edgeInset.width
        }
      } else {
        let inset = frameData != nil && preedit.isEmpty ? 0 : view.pagingOffset
        panelRect.origin = NSPoint(x: position.minX - inset, y: position.minY - SquirrelTheme.offsetHeight - panelRect.height)
      }

      if panelRect.maxX > screenRect.maxX { panelRect.origin.x = screenRect.maxX - panelRect.width }
      if panelRect.minX < screenRect.minX { panelRect.origin.x = screenRect.minX }
      // AppKit coordinates grow upwards. The application draws the marked
      // range, so only the shelf to its right may rise above its lower edge.
      if inlineRow && separate {
        let left = position.minX + auxiliaryOffset + 8 - panelRect.minX
        let tail = panelRect.width - naturalHeader
        // Keep the same list origin as a frame without a strip.
        let offset = candidates.isEmpty ? 0 : SquirrelTheme.offsetHeight
        let topEdge = position.minY - offset + headerHeight + gap
        if left >= 0, left <= tail, topEdge <= screenRect.maxY,
           topEdge - panelRect.height >= screenRect.minY {
          attachedStart = theme.auxiliaryAlignment == "end" && !candidates.isEmpty ? tail : left
          panelRect.origin.y = topEdge - panelRect.height
        }
      }
      if panelRect.minY < screenRect.minY {
        if vertical { panelRect.origin.y = screenRect.minY } else { panelRect.origin.y = position.maxY + SquirrelTheme.offsetHeight }
      }
      if panelRect.maxY > screenRect.maxY { panelRect.origin.y = screenRect.maxY - panelRect.height }
      if panelRect.minY < screenRect.minY { panelRect.origin.y = screenRect.minY }
    }

    let aboveCaret = !requiresFullScreen && panelRect.minY >= position.maxY
    let flip = candidatesVisible && frameData?.expanded != true && !linear && (vertical ? theme.verticalLeftToRight : theme.autoReverse && aboveCaret)
    if reversed != flip {
      reversed = flip
      pressedIndex = nil
      if candidatesVisible {
        renderCandidates()
        view.textContainer.size = NSSize(width: textWidth, height: .greatestFiniteMagnitude)
        view.textLayoutManager.ensureLayout(for: view.textLayoutManager.documentRange)
      }
    }
    var stripRect: NSRect?
    if separate, !candidates.isEmpty, panelRect.size == naturalPanelSize {
      let width = min(panelRect.width, naturalHeader)
      let tail = theme.auxiliaryAlignment == "end"
      let left = attachedStart ?? (tail ? panelRect.width - width : 0)
      // Without a safe inline position, keep the list nearest the editor.
      let belowList = attachedStart == nil && !aboveCaret
      let stripY = belowList ? panelRect.minY : panelRect.maxY - headerHeight
      stripRect = NSRect(x: panelRect.minX + left, y: stripY, width: width, height: headerHeight)
      if belowList { panelRect.origin.y += headerHeight + gap }
      panelRect.size.height -= headerHeight + gap
      if !tail || linear { panelRect.size.width = min(panelRect.width, max(60, listWidth)) }
      naturalPanelSize = panelRect.size
    } else if separate, candidates.isEmpty, panelRect.size == naturalPanelSize {
      // A standalone tip has no transparent leading window over the editor.
      panelRect.origin.x += attachedStart ?? 0
      panelRect.size.width = min(naturalHeader, screenRect.maxX - panelRect.minX)
      naturalPanelSize = panelRect.size
      attachedStart = 0
    }
    if stripRect == nil { hideStrip() }
    (contentView as? PanelSurface)?.apply(theme, joined: frameData != nil && !candidates.isEmpty)
    self.setFrame(panelRect, display: true)

    // Keep the window frame at the scaled physical size while drawing in natural coordinates through bounds.
    contentView!.frame = NSRect(origin: .zero, size: panelRect.size)
    contentView!.bounds = NSRect(origin: .zero, size: naturalPanelSize)

    if vertical {
      contentView!.boundsRotation = -90
      contentView!.setBoundsOrigin(NSPoint(x: 0, y: naturalPanelSize.width))
    } else {
      contentView!.boundsRotation = 0
      contentView!.setBoundsOrigin(.zero)
    }

    view.textView.boundsRotation = 0
    view.textView.setBoundsOrigin(.zero)

    // Subviews must read the post-rotation bounds; Cocoa adjusts the origin and swaps dimensions in vertical mode.
    var subviewFrame = contentView!.bounds
    top.isHidden = headerHeight == 0 || stripRect != nil
    commands.isHidden = toolbarWidth == 0
    library.isHidden = !libraryOpen
    grid.isHidden = !gridOpen
    view.isHidden = libraryOpen || gridOpen
    view.textView.isHidden = view.isHidden
    if let data = frameData {
      let headerBelow = reversed && !vertical && stripRect == nil
      if stripRect == nil {
        subviewFrame.size.height -= headerHeight
        if headerBelow { subviewFrame.origin.y += headerHeight }
      }
      subviewFrame.size.width -= toolbarWidth
      if headerHeight > 0 && stripRect == nil {
        let start = attachedStart ?? 0
        top.frame = NSRect(x: start, y: headerBelow ? 0 : subviewFrame.height, width: contentView!.bounds.width - start, height: headerHeight)
        top.header(data, theme: theme, encoding: encoding,
                   attached: attachedStart != nil, below: headerBelow, controller: inputController)
      }
      if toolbarWidth > 0 {
        commands.frame = NSRect(x: subviewFrame.width, y: subviewFrame.minY + groupHeight, width: toolbarWidth,
                                height: subviewFrame.height - groupHeight)
        commands.controls(data, theme: theme, stacked: stackControls, controller: inputController)
      }
      if libraryOpen {
        library.frame = NSRect(x: 0, y: 0, width: contentView!.bounds.width, height: subviewFrame.height)
        library.library(data, theme: theme, gridWidth: subviewFrame.width, controller: inputController)
      }
    }
    if gridOpen { grid.frame = subviewFrame }
    view.frame = subviewFrame

    var textFrame = subviewFrame
    textFrame.size.width -= view.pagingOffset
    textFrame.origin.x += view.pagingOffset
    textFrame.size.width = max(0, textFrame.width)
    view.textView.frame = textFrame

    if theme.translucency && !libraryOpen && !gridOpen {
      var backFrame = subviewFrame
      backFrame.size.width += view.pagingOffset
      back.frame = backFrame
      back.appearance = NSApp.effectiveAppearance
      back.isHidden = false
    } else {
      back.isHidden = true
    }

    alphaValue = theme.alpha
    invalidateShadow()
    orderFront(nil)
    if let rect = stripRect, let data = frameData {
      strip.appearance = appearance
      strip.alphaValue = alphaValue
      strip.setFrame(rect, display: true)
      stripContent.header(data, theme: theme, attached: true, controller: inputController)
      if strip.parent !== self { addChildWindow(strip, ordered: .above) }
      strip.orderFront(nil)
    }
  }

  func show(status message: String) {
    let theme = view.currentTheme
    let anchor = position
    if theme.statusAtPointer { position = NSRect(origin: NSEvent.mouseLocation, size: .zero) }
    defer { position = anchor }
    let text = NSMutableAttributedString(string: message, attributes: theme.attrs)
    text.addAttribute(.paragraphStyle, value: theme.paragraphStyle, range: NSRange(location: 0, length: text.length))
    view.textContentStorage.attributedString = text
    view.textView.setLayoutOrientation(vertical ? .vertical : .horizontal)
    view.drawView(candidateRanges: [NSRange(location: 0, length: text.length)], hilightedIndex: -1,
                  preeditRange: .empty, highlightedPreeditRange: .empty, canPageUp: false, canPageDown: false)
    show()

    statusTimer?.invalidate()
    statusTimer = Timer.scheduledTimer(withTimeInterval: theme.statusDuration, repeats: false) { _ in
      self.hide()
    }
  }

  static func makeBackgroundView() -> NSView {
    if #available(macOS 26.0, *) {
      let glassView = NSGlassEffectView()
      glassView.style = .regular
      return glassView
    } else {
      let visualEffectView = NSVisualEffectView()
      visualEffectView.blendingMode = .behindWindow
      visualEffectView.material = .hudWindow
      visualEffectView.state = .active
      return visualEffectView
    }
  }
}
