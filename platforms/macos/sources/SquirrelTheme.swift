//
//  SquirrelTheme.swift
//  Squirrel
//
//  Created by Leo Liu on 5/9/24.
//

import AppKit

final class SquirrelTheme {
  static let offsetHeight: CGFloat = 5
  static let defaultFontSize: CGFloat = NSFont.systemFontSize
  static let defaultFont = NSFont.userFont(ofSize: defaultFontSize)!

  enum StatusMessageType: String {
    case long, short, mix
  }
  enum RimeColorSpace {
    case displayP3, sRGB
    static func from(name: String) -> Self {
      if name == "display_p3" {
        return .displayP3
      } else {
        return .sRGB
      }
    }
  }

  private(set) var available = true
  private(set) var native = true
  private(set) var isDark = false
  private(set) var memorizeSize = true
  private var colorSpace: RimeColorSpace = .sRGB

  var backgroundColor: NSColor = .windowBackgroundColor
  var highlightedPreeditColor: NSColor?
  var highlightedBackColor: NSColor? = .selectedTextBackgroundColor
  var preeditBackgroundColor: NSColor?
  var candidateBackColor: NSColor?
  var borderColor: NSColor?
  private(set) var borderLineWidth: CGFloat = 1
  private(set) var highlightedBorderColor: NSColor?
  private(set) var selectionMark: NSColor = .controlAccentColor
  var selectionAccent: NSColor {
    selectionMark.alphaComponent > 0 ? selectionMark : (accentCommentTextColor ?? candidateTextColor)
  }
  private(set) var capsuleBack: NSColor?
  private(set) var capsuleText: NSColor?
  private(set) var capsuleMark: NSColor?
  private(set) lazy var capsule = CapsulePalette(
    background: backgroundColor, selection: highlightedBackColor ?? backgroundColor,
    text: textColor, candidate: candidateTextColor, accent: selectionAccent,
    backOverride: capsuleBack, textOverride: capsuleText, markOverride: capsuleMark)

  private var textColor: NSColor = .secondaryLabelColor
  private var highlightedTextColor: NSColor = .labelColor
  private var candidateTextColor: NSColor = .labelColor
  private var highlightedCandidateTextColor: NSColor = .labelColor
  private var candidateLabelColor: NSColor? = .secondaryLabelColor
  private var highlightedCandidateLabelColor: NSColor? = .secondaryLabelColor
  private var commentTextColor: NSColor? = .secondaryLabelColor
  private var highlightedCommentTextColor: NSColor? = .secondaryLabelColor
  // Semantic comment colors (proposal in rime/squirrel#1124).
  private(set) var accentCommentTextColor: NSColor?
  private(set) var warningCommentTextColor: NSColor?

  private(set) var cornerRadius: CGFloat = 0
  private(set) var hilitedCornerRadius: CGFloat = 0
  private(set) var surroundingExtraExpansion: CGFloat = 0
  private(set) var shadowSize: CGFloat = 0
  private(set) var borderWidth: CGFloat = 0
  private(set) var borderHeight: CGFloat = 0
  private(set) var linespace: CGFloat = 0
  private(set) var preeditLinespace: CGFloat = 0
  private(set) var baseOffset: CGFloat = 0
  private(set) var alpha: CGFloat = 1

