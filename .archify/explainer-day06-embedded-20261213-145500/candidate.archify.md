# Linux 嵌入式应用层到底写什么？ {#day06-embedded}

Linux 嵌入式应用开发不是从零写驱动，而是**把设备当文件描述符来管**，直接复用你已有的 Linux C++ 系统底座。

- 嵌入式按算力分两层：MCU 跑 RTOS 管引脚，MPU 跑嵌入式 Linux 跑 C++ 应用服务。
- 内核驱动把串口硬件封装成 `/dev/tty*` 字符设备，应用层用 `open`、`termios` 和 `epoll` 读写字节流。
- 串口和 TCP 一样没有消息边界，必须靠增量缓冲拆包、校验和与超时看门狗兜底。
- 宿主机 `x86_64` 可交叉编译出 ARM64 程序，并在 QEMU 用户态验证架构和纯软件逻辑。

@answer scope="Day 6 · 嵌入式 Linux · PTY 仿真 · ARM64"
@meta locale=zh-CN

## 嵌入式软件怎么分层，你的技能落在哪一层？ {#layers}

嵌入式不是单一岗位，不同层级的知识体系差异极大。你已有的 Linux 网络与多线程积累，主要对应中间的 MPU 应用层。

| 维度 | MCU 与 RTOS | MPU 嵌入式 Linux 应用层 | Linux 内核驱动与 BSP |
| --- | --- | --- | --- |
| 代表平台 | `STM32`、`ESP32`、`FreeRTOS` | `RK3588`、树莓派、车载/机器人主控 | `Bootloader`、设备树 `DTB`、内核模块 |
| 核心工作 | 寄存器、引脚中断、硬实时控制 | C++ 守护服务、串口/总线协议、并发调度 {good:高度复用} | 芯片适配、`DMA` 与中断底半部 {caution:门槛另起炉灶} |
| 典型岗位 | 单片机与底层控制工程师 | 嵌入式 Linux 应用、机器人系统软件 {good:今天重点} | BSP 与驱动开发工程师 |

## 虚拟串口服务的数据流怎么跑？ {#service-arch}

@architecture id=embedded-arch title="Day 6 虚拟设备管理服务架构"
| role external | 模拟下位机 |
| role messagebus | 内核通信通道 |
| role backend | C++ 设备服务 |
| role frontend | 本地控制客户端 |
| sim | 虚拟设备模拟器 | external |
| ptmx | PTY 主端 /dev/ptmx | messagebus |
| pts | PTY 从端 /dev/pts/N | messagebus |
| svc | 设备管理服务 | backend |
| uds | 本地控制套接字 | messagebus |
| ctl | devctl 查询工具 | frontend |
| sim > ptmx | 周期写帧 | |
| ptmx > pts | Raw 字节流透传 | emphasis |
| pts > svc | epoll 可读 | emphasis |
| ctl > uds | 发送 STATUS | |
| uds > svc | 同环响应 | |

@steps id=arch-steps
| s1 | 虚拟设备模拟器 | 按设定频率写入带 XOR 校验的帧，支持拆包、粘包、坏校验和静默冻结注入。 | embedded-arch | sim |
| s2 | PTY 主端 /dev/ptmx | 调用 `posix_openpt` 创建伪终端主端，把模拟字节喂进内核串口通道。 | embedded-arch | ptmx |
| s3 | PTY 从端 /dev/pts/N | 用 `cfmakeraw` 关闭回显与换行改写，以非阻塞字节流交给应用层读取。 | embedded-arch | pts |
| s4 | 设备管理服务 | 单线程 `epoll` 同时管串口、`timerfd` 看门狗和 UDS 监听，拆帧校验并维护状态机。 | embedded-arch | svc |
| s5 | devctl 查询工具 | 连接 `/tmp` 下的 Unix Domain Socket，拉取设备当前状态、有效帧数与错帧统计。 | embedded-arch | ctl |

## 串口设备访问和 Netlib 网络服务差在哪？ {#vs-netlib}

在 Linux 里“一切皆文件”，串口和 TCP 套接字共用一套 `epoll` 事件循环，差别集中在配置和断连语义。

| 维度 | `Netlib` TCP 服务 | 嵌入式串口服务 |
| --- | --- | --- |
| 内核对象 | TCP Socket `fd` | 字符设备 `fd`（`/dev/tty*` 或 `/dev/pts/N`） |
| 关键配置 | `setsockopt` 与 `O_NONBLOCK` | `termios` 调 `cfmakeraw` 关回显和行缓冲 {caution:易踩坑} |
| 字节流特征 | 粘包、半包，靠增量 `Buffer` 切分 | 同样粘包、半包，额外加校验和防线噪 {good:直接复用} |
| 断连检测 | `read` 返回 `0` 或对端 `RST` | 拔线触发 `POLLHUP`，下位机卡死只能靠心跳超时 {caution:必配看门狗} |
| 并发循环 | `epoll` 加 `timerfd` | `epoll` 加 `timerfd` 与 Unix Domain Socket {good:同一套底座} |

## PTY 与 QEMU 能验证什么，不能替代什么？ {#sim-boundary}

没有开发板时，软件仿真只能覆盖协议和系统调用层，不能掩盖硬件联调的空白。

| 验证维度 | PTY 与 QEMU 仿真 | 真实开发板联调 |
| --- | --- | --- |
| 帧协议与容错 | 拆包、粘包、坏校验、超时恢复 {good:可完整验证} | 同上，但故障由真实线噪随机触发 |
| 事件循环与控制面 | 非阻塞 `epoll`、UDS 查询、优雅退出 {good:可完整验证} | 需额外验证 `systemd` 拉起与异常掉电 |
| ARM64 交叉产物 | 校验 ELF 架构、动态库路径与纯软件逻辑 {good:可验证} | 实测芯片外设、缓存与真实吞吐 |
| 电气与总线时序 | 无波特率漂移、RS485 半双工与 DMA 中断 {bad:仿真盲区} | 必须借助示波器、逻辑分析仪与真机排查 |

@callout level=warning title="划清仿真边界"
| PTY 绕过了真实串口芯片与物理电平，不会出现波特率偏差、干扰误码或硬件流控阻塞。 |
| 今天的实验只验证 Linux 应用层协议解析、看门狗容错、本地控制面与 ARM64 交叉编译链路。 |

## 今天要做的四个可观察实验 {#experiments}

- [ ] 实验 A（拆包、粘包与坏帧）：开启故障注入，确认服务准确拼帧并丢弃校验失败的脏数据。
- [ ] 实验 B（静默超时与断连）：冻结或关闭模拟器，观察服务在 2 秒时转入 `TIMEOUT` 或识别 `POLLHUP` 且不空转 CPU。
- [ ] 实验 C（UDS 控制面查询）：用 `devctl` 连 `/tmp` 下的本地套接字，实时读取状态、温度电压与错帧计数。
- [ ] 实验 D（ARM64 交叉编译）：用 `aarch64-linux-gnu-g++` 编出 ARM64 二进制，用 `file` 核验并在 `qemu-aarch64` 跑通协议自测。
