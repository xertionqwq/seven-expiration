#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

#include "ffmpeg_raii.hpp"

namespace {

struct Options {
  std::string input_path;
  int trace_limit = 12;
  bool no_drain = false;
  int threads = 1;
  int64_t dump_frame_idx = -1;
  std::string dump_ppm_path;
};

void print_usage(const char* prog) {
  std::cerr << "Usage: " << prog << " <input_video> [options]\n"
            << "Options:\n"
            << "  --trace N                 Trace first N packets/frames (default: 12, 0=off)\n"
            << "  --no-drain                Skip EOF drain (avcodec_send_packet nullptr)\n"
            << "  --threads N               Decoder thread_count (default: 1, 0=auto)\n"
            << "  --dump-frame N <out.ppm>  Convert frame N (0-based) to RGB24 PPM\n";
}

bool parse_args(int argc, char** argv, Options& opt) {
  if (argc < 2) {
    return false;
  }
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "-h" || arg == "--help") {
      return false;
    } else if (arg == "--trace") {
      if (i + 1 >= argc) return false;
      opt.trace_limit = std::atoi(argv[++i]);
    } else if (arg == "--no-drain") {
      opt.no_drain = true;
    } else if (arg == "--threads") {
      if (i + 1 >= argc) return false;
      opt.threads = std::atoi(argv[++i]);
    } else if (arg == "--dump-frame") {
      if (i + 2 >= argc) return false;
      opt.dump_frame_idx = std::atoll(argv[++i]);
      opt.dump_ppm_path = argv[++i];
    } else if (!arg.empty() && arg[0] == '-') {
      std::cerr << "Unknown option: " << arg << "\n";
      return false;
    } else if (opt.input_path.empty()) {
      opt.input_path = arg;
    } else {
      std::cerr << "Unexpected positional argument: " << arg << "\n";
      return false;
    }
  }
  return !opt.input_path.empty();
}

bool dump_frame_to_ppm(const AVFrame* frame, const std::string& out_path, std::string& err_out) {
  const auto src_fmt = static_cast<AVPixelFormat>(frame->format);
  if (src_fmt == AV_PIX_FMT_NONE || frame->width <= 0 || frame->height <= 0) {
    err_out = "invalid frame dimensions or pixel format";
    return false;
  }

  ffwrap::SwsCtxPtr sws_ctx(sws_getContext(
      frame->width,
      frame->height,
      src_fmt,
      frame->width,
      frame->height,
      AV_PIX_FMT_RGB24,
      SWS_BILINEAR,
      nullptr,
      nullptr,
      nullptr));
  if (!sws_ctx) {
    err_out = "sws_getContext failed";
    return false;
  }

  const int rgb_bytes = av_image_get_buffer_size(AV_PIX_FMT_RGB24, frame->width, frame->height, 1);
  if (rgb_bytes < 0) {
    err_out = "av_image_get_buffer_size failed: " + ffwrap::ff_err(rgb_bytes);
    return false;
  }

  std::vector<uint8_t> rgb_buf(static_cast<size_t>(rgb_bytes));
  uint8_t* dst_data[4]{};
  int dst_linesize[4]{};
  const int fill_rc = av_image_fill_arrays(
      dst_data, dst_linesize, rgb_buf.data(), AV_PIX_FMT_RGB24, frame->width, frame->height, 1);
  if (fill_rc < 0) {
    err_out = "av_image_fill_arrays failed: " + ffwrap::ff_err(fill_rc);
    return false;
  }

  sws_scale(
      sws_ctx.get(),
      frame->data,
      frame->linesize,
      0,
      frame->height,
      dst_data,
      dst_linesize);

  std::ofstream ofs(out_path, std::ios::binary);
  if (!ofs) {
    err_out = "failed to open output file: " + out_path;
    return false;
  }
  ofs << "P6\n" << frame->width << " " << frame->height << "\n255\n";
  const int row_bytes = frame->width * 3;
  for (int y = 0; y < frame->height; ++y) {
    ofs.write(reinterpret_cast<const char*>(dst_data[0] + y * dst_linesize[0]), row_bytes);
  }
  if (!ofs.good()) {
    err_out = "failed while writing PPM bytes";
    return false;
  }
  return true;
}

struct DecodeStats {
  int64_t packets = 0;
  int64_t dts_neq_pts_packets = 0;
  int64_t total_pkt_bytes = 0;
  int min_pkt_bytes = std::numeric_limits<int>::max();
  int max_pkt_bytes = 0;