  private(set) var translucency = false
  private(set) var mutualExclusive = false
  private(set) var linear = false
  private(set) var vertical = false
  private(set) var inlinePreedit = false
  private(set) var inlineCandidate = false
  private(set) var showPaging = false
  private(set) var showEmojiButton = true
  private(set) var hoverType = "semi_hilite"
  private(set) var scrollBehavior = "page"
  var hoverHighlight: Bool { hoverType != "none" }
  var pagingOnScroll: Bool { scrollBehavior != "none" }
  private(set) var verticalWidthPercent: CGFloat = 100
  var minimumListWidth: CGFloat {
    guard !linear, !vertical else { return 0 }
    return ceil(max(144, font.pointSize * 9) * verticalWidthPercent / 100)
  }
  var headerFont: NSFont {
    preeditFontSize == nil ? preeditFont.withSize(min(preeditFont.pointSize, max(11, font.pointSize * 0.8))) : preeditFont
  }
  var headerAttrs: [NSAttributedString.Key: Any] {
    [.font: headerFont, .foregroundColor: textColor]
  }
  private(set) var auxiliaryAlignment = "end"
  private(set) var panelShortcuts = true
  private(set) var inlineAnchor = "preedit_start"
  private(set) var fullscreen = false
  private(set) var verticalLeftToRight = false
  private(set) var verticalWrap = true
  private(set) var preeditType = "composition"
  private(set) var statusAtPointer = false
  private(set) var autoReverse = false
  private(set) var maximumLength = 0
  private var alignment = "center"

  func displayCandidate(_ value: String) -> String {
    guard maximumLength > 0, let end = value.index(value.startIndex, offsetBy: maximumLength, limitedBy: value.endIndex),
          end != value.endIndex else { return value }
    return String(value[..<end]) + "…"
  }

  private func offset(for secondary: NSFont) -> CGFloat {
    guard !vertical else { return baseOffset }
    switch alignment {
    case "top": return baseOffset + font.ascender - secondary.ascender
    case "bottom": return baseOffset + font.descender - secondary.descender
    default: return baseOffset + (font.pointSize - secondary.pointSize) / 2.5
    }
  }
  private(set) var statusDuration: Double = 1.2

  private var fonts = [NSFont]()
  private var labelFonts = [NSFont]()
  private var commentFonts = [NSFont]()
  private var preeditFonts = [NSFont]()
  private var fontSize: CGFloat?
  private var labelFontSize: CGFloat?
  private var commentFontSize: CGFloat?
  private var preeditFontSize: CGFloat?

  private var _candidateFormat = "[label]. [candidate] [comment]"
  private(set) var statusMessageType: StatusMessageType = .mix

  private var defaultFont: NSFont {
    if let size = fontSize {
      Self.defaultFont.withSize(size)
    } else {
      Self.defaultFont
    }
  }

