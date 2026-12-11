# Day 4：音视频基础与 FFmpeg 8.0.1 C++ 解封装解码器

本目录使用 WSL2 Ubuntu 26.04 LTS 上的 **FFmpeg 8.0.1 C API**（`libavformat 62.3` / `libavcodec 62.11` / `libavutil 60.8` / `libswscale 9.1`）与 C++17 RAII 实现单线程视频解封装与解码工具 `ff_demux_decode`，用于实测验证压缩比、B 帧 `DTS/PTS` 重排、EOF Drain 冲刷以及 `YUV420P → RGB24` 像素转换。

## 目录结构

```text
day04-ffmpeg/
├── CMakeLists.txt
├── README.md
├── scripts/
│   └── generate_samples.sh   # 1 秒生成含 B 帧与零 B 帧两段 720p 测试 MP4
└── src/
    ├── ffmpeg_raii.hpp       # FFmpeg C 指针的 std::unique_ptr 自定义删除器 + 错误转换
    └── main.cpp              # 解封装、解码、统计、Drain 开关与 PPM 帧导出
```

## 1. 生成本地对照素材与构建（产物外置至 `~/ffmpeg_builds/day04`）

在 WSL 终端中执行：

```bash
# 1) 生成含 B 帧与零 B 帧两段 1280x720 / 30fps / 150 帧测试片
bash /mnt/c/Users/xertion/Desktop/expiration/day04-ffmpeg/scripts/generate_samples.sh

# 2) 使用 CMake + Ninja 外置构建（GCC 15 -Wall -Wextra -Wpedantic 零告警）
cmake -S /mnt/c/Users/xertion/Desktop/expiration/day04-ffmpeg \
      -B ~/ffmpeg_builds/day04/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build ~/ffmpeg_builds/day04/build
```

## 2. 命令行用法

```bash
~/ffmpeg_builds/day04/build/ff_demux_decode <input_video> [options]

选项：
  --trace N                 打印前 N 个数据包与解码帧明细（默认 12，设为 0 关闭明细）
  --no-drain                故意跳过 EOF 冲刷（不发 nullptr 包），用于观察片尾丢帧
  --threads N               设置解码器 thread_count（默认 1，可改为 4 对比吞吐与缓冲）
  --dump-frame N <out.ppm>  将第 N 帧（0-based）转为 RGB24 并保存为二进制 PPM (P6)
```

## 3. 三组对比实验命令（WSL 终端直接复制运行）

先定义一个便捷变量：

```bash
BIN=~/ffmpeg_builds/day04/build/ff_demux_decode
SAMPLES=~/ffmpeg_builds/day04/samples
```

### 实验 A：压缩比、完整链路与解码吞吐（可选对比 1 线程 vs 4 线程）

```bash
# A1: 单线程基准（默认 --threads 1）
$BIN $SAMPLES/clip_bframes.mp4 --trace 12

# A2: 开启解码器内部 4 线程帧级并行，观察吞吐提速与首帧前 EAGAIN / Drain 帧数变化
$BIN $SAMPLES/clip_bframes.mp4 --trace 12 --threads 4
```

### 实验 B：B 帧重排与 `--no-drain` 片尾丢帧对照

```bash
# B1: 含 B 帧 + 正常 Drain（完整 150 帧）
$BIN $SAMPLES/clip_bframes.mp4 --trace 12

# B2: 含 B 帧 + 故意关闭 Drain（观察少解出片尾几帧！）
$BIN $SAMPLES/clip_bframes.mp4 --trace 0 --no-drain

# B3: 零 B 帧低延迟流（-bf 0 -tune zerolatency），观察 dts == pts 与最小缓冲
$BIN $SAMPLES/clip_nobframes.mp4 --trace 12
```

### 实验 C：像素转换（YUV420P → RGB24）导出 PPM 视觉闭环

```bash
# 导出第 30 帧（对应 1.00s 处）为无依赖 RGB24 PPM
$BIN $SAMPLES/clip_bframes.mp4 --trace 0 --dump-frame 30 ~/ffmpeg_builds/day04/frame30.ppm

# 验证文件头（P6 / 1280 720 / 255）与总字节数（header + 1280*720*3 = 2764800 + 16 = 2764816）
head -n 3 ~/ffmpeg_builds/day04/frame30.ppm
stat -c%s ~/ffmpeg_builds/day04/frame30.ppm

# 可选：顺手转成 PNG 复制到 Windows 桌面双击看一眼解码出的真实画面！
ffmpeg -y -hide_banner -loglevel error -i ~/ffmpeg_builds/day04/frame30.ppm ~/ffmpeg_builds/day04/frame30.png
```
