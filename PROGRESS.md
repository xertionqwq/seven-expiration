# 探索周进度跟踪

- **当前日期**：2026-12-10（Day 3 已收尾 → 准备进入 Day 4）
- **当前阶段**：Day 4 — 音视频基础与 FFmpeg 解封装解码（待启动）
- **状态**：Day 3（ROS 2 通信性能、QoS 与 Executor 回调调度）代码实现、实验 A/B/C 定量实测、复盘笔记、广度卡片、OpenSpec 归档与 Git 推送全部完成

## 每日进度总览

| 天数 | 方向 | 实践状态 | 每日记录 | 备注 |
|---|---|---|---|---|
| Day 1 | Qt 客户端 | **已完成** | [notes/daily/day01.md](notes/daily/day01.md) | 完成异步任务 Demo、实验 A/B（10ms 延迟雪崩 vs 50ms 批量）、广度卡片与复盘 |
| Day 2 | ROS 2 基础 | **已完成** | [notes/daily/day02.md](notes/daily/day02.md) | 完成 3 节点标准消息通信、CLI 观测、热调频、断连恢复与 WSL2 Fast DDS `LARGE_DATA` 排障 |
| Day 3 | ROS 2 性能 | **已完成** | [notes/daily/day03.md](notes/daily/day03.md) | 完成实验 A（10/100/1000Hz 与 256KB）、实验 B（`d=1` vs `d=100` 4秒泄洪 & QoS 不兼容）、实验 C（`single`/`multi_default`/`multi_isolated` 延迟暴降 100 倍） |
| Day 4 | FFmpeg 基础 | 待启动（环境就绪） | 待创建 `notes/daily/day04.md` | FFmpeg 8.0.1 C++ 编译链接运行 + `libx264` 已验证 |
| Day 5 | 媒体流水线 | 环境验收通过 | — | 同上 |
| Day 6 | Linux 嵌入式 | 环境验收通过 | — | `/dev/ptmx` + `aarch64-linux-gnu-g++` + `qemu-aarch64` 已验证 |
| Day 7 | 复盘与决策 | 未开始 | — | `archify` + Chrome 就绪 |

## 已完成事项

- [x] 检查工作区与全环境实测验收（Windows Qt 6.8.3 + MSVC 2022；WSL2 ROS 2 Lyrical / FFmpeg 8.0.1 / ARM64 QEMU）
- [x] 初始化 SHA-256 Git 仓库并绑定远程 `https://github.com/xertionqwq/seven-expiration.git`
- [x] 初始化 OpenSpec 与 Archify 可视化协作流程
- [x] 完成 Day 1（Qt 客户端）：核心概念图解、`day01-qt/` 异步任务 Demo、实验 A/B、复盘、广度卡片与归档推送
- [x] 完成 Day 2（ROS 2 基础）：核心架构图解、`day02-ros2-basics/` 3 节点通信包、实验 A/B、复盘、广度卡片、归档并推送
- [x] 完成 Day 3（ROS 2 性能）：QoS 与 Executor 交互图解、`day03-ros2-performance/` 压测包、实验 A/B/C 定量实测、[notes/daily/day03.md](notes/daily/day03.md)、[notes/technology-map.md](notes/technology-map.md) Day 3 广度卡片、归档并推送

## 当前阻塞 / 待确认项

- 无阻塞，准备进入 Day 4（音视频基础与 FFmpeg 解封装/解码）。

## 下一步行动

1. 启动 Day 4：先核对本机 WSL2 FFmpeg 8.0.1（`libavformat 62.3` / `libavcodec 62.11`）头文件 API，生成交互概念图解并用 OpenSpec 对齐本地视频解封装与解码实验。