  private(set) lazy var font: NSFont = combineFonts(fonts, size: fontSize) ?? defaultFont
  private(set) lazy var labelFont: NSFont = {
    if let font = combineFonts(labelFonts, size: labelFontSize ?? fontSize) {
      return font
    } else if let size = labelFontSize {
      return self.font.withSize(size)
    } else {
      return self.font
    }
  }()
  private(set) lazy var commentFont: NSFont = {
    if let font = combineFonts(commentFonts, size: commentFontSize ?? fontSize) {
      return font
    } else if let size = commentFontSize {
      return self.font.withSize(size)
    } else {
      return self.font
    }
  }()
  private(set) lazy var preeditFont: NSFont = {
    if let font = combineFonts(preeditFonts, size: preeditFontSize ?? fontSize) {
      return font
    } else if let size = preeditFontSize {
      return self.font.withSize(size)
    } else {
      return self.font
    }
  }()
  private(set) lazy var attrs: [NSAttributedString.Key: Any] = [
    .foregroundColor: candidateTextColor,
    .font: font,
    .baselineOffset: baseOffset
  ]
  private(set) lazy var highlightedAttrs: [NSAttributedString.Key: Any] = [
    .foregroundColor: highlightedCandidateTextColor,
    .font: font,
    .baselineOffset: baseOffset
  ]
  private(set) lazy var labelAttrs: [NSAttributedString.Key: Any] = [
    .foregroundColor: candidateLabelColor ?? blendColor(foregroundColor: self.candidateTextColor, backgroundColor: self.backgroundColor),
    .font: labelFont,
    .baselineOffset: offset(for: labelFont)
  ]
  private(set) lazy var labelHighlightedAttrs: [NSAttributedString.Key: Any] = [
    .foregroundColor: highlightedCandidateLabelColor ?? blendColor(foregroundColor: highlightedCandidateTextColor, backgroundColor: highlightedBackColor),
    .font: labelFont,
    .baselineOffset: offset(for: labelFont)
  ]
  private(set) lazy var commentAttrs: [NSAttributedString.Key: Any] = [
    .foregroundColor: commentTextColor ?? candidateTextColor,
    .font: commentFont,
    .baselineOffset: offset(for: commentFont)
  ]
  private(set) lazy var commentHighlightedAttrs: [NSAttributedString.Key: Any] = [
    .foregroundColor: highlightedCommentTextColor ?? highlightedCandidateTextColor,
    .font: commentFont,
    .baselineOffset: offset(for: commentFont)
  ]
  // Keep the original marked text metrics independent from the compact row.
  private(set) lazy var auxiliaryFont: NSFont = font.withSize(
    min(font.pointSize, max(10, font.pointSize * 2 / 3)))
  private(set) lazy var auxiliaryAttrs: [NSAttributedString.Key: Any] = [
    .foregroundColor: capsule.ink, .font: auxiliaryFont
  ]
  private(set) lazy var auxiliaryLabelAttrs: [NSAttributedString.Key: Any] = [
    .foregroundColor: capsule.ink,
    .font: labelFont.withSize(min(labelFont.pointSize, auxiliaryFont.pointSize))
  ]
  private(set) lazy var auxiliaryCommentAttrs: [NSAttributedString.Key: Any] = [
    .foregroundColor: capsule.ink,
    .font: commentFont.withSize(min(commentFont.pointSize, auxiliaryFont.pointSize))
  ]
  private(set) lazy var preeditAttrs: [NSAttributedString.Key: Any] = [
    .foregroundColor: textColor,
    .font: preeditFont,
    .baselineOffset: baseOffset
  ]
  private(set) lazy var preeditHighlightedAttrs: [NSAttributedString.Key: Any] = [
    .foregroundColor: highlightedTextColor,
    .font: preeditFont,
    .baselineOffset: baseOffset
  ]

  private(set) lazy var firstParagraphStyle: NSParagraphStyle = {
    let style = NSParagraphStyle.default.mutableCopy() as! NSMutableParagraphStyle
    style.paragraphSpacing = linespace / 2
    style.paragraphSpacingBefore = preeditLinespace / 2 + hilitedCornerRadius / 2
    return style as NSParagraphStyle
  }()
  private(set) lazy var paragraphStyle: NSParagraphStyle = {
    let style = NSParagraphStyle.default.mutableCopy() as! NSMutableParagraphStyle
    style.paragraphSpacing = linespace / 2
    style.paragraphSpacingBefore = linespace / 2
    return style as NSParagraphStyle
  }()
  private(set) lazy var preeditParagraphStyle: NSParagraphStyle = {
    let style = NSMutableParagraphStyle.default.mutableCopy() as! NSMutableParagraphStyle
    style.paragraphSpacing = preeditLinespace / 2 + hilitedCornerRadius / 2
    style.lineSpacing = linespace
    return style as NSParagraphStyle
  }()
  private(set) lazy var edgeInset: NSSize = if self.vertical {
    NSSize(width: borderHeight + cornerRadius, height: borderWidth + cornerRadius)
  } else {
    NSSize(width: borderWidth + cornerRadius, height: borderHeight + cornerRadius)
  }
  private(set) lazy var highlightInset: CGFloat = min(borderHeight, borderWidth)
  private(set) var candidateFormat: String {
    get {
      _candidateFormat
    } set {
      var newTemplate = newValue
      if newTemplate.contains(/%@/) {
        newTemplate.replace(/%@/, with: "[candidate] [comment]")
      }
      if newTemplate.contains(/%c/) {
        newTemplate.replace(/%c/, with: "[label]")
      }
      _candidateFormat = newTemplate
    }
  }
  var pagingOffset: CGFloat {
    if showPaging {
      (labelFontSize ?? fontSize ?? Self.defaultFontSize) * 1.5
    } else {
      0
    }
  }

