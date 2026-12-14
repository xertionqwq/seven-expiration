# Day 6：Linux 嵌入式应用软件（虚拟串口设备管理服务）

在无物理开发板与真实串口硬件条件下，使用 WSL2 Ubuntu（Linux PTY `/dev/ptmx` + `termios` Raw 模式 + 单线程 `epoll`/`timerfd` + Unix Domain Socket + ARM64 交叉编译 & `qemu-aarch64`）验证嵌入式 Linux 应用层的核心工程模式与软件仿真边界。

## 组件结构

- `src/unique_fd.hpp`：POSIX 文件描述符 RAII 封装
- `src/frame_parser.hpp`：NMEA 风格串口帧协议 `$DEV,seq=<n>,temp=<f>,volt=<f>*<HEX2>\n`、XOR 校验与增量字节流拆帧器
- `src/protocol_selftest.cpp`：覆盖正常帧、逐字节半包、多帧粘包、坏校验、垃圾前缀重同步与超长脏数据内存上限的自测程序（同时用于 ARM64 + QEMU 验证）
- `src/virtual_device_sim.cpp`：PTY 主端虚拟下位机模拟器，支持故障注入与静默冻结
- `src/device_manager_svc.cpp`：单线程 `epoll` 设备管理服务（串口 Raw 非阻塞读 + `timerfd` 看门狗 + `/tmp` UDS 控制查询）
- `src/devctl.cpp`：Unix Domain Socket 实时状态查询客户端

## 构建（WSL2 本地目录）

```bash
cmake -S /mnt/c/Users/xertion/Desktop/expiration/day06-embedded-linux \
      -B ~/embedded_builds/day06 -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build ~/embedded_builds/day06
~/embedded_builds/day06/protocol_selftest
```

## 一键运行实验

```bash
# 实验 A（拆包/粘包/坏帧）、实验 B1+C（静默超时/自愈 + UDS 查询）、实验 B2（强杀断连 + 零 CPU 空转）
bash /mnt/c/Users/xertion/Desktop/expiration/day06-embedded-linux/scripts/run_experiments.sh all

# 单独运行某一项：A | B1 | B2
bash /mnt/c/Users/xertion/Desktop/expiration/day06-embedded-linux/scripts/run_experiments.sh A

# 实验 D：ARM64 交叉编译 + file/readelf 架构核验 + qemu-aarch64 运行
bash /mnt/c/Users/xertion/Desktop/expiration/day06-embedded-linux/scripts/cross_verify_arm64.sh
```

## 手动多终端体验（推荐亲自敲一次）

```bash
# 终端 1：启动虚拟下位机（开启故障注入）
~/embedded_builds/day06/virtual_device_sim --rate-hz 5 --inject-faults

# 终端 2：接入模拟串口并开启服务（注意 UDS 必须在 /tmp 下，不能放 /mnt/c）
~/embedded_builds/day06/device_manager_svc --pts-file /tmp/day06_sim.pts --timeout-ms 2000

# 终端 3：实时查询状态（再回到终端 1 按 Ctrl+C，再查一次看状态变 DISCONNECTED）
~/embedded_builds/day06/devctl --sock /tmp/day06_devmgr.sock --cmd STATUS
```

## 物理串口联调模式（实验 E：双 CH340G USB-TTL）

将两块 CH340G 仅连接 `TXD↔RXD`、`RXD↔TXD`、`GND↔GND`（严禁互连电源引脚），经 `usbipd-win` 透传进 WSL2 挂载为 `/dev/ttyUSB0` 与 `/dev/ttyUSB1` 后，同一份代码即可切换为真实硬件链路：

```bash
# 终端 1（发端）：
~/embedded_builds/day06/virtual_device_sim --device /dev/ttyUSB0 --baud 115200 --rate-hz 5

# 终端 2（收端，可改 --baud 9600 实测真实波特率失配乱码）：
~/embedded_builds/day06/device_manager_svc --device /dev/ttyUSB1 --baud 115200 --timeout-ms 2000
```

## 仿真边界说明

- **可验证**：POSIX 字符设备 Raw 模式（注意 `O_NONBLOCK` 下须保持 `VMIN=1, VTIME=0`，否则 Linux `n_tty` 读空会返回 `0` 误判 EOF）、字节流半包/粘包/校验/重同步、单线程 `epoll` + `timerfd` 看门狗、PTY 主端关闭的 `EPOLLHUP/EIO` 断连防忙等、`AF_UNIX` 控制面、ARM64 交叉编译 ABI 与用户态逻辑。
- **不可替代真机联调**：真实物理波特率失配、USB-UART 端点分包（如 CH340G 32B 包长）、远端掉电本地无 `EPOLLHUP`、电气噪声误码、RS485 半双工切换、DMA 中断延迟与内核驱动适配。
