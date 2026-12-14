#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "frame_parser.hpp"
#include "serial_util.hpp"
#include "unique_fd.hpp"

#include <cerrno>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <poll.h>
#include <string>
#include <string_view>
#include <termios.h>
#include <thread>
#include <unistd.h>

using namespace embedded_demo;

namespace {

volatile std::sig_atomic_t g_stop = 0;

void handle_signal(int) {
    g_stop = 1;
}

int64_t monotonic_ms() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

void sleep_interruptible_ms(int64_t total_ms) {
    const int64_t deadline = monotonic_ms() + total_ms;
    while (!g_stop) {
        const int64_t rem = deadline - monotonic_ms();
        if (rem <= 0) break;
        const int64_t step = rem > 50 ? 50 : rem;
        std::this_thread::sleep_for(std::chrono::milliseconds(step));
    }
}

struct SimConfig {
    double rate_hz = 5.0;
    uint64_t count = 0;            // 0 表示持续发送直到 Ctrl+C
    std::string device_path;       // 非空时直接向物理串口（如 /dev/ttyUSB0）发送，而非创建 PTY
    int baud = 115200;             // 物理串口波特率（PTY 忽略该参数，真实串口严格生效）
    std::string pts_file = "/tmp/day06_sim.pts";
    bool inject_faults = false;
    int64_t start_delay_ms = 300;  // 留出时间给服务打开从端
    int64_t freeze_after_ms = 0;   // >0 时运行到该时刻暂停发帧（保持设备打开）
    int64_t freeze_duration_ms = 3500;
};

void print_usage(const char* prog) {
    std::printf(
        "Usage: %s [options]\n"
        "  --device <path>             Write to real serial device (e.g. /dev/ttyUSB0) instead of PTY\n"
        "  --baud <bps>                Baud rate for physical serial (default: 115200)\n"
        "  --rate-hz <double>          Telemetry frequency in Hz (default: 5.0)\n"
        "  --count <n>                 Stop after sending <n> valid frames (0 = infinite)\n"
        "  --pts-file <path>           Write PTY slave path here (default: /tmp/day06_sim.pts)\n"
        "  --start-delay-ms <ms>       Wait before first frame (default: 300)\n"
        "  --inject-faults             Inject fragmented, sticky, bad-checksum, garbage-prefix frames\n"
        "  --freeze-after-ms <ms>      Pause sending after <ms> (keep device open) to test watchdog\n"
        "  --freeze-duration-ms <ms>   Duration of silent freeze in ms (default: 3500)\n"
        "  --help                      Show this help\n",
        prog);
}

bool parse_args(int argc, char** argv, SimConfig& cfg) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        auto need_val = [&](const char* name) -> const char* {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "Missing value for %s\n", name);
                return nullptr;
            }
            return argv[++i];
        };
        if (arg == "--help" || arg == "-h") {
            print_usage(argv[0]);
            std::exit(0);
        } else if (arg == "--device") {
            const char* v = need_val("--device");
            if (!v) return false;
            cfg.device_path = v;
        } else if (arg == "--baud") {
            const char* v = need_val("--baud");
            if (!v) return false;
            cfg.baud = std::atoi(v);
        } else if (arg == "--rate-hz") {
            const char* v = need_val("--rate-hz");
            if (!v) return false;
            cfg.rate_hz = std::strtod(v, nullptr);
            if (cfg.rate_hz <= 0.0 || cfg.rate_hz > 1000.0) {
                std::fprintf(stderr, "Invalid --rate-hz: %s\n", v);
                return false;
            }
        } else if (arg == "--count") {
            const char* v = need_val("--count");
            if (!v) return false;
            cfg.count = std::strtoull(v, nullptr, 10);
        } else if (arg == "--pts-file") {
            const char* v = need_val("--pts-file");
            if (!v) return false;
            cfg.pts_file = v;
        } else if (arg == "--start-delay-ms") {
            const char* v = need_val("--start-delay-ms");
            if (!v) return false;
            cfg.start_delay_ms = std::strtoll(v, nullptr, 10);
        } else if (arg == "--inject-faults") {
            cfg.inject_faults = true;
        } else if (arg == "--freeze-after-ms") {
            const char* v = need_val("--freeze-after-ms");
            if (!v) return false;
            cfg.freeze_after_ms = std::strtoll(v, nullptr, 10);
        } else if (arg == "--freeze-duration-ms") {
            const char* v = need_val("--freeze-duration-ms");
            if (!v) return false;
            cfg.freeze_duration_ms = std::strtoll(v, nullptr, 10);
        } else {
            std::fprintf(stderr, "Unknown option: %s\n", argv[i]);
            return false;
        }
    }
    return true;
}

