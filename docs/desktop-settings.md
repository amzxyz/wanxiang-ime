# 万象桌面输入法配置

Windows、macOS 和 Linux 安装包都使用前端仓库的 [wanxiang_ime.yaml](../shared/desktop/wanxiang_ime.yaml)。把修改写入用户目录的 `wanxiang_ime.custom.yaml`，然后重新部署。输入方案的 `wanxiang.custom.yaml` 继续管方案和词库。

## 只改一端

下面让三端默认使用莫兰迪绿，macOS 用 16 磅字并关闭面板快捷键，Linux 用 15 磅字，Windows 单独把窗口圆角设为 0。其他尺寸和颜色继续继承。

```yaml
patch:
  style/color_scheme: capsule_morandi
  style/color_scheme_dark: capsule_pine
  style/layout_type: horizontal
  style/auxiliary_alignment: end
  platform/macos/style/font_point: 16
  platform/macos/style/panel_shortcuts: false
  platform/linux/style/font_point: 15
  platform/windows/style/layout/corner_radius: 0
  app_options/windows/code.exe/ascii_mode: true
  app_options/macos/com.apple.Terminal/no_inline: true
  app_options/linux/org.example.Editor/ascii_mode: true
```

- 选择配色时先看本平台的 `style/color_scheme`，缺省时使用公共选择。Windows 和 macOS 可以单独选择深色配色。Linux 万象面板使用当前选中的一套配色。
- 同一字段按公共 `style`、选中主题的 `style`、`platform/<系统>/style`、个人设置依次覆盖。保留 `false` 和 `0`。删除对应覆盖即可恢复继承。如果主题里已经指定字号，只修改公共字号不会改变这个主题。
- 横竖排只用 `style/layout_type`。三端支持 `horizontal`（横排）和 `vertical`（竖排）。Windows 和 macOS 还支持 `vertical_text`（文字竖排）。三种值均可追加 `+fullscreen`，例如 `horizontal+fullscreen`。Linux 忽略全屏后缀，将文字竖排显示为竖排列表。
- `style/vertical_width_percent` 控制竖排列表最小宽度，范围 100–200。辅助候选设为 `end` 时靠右，设为 `follow` 时跟随编码。Linux 设置页显示像素，写入时按 96 DPI 换算为磅。
- 应用偏好按平台放在 `app_options` 下。Windows 匹配程序文件名，macOS 匹配 bundle ID，Linux 匹配 Fcitx 提供的程序标识。

## 共享主题

```yaml
patch:
  preset_color_schemes/my_green:
    name: 青绿
    color_format: abgr
    back_color: 0xfdfefd
    candidate_text_color: 0x2f351e
    comment_text_color: 0x636c52
    hilited_candidate_back_color: 0xe8eedc
    hilited_candidate_text_color: 0x2f351e
    hilited_label_color: 0x525e38
    hilited_mark_color: 0x627519
    style:
      font_point: 13
      layout:
        corner_radius: 11
        round_corner: 7
  style/color_scheme: my_green
```

两个例子合用时只保留一个 `patch`，每个路径写一次。可以把同一份自定义文件放到多台设备。各平台的字体、阴影、透明效果由本机渲染器处理。`native` 只供 macOS 使用。Linux 的设置列表来自打包时的预设，新增主题可以通过 ID 指定。选择 Fcitx 系统候选窗时，外观由系统或应用控制。

## 升级

Linux 直接使用统一配置，不导入原 Fcitx 插件中的面板选项。

升级后首次部署时，Windows 导入用户目录下的 `weasel.custom.yaml`，macOS 导入 `squirrel.custom.yaml`。原文件和输入方案的 `wanxiang.custom.yaml` 保持不变。已有 `wanxiang_ime.custom.yaml` 时保留新文件，不自动合并。不同电脑上的旧配置可分别迁移后按平台手动合并。

成功处理后，用户目录中的 `.wanxiang-ime-migrated-<平台>-v1` 标记可防止恢复默认或清空 build 后再次导入。旧文件解析失败时继续部署，不写标记。修正旧文件后重新部署即可重试，前提是尚未创建新配置。
