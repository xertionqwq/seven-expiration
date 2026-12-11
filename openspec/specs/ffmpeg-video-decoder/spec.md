# ffmpeg-video-decoder Specification

## Purpose

提供基于 FFmpeg 8.0.1 C API 与 C++17 RAII 的本地视频解封装、解码、B 帧重排与 Drain 冲刷对照、压缩比统计及单帧 RGB24 PPM 导出能力，用于实测理解从 MP4 容器到原始像素帧的完整媒体处理链路。

## Requirements

### Requirement: Demux container metadata and decode all video frames
The system SHALL open a local video file, locate the best video stream and matching decoder, report container and video stream metadata (codec, resolution, pixel format, stream time base, duration), decode all video packets into raw frames, and report total packet count, frame count, compression ratio, and decode throughput (ms and FPS).

#### Scenario: Decode 720p H.264 MP4 with full metrics summary
- **WHEN** `ff_demux_decode` runs on a 150-frame 1280x720 H.264 MP4 clip with default options
- **THEN** it prints stream metadata, compares average compressed `AVPacket` bytes against uncompressed `AVFrame` bytes (`1382400` B for 720p YUV420P), decodes all 150 frames with exit code 0, and reports total decode time and effective FPS

### Requirement: Inspect packet DTS/PTS reordering and decoder draining
The system SHALL print per-packet and per-frame timing details (DTS, PTS, seconds via `time_base`, packet bytes, picture type I/P/B, and keyframe marker) for the first configurable N entries, and SHALL support a `--no-drain` flag to compare complete EOF draining against omitted draining.

#### Scenario: Observe B-frame DTS/PTS difference and EAGAIN buffering
- **WHEN** `ff_demux_decode` runs on `clip_bframes.mp4` (`-bf 2`) with `--trace 12`
- **THEN** the output shows packets where `dts != pts`, initial `avcodec_receive_frame` `EAGAIN` buffering before the first frame emits, and decoded frames containing I, P, and B picture types

#### Scenario: Verify missing trailing frames when omitting EOF drain
- **WHEN** `ff_demux_decode` runs on `clip_bframes.mp4` with `--no-drain` versus default drain mode
- **THEN** default mode emits all 150 frames (including frames flushed after sending `nullptr`), whereas `--no-drain` emits strictly fewer frames because buffered frames remain inside the decoder

#### Scenario: Compare zero-B-frame stream against B-frame stream
- **WHEN** `ff_demux_decode` runs on `clip_nobframes.mp4` (`-bf 0 -tune zerolatency`)
- **THEN** packets show `dts == pts`, frames consist only of I and P types, and decoder buffering delay before the first output frame is minimized

### Requirement: Convert and export a target decoded frame to RGB24 PPM
The system SHALL support `--dump-frame <index> <output.ppm>` to convert the specified decoded frame from its native pixel format (e.g., `yuv420p`) into `RGB24` using `libswscale` and write a valid binary PPM (`P6`) image file.

#### Scenario: Export frame 30 as RGB24 PPM
- **WHEN** `ff_demux_decode` runs with `--dump-frame 30 ~/ffmpeg_builds/day04/frame30.ppm`
- **THEN** the output file begins with `P6\n1280 720\n255\n` and has total byte size equal to header size plus `1280 * 720 * 3` bytes

### Requirement: Strict C++ RAII resource management and error handling
The system SHALL wrap all FFmpeg C resources (`AVFormatContext`, `AVCodecContext`, `AVPacket`, `AVFrame`, `SwsContext`) in RAII smart pointers with custom deleters, unref every packet after processing, check FFmpeg error codes with readable `av_err2str`-equivalent messages, and compile with zero warnings under `-Wall -Wextra -Wpedantic`.

#### Scenario: Handle invalid input path gracefully
- **WHEN** `ff_demux_decode` is invoked with a non-existent file path
- **THEN** it prints a readable FFmpeg error message to stderr and exits with a non-zero status code without leaking memory or crashing
