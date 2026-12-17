# WirelessTray 1.3.0 构建与验证

## 通信选择

目标是让三部手机、两台平板同时向一个 Windows 托盘程序提供电量。评估重点是跨系统的读取可行性、五台设备同时使用时的维护成本和后台运行限制。以下为实现依据与工程判断，未做真机耗电或时延对比。

| 项目 | Wi-Fi 局域网 | 蓝牙 |
| --- | --- | --- |
| 获取电量 | 每台设备通过 Android 标准电池接口读取本机电量 | 原程序优先使用 Windows 属性与 GATT。无法确认五个系统均把自身电量作为外设服务提供 |
| 多设备接入 | 一个电脑端口，五份独立配对信息。电脑可接网线 | 系统直接提供电量时接入简单。自建 BLE 服务还需要维护广播、连接、重连与权限 |
| 环境要求 | 需要同一可互访网络、地址配置和入站防火墙许可 | 无须同一网络，适合离开路由器时使用 |
| 能耗和后台限制 | 已连 Wi-Fi 时低频发送小包。休眠可延迟，前台服务使用常驻通知 | BLE 低频传输有节能潜力。自建安卓服务仍受系统后台策略影响 |

采用 Wi-Fi 单播和原生安卓应用。用户指定机型与对应配对码，避免依赖不同 ROM 的型号字符串或未公开接口。电脑端原有耳机、键盘、鼠标蓝牙和 HID 路径继续使用。

