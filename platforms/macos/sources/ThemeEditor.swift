/* SPDX-License-Identifier: GPL-3.0-or-later */
import AppKit
import SwiftUI

enum ThemeColor: String, CaseIterable, Identifiable {
  case background = "back_color"
  case candidate = "candidate_text_color"
  case selectedBackground = "hilited_candidate_back_color"
  case selectedCandidate = "hilited_candidate_text_color"
  case label = "label_color"
  case selectedLabel = "hilited_candidate_label_color"
  case comment = "comment_text_color"
  case selectedComment = "hilited_comment_text_color"
  case preedit = "text_color"
  case selectedPreedit = "hilited_text_color"
  case preeditBackground = "preedit_back_color"
  case selectedPreeditBackground = "hilited_back_color"
  case candidateBackground = "candidate_back_color"
  case border = "border_color"
  case mark = "hilited_mark_color"
  case accent = "accent_text_color"
  case warning = "warning_text_color"
  case capsuleBack = "auxiliary_back_color"
  case capsuleText = "auxiliary_text_color"
  case capsuleMark = "auxiliary_mark_color"

  func color(in theme: SquirrelTheme) -> NSColor {
    switch self {
    case .capsuleBack: return theme.capsule.tint
    case .capsuleText: return theme.capsule.ink
    case .capsuleMark: return theme.capsule.arrow
    case .background: return theme.backgroundColor
    case .candidate: return theme.attrs[.foregroundColor] as? NSColor ?? .labelColor
    case .selectedBackground: return theme.highlightedBackColor ?? .clear
    case .selectedCandidate: return theme.highlightedAttrs[.foregroundColor] as? NSColor ?? .labelColor
    case .label: return theme.labelAttrs[.foregroundColor] as? NSColor ?? .secondaryLabelColor
    case .selectedLabel: return theme.labelHighlightedAttrs[.foregroundColor] as? NSColor ?? .secondaryLabelColor
    case .comment: return theme.commentAttrs[.foregroundColor] as? NSColor ?? .secondaryLabelColor
    case .selectedComment: return theme.commentHighlightedAttrs[.foregroundColor] as? NSColor ?? .secondaryLabelColor
    case .preedit: return theme.preeditAttrs[.foregroundColor] as? NSColor ?? .labelColor
    case .selectedPreedit: return theme.preeditHighlightedAttrs[.foregroundColor] as? NSColor ?? .labelColor
    case .preeditBackground: return theme.preeditBackgroundColor ?? .clear
    case .selectedPreeditBackground: return theme.highlightedPreeditColor ?? .clear
    case .candidateBackground: return theme.candidateBackColor ?? .clear
    case .border: return theme.borderColor ?? .clear
    case .mark: return theme.selectionMark
    case .accent: return theme.accentCommentTextColor ?? .controlAccentColor
    case .warning: return theme.warningCommentTextColor ?? .systemOrange
    }
  }

  // The preview composites translucent colors and derives missing ones from the theme.
  // Export the original overrides so the pasted palette can still adapt to a new background.
  func exportedColor(in theme: SquirrelTheme) -> NSColor {
    switch self {
    case .capsuleBack: return theme.capsuleBack ?? .clear
    case .capsuleText: return theme.capsuleText ?? .clear
    case .capsuleMark: return theme.capsuleMark ?? .clear
    default: return color(in: theme)
    }
  }

  static func encode(_ color: NSColor, in space: NSColorSpace) -> RimePreferences.AppearanceValue? {
    guard let color = color.usingColorSpace(space) else { return nil }
    let channels = [color.alphaComponent, color.blueComponent, color.greenComponent, color.redComponent]
      .map { Int((min(1, max(0, $0)) * 255).rounded()) }
    return .text(String(format: "0x%02x%02x%02x%02x", channels[0], channels[1], channels[2], channels[3]))
  }

  var id: String { rawValue }
  var name: String {
    switch self {
    case .capsuleBack: return "渐变胶囊底色"
    case .capsuleText: return "渐变胶囊文字"
    case .capsuleMark: return "渐变胶囊箭头"
    case .background: return "窗口背景"
    case .candidate: return "候选文字"
    case .selectedBackground: return "高亮背景"
    case .selectedCandidate: return "高亮文字"
    case .label: return "候选序号"
    case .selectedLabel: return "高亮序号"
    case .comment: return "注释文字"
    case .selectedComment: return "高亮注释"
    case .preedit: return "预编辑文字"
    case .selectedPreedit: return "选中预编辑文字"
    case .preeditBackground: return "预编辑背景"
    case .selectedPreeditBackground: return "选中预编辑背景"
    case .candidateBackground: return "候选背景"
    case .border: return "边框"
    case .mark: return "高亮标记"
    case .accent: return "强调注释"
    case .warning: return "警示注释"
    }
  }
}

