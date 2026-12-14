# 探索周进度跟踪

- **完成日期**：2026-12-14（7 天探索周按期圆满收官）
- **当前阶段**：**已退出集中试错期 → 正式转入 3 个月垂直深耕与 2027.03 暑期实习冲刺**
- **最终确认主线（本人拍板）**：**路线 A —— Linux 嵌入式应用层（端侧 C++ 系统软件，主投保底） + ROS 2 通信中间件（高价值差异化亮点）**；保留 Linux C++ 系统编程底座，Qt 定位为按需辅助展示能力，Agent 工程（MCP / Harness / Evals）作为横向融合能力。

## 每日进度总览

| 天数 | 方向 | 实践状态 | 每日记录 | 备注 |
|---|---|---|---|---|
| Day 1 | Qt 客户端 | **已完成** | [notes/daily/day01.md](notes/daily/day01.md) | 完成异步任务 Demo、实验 A/B（10ms 延迟雪崩 `1363ms` vs 50ms 批量 `20–52ms`）、广度卡片与复盘 |
| Day 2 | ROS 2 基础 | **已完成** | [notes/daily/day02.md](notes/daily/day02.md) | 完成 3 节点标准消息通信、CLI 观测、热调频、断连恢复与 WSL2 Fast DDS `LARGE_DATA` 排障 |
| Day 3 | ROS 2 性能 | **已完成** | [notes/daily/day03.md](notes/daily/day03.md) | 完成实验 A（10/100/1000Hz 与 256KB）、实验 B（`d=1` vs `d=100` 4秒泄洪 & QoS 不兼容）、实验 C（`single`/`multi_default`/`multi_isolated` 延迟暴降 100 倍） |
| Day 4 | FFmpeg 基础 | **已完成** | [notes/daily/day04.md](notes/daily/day04.md) | 完成 FFmpeg 8.0.1 RAII 解封装解码、实验 A（103.6× 压缩比与 1T vs 4T 3.18×提速+缓冲权衡）、实验 B（B帧重排/`--no-drain` 丢 2 帧/零 B 帧码率+50%）、实验 C（RGB24 PPM 视觉验证） |
| Day 5 | 媒体流水线 | **已完成** | [notes/daily/day05.md](notes/daily/day05.md) | 完成 `BoundedQueue` 三级流水线、实验 A（`work=0` 略慢 vs `work=2` 1.79×提速）、实验 B/C（有界 `58 MiB` vs 无界 `392 MiB` 同耗时省 334 MiB）、实验 D/E（EOF 零丢帧 & `--fail-at 30` 0.3ms 逆向解套零死锁） |
| Day 6 | Linux 嵌入式 | **已完成** | [notes/daily/day06.md](notes/daily/day06.md) | 完成 PTY 串口 `epoll` 服务（踩坑并修复 `VMIN=0` 误判 EOF）、实验 A–D（30/30 拆帧、超时自愈、零 CPU 空转、ARM64 QEMU 6/6）及彩蛋实验 E（双 CH340G 真串口 32B USB 拆包、`+15 B/s` 波特率失配与手拔杜邦线/USB 实测） |
| Day 7 | 复盘与决策 | **已完成** | [notes/daily/day07.md](notes/daily/day07.md) | 完成 ROS 2 零拷贝（`100%` 同址、延迟降 `145×`）与 `veth+tc netem` 20% 丢包（`Reliable` 队头阻塞放大 `160×`）、Agent 广度、28 家企业岗位调研、四方向评估与路线 A 拍板 |

## 最终全部交付物清单

- [x] 四方向共 7 个独立实践代码目录：`day01-qt/`、`day02-ros2-basics/`、`day03-ros2-performance/`、`day04-ffmpeg/`、`day05-media-pipeline/`、`day06-embedded-linux/`、`day07-extra-experiment/`
- [x] 7 份每日学习与实验记录：[notes/daily/day01.md](notes/daily/day01.md) ~ [notes/daily/day07.md](notes/daily/day07.md)
- [x] 1 份全景技术知识地图：[notes/technology-map.md](notes/technology-map.md)（含 Day 7 Agent Sandbox / Harness / Evals 与 C++ 四方向融合）
- [x] 1 份岗位调研记录：[notes/job-research.md](notes/job-research.md)（28 家真实代表企业校招/实习画像）
- [x] 1 份四方向综合对比报告：[notes/direction-comparison.md](notes/direction-comparison.md)（5 维加权评分 + 硬约束单列）
- [x] 1 份探索周复盘与 3 个月冲刺行动计划：[notes/final-review.md](notes/final-review.md)（已锁定 **路线 A**）
- [x] 6 份主 OpenSpec 规格归档并全部通过严格校验（`6/6 passed`）与 7 份 Archify 交互式图解

## 下一阶段启动行动（2026-12-15 起）

1. 启动 **路线 A** 唯一旗舰项目（端侧多协议设备接入与高性能 ROS 2 通信网关 / 可观测性平台）MVP，1 月中旬交付首版带测试与压测基线的可运行闭环。
2. 保持每日算法训练、C++/OS/网络八股复盘与 `Netlib` / `Tiny_KV` 代码核对，1 月下旬抢跑日常实习、3 月全国分梯队冲刺暑期实习。
