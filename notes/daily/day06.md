# Day 6 学习与实验记录：Linux 嵌入式应用软件（模拟 + CH340G 真串口设备服务）

- **日期**：2026-12-13 ~ 2026-12-14
- **探索方向**：Linux 嵌入式应用软件（字符设备 Raw I/O、`termios`、PTY 虚拟串口、单线程 `epoll`/`timerfd` 看门狗、Unix Domain Socket、ARM64 交叉编译 + QEMU、CH340G 双硬件真实物理 UART 联调）
- **投入环境**：WSL2 Ubuntu 26.04.1 LTS (`Linux 6.18.40-WSL2 x86_64`) + GCC 15.2.0 (`-O2 -std=c++17 -Wall -Wextra -Wpedantic`) + `aarch64-linux-gnu-g++ 15.2.0` + `qemu-aarch64 10.2.1` + 两块 WCH CH340G USB-to-TTL 模块（`usbipd-win` 透传，WSL2 内核原生 `ch341.ko` 驱动）

---

## 1. 新认识的技术概念（含精简记忆钩子）

- **MCU/RTOS vs MPU/嵌入式 Linux**：MCU（如 STM32 + FreeRTOS）抠寄存器、引脚中断与硬实时控制；MPU（如 RK3588 / 机器人或车载主控 Linux）是小型 Linux 主机，已有的 `epoll` + 多线程 C++ 系统编程正好落在 MPU **应用层服务**。
- **设备驱动 vs 应用层服务**：内核驱动配合设备树（DTB）和物理芯片打交道，把硬件抽象为 `/dev/tty*` 字符设备；应用层不直接碰引脚电压，而是像管 Socket 一样用 `open` / `read` / `write` / `epoll` 管理文件描述符。
- **`termios` 与 `cfmakeraw` + `VMIN=1`**：Linux 默认把终端当“交互命令行”（自动回显、行缓冲、换行改写）；串口设备通信必须调 `cfmakeraw` 切回纯字节流。更关键的是 **Linux `n_tty` 在 `VMIN=0, VTIME=0` 下读空缓冲会返回 `read()==0` 而非 `EAGAIN`**，必须配合 `O_NONBLOCK` 设 `VMIN=1, VTIME=0` 才不会把“暂时没字节”误判成 TCP EOF。
- **串口字节流 ≈ TCP 字节流（但断连语义完全不同）**：同样没有消息边界、需要增量缓冲拆帧与 XOR/CRC 校验；但物理串口远端断电或拔线**不会**给本地发 TCP `FIN/RST` 或 `EPOLLHUP`，应用层必须依赖 **`timerfd` 心跳看门狗** 兜底。
- **PTY 仿真 vs 真实物理串口边界**：`/dev/ptmx ↔ /dev/pts/N` 能完整验证协议拆帧、看门狗、断连防忙等与 UDS 控制面，但绕过了物理芯片；真实 CH340G 硬件会立刻暴露 **USB 端点包长自动拆包、波特率失配乱码、中途上电撞帧与远端断电无 `EPOLLHUP`** 等物理层现象。
- **ARM64 交叉编译 + QEMU 用户态**：在 `x86_64` 宿主机用 `aarch64-linux-gnu-g++` 生成 AArch64 ELF，再由 `qemu-aarch64 -L /usr/aarch64-linux-gnu` 做用户态指令翻译验证纯软件逻辑与 ABI，但不能替代开发板外设驱动与电气时序联调。

---

## 2. Demo 目标、结构与核心数据流

- **源码目录**：`day06-embedded-linux/`（本地编译产物外置至 `~/embedded_builds/day06/`，ARM64 产物外置至 `~/embedded_builds/day06-arm64/`，UDS 套接字位于 `/tmp/` 规避 `/mnt/c` DrvFs 限制）
- **核心文件**：
  - `src/unique_fd.hpp`：POSIX 文件描述符 RAII 封装。
  - `src/serial_util.hpp`：统一 Raw 8N1 `termios` 与波特率配置（`VMIN=1, VTIME=0`）。
  - `src/frame_parser.hpp`：NMEA 风格遥测帧 `$DEV,seq=<n>,temp=<f>,volt=<f>*<HEX2>\n`、XOR 校验、增量拆帧、行首噪声 `rfind('$')` 重同步与 `4096 B` 防溢出上限。
  - `src/virtual_device_sim.cpp`：支持默认 **PTY 主端模式**（`/dev/ptmx`）与 **真实物理串口发送模式**（`--device /dev/ttyUSB0 --baud 115200`），内置分片半包、双帧粘包、坏校验、行首噪声与静默冻结注入。
  - `src/device_manager_svc.cpp`：单线程 `epoll` 同时托管 `serial_fd`、`timerfd` 看门狗与 `/tmp` `AF_UNIX` 套接字；维护 `INIT → ONLINE ↔ TIMEOUT / DISCONNECTED` 状态机，断连时立即 `EPOLL_CTL_DEL` 防止 CPU 空转。
  - `src/devctl.cpp` & `src/protocol_selftest.cpp`：UDS 状态查询客户端 & 跨架构协议自测。
