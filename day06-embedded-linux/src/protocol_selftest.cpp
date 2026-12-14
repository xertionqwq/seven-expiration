#include "frame_parser.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace embedded_demo;

namespace {

int g_failures = 0;

void expect(bool cond, const char* name) {
    if (cond) {
        std::printf("[PASS] %s\n", name);
    } else {
        std::printf("[FAIL] %s\n", name);
        ++g_failures;
    }
}

const char* current_arch_name() {
#if defined(__aarch64__)
    return "aarch64";
#elif defined(__x86_64__)
    return "x86_64";
#else
    return "unknown";
#endif
}

}  // namespace

int main() {
    std::printf("=== Day 6 Protocol Self-Test (arch=%s, ptr_bits=%zu) ===\n",
                current_arch_name(), sizeof(void*) * 8);

    // 1. 单帧编码 + 解码
    {
        FrameParser parser;
        const TelemetryFrame in{42, 36.75, 12.08};
        const std::string wire = encode_frame(in);
        std::vector<TelemetryFrame> got;
        parser.feed(wire, [&](const ParseResult& r) {
            if (r.status == ParseStatus::kValidFrame) got.push_back(r.frame);
        });
        expect(got.size() == 1 && got[0].seq == 42 &&
                   std::fabs(got[0].temp_c - 36.75) < 1e-6 &&
                   std::fabs(got[0].volt_v - 12.08) < 1e-6,
               "1. single normal frame roundtrip");
    }

    // 2. 逐字节半包拼接（模拟串口单字节中断到达）
    {
        FrameParser parser;
        const std::string wire = encode_frame(TelemetryFrame{101, 41.20, 11.95});
        std::vector<TelemetryFrame> got;
        for (char c : wire) {
            parser.feed(std::string_view(&c, 1), [&](const ParseResult& r) {
                if (r.status == ParseStatus::kValidFrame) got.push_back(r.frame);
            });
        }
        expect(got.size() == 1 && got[0].seq == 101 && parser.pending_bytes() == 0,
               "2. byte-by-byte fragmented assembly");
    }

    // 3. 多帧粘包一次到达 + 尾部分片跨次到达
    {
        FrameParser parser;
        const std::string f1 = encode_frame(TelemetryFrame{1, 35.0, 12.0});
        const std::string f2 = encode_frame(TelemetryFrame{2, 35.5, 12.1});
        const std::string f3 = encode_frame(TelemetryFrame{3, 36.0, 12.2});
        const std::string batch1 = f1 + f2 + f3.substr(0, 10);
        const std::string batch2 = f3.substr(10);

        std::vector<uint64_t> seqs;
        auto cb = [&](const ParseResult& r) {
            if (r.status == ParseStatus::kValidFrame) seqs.push_back(r.frame.seq);
        };
        parser.feed(batch1, cb);
        parser.feed(batch2, cb);
        expect(seqs.size() == 3 && seqs[0] == 1 && seqs[1] == 2 && seqs[2] == 3,
               "3. coalesced sticky frames + trailing split");
    }

    // 4. 坏校验帧过滤，且不影响紧随其后的合法帧
    {
        FrameParser parser;
        const std::string bad = encode_corrupt_frame(TelemetryFrame{7, 39.0, 12.0});
        const std::string good = encode_frame(TelemetryFrame{8, 39.1, 12.0});
        int bad_cs = 0;
        int valid = 0;
        uint64_t last_seq = 0;
        parser.feed(bad + good, [&](const ParseResult& r) {
            if (r.status == ParseStatus::kBadChecksum) ++bad_cs;
            if (r.status == ParseStatus::kValidFrame) {
                ++valid;
                last_seq = r.frame.seq;
            }
        });
        expect(bad_cs == 1 && valid == 1 && last_seq == 8,
               "4. bad checksum rejected without breaking next valid frame");
    }

    // 5. 线路垃圾前缀 + 残缺帧重同步
    {
        FrameParser parser;
        const std::string noisy =
            "GARBAGE_NOISE_999" + encode_frame(TelemetryFrame{55, 37.25, 12.30});
        int malformed = 0;
        int valid = 0;
        uint64_t seq = 0;
        parser.feed(noisy, [&](const ParseResult& r) {
            if (r.status == ParseStatus::kMalformedFrame) ++malformed;
            if (r.status == ParseStatus::kValidFrame) {
                ++valid;
                seq = r.frame.seq;
            }
        });
        expect(malformed == 1 && valid == 1 && seq == 55,
               "5. resync past garbage prefix before '$'");
    }

    // 6. 无换行符超长脏数据内存保护 + 后续恢复
    {
        FrameParser parser;
        std::string flood(5000, 'X');
        int overflows = 0;
        int valid = 0;
        auto cb = [&](const ParseResult& r) {
            if (r.status == ParseStatus::kBufferOverflow) ++overflows;
            if (r.status == ParseStatus::kValidFrame) ++valid;
        };
        parser.feed(flood, cb);
        const size_t after_flood = parser.pending_bytes();
        parser.feed(encode_frame(TelemetryFrame{99, 38.0, 12.0}), cb);
        expect(overflows == 1 && after_flood == 0 && valid == 1,
               "6. buffer overflow cap (>4096B) and clean recovery");
    }

    std::printf("=== Result: %s (failures=%d) ===\n",
                g_failures == 0 ? "ALL PASSED" : "FAILED", g_failures);
    return g_failures == 0 ? 0 : 1;
}