struct CandidateThemeDraft: Identifiable {
  static let prefix = "wanxiang_theme_"

  let id: String
  let source: String
  let dark: Bool
  let originalName: String
  var name: String
  var colors: [String: RimePreferences.AppearanceValue] = [:]

  mutating func pasteColors(_ code: String, space: NSColorSpace) -> Bool {
    struct Palette: Decodable {
      var name: String
      var colors: [String: String]
    }
    guard !code.utf8.contains(0), code.utf8.count <= 256 * 1024,
          let raw = WXThemeColors(code) else { return false }
    defer { free(raw) }
    guard let value = try? JSONDecoder().decode(Palette.self, from: Data(bytes: raw, count: strlen(raw))) else {
      return false
    }
    let reader = SquirrelConfig()
    var imported: [String: RimePreferences.AppearanceValue] = [:]
    for field in ThemeColor.allCases {
      guard let hex = value.colors[field.rawValue] else { continue }
      guard let color = reader.color(from: hex, inSpace: .sRGB),
            let encoded = ThemeColor.encode(color, in: space) else { return false }
      imported[field.rawValue] = encoded
    }
    guard !imported.isEmpty else { return false }
    if !value.name.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty { name = value.name }
    colors.merge(imported) { _, new in new }
    return true
  }

  func colorCode(_ theme: SquirrelTheme) -> String? {
    guard let quoted = try? JSONEncoder().encode(name) else { return nil }
    var lines = ["preset_color_schemes:", "  \(id):",
                 "    name: " + String(decoding: quoted, as: UTF8.self), "    color_format: abgr"]
    for field in ThemeColor.allCases {
      guard case .text(let hex)? = ThemeColor.encode(field.exportedColor(in: theme), in: .sRGB) else { return nil }
      let key = field == .selectedLabel ? "hilited_label_color" : field.rawValue
      lines.append("    \(key): \(hex)")
    }
    return lines.joined(separator: "\n") + "\n"
  }

  var isExisting: Bool { id == source }
  var hasChanges: Bool { !isExisting || name.trimmingCharacters(in: .whitespacesAndNewlines) != originalName || !colors.isEmpty }

  init(theme: Scheme, dark: Bool, copy: Bool) {
    self.source = theme.id
    self.dark = dark
    id = copy ? Self.prefix + UUID().uuidString.lowercased().replacingOccurrences(of: "-", with: "") : theme.id
    let name = copy ? "\(theme.name) · 副本" : theme.name
    self.name = name
    originalName = name
  }
}

struct CandidatePreview: View {
  let theme: SquirrelTheme
  var compact = false

  var body: some View {
    CandidateSample(theme: theme)
      .frame(maxWidth: .infinity)
      .frame(height: compact ? 94 : theme.vertical ? 195 : theme.linear ? 108 : 230)
      .clipped()
      .allowsHitTesting(false)
      .accessibilityElement(children: .ignore)
      .accessibilityLabel("ub，辅助候选设备、上班、手掌，主候选手、收、首、受、守")
  }
}

private struct CandidateSample: NSViewRepresentable {
  let theme: SquirrelTheme

  func makeNSView(context: Context) -> SampleCanvas { SampleCanvas(frame: .zero) }
  func updateNSView(_ canvas: SampleCanvas, context: Context) { canvas.apply(theme) }
}

// Keep preview rendering inside the settings window. Never open an IMK panel
// or bind its click handlers to a live typing session.
private final class SampleCanvas: NSView {
  private let content = NSView()
  private let surface = PanelSurface(frame: .zero)
  private let sample = SquirrelView(frame: .zero)
  private let header = PanelAccessory(frame: .zero)
  private let controls = PanelAccessory(frame: .zero)
  private let marked = NSTextField(labelWithString: "")
  private let backdrop = NSVisualEffectView()
  private var lastSize = NSSize.zero

  override init(frame frameRect: NSRect) {
    super.init(frame: frameRect)
    addSubview(content)
    backdrop.blendingMode = .withinWindow
    backdrop.material = .hudWindow
    backdrop.wantsLayer = true
    backdrop.layer?.mask = sample.shape
    content.addSubview(surface)
    surface.addSubview(backdrop)
    surface.addSubview(sample)
    surface.addSubview(sample.textView)
    surface.addSubview(controls)
    content.addSubview(header)
    content.addSubview(marked)
  }

  required init?(coder: NSCoder) { return nil }