// 非阻塞 PTY 主端写入：在限定时间内重试短写与 EAGAIN，避免无人读从端时永久阻塞。
bool write_chunk(int fd, std::string_view data, bool& warned_full) {
    size_t offset = 0;
    const int64_t deadline = monotonic_ms() + 250;
    while (offset < data.size() && !g_stop) {
        const ssize_t n = ::write(fd, data.data() + offset, data.size() - offset);
        if (n > 0) {
            offset += static_cast<size_t>(n);
            warned_full = false;
            continue;
        }
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            const int64_t rem = deadline - monotonic_ms();
            if (rem <= 0) {
                if (!warned_full) {
                    std::printf("[SIM] PTY buffer full (no reader attached yet), dropping current chunk\n");
                    std::fflush(stdout);
                    warned_full = true;
                }
                return false;
            }
            struct pollfd pfd {};
            pfd.fd = fd;
            pfd.events = POLLOUT;
            ::poll(&pfd, 1, static_cast<int>(rem > 50 ? 50 : rem));
            continue;
        }
        std::fprintf(stderr, "[SIM] write error: %s\n", std::strerror(errno));
        return false;
    }
    return offset == data.size();
}

TelemetryFrame make_frame(uint64_t seq) {
    const double temp = 36.0 + 2.5 * std::sin(static_cast<double>(seq) * 0.2);
    const double volt = 12.10 + 0.15 * std::cos(static_cast<double>(seq) * 0.15);
    return TelemetryFrame{seq, temp, volt};
}

}  // namespace

