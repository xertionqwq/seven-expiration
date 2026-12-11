# 视频文件怎么一步步变成屏幕上的一帧画面？ {#day04-ffmpeg}

视频播放的核心是一条**解封装再解码**的流水线。先剥开 MP4 容器取出压缩包 `AVPacket`，再送进解码器还原成原始像素 `AVFrame`。

- MP4 只是装流数据的盒子，H.264 才是画面压缩算法，两者属于不同层级。[](source:ffmpeg-docs)
- 720p 未压缩 YUV420P 每帧占 1,382,400 字节（约 1.32 MB），压缩后常降至几 KB 到几十 KB。
- 含 B 帧的视频解码顺序与显示顺序不同，读完文件必须给解码器送空包冲刷（Drain）。[](source:ffmpeg-8-headers)
- 用 `std::unique_ptr` 自定义删除器托管 C 指针，能把 C++ RAII 无缝迁移到 FFmpeg 开发。

@answer scope="Day 4 · WSL2 FFmpeg 8.0.1 · 本地 MP4 视频解码"
@meta locale=zh-CN style=clean
@source ffmpeg-docs title="FFmpeg 官方文档与 API 示例" url=https://ffmpeg.org/doxygen/trunk/examples.html
@source ffmpeg-8-headers title="本机 WSL2 FFmpeg 8.0.1 头文件核验（libavformat 62.3 / libavcodec 62.11 / libswscale 9.1）"

## 一段 MP4 在代码里经历了哪几步？ {#pipeline}

@architecture id=ffmpeg-pipeline title="FFmpeg 视频解封装、解码与色彩转换链路"
| role frontend | 输入媒体文件 |
| role messagebus | 解封装层（libavformat） |
| role backend | 解码层（libavcodec） |
| role external | 色彩转换与落盘（libswscale） |
| mp4 | 本地 MP4 文件 | frontend |
| fmt | AVFormatContext | messagebus | source:ffmpeg-8-headers |
| pkt | 压缩包 AVPacket | messagebus |
| codec | AVCodecContext | backend | source:ffmpeg-8-headers |
| frame | 原始帧 AVFrame | backend |
| sws | SwsContext 色彩转换 | external | source:ffmpeg-8-headers |
| ppm | RGB24 图像文件 | external |
| mp4 > fmt | avformat_open_input |
| fmt > pkt | av_read_frame |
| pkt > codec | avcodec_send_packet | emphasis |
| codec > frame | avcodec_receive_frame | emphasis |
| frame > sws | YUV420P 转 RGB24 |
| sws > ppm | 写出 PPM 验证帧 |

@steps id=pipeline-steps
| st1 | AVFormatContext | 打开容器并探测流信息，再用 `av_find_best_stream` 找到视频流索引与解码器。 | ffmpeg-pipeline | fmt |
| st2 | 压缩包 AVPacket | 每次调用 `av_read_frame` 读出一包编码后的 H.264 压缩数据，只保留视频流并过滤其他流。 | ffmpeg-pipeline | pkt |
| st3 | AVCodecContext | 把压缩包送入 `avcodec_send_packet`，解码器按参考帧关系重建画面。 | ffmpeg-pipeline | codec |
| st4 | 原始帧 AVFrame | 循环调用 `avcodec_receive_frame` 取出还原后的 YUV420P 像素、帧类型和 PTS 时间戳。 | ffmpeg-pipeline | frame |
| st5 | SwsContext 色彩转换 | 抽选目标帧调用 `sws_scale`，把存储友好的 YUV420P 转换成显示器友好的 RGB24 并存为 `.ppm`。 | ffmpeg-pipeline | sws |

## 最容易混淆的四组音视频概念怎么区分？ {#core-concepts}

| 概念对照 | 核心分工 | 一句话记忆锚点 |
| --- | --- | --- |
| 封装格式 vs 编码格式 | `MP4 / MKV` 管打包与索引；`H.264 / H.265 / AV1` 管像素压缩 | 封装是“快递箱”，编码是“真空压缩袋” {good:先拆箱再解压} |
| `AVPacket` vs `AVFrame` | 前者装压缩码流（几 KB）；后者装原始像素（720p 约 1.32 MB） | `AVPacket` 是压缩包，`AVFrame` 是展开后的高清位图 |
| `DTS` vs `PTS` 与 `TimeBase` | `DTS` 管何时解码，`PTS` 管何时显示；真实秒数 = `pts * time_base` | `TimeBase` 是刻度尺（如 `1/15360` 秒），`PTS` 是刻度数 |
| `YUV420P` vs `RGB24` | Y 存亮度、UV 降采样存色度，每像素仅 1.5 字节；RGB 需 3 字节 | 人眼对明暗更敏感，YUV420P 直接省去一半带宽 {good:视频主流格式} |

## 为什么含 B 帧的视频必须做解码器冲刷（Drain）？ {#bframe-drain}

B 帧需要同时参考前面和后面的画面才能解码。[](source:ffmpeg-docs) 所以解码器必须先把后面的 P 帧解出来缓存着，这造成 `DTS` 与 `PTS` 错位，也在文件末尾留下尚未吐出的帧。

@sequence id=drain-flow title="带 B 帧时的送包、EAGAIN 缓存与 EOF 冲刷"
| role frontend | 解封装循环 |
| role backend | H.264 解码器 |
| actor demux | 解封装循环 | frontend |
| actor dec | H.264 解码器 | backend |
| phase | 正常喂包阶段（有 B 帧重排） |
| demux | dec | send_packet(I0 / P3) |
| dec | demux | receive_frame → EAGAIN（先缓存等参考） | return |
| demux | dec | send_packet(B1 / B2) |
| dec | demux | receive_frame → 吐出重排后的画面帧 | return |
| phase | 文件读到 EOF 后的冲刷阶段（Drain） |
| demux | dec | send_packet(nullptr) 通知无新包 | emphasis |
| dec | demux | 循环 receive_frame 吐完最后缓存帧 | return |
| dec | demux | 返回 AVERROR_EOF 彻底结束 | return |

@callout level=warning title="FFmpeg 8.0.1 C API 四个必避坑点"
| C++ 包含 FFmpeg 头文件必须包在 `extern "C"` 里，避免函数名改编导致链接失败。 |
| FFmpeg 5.0+ 中 `av_find_best_stream` 输出 `const AVCodec*`，释放上下文用 `avcodec_free_context`。 |
| 每次 `av_read_frame` 后必须调 `av_packet_unref` 归还引用计数缓冲，否则内存立刻泄漏。 |
| 忘记在 EOF 发送 `avcodec_send_packet(ctx, nullptr)` 会直接丢失片尾最后几帧。 |

## Day 4 需要亲手验证的三个实验 {#day4-checklist}

- [ ] **实验 A（压缩比与解码吞吐）**：解码本地生成的 720p H.264 MP4，实测 `AVPacket` 均值字节数 vs `AVFrame` 原始字节数（1.32 MB），统计总解码耗时与解码 FPS。
- [ ] **实验 B（B 帧重排与 `--no-drain` 丢尾帧）**：对比带 B 帧（`clip_bframes.mp4`）与零 B 帧（`clip_nobframes.mp4`）的 `DTS/PTS` 差异与 `EAGAIN` 次数，并用 `--no-drain` 亲眼验证片尾丢帧。
- [ ] **实验 C（像素转换视觉闭环）**：用 `libswscale` 将指定一帧 `YUV420P` 转为 `RGB24` 写出 `.ppm` 并查看解码画面。
