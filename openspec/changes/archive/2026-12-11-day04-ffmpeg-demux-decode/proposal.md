# Proposal

## Why

进入音视频垂直方向探索第一天（Day 4），需要亲手使用现代 FFmpeg 8.0.1 C API 跑通“MP4 解封装 → H.264 解码 → 像素转换”最小链路，评估该领域的真实入门门槛与 C++ 系统能力迁移度。

## What Changes

- 在独立目录 `day04-ffmpeg/` 下构建 C++17 + CMake 工程，使用 `pkg-config` 链接本机 FFmpeg 8.0.1（`libavformat`/`libavcodec`/`libavutil`/`libswscale`）。
- 提供一键脚本用本机 `ffmpeg` (`libx264`) 生成两段 720p 5 秒（150 帧）本地对照 MP4：`clip_bframes.mp4`（含 B 帧）与 `clip_nobframes.mp4`（零 B 帧低延迟）。
- 实现单线程解封装与解码工具 `ff_demux_decode`：打印容器/流元数据、`AVPacket` vs `AVFrame` 字节数对比、前 N 帧 `DTS/PTS`/帧类型明细、总解码耗时与 FPS；支持 `--no-drain` 开关验证片尾冲刷差异，以及 `--dump-frame N <out.ppm>` 导出 RGB24 验证图像。

### 非目标（Out of Scope）

- 不实现多线程流水线与阻塞队列（留待 Day 5）。
- 不实现音频解码、SDL 窗口渲染、音画同步（AV Sync）、硬件加速（NVDEC/VAAPI）或编码算法细节。
- 不修改或复用 `Netlib` 与 `Tiny_KV`。

## Capabilities

### New Capabilities
- `ffmpeg-video-decoder`: 基于 FFmpeg 8.0.1 C API 与 C++ RAII 的单线程 MP4 视频解封装、H.264 解码、B 帧重排/Drain 冲刷对照及 PPM 帧导出能力。

### Modified Capabilities
- （无）

## Impact

- 新增 `day04-ffmpeg/` 目录（构建与生成的临时 MP4/PPM 产物放在 WSL 原生外置目录 `~/ffmpeg_builds/day04/`，不把二进制媒体文件提交进 Git）。
- 仅使用 WSL2 已验证安装的 FFmpeg 8.0.1 与 GCC 15，无需 `sudo` 或新增依赖。
