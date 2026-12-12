# 多线程视频流水线怎么防爆内存、防死锁？ {#day05-media-pipeline}

媒体引擎多线程化不是“开线程就更快”。核心是用**有界阻塞队列与所有权转移**反压上游，在控住内存的前提下重叠解码与消费。

- 720p 未压缩帧每张占 1.32 MiB，不限队列容量时慢消费会在 1 秒内吃掉数百 MiB 物理内存。
- 队列满时阻塞生产者（Backpressure），背压从 `FrameQueue` 逆向传导到 `PacketQueue` 刹住读盘。
- 跨线程传递 `AVPacket` 与 `AVFrame` 必须转移所有权（`std::move`），绝不能复用同一指针。
- 优雅停机按顺序级联关闭：Demux 关包队列 → Decode 排空并 Drain 后关帧队列 → Consumer 消费完退出。

@answer scope="Day 5 · WSL2 FFmpeg 8.0.1 · 三级媒体流水线"
@meta locale=zh-CN style=clean
@source ffmpeg-ref title="FFmpeg 官方文档：AVPacket / AVFrame 引用计数与 av_frame_move_ref" url=https://ffmpeg.org/doxygen/trunk/group__lavu__frame.html
@source cpp-cv title="C++17 标准库：std::condition_variable 谓词等待与所有权转移"

## 三级流水线、有界队列与背压怎么联动？ {#pipeline-arch}

@architecture id=media-pipe title="三级音视频流水线与逆向背压传导"
| role frontend | 生产端（解封装） |
| role messagebus | 有界阻塞队列（mutex + cv） |
| role backend | 解码阶段（CPU 重负载） |
| role external | 消费阶段（播放或图像处理） |
| demux | Demux 线程 | frontend |
| pkt_q | 有界 PacketQueue | messagebus | source:cpp-cv |
| decode | Decode 线程 | backend | source:ffmpeg-ref |
| frm_q | 有界 FrameQueue | messagebus | source:cpp-cv |
| consumer | Consumer 线程 | external |
| demux > pkt_q | push 压缩包 |
| pkt_q > decode | pop 压缩包 |
| decode > frm_q | push 原始帧 | emphasis |
| frm_q > consumer | pop 原始帧 |
| frm_q > decode | 队满阻塞背压 | dashed |
| pkt_q > demux | 传导刹住上游 | dashed |

@steps id=pipe-steps
| p1 | Demux 线程 | 读 MP4 拿到 `AVPacket`，把所有权 `move` 进 `PacketQueue`，队满就在 `not_full_` 上睡眠等待。 | media-pipe | demux |
| p2 | 有界 PacketQueue | 用固定容量缓存几十个压缩包（仅占几百 KB），平滑磁盘读包与解码速度波动。 | media-pipe | pkt_q |
| p3 | Decode 线程 | 取出包解码出 `AVFrame`，转移所有权塞进 `FrameQueue`；若下游消费慢，立刻卡在入队等待。 | media-pipe | decode |
| p4 | 有界 FrameQueue | 死守容量上限（如 8 帧 ≈ 10.6 MiB），是防止未压缩 YUV 吃爆内存的核心闸门。 | media-pipe | frm_q |
| p5 | Consumer 线程 | 按播放节奏或计算耗时消费原始帧，用完走出作用域自动 `av_frame_free` 释放引用计数。 | media-pipe | consumer |

## 为什么无界队列会爆内存，且多线程未必比单线程快？ {#tradeoffs}

| 对比维度 | 小有界队列 / 多线程流水线 | 无界队列 / 单线程串行 |
| --- | --- | --- |
| 慢消费内存占用 | `frame_cap=8` 封顶约 11 MiB {good:背压可控} | `frame_cap=300` 瞬间吃掉约 400 MiB {bad:极易 OOM} |
| 有消费耗时（`work_ms=2`） | 解码与消费并行重叠，吞吐接近最慢单级 {good:显著提速} | 解码耗时 + 消费耗时串行累加 {caution:吞吐减半} |
| 零消费耗时（`work_ms=0`） | 多出锁、条件变量唤醒与堆分配开销 {caution:未必更快} | 单线程零跨线程同步开销 {good:局部性最佳} |

## EOF 停机为什么最容易死锁或丢尾帧？ {#eof-shutdown}

视频播完时必须**逐级排空后再关队**。直接强杀线程会丢掉队列残帧与解码器里的 B 帧，甚至让另一侧永久卡在 `cv.wait()`。

@sequence id=shutdown-seq title="EOF 级联关闭、Drain 冲刷与零死锁退出"
| role frontend | Demux 线程 |
| role messagebus | 两个有界队列 |
| role backend | Decode 线程 |
| role external | Consumer 线程 |
| actor dm | Demux 线程 | frontend |
| actor pq | PacketQueue | messagebus |
| actor dc | Decode 线程 | backend |
| actor fq | FrameQueue | messagebus |
| actor cs | Consumer 线程 | external |
| dm | pq | 读到 EOF，调 close() + notify_all | emphasis |
| pq | dc | 吐完剩余包后 pop 返回 false | return |
| dc | fq | send_packet(nullptr) 冲刷 B 帧并推入 | emphasis |
| dc | fq | 调 frm_q.close() + notify_all | emphasis |
| fq | cs | 吐完最后 1 帧后 pop 返回 false 退出 | return |

@callout level=note title="与你已有项目和音视频后续概念的衔接"
| 这套有界阻塞队列 + `close()` 唤醒机制，与 `Netlib` 慢读背压、`Tiny_KV` 后台异步队列完全同源。 |
| 真实播放器中，Consumer 线程还会结合 **AV Sync（音画同步）** 与 **Jitter Buffer（抗网络抖动缓冲）** 决定每帧准确上屏时刻。 |

## Day 5 需要亲手验证的四个实验 {#day5-checklist}

- [ ] **实验 A（单线程 vs 流水线吞吐）**：分别在 `work_ms=0` 和 `work_ms=2` 下对比 `--mode single` 与 `--mode pipeline`，用实测 FPS 打破“多线程必然更快”的预设。
- [ ] **实验 B（慢消费背压传导）**：设置 `work_ms=15`、`pkt_cap=16`、`frame_cap=8`，观察 `FrameQueue` 与 `PacketQueue` 的峰值占位和生产者阻塞次数。
- [ ] **实验 C（有界 vs 近似无界内存防爆）**：同样 `work_ms=15`，对比 `frame_cap=8` 与 `frame_cap=300` 的进程峰值物理内存 `peak_rss_mib`。
- [ ] **实验 D（EOF 优雅退出完整性）**：核验所有实验中 `demux_pkts == decoded_frames == consumed_frames == 300`，零丢帧、零死锁。