  func apply(_ theme: SquirrelTheme) {
    sample.lightTheme = theme
    sample.darkTheme = theme
    appearance = NSAppearance(named: theme.isDark ? .darkAqua : .aqua)
    backdrop.isHidden = !theme.translucency
    content.alphaValue = theme.alpha
    lastSize = .zero
    needsLayout = true
  }

  override func layout() {
    super.layout()
    guard bounds.width > 0, bounds.height > 0, lastSize != bounds.size else { return }
    lastSize = bounds.size
    let theme = sample.currentTheme
    sample.textView.textContainerInset = theme.edgeInset
    let words = ["手", "收", "首", "受", "守"]
    let comments = ["shǒu", "shōu", "shǒu", "shòu", "shǒu"]
    func items(_ strings: [String]) -> [DesktopPanel.Item] {
      strings.enumerated().map { i, word in
        DesktopPanel.Item(index: i, text: word, label: String(i + 1), comment: "")
      }
    }
    let panel = DesktopPanel(revision: 0, items: items(words), auxiliary: items(["设备", "上班", "✋"]),
                             tips: [], focused: false, expanded: false, emoji: false, canExpand: true,
                             hasNext: true, columns: 5, first: 0, highlighted: 0, emojiGroups: [], emojiGroup: 0)
    sample.render(preedit: "", selection: .empty, candidates: words, comments: comments,
                  labels: panel.items.map(\.label), highlighted: 0,
                  reversed: theme.vertical && !theme.linear && theme.verticalLeftToRight, page: 0, lastPage: true,
                  size: NSSize(width: 1200, height: CGFloat.greatestFiniteMagnitude))
    sample.panelHighlight = true
    let rect = sample.contentRect
    let inline = theme.inlinePreedit && !theme.vertical
    let code = inline ? "" : "ub"
    let info = ceil(theme.auxiliaryFont.ascender - theme.auxiliaryFont.descender) + 4
    let edit = ceil(theme.headerFont.ascender - theme.headerFont.descender)
    let top: CGFloat = inline ? max(26, info) : max(34, max(info, edit) + 10)
    let gap: CGFloat = inline ? 4 : 0
    let h = max(36, ceil(rect.height + theme.edgeInset.height * 2))
    let stacked = !theme.linear && !theme.vertical && h >= 104
    let tools = stacked ? PanelAccessory.railWidth : PanelAccessory.toolsWidth
    let encoding = PanelEncoding(text: code, theme: theme, selection: .empty, caret: code.utf16.count)
    let accessory = PanelAccessory.measuredWidth(panel, theme: theme, encoding: encoding)
    marked.attributedStringValue = NSAttributedString(string: "ub", attributes: [
      .font: theme.headerFont, .foregroundColor: NSColor.labelColor,
      .underlineStyle: NSUnderlineStyle.single.rawValue])
    marked.sizeToFit()
    let indent = inline ? marked.frame.width + 8 : 0
    let w = max(theme.minimumListWidth, ceil(rect.width + theme.edgeInset.width * 2 + theme.pagingOffset),
                accessory + indent - tools)
    let body = NSSize(width: w + tools, height: h + top + gap)
    let size = theme.vertical ? NSSize(width: body.height, height: body.width) : body
    let scale = min(1, min(bounds.width / size.width, bounds.height / size.height))
    content.boundsRotation = 0
    content.frame = NSRect(x: (bounds.width - size.width * scale) / 2, y: (bounds.height - size.height * scale) / 2,
                           width: size.width * scale, height: size.height * scale)
    content.bounds = NSRect(origin: .zero, size: size)
    if theme.vertical {
      content.boundsRotation = -90
      content.setBoundsOrigin(NSPoint(x: 0, y: size.width))
    }
    surface.frame = NSRect(x: 0, y: 0, width: body.width, height: inline ? h : body.height)
    surface.apply(theme, joined: true)
    let host = inline ? content : surface
    if header.superview !== host { host.addSubview(header) }
    marked.isHidden = !inline
    marked.setFrameOrigin(NSPoint(x: 0, y: h + gap + (top - marked.frame.height) / 2))
    let start = inline && theme.auxiliaryAlignment == "end" ? body.width - accessory : indent
    header.frame = NSRect(x: start, y: h + gap, width: inline ? accessory : body.width, height: top)
    header.header(panel, theme: theme, encoding: encoding, attached: inline, controller: nil)
    controls.frame = NSRect(x: w, y: 0, width: tools, height: h)
    controls.controls(panel, theme: theme, stacked: stacked, controller: nil)
    sample.frame = NSRect(x: 0, y: 0, width: w, height: h)
    backdrop.frame = sample.frame
    var frame = sample.frame
    frame.origin.x += theme.pagingOffset
    frame.size.width = max(1, frame.width - theme.pagingOffset)
    sample.textView.frame = frame
    sample.textView.setBoundsOrigin(.zero)
  }
}

