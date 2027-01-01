//
//  SquirrelConfig.swift
//  Squirrel
//
//  Created by Leo Liu on 5/9/24.
//

import AppKit

final class SquirrelConfig {
  private let rimeAPI: RimeApi_stdbool = rime_get_api_stdbool().pointee
  private(set) var isOpen = false

  private var cache: [String: Any] = [:]
  private var config: RimeConfig = .init()
  private var baseConfig: SquirrelConfig?
  private let previewOverrides: [String: RimePreferences.AppearanceValue]

  init(base: SquirrelConfig? = nil, overrides: [String: RimePreferences.AppearanceValue] = [:]) {
    baseConfig = base
    previewOverrides = overrides
  }

  func openBaseConfig() -> Bool {
    close()
    isOpen = WXOpenDesktopConfig(&config)
    return isOpen
  }

  func open(schemaID: String, baseConfig: SquirrelConfig?) -> Bool {
    close()
    isOpen = rimeAPI.schema_open(schemaID, &config)
    if isOpen {
      self.baseConfig = baseConfig
    }
    return isOpen
  }

  func close() {
    cache.removeAll()
    if isOpen {
      _ = rimeAPI.config_close(&config)
      baseConfig = nil
      isOpen = false
    }
  }

  deinit {
    close()
  }

  func has(section: String) -> Bool {
    if isOpen {
      var iterator: RimeConfigIterator = .init()
      if rimeAPI.config_begin_map(&iterator, &config, section) {
        rimeAPI.config_end(&iterator)
        return true
      }
    }
    return false
  }

  var hoverType: String {
    if case .text(let type) = previewOverrides["style/hover_type"] { return type }
    return getString("platform/macos/style/hover_type") ??
      (getBool("platform/macos/style/hover_highlight") == false ? "none" : nil) ??
      getString("style/hover_type") ?? (getBool("style/hover_highlight") == false ? "none" : "semi_hilite")
  }

  var scrollBehavior: String {
    getString("style/scroll_behavior") ?? (getBool("style/paging_on_scroll") == false ? "none" : "page")
  }

  // Keep the AppKit bindings and preview keys in one place.
  func stylePath(_ path: String, scheme: String? = nil) -> String {
    let key = String(path.dropFirst("style/".count))
    let aliases = ["corner_radius": "layout/corner_radius", "hilited_corner_radius": "layout/round_corner",
                   "border_width": "layout/margin_x", "border_height": "layout/margin_y",
                   "align_type": "layout/align_type", "candidate_list_layout": "layout_type"]
    let prefix = scheme.map { "preset_color_schemes/\($0)/" } ?? ""
    let common = prefix + "style/" + (aliases[key] ?? key)
    let original = scheme == nil ? path : prefix + key
    if getString("platform/macos/" + path) != nil { return "platform/macos/" + path }
    if getString(common) != nil { return common }
    return original
  }

  func getBool(_ option: String) -> Bool? {
    if previewOverrides[option] == .unset { return nil }
    if isOpen, let baseConfig, option.hasPrefix("personal_style/") { return baseConfig.getBool(option) }
    if case .flag(let value) = previewOverrides[option] { return value }
    if let cachedValue = cachedValue(of: Bool.self, forKey: option) {
      return cachedValue
    }
    var value = false
    if isOpen && rimeAPI.config_get_bool(&config, option, &value) {
      cache[option] = value
      return value
    }
    return baseConfig?.getBool(option)
  }

  func getDouble(_ option: String) -> CGFloat? {
    if previewOverrides[option] == .unset { return nil }
    if isOpen, let baseConfig, option.hasPrefix("personal_style/") { return baseConfig.getDouble(option) }
    if case .number(let value) = previewOverrides[option] { return CGFloat(value) }
    if let cachedValue = cachedValue(of: Double.self, forKey: option) {
      return CGFloat(cachedValue)
    }
    var value: Double = 0
    if isOpen && rimeAPI.config_get_double(&config, option, &value) {
      cache[option] = value
      return value
    }
    return baseConfig?.getDouble(option)
  }

  func getString(_ option: String) -> String? {
    if previewOverrides[option] == .unset { return nil }
    if isOpen, let baseConfig, option.hasPrefix("personal_style/") { return baseConfig.getString(option) }
    if case .text(let value) = previewOverrides[option] { return value }
    if let cachedValue = cachedValue(of: String.self, forKey: option) {
      return cachedValue
    }
    if isOpen, let value = rimeAPI.config_get_cstring(&config, option) {
      var text = String(cString: value)
      if option.hasSuffix("/layout_type") { text = text == "horizontal" ? "linear" : "stacked" }
      cache[option] = text
      return text
    }
    return baseConfig?.getString(option)
  }

