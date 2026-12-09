# 探索周进度跟踪

- **当前日期**：2026-12-09（Day 1 已收尾 → 准备进入 Day 2）
- **当前阶段**：Day 2 — 机器人系统软件基础（ROS 2 多节点通信）待启动
- **状态**：Day 1（Qt 客户端）最小闭环、对比实验、每日复盘、广度卡片、OpenSpec 归档与 Git 推送全部收尾

## 每日进度总览

| 天数 | 方向 | 实践状态 | 每日记录 | 备注 |
|---|---|---|---|---|
| Day 1 | Qt 客户端 | **已完成** | [notes/daily/day01.md](notes/daily/day01.md) | 完成异步任务 Demo、实验 A/B（10ms 延迟雪崩 vs 50ms 批量）、广度卡片与复盘 |
| Day 2 | ROS 2 基础 | 待启动（环境就绪） | 待创建 `notes/daily/day02.md` | WSL2 ROS 2 Lyrical + Fast DDS + colcon 已验证 |
| Day 3 | ROS 2 性能 | 环境验收通过 | — | 同上 |
| Day 4 | FFmpeg 基础 | 环境验收通过 | — | FFmpeg 8.0.1 C++ 编译链接运行 + `libx264` 已验证 |
| Day 5 | 媒体流水线 | 环境验收通过 | — | 同上 |
| Day 6 | Linux 嵌入式 | 环境验收通过 | — | `/dev/ptmx` + `aarch64-linux-gnu-g++` + `qemu-aarch64` 已验证 |
| Day 7 | 复盘与决策 | 未开始 | — | `archify` + Chrome 就绪 |

## 已完成事项

- [x] 检查工作区与全环境实测验收（Windows Qt 6.8.3 + MSVC 2022；WSL2 ROS 2 Lyrical / FFmpeg 8.0.1 / ARM64 QEMU）
- [x] 初始化 Git 仓库并绑定远程 `https://github.com/xertionqwq/seven-expiration.git`
- [x] 初始化 OpenSpec 与 Archify 可视化协作流程
- [x] 完成 Day 1（Qt 客户端）：核心概念图解、`day01-qt/` 异步任务 Demo、实验 A（线程隔离与优雅退出）、实验 B（Immediate 1363 ms 过饱和雪崩 vs Batch50ms 稳定 20–52 ms）
- [x] 完成 [notes/daily/day01.md](notes/daily/day01.md) 与 [notes/technology-map.md](notes/technology-map.md)（Day 1 桌面 GUI/工业软件广度拓展）
- [x] 归档 OpenSpec 变更 `day01-qt-async-viewer` 并推送至远程仓库

## 当前阻塞 / 待确认项

- 无阻塞，等待进入 Day 2（ROS 2 多节点通信）。

## 下一步行动

1. 启动 Day 2：用 `archify` 图解 ROS 2 核心架构（Node / Topic / DDS / RMW / QoS / colcon），建立精简版 OpenSpec 变更并开始 WSL2 C++ 多节点实验。
