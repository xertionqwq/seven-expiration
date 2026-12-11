# Day 4 学习与实验记录：音视频基础与 FFmpeg 8.0.1 解封装解码

- **日期**：2026-12-11
- **探索方向**：音视频引擎基础（容器解封装、H.264 解码、像素格式与时间戳）
- **投入环境**：WSL2 Ubuntu 26.04.1 LTS (`resolute`) + **FFmpeg 8.0.1**（`libavformat 62.3.100`, `libavcodec 62.11.100`, `libavutil 60.8.100`, `libswscale 9.1.100`, `libx264`）+ GCC 15.2.0 (`-O3 -std=c++17 -Wall -Wextra -Wpedantic`) + CMake + Ninja

---

## 1. 新认识的技术概念（含精简记忆钩子）

- **封装格式（Container）vs 编码格式（Codec）**：`MP4 / MKV` 是“快递箱”（装视频轨、音频轨、时间索引）；`H.264 / H.265 / AV1` 是“真空压缩袋”（真正把原始像素压缩几十上百倍）。**Demux 拆箱，Decode 解压**。
- **`AVFormatContext` / `AVCodecContext`**：分别掌管解封装容器上下文与解码器状态机上下文（标准起手 6 连招：`open_input → find_stream_info → find_best_stream → alloc_context3 + parameters_to_context → open2 → read_frame / send_packet / receive_frame`）。
- **`AVPacket` vs `AVFrame`**：前者存压缩码流（几 KB~几十 KB），后者存原始像素图（720p `YUV420P` 固定 `1280 × 720 × 1.5 = 1,382,400 B ≈ 1.32 MiB`）。
- **`DTS`、`PTS` 与 `TimeBase`**：`DTS` 管解码顺序（单调递增），`PTS` 管显示顺序；两者都是整数刻度，真实秒数 = `ts * av_q2d(time_base)`（本实验 `1/15360` 秒）。
- **I / P / B 帧与 Drain（冲刷）**：I 帧独立编码；P 帧参考前帧；B 帧双向参考前后帧，导致编码文件里未来 P 帧先于 B 帧解码（`dts != pts`），解码器内部必须缓存帧做重排；读到文件 EOF 后必须发送 `avcodec_send_packet(ctx, nullptr)` 冲刷，否则片尾直接丢帧。
- **`YUV420P` vs `RGB24`**：人眼对亮度（Y）敏感、对色度（UV）迟钝，`YUV420P` 每像素仅需 `1.5 B`（比 `RGB24` 的 `3 B` 省一半带宽），渲染/存图时经 `libswscale` 转为 RGB。
- **帧级多线程解码的 `threads - 1` 流水线缓冲**：为了保序输出，开 `N` 条线程并行解码需要额外保留 `N - 1` 帧“在制品（WIP）”让所有线程同时满载，故吞吐翻倍但首帧延迟与 EOF Drain 帧数同步增加 `N - 1`。

---

## 2. Demo 目标、结构与核心数据流

- **源码目录**：`day04-ffmpeg/`（构建产物与本地生成的 MP4/PPM 素材统一外置至 `~/ffmpeg_builds/day04/`，不把二进制媒体提交进 Git）
- **核心文件**：
  - `src/ffmpeg_raii.hpp`：用 `std::unique_ptr` 自定义 deleter 托管 5 类 FFmpeg C 指针（`AVFormatContext`、`AVCodecContext`、`AVPacket`、`AVFrame`、`SwsContext`），配 `PacketUnrefGuard` 防止泄漏引用计数缓冲，并用 C++ 安全函数 `ff_err()` 替代 `-Wpedantic` 报错的 C 宏 `av_err2str`。
  - `src/main.cpp`：单线程解封装与解码器 `ff_demux_decode`，支持 `--trace N`、`--no-drain`、`--threads N`、`--dump-frame N <out.ppm>`。
  - `scripts/generate_samples.sh`：用本机 `ffmpeg` (`libx264`, `-nostdin`) 生成两段确定性 720p / 30 fps / 5 s（150 帧）测试片 `clip_bframes.mp4`（`-bf 2`, `2.00 MB`）与 `clip_nobframes.mp4`（`-bf 0 -tune zerolatency`, `2.99 MB`）。
