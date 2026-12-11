#pragma once

#include <cstdio>
#include <cstdint>
#include <memory>
#include <string>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/error.h>
#include <libavutil/imgutils.h>
#include <libavutil/pixdesc.h>
#include <libswscale/swscale.h>
}

namespace ffwrap {

struct FormatCtxDeleter {
  void operator()(AVFormatContext* ctx) const noexcept {
    if (ctx != nullptr) {
      avformat_close_input(&ctx);
    }
  }
};

struct CodecCtxDeleter {
  void operator()(AVCodecContext* ctx) const noexcept {
    if (ctx != nullptr) {
      avcodec_free_context(&ctx);
    }
  }
};

struct PacketDeleter {
  void operator()(AVPacket* pkt) const noexcept {
    if (pkt != nullptr) {
      av_packet_free(&pkt);
    }
  }
};

struct FrameDeleter {
  void operator()(AVFrame* frame) const noexcept {
    if (frame != nullptr) {
      av_frame_free(&frame);
    }
  }
};

struct SwsCtxDeleter {
  void operator()(SwsContext* ctx) const noexcept {
    if (ctx != nullptr) {
      sws_freeContext(ctx);
    }
  }
};

using FormatCtxPtr = std::unique_ptr<AVFormatContext, FormatCtxDeleter>;
using CodecCtxPtr = std::unique_ptr<AVCodecContext, CodecCtxDeleter>;
using PacketPtr = std::unique_ptr<AVPacket, PacketDeleter>;
using FramePtr = std::unique_ptr<AVFrame, FrameDeleter>;
using SwsCtxPtr = std::unique_ptr<SwsContext, SwsCtxDeleter>;

// 作用域守卫：确保每轮 av_read_frame 读出的 AVPacket 无论哪条路径退出都归还引用计数缓冲
class PacketUnrefGuard {
 public:
  explicit PacketUnrefGuard(AVPacket* pkt) noexcept : pkt_(pkt) {}
  ~PacketUnrefGuard() noexcept {
    if (pkt_ != nullptr) {
      av_packet_unref(pkt_);
    }
  }
  PacketUnrefGuard(const PacketUnrefGuard&) = delete;
  PacketUnrefGuard& operator=(const PacketUnrefGuard&) = delete;

 private:
  AVPacket* pkt_;
};

// 纯 C++17 安全错误码转字符串（替代在 C++ 下触发 pedantic 警告的 C 宏 av_err2str）
inline std::string ff_err(int errnum) {
  char buf[AV_ERROR_MAX_STRING_SIZE]{};
  av_strerror(errnum, buf, sizeof(buf));
  return std::string(buf);
}

inline std::string ts_to_str(int64_t ts) {
  if (ts == AV_NOPTS_VALUE) {
    return "NOPTS";
  }
  return std::to_string(ts);
}

inline std::string ts_to_sec(int64_t ts, AVRational tb) {
  if (ts == AV_NOPTS_VALUE || tb.den == 0) {
    return "N/A";
  }
  char buf[32]{};
  std::snprintf(buf, sizeof(buf), "%.3fs", static_cast<double>(ts) * av_q2d(tb));
  return std::string(buf);
}

}  // namespace ffwrap