- **核心数据流**：
  ```text
  virtual_device_sim ─► PTY (/dev/ptmx→/dev/pts/N) 或 双 CH340G (/dev/ttyUSB0→/dev/ttyUSB1)
                              │
                              ▼ (O_NONBLOCK Raw read + epoll)
                      device_manager_svc ◄── timerfd (200ms 看门狗)
                              ▲
                              │ (/tmp/day06_devmgr.sock, AF_UNIX)
                           devctl (STATUS/PING)
  ```

---

## 3. 已完成功能

- [x] 实现零第三方依赖的 C++17 虚拟串口设备管理服务套件，GCC 15 `-Wall -Wextra -Wpedantic` 零告警编译通过。
- [x] 完成 **实验 A**（PTY 半包/粘包/坏校验/行首噪声故障注入，30/30 精确对账）。
- [x] 完成 **实验 B1 + C**（PTY 静默冻结触发 `ONLINE → TIMEOUT → ONLINE` 自愈 + 运行中 `devctl` 并发 UDS 查询）。
- [x] 完成 **实验 B2**（`SIGKILL` 强杀模拟器触发 `EPOLLHUP/EIO → DISCONNECTED`，实测摘除 `fd` 后零 CPU 空转）。
- [x] 完成 **实验 D**（`aarch64-linux-gnu-g++` 交叉编译、`file`/`readelf` 核验与 `qemu-aarch64` 6/6 自测全通）。
- [x] **额外完成实验 E（两块真实 CH340G USB-to-TTL 硬件对连）**：实测 `115200` 真串口通信、`115200 vs 9600` 波特率失配乱码、手拔 `TXD` 杜邦线超时自愈、中途上电撞帧重同步，以及手拔发端 USB 模块的物理层行为对照。

---

## 4. 实验环境、变量与实际结果

### 4.1 软件仿真与 ARM64 交叉编译（实验 A–D）

| 实验 | 变量 / 操作 | 关键实测结果 | 结论 |
|---|---|---|---|
| **实验 A（PTY 故障注入）** | `10Hz, count=30, --inject-faults`（5 分片 / 5 粘包对 / 5 坏校验 / 5 噪声前缀） | `SVC valid=30, bad_cs=5, malformed=5, overflows=0, bytes_read=1330`，结束事件 `events=0x19` | 合法帧 **30/30 零丢帧**，脏帧与噪声 100% 精准计数且不断帧同步 |
| **实验 B1 + C（静默超时 + UDS）** | `5Hz, timeout=1500ms, tick=200ms`，中途冻结 `3000ms` 并 3 次 `devctl STATUS` | `ONLINE (seq=5)` → `silent=1652ms` 切 `TIMEOUT (seq=8, timeouts=1)` → 恢复 `ONLINE (seq=14, recoveries=1)`；对账 `19/19` | 看门狗滞后 `152ms` 落入 `tick=200ms` 理论量化窗；单线程 `epoll` 同步响应串口与 UDS |
| **实验 B2（强杀断连防空转）** | `10Hz` 下 `kill -9` 强杀模拟器，服务保留运行 3 秒+ | 正常 `epoll_wakeups/s=15`（`10+5`）；断连 `events=0x19 -> DISCONNECTED` 后稳在 **`5, 5, 5`**；`devctl` 仍正常返回 `DISCONNECTED` | `EPOLL_CTL_DEL` 彻底阻断 `EPOLLHUP` 忙等空转，且服务不崩溃 |
| **实验 D（ARM64 + QEMU）** | `aarch64-linux-gnu-g++` 编译 `protocol_selftest` 与 `device_manager_svc` | `file`/`readelf` 确认 `ELF64 AArch64`；`qemu-aarch64` 实跑 `protocol_selftest` (`arch=aarch64, ptr_bits=64`) **6/6 PASS** | 验证宿主机→ARM64 交叉编译工具链与纯软件协议跨架构正确性 |

### 4.2 彩蛋实验 E：两块真实 CH340G USB-TTL 硬件对连（`/dev/ttyUSB0 ↔ /dev/ttyUSB1`，3.3V 共地）

