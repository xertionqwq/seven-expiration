# Proposal

## Why

Day 4 完成了单线程 FFmpeg 解封装与解码，但尚未体验音视频引擎核心的并发流水线、队列背压与内存边界控制。Day 5 需验证现有 C++ 多线程与所有权功底在媒体引擎中的迁移价值，并实测多线程流水线的真实收益与代价。

## What Changes

- 在独立目录 `day05-media-pipeline/` 下构建 C++17 + CMake 工程，链接本机 FFmpeg 8.0.1（`libavformat`/`libavcodec`/`libavutil`）。
- 实现基于 `std::mutex` + `std::condition_variable` + `std::deque` 的模板化有界阻塞队列 `BoundedQueue<T>`（支持容量上限反压、级联 `close()` 唤醒及峰值长度/阻塞次数统计）。
- 实现可执行工具 `ff_media_pipeline`，支持 `--mode single`（单线程对照）与 `--mode pipeline`（Demux 线程 → `PacketQueue` → Decode 线程 → `FrameQueue` → Consumer 线程），支持配置 `--pkt-cap`、`--frame-cap`、`--work-ms`、`--threads`，并用 `getrusage` 输出进程峰值物理内存 `peak_rss_mib` 及全链路完整性指标。
- 提供脚本生成 10 秒 300 帧 720p H.264 测试片 `clip_10s.mp4`（存于外置目录 `~/ffmpeg_builds/day05/samples/`），使未压缩帧队列的内存差异可直观量化。

### 非目标（Out of Scope）

- 不引入无锁队列（Lock-Free Queue）、第三方并发库、音频同步（AV Sync）、WebRTC 或 GUI 渲染。
- 不修改 `day04-ffmpeg/`、`Netlib` 与 `Tiny_KV`。

## Capabilities

### New Capabilities
- `media-pipeline-backpressure`: 基于 FFmpeg 8.0.1 与有界阻塞队列的三级多线程视频处理流水线、单/多线程吞吐对比、慢消费背压内存控制与 EOF 级联停机验证能力。

### Modified Capabilities
- （无）

## Impact

- 新增 `day05-media-pipeline/` 目录；编译与测试视频产物外置至 `~/ffmpeg_builds/day05/`，不污染 Git 仓库。
- 复用 WSL2 现有 FFmpeg 8.0.1 与 GCC 15，无需 `sudo` 或安装新依赖。
