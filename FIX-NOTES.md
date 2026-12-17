# 1.2.0 enhanced 修复候选版
- 修复 main.cpp 94 行 misleading-indentation，保留 -Werror。
- audio.cpp 清理未使用参数和潜在缩进警告，等待录音缓冲完成，使用 filesystem::path；移除 crypto 测试不需要的 audio.o 链接依赖。
- Windows 告警纳入移动设备，修复 0% 重复触发及红黄同时播放问题。
- Android 独立高优先级通知渠道、本机索引与远端索引分离、刷新显示、限制并发请求积压；实际心跳最长 120 秒，避免正常设置超过 8 分钟离线期限。
- Linux core tests: PASS 1702684 assertions；Java/C++ UDP interop: PASS（五槽、认证、重放与损坏检测）。
- 未运行 Windows 原生编译、Android SDK 打包及真机测试。此版本不是完整需求验收版。
- 尚待实现：电脑主动请求 Android 刷新及统一读取间隔协议；稳定设备 ID 和离线列表；每设备分别录制黄/红音频及独立开关；跨端音频同步；系统 Doze/OEM 后台限制真机验证。现有录音仍是本地共享录音，阈值沿用严格小于的原语义。Android 心跳上限 120 秒为临时保护策略。