| 子实验 | 物理操作 / 参数 | 实测日志数据 | PTY 演不出来的物理本质 |
|---|---|---|---|
| **E1-正常** | 发 `115200` / 收 `115200`，`5 Hz`（每帧 37 B） | `valid=88, bad_cs=0, malformed=0`，`bytes` 精准 `+185 B/s`，**`epoll_wakeups/s = 15`** | CH340G USB Full-Speed Bulk 端点包长上限 **32 B**，硬件自动把 37 B 帧拆成 `32+5` 两包（`5 timerfd + 5×2 = 15`），真硬件天然制造半包！ |
| **E1-失配** | 发 `115200` / 收故意 **`9600`** | `bytes` 每秒精准 **`+15 B/s`**（`33→48→63→...→183`），`valid=0`，`2199ms` 触发 `INIT -> TIMEOUT` | 波特率差 12 倍，`37 B / 12 ≈ 3 B/突发 × 5Hz = 15 B/s` 与硬件通信原理逐字节吻合；乱码不含 `\n`，靠看门狗拦截 |
| **E2-拔杜邦线** | 正常 `ONLINE` 下手拔 `TXD` 杜邦线，14 秒后插回 | `bytes` 停在 `1872`，无 `EPOLLHUP`，`2135ms` 切 `TIMEOUT`（`epoll_wakeups/s=5`）；插回秒变 `ONLINE (seq=2707, recoveries=1)` | 物理线松动不会给内核发断连事件，验证心跳看门狗的必要性 |
| **E3-撞帧+拔发端 USB** | 中途接入后手拔发端 `/dev/ttyUSB0` | 接入瞬间触发 `malformed=2` 随即锁住 `seq=3078`；拔掉发端 USB 后，发端停在 `seq=3127` 报 `EIO`，收端同样收不到 `EPOLLHUP`，`2047ms` 靠看门狗切 `TIMEOUT` | **关键架构认知**：对端设备断电/拔线在本地 UART 上与断线完全等价，只有拔掉本机串口芯片才会收 `EPOLLHUP` |

---

## 5. 遇到的问题与解决方法

1. **真实踩坑 — `VMIN=0, VTIME=0` 导致串口读完第 1 帧就误判 `DISCONNECTED`**：
   - *现象*：首轮运行 PTY 实验 A/B1/B2 全部在读完 `seq=1`（36 字节）后立刻打印 `STATE ONLINE -> DISCONNECTED (events=0x1)`。
   - *根因*：把 TCP Socket 的 `read()==0 即 EOF` 惯性套到了 Linux TTY 上；在 `VMIN=0, VTIME=0` 下，`n_tty` 读空缓冲区会直接返回 `0`（而非 `EAGAIN`），而事件掩码 `0x1` 仅有 `EPOLLIN`、并无 `EPOLLHUP`。
   - *解决*：在 `configure_raw_tty` 强制保持 `VMIN=1, VTIME=0`（配合 `O_NONBLOCK` 读空返回 `EAGAIN`），且 `read()==0` 仅在伴随 `EPOLLHUP | EPOLLERR` 时判断连；复测全部恢复正常（真断连 `events=0x19`）。
2. **真硬件暴露的发送端错误循环问题**：
   - *现象*：拔掉 `/dev/ttyUSB0` 后 `virtual_device_sim` 持续在循环内重复打印 `[SIM] write error: Input/output error`（`EIO`）未主动退出/退避。
   - *启示*：属于纯软件 PTY 很难提前暴露的真实外设异常分支；生产守护进程遇到 `EIO`/`ENODEV` 必须停止写循环、关闭旧 `fd` 并进入退避重探测流程。

---

## 6. 与已有知识体系的关联

- `device_manager_svc` 的单线程 `epoll + timerfd + 非阻塞读 + 增量 Buffer 拆帧` 与 `Netlib` Reactor 几乎同构；但本次亲身踩到的 `VMIN=0` / `EIO` / 无 `EPOLLHUP` 看门狗三连差异，清晰划出了“网络套接字”和“字符设备驱动”的语义边界。
- 校内本学期嵌入式课程与实验课（实验 1–8，虚拟机交叉编译后烧录/拷贝至板端运行）已提供了一定基础概念铺垫，因此今日概念本身心智负担可控。

---

## 7. 尚未理解 / 待验证的问题

- 嵌入式 Linux 应用层在 2027 暑期实习与 28 届秋招中的真实岗位数量、本科生投递门槛，以及“无长期开发板竞赛经历的纯软背景学生”的真实竞争力（需在 Day 7 结合真实 JD 样本客观核查）。

---

## 8. 真实兴趣与学习难度感受（如实记录）

- **心智负担与兴趣度**：因为学校本学期上过嵌入式课程及实验课（以虚拟机编译并烧录/拷贝到设备运行为主），今天涉及的常见嵌入式概念整体比较好理解，心智负担不算重；但纯软件去模拟硬件过程略显磨人、引入了额外折腾成本，**真实兴趣度一般，不过也不算排斥**。
- **对软硬件与求职竞争力的现实担忧**：
  - 无论纯软件还是和硬件打交道本身都不排斥；
  - 核心顾虑在于 **投入产出比与竞争起跑线**：额外引入实体开发板存在选型迷茫和“折腾半天做不出有深度项目”的风险；同时现在才开始玩板子相对偏晚（即便有 AI 辅助），在硬件实战与板端积累上很难卷过从大一就开始摸板子、打嵌入式竞赛的同学。

---

## 9. 后续若深耕该方向需补充的知识

- 设备守护与运维：设备热插拔自动重连（`udev` / `netlink` 监听 `/dev/ttyUSB*`）、`systemd` 服务托管与硬件 Watchdog (`/dev/watchdog`)、串口/CAN（`SocketCAN`）二进制协议与 CRC16。
- 平台与工程化：至少在一块主流 ARM Linux 板（如树莓派 / 香橙派 / RK3566 / RK3588）完成交叉编译部署、日志落盘与掉电安全、OTA 升级及基本外设（GPIO/I2C/SPI/V4L2）联调。
