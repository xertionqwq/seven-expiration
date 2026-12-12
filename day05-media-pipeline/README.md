# Day 5：音视频多线程处理流水线与背压实验

本目录将 Day 4 的单线程 FFmpeg 解封装解码改造成经典的三级音视频引擎流水线：

```text
clip_10s.mp4 ─► Demux 线程 ─► BoundedQueue<PacketPtr> ─► Decode 线程 ─► BoundedQueue<FramePtr> ─► Consumer 线程
```

核心使用 C++17 标准库 `std::mutex` + `std::condition_variable` + `std::deque` 实现有界阻塞队列，并通过 `std::move` 移交 `AVPacket` / `AVFrame` 引用计数所有权，配合 Linux `getrusage(RUSAGE_SELF)` 实测不同队列容量下的真实进程峰值物理内存（`peak_rss_mib`）。

## 目录结构

```text
day05-media-pipeline/
├── CMakeLists.txt
├── README.md
├── scripts/
│   └── generate_clip10s.sh   # 生成 10 秒 300 帧 720p H.264 含 B 帧素材（约 396 MiB 未压缩帧总容量）
└── src/
    ├── bounded_queue.hpp     # 有界阻塞队列（mutex + 2 个 cv 谓词等待 + 阻塞/峰值统计 + close 唤醒）
    ├── ffmpeg_raii.hpp       # FFmpeg 8.0.1 C 资源智能指针 deleter 与安全错误转码
    └── main.cpp              # --mode single / pipeline 对照实现、背压与 RSS 峰值指标输出
```

## 1. 生成 300 帧素材与外置构建（`~/ffmpeg_builds/day05`）

```bash
# 1) 生成 10 秒 300 帧 720p H.264 测试片
bash /mnt/c/Users/xertion/Desktop/expiration/day05-media-pipeline/scripts/generate_clip10s.sh

# 2) 外置 CMake + Ninja Release 构建（-Wall -Wextra -Wpedantic 零告警）
cmake -S /mnt/c/Users/xertion/Desktop/expiration/day05-media-pipeline \
      -B ~/ffmpeg_builds/day05/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build ~/ffmpeg_builds/day05/build
```

## 2. 命令行用法

```bash
~/ffmpeg_builds/day05/build/ff_media_pipeline <input_video> [options]

选项：
  --mode single|pipeline   运行模式（默认 pipeline）
  --pkt-cap N              PacketQueue 容量上限（默认 16）
  --frame-cap N            FrameQueue 容量上限（默认 8）
  --work-ms N              Consumer 每帧模拟处理/播放间隔 ms（默认 0）
  --threads N              FFmpeg 解码器内部 thread_count（默认 1，保证单级解码速度可控）
  --fail-at N              模拟 Consumer 消费到第 N 帧时发生下游异常（验证逆向级联关队无死锁）
```

## 3. 四组对比实验命令（WSL 终端直接复制）

先设两个快捷变量：

```bash
BIN=~/ffmpeg_builds/day05/build/ff_media_pipeline
CLIP=~/ffmpeg_builds/day05/samples/clip_10s.mp4
```

### 实验 A：单线程 vs 三线程流水线吞吐对比（不预设谁更快！）

```bash
# A1: 消费者零耗时（work-ms=0）——观察跨线程锁与分配开销下，流水线未必快于单线程
$BIN $CLIP --mode single   --work-ms 0
$BIN $CLIP --mode pipeline --work-ms 0 --pkt-cap 16 --frame-cap 8

# A2: 消费者每帧耗时 2 ms（模拟轻量图像统计/渲染准备）——观察解码与消费重叠并行提速
$BIN $CLIP --mode single   --work-ms 2
$BIN $CLIP --mode pipeline --work-ms 2 --pkt-cap 16 --frame-cap 8
```

### 实验 B & C & D：慢消费者背压传导、有界 vs 近似无界峰值内存（`peak_rss_mib`）与 EOF 零丢帧

```bash
# B/C1: 慢消费 15 ms + 有界小帧队列（frame-cap=8 ≈ 10.6 MiB）
# 盯住：FrameQueue / PacketQueue 的 push_blocks 飙升（背压逐级传导），同时 peak_rss_mib 被牢牢封顶！
$BIN $CLIP --mode pipeline --work-ms 15 --pkt-cap 16 --frame-cap 8

# C2: 同样慢消费 15 ms + 近似无界大帧队列（frame-cap=300 ≈ 396 MiB）
# 盯住：Decode 一路狂奔几乎零阻塞，但 peak_rss_mib 瞬间暴涨至 400+ MiB！
$BIN $CLIP --mode pipeline --work-ms 15 --pkt-cap 300 --frame-cap 300

# 核验实验 D（EOF 优雅退出）：确认以上所有输出均为
#   demux_pkts=300, decoded_frames=300, consumed_frames=300, exit=0（零丢帧、零死锁）

# 实验 E（下游异常逆向传播验证）：背压满载时 Consumer 在第 30 帧模拟崩溃，验证 Decode 与 Demux 毫秒级级联解锁退出（exit=1，零死锁）
$BIN $CLIP --mode pipeline --work-ms 15 --pkt-cap 16 --frame-cap 8 --fail-at 30
```