  // Only called on a fresh settings preview, before lazy text attributes resolve.
  func setPreviewLayout(linear: Bool, inline: Bool) {
    self.linear = linear
    vertical = false
    inlinePreedit = inline
  }

  @MainActor func load(config: SquirrelConfig, dark: Bool) {
    isDark = dark
    let lightScheme = config.getString("style/color_scheme")
    let darkScheme = config.getString("style/color_scheme_dark").flatMap { $0.isEmpty ? nil : $0 }
    let scheme = dark ? (darkScheme ?? lightScheme) : lightScheme
    func read<T>(_ path: String, _ get: (String) -> T?) -> T? {
      let personal = FrontendSettings.personalKey(path)
      guard personal != path else { return get(path) }
      if let value = get(personal) { return value }
      if let scheme, scheme != "native",
         let value = get(config.stylePath(path, scheme: scheme)) { return value }
      return get(config.stylePath(path))
    }
    if let layout = read("style/layout_type", config.getString) {
      linear = layout.hasPrefix("horizontal")
      vertical = layout.hasPrefix("vertical_text")
      fullscreen = layout.hasSuffix("+fullscreen")
    }
    inlinePreedit ?= read("style/inline_preedit", config.getBool)
    inlineCandidate ?= read("style/inline_candidate", config.getBool)
    translucency ?= read("style/translucency", config.getBool)
    mutualExclusive ?= read("style/mutual_exclusive", config.getBool)
    memorizeSize ?= read("style/memorize_size", config.getBool)
    showPaging ?= read("style/show_paging", config.getBool)
    showEmojiButton ?= read("style/show_emoji_button", config.getBool)
    hoverType = config.hoverType
    scrollBehavior = config.scrollBehavior
    if let percent = read("style/vertical_width_percent", config.getDouble), percent.isFinite {
      verticalWidthPercent = min(200, max(100, percent))
    }
    auxiliaryAlignment ?= config.getString("style/auxiliary_alignment")
    panelShortcuts ?= config.getBool("style/panel_shortcuts")
    inlineAnchor ?= config.getString("style/inline_candidate_anchor")
    verticalLeftToRight ?= read("style/vertical_text_left_to_right", config.getBool)
    verticalWrap ?= read("style/vertical_text_with_wrap", config.getBool)
    preeditType ?= read("style/preedit_type", config.getString)
    statusAtPointer ?= config.getBool("style/ascii_tip_follow_cursor")
    alignment ?= read("style/layout/align_type", config.getString)
    autoReverse ?= read("style/vertical_auto_reverse", config.getBool)
    if let limit = read("style/candidate_abbreviate_length", config.getDouble), limit.isFinite {
      maximumLength = Int(min(100, max(0, limit)))
    }
    if let duration = read("style/status_message_duration", config.getDouble), duration.isFinite {
      statusDuration = min(10, max(0.1, Double(duration)))
    }

    statusMessageType ?= .init(rawValue: read("style/status_message_type", config.getString) ?? "")
    if let format = read("style/candidate_format", config.getString),
       format.contains("[candidate]") || format.contains("%@") { candidateFormat = format }

    alpha ?= read("style/alpha", config.getDouble).map { min(1, max(0, $0)) }
    cornerRadius ?= read("style/layout/corner_radius", config.getDouble)
    hilitedCornerRadius ?= read("style/layout/round_corner", config.getDouble)
    surroundingExtraExpansion ?= read("style/surrounding_extra_expansion", config.getDouble)
    borderHeight ?= read("style/layout/margin_y", config.getDouble)
    borderWidth ?= read("style/layout/margin_x", config.getDouble)
    if let width = read("style/layout/border_width", config.getDouble), width.isFinite {
      borderLineWidth = min(32, max(0, width))
    }
    linespace ?= read("style/line_spacing", config.getDouble)
    preeditLinespace ?= read("style/spacing", config.getDouble)
    baseOffset ?= read("style/base_offset", config.getDouble)
    shadowSize ?= read("style/shadow_size", config.getDouble).map { max(0, $0) }

    let fontName = read("style/font_face", config.getString)
    let fontSize = read("style/font_point", config.getDouble)
    let labelFontName = read("style/label_font_face", config.getString)
    var labelFontSize = read("style/label_font_point", config.getDouble)
    let commentFontName = read("style/comment_font_face", config.getString)
    var commentFontSize = read("style/comment_font_point", config.getDouble)
    let preeditFontName = read("style/preedit_font_face", config.getString)
    var preeditFontSize = read("style/preedit_font_point", config.getDouble)

    if let colorScheme = scheme {
      if colorScheme != "native" {
        native = false
        let prefix = "preset_color_schemes/\(colorScheme)"
        colorSpace = .from(name: config.getString("\(prefix)/color_space") ?? "")
        backgroundColor ?= config.getColor("\(prefix)/back_color", inSpace: colorSpace)
        highlightedPreeditColor = config.getColor("\(prefix)/hilited_back_color", inSpace: colorSpace)
        highlightedBackColor = config.getColor("\(prefix)/hilited_candidate_back_color", inSpace: colorSpace) ?? highlightedPreeditColor
        preeditBackgroundColor = config.getColor("\(prefix)/preedit_back_color", inSpace: colorSpace)
        candidateBackColor = config.getColor("\(prefix)/candidate_back_color", inSpace: colorSpace)
        selectionMark = config.getColor("\(prefix)/hilited_mark_color", inSpace: colorSpace) ?? .clear
        highlightedBorderColor = config.getColor("\(prefix)/hilited_candidate_border_color", inSpace: colorSpace)
        capsuleBack = config.getColor("\(prefix)/auxiliary_back_color", inSpace: colorSpace)
        capsuleText = config.getColor("\(prefix)/auxiliary_text_color", inSpace: colorSpace)
        capsuleMark = config.getColor("\(prefix)/auxiliary_mark_color", inSpace: colorSpace)
        borderColor = config.getColor("\(prefix)/border_color", inSpace: colorSpace)

        textColor ?= config.getColor("\(prefix)/text_color", inSpace: colorSpace)
        highlightedTextColor = config.getColor("\(prefix)/hilited_text_color", inSpace: colorSpace) ?? textColor
        candidateTextColor = config.getColor("\(prefix)/candidate_text_color", inSpace: colorSpace) ?? textColor
        highlightedCandidateTextColor = config.getColor("\(prefix)/hilited_candidate_text_color", inSpace: colorSpace) ?? highlightedTextColor
        candidateLabelColor = config.getColor("\(prefix)/label_color", inSpace: colorSpace)
        highlightedCandidateLabelColor = config.getColor("\(prefix)/hilited_label_color", inSpace: colorSpace)
          ?? config.getColor("\(prefix)/hilited_candidate_label_color", inSpace: colorSpace)
        commentTextColor = config.getColor("\(prefix)/comment_text_color", inSpace: colorSpace)
        highlightedCommentTextColor = config.getColor("\(prefix)/hilited_comment_text_color", inSpace: colorSpace)
        accentCommentTextColor = config.getColor("\(prefix)/accent_text_color", inSpace: colorSpace)
        warningCommentTextColor = config.getColor("\(prefix)/warning_text_color", inSpace: colorSpace)
      }
    } else {
      available = false
    }

    if let size = labelFontSize, size <= 0 { labelFontSize = nil }
    if let size = commentFontSize, size <= 0 { commentFontSize = nil }
    if let size = preeditFontSize, size <= 0 { preeditFontSize = nil }

    func faces(_ name: String?, role: String) -> [NSFont] {
      let names = name?.isEmpty == false ? name : fontName
      let weight = read("style/\(role)font_weight", config.getString) ?? "default"
      let italic = read("style/\(role)font_italic", config.getBool) == true
      let weights = ["light": 3, "regular": 5, "medium": 6, "semibold": 8, "bold": 9, "heavy": 11]
      let decoded = decodeFonts(from: names)
      guard italic || weights[weight] != nil else { return decoded }
      return (decoded.isEmpty ? [Self.defaultFont] : decoded).map { face in
        guard let family = face.familyName else { return face }
        let manager = NSFontManager.shared
        return manager.font(withFamily: family, traits: italic ? .italicFontMask : [],
                            weight: weights[weight] ?? manager.weight(of: face), size: face.pointSize) ?? face
      }
    }
    fonts = faces(fontName, role: "")
    self.fontSize = fontSize.flatMap { $0 > 0 && $0.isFinite ? $0 : nil }
    labelFonts = faces(labelFontName, role: "label_")
    self.labelFontSize = labelFontSize
    commentFonts = faces(commentFontName, role: "comment_")
    self.commentFontSize = commentFontSize
    preeditFonts = faces(preeditFontName, role: "preedit_")
    self.preeditFontSize = preeditFontSize
  }
}