  func getColor(_ option: String, inSpace colorSpace: SquirrelTheme.RimeColorSpace) -> NSColor? {
    if let cachedValue = cachedValue(of: NSColor.self, forKey: option) {
      return cachedValue
    }
    if let colorStr = getString(option), let color = color(from: colorStr, inSpace: colorSpace) {
      cache[option] = color
      return color
    }
    return baseConfig?.getColor(option, inSpace: colorSpace)
  }

  func colorSchemes() -> [Scheme] {
    var keys = RimeConfigIterator()
    guard isOpen, rimeAPI.config_begin_map(&keys, &config, "preset_color_schemes") else { return [] }
    defer { rimeAPI.config_end(&keys) }
    var result: [Scheme] = []
    while rimeAPI.config_next(&keys) {
      guard let raw = keys.key else { continue }
      let id = String(cString: raw)
      guard has(section: "preset_color_schemes/\(id)") else { continue }
      result.append(Scheme(id: id, name: getString("preset_color_schemes/\(id)/name") ?? id))
    }
    var recommended: [String] = []
    var order = RimeConfigIterator()
    if rimeAPI.config_begin_list(&order, &config, "wanxiang_preset_order") {
      defer { rimeAPI.config_end(&order) }
      while rimeAPI.config_next(&order) {
        if let path = order.path, let id = getString(String(cString: path)), !recommended.contains(id) {
          recommended.append(id)
        }
      }
    }
    return recommended.compactMap { id in result.first { $0.id == id } }
      + result.filter { !recommended.contains($0.id) }
  }

  func applicationIDs() -> [String] {
    var iterator = RimeConfigIterator()
    guard isOpen, rimeAPI.config_begin_map(&iterator, &config, "app_options") else { return [] }
    defer { rimeAPI.config_end(&iterator) }
    var ids: [String] = []
    while rimeAPI.config_next(&iterator) {
      if let key = iterator.key { ids.append(String(cString: key)) }
    }
    return ids
  }

  func getAppOptions(_ appName: String) -> [String: Bool] {
    let rootKey = "app_options/\(appName)"
    var appOptions = [String: Bool]()
    var iterator = RimeConfigIterator()
    guard isOpen, rimeAPI.config_begin_map(&iterator, &config, rootKey) else { return [:] }
    while rimeAPI.config_next(&iterator) {
      if let key = iterator.key, let path = iterator.path, let value = getBool(String(cString: path)) {
        appOptions[String(cString: key)] = value
      }
    }
    rimeAPI.config_end(&iterator)
    return appOptions
  }
}

extension SquirrelConfig {
  private func cachedValue<T>(of: T.Type, forKey key: String) -> T? {
    return cache[key] as? T
  }

  func color(from colorStr: String, inSpace colorSpace: SquirrelTheme.RimeColorSpace) -> NSColor? {
    if let matched = try? /0x([A-Fa-f0-9]{2})([A-Fa-f0-9]{2})([A-Fa-f0-9]{2})([A-Fa-f0-9]{2})/.wholeMatch(in: colorStr) {
      let (_, alpha, blue, green, red) = matched.output
      return color(alpha: Int(alpha, radix: 16)!, red: Int(red, radix: 16)!, green: Int(green, radix: 16)!, blue: Int(blue, radix: 16)!, colorSpace: colorSpace)
    } else if let matched = try? /0x([A-Fa-f0-9]{2})([A-Fa-f0-9]{2})([A-Fa-f0-9]{2})/.wholeMatch(in: colorStr) {
      let (_, blue, green, red) = matched.output
      return color(alpha: 255, red: Int(red, radix: 16)!, green: Int(green, radix: 16)!, blue: Int(blue, radix: 16)!, colorSpace: colorSpace)
    } else {
      return nil
    }
  }

  private func color(alpha: Int, red: Int, green: Int, blue: Int, colorSpace: SquirrelTheme.RimeColorSpace) -> NSColor {
    switch colorSpace {
    case .displayP3:
      return NSColor(displayP3Red: CGFloat(red) / 255,
                     green: CGFloat(green) / 255,
                     blue: CGFloat(blue) / 255,
                     alpha: CGFloat(alpha) / 255)
    case .sRGB:
      return NSColor(srgbRed: CGFloat(red) / 255,
                     green: CGFloat(green) / 255,
                     blue: CGFloat(blue) / 255,
                     alpha: CGFloat(alpha) / 255)
    }
  }
}
