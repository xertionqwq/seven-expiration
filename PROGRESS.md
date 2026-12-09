# 探索周进度跟踪

- **当前日期**：2026-12-09（Day 2 已收尾 → 准备进入 Day 3）
- **当前阶段**：Day 3 — 机器人通信性能与回调调度实验（待启动）
- **状态**：Day 2（ROS 2 多节点通信）最小闭环、实验 A/B（CLI 观测 + 热调频 + 断连恢复）、排障记录、广度卡片、OpenSpec 归档与 Git 推送全部完成

## 每日进度总览

| 天数 | 方向 | 实践状态 | 每日记录 | 备注 |
|---|---|---|---|---|
| Day 1 | Qt 客户端 | **已完成** | [notes/daily/day01.md](notes/daily/day01.md) | 完成异步任务 Demo、实验 A/B（10ms 延迟雪崩 vs 50ms 批量）、广度卡片与复盘 |
| Day 2 | ROS 2 基础 | **已完成** | [notes/daily/day02.md](notes/daily/day02.md) | 完成 3 节点标准消息通信、CLI 观测、热调频、断连恢复与 WSL2 Fast DDS `LARGE_DATA` 排障 |
| Day 3 | ROS 2 性能 | 待启动（环境就绪） | 待创建 `notes/daily/day03.md` | 复用 ROS 2 Lyrical + `LARGE_DATA`，聚焦 QoS 与单/多线程 Executor + CallbackGroup |
| Day 4 | FFmpeg 基础 | 环境验收通过 | — | FFmpeg 8.0.1 C++ 编译链接运行 + `libx264` 已验证 |
| Day 5 | 媒体流水线 | 环境验收通过 | — | 同上 |
| Day 6 | Linux 嵌入式 | 环境验收通过 | — | `/dev/ptmx` + `aarch64-linux-gnu-g++` + `qemu-aarch64` 已验证 |
| Day 7 | 复盘与决策 | 未开始 | — | `archify` + Chrome 就绪 |

## 已完成事项

- [x] 检查工作区与全环境实测验收（Windows Qt 6.8.3 + MSVC 2022；WSL2 ROS 2 Lyrical / FFmpeg 8.0.1 / ARM64 QEMU）
- [x] 初始化 SHA-256 Git 仓库并绑定远程 `https://github.com/xertionqwq/seven-expiration.git`
- [x] 初始化 OpenSpec 与 Archify 可视化协作流程
- [x] 完成 Day 1（Qt 客户端）：核心概念图解、`day01-qt/` 异步任务 Demo、实验 A/B、复盘、广度卡片与归档推送
- [x] 完成 Day 2（ROS 2 基础）：核心架构图解、`day02-ros2-basics/` 3 节点通信包、实验 A/B（10/50/200 Hz 热调频与断连自动恢复）、[notes/daily/day02.md](notes/daily/day02.md)、[notes/technology-map.md](notes/technology-map.md) 机器人广度卡片、归档并推送

## 当前阻塞 / 待确认项

- 无阻塞，等待启动 Day 3（ROS 2 通信性能、QoS 与 Executor 调度实验）。

## 下一步行动

1. 启动 Day 3：图解 DDS QoS（Reliable/Best Effort、Depth）与 `SingleThreadedExecutor` vs `MultiThreadedExecutor` + `CallbackGroup`，用 OpenSpec 对齐性能实验设计并在 WSL2 开展可重复压测。