struct CandidateThemeEditor: View {
  @ObservedObject var model: SettingsWindow
  @State var draft: CandidateThemeDraft
  @State private var saveFailed = false
  @State private var feedback = ""
  @State private var linear: Bool?
  @State private var inline: Bool?

  private var preview: SquirrelTheme {
    let theme = model.preview(scheme: draft.source, dark: draft.dark, colors: draft.colors)
    theme.setPreviewLayout(linear: linear ?? theme.linear, inline: inline ?? theme.inlinePreedit)
    return theme
  }

  private func copyColors(_ theme: SquirrelTheme) {
    var code: String?
    NSAppearance(named: draft.dark ? .darkAqua : .aqua)?.performAsCurrentDrawingAppearance {
      code = draft.colorCode(theme)
    }
    guard let code else { feedback = "无法生成配色代码"; return }
    NSPasteboard.general.clearContents()
    feedback = NSPasteboard.general.setString(code, forType: .string) ? "已复制配色" : "无法写入剪贴板"
  }

  private func pasteColors() {
    guard let code = NSPasteboard.general.string(forType: .string),
          draft.pasteColors(code, space: model.colorSpace(for: draft.source)) else {
      feedback = "请粘贴一套有效的 YAML 配色"
      return
    }
    feedback = "已载入配色，保存后生效"
  }

  @Environment(\.dismiss) private var dismiss
  @Environment(\.colorScheme) private var colorScheme

  var body: some View {
    let theme = preview
    let chrome = WanxiangGetSettingsColors(colorScheme == .dark)
    VStack(alignment: .leading, spacing: 0) {
      HStack {
        Text(draft.isExisting ? "编辑主题" : "新建主题").font(.title2.weight(.semibold))
        Spacer()
        Picker("排列", selection: Binding<Bool>(get: { theme.linear }, set: { linear = $0 })) {
          Text("横排").tag(true)
          Text("竖排").tag(false)
        }
        Picker("编码位置", selection: Binding<Bool>(get: { theme.inlinePreedit }, set: { inline = $0 })) {
          Text("嵌入").tag(true)
          Text("非嵌入").tag(false)
        }
      }.pickerStyle(.segmented).labelsHidden().padding(.horizontal, 24).padding(.top, 18)
      CandidatePreview(theme: theme)
        .padding(.horizontal, 24).padding(.vertical, 14)
      Divider()
      Form {
        TextField("主题名称", text: $draft.name)
        HStack {
          Button("复制配色代码") { copyColors(theme) }
          Button("粘贴配色代码") { pasteColors() }
          Text(feedback).font(.caption)
        }.buttonStyle(.bordered)
        Section("候选配色") {
          ForEach(ThemeColor.allCases) { field in
            ColorPicker(field.name, selection: Binding(
              get: { Color(nsColor: field.color(in: theme)) },
              set: { setColor($0, for: field) }
            ), supportsOpacity: true)
            if field.rawValue.hasPrefix("auxiliary_") {
              Button("自动取色") { draft.colors[field.rawValue] = .text("0x00000000") }
                .controlSize(.small)
            }
          }
        }
      }
      .formStyle(.grouped)
      Divider()
      HStack {
        if saveFailed {
          Text(model.message).font(.caption).foregroundStyle(settingsGray(chrome.muted))
        }
        Spacer()
        if draft.isExisting {
          Button("另存为") {
            var copy = CandidateThemeDraft(theme: Scheme(id: draft.id, name: draft.name), dark: draft.dark, copy: true)
            copy.colors = draft.colors
            if model.save(theme: copy) { dismiss() } else { saveFailed = true }
          }.disabled(model.busy)
        }
        Button("取消") { dismiss() }.keyboardShortcut(.cancelAction)
        Button("保存") {
          if model.save(theme: draft) { dismiss() }
          else { saveFailed = true }
        }
        .buttonStyle(SettingsPrimaryButton(palette: chrome))
        .keyboardShortcut(.defaultAction)
        .disabled(!draft.hasChanges || draft.name.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty || model.busy)
      }
      .padding(16)
    }
    .frame(width: 560, height: 635)
    .background(settingsGray(chrome.surface))
    .foregroundStyle(settingsGray(chrome.ink))
  }

  private func setColor(_ value: Color, for field: ThemeColor) {
    if let color = ThemeColor.encode(NSColor(value), in: model.colorSpace(for: draft.source)) {
      draft.colors[field.rawValue] = color
    }
  }
}
