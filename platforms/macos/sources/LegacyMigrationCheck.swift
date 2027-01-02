// SPDX-License-Identifier: GPL-3.0-or-later
import Foundation

extension InstallationCheck {
  static func checkLegacyMigration(_ user: URL, _ rime: RimeApi_stdbool) throws {
    let old = user.appendingPathComponent("squirrel.custom.yaml")
    let target = user.appendingPathComponent("wanxiang_ime.custom.yaml")
    let data = Data("""
    patch:
      style/candidate_list_layout: stacked
      personal_style/fullscreen: true
      app_options/org.wanxiang.legacy/no_inline: true
      preset_color_schemes/legacy:
        name: Legacy
        align_type: bottom
        candidate_abbreviate_length: 9
        vertical_text_with_wrap: true
        preedit_type: preview
      preset_color_schemes/legacy/style/label_font_point: 17
    """.utf8)
    try data.write(to: old, options: .withoutOverwriting)
    RimePreferences.deployDesktopConfig(rime)
    let config = SquirrelConfig()
    guard try Data(contentsOf: old) == data, config.openBaseConfig(),
          config.getString("style/layout_type") == "vertical",
          config.getString("personal_style/layout_type") == "vertical+fullscreen",
          config.getString("preset_color_schemes/legacy/style/layout/align_type") == "bottom",
          config.getDouble("preset_color_schemes/legacy/style/candidate_abbreviate_length") == 9,
          config.getBool("preset_color_schemes/legacy/style/vertical_text_with_wrap") == true,
          config.getString("preset_color_schemes/legacy/style/preedit_type") == "preview",
          config.getDouble("preset_color_schemes/legacy/style/label_font_point") == 17,
          config.getAppOptions("org.wanxiang.legacy")["no_inline"] == true else {
      throw Failure(message: "Legacy desktop settings missing after deployment")
    }
    config.close()
    try FileManager.default.removeItem(at: target)
    RimePreferences.deployDesktopConfig(rime)
    guard !FileManager.default.fileExists(atPath: target.path) else {
      throw Failure(message: "Legacy customization imported again after reset")
    }
  }
}
