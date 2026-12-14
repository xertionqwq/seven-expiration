#pragma once

#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

namespace embedded_demo {

// 模拟下位机周期上报的遥测帧：
// 协议格式（NMEA 风格）：$DEV,seq=<u64>,temp=<f>,volt=<f>*<HEX2>\n
// 校验和范围：'$' 之后到 '*' 之前全部字节按位异或（XOR），两位大写十六进制。
struct TelemetryFrame {
    uint64_t seq = 0;
    double temp_c = 0.0;
    double volt_v = 0.0;
};

enum class ParseStatus {
    kValidFrame,
    kBadChecksum,
    kMalformedFrame,
    kBufferOverflow,
};

struct ParseResult {
    ParseStatus status = ParseStatus::kMalformedFrame;
    TelemetryFrame frame{};
    std::string detail;
};

inline uint8_t compute_xor_checksum(std::string_view payload) noexcept {
    uint8_t acc = 0;
    for (unsigned char c : payload) {
        acc ^= c;
    }
    return acc;
}

inline std::string encode_frame(const TelemetryFrame& frame) {
    char body[128];
    const int n = std::snprintf(
        body, sizeof(body), "DEV,seq=%llu,temp=%.2f,volt=%.2f",
        static_cast<unsigned long long>(frame.seq), frame.temp_c, frame.volt_v);
    const std::string_view payload(body, n > 0 ? static_cast<size_t>(n) : 0);
    const uint8_t cs = compute_xor_checksum(payload);

    char out[160];
    std::snprintf(out, sizeof(out), "$%.*s*%02X\n",
                  static_cast<int>(payload.size()), payload.data(),
                  static_cast<unsigned>(cs));
    return std::string(out);
}

// 构造故意翻转校验位的错误帧，用于实验 A 故障注入。
inline std::string encode_corrupt_frame(const TelemetryFrame& frame) {
    char body[128];
    const int n = std::snprintf(
        body, sizeof(body), "DEV,seq=%llu,temp=%.2f,volt=%.2f",
        static_cast<unsigned long long>(frame.seq), frame.temp_c, frame.volt_v);
    const std::string_view payload(body, n > 0 ? static_cast<size_t>(n) : 0);
    const uint8_t bad_cs = static_cast<uint8_t>(compute_xor_checksum(payload) ^ 0xFFu);

    char out[160];
    std::snprintf(out, sizeof(out), "$%.*s*%02X\n",
                  static_cast<int>(payload.size()), payload.data(),
                  static_cast<unsigned>(bad_cs));
    return std::string(out);
}

inline bool parse_hex_byte(std::string_view hex, uint8_t& out) noexcept {
    if (hex.size() != 2) {
        return false;
    }
    auto nibble = [](char ch) -> int {
        if (ch >= '0' && ch <= '9') return ch - '0';
        if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
        if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
        return -1;
    };
    const int hi = nibble(hex[0]);
    const int lo = nibble(hex[1]);
    if (hi < 0 || lo < 0) {
        return false;
    }
    out = static_cast<uint8_t>((hi << 4) | lo);
    return true;
}

inline bool parse_double_strict(std::string_view sv, double& out) noexcept {
    if (sv.empty() || sv.size() >= 64) {
        return false;
    }
    char buf[64];
    for (size_t i = 0; i < sv.size(); ++i) {
        buf[i] = sv[i];
    }
    buf[sv.size()] = '\0';
    char* end = nullptr;
    const double v = std::strtod(buf, &end);
    if (end != buf + sv.size()) {
        return false;
    }
    out = v;
    return true;
}

// 串口字节流增量拆帧器（纯内存逻辑，不依赖系统调用，可直接交叉编译到 ARM64 验证）。
// 类比 Netlib 中的 TCP 增量 Buffer：处理半包拼接、多帧粘包、垃圾前缀重同步与内存上限保护。
class FrameParser {
public:
    static constexpr size_t kMaxBufferBytes = 4096;

