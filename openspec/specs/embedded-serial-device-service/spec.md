# embedded-serial-device-service Specification

## Purpose

验证 Linux 嵌入式应用层通过 POSIX PTY 虚拟串口（及兼容真实物理串口 `/dev/ttyUSB*`）、单线程 `epoll` + `timerfd` 看门狗、增量帧协议解析、Unix Domain Socket 本地控制面以及 ARM64 交叉编译 + QEMU 的完整工程闭环与仿真边界。

## Requirements

### Requirement: PTY 虚拟串口与原始模式通信
系统 MUST 通过 POSIX PTY（`/dev/ptmx` → `/dev/pts/N`）在无物理串口硬件条件下建立本地字符设备通信通道，且两端 MUST 使用 `termios` 的 `cfmakeraw` 关闭规范行缓冲与回显，避免控制字节被内核行规程改写。

#### Scenario: 虚拟设备启动并发布从端路径
- **WHEN** 启动 `virtual_device_sim`（可选指定 `--pts-file /tmp/day06_sim.pts`）
- **THEN** 程序打开 `/dev/ptmx`、执行 `grantpt`/`unlockpt`、配置 Raw `termios`，并将 `/dev/pts/N` 路径输出到标准输出与指定路径文件

#### Scenario: 服务以非阻塞原始模式接入串口
- **WHEN** `device_manager_svc` 以 `O_RDWR | O_NOCTTY | O_NONBLOCK` 打开目标 `/dev/pts/N` 并应用 `cfmakeraw`
- **THEN** 服务可非阻塞读取来自模拟器的原始字节流，不产生回显环路，且不占用控制终端

### Requirement: 增量字节流拆帧与 XOR 校验
`device_manager_svc` MUST 对非阻塞 `read()` 收到的字节流做增量缓冲拆帧，按协议格式 `$DEV,seq=<n>,temp=<f>,volt=<f>*<XX>\n` 解析并核验两字节十六进制 XOR 校验和。

#### Scenario: 实验 A — 正常帧、半包拆写、粘包合并与坏校验过滤
- **WHEN** `virtual_device_sim` 开启故障注入（分片拆写、连续粘包合并写入、周期注入错误校验帧）
- **THEN** `device_manager_svc` MUST 正确重组所有合法分片帧与粘包帧并递增 `valid_frames` 计数，同时丢弃校验失败或格式非法的帧并递增 `bad_frames` 计数，且不崩溃或丢失后续合法帧同步

### Requirement: 看门狗超时与对端断连处理
`device_manager_svc` MUST 在单线程 `epoll` 循环中挂载 `timerfd` 看门狗定时器，监测设备静默超时与串口挂断（`EPOLLHUP` / `read == 0`），并避免任何忙等空转 CPU 行为。

#### Scenario: 实验 B1 — 设备静默冻结触发超时与自动恢复
- **WHEN** 模拟器在运行中途暂停发送超过配置的 `--timeout-ms`（默认 `2000 ms`）
- **THEN** 服务 MUST 在超时窗口内将状态从 `ONLINE` 切为 `TIMEOUT` 并输出状态跃迁日志；若模拟器恢复发送有效帧，服务 MUST 自动恢复为 `ONLINE`

#### Scenario: 实验 B2 — 模拟器进程退出触发断连保护
- **WHEN** `virtual_device_sim` 进程退出关闭 PTY 主端
- **THEN** `device_manager_svc` MUST 识别 `EPOLLHUP` 或 `EOF`，立即将串口 `fd` 从 `epoll` 移除并将状态切为 `DISCONNECTED`（禁止反复触发可读/挂断死循环导致 CPU 飙升），服务进程继续响应控制查询与信号优雅退出

### Requirement: 本地 Unix Domain Socket 状态查询
`device_manager_svc` MUST 在同一 `epoll` 事件循环内监听 `/tmp/` 下的 `AF_UNIX` 流式套接字（默认 `/tmp/day06_devmgr.sock`），供 `devctl` 实时查询当前设备状态与统计信息。

#### Scenario: 实验 C — 并发读取实时设备状态
- **WHEN** 服务运行期间执行 `devctl --sock /tmp/day06_devmgr.sock`
- **THEN** `devctl` MUST 收到包含设备状态（`ONLINE`/`TIMEOUT`/`DISCONNECTED`）、最近帧号、温度、电压、`valid_frames`、`bad_frames` 与 `timeout_events` 的单行结构化响应，且查询结束后服务正常清理客户端连接；服务退出时 MUST `unlink` 套接字文件

### Requirement: ARM64 交叉编译与 QEMU 用户态验证
项目 MUST 支持在 WSL2 `x86_64` 宿主机使用 `aarch64-linux-gnu-g++` 交叉编译核心协议解析与自测程序（及服务二进制），并在 `qemu-aarch64` 下执行验证。

#### Scenario: 实验 D — 交叉编译产物架构核验与 QEMU 执行
- **WHEN** 使用 `aarch64-linux-gnu-g++` 编译 `protocol_selftest` 与 `device_manager_svc`（输出至 `~/embedded_builds/day06-arm64/`）
- **THEN** `file` 命令 MUST 报告 `ELF 64-bit LSB ... ARM aarch64`，且 `qemu-aarch64 -L /usr/aarch64-linux-gnu` 运行 `protocol_selftest` MUST 全部用例通过并返回退出码 `0`