实现参考 [Android 电池状态](https://developer.android.com/training/monitoring-device-state/battery-monitoring)、[连接设备前台服务](https://developer.android.com/develop/background-work/services/fgs/service-types)、[Network.bindSocket](https://developer.android.com/reference/android/net/Network)、[蓝牙权限](https://developer.android.com/develop/connectivity/bluetooth/bt-permissions) 和 [Microsoft CNG 认证加密](https://learn.microsoft.com/en-us/windows/win32/api/bcrypt/ns-bcrypt-bcrypt_authenticated_cipher_mode_info)。

## 构建

所有命令的工作目录均为本文件所在的 source 目录。构建产物不会随源码提供。

### Windows x64

1. 将 MSYS2 安装到 C:\msys64，或将环境变量 MSYS2_ROOT 指向安装目录。在 UCRT64 终端执行下列命令。

~~~sh
pacman -S --needed make mingw-w64-ucrt-x86_64-gcc
make -j2 CROSS= all test windows-test
~~~

2. 也可以装好上述依赖后在 Windows 命令提示符使用 build.cmd windows。输出为 out/WirelessTray.exe。请先退出旧版本，再运行新程序。程序未签名。可选的 python tests/check_binary.py 需要 pefile。
3. Linux 原生测试执行 make test。若安装了 MinGW-w64 交叉工具链，可用 make -j4 all test out/windows-smoke.exe out/crypto-tests.exe。请在 Windows 上运行两个 Windows 测试程序。

### Android 8.0 及以上

1. 准备 JDK 17、Gradle 8.9、Android SDK Platform 35 和 Build Tools 34.0.0（AGP 8.7.3 默认版本）。设置 JAVA_HOME、ANDROID_HOME，并将 Java、Gradle 的 bin 目录加入 PATH。使用 Android Gradle Plugin 8.7.3，项目没有捆绑 Gradle Wrapper。首次构建需要访问 Google Maven、Gradle 插件仓库等依赖源。
2. 执行 gradle -p android :app:assembleDebug，或在 Windows 命令提示符执行 build.cmd android。两端开发环境均就绪时可以直接执行 build.cmd。
3. 输出为 android/app/build/outputs/apk/debug/app-debug.apk。用于本机测试的调试签名 APK 可安装到全部五台设备。使用不同签名重新构建后，旧 APK 可能无法直接覆盖安装。正式发布时应使用自己的发布签名并保管好密钥。
4. .github/workflows/windows.yml 提供两端独立的 CI 任务。启用时需将 source 的内容作为仓库根目录。未代为上传仓库或触发构建。

## 实现与数据

- src/main.cpp 将硬件原始快照与移动数据合并，再按设备标识加载名称、排序和区分重名。设置窗口使用稳定列表，保存后立刻重新生成显示快照。src/config.cpp 沿用旧版 Receivers 注册表子项以兼容原 USB 标识。蓝牙设备的键使用 BT- 前缀，移动设备使用 MOBILE-1 至 MOBILE-5。名称不会改变设备分类和硬件探测。
- src/bluetooth.cpp 与 src/hid.cpp 采集原始读数。src/panel.cpp 负责悬停窗口和图标。src/mobile.cpp 负责绑定选择、配对、注册表存取和 DPAPI。src/mobile.hpp 包含五个机型定义、有效期和数值校验。src/transport.cpp 为非阻塞 UDP 与加密收发，Windows 使用 CNG，Linux 互通测试使用 OpenSSL。
- android/app/src/main 包含设置界面、同步前台服务及 Java 报文实现。应用仅从可见界面启动同步，使用 connectedDevice 服务类型，选择 Wi-Fi 网络绑定 UDP 套接字。同步运行期间持有部分唤醒锁和 Wi-Fi 锁，以降低锁屏后 CPU/Wi-Fi 休眠造成的断连；这会增加耗电，厂商强制后台限制仍可能终止服务。目标 API 35，提升目标版本时请重新核对前台服务与局域网权限要求。
- 接收默认关闭。启用时仅绑定所选私网 IPv4 的 UDP 47821。托盘线程每 500 毫秒处理最多 24 个数据包，地址绑定失败后间隔约 15 秒重试。退出时关闭套接字。接收状态独立于外设读取周期。
- 每个数据包 43 字节。前 5 字节为 ASCII 的 WT1R、WT1A、WT1S 或 WT1C 和一字节设备编号 1–5，作为 AES-GCM 的附加认证数据。其后依次为随机 12 字节 nonce、10 字节密文、16 字节认证标签。WT1R 是 Android 电量上报，明文为大端 Unix 毫秒时间戳 8 字节、电量 0–100 和充电标记 0/1；WT1A 使用新 nonce 回执相同明文。WT1C 由电脑发送，明文依次为控制版本 1、刷新标志、读取间隔秒数（4 字节大端）和 4 个保留零字节。WT1S 由电脑发送设备状态，明文依次为设备列表索引、7 字节设备标识哈希、电量 0–100 或 `0xff` 离线标记，以及状态位（bit 0 充电、bit 1 对本机隐藏）。设备标识哈希用于将移动端的逐设备设置绑定到稳定设备 ID，避免列表排序变化时设置串设备。配对码首位指定机型，其余 32 个十六进制字符表示 128 位随机密钥。
- 仅接受时间误差不超过 120 秒、当前接收会话内时间戳严格递增的数据。时间戳不跨重启持久化。配对码只应提供给对应设备。重新配对即撤销原密钥，设备显示名按机型编号保留。

## 验证范围

| 项目 | 本次结果 |
| --- | --- |
| Linux 原生核心测试 | 通过 1,702,684 项断言，含蓝牙、HID、别名、同名、五个机型、过期读数、最低电量和原有报文测试 |
| Java 与 C++ 互通 | 通过。JDK 运行 Android Protocol 报文代码，通过本地 UDP 回环验证五组 WT1R 上报、WT1A 加密回执、WT1C 读取间隔/立即刷新控制，以及 WT1S 设备状态和稳定设备标识哈希。测试使用模拟电量，未加载 Android 系统服务 |
| 内存与未定义行为 | 核心和通信测试的 ASan / UBSan 通过。运行环境不支持 LeakSanitizer，已关闭泄漏检查 |
| 资源与语法 | 检查 Android XML、布局 ID 和 Java 语法。未进行 Android SDK 编译与安装；Windows 控制台及录音设备未进行真机验证 |
| 平台验证 | 本环境无 MinGW-w64、Windows 桌面或 Android SDK。未生成 EXE、APK，未运行 Windows CNG、托盘、实际蓝牙或五台移动设备。各系统锁屏后台可靠性及 VXE V3 PRO NK 实机表现待测 |

在 Linux 安装 g++、OpenSSL 开发包、JDK 17 以上及 Python 3 后运行以下命令。

~~~sh
make test
python3 tests/interop.py
~~~

### 实机验收建议

1. 在 Windows 连接蓝牙与 2.4 GHz 外设。分别改名、设置相同名称、重启、清空还原，核对读数和类别。检查旧版右键入口已经移除，设置中可复制诊断，诊断内没有配对码或网络地址。
2. 依次为五台设备配对，对比每台系统电量和充电状态。锁屏至少 10 分钟，记录最近回执是否更新。关闭某台设备 Wi-Fi，确认 8 分钟后离线且不再影响最低值。重新联网后核对读数恢复。
3. 解除单台配对，检查原码失效且另外四台仍能上报。测试电脑休眠、切换网卡地址、停用和重新启用接收。手机端检查停止通知操作。
4. 核对 K902Pro 仅显示蓝牙连接，VXE V3 PRO NK 接收器的电量与厂商软件一致。检查阈值、自启、分页、颜色和 DPI 缩放。

## 协议边界与参考资料

原型项目的 Python 源码和图标未打包到本程序。此实现参考其行为和已公开的报文事实。下列项目和厂商文档是核对接口和协议字段的依据，设备固件可能存在差异。

- [marsuyone/mchose-battery-tray](https://github.com/marsuyone/mchose-battery-tray) 给出了桌面交互及迈从 A7、G87 的协议背景。
- [MyFinder 兼容表](https://github.com/wushuai0802/myfinder-device-battery/blob/main/docs/compatibility.md) 和[协议依据](https://github.com/wushuai0802/myfinder-device-battery/blob/main/engine/upstream-protocols.md) 记录了 VGN 蜻蜓 3 Pro 的 `391D:1A03` 接收器、FF01:0010 接口和 55 30 查询，以及共享 BY 键盘协议。裸协议偏移与带报告 ID 槽的 Windows 缓冲区相差一个字节。
- [RK 官方网页驱动](https://drive.rkgaming.com/) 将 R75PRO V2 映射到共享的 `3554:FA09`，型号值为 `0x03000524`。仅在匹配的 20 字节接口读取型号和电量。型号不明确时显示通用名称，避免把其他品牌误认成 RK。未将特征报告 06 的固定字段作为电量。
- [BatteryHub 的 SONiX 兼容记录](https://github.com/maoleng/Wireless-Device-Battery-Monitor) 列出了 `342D:E485` 和 `342D:E487` 候选接收器。限定 FF60:0061 接口、无编号双向 33 字节，并校验返回报文的字节和。
- [HaloBattery PR #350](https://github.com/HeyOkay/HaloBattery/pull/350) 记录了 `373B:1216` NK NANO 接收器的 BITMOUSE 通道：只在 `FF05:0001` collection 上使用 report `08`，64 字节 Windows HID 报告，命令 `07` 查询电量；命令 `0F` 单独查询充电状态。本程序只读取电量，不发送设置或固件命令。该 PR 的硬件验证设备为 VXE R1，VXE V3 PRO NK 的实机读数仍需用户确认。
- [OpenMouse mouse-protocol](https://github.com/OpenMouse-Project/mouse-protocol) 的 `src/bitmouse` 定义 BITMOUSE 帧格式；[HaloBattery PR #350 的报文样本和测试](https://github.com/HeyOkay/HaloBattery/pull/350/files) 提供 `373B:1216` 的请求/回包样本。该接收器被多个 ATK/VXE NK 型号共用，因此显示通用的 ATK/VXE NK 名称，不从 USB ID 猜测具体鼠标型号。
- [USB HID Usage Tables](https://www.usb.org/hid) 和 [Microsoft HID 报告解析](https://learn.microsoft.com/en-us/windows-hardware/drivers/hid/interpreting-hid-reports) 用于标准电量字段。只读取描述符声明的电量用途，按逻辑范围换算 Battery Strength，拒绝异常值。
- [Microsoft DevGetObjects](https://learn.microsoft.com/en-us/windows/win32/api/devquery/nf-devquery-devgetobjects)、[Windows 电池服务](https://learn.microsoft.com/en-us/windows-hardware/design/accessory-guidelines/bluetooth-accessory-guidelines/bluetooth-accessory-guidelines-battery-profiles-services)、[GATT 特征值](https://learn.microsoft.com/en-us/windows/win32/api/bluetoothleapis/nf-bluetoothleapis-bluetoothgattgetcharacteristicvalue)、[BatteryDeck](https://github.com/nmkha16/battery-deck) 用于设备容器、连接状态和蓝牙电量属性。标准电池服务为 180F，特征为 2A19。
- [vivo 同系列协议记录](https://github.com/Zhaoyi-ya/TWS-Pods-PC/blob/main/vivo/PROTOCOL.md) 的实测机型主要是 TWS 3e。程序仅尝试服务握手与电量查询，不执行设置命令。尚无法确认 TWS 3 本机对该协议的支持程度。
- [SaorCon](https://github.com/bosefirmware/SaorCon-Win-BT-QC35-NC700) 和 [QC35 实测报文](https://github.com/ncr/omarchy-headphones/blob/main/PROTOCOL.md) 提供了经典蓝牙通道和单字节电量响应依据。

为新接收器增加读取器时，应在已确认厂商协议后同时限定 VID/PID、HID 用途、报告 ID 和长度。将解析器和成功、休眠、截断、错误校验、命令回显样例放入核心测试，再验证实机。K902Pro 的 `05AC:0256` USB 有线接口不作为无线接收器；其蓝牙连接继续走 Bluetooth 设备路径。单凭设备名或外观无法确定协议。
