# 构建与验证

## 设计

先确定应用结构。托盘只有一个图标，图标不表达设备位置和各自的电量进度。悬停窗口按物理设备逐行展示，可滚动，在鼠标移入面板后继续可见。采集线程每轮给窗口发送一份新列表，主线程只负责窗口、设置、托盘和颜色判断。查询之间等待 Windows 事件，设备变更、手动刷新、恢复和设置变更可以提前唤醒。常驻时没有浏览器、脚本解释器和循环启动的子进程。

基于上述需求，采用 C++17 和 Win32。Windows 原生 API 能直接访问托盘、注册表、HID 和蓝牙，构建时静态链接 MinGW 运行库，运行时只依赖系统组件。本次构建的未签名 x64 图形程序为 342016 字节，即 334 KiB。文件大小不能用来推算工作集、耗电或 CPU 占用，尚无 Windows 真机资源测量。

| 文件 | 职责 |
| --- | --- |
| `src/core.hpp` | 参数约束、连接状态筛选、同名设备区分、最低电量、报文验证、ATK/VXE NK BITMOUSE 报文生成与解析、两种耳机的流式解析 |
| `src/main.cpp` | 单实例、托盘菜单、工作线程、合并刷新、休眠恢复、设置和诊断 |
| `src/panel.cpp`、`src/art.hpp` | GDI 双缓冲面板、翻页、按 DPI 定位、固定双环及颜色 |
| `src/config.cpp` | 当前用户首选项、接收器别名、登录自启 |
| `src/bluetooth.cpp` | 设备容器和服务节点归并、连接状态、Windows 电量、GATT、耳机专用读取 |
| `src/hid.cpp` | 按 USB 父设备归组、检查报告描述符、读取声明的电量字段、受限型号的专用查询 |
| `res`、`tools/icon.cpp` | 中文对话框、清单、版本信息和独立绘制的应用图标 |

## 构建

在 Windows 的 MSYS2 UCRT64 终端中，安装 GNU Make 和 MinGW-w64 GCC 后进入本目录执行以下命令。日常使用程序无需这些工具。

```sh
pacman -S --needed make mingw-w64-ucrt-x86_64-gcc
make CROSS= all test windows-test
```

Linux 交叉编译使用 GNU Make、原生 g++ 和 x86_64-w64-mingw32 工具链，使用如下命令。

```sh
make -j4 all test out/windows-smoke.exe
```

若 Debian 环境已安装 MinGW-w64 POSIX 变体，可直接指定编译器运行以下命令。

```sh
make -j4 WINCXX=x86_64-w64-mingw32-g++-posix WINCC=x86_64-w64-mingw32-gcc-posix all test out/windows-smoke.exe
```

输出为 `out/WirelessTray.exe`。图标已随源码提供。需要重新生成时运行 `make icon`。可选的 `python3 tests/check_binary.py` 使用 pefile 检查成品结构。Windows CI 工作流在 `.github/workflows/windows.yml`，已提供配置，未在外部仓库触发。

## 本次验证记录

| 项目 | 结果 |
| --- | --- |
| Linux 原生核心测试 | 通过，1,702,607 项断言。覆盖阈值与读数边界、设备分类、K902Pro 有线 USB 过滤、NK NANO 接收器匹配、BITMOUSE 命令校验和回包解析、既有 HID 协议、耳机报文、随机字节和图标形状 |
| 地址与未定义行为检查 | 核心测试在 AddressSanitizer 和 UndefinedBehaviorSanitizer 下通过。未做 Windows 进程的内存泄漏测试 |
| x64 构建 | 本次执行环境没有 MinGW-w64 Windows 交叉编译器，因此未生成新的 Windows EXE；不得将压缩包中原 1.0.0 EXE 当作本次更新版本 |
| 成品静态检查 | 尚未执行；需在 Windows MSYS2 UCRT64 或安装 MinGW-w64 的 Linux 环境构建后检查 |
| Windows 桌面与外设 | 当前环境为 Linux，无法运行真实 Windows 托盘及蓝牙设备。VXE V3 PRO NK 需在用户设备上验收；K902Pro USB 过滤和协议解析已有核心单元测试 |

### 建议的 Windows 验收

1. 在不同缩放比例和浅深色任务栏下检查悬停、固定、翻页、关闭、退出和资源管理器重启恢复。可用 `make CROSS= windows-test` 单独验证本机对话框、图标、长列表、资源回收和 Esc。测试不会连接外设，也不会修改自启。
2. 插入 VXE V3 PRO NK 的 `373B:1216` 接收器，确认列表显示 ATK / VXE NK 鼠标，并将电量与 ATK HUB 的读数对照。再连接 K902Pro 蓝牙，确认只出现蓝牙设备；改用 USB 有线时，K902Pro 不应出现在无线设备列表中。
3. 把黄线设成与红线相等或更低，确认禁止保存。移动两条线跨过当前最低读数，确认图标按最低值整体变色。断开最低值的设备，刷新后确认不再影响图标。
4. 分别用两把键盘测试蓝牙与接收器。出现多个同名接收器时按插拔前后的变化命名。接收器未拔、外设已关机时不应把超时或空报文识别成 0%。部分接收器会保留旧值，此时需要用实际报文进一步判断。
5. 开启自启后注销并登录，确认单实例。关闭自启后重复操作。检查保存间隔和阈值是否仍有效。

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
