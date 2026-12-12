# Day 5 学习与实验记录：音视频引擎与多线程媒体流水线

- **日期**：2026-12-12
- **探索方向**：音视频系统工程（多线程媒体处理流水线、有界队列背压、所有权与优雅停机）
- **投入环境**：WSL2 Ubuntu 26.04.1 LTS (`resolute`) + FFmpeg 8.0.1 (`libavformat 62.3` / `libavcodec 62.11` / `libavutil 60.8`) + GCC 15.2.0 (`-O3 -std=c++17 -Wall -Wextra -Wpedantic`) + 10 秒 300 帧 720p H.264 含 B 帧测试片 `clip_10s.mp4`

---

## 1. 新认识的技术概念（含精简记忆钩子）

- **三级媒体处理流水线（Media Pipeline）**：`Demux 线程 → PacketQueue → Decode 线程 → FrameQueue → Consumer 线程`，把读盘拆箱、CPU 软解、消费渲染拆到独立线程并发重叠。
- **有界阻塞队列（Bounded Blocking Queue）**：用标准库 `std::mutex` + `not_full_`/`not_empty_` 双 `condition_variable`（带显式谓词防虚假唤醒）+ `std::deque` 设死容量上限；**先 `unlock()` 再 `notify_one()`** 减少锁惊群。
- **背压（Backpressure）传导**：下游消费变慢 → `FrameQueue` 满载阻塞 Decode → `PacketQueue` 满载阻塞 Demux；自动刹住上游读盘与解码速率，既不丢帧也不爆内存。
- **`AVPacket` / `AVFrame` 跨线程引用计数所有权**：绝不在线程间复用同一个裸指针；通过 `PacketPtr` / `FramePtr`（`std::unique_ptr` 自定义 deleter）配合 `av_frame_move_ref` 零拷贝移交引用计数缓冲，消费端走出作用域自动释放 `1.32 MiB` 物理内存。
- **双向级联优雅停机**：
  - **正向 EOF 排空**：Demux 关 `PacketQueue` → Decode 排空包队列并 `send_packet(nullptr)` 冲刷 B 帧缓冲 → 关 `FrameQueue` → Consumer 排空最后 1 帧退出。
  - **逆向异常解套**：下游 Consumer 异常提前退出时通过 `ScopeExit` 立即关闭 `FrameQueue` → 唤醒阻塞在 `push()` 上的 Decode → Decode 触发 `ScopeExit` 关闭 `PacketQueue` → 唤醒阻塞在 `push()` 上的 Demux，杜绝死锁。
- **音画同步（AV Sync）与 Jitter Buffer（L1 认知）**：真实播放器中 Consumer 还需按音频主时钟决定每帧准确上屏时刻；实时传输中需在解包前用 Jitter Buffer 吸收网络到达抖动。

---

## 2. Demo 目标、结构与核心数据流

- **源码目录**：`day05-media-pipeline/`（构建与 300 帧测试片外置至 `~/ffmpeg_builds/day05/`）
- **核心文件**：
  - `src/bounded_queue.hpp`：有界阻塞队列模板（支持阻塞 `push`/`pop`、`close()` 排空唤醒，并统计 `peak_size`、`push_blocks`/`push_wait_ms`、`pop_waits`/`pop_wait_ms`）。
  - `src/ffmpeg_raii.hpp`：4 类 FFmpeg C 资源的智能指针自定义删除器。
  - `src/main.cpp`：同一程序内置 `--mode single` 与 `--mode pipeline`，支持 `--pkt-cap`、`--frame-cap`、`--work-ms`、`--threads` 与 `--fail-at N`（下游异常注入），并用 `y_checksum` 校验帧像素一致性、用 `getrusage(RUSAGE_SELF)` 读取真实进程峰值物理内存 `peak_rss_mib`。
- **核心数据流与背压方向**：
  ```text
  clip_10s.mp4 ─► Demux ──► PacketQueue(16) ──► Decode ──► FrameQueue(8) ──► Consumer(work_ms)
                     ▲           │                 ▲            │
                     └─ 队满阻塞 ┘ (背压/异常逆传) └─ 队满阻塞 ─┘
  ```

