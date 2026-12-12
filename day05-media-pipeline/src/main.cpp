#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <string>
#include <sys/resource.h>
#include <thread>
#include <utility>

#include "bounded_queue.hpp"
#include "ffmpeg_raii.hpp"

namespace {

template <typename Fn>
class ScopeExit {
 public:
  explicit ScopeExit(Fn fn) : fn_(std::move(fn)) {}
  ~ScopeExit() { fn_(); }
  ScopeExit(const ScopeExit&) = delete;
  ScopeExit& operator=(const ScopeExit&) = delete;

 private:
  Fn fn_;
};

struct Options {
  std::string input_path;
  std::string mode = "pipeline";
  size_t pkt_cap = 16;
  size_t frame_cap = 8;
  int work_ms = 0;
  int threads = 1;
  uint64_t fail_at = 0;
};

void print_usage(const char* prog) {
  std::cerr << "Usage: " << prog << " <input_video> [options]\n"
            << "Options:\n"
            << "  --mode single|pipeline   Execution mode (default: pipeline)\n"
            << "  --pkt-cap N              PacketQueue capacity (default: 16)\n"
            << "  --frame-cap N            FrameQueue capacity (default: 8)\n"
            << "  --work-ms N              Simulated consumer work per frame in ms (default: 0)\n"
            << "  --threads N              Decoder thread_count (default: 1)\n"
            << "  --fail-at N              Simulate consumer failure at frame N (pipeline abort test)\n";
}

bool parse_args(int argc, char** argv, Options& opt) {
  if (argc < 2) return false;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "-h" || arg == "--help") {
      return false;
    } else if (arg == "--mode") {
      if (i + 1 >= argc) return false;
      opt.mode = argv[++i];
      if (opt.mode != "single" && opt.mode != "pipeline") {
        std::cerr << "Invalid --mode: " << opt.mode << " (expected single or pipeline)\n";
        return false;
      }
    } else if (arg == "--pkt-cap") {
      if (i + 1 >= argc) return false;
      opt.pkt_cap = static_cast<size_t>(std::max(1, std::atoi(argv[++i])));
    } else if (arg == "--frame-cap") {
      if (i + 1 >= argc) return false;
      opt.frame_cap = static_cast<size_t>(std::max(1, std::atoi(argv[++i])));
    } else if (arg == "--work-ms") {
      if (i + 1 >= argc) return false;
      opt.work_ms = std::max(0, std::atoi(argv[++i]));
    } else if (arg == "--threads") {
      if (i + 1 >= argc) return false;
      opt.threads = std::max(0, std::atoi(argv[++i]));
    } else if (arg == "--fail-at") {
      if (i + 1 >= argc) return false;
      opt.fail_at = static_cast<uint64_t>(std::max(0LL, std::atoll(argv[++i])));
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

// 读取 Linux 进程历史峰值物理内存（RSS，单位 MiB）
double process_peak_rss_mib() {
  struct rusage ru{};
  if (getrusage(RUSAGE_SELF, &ru) != 0) {
    return 0.0;
  }
  // Linux 下 ru_maxrss 的单位是 KiB
  return static_cast<double>(ru.ru_maxrss) / 1024.0;
}

// 消费端统一处理逻辑：轻扫首行 Y 亮度确认有效帧像素 + 按 work_ms 模拟渲染/处理节拍
uint64_t consume_frame(const AVFrame* frame, int work_ms) {
  uint64_t row_sum = 0;
  if (frame != nullptr && frame->data[0] != nullptr && frame->width > 0) {
    const uint8_t* y_row = frame->data[0];
    for (int x = 0; x < frame->width; ++x) {
      row_sum += y_row[x];
    }
  }
  if (work_ms > 0) {
    std::this_thread::sleep_for(std::chrono::milliseconds(work_ms));
  }
  return row_sum;
}

struct MediaContext {
  ffwrap::FormatCtxPtr fmt_ctx;
  ffwrap::CodecCtxPtr codec_ctx;
  int video_idx = -1;
  int raw_frame_bytes = 0;
  std::string codec_name;
  std::string pix_fmt_name;
};

bool open_media(const Options& opt, MediaContext& out) {
  AVFormatContext* raw_fmt = nullptr;
  int rc = avformat_open_input(&raw_fmt, opt.input_path.c_str(), nullptr, nullptr);
  if (rc < 0) {
    std::cerr << "[Error] avformat_open_input failed: " << ffwrap::ff_err(rc) << "\n";
    return false;
  }
  out.fmt_ctx.reset(raw_fmt);

  rc = avformat_find_stream_info(out.fmt_ctx.get(), nullptr);
  if (rc < 0) {
    std::cerr << "[Error] avformat_find_stream_info failed: " << ffwrap::ff_err(rc) << "\n";
    return false;
  }

  const AVCodec* decoder = nullptr;
  out.video_idx =
      av_find_best_stream(out.fmt_ctx.get(), AVMEDIA_TYPE_VIDEO, -1, -1, &decoder, 0);
  if (out.video_idx < 0 || decoder == nullptr) {
    std::cerr << "[Error] av_find_best_stream(VIDEO) failed: "
              << ffwrap::ff_err(out.video_idx) << "\n";
    return false;
  }

  out.codec_ctx.reset(avcodec_alloc_context3(decoder));
  if (!out.codec_ctx) {
    std::cerr << "[Error] avcodec_alloc_context3 failed\n";
    return false;
  }
  rc = avcodec_parameters_to_context(
      out.codec_ctx.get(), out.fmt_ctx->streams[out.video_idx]->codecpar);
  if (rc < 0) {
    std::cerr << "[Error] avcodec_parameters_to_context failed: " << ffwrap::ff_err(rc) << "\n";
    return false;
  }
  out.codec_ctx->thread_count = opt.threads;

  rc = avcodec_open2(out.codec_ctx.get(), decoder, nullptr);
  if (rc < 0) {
    std::cerr << "[Error] avcodec_open2 failed: " << ffwrap::ff_err(rc) << "\n";
    return false;
  }

  out.codec_name = decoder->name ? decoder->name : "unknown";
  const char* pf = av_get_pix_fmt_name(out.codec_ctx->pix_fmt);
  out.pix_fmt_name = pf ? pf : "unknown";
  out.raw_frame_bytes = av_image_get_buffer_size(
      out.codec_ctx->pix_fmt, out.codec_ctx->width, out.codec_ctx->height, 1);
  return true;
}

int run_single(MediaContext& media, const Options& opt) {
  ffwrap::PacketPtr pkt(av_packet_alloc());
  ffwrap::FramePtr frame(av_frame_alloc());
  if (!pkt || !frame) {
    std::cerr << "[Error] failed to allocate AVPacket/AVFrame\n";
    return 1;
  }

  uint64_t demux_pkts = 0;
  uint64_t decoded_frames = 0;
  uint64_t drained_frames = 0;
  uint64_t consumed_frames = 0;
  uint64_t checksum = 0;

  const auto t0 = std::chrono::steady_clock::now();

  auto drain_available = [&](bool is_drain) -> bool {
    while (true) {
      const int rc = avcodec_receive_frame(media.codec_ctx.get(), frame.get());
      if (rc == AVERROR(EAGAIN) || rc == AVERROR_EOF) {
        return true;
      }
      if (rc < 0) {
        std::cerr << "[Error] avcodec_receive_frame failed: " << ffwrap::ff_err(rc) << "\n";
        return false;
      }
      ++decoded_frames;
      if (is_drain) ++drained_frames;
      checksum += consume_frame(frame.get(), opt.work_ms);
      ++consumed_frames;
      av_frame_unref(frame.get());
    }
  };

  while (true) {
    const int rc = av_read_frame(media.fmt_ctx.get(), pkt.get());
    if (rc == AVERROR_EOF) break;
    if (rc < 0) {
      std::cerr << "[Error] av_read_frame failed: " << ffwrap::ff_err(rc) << "\n";
      return 1;
    }
    if (pkt->stream_index == media.video_idx) {
      ++demux_pkts;
      const int send_rc = avcodec_send_packet(media.codec_ctx.get(), pkt.get());
      if (send_rc < 0) {
        std::cerr << "[Error] avcodec_send_packet failed: " << ffwrap::ff_err(send_rc) << "\n";
        av_packet_unref(pkt.get());
        return 1;
      }
      if (!drain_available(false)) {
        av_packet_unref(pkt.get());
        return 1;
      }
    }
    av_packet_unref(pkt.get());
  }

  // EOF Drain 冲刷 B 帧与内部缓冲
  int rc = avcodec_send_packet(media.codec_ctx.get(), nullptr);
  if (rc < 0 && rc != AVERROR_EOF) {
    std::cerr << "[Error] avcodec_send_packet(nullptr) failed: " << ffwrap::ff_err(rc) << "\n";
    return 1;
  }
  if (!drain_available(true)) {
    return 1;
  }

  const auto t1 = std::chrono::steady_clock::now();
  const double wall_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
  const double fps = wall_ms > 0.0 ? (static_cast<double>(consumed_frames) * 1000.0 / wall_ms) : 0.0;
  const double peak_rss = process_peak_rss_mib();

  std::cout << "[Summary] mode=single | work_ms=" << opt.work_ms
            << " | threads=" << opt.threads << "\n"
            << "  integrity    : demux_pkts=" << demux_pkts
            << " | decoded_frames=" << decoded_frames
            << " (drained=" << drained_frames << ")"
            << " | consumed_frames=" << consumed_frames
            << " | y_checksum=" << checksum << "\n"
            << "  performance  : wall=" << std::fixed << std::setprecision(2) << wall_ms << " ms"
            << " (" << (consumed_frames > 0 ? wall_ms / static_cast<double>(consumed_frames) : 0.0)
            << " ms/frame, " << fps << " fps)\n"
            << "  memory       : peak_rss=" << peak_rss << " MiB"
            << " (raw_frame=" << std::setprecision(2)
            << (static_cast<double>(media.raw_frame_bytes) / (1024.0 * 1024.0)) << " MiB)\n";
  return 0;
}

int run_pipeline(MediaContext& media, const Options& opt) {
  BoundedQueue<ffwrap::PacketPtr> pkt_queue(opt.pkt_cap);
  BoundedQueue<ffwrap::FramePtr> frame_queue(opt.frame_cap);

  std::atomic<bool> had_error{false};
  std::atomic<uint64_t> demux_pkts{0};
  std::atomic<uint64_t> decoded_frames{0};
  std::atomic<uint64_t> drained_frames{0};
  std::atomic<uint64_t> consumed_frames{0};
  std::atomic<uint64_t> checksum{0};

  double demux_ms = 0.0;
  double decode_ms = 0.0;
  double consumer_ms = 0.0;

  const auto t_total_0 = std::chrono::steady_clock::now();

  // Stage 1: Demux 线程 —— 读 MP4 压缩包并 std::move 进 PacketQueue
  std::thread demux_thread([&] {
    ScopeExit close_downstream([&] { pkt_queue.close(); });
    const auto t0 = std::chrono::steady_clock::now();

    while (!had_error.load(std::memory_order_relaxed)) {
      ffwrap::PacketPtr pkt(av_packet_alloc());
      if (!pkt) {
        std::cerr << "[Error][Demux] av_packet_alloc failed\n";
        had_error.store(true);
        break;
      }
      // 读压缩包
      const int rc = av_read_frame(media.fmt_ctx.get(), pkt.get());
      if (rc == AVERROR_EOF) { // 读完, 退出读循环
        break;
      }
      if (rc < 0) {
        std::cerr << "[Error][Demux] av_read_frame failed: " << ffwrap::ff_err(rc) << "\n";
        had_error.store(true);
        break;
      }
      if (pkt->stream_index != media.video_idx) {
        continue;
      }
      ++demux_pkts;
      // 筛选出来后塞进 pkt_queue 等待解码器前来解码
      if (!pkt_queue.push(std::move(pkt))) {
        std::cerr << "[Abort][Demux] PacketQueue closed by downstream at demux_pkts="
                  << demux_pkts.load() << ", stopping cleanly\n";
        break;
      }
    }

    const auto t1 = std::chrono::steady_clock::now();
    demux_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
  });

  // Stage 2: Decode 线程 —— 取 PacketPtr 解码，将 AVFrame 引用计数转移到新 FramePtr 推入 FrameQueue
  std::thread decode_thread([&] {
    const auto t0 = std::chrono::steady_clock::now();
    ScopeExit close_queues([&] {
      const auto t1 = std::chrono::steady_clock::now();
      decode_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
      frame_queue.close();
      // 意外退出时, 顺手关闭上游队列
      if (had_error.load()) {
        pkt_queue.close();
      }
    });

    ffwrap::FramePtr scratch(av_frame_alloc());
    if (!scratch) {
      std::cerr << "[Error][Decode] av_frame_alloc failed\n";
      had_error.store(true);
      return;
    }

    auto receive_and_push = [&](bool is_drain) -> bool {
      while (true) {
        const int rc = avcodec_receive_frame(media.codec_ctx.get(), scratch.get());
        if (rc == AVERROR(EAGAIN) || rc == AVERROR_EOF) {
          return true;
        }
        if (rc < 0) {
          std::cerr << "[Error][Decode] avcodec_receive_frame failed: "
                    << ffwrap::ff_err(rc) << "\n";
          had_error.store(true);
          return false;
        }
        ffwrap::FramePtr out_frame(av_frame_alloc());
        if (!out_frame) {
          std::cerr << "[Error][Decode] av_frame_alloc(out) failed\n";
          av_frame_unref(scratch.get());
          had_error.store(true);
          return false;
        }
        // 零拷贝转移底层引用计数缓冲所有权，scratch 自动重置为可继续复用状态
        av_frame_move_ref(out_frame.get(), scratch.get());
        ++decoded_frames;
        if (is_drain) ++drained_frames;
        // 解析出帧后塞入 frame_queue 等等消费线程显示
        if (!frame_queue.push(std::move(out_frame))) {
          std::cerr << "[Abort][Decode] FrameQueue closed by downstream at decoded_frames="
                    << decoded_frames.load() << ", propagating close to PacketQueue\n";
          return false;
        }
      }
    };

    ffwrap::PacketPtr pkt;
    while (!had_error.load() && pkt_queue.pop(pkt)) {
      const int rc = avcodec_send_packet(media.codec_ctx.get(), pkt.get());
      // pkt 在本轮迭代结束自动析构释放底层 AVBufferRef
      if (rc < 0) {
        std::cerr << "[Error][Decode] avcodec_send_packet failed: "
                  << ffwrap::ff_err(rc) << "\n";
        had_error.store(true);
        return;
      }
      if (!receive_and_push(false)) {
        return;
      }
    }

    // PacketQueue 已关闭且排空：执行 EOF Drain 冲刷出解码器内部所有 B 帧缓存
    if (!had_error.load()) {
      const int rc = avcodec_send_packet(media.codec_ctx.get(), nullptr);
      if (rc < 0 && rc != AVERROR_EOF) {
        std::cerr << "[Error][Decode] drain send_packet(nullptr) failed: "
                  << ffwrap::ff_err(rc) << "\n";
        had_error.store(true);
        return;
      }
      receive_and_push(true);
    }
  });

  // Stage 3: Consumer 线程 —— 取 FramePtr 消费，用完走出作用域自动释放 1.32 MiB YUV 缓冲
  std::thread consumer_thread([&] {
    ScopeExit on_err([&] {
      // 意外退出时, 顺手关闭上游队列
      if (had_error.load()) {
        frame_queue.close();
      }
    });
    const auto t0 = std::chrono::steady_clock::now();

    uint64_t local_sum = 0;
    ffwrap::FramePtr frame;
    while (frame_queue.pop(frame)) {
      local_sum += consume_frame(frame.get(), opt.work_ms);
      const uint64_t count = ++consumed_frames;
      if (opt.fail_at > 0 && count >= opt.fail_at) {
        std::cerr << "[Error][Consumer] simulated downstream failure at frame #"
                  << count << ", closing FrameQueue to unblock upstream\n";
        had_error.store(true);
        break;
      }
      // frame 在下轮覆盖或退出循环时自动调用 av_frame_free
    }
    checksum.store(local_sum);

    const auto t1 = std::chrono::steady_clock::now();
    consumer_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
  });

  // 严格等待所有子线程才返回
  demux_thread.join();
  decode_thread.join();
  consumer_thread.join();

  const auto t_total_1 = std::chrono::steady_clock::now();
  const double wall_ms =
      std::chrono::duration<double, std::milli>(t_total_1 - t_total_0).count();
  const uint64_t done = consumed_frames.load();
  const double fps = wall_ms > 0.0 ? (static_cast<double>(done) * 1000.0 / wall_ms) : 0.0;
  const double peak_rss = process_peak_rss_mib();

  const auto pq = pkt_queue.stats();
  const auto fq = frame_queue.stats();

  std::cout << "[Summary] mode=pipeline | work_ms=" << opt.work_ms
            << " | pkt_cap=" << opt.pkt_cap << " | frame_cap=" << opt.frame_cap
            << " | threads=" << opt.threads << "\n"
            << "  integrity    : demux_pkts=" << demux_pkts.load()
            << " | decoded_frames=" << decoded_frames.load()
            << " (drained=" << drained_frames.load() << ")"
            << " | consumed_frames=" << done
            << " | y_checksum=" << checksum.load() << "\n"
            << "  performance  : wall=" << std::fixed << std::setprecision(2) << wall_ms << " ms"
            << " (" << (done > 0 ? wall_ms / static_cast<double>(done) : 0.0)
            << " ms/frame, " << fps << " fps)\n"
            << "  stage_time   : demux=" << demux_ms << " ms"
            << " | decode=" << decode_ms << " ms"
            << " | consumer=" << consumer_ms << " ms\n"
            << "  PacketQueue  : peak=" << pq.peak_size << "/" << pq.capacity
            << " | push_blocks=" << pq.push_blocks
            << " (wait=" << pq.push_wait_ms << " ms)"
            << " | pop_waits=" << pq.pop_waits
            << " (wait=" << pq.pop_wait_ms << " ms)\n"
            << "  FrameQueue   : peak=" << fq.peak_size << "/" << fq.capacity
            << " | push_blocks=" << fq.push_blocks
            << " (wait=" << fq.push_wait_ms << " ms)"
            << " | pop_waits=" << fq.pop_waits
            << " (wait=" << fq.pop_wait_ms << " ms)\n"
            << "  memory       : peak_rss=" << peak_rss << " MiB"
            << " (buffered_frame_est~"
            << (static_cast<double>(fq.peak_size) *
                static_cast<double>(media.raw_frame_bytes) / (1024.0 * 1024.0))
            << " MiB)\n";

  return had_error.load() ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
  Options opt;
  if (!parse_args(argc, argv, opt)) {
    print_usage(argv[0]);
    return 1;
  }

  MediaContext media;
  if (!open_media(opt, media)) {
    return 1;
  }

  std::cout << "[MediaInfo] codec=" << media.codec_name
            << " | size=" << media.codec_ctx->width << "x" << media.codec_ctx->height
            << " | pix_fmt=" << media.pix_fmt_name
            << " | raw_frame=" << media.raw_frame_bytes << "B\n";

  if (opt.mode == "single") {
    return run_single(media, opt);
  }
  return run_pipeline(media, opt);
}