  int64_t frames = 0;
  int64_t drained_frames = 0;
  int64_t i_frames = 0;
  int64_t p_frames = 0;
  int64_t b_frames = 0;
  int64_t other_frames = 0;

  int64_t empty_eagain_after_send = 0;
  int64_t packets_before_first_frame = 0;
  int raw_frame_bytes = 0;

  bool dumped = false;
  double dump_ms = 0.0;
};

}  // namespace

int main(int argc, char** argv) {
  Options opt;
  if (!parse_args(argc, argv, opt)) {
    print_usage(argv[0]);
    return 1;
  }

  // 1. 打开媒体容器（Demux）
  AVFormatContext* raw_fmt = nullptr;
  int rc = avformat_open_input(&raw_fmt, opt.input_path.c_str(), nullptr, nullptr);
  if (rc < 0) {
    std::cerr << "[Error] avformat_open_input('" << opt.input_path
              << "') failed: " << ffwrap::ff_err(rc) << "\n";
    return 1;
  }
  ffwrap::FormatCtxPtr fmt_ctx(raw_fmt);

  rc = avformat_find_stream_info(fmt_ctx.get(), nullptr);
  if (rc < 0) {
    std::cerr << "[Error] avformat_find_stream_info failed: " << ffwrap::ff_err(rc) << "\n";
    return 1;
  }

  // 2. 查找最佳视频流与匹配解码器（FFmpeg 5+ 使用 const AVCodec*）
  const AVCodec* decoder = nullptr;
  const int video_idx =
      av_find_best_stream(fmt_ctx.get(), AVMEDIA_TYPE_VIDEO, -1, -1, &decoder, 0);
  if (video_idx < 0 || decoder == nullptr) {
    std::cerr << "[Error] av_find_best_stream(VIDEO) failed: " << ffwrap::ff_err(video_idx)
              << "\n";
    return 1;
  }

  AVStream* video_stream = fmt_ctx->streams[video_idx];
  const AVRational time_base = video_stream->time_base;

  // 3. 创建并打开解码器上下文
  ffwrap::CodecCtxPtr codec_ctx(avcodec_alloc_context3(decoder));
  if (!codec_ctx) {
    std::cerr << "[Error] avcodec_alloc_context3 failed\n";
    return 1;
  }
  rc = avcodec_parameters_to_context(codec_ctx.get(), video_stream->codecpar);
  if (rc < 0) {
    std::cerr << "[Error] avcodec_parameters_to_context failed: " << ffwrap::ff_err(rc) << "\n";
    return 1;
  }
  codec_ctx->thread_count = opt.threads;

  rc = avcodec_open2(codec_ctx.get(), decoder, nullptr);
  if (rc < 0) {
    std::cerr << "[Error] avcodec_open2 failed: " << ffwrap::ff_err(rc) << "\n";
    return 1;
  }

  const char* pix_fmt_name = av_get_pix_fmt_name(codec_ctx->pix_fmt);
  const double duration_sec =
      fmt_ctx->duration != AV_NOPTS_VALUE
          ? static_cast<double>(fmt_ctx->duration) / static_cast<double>(AV_TIME_BASE)
          : 0.0;
  const double avg_fps =
      video_stream->avg_frame_rate.den > 0 ? av_q2d(video_stream->avg_frame_rate) : 0.0;

  std::cout << "[MediaInfo] container=" << (fmt_ctx->iformat ? fmt_ctx->iformat->name : "unknown")
            << " | stream=#" << video_idx << " | codec=" << decoder->name
            << " | size=" << codec_ctx->width << "x" << codec_ctx->height
            << " | pix_fmt=" << (pix_fmt_name ? pix_fmt_name : "unknown")
            << " | fps=" << std::fixed << std::setprecision(2) << avg_fps
            << " | time_base=" << time_base.num << "/" << time_base.den
            << " | duration=" << duration_sec << "s"
            << " | threads=" << codec_ctx->thread_count
            << " | drain=" << (opt.no_drain ? "OFF" : "ON") << "\n";

  ffwrap::PacketPtr pkt(av_packet_alloc());
  ffwrap::FramePtr frame(av_frame_alloc());
  if (!pkt || !frame) {
    std::cerr << "[Error] failed to allocate AVPacket or AVFrame\n";
    return 1;
  }

  DecodeStats stats;

  auto consume_frames = [&](bool is_drain) -> bool {
    int produced_this_call = 0;
    while (true) {
      const int recv_rc = avcodec_receive_frame(codec_ctx.get(), frame.get());
      if (recv_rc == AVERROR(EAGAIN)) {
        if (!is_drain && produced_this_call == 0) {
          ++stats.empty_eagain_after_send;
          if (stats.packets <= opt.trace_limit) {
            std::cout << "  -> receive_frame: EAGAIN (decoder buffering for reorder/threads)\n";
          }
        }
        return true;
      }
      if (recv_rc == AVERROR_EOF) {
        return true;
      }
      if (recv_rc < 0) {
        std::cerr << "[Error] avcodec_receive_frame failed: " << ffwrap::ff_err(recv_rc) << "\n";
        return false;
      }

      ++produced_this_call;
      const int64_t frame_idx = stats.frames++;
      if (is_drain) {
        ++stats.drained_frames;
      }
      if (frame_idx == 0) {
        stats.packets_before_first_frame = stats.packets;
      }

      const char pic_type = av_get_picture_type_char(frame->pict_type);
      switch (frame->pict_type) {
        case AV_PICTURE_TYPE_I: ++stats.i_frames; break;
        case AV_PICTURE_TYPE_P: ++stats.p_frames; break;
        case AV_PICTURE_TYPE_B: ++stats.b_frames; break;
        default: ++stats.other_frames; break;
      }

      const auto fmt_enum = static_cast<AVPixelFormat>(frame->format);
      const int raw_bytes = av_image_get_buffer_size(fmt_enum, frame->width, frame->height, 1);
      if (raw_bytes > 0) {
        stats.raw_frame_bytes = raw_bytes;
      }

      const bool is_key = (frame->flags & AV_FRAME_FLAG_KEY) != 0;
      if (frame_idx < opt.trace_limit || (is_drain && opt.trace_limit > 0)) {
        const char* f_pix = av_get_pix_fmt_name(fmt_enum);
        std::cout << (is_drain ? "[Drain Frm #" : "[Frm #") << std::setw(3) << frame_idx << "] "
                  << "type=" << pic_type << (is_key ? "(KEY)" : "     ")
                  << " | pts=" << std::setw(6) << ffwrap::ts_to_str(frame->pts)
                  << " (" << ffwrap::ts_to_sec(frame->pts, time_base) << ")"
                  << " | " << frame->width << "x" << frame->height
                  << " " << (f_pix ? f_pix : "?")
                  << " | raw=" << raw_bytes << "B\n";
      }

      if (opt.dump_frame_idx >= 0 && frame_idx == opt.dump_frame_idx) {
        const auto dump_t0 = std::chrono::steady_clock::now();
        std::string dump_err;
        if (!dump_frame_to_ppm(frame.get(), opt.dump_ppm_path, dump_err)) {
          std::cerr << "[Error] dump_frame_to_ppm failed: " << dump_err << "\n";
          av_frame_unref(frame.get());
          return false;
        }
        const auto dump_t1 = std::chrono::steady_clock::now();
        stats.dump_ms = std::chrono::duration<double, std::milli>(dump_t1 - dump_t0).count();
        stats.dumped = true;
        std::cout << "[DumpFrame] frame=#" << frame_idx
                  << " -> " << opt.dump_ppm_path
                  << " (RGB24 " << frame->width << "x" << frame->height
                  << ", sws+io=" << std::fixed << std::setprecision(2) << stats.dump_ms
                  << "ms)\n";
      }

      av_frame_unref(frame.get());
    }
  };

  // 4. 主循环：读取压缩包 AVPacket 并送入解码器
  const auto t_start = std::chrono::steady_clock::now();

  while (true) {
    const int read_rc = av_read_frame(fmt_ctx.get(), pkt.get());
    if (read_rc == AVERROR_EOF) {
      break;
    }
    if (read_rc < 0) {
      std::cerr << "[Error] av_read_frame failed: " << ffwrap::ff_err(read_rc) << "\n";
      return 1;
    }
    ffwrap::PacketUnrefGuard unref_guard(pkt.get());

    if (pkt->stream_index != video_idx) {
      continue;
    }

    const int64_t pkt_idx = stats.packets++;
    stats.total_pkt_bytes += pkt->size;
    if (pkt->size < stats.min_pkt_bytes) stats.min_pkt_bytes = pkt->size;
    if (pkt->size > stats.max_pkt_bytes) stats.max_pkt_bytes = pkt->size;
    if (pkt->dts != pkt->pts) {
      ++stats.dts_neq_pts_packets;
    }

    if (pkt_idx < opt.trace_limit) {
      const bool pkt_key = (pkt->flags & AV_PKT_FLAG_KEY) != 0;
      std::cout << "[Pkt #" << std::setw(3) << pkt_idx << "] "
                << "size=" << std::setw(6) << pkt->size << "B"
                << (pkt_key ? " [KEY]" : "      ")
                << " | dts=" << std::setw(6) << ffwrap::ts_to_str(pkt->dts)
                << " (" << ffwrap::ts_to_sec(pkt->dts, time_base) << ")"
                << " | pts=" << std::setw(6) << ffwrap::ts_to_str(pkt->pts)
                << " (" << ffwrap::ts_to_sec(pkt->pts, time_base) << ")"
                << (pkt->dts != pkt->pts ? "  <-- dts!=pts" : "") << "\n";
    }

    rc = avcodec_send_packet(codec_ctx.get(), pkt.get());
    if (rc < 0) {
      std::cerr << "[Error] avcodec_send_packet failed: " << ffwrap::ff_err(rc) << "\n";
      return 1;
    }
    if (!consume_frames(false)) {
      return 1;
    }
  }

  // 5. EOF 冲刷阶段（Drain）：发送 nullptr 迫使解码器吐出所有内部重排缓存帧
  if (!opt.no_drain) {
    rc = avcodec_send_packet(codec_ctx.get(), nullptr);
    if (rc < 0 && rc != AVERROR_EOF) {
      std::cerr << "[Error] avcodec_send_packet(nullptr) drain failed: "
                << ffwrap::ff_err(rc) << "\n";
      return 1;
    }
    if (!consume_frames(true)) {
      return 1;
    }
  }

  const auto t_end = std::chrono::steady_clock::now();
  const double total_wall_ms =
      std::chrono::duration<double, std::milli>(t_end - t_start).count();
  const double pure_decode_ms = std::max(0.001, total_wall_ms - stats.dump_ms);

  const double avg_pkt_bytes =
      stats.packets > 0 ? static_cast<double>(stats.total_pkt_bytes) / static_cast<double>(stats.packets)
                        : 0.0;
  const double compression_ratio =
      (avg_pkt_bytes > 0.0 && stats.raw_frame_bytes > 0)
          ? static_cast<double>(stats.raw_frame_bytes) / avg_pkt_bytes
          : 0.0;
  const double ms_per_frame =
      stats.frames > 0 ? pure_decode_ms / static_cast<double>(stats.frames) : 0.0;
  const double effective_fps =
      stats.frames > 0 ? (static_cast<double>(stats.frames) * 1000.0 / pure_decode_ms) : 0.0;

  std::cout << "\n[Summary]\n"
            << "  video_packets        : " << stats.packets
            << " (dts!=pts: " << stats.dts_neq_pts_packets << ")\n"
            << "  decoded_frames       : " << stats.frames
            << " (drained_at_eof: " << stats.drained_frames
            << " | I=" << stats.i_frames << " P=" << stats.p_frames
            << " B=" << stats.b_frames << ")\n"
            << "  buffering_stats      : packets_before_first_frame=" << stats.packets_before_first_frame
            << ", empty_EAGAIN_after_send=" << stats.empty_eagain_after_send
            << ", codec_has_b_frames=" << codec_ctx->has_b_frames << "\n"
            << "  packet_size (bytes)  : avg=" << std::fixed << std::setprecision(1) << avg_pkt_bytes
            << " (min=" << (stats.packets > 0 ? stats.min_pkt_bytes : 0)
            << ", max=" << stats.max_pkt_bytes << ")\n"
            << "  raw_frame (bytes)    : " << stats.raw_frame_bytes
            << " (~" << std::setprecision(2)
            << (static_cast<double>(stats.raw_frame_bytes) / (1024.0 * 1024.0)) << " MiB)\n"
            << "  compression_ratio    : ~" << std::setprecision(1) << compression_ratio
            << "x (raw_frame / avg_packet)\n"
            << "  decode_performance   : " << std::setprecision(2) << pure_decode_ms << " ms"
            << " (" << ms_per_frame << " ms/frame, " << effective_fps << " fps)\n";

  if (opt.dump_frame_idx >= 0 && !stats.dumped) {
    std::cerr << "[Warn] requested --dump-frame " << opt.dump_frame_idx
              << " was not reached (total frames=" << stats.frames << ")\n";
  }
  return 0;
}