---

## 3. 已完成功能

- [x] 实现标准库有界阻塞队列 `BoundedQueue<T>`（未强行引入无锁队列）与三级多线程流水线，GCC 15 零告警编译通过。
- [x] 完成 **实验 A**（`work_ms=0` 与 `work_ms=2` 下单线程 vs 流水线吞吐对比）。
- [x] 完成 **实验 B / C / D**（慢消费背压传导、`frame_cap=8` vs `frame_cap=300` 进程峰值 RSS 内存反差、以及 EOF 零丢帧零死锁验证）。
- [x] 追加完成 **实验 E**（`--fail-at 30` 下游异常注入，实测背压满载时三线程 0.3 ms 内逆向级联解套退出）。

---

## 4. 实验环境、变量与实际结果

### 实验 A–D 定量对比汇总（`clip_10s.mp4`: 300 帧 720p H.264 含 B 帧，单帧未压缩 `1.32 MiB`）

| 实验 | 模式与配置 | 总耗时 `wall` | 吞吐 `fps` | `PacketQueue` 峰值 / 阻塞 | `FrameQueue` 峰值 / 阻塞 | 进程峰值 `peak_rss` | 完整性 (`y_checksum`) |
|---|---|---:|---:|---|---|---:|---|
| **A1-单** | `single`, `work=0ms` | **`509.51 ms`** | **588.80** | — | — | `48.27 MiB` | `300/300` (`48157446`) |
| **A1-流** | `pipeline`, `work=0ms`, `16/8` | `515.00 ms` | `582.53` | `16/16` (`283` 次, `480 ms`) | `3/8` (`0` 次) | `49.95 MiB` | `300/300` (`48157446`) |
| **A2-单** | `single`, `work=2ms` | `1166.07 ms` | `257.28` | — | — | `48.14 MiB` | `300/300` (`48157446`) |
| **A2-流** | `pipeline`, `work=2ms`, `16/8` | **`650.33 ms`** | **461.30** (**1.79×**) | `16/16` (`283` 次, `584 ms`) | `8/8` (`209` 次, `99 ms`) | `57.98 MiB` | `300/300` (`48157446`) |
| **B (有界)** | `pipeline`, `work=15ms`, `16/8` | **`4554.20 ms`** | `65.87` | `16/16` (`283` 次, `4118 ms`) | `8/8` (`290` 次, `3851 ms`) | **`58.23 MiB`** | `300/300` (`48157446`) |
| **C (无界)** | `pipeline`, `work=15ms`, `300/300` | `4561.33 ms` | `65.77` | `298/300` (`0` 次) | **`255/300`** (`0` 次) | **`391.82 MiB`** | `300/300` (`48157446`) |

### 实验 E：背压满载时的下游异常逆向传播（`--work-ms 15 --pkt-cap 16 --frame-cap 8 --fail-at 30`）

```text
[Error][Consumer] simulated downstream failure at frame #30, closing FrameQueue to unblock upstream
[Abort][Decode] FrameQueue closed by downstream at decoded_frames=39, propagating close to PacketQueue
[Abort][Demux] PacketQueue closed by downstream at demux_pkts=58, stopping cleanly
  integrity  : demux_pkts=58 | decoded_frames=39 (drained=0) | consumed_frames=30
  stage_time : demux=464.17 ms | decode=464.06 ms | consumer=463.87 ms | exit_code=1
```

- **逐帧精确核对（零误差数学铁证）**：
  1. `decoded_frames = 39` = `30 (已消费)` + `8 (满载 FrameQueue)` + `1 (正卡在 push() 等待的帧)`。
  2. `demux_pkts = 58` = `39 (已解出)` + `2 (B 帧解码器内部重排缓冲)` + `16 (满载 PacketQueue)` + `1 (正卡在 push() 等待的包)`。
  3. Consumer 报错后，Decode（`+0.19 ms`）与 Demux（`+0.11 ms`）在 **`0.3 ms` 内完成三级逆向解锁退出**，无死锁、无空转！

