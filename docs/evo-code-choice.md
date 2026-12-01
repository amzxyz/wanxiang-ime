# EVO 编码选择对接

内核契约：[Prism 公共编码选择](https://github.com/amzxyz/librime-evo/blob/dev/docs/code_choice.zh-CN.md)。

Debug CI 每次 checkout librime-evo/main 的最新提交，固定 EVO Lua 与 EVO Octagram 插件版本，使用已校验 SDK
的 LevelDB、Marisa、yaml-cpp 依赖库（检查与 EVO gitlink 一致），从源码编译
当前核心、内嵌 LuaJIT 与 Octagram。旧 SDK 的 librime、Lua、OpenCC 静态库不参与 EVO 链接。
OpenCC 数据仍作为原有资源保留。SDK manifest 记录核心 commit/tree、插件 commit、
Android 构建适配及依赖来源。通过真实最终链接探针后，交给 Gradle localRimeSdkDir。
正式 Release 使用 `native/evo-release.lock.json` 锁定的 EVO 提交及两个插件提交；四 ABI 分别从源码编译并通过 `-PreleaseEvoSdkDir` 接入。CI 核对 SDK 来源、哈希、最终 APK 内的 EVO manifest 与实际链接输入，不允许旧内核回退。

JNI 仅从 get_code_choices 获取 label、replacement 和原始输入区间，复制后 free。
点击候选编码以当前快照的区间调用 select_code_choice，不创建影子输入；
所有选择由 EVO 自己验证。旧外部引擎缺少接口时不显示选项。
EVO Debug 和 Release 源码构建均要求头文件提供 `RIME_EVO_CODE_CHOICES`。

OrderedSpellingTabSdkTest 使用 build/dictionaries 下的 algebra，
覆盖严格子集收窄、非数字异长编码、相等集合不产生选项。
不再以空 tabs 为由跳过失败用例。CI 编译 instrumentation APK，
真机或模拟器运行需另行执行 `:direct-rime:connectedDebugAndroidTest`（现有内部 Gradle 模块名）。

Android LuaJIT 交叉编译只构建 `libluajit.a` 及 VM 对象，不构建独立 `luajit` 命令行程序；避免宿主机 strip 处理目标架构 ELF。CMake 脚本显式启用现代条件判断策略。

## 选择动作与界面边界

JNI action 4 的 Snapshot.handled 直接反映 select_code_choice 的返回值。无接口、越界或内核拒绝时返回 handled=false，仍读取并发布当前有效快照。Kotlin 的受保护选择入口仅在 ready && handled 时返回成功。负数标签 ID 不进入 JNI；原清除 action 7 的编号保留为拒绝操作，不再作为业务接口调用。

## 左侧拼音选择器

布局编辑器的「辅助选择栏」可选「左侧拼音选择器」，按当前布局的宽度百分比占用左侧空间。普通与分体排列共用该组件设置。内置九键和 14 键默认启用侧栏，底行保留全宽，符号键位于侧栏下方。原候选下拉继续提供编码筛选。

无输入时显示可滚动的符号列表，前四项默认为 `，`、`。`、`？`、`！`。符号列表可按布局编辑。组字时以引擎快照为准，显示返回的标签和顺序。没有返回选项时该列留空。点选共用下拉的 `postCandidateTabAction`，按原快照的会话、选项版本和编号校验。

万象 14／18 键的全拼投影可在左侧先选不带声调的音节，再按需选择声调。前端只在引擎返回同组编码时分层；其他方案和投影继续显示引擎返回的选项。

「输入与候选 → 候选栏样式 → 筛选器编码显示」可选「原始编码」或「转换后的编码」（默认）。原始编码使用内核返回的 `label`，例如 `ni9`；转换后的编码优先使用前端可生成的显示标签，例如 `nǐ`，没有转换时仍使用原始编码。显示方式不影响分层、选项顺序或实际提交的 `replacement`，下拉仍显示内核原有选项。

布局 JSON 在 `__meta__.aux_bar` 中保存 `position: "left"`、`size_percent` 以及 `code_choices: { "symbols": [...], "full_width_bottom_row": true }`。启用 `full_width_bottom_row` 时，选择器只占用底行上方的空间。外框使用按键主题的圆角、描边或阴影。颜色默认跟随符号功能键，可在主题的 `keyRoleColors` 中用 `role.code_choices.altKeyBackgroundColor`、`role.code_choices.altKeyTextColor` 和 `role.code_choices.keyShadowColor` 单独覆盖。
