# Tasks

## 1. 工程骨架与 300 帧测试素材（约 15 分钟）

- [x] 1.1 创建 `day05-media-pipeline/CMakeLists.txt`（`PkgConfig` 链接 `libavformat`/`libavcodec`/`libavutil` 与 `Threads::Threads`，开启 `-Wall -Wextra -Wpedantic`）与 `day05-media-pipeline/README.md`，确认构建与实验命令完整一致
- [x] 1.2 创建 `day05-media-pipeline/scripts/generate_clip10s.sh`，生成 10 秒 300 帧 720p H.264 含 B 帧测试片 `~/ffmpeg_builds/day05/samples/clip_10s.mp4`，并用 `ffprobe` 校验帧数精确为 300

## 2. 有界阻塞队列与三级流水线实现（约 50 分钟）

- [x] 2.1 实现 `day05-media-pipeline/src/bounded_queue.hpp`（标准 `std::mutex` + `std::condition_variable` 谓词等待 + `std::deque` 有界阻塞队列，支持 `push`/`pop`/`close` 及峰值长度、阻塞次数与等待耗时统计）
- [x] 2.2 实现 `day05-media-pipeline/src/ffmpeg_raii.hpp` 与 `day05-media-pipeline/src/main.cpp`（支持 `--mode single` 与 `--mode pipeline`，跨线程 `std::move` 移交 `PacketPtr`/`FramePtr`，EOF 级联关闭与 Drain，以及 `getrusage` 峰值物理内存 `peak_rss_mib` 输出），外置编译零告警通过
- [x] 2.3 运行自动化冒烟测试：分别验证 `--mode single` 与 `--mode pipeline` 完整消费全部 300 帧（零丢帧、零死锁、exit 0）

## 3. 动手对比实验与现象观察（约 55 分钟，由用户实操观察）

- [x] 3.1 **实验 A（单线程 vs 流水线吞吐对比）**：分别在 `--work-ms 0` 与 `--work-ms 2` 下跑 `--mode single` vs `--mode pipeline`，记录真实耗时与 FPS（不预设多线程必快）
- [x] 3.2 **实验 B（慢消费与背压传导）**：在 `--work-ms 15 --pkt-cap 16 --frame-cap 8` 下观察 `FrameQueue` 满载阻塞 Decode 线程并逆向传导阻塞 Demux 线程的量化统计
- [x] 3.3 **实验 C & D（有界 vs 近似无界内存对比 & EOF 完整性）**：同样 `--work-ms 15`，对比 `--frame-cap 8` 与 `--frame-cap 300` 的 `peak_rss_mib` 内存反差，并核验全链路 `300 == 300 == 300` 优雅退出

## 4. 复盘记录与归档（约 30 分钟）

- [x] 4.1 收集用户对“音视频并发流水线 vs 昨天纯 FFmpeg API”的体感反转与方向判断，撰写 `notes/daily/day05.md`，并在 `notes/technology-map.md` 追加 Day 5 音视频引擎/WebRTC 抗弱网/硬件算力（SIMD/CUDA/NVENC/TensorRT）广度卡片
- [x] 4.2 更新 `PROGRESS.md`，校验所有文档无误

## Workflow follow-up

- 用户确认收尾后，执行 `openspec archive day05-media-pipeline --yes` 归档变更并同步主规范。
- 提交并推送至 `origin/main`。
