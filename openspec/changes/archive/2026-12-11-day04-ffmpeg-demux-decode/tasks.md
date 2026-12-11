# Tasks

## 1. 工程骨架与本地测试素材生成（约 20 分钟）

- [x] 1.1 创建 `day04-ffmpeg/CMakeLists.txt`（通过 `PkgConfig` 查找 `libavformat`/`libavcodec`/`libavutil`/`libswscale`，开启 `-Wall -Wextra -Wpedantic`）与 `day04-ffmpeg/README.md`，确认构建与实验命令清晰完整
- [x] 1.2 创建 `day04-ffmpeg/scripts/generate_samples.sh`，在 WSL 外置目录 `~/ffmpeg_builds/day04/samples/` 生成 `clip_bframes.mp4`（`-bf 2`）与 `clip_nobframes.mp4`（`-bf 0 -tune zerolatency`），并用 `ffprobe` 验证两者均为 1280×720 / 30 fps / 150 帧

## 2. RAII 封装与单线程解封装解码器实现（约 50 分钟）

- [x] 2.1 实现 `day04-ffmpeg/src/ffmpeg_raii.hpp`（`AVFormatContext`/`AVCodecContext`/`AVPacket`/`AVFrame`/`SwsContext` 自定义删除器 `std::unique_ptr` 别名与 C++ 安全 `ff_err` 封装）
- [x] 2.2 实现 `day04-ffmpeg/src/main.cpp`（打开容器、查流、解码循环、前 N 帧 `DTS/PTS`/I-P-B/字节数明细、可切换 `--no-drain` 与 `--threads N`、以及 `libswscale` 导出 `--dump-frame N <out.ppm>`），在 `~/ffmpeg_builds/day04/build` 编译零告警通过
- [x] 2.3 运行冒烟测试：验证非法路径优雅报错退出非零，以及对 `clip_bframes.mp4` 完整解码 150 帧无崩溃无泄漏

## 3. 动手对比实验与现象分析（约 50 分钟，由用户实操观察）

- [x] 3.1 **实验 A（压缩比与解码吞吐）**：解码 `clip_bframes.mp4`，观察并记录 `AVPacket` 均值字节 vs `AVFrame`（`1382400` B）压缩比、总耗时与 FPS（并可选对照 `--threads 1` vs `--threads 4`）
- [x] 3.2 **实验 B（B 帧重排与 `--no-drain` 丢尾帧）**：对比 `clip_bframes.mp4`（默认 vs `--no-drain`）与 `clip_nobframes.mp4` 的 `DTS/PTS`、I/P/B 帧顺序、`EAGAIN` 缓冲次数与冲刷帧数
- [x] 3.3 **实验 C（像素转换视觉闭环）**：导出第 30 帧 RGB24 `.ppm`，验证文件头与字节数（header + `1280*720*3`）并转换成可查看图像确认画面正确

## 4. 复盘记录与归档（约 30 分钟）

- [x] 4.1 收集用户对音视频 C API 入门难度与真实兴趣的主观反馈，撰写 `notes/daily/day04.md`，并在 `notes/technology-map.md` 追加 Day 4 音视频广度卡片（FFmpeg vs GStreamer、RTMP/RTSP/RTP/RTCP、WebRTC、硬件编解码）
- [x] 4.2 更新 `PROGRESS.md`，校验所有文档无误

## Workflow follow-up

- 用户确认收尾后，执行 `openspec archive day04-ffmpeg-demux-decode --yes` 归档变更并同步主规范。
- 提交并推送至 `origin/main`。
