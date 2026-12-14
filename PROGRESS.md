# 探索周进度跟踪

- **当前日期**：2026-12-14（Day 6 已收尾 → 准备进入 Day 7 最终复盘与方向决策）
- **当前阶段**：Day 7 — 补充实验（90 min）+ Agent 工程广度 + 四方向岗位调研与综合决策（待启动）
- **状态**：Day 6（Linux 嵌入式应用软件：PTY 虚拟串口服务、UDS 控制面、ARM64 交叉编译 + QEMU，以及额外完成的双 CH340G 真物理串口联调实验 E）代码、实测分析、复盘笔记、广度卡片、OpenSpec 归档与 Git 推送全部完成

## 每日进度总览

| 天数 | 方向 | 实践状态 | 每日记录 | 备注 |
|---|---|---|---|---|
| Day 1 | Qt 客户端 | **已完成** | [notes/daily/day01.md](notes/daily/day01.md) | 完成异步任务 Demo、实验 A/B（10ms 延迟雪崩 vs 50ms 批量）、广度卡片与复盘 |
| Day 2 | ROS 2 基础 | **已完成** | [notes/daily/day02.md](notes/daily/day02.md) | 完成 3 节点标准消息通信、CLI 观测、热调频、断连恢复与 WSL2 Fast DDS `LARGE_DATA` 排障 |
| Day 3 | ROS 2 性能 | **已完成** | [notes/daily/day03.md](notes/daily/day03.md) | 完成实验 A（10/100/1000Hz 与 256KB）、实验 B（`d=1` vs `d=100` 4秒泄洪 & QoS 不兼容）、实验 C（`single`/`multi_default`/`multi_isolated` 延迟暴降 100 倍） |
| Day 4 | FFmpeg 基础 | **已完成** | [notes/daily/day04.md](notes/daily/day04.md) | 完成 FFmpeg 8.0.1 RAII 解封装解码、实验 A（103.6× 压缩比与 1T vs 4T 3.18×提速+缓冲权衡）、实验 B（B帧重排/`--no-drain` 丢 2 帧/零 B 帧码率+50%）、实验 C（RGB24 PPM 视觉验证） |
| Day 5 | 媒体流水线 | **已完成** | [notes/daily/day05.md](notes/daily/day05.md) | 完成 `BoundedQueue` 三级流水线、实验 A（`work=0` 略慢 vs `work=2` 1.79×提速）、实验 B/C（有界 `58 MiB` vs 无界 `392 MiB` 同耗时省 334 MiB）、实验 D/E（EOF 零丢帧 & `--fail-at 30` 0.3ms 逆向解套零死锁） |
| Day 6 | Linux 嵌入式 | **已完成** | [notes/daily/day06.md](notes/daily/day06.md) | 完成 PTY 串口 `epoll` 服务（踩坑并修复 `VMIN=0` 误判 EOF）、实验 A–D（30/30 拆帧、超时自愈、零 CPU 空转、ARM64 QEMU 6/6）及彩蛋实验 E（双 CH340G 真串口 32B USB 拆包、`+15 B/s` 波特率失配与手拔杜邦线/USB 实测） |
| Day 7 | 复盘与决策 | 待启动 | 待创建 `notes/daily/day07.md` | 需汇总岗位调研 JD、执行定向补充实验、补齐 Agent 广度并产出综合对比与最终路线 |

## 已完成事项

- [x] 检查工作区与全环境实测验收（Windows Qt 6.8.3 + MSVC 2022；WSL2 ROS 2 Lyrical / FFmpeg 8.0.1 / ARM64 QEMU）
- [x] 初始化 SHA-256 Git 仓库并绑定远程 `https://github.com/xertionqwq/seven-expiration.git`
- [x] 初始化 OpenSpec 与 Archify 可视化协作流程（Archify 已升级至 `3.3.5`）
- [x] 完成 Day 1（Qt 客户端）：核心概念图解、`day01-qt/` 异步任务 Demo、实验 A/B、复盘、广度卡片与归档推送
- [x] 完成 Day 2（ROS 2 基础）：核心架构图解、`day02-ros2-basics/` 3 节点通信包、实验 A/B、复盘、广度卡片、归档并推送
- [x] 完成 Day 3（ROS 2 性能）：QoS 与 Executor 交互图解、`day03-ros2-performance/` 压测包、实验 A/B/C 定量实测、复盘、广度卡片、归档并推送
- [x] 完成 Day 4（FFmpeg 基础）：解封装解码与 Drain 交互图解、`day04-ffmpeg/` RAII 解码器、实验 A/B/C 实测与 PPM 视觉闭环、复盘、广度卡片、归档并推送
- [x] 完成 Day 5（媒体流水线）：背压与停机交互图解、`day05-media-pipeline/` 三级流水线、实验 A–E 定量验证（含 `--fail-at 30` 异常逆传）、复盘、广度卡片、归档并推送
- [x] 完成 Day 6（Linux 嵌入式）：分层与边界图解、`day06-embedded-linux/` 设备管理服务、实验 A–D（PTY + UDS + ARM64 QEMU）及实验 E（双 CH340G 真物理串口联调）、[notes/daily/day06.md](notes/daily/day06.md)、[notes/technology-map.md](notes/technology-map.md) Day 6 广度卡片、归档并推送

## 当前阻塞 / 待确认项

- 无阻塞，准备进入 Day 7（最终补充实验 + Agent 工程广度 + 岗位调研汇总 + 四方向综合评分与下一阶段主线决策）。

## 下一步行动

1. 启动 Day 7：请用户决定 90 分钟补充实验的目标方向与问题，并提供已收集的真实招聘 JD 样本；完成补充实验、Agent 工程结合广度卡片、`notes/job-research.md`、`notes/direction-comparison.md` 与 `notes/final-review.md`，由用户确认下一阶段垂直深耕主线。
