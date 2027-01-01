# 万象拼音跨端 WebDAV 同步

## 首次设置

所有设备填写同一个 WebDAV 目录，例如 `home/rime-sync`。每台设备使用独立同步 ID，例如 `office-pc` 和 `phone`。切换服务器或账号后重新填写密码。先测试目录能否读取，再保存并启动一次同步。测试连接不创建目录。首次同步前可先在服务器上建好目录。

桌面端托盘和用户词管理页的普通同步只运行本地 EVO 同步。要访问服务器，在 WebDAV 页面启动同步或开启定时任务。Linux 的 `wanxiang-settings --sync` 只同步本地，`--webdav-sync` 使用已启用的服务器配置。Android 在 WebDAV 页面单独发起手动任务。

## 快照和冲突

EVO 先同步本地用户词库。网络阶段只处理同步根目录下的 `设备 ID/词典名.userdb.tsv`，跳过临时快照、隐藏文件、配置和模型。下载完成后再由 EVO 合并。复制到本地的快照只在相应词典可用时参与合并。

Android 测试连接时会检查返回的目录是否与设置一致。下载只接受完整的 HTTP 200 响应。若服务器提供了文件长度，或列表和下载响应都提供了 ETag，客户端会在替换本地快照前核对相应信息。校验失败时保留原文件。上传后核对远端版本，无法用强 ETag 确认时回读内容。验证通过后才记录成功。

| 快照状态 | 操作 |
| --- | --- |
| 仅一端存在 | 补齐另一端，删除不会传播 |
| 本地内容和远端版本均未改变 | 跳过，重新导出的相同内容不重复上传 |
| 只有本地内容改变 | 上传，已有远端文件须满足版本条件 |
| 只有远端改变 | 下载并校验，再替换本地副本 |
| 两端都变或首次遇到同名文件 | 比较修改时间，较新者优先，相同时间优先本地 |

下载到本机同步 ID 时，如果快照不同或本地缺失，保留本机数据并提示检查 ID。不同设备共用 ID 会造成冲突，不能把这项检查当作备份。保持设备时钟准确。服务器不提供可用版本信息时，应先检查 ETag 和 Last-Modified 支持。Linux 和 macOS 遇到两端数据不同且没有可靠修改时间的冲突时，会拒绝盲目覆盖。

一次同步可以同时有已完成和未完成项。先检查未完成原因，再重新执行。已完成的传输保存版本信息，无须清空同步历史。普通同步可以将已下载的快照重新交给 EVO 合并。

## 定时执行

桌面端按固定间隔或每天本地时间执行。保存时间和最近一次定时完成时间取较晚者作为起点。错过多个周期只补跑一次，输入中或维护中稍后重试。已实际执行并失败的任务会记录失败结果。手动同步不重置定时完成记录，重新保存配置会更新计时起点。

| 平台 | 调度和空闲判断 |
| --- | --- |
| Windows | 输入服务检查系统空闲和组字状态 |
| macOS | 应用定时器和唤醒事件，检查键鼠活动与组字状态 |
| Linux | Fcitx5 事件循环，检查经 Fcitx5 的按键活动与组字状态。桌面环境可能自行绘制界面 |
| Android | WorkManager 等待网络及系统调度，输入繁忙时延期，省电策略可能推迟任务 |

## 维护与回归

桌面端共享 [ChooseTransfer](../platforms/windows/include/WanxiangWebDavPlan.h) 和 [NextScheduledSync](../platforms/windows/include/WanxiangWebDavSchedule.h)。Android 使用 [WebDavSyncPlanner](../platforms/android/app/src/main/java/org/fcitx/fcitx5/android/data/webdav/WebDavSyncPlanner.kt) 处理相同的三方判断。修改策略时同步更新 [桌面回环测试](../shared/desktop/tests/test_desktop.py) 和 [Android 判断测试](../platforms/android/app/src/test/java/org/fcitx/fcitx5/android/data/webdav/WebDavSyncPlannerTest.kt)。

跨端手工验收应使用独立测试目录和两个同步 ID。分别检查首次上传、第二次无变化、另一台设备下载并合并、删除单边副本后补齐、传输中断后重试、同 ID 保护及休眠后的定时任务。不要使用真实用户词库制造冲突。
