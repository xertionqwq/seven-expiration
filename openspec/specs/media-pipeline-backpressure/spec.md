# media-pipeline-backpressure Specification

## Purpose

提供基于 FFmpeg 8.0.1 与有界阻塞队列的三级多线程视频处理流水线（Demux → PacketQueue → Decode → FrameQueue → Consumer），支持单线程基准对照、可调队列容量与消费耗时、背压阻塞与进程峰值 RSS 内存观测以及 EOF 级联优雅停机验证。

## Requirements

### Requirement: Bounded blocking queue with backpressure metrics and close semantics
The system SHALL implement a thread-safe bounded queue using `std::mutex`, `std::condition_variable` with explicit wait predicates, and `std::deque`, supporting blocking `push`, blocking `pop`, non-blocking `close`, and tracking peak occupancy, producer block count, producer wait time, and consumer wait count.

#### Scenario: Block producer when queue reaches capacity and unblock on pop or close
- **WHEN** a producer calls `push()` on a full `BoundedQueue` of capacity `N`
- **THEN** the producer blocks until a consumer calls `pop()` (recording a push-block event and wait duration) or until `close()` wakes all waiters and rejects further pushes

### Requirement: Three-stage media pipeline with single-thread baseline comparison
The system SHALL provide a CLI tool `ff_media_pipeline` supporting both `--mode single` (single-threaded demux, decode, and consume) and `--mode pipeline` (dedicated Demux, Decode, and Consumer threads connected by bounded `PacketQueue` and `FrameQueue`) with configurable `--work-ms`, `--pkt-cap`, `--frame-cap`, and `--threads`.

#### Scenario: Compare single-thread vs pipeline throughput under zero and non-zero consumer work
- **WHEN** `ff_media_pipeline` runs on a 300-frame 720p MP4 clip with `--work-ms 0` and `--work-ms 2` under both `single` and `pipeline` modes
- **THEN** both modes process all 300 frames and report wall time, effective FPS, and per-stage queue wait metrics so overlapping speedup and synchronization overhead can be directly compared

### Requirement: Backpressure propagation and memory bounding under slow consumer
The system SHALL report peak queue depths, producer block counts, and Linux process peak physical memory (`peak_rss_mib` via `getrusage`) so that small bounded `FrameQueue` capacity can be contrasted against large capacity under slow consumption.

#### Scenario: Small FrameQueue caps memory via backpressure while large FrameQueue swells RSS
- **WHEN** `ff_media_pipeline --mode pipeline --work-ms 15` runs on a 300-frame 720p clip with `--frame-cap 8` versus `--frame-cap 300`
- **THEN** `--frame-cap 8` triggers heavy `FrameQueue` and `PacketQueue` push-blocking while keeping `peak_rss_mib` bounded, whereas `--frame-cap 300` buffers hundreds of raw YUV frames and causes `peak_rss_mib` to surge significantly higher

### Requirement: Cascading EOF drain and clean thread shutdown without frame loss
The system SHALL cleanly shut down the pipeline on EOF by closing `PacketQueue` after demux finishes, draining remaining buffered frames via `avcodec_send_packet(ctx, nullptr)` before closing `FrameQueue`, and joining all threads only after the consumer drains every remaining frame.

#### Scenario: Zero frame loss and zero deadlock across all queue configurations
- **WHEN** any experiment finishes decoding the 300-frame clip (including with B-frames and slow consumer)
- **THEN** `demux_packets == decoded_frames == consumed_frames == 300`, all worker threads join cleanly, and the process exits with status 0
