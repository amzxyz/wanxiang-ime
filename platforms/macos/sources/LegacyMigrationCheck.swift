// SPDX-License-Identifier: GPL-3.0-or-later
import Foundation

extension InstallationCheck {
  static func checkLegacyMigration(_ user: URL, _ rime: RimeApi_stdbool) throws {
    let old = user.appendingPathComponent("squirrel.custom.yaml")
    let target = user.appendingPathComponent("wanxiang_ime.custom.yaml")
    let data = Data("patch:\n  style/candidate_list_layout: stacked\n  app_options/org.wanxiang.legacy/no_inline: true\n".utf8)
    try data.write(to: old, options: .withoutOverwriting)
    RimePreferences.deployDesktopConfig(rime)
    let config = SquirrelConfig()
    guard try Data(contentsOf: old) == data, config.openBaseConfig(),
          config.getString("style/layout_type") == "vertical",
          config.getAppOptions("org.wanxiang.legacy")["no_inline"] == true else {
      throw Failure(message: "Legacy application preference missing after deployment")
    }
    config.close()
    try FileManager.default.removeItem(at: target)
    RimePreferences.deployDesktopConfig(rime)
    guard !FileManager.default.fileExists(atPath: target.path) else {
      throw Failure(message: "Legacy customization imported again after reset")
    }
  }
}
