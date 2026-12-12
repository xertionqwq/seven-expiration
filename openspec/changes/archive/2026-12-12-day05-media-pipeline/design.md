# Design

## Context

参见 `proposal.md - Why`。本机 WSL2 Ubuntu 26.04 LTS 具备 FFmpeg 8.0.1（`libavformat 62.3` / `libavcodec 62.11` / `libavutil 60.8`）与 GCC 15.2.0。经头文件核验，`av_packet_move_ref` 与 `av_frame_move_ref` 均可用。

## Goals / Non-Goals

**Goals:**
- 用不到 60 行的标准库 `BoundedQueue<T>`（`std::mutex` + 2 个 `std::condition_variable` + `std::deque`）清晰呈现背压、谓词等待与优雅关闭。
- 严格区分跨线程所有权：每包/每帧通过 `PacketPtr` / `FramePtr`（`std::unique_ptr` 自定义 deleter）在线程间 `std::move` 移交，零共享指针竞争、零像素深拷贝。
- 在同一程序内支持 `--mode single` 与 `--mode pipeline`，配 `getrusage(RUSAGE_SELF)` 精准测量进程峰值物理内存 `peak_rss_mib`，确保所有实验可复现且不预设立场。

**Non-Goals:**
- 不使用无锁队列、对象池复杂抽象或音视频同步播放窗口。
- 不依赖 `libswscale`（消费线程直接对 YUV420P 的 Y 平面做轻量均值校验 + 可配 `sleep_for(work_ms)`，既有真实像素读取又可控消费速率）。

## Decisions

### 1. 跨线程所有权模型：`PacketPtr` / `FramePtr` + `move_ref`
- **选择理由**：FFmpeg `AVPacket` / `AVFrame` 内部持引用计数 `AVBufferRef`。Demux 线程每次分配一个新 `PacketPtr` 交给 `av_read_frame()`，过滤到视频流后直接 `std::move` 入 `PacketQueue`；Decode 线程 `pop()` 出包喂给 `avcodec_send_packet()` 后走出作用域自动 `av_packet_free()`，每次 `avcodec_receive_frame()` 成功后将帧 `av_frame_move_ref` 到新 `FramePtr` 并 `std::move` 入 `FrameQueue`；Consumer 线程 `pop()` 消费完毕走出作用域自动释放。
- **对比**：相比直接传裸指针，杜绝任何异常路径泄漏或双重释放；相比深拷贝 YUV 字节，零额外 1.32 MiB 内存拷贝。

### 2. 有界阻塞队列与优雅停机协议（`bounded_queue.hpp`）
- `push(T item)`：在 `not_full_.wait(lock, [&]{ return closed_ || q_.size() < cap_; })` 等待；若等待前队列已满则记录 `push_blocks++` 并累计 `push_wait_ms`；若 `closed_` 为真直接返回 `false`。
- `pop(T& out)`：在 `not_empty_.wait(lock, [&]{ return closed_ || !q_.empty(); })` 等待；仅当 `q_.empty() && closed_` 时返回 `false`（**保证关队后剩余元素全部被排空后再退出！**）。
- `close()`：加锁置 `closed_ = true` 后对 `not_empty_` 和 `not_full_` 同时 `notify_all()`，彻底杜绝异常/错误退出时的永久死锁。

### 3. 300 帧测试片与消费者负载设计
- 用 `scripts/generate_clip10s.sh` 生成 10 秒 300 帧 720p H.264 含 B 帧素材 `clip_10s.mp4`（外置在 `~/ffmpeg_builds/day05/samples/`）。300 帧未压缩 YUV420P 理论总容量 `300 × 1.32 MiB ≈ 396 MiB`，使 `frame_cap=8`（~11 MiB）与 `frame_cap=300`（~400 MiB）的 `peak_rss_mib` 差异极其鲜明。
- Consumer 对每帧先扫描 Y 平面首行做极轻量像素校验和（证明确实拿到完整有效帧内存，防止编译器优化掉），再按 `--work-ms` 执行模拟处理耗时（`std::this_thread::sleep_for` 或 `--busy-ms` 可选 CPU 忙等；默认 `sleep_for` 适合模拟渲染/垂直同步/IO 节拍，且不抢占 Decode 线程 CPU 核）。

## Risks / Trade-offs

- **[Risk] 进程内连续跑多次实验时 `ru_maxrss` 是单进程生命周期高水位，不能复用同一进程测两档** → **Mitigation**：每次运行独立 CLI 进程天然获取该次实验精确的 `peak_rss_mib`。
- **[Risk] 若某一阶段遇到 FFmpeg 异常错误提前退出，未关闭另一侧队列可能死锁** → **Mitigation**：各阶段线程用 `ScopeExit`（RAII 守卫）保证无论正常 EOF 还是异常出错退出，都会关闭下游队列（并在严重出错时关闭上游队列唤醒卡住的生产者）。
