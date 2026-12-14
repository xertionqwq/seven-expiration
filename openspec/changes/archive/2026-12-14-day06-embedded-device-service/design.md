## Context

- 目标环境：WSL2 Ubuntu 26.04 LTS（`x86_64`，GCC 15.2，CMake 4.2，Ninja 1.13，`/dev/ptmx` 可用，`aarch64-linux-gnu-g++ 15.2` + `qemu-aarch64 10.2.1` 已就绪）。
- 关键约束：总实践预算 150 分钟；零第三方依赖（仅 POSIX / Linux 系统调用与 C++17 标准库）；编译产物放 `~/embedded_builds/day06/`，Unix Domain Socket 放 `/tmp/`（规避 `/mnt/c` DrvFs 对 `AF_UNIX` 套接字的限制）。

## Goals / Non-Goals

**Goals:**
- 用最小可运行的三组件（`virtual_device_sim`、`device_manager_svc`、`devctl`）把 Linux 嵌入式应用层的核心模式——字符设备 Raw I/O、字节流帧协议、单线程 `epoll` 多路复用、看门狗状态机与本地 UDS 控制面——打通并量化验证。
- 用 ARM64 交叉编译 + `qemu-aarch64` 实操体验“宿主机编译、目标架构运行”的完整工具链，同时诚实标定纯软件仿真边界。

**Non-Goals:**
- 不写内核驱动/设备树/RTOS，不引入 Boost/libevent/Protobuf，不设计多设备插件框架，不改动已冻结的 `Netlib` 与 `Tiny_KV`。

## Decisions

### 1. 事件循环与线程模型：单线程 `epoll` + `timerfd` + `signalfd`（或原子标志）
- **决策**：`device_manager_svc` 采用单线程 `epoll_wait` 循环，统一监听四类事件：
  1. `serial_fd`（PTY 从端 `/dev/pts/N`，非阻塞读 + `EPOLLHUP/EPOLLERR` 断连检测）
  2. `timer_fd`（`CLOCK_MONOTONIC`，每 `200 ms` 周期触发，检查 `now - last_valid_rx_ms >= timeout_ms`）
  3. `uds_listen_fd`（`AF_UNIX` `SOCK_STREAM`，接受 `devctl` 短连接并立即回写当前状态快照后关闭）
  4. `SIGINT`/`SIGTERM` 通过 `sigaction` 设置 `volatile sig_atomic_t`（且 `epoll_wait` 被 `EINTR` 打断即优雅退出）
- **理由**：与用户熟悉的 `Netlib` Reactor 形成直接映射，零锁零竞态，且便于验证 `EPOLLHUP` 移除保护（避免拔线后忙等 100% CPU）。

### 2. 串口协议与增量拆帧：NMEA 风格 ASCII 帧 + XOR 校验
- **格式**：`$DEV,seq=<uint64>,temp=<float>,volt=<float>*<HEX2>\n`
  - 校验范围为 `$` 之后到 `*` 之前所有字节的按位异或（`uint8_t` 两位大写十六进制）。
- **解析器（纯函数模块 `frame_parser.hpp`）**：独立于 POSIX 串口 API，维护增量 `std::string` 缓冲区（上限 4096 字节防脏数据撑爆内存），同时作为 ARM64 交叉编译 `protocol_selftest` 的核心被测代码。
- **理由**：肉眼可读、日志直观看懂半包/粘包与坏帧丢弃过程，又覆盖了工业串口/GPS/NMEA 协议的真实校验与重同步逻辑。

### 3. 对象生命周期与资源清理
- 用轻量 `UniqueFd` RAII 包装所有 POSIX `fd`（串口、PTY 主端、`epoll_fd`、`timer_fd`、UDS `fd`），析构自动 `close()`。
- 启动绑定 UDS 前先 `unlink(sock_path)` 清理残留套接字，退出时再次 `unlink(sock_path)`。
- 收到 `EPOLLHUP` 或串口 `read() == 0` 时，先 `epoll_ctl(EPOLL_CTL_DEL)` 再关闭 `serial_fd`（置 `-1`），状态机置 `DISCONNECTED`，确保 `epoll_wait` 继续由 `timer_fd`/`uds_listen_fd` 低功耗阻塞等待。

### 4. ARM64 交叉编译验证设计
- 不改写 CMake 复杂度：用同一份纯标准库/POSIX 源码，通过单独的 `scripts/cross_verify_arm64.sh` 调用 `aarch64-linux-gnu-g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic` 分别编译 `protocol_selftest` 与 `device_manager_svc` 到 `~/embedded_builds/day06-arm64/`。
- 用 `file` 与 `readelf -h` 核验 `AArch64` ELF 头，再用 `qemu-aarch64 -L /usr/aarch64-linux-gnu` 运行 `protocol_selftest`（覆盖正常帧、逐字节拆包、多帧粘包、坏校验、缓冲区溢出恢复等用例）及 `device_manager_svc --help`。

## Risks / Trade-offs

- **仿真局限（已明确界定）**：PTY 无法验证物理波特率误差、电平噪声、RS485 收发切换时序或 DMA 中断延迟，将在 `notes/daily/day06.md` 中如实区分软件可验与硬件必需项。
- **WSL2 `/mnt/c` UDS 不可用**：强制默认 `--sock /tmp/day06_devmgr.sock`，在 README 和错误提示中明确提醒不得把 UDS 放到 `/mnt/c`。
