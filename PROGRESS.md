# 探索周进度跟踪

- **当前日期**：2026-12-12（Day 5 已收尾 → 准备进入 Day 6）
- **当前阶段**：Day 6 — Linux 嵌入式应用软件（PTY 模拟串口设备服务 + 可选 ARM64 交叉编译与 QEMU）（待启动）
- **状态**：Day 5（音视频多线程流水线、有界阻塞队列、背压内存控制与下游异常逆向传播）代码实现、实验 A–E 定量验证、复盘笔记、广度卡片、OpenSpec 归档与 Git 推送全部完成

## 每日进度总览

| 天数 | 方向 | 实践状态 | 每日记录 | 备注 |
|---|---|---|---|---|
| Day 1 | Qt 客户端 | **已完成** | [notes/daily/day01.md](notes/daily/day01.md) | 完成异步任务 Demo、实验 A/B（10ms 延迟雪崩 vs 50ms 批量）、广度卡片与复盘 |
| Day 2 | ROS 2 基础 | **已完成** | [notes/daily/day02.md](notes/daily/day02.md) | 完成 3 节点标准消息通信、CLI 观测、热调频、断连恢复与 WSL2 Fast DDS `LARGE_DATA` 排障 |
| Day 3 | ROS 2 性能 | **已完成** | [notes/daily/day03.md](notes/daily/day03.md) | 完成实验 A（10/100/1000Hz 与 256KB）、实验 B（`d=1` vs `d=100` 4秒泄洪 & QoS 不兼容）、实验 C（`single`/`multi_default`/`multi_isolated` 延迟暴降 100 倍） |
| Day 4 | FFmpeg 基础 | **已完成** | [notes/daily/day04.md](notes/daily/day04.md) | 完成 FFmpeg 8.0.1 RAII 解封装解码、实验 A（103.6× 压缩比与 1T vs 4T 3.18×提速+缓冲权衡）、实验 B（B帧重排/`--no-drain` 丢 2 帧/零 B 帧码率+50%）、实验 C（RGB24 PPM 视觉验证） |
| Day 5 | 媒体流水线 | **已完成** | [notes/daily/day05.md](notes/daily/day05.md) | 完成 `BoundedQueue` 三级流水线、实验 A（`work=0` 略慢 vs `work=2` 1.79×提速）、实验 B/C（有界 `58 MiB` vs 无界 `392 MiB` 同耗时省 334 MiB）、实验 D/E（EOF 零丢帧 & `--fail-at 30` 0.3ms 逆向解套零死锁） |
| Day 6 | Linux 嵌入式 | 待启动（环境就绪） | 待创建 `notes/daily/day06.md` | `/dev/ptmx` + `aarch64-linux-gnu-g++` + `qemu-aarch64` 已验证 |
| Day 7 | 复盘与决策 | 未开始 | — | `archify` + Chrome 就绪 |

## 已完成事项

- [x] 检查工作区与全环境实测验收（Windows Qt 6.8.3 + MSVC 2022；WSL2 ROS 2 Lyrical / FFmpeg 8.0.1 / ARM64 QEMU）
- [x] 初始化 SHA-256 Git 仓库并绑定远程 `https://github.com/xertionqwq/seven-expiration.git`
- [x] 初始化 OpenSpec 与 Archify 可视化协作流程
- [x] 完成 Day 1（Qt 客户端）：核心概念图解、`day01-qt/` 异步任务 Demo、实验 A/B、复盘、广度卡片与归档推送
- [x] 完成 Day 2（ROS 2 基础）：核心架构图解、`day02-ros2-basics/` 3 节点通信包、实验 A/B、复盘、广度卡片、归档并推送
- [x] 完成 Day 3（ROS 2 性能）：QoS 与 Executor 交互图解、`day03-ros2-performance/` 压测包、实验 A/B/C 定量实测、复盘、广度卡片、归档并推送
- [x] 完成 Day 4（FFmpeg 基础）：解封装解码与 Drain 交互图解、`day04-ffmpeg/` RAII 解码器、实验 A/B/C 实测与 PPM 视觉闭环、复盘、广度卡片、归档并推送
- [x] 完成 Day 5（媒体流水线）：背压与停机交互图解、`day05-media-pipeline/` 三级流水线、实验 A–E 定量验证（含 `--fail-at 30` 异常逆传）、[notes/daily/day05.md](notes/daily/day05.md)、[notes/technology-map.md](notes/technology-map.md) Day 5 广度卡片、归档并推送

## 当前阻塞 / 待确认项

- 无阻塞，准备进入 Day 6（Linux 嵌入式应用软件：PTY 虚拟串口设备管理服务 + 可选 UDS 状态查询与 ARM64 QEMU 交叉编译验证）。

## 下一步行动

1. 启动 Day 6：图解嵌入式 Linux 分层（MCU/RTOS vs Embedded Linux/MPU、设备驱动 vs 应用层 `termios`/PTY、交叉编译与 QEMU 边界），用 OpenSpec 对齐模拟设备管理服务并在 WSL2 开展串口协议、超时断连与可选 ARM64 交叉验证。