private extension SquirrelTheme {
  func combineFonts(_ fonts: [NSFont], size: CGFloat?) -> NSFont? {
    if fonts.count == 0 { return nil }
    if fonts.count == 1 {
      if let size = size {
        return fonts[0].withSize(size)
      } else {
        return fonts[0]
      }
    }
    let attribute = [NSFontDescriptor.AttributeName.cascadeList: fonts[1...].map { $0.fontDescriptor } ]
    let fontDescriptor = fonts[0].fontDescriptor.addingAttributes(attribute)
    return NSFont.init(descriptor: fontDescriptor, size: size ?? fonts[0].pointSize)
  }

  func decodeFonts(from fontString: String?) -> [NSFont] {
    guard let fontString = fontString else { return [] }
    var seenFontFamilies = Set<String>()
    let fontStrings = fontString.split(separator: ",")
    var fonts = [NSFont]()
    for string in fontStrings where !string.contains(":") {
      if let matchedFontName = try? /^\s*(.+)-([^-]+)\s*$/.firstMatch(in: string) {
        let family = String(matchedFontName.output.1)
        let style = String(matchedFontName.output.2)
        if seenFontFamilies.contains(family) { continue }
        let fontDescriptor = NSFontDescriptor(fontAttributes: [.family: family, .face: style])
        if let font = NSFont(descriptor: fontDescriptor, size: Self.defaultFontSize) {
          fonts.append(font)
          seenFontFamilies.insert(family)
          continue
        }
      }
      let fontName = string.trimmingCharacters(in: .whitespaces)
      if seenFontFamilies.contains(fontName) { continue }
      let fontDescriptor = NSFontDescriptor(fontAttributes: [.name: fontName])
      if let font = NSFont(descriptor: fontDescriptor, size: Self.defaultFontSize) {
        fonts.append(font)
        seenFontFamilies.insert(fontName)
        continue
      }
    }
    return fonts
  }

