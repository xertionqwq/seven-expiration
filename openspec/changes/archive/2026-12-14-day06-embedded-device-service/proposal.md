## Why

探索周进入 Day 6（Linux 嵌入式应用软件）。需在无物理开发板与串口硬件的前提下，验证嵌入式 Linux 应用层与已有 Linux C++ 系统编程底座的迁移关系，体验字符设备访问、串口字节流拆帧、看门狗超时容错、本地控制面与 ARM64 交叉编译链路，同时明确软件仿真的边界。

## What Changes

在 `day06-embedded-linux/` 新增一套零第三方依赖的 C++17 最小可运行闭环：
- **`virtual_device_sim`**：基于 `/dev/ptmx` 创建虚拟串口，周期发送带 XOR 校验的遥测帧，支持拆包、粘包、坏校验与静默冻结故障注入。
- **`device_manager_svc`**：单线程 `epoll` 统一监听 Raw 模式串口、`timerfd` 看门狗与 `/tmp` 下的 Unix Domain Socket，维护设备在线/超时/断连状态机。
- **`devctl` 与协议自测**：通过 UDS 实时查询服务状态；提供可被 `aarch64-linux-gnu-g++` 交叉编译并在 `qemu-aarch64` 运行的 ARM64 验证闭环。

### 非目标（Out of Scope）

- 不采购硬件开发板，不编写 Linux 内核驱动、设备树或中断处理程序。
- 不进行 Buildroot/Yocto 系统定制或真实硬件电气时序联调。
- 冻结 `Netlib` 与 `Tiny_KV`，仅做概念对照，不引入其源码。

## Capabilities

### New Capabilities
- `embedded-serial-device-service`: 基于 PTY 虚拟串口、单线程 `epoll` 事件循环、心跳看门狗、Unix Domain Socket 状态查询与 ARM64 交叉编译验证的嵌入式设备管理服务。

## Impact

- 新增目录 `day06-embedded-linux/`（CMake + C++17 源码 + 实验脚本）。
- 编译产物存放于 WSL2 本地 `~/embedded_builds/day06/`，UDS 与运行临时文件存放于 `/tmp/`（避免 `/mnt/c` DrvFs 对 `AF_UNIX` 套接字的兼容性问题）。
