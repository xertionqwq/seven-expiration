#pragma once

#include <memory>
#include <string>

extern "C" { // 防止 cpp 编译器编译时进行名字改编, 出现链接错误
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/error.h>
#include <libavutil/imgutils.h>
#include <libavutil/pixdesc.h>
}

namespace ffwrap {

// 删除器传二级指针, 防止管理的其他部分的内存泄露
struct FormatCtxDeleter {
  void operator()(AVFormatContext* ctx) const noexcept {
    if (ctx != nullptr) {
      avformat_close_input(&ctx);
    }
  }
};

// 结构体函数重载省内存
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

// unique_ptr 独占所有权, 编译期拷贝直接报错
using FormatCtxPtr = std::unique_ptr<AVFormatContext, FormatCtxDeleter>;
using CodecCtxPtr = std::unique_ptr<AVCodecContext, CodecCtxDeleter>;
using PacketPtr = std::unique_ptr<AVPacket, PacketDeleter>;
using FramePtr = std::unique_ptr<AVFrame, FrameDeleter>;

inline std::string ff_err(int errnum) {
  char buf[AV_ERROR_MAX_STRING_SIZE]{};
  av_strerror(errnum, buf, sizeof(buf));
  return std::string(buf);
}

}  // namespace ffwrap