- **实验 A–C 核心规律总结**：
  1. **多线程未必比单线程快（A1 vs A2）**：`work=0` 时唯一瓶颈在单核解码，拆三线程反而多出临界区锁、条件变量与 `av_frame_alloc` 开销（`515 ms` 略慢于 `509.5 ms`）；当消费端存在 `2 ms` 耗时，流水线将解码与消费并行重叠，直接提速 **1.79×**（`1166 → 650 ms`）。
  2. **有界背压白省 334 MiB 内存（B vs C）**：稳态总耗时均由最慢级 Consumer 锁死（`4554 ms` vs `4561 ms`，几乎零差别），无界队列让 Demux 4.97 ms、Decode 694 ms 提前狂奔完却**一毫秒总时间没省下，白烧 `333.6 MiB` 物理内存**（基线 `48.3 MiB` + 255 帧 YUV `336.2 MiB` ≈ `391.8 MiB`）。

---

## 5. 遇到的问题与解决方法

1. **原始实验缺少异常分支实测**：前四组实验只验证了正常 EOF 排空；经主动反思提出“下游异常是否会导致上游死等”，补充 `--fail-at 30` 故障注入并把 `decode_ms` 移入 `ScopeExit`、把 `had_error` 原子语义加固为默认 `seq_cst`，用 `timeout 10s` 实锤三线程 0.3 ms 级联安全退出。

---

## 6. 与已有知识体系的关联

- 个人知识库《服务器并发模型与选型》的权衡逻辑在实验 A1/A2 直接复现：并发不是银弹，只有当多阶段耗时可重叠时拆分线程才有净收益，否则同步与切换成本会反噬性能。
- 有界阻塞队列背压（实验 B/C）与 `Netlib` 高水位回调防慢读 OOM、Day 1 Qt 队列积压、Day 3 ROS 2 `KeepLast` 排队完全同构；级联优雅退出与 `Tiny_KV` 异步后台落盘线程收尾同源。

---

## 7. 尚未理解 / 待验证的问题

- 音视频行业校招岗位数量、对本科生门槛及“偏社招/偏维护测试”传闻的真实情况，仍需结合真实校招 JD 样本在 Day 7 做客观核实。

---

## 8. 真实兴趣与学习难度感受（如实记录）

- **强烈的“主场反转”体感**：
  - 第一次系统接触有界阻塞队列，觉得这套背压代码设计得很漂亮；一旦切回熟悉的多线程并发竞争、内存管理与异常退出领域，原本觉得繁琐的 FFmpeg API 居然都变得“眉清目秀”，明显感到自己的多线程功底与音视频引擎底层高度契合。
  - 同时产生清醒的自我觉察：**自己的兴趣度与掌控感很大程度被“是否处于熟悉领域”左右**，有点可笑又带点迷茫（需在 Day 7 决策时警惕纯因“舒适区熟悉感”或“初见陌生感”误判长期方向）。
- **对音视频就业方向的真实顾虑**：
  - 明确排除编解码算法岗；认为在 AI 辅助下中小厂大概率偏向“音视频全栈”。
  - 顾虑两点行业现实：① 耳闻音视频传统链路优化已较成熟，进去偏测试与维护概率偏高；② 音视频似乎更偏社招、对校招本科生友好度不确定（将在岗位调研中用真实 JD 核查，不轻信传闻）。

---

## 9. 后续若深耕该方向需补充的知识

- 音视频引擎进阶：音频时钟主导的 AV Sync、Seek 清空队列（`flush` + 序列号 `serial` 防旧帧串场）、零拷贝显存直通（`VAAPI`/`NVDEC` + OpenGL 纹理）。
- 若偏向与 `Netlib` 最契合的 **RTC 实时传输线**：深入 WebRTC 的 RTP/RTCP、Jitter Buffer、NACK/FEC、GCC 拥塞控制与 SFU 服务端转发压测。