- **核心数据流**：
  ```text
  MP4 文件 ─► AVFormatContext(av_read_frame) ─► AVPacket(压缩码流) ─► AVCodecContext(send/receive + EOF Drain)
                                                                           │
                                                                           ▼
                                                        AVFrame(YUV420P 1.32MiB) ─► libswscale ─► RGB24 PPM
  ```

---

## 3. 已完成功能

- [x] 核对本机 FFmpeg 8.0.1 头文件 API（`const AVCodec*`、`AV_FRAME_FLAG_KEY`、`avcodec_free_context`），零警告编译通过。
- [x] 验证非法文件路径优雅打印 `av_strerror` 并返回非零退出码（`rc=1`），无崩溃无泄漏。
- [x] 完成实验 A（压缩比与 1T vs 4T 吞吐/缓冲对照）、实验 B（B 帧重排、`--no-drain` 丢尾帧、零 B 帧低延迟对照）、实验 C（`libswscale` 导出第 30 帧 RGB24 PPM 并肉眼校验图像）。

---

## 4. 实验环境、变量与实际结果

> 注：测试素材由 FFmpeg `testsrc2` 合成（1280×720, 30 fps, 5 秒 = 150 帧, `-g 30 -crf 23`），画面规律性高于实拍电影，故压缩比偏高，但数量级对比与时间轴规律完全真实。

### 实验 A & B 定量汇总

| 实验 | 素材与参数 | `packets` (`dts!=pts`) | 解出 `frames` (`drained`) | 首帧前送包 / `EAGAIN` | 包均值 vs 原始帧（压缩比） | 耗时 / 吞吐 |
|---|---|---:|---:|---:|---|---:|
| **A1** | `clip_bframes.mp4`, `1T`, Drain ON | `150` (`150`) | **`150`** (`2`, `I=5 P=61 B=84`) | `3` / `2` | `13.3 KB` vs `1.32 MiB` (**103.6×**) | `274.40 ms` (**547 fps**) |
| **A2** | `clip_bframes.mp4`, `4T`, Drain ON | `150` (`150`) | **`150`** (`5`, `I=5 P=61 B=84`) | **`6`** / **`5`** | `13.3 KB` vs `1.32 MiB` (**103.6×**) | **`86.28 ms`** (**1738 fps**, **3.18×提速**) |
| **B1** | `clip_bframes.mp4`, `1T`, **`--no-drain`** | `150` (`150`) | **`148`** (`0`, **丢 2 帧 `P=59`**) | `3` / `2` | `13.3 KB` vs `1.32 MiB` (103.6×) | `254.87 ms` (581 fps) |
| **B2** | `clip_nobframes.mp4`, `1T`, Drain ON | `150` (**`0`**) | **`150`** (**`0`**, `I=5 P=145 B=0`) | **`1`** / **`0`** | **`19.9 KB`** vs `1.32 MiB` (**69.3×**) | `289.97 ms` (517 fps) |

- **关键观察与机制印证**：
  1. **B 帧重排铁证（A1）**：输入包 `dts` 递增（`-1024 → -512 → 0 → 512`），而 `pts` 乱序（`0.000s → 0.100s → 0.033s → 0.067s`）；解码器内部缓存 2 帧重排，吐出的 `[Frm]` `pts` 严格递增（`0.000s(I) → 0.033s(B) → 0.067s(B) → 0.100s(P)`）。
  2. **多线程吞吐 vs 首帧延迟权衡（A1 vs A2）**：`--threads 4` 提速 **3.18×**（`547 → 1738 fps`），但帧级并行需要多攒 `threads - 1 = 3` 帧流水线在制品，导致 `empty_EAGAIN` 从 `2` 涨到 `5`、EOF 冲刷帧数从 `2` 涨到 `5`。
  3. **Drain 必要性（A1 vs B1）**：关闭 Drain 后严格丢失片尾 2 帧（`150 → 148`，少了最后两张 P 帧 `#148/#149`）。
  4. **延迟 vs 码率权衡（A1 vs B2）**：零 B 帧实现喂 1 包出 1 帧（`0 EAGAIN, 0 drain, dts==pts`），但同 `-crf 23` 下文件体积从 `2.00 MB` 暴涨至 `2.99 MB`（码率 **+50%**）。

