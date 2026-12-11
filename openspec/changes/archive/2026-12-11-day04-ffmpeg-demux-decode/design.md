# Design

## Context

参见 `proposal.md - Why`。本机 WSL2 Ubuntu 26.04 LTS 安装了 **FFmpeg 8.0.1**（`libavformat 62.3.100`、`libavcodec 62.11.100`、`libavutil 60.8.100`、`libswscale 9.1.100`）和 GCC 15.2.0。所有接口已对照本机 `/usr/include/x86_64-linux-gnu/libav*` 实测确认，不复用 FFmpeg 4.x/5.x 废弃接口。

## Goals / Non-Goals

**Goals:**
- 单一轻量可执行文件 `ff_demux_decode`（配一个极简 RAII 包装头 `ffmpeg_raii.hpp` + 主流程 `main.cpp`）完成全部 3 个实验。
- 使用外置构建与媒体目录 `~/ffmpeg_builds/day04/`，保持 Git 仓库零大体积视频/图片垃圾。
- 严格区分“解封装+解码”与“写盘导出”计时，保证吞吐率指标真实可信。

**Non-Goals:**
- 不在 Day 4 引入多线程或阻塞队列（为 Day 5 保留干净单线程基线，便于 Day 5 做单线程 vs 多线程流水线吞吐对比！）。
- 不依赖 SDL2/OpenCV/libpng 等额外图像显示库，PPM (`P6`) 10 行原生 C++ 即可写出并可被 `ffmpeg`/看图工具验证。

## Decisions

### 1. C++17 RAII 托管 FFmpeg C 资源（`ffmpeg_raii.hpp`）
- **选择理由**：FFmpeg 是纯 C 库，早期返回极易遗漏 `avformat_close_input` / `avcodec_free_context` / `av_packet_free` / `av_frame_free` / `sws_freeContext`。使用 5 个零开销 `struct Deleter` + `std::unique_ptr` 别名，把既有 C++ RAII 工程习惯自然迁移到 C 媒体库。
- **FFmpeg 8.0.1 兼容性要点**：
  - 头文件全部包裹在 `extern "C" { ... }` 中。
  - 使用 `const AVCodec* decoder = nullptr;` 接收 `av_find_best_stream`。
  - 关键帧检测使用 `frame->flags & AV_FRAME_FLAG_KEY`（替代旧版已移除的 `frame->key_frame`）。
  - 帧类型使用 `av_get_picture_type_char(frame->pict_type)`；像素格式名使用 `av_get_pix_fmt_name(...)`；原始未压缩帧字节数使用 `av_image_get_buffer_size(..., align=1)`。
  - 不使用 C 宏 `av_err2str()`（在 C++17 `-Wpedantic` 下因复合字面量报错），封装安全 C++ 函数 `ff_err(int errnum)` 调用 `av_strerror`。

### 2. 测试素材生成脚本（`scripts/generate_samples.sh`）
- 使用本机 `ffmpeg` + `libx264` 1 秒生成两段确定性 720p 30fps 5 秒（150 帧）测试片：
  - `clip_bframes.mp4`：`testsrc2=size=1280x720:rate=30`（带动态跳秒计时器和彩条，导出的 PPM 帧一眼能看出是第几帧！），`-c:v libx264 -pix_fmt yuv420p -g 30 -bf 2 -crf 23`。
  - `clip_nobframes.mp4`：同样画面，`-c:v libx264 -pix_fmt yuv420p -g 30 -bf 0 -tune zerolatency -crf 23`。
- 放在 `~/ffmpeg_builds/day04/samples/` 下，完全不污染 Git 仓库，且可复用于 Day 5 多线程流水线压测！

### 3. 解码循环与精确 Drain / 统计设计
- `av_read_frame()` 只处理 `pkt->stream_index == video_stream_idx`，每轮处理完毕通过作用域守卫自动调用 `av_packet_unref(pkt)`。
- 统计 `send_packet` 后连续 `receive_frame` 的 `EAGAIN` 计数（体现 B 帧重排憋帧）与每次解出的帧数。
- EOF 阶段：除非用户显式传 `--no-drain`，否则调用 `avcodec_send_packet(codec_ctx, nullptr)` 并持续 `avcodec_receive_frame` 直到 `AVERROR_EOF`，单独记录 `drained_frames` 数量，让“为什么必须 Drain”一目了然。
- 计时：仅对主解码循环（含 Drain，剔除 PPM 磁盘写入）计时，记录总耗时 `ms`、单帧平均 `ms/frame` 与解码吞吐 `fps`。

## Risks / Trade-offs

- **[Risk] `testsrc2` 画面规律性较强，导致 H.264 压缩率比实拍电影更高（packet 偏小）** → **Mitigation**：在实验记录中如实注明素材为 `testsrc2` 合成测试源，同时压缩比几十至上百倍的量级直觉依然完全成立。
- **[Risk] 多线程软件解码（FFmpeg 内置 `thread_count`）默认行为可能影响单帧延迟与缓冲深度** → **Mitigation**：在日志中显式打印 `codec_ctx->thread_count`，并提供可选 `--threads N`（默认 `1` 保证行为最清晰可复现，便于观察纯粹的 B 帧重排与 Day 5 的单/多线程对照，亦可手工改 `--threads 4` 顺手观察解码器内部多线程缓冲变化！）。