int main(int argc, char** argv) {
    SimConfig cfg;
    if (!parse_args(argc, argv, cfg)) {
        print_usage(argv[0]);
        return 1;
    }

    struct sigaction sa {};
    sa.sa_handler = handle_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    ::sigaction(SIGINT, &sa, nullptr);
    ::sigaction(SIGTERM, &sa, nullptr);
    ::signal(SIGPIPE, SIG_IGN);

    UniqueFd master_fd;
    const bool use_real_serial = !cfg.device_path.empty();

    if (use_real_serial) {
        // 物理串口发送模式（如 /dev/ttyUSB0，搭配另一块 CH340G 构成真硬件 UART 链路）
        master_fd.reset(::open(cfg.device_path.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC));
        if (!master_fd) {
            std::fprintf(stderr, "[SIM] open(%s) failed: %s\n",
                         cfg.device_path.c_str(), std::strerror(errno));
            return 1;
        }
        if (::isatty(master_fd.get()) && !configure_raw_tty(master_fd.get(), cfg.baud, "SIM")) {
            return 1;
        }
        std::printf("[SIM] SERIAL ready: device=%s baud=%d rate=%.1fHz faults=%s count=%llu freeze_after=%lldms\n",
                    cfg.device_path.c_str(), cfg.baud, cfg.rate_hz,
                    cfg.inject_faults ? "on" : "off",
                    static_cast<unsigned long long>(cfg.count),
                    static_cast<long long>(cfg.freeze_after_ms));
        std::fflush(stdout);
    } else {
        // 1. 打开 PTY 主端（内核字符设备 /dev/ptmx），模拟串口发送芯片
        master_fd.reset(::posix_openpt(O_RDWR | O_NOCTTY | O_NONBLOCK));
        if (!master_fd) {
            std::perror("[SIM] posix_openpt failed");
            return 1;
        }
        if (::grantpt(master_fd.get()) != 0 || ::unlockpt(master_fd.get()) != 0) {
            std::perror("[SIM] grantpt/unlockpt failed");
            return 1;
        }

        const char* slave_name = ::ptsname(master_fd.get());
        if (!slave_name) {
            std::perror("[SIM] ptsname failed");
            return 1;
        }
        const std::string slave_path(slave_name);

        // 2. 配置 Raw 模式 termios：关回显、关行缓冲、禁止 \n -> \r\n 改写
        struct termios tio {};
        if (::tcgetattr(master_fd.get(), &tio) == 0) {
            ::cfmakeraw(&tio);
            ::tcsetattr(master_fd.get(), TCSANOW, &tio);
        }

        // 将从端路径写入约定的临时文件，方便服务或脚本读取
        if (!cfg.pts_file.empty()) {
            std::ofstream ofs(cfg.pts_file, std::ios::trunc);
            if (ofs) {
                ofs << slave_path << '\n';
                ofs.flush();
            }
        }

        std::printf("[SIM] PTY ready: slave=%s rate=%.1fHz faults=%s count=%llu freeze_after=%lldms\n",
                    slave_path.c_str(), cfg.rate_hz,
                    cfg.inject_faults ? "on" : "off",
                    static_cast<unsigned long long>(cfg.count),
                    static_cast<long long>(cfg.freeze_after_ms));
        std::fflush(stdout);
    }

    if (cfg.start_delay_ms > 0) {
        sleep_interruptible_ms(cfg.start_delay_ms);
    }

    const int64_t period_ms = std::max<int64_t>(1, static_cast<int64_t>(1000.0 / cfg.rate_hz));
    const int64_t start_ms = monotonic_ms();
    bool freeze_done = false;
    bool warned_full = false;

    uint64_t seq = 1;
    uint64_t step = 0;
    uint64_t valid_sent = 0;
    uint64_t fragmented_sent = 0;
    uint64_t sticky_pairs_sent = 0;
    uint64_t corrupt_sent = 0;
    uint64_t garbage_prefix_sent = 0;

    while (!g_stop) {
        if (cfg.count > 0 && valid_sent >= cfg.count) {
            break;
        }

        // 实验 B1：中途冻结发帧，但保持 PTY 主端不关闭，用于触发服务看门狗 TIMEOUT -> ONLINE 恢复
        if (cfg.freeze_after_ms > 0 && !freeze_done &&
            (monotonic_ms() - start_ms) >= cfg.freeze_after_ms) {
            freeze_done = true;
            std::printf("[SIM] FREEZE start: staying silent for %lldms (PTY stays open)\n",
                        static_cast<long long>(cfg.freeze_duration_ms));
            std::fflush(stdout);
            sleep_interruptible_ms(cfg.freeze_duration_ms);
            if (g_stop) break;
            std::printf("[SIM] FREEZE end: resuming telemetry frames\n");
            std::fflush(stdout);
        }

        if (!cfg.inject_faults) {
            const std::string wire = encode_frame(make_frame(seq));
            if (write_chunk(master_fd.get(), wire, warned_full)) {
                ++valid_sent;
                ++seq;
            }
        } else {
            const uint64_t mode = step % 5;
            if (mode == 0) {
                // 正常单帧
                const std::string wire = encode_frame(make_frame(seq));
                if (write_chunk(master_fd.get(), wire, warned_full)) {
                    ++valid_sent;
                    ++seq;
                }
            } else if (mode == 1) {
                // 分片拆写（模拟半包分 3 次到达）
                const std::string wire = encode_frame(make_frame(seq));
                const size_t p1 = wire.size() / 3;
                const size_t p2 = (wire.size() * 2) / 3;
                bool ok = write_chunk(master_fd.get(), std::string_view(wire).substr(0, p1), warned_full);
                sleep_interruptible_ms(15);
                if (ok) ok = write_chunk(master_fd.get(), std::string_view(wire).substr(p1, p2 - p1), warned_full);
                sleep_interruptible_ms(15);
                if (ok) ok = write_chunk(master_fd.get(), std::string_view(wire).substr(p2), warned_full);
                if (ok) {
                    ++valid_sent;
                    ++fragmented_sent;
                    ++seq;
                }
            } else if (mode == 2 && (cfg.count == 0 || valid_sent + 2 <= cfg.count)) {
                // 两帧粘包合并进一次 write()
                const std::string wire =
                    encode_frame(make_frame(seq)) + encode_frame(make_frame(seq + 1));
                if (write_chunk(master_fd.get(), wire, warned_full)) {
                    valid_sent += 2;
                    ++sticky_pairs_sent;
                    seq += 2;
                }
            } else if (mode == 3) {
                // 注入 1 帧坏 XOR 校验 + 紧跟 1 帧正常帧
                const std::string bad = encode_corrupt_frame(make_frame(seq));
                const std::string good = encode_frame(make_frame(seq));
                if (write_chunk(master_fd.get(), bad, warned_full)) {
                    ++corrupt_sent;
                }
                if (write_chunk(master_fd.get(), good, warned_full)) {
                    ++valid_sent;
                    ++seq;
                }
            } else {
                // 注入行首噪声前缀 + 合法帧（验证重同步）
                const std::string noisy = "NOISE_XYZ" + encode_frame(make_frame(seq));
                if (write_chunk(master_fd.get(), noisy, warned_full)) {
                    ++garbage_prefix_sent;
                    ++valid_sent;
                    ++seq;
                }
            }
        }

        ++step;
        sleep_interruptible_ms(period_ms);
    }

    // 留出短暂缓冲时间让读端取走最后写入的内核字节，避免主端过早关闭触发 EIO
    if (!g_stop && cfg.count > 0) {
        sleep_interruptible_ms(150);
    }

    if (!use_real_serial && !cfg.pts_file.empty()) {
        ::unlink(cfg.pts_file.c_str());
    }

    std::printf(
        "[SIM] SUMMARY valid_sent=%llu fragmented=%llu sticky_pairs=%llu corrupt=%llu garbage_prefix=%llu\n",
        static_cast<unsigned long long>(valid_sent),
        static_cast<unsigned long long>(fragmented_sent),
        static_cast<unsigned long long>(sticky_pairs_sent),
        static_cast<unsigned long long>(corrupt_sent),
        static_cast<unsigned long long>(garbage_prefix_sent));
    std::fflush(stdout);
    return 0;
}