### 实验 C：`YUV420P → RGB24` 像素转换视觉闭环
- 导出第 30 帧（`1.000s`）：`sws+io = 3.14 ms`，输出 `frame30.ppm`。
- 校验头：`P6 / 1280 720 / 255`（16 字节）；校验总字节数：`2764816 B` = `16 + 1280 × 720 × 3`，精确吻合。
- 转 PNG 肉眼确认：彩条锐利无错位，左上角时间戳清晰显示 `00:00:01.000` 与帧号 `30`。

---

## 5. 遇到的问题与解决方法

1. **管道执行 `ffmpeg` 时被吞标准输入**：`generate_samples.sh` 最初未加 `-nostdin`，在通过管道运行 bash 脚本时 `ffmpeg` 默认读取 `stdin` 交互按键导致后续命令被吃掉；加上 `-nostdin` 彻底根治。
2. **A2 多线程延迟原因与 `--trace 12` 截断误读**：初看日志误以为第 6 包才出第 0 帧是“显示需要时间”以及末尾提前停止喂包；经逐行对照代码与流水线机制澄清为：`threads - 1 = 3` 帧级并行槽位缓冲，以及 `--trace 12` 仅打印前 12 个 Pkt 与前 12 个 Frm 造成的视觉截断。

---

## 6. 与已有知识体系的关联

- `std::unique_ptr` 自定义 deleter 托管 FFmpeg C 结构体 + `PacketUnrefGuard` 作用域归还，直接复用了 C++ RAII 与所有权管理功底（与 `Netlib` 资源生命周期管理一致）。
- `av_packet_unref` 底层是引用计数缓冲归还（类比 `std::shared_ptr` 释放计数），这也是明天 Day 5 跨线程传递 `AVPacket` / `AVFrame` 所有权的基础。
- 4 线程帧级解码需要 `threads - 1` 帧在制品才能满载保序输出，与后端/并发工程中的流水线并行度 vs 延迟权衡完全同源。

---

## 7. 尚未理解 / 待验证的问题

- 今天仅覆盖单线程解封装+软解码（尚未涉及并发队列背压、弱网传输、卡顿/花屏/音画同步等优化层），Day 5 将通过多线程生产-消费流水线继续检验 C++ 并发迁移体验。

---

## 8. 真实兴趣与学习难度感受（如实记录）

- **心智负担与兴趣反馈**：
  - 直观感受上，今天的心智负担“回到了 Day 1 Qt 的感觉”——FFmpeg 纯 C API 结构体和函数五花八门，连读视频都有繁琐的“标准起手 6 连招”，上手难度比 Day 2–3 的 ROS 2 更高。
  - **真实兴趣偏淡**：目前未提起多大兴趣，原因之一可能是今天还停留在基础解封装/解码 API 链路，尚未进入播放卡顿、花屏、音画不同步或传输性能调优等有成就感的实战问题。
- **对“三个月求职竞争力”的顾虑加重**：
  - 音视频领域不仅是知识点多，而且既多又复杂，如果校招面试普遍要求对大量概念（容器、编码、同步、传输协议、画质/卡顿排障）熟练掌握并讲清区别与场景，在仅剩三个月冲暑期实习的窗口下，**原有顾虑反而加重了**。（后续需结合 Day 5 多线程流水线体验与真实 JD 区分“播放器/客户端岗”与“RTC 传输/服务端岗”的不同门槛再做综合评判。）

---

## 9. 后续若深耕该方向需补充的知识

- **方向分化认知**：音视频并非铁板一块，主要分 4 条线——① 编解码算法（偏硕博）、② 播放器/剪辑媒体引擎（重 FFmpeg/同步/硬解/渲染）、③ **RTC 实时传输与流媒体服务端**（重 UDP/RTP/拥塞控制/NACK/FEC/Jitter Buffer，与 `Netlib` 网络功底最近、对 FFmpeg 繁琐 API 依赖较低）、④ 端侧 AI + 硬件编解码管线。
- Day 5 优先体验媒体引擎的多线程流水线、有界阻塞队列、背压与 `AVPacket`/`AVFrame` 跨线程所有权管理。