  func blendColor(foregroundColor: NSColor, backgroundColor: NSColor?) -> NSColor {
    let foregroundColor = foregroundColor.usingColorSpace(NSColorSpace.deviceRGB)!
    let backgroundColor = (backgroundColor ?? NSColor.gray).usingColorSpace(NSColorSpace.deviceRGB)!
    func blend(foreground: CGFloat, background: CGFloat) -> CGFloat {
      return (foreground * 2 + background) / 3
    }
    return NSColor(deviceRed: blend(foreground: foregroundColor.redComponent, background: backgroundColor.redComponent),
                   green: blend(foreground: foregroundColor.greenComponent, background: backgroundColor.greenComponent),
                   blue: blend(foreground: foregroundColor.blueComponent, background: backgroundColor.blueComponent),
                   alpha: blend(foreground: foregroundColor.alphaComponent, background: backgroundColor.alphaComponent))
  }
}

// Match the Windows capsule against the actual theme surface, independent
// of whether the user chose a light preset in dark mode or vice versa.
struct CapsulePalette {
  let tint, ink, arrow: NSColor
  let gradient: NSGradient?

  init(background: NSColor, selection: NSColor, text: NSColor, candidate: NSColor,
       accent: NSColor, backOverride: NSColor?, textOverride: NSColor?, markOverride: NSColor?) {
    func rgb(_ color: NSColor) -> NSColor { color.usingColorSpace(.sRGB) ?? NSColor(srgbRed: 0, green: 0, blue: 0, alpha: 1) }
    func mix(_ a: NSColor, _ b: NSColor, _ f: CGFloat) -> NSColor {
      let x = rgb(a), y = rgb(b)
      return NSColor(srgbRed: x.redComponent + (y.redComponent - x.redComponent) * f,
                     green: x.greenComponent + (y.greenComponent - x.greenComponent) * f,
                     blue: x.blueComponent + (y.blueComponent - x.blueComponent) * f, alpha: 1)
    }
    func luminance(_ c: NSColor) -> CGFloat {
      func linear(_ v: CGFloat) -> CGFloat { v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4) }
      let color = rgb(c)
      return 0.2126 * linear(color.redComponent) + 0.7152 * linear(color.greenComponent)
        + 0.0722 * linear(color.blueComponent)
    }
    let base = rgb(background).withAlphaComponent(1)
    func distance(_ value: NSColor) -> CGFloat {
      let c = rgb(value)
      return max(abs(base.redComponent - c.redComponent), abs(base.greenComponent - c.greenComponent),
                 abs(base.blueComponent - c.blueComponent))
    }
    let selected = mix(base, selection, selection.alphaComponent)
    let delta = distance(selected)
    let dark = 0.299 * base.redComponent + 0.587 * base.greenComponent + 0.114 * base.blueComponent < 0.5
    let boost = max(0, 1 - delta / 0.28)
    let start = mix(base, selected, min(1, (dark ? 0.22 : 0.14) / (delta + 0.001)))
    var edge = mix(start, distance(accent) >= 0.2 ? accent : candidate,
                   dark ? 0.09 + 0.20 * boost : 0.03 + 0.12 * boost)
    if let custom = backOverride, custom.alphaComponent > 0 { edge = mix(base, custom, custom.alphaComponent) }
    func contrast(_ color: NSColor) -> CGFloat {
      let a = luminance(base), b = luminance(edge), v = luminance(color)
      if v >= min(a, b) && v <= max(a, b) { return 1 }
      func ratio(_ surface: NSColor) -> CGFloat {
        let l = luminance(surface), r = luminance(mix(surface, color, color.alphaComponent))
        return (max(l, r) + 0.05) / (min(l, r) + 0.05)
      }
      return min(ratio(base), ratio(edge))
    }
    var foreground = text
    if contrast(text) < 4.5 && contrast(candidate) > contrast(text) { foreground = candidate }
    if let custom = textOverride, contrast(custom) >= 4 { foreground = custom }
    if contrast(foreground) < 4 {
      let neutral: NSColor = luminance(base) > 0.179 ? .black : .white
      if contrast(neutral) > contrast(foreground) { foreground = neutral }
      for _ in 0..<6 where contrast(foreground) < 4 { edge = mix(base, edge, 0.65) }
    }
    tint = edge
    ink = foreground
    arrow = [markOverride, accent, selected].compactMap { $0 }.first { contrast($0) >= 3 } ?? foreground
    gradient = NSGradient(colorsAndLocations: (edge, 0), (mix(base, edge, 0.86), 0.18),
                          (mix(base, edge, 0.39), 0.58), (mix(base, edge, 0.06), 1))
  }
}