    template <typename Callback>
    void feed(std::string_view bytes, Callback&& on_event) {
        buffer_.append(bytes.data(), bytes.size());

        size_t nl_pos = std::string::npos;
        while ((nl_pos = buffer_.find('\n')) != std::string::npos) {
            std::string line = buffer_.substr(0, nl_pos);
            buffer_.erase(0, nl_pos + 1);
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            if (line.empty()) {
                continue;
            }
            process_line(line, on_event);
        }

        // 防御长时间收不到换行符的线路脏数据撑爆内存
        if (buffer_.size() > kMaxBufferBytes) {
            const size_t last_dollar = buffer_.rfind('$');
            if (last_dollar != std::string::npos &&
                (buffer_.size() - last_dollar) <= 256) {
                buffer_.erase(0, last_dollar);
            } else {
                buffer_.clear();
            }
            on_event(ParseResult{ParseStatus::kBufferOverflow, {}, "incomplete line exceeded 4096 bytes"});
        }
    }

    size_t pending_bytes() const noexcept { return buffer_.size(); }
    void clear() noexcept { buffer_.clear(); }

private:
    template <typename Callback>
    void process_line(std::string_view line, Callback&& on_event) {
        // 如果行首混有断电/线噪垃圾（例如 "NOISE$DEV,...*XX"），定位最后一个 '$' 实现帧重同步
        const size_t dollar = line.rfind('$');
        if (dollar == std::string_view::npos) {
            on_event(ParseResult{ParseStatus::kMalformedFrame, {}, "missing '$' frame start"});
            return;
        }
        if (dollar > 0) {
            on_event(ParseResult{ParseStatus::kMalformedFrame, {}, "discarded garbage prefix before '$'"});
            line.remove_prefix(dollar);
        }

        const size_t star = line.find('*');
        if (star == std::string_view::npos || star <= 1 || star + 3 != line.size()) {
            on_event(ParseResult{ParseStatus::kMalformedFrame, {}, "invalid '*' checksum delimiter"});
            return;
        }

        const std::string_view payload = line.substr(1, star - 1);
        const std::string_view cs_hex = line.substr(star + 1, 2);
        uint8_t wire_cs = 0;
        if (!parse_hex_byte(cs_hex, wire_cs)) {
            on_event(ParseResult{ParseStatus::kMalformedFrame, {}, "non-hex checksum field"});
            return;
        }

        const uint8_t calc_cs = compute_xor_checksum(payload);
        if (wire_cs != calc_cs) {
            char msg[96];
            std::snprintf(msg, sizeof(msg), "checksum mismatch wire=%02X calc=%02X",
                          static_cast<unsigned>(wire_cs), static_cast<unsigned>(calc_cs));
            on_event(ParseResult{ParseStatus::kBadChecksum, {}, msg});
            return;
        }

        TelemetryFrame frame{};
        if (!parse_payload(payload, frame)) {
            on_event(ParseResult{ParseStatus::kMalformedFrame, {}, "invalid payload fields"});
            return;
        }

        on_event(ParseResult{ParseStatus::kValidFrame, frame, ""});
    }

    static bool parse_payload(std::string_view payload, TelemetryFrame& out) noexcept {
        // 期望精确格式：DEV,seq=<u64>,temp=<f>,volt=<f>
        constexpr std::string_view kPrefix = "DEV,";
        if (payload.substr(0, kPrefix.size()) != kPrefix) {
            return false;
        }
        payload.remove_prefix(kPrefix.size());

        const size_t c1 = payload.find(',');
        if (c1 == std::string_view::npos) return false;
        const size_t c2 = payload.find(',', c1 + 1);
        if (c2 == std::string_view::npos) return false;
        if (payload.find(',', c2 + 1) != std::string_view::npos) return false;

        const std::string_view f_seq = payload.substr(0, c1);
        const std::string_view f_temp = payload.substr(c1 + 1, c2 - c1 - 1);
        const std::string_view f_volt = payload.substr(c2 + 1);

        if (f_seq.substr(0, 4) != "seq=" ||
            f_temp.substr(0, 5) != "temp=" ||
            f_volt.substr(0, 5) != "volt=") {
            return false;
        }

        const std::string_view seq_sv = f_seq.substr(4);
        uint64_t seq_val = 0;
        const auto res = std::from_chars(seq_sv.data(), seq_sv.data() + seq_sv.size(), seq_val);
        if (res.ec != std::errc{} || res.ptr != seq_sv.data() + seq_sv.size()) {
            return false;
        }

        double temp_val = 0.0;
        double volt_val = 0.0;
        if (!parse_double_strict(f_temp.substr(5), temp_val) ||
            !parse_double_strict(f_volt.substr(5), volt_val)) {
            return false;
        }

        out.seq = seq_val;
        out.temp_c = temp_val;
        out.volt_v = volt_val;
        return true;
    }

    std::string buffer_;
};

}  // namespace embedded_demo
