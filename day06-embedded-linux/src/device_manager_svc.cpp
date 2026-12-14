#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "frame_parser.hpp"
#include "serial_util.hpp"
#include "unique_fd.hpp"

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <string>
#include <string_view>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <sys/timerfd.h>
#include <sys/un.h>
#include <termios.h>
#include <unistd.h>
#include <unordered_map>
#include <vector>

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

enum class DeviceState {
    kInit,
    kOnline,
    kTimeout,
    kDisconnected,
};

const char* state_name(DeviceState s) noexcept {
    switch (s) {
        case DeviceState::kInit:         return "INIT";
        case DeviceState::kOnline:       return "ONLINE";
        case DeviceState::kTimeout:      return "TIMEOUT";
        case DeviceState::kDisconnected: return "DISCONNECTED";
    }
    return "UNKNOWN";
}

struct SvcConfig {
    std::string device_path;
    std::string pts_file;
    int baud = 115200;
    std::string sock_path = "/tmp/day06_devmgr.sock";
    int64_t timeout_ms = 2000;
    int64_t tick_ms = 200;
    int64_t run_ms = 0;  // 0 表示持续运行直到信号退出
    bool exit_on_disconnect = false;
    bool verbose = false;
};

void print_usage(const char* prog) {
    std::printf(
        "Usage: %s (--device <tty_path> | --pts-file <file>) [options]\n"
        "  --device <path>         Serial/PTY slave path (e.g. /dev/pts/3 or /dev/ttyUSB1)\n"
        "  --pts-file <path>       Read slave path from file (e.g. /tmp/day06_sim.pts)\n"
        "  --baud <bps>            Baud rate for physical serial (default: 115200)\n"
        "  --sock <path>           Unix Domain Socket path (default: /tmp/day06_devmgr.sock)\n"
        "  --timeout-ms <ms>       Watchdog silence timeout in ms (default: 2000)\n"
        "  --tick-ms <ms>          Watchdog timerfd period in ms (default: 200)\n"
        "  --run-ms <ms>           Auto-exit after <ms> (0 = run until SIGINT/SIGTERM)\n"
        "  --exit-on-disconnect    Exit immediately after EPOLLHUP/DISCONNECTED\n"
        "  --verbose               Log every valid telemetry frame\n"
        "  --help                  Show this help\n",
        prog);
}

bool parse_args(int argc, char** argv, SvcConfig& cfg) {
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
        } else if (arg == "--pts-file") {
            const char* v = need_val("--pts-file");
            if (!v) return false;
            cfg.pts_file = v;
        } else if (arg == "--baud") {
            const char* v = need_val("--baud");
            if (!v) return false;
            cfg.baud = std::atoi(v);
        } else if (arg == "--sock") {
            const char* v = need_val("--sock");
            if (!v) return false;
            cfg.sock_path = v;
        } else if (arg == "--timeout-ms") {
            const char* v = need_val("--timeout-ms");
            if (!v) return false;
            cfg.timeout_ms = std::strtoll(v, nullptr, 10);
        } else if (arg == "--tick-ms") {
            const char* v = need_val("--tick-ms");
            if (!v) return false;
            cfg.tick_ms = std::strtoll(v, nullptr, 10);
        } else if (arg == "--run-ms") {
            const char* v = need_val("--run-ms");
            if (!v) return false;
            cfg.run_ms = std::strtoll(v, nullptr, 10);
        } else if (arg == "--exit-on-disconnect") {
            cfg.exit_on_disconnect = true;
        } else if (arg == "--verbose") {
            cfg.verbose = true;
        } else {
            std::fprintf(stderr, "Unknown option: %s\n", argv[i]);
            return false;
        }
    }
    if (cfg.device_path.empty() && !cfg.pts_file.empty()) {
        std::ifstream ifs(cfg.pts_file);
        std::getline(ifs, cfg.device_path);
        while (!cfg.device_path.empty() &&
               (cfg.device_path.back() == '\r' || cfg.device_path.back() == '\n')) {
            cfg.device_path.pop_back();
        }
    }
    if (cfg.device_path.empty()) {
        std::fprintf(stderr, "Error: must provide --device or valid --pts-file\n");
        return false;
    }
    if (cfg.timeout_ms <= 0 || cfg.tick_ms <= 0) {
        std::fprintf(stderr, "Error: --timeout-ms and --tick-ms must be > 0\n");
        return false;
    }
    return true;
}

UniqueFd open_serial_raw(const std::string& path, int baud) {
    UniqueFd fd(::open(path.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC));
    if (!fd) {
        std::fprintf(stderr, "[SVC] open(%s) failed: %s\n", path.c_str(), std::strerror(errno));
        return {};
    }
    if (::isatty(fd.get()) && !configure_raw_tty(fd.get(), baud, "SVC")) {
        return {};
    }
    return fd;
}

UniqueFd create_timer_fd(int64_t tick_ms) {
    UniqueFd fd(::timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC));
    if (!fd) {
        std::perror("[SVC] timerfd_create failed");
        return {};
    }
    struct itimerspec its {};
    its.it_interval.tv_sec = tick_ms / 1000;
    its.it_interval.tv_nsec = (tick_ms % 1000) * 1000000L;
    its.it_value = its.it_interval;
    if (::timerfd_settime(fd.get(), 0, &its, nullptr) != 0) {
        std::perror("[SVC] timerfd_settime failed");
        return {};
    }
    return fd;
}

UniqueFd create_uds_listener(const std::string& sock_path) {
    if (sock_path.rfind("/mnt/", 0) == 0) {
        std::fprintf(stderr,
                     "[SVC] WARN: Unix Domain Socket on %s (DrvFs) may fail; use /tmp/ instead\n",
                     sock_path.c_str());
    }
    struct sockaddr_un addr {};
    if (sock_path.size() >= sizeof(addr.sun_path)) {
        std::fprintf(stderr, "[SVC] sock path too long: %s\n", sock_path.c_str());
        return {};
    }

    UniqueFd fd(::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0));
    if (!fd) {
        std::perror("[SVC] socket(AF_UNIX) failed");
        return {};
    }
    ::unlink(sock_path.c_str());

    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, sock_path.c_str(), sock_path.size() + 1);
    if (::bind(fd.get(), reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0) {
        std::fprintf(stderr, "[SVC] bind(%s) failed: %s\n", sock_path.c_str(), std::strerror(errno));
        return {};
    }
    if (::listen(fd.get(), 16) != 0) {
        std::perror("[SVC] listen(AF_UNIX) failed");
        ::unlink(sock_path.c_str());
        return {};
    }
    return fd;
}

bool epoll_add(int epfd, int fd, uint32_t events) {
    struct epoll_event ev {};
    ev.events = events;
    ev.data.fd = fd;
    return ::epoll_ctl(epfd, EPOLL_CTL_ADD, fd, &ev) == 0;
}

struct ClientConn {
    UniqueFd fd;
    std::string rx_buf;
    int64_t accepted_at_ms = 0;
};

struct DeviceMetrics {
    DeviceState state = DeviceState::kInit;
    TelemetryFrame last_frame{};
    bool has_valid_frame = false;
    int64_t start_ms = 0;
    int64_t last_valid_rx_ms = 0;

    uint64_t valid_frames = 0;
    uint64_t bad_checksum_frames = 0;
    uint64_t malformed_frames = 0;
    uint64_t overflow_events = 0;
    uint64_t timeout_events = 0;
    uint64_t recovery_events = 0;
    uint64_t bytes_read = 0;
    uint64_t epoll_wakeups = 0;
    uint64_t uds_queries = 0;
};

std::string format_status_line(const DeviceMetrics& m, int64_t now_ms) {
    const int64_t silent_ms =
        m.has_valid_frame ? (now_ms - m.last_valid_rx_ms) : (now_ms - m.start_ms);
    char buf[320];
    std::snprintf(
        buf, sizeof(buf),
        "OK state=%s seq=%llu temp=%.2f volt=%.2f valid=%llu bad_cs=%llu malformed=%llu "
        "timeouts=%llu recoveries=%llu silent_ms=%lld epoll_wakeups=%llu\n",
        state_name(m.state),
        static_cast<unsigned long long>(m.last_frame.seq),
        m.last_frame.temp_c,
        m.last_frame.volt_v,
        static_cast<unsigned long long>(m.valid_frames),
        static_cast<unsigned long long>(m.bad_checksum_frames),
        static_cast<unsigned long long>(m.malformed_frames),
        static_cast<unsigned long long>(m.timeout_events),
        static_cast<unsigned long long>(m.recovery_events),
        static_cast<long long>(silent_ms),
        static_cast<unsigned long long>(m.epoll_wakeups));
    return std::string(buf);
}

void write_best_effort(int fd, std::string_view data) {
    size_t off = 0;
    while (off < data.size()) {
        const ssize_t n = ::write(fd, data.data() + off, data.size() - off);
        if (n > 0) {
            off += static_cast<size_t>(n);
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else {
            break;
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    SvcConfig cfg;
    if (!parse_args(argc, argv, cfg)) {
        print_usage(argv[0]);
        return 1;
    }

    struct sigaction sa {};
    sa.sa_handler = handle_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;  // 不设 SA_RESTART，确保 SIGINT/SIGTERM 立刻打断 epoll_wait
    ::sigaction(SIGINT, &sa, nullptr);
    ::sigaction(SIGTERM, &sa, nullptr);
    ::signal(SIGPIPE, SIG_IGN);

    UniqueFd serial_fd = open_serial_raw(cfg.device_path, cfg.baud);
    if (!serial_fd) return 1;

    UniqueFd timer_fd = create_timer_fd(cfg.tick_ms);
    if (!timer_fd) return 1;

    UniqueFd uds_fd = create_uds_listener(cfg.sock_path);
    if (!uds_fd) return 1;

    UniqueFd epoll_fd(::epoll_create1(EPOLL_CLOEXEC));
    if (!epoll_fd) {
        std::perror("[SVC] epoll_create1 failed");
        ::unlink(cfg.sock_path.c_str());
        return 1;
    }

    if (!epoll_add(epoll_fd.get(), serial_fd.get(), EPOLLIN) ||
        !epoll_add(epoll_fd.get(), timer_fd.get(), EPOLLIN) ||
        !epoll_add(epoll_fd.get(), uds_fd.get(), EPOLLIN)) {
        std::perror("[SVC] epoll_ctl ADD failed");
        ::unlink(cfg.sock_path.c_str());
        return 1;
    }

    DeviceMetrics m;
    m.start_ms = monotonic_ms();
    int64_t last_stats_ms = m.start_ms;
    uint64_t last_stats_wakeups = 0;

    FrameParser parser;
    std::unordered_map<int, ClientConn> uds_clients;

    std::printf(
        "[SVC] started: device=%s baud=%d sock=%s timeout=%lldms tick=%lldms\n",
        cfg.device_path.c_str(), cfg.baud, cfg.sock_path.c_str(),
        static_cast<long long>(cfg.timeout_ms),
        static_cast<long long>(cfg.tick_ms));
    std::fflush(stdout);

    auto on_parse_event = [&](const ParseResult& r) {
        const int64_t now_ms = monotonic_ms();
        switch (r.status) {
            case ParseStatus::kValidFrame: {
                ++m.valid_frames;
                m.last_frame = r.frame;
                m.has_valid_frame = true;
                m.last_valid_rx_ms = now_ms;

                if (m.state != DeviceState::kOnline) {
                    const DeviceState prev = m.state;
                    m.state = DeviceState::kOnline;
                    if (prev == DeviceState::kTimeout) {
                        ++m.recovery_events;
                    }
                    std::printf("[SVC] STATE %s -> ONLINE (seq=%llu temp=%.2f volt=%.2f)\n",
                                state_name(prev),
                                static_cast<unsigned long long>(r.frame.seq),
                                r.frame.temp_c, r.frame.volt_v);
                    std::fflush(stdout);
                } else if (cfg.verbose || m.valid_frames <= 5 || m.valid_frames % 10 == 0) {
                    std::printf("[SVC] FRAME seq=%llu temp=%.2f volt=%.2f (valid=%llu)\n",
                                static_cast<unsigned long long>(r.frame.seq),
                                r.frame.temp_c, r.frame.volt_v,
                                static_cast<unsigned long long>(m.valid_frames));
                    std::fflush(stdout);
                }
                break;
            }
            case ParseStatus::kBadChecksum: {
                ++m.bad_checksum_frames;
                std::printf("[SVC] WARN bad_checksum (#%llu): %s\n",
                            static_cast<unsigned long long>(m.bad_checksum_frames),
                            r.detail.c_str());
                std::fflush(stdout);
                break;
            }
            case ParseStatus::kMalformedFrame: {
                ++m.malformed_frames;
                std::printf("[SVC] WARN malformed (#%llu): %s\n",
                            static_cast<unsigned long long>(m.malformed_frames),
                            r.detail.c_str());
                std::fflush(stdout);
                break;
            }
            case ParseStatus::kBufferOverflow: {
                ++m.overflow_events;
                std::printf("[SVC] WARN buffer_overflow (#%llu): %s\n",
                            static_cast<unsigned long long>(m.overflow_events),
                            r.detail.c_str());
                std::fflush(stdout);
                break;
            }
        }
    };

    struct epoll_event events[16];
    char io_buf[1024];

    // 核心单线程 epoll 事件循环（与 Netlib Reactor 一脉相承）
    while (!g_stop) {
        const int nfds = ::epoll_wait(epoll_fd.get(), events, 16, -1);
        if (nfds < 0) {
            if (errno == EINTR) continue;
            std::perror("[SVC] epoll_wait failed");
            break;
        }
        ++m.epoll_wakeups;

        for (int i = 0; i < nfds; ++i) {
            const int fd = events[i].data.fd;
            const uint32_t ev = events[i].events;

            if (serial_fd && fd == serial_fd.get()) {
                bool peer_closed = false;
                for (;;) {
                    const ssize_t n = ::read(serial_fd.get(), io_buf, sizeof(io_buf));
                    if (n > 0) {
                        m.bytes_read += static_cast<uint64_t>(n);
                        parser.feed(std::string_view(io_buf, static_cast<size_t>(n)), on_parse_event);
                    } else if (n == 0) {
                        // TTY/串口上 read()==0 不等同于 TCP EOF；仅当伴随 EPOLLHUP/EPOLLERR 才视作断连
                        if (ev & (EPOLLHUP | EPOLLERR)) {
                            peer_closed = true;
                        }
                        break;
                    } else {
                        if (errno == EINTR) continue;
                        if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                        if (errno == EIO) {
                            // Linux PTY 语义：主端关闭后从端 read() 返回 -1 且 errno == EIO
                            peer_closed = true;
                            break;
                        }
                        std::fprintf(stderr, "[SVC] serial read error: %s\n", std::strerror(errno));
                        peer_closed = true;
                        break;
                    }
                }

                if (peer_closed || (ev & (EPOLLHUP | EPOLLERR))) {
                    // 关键防忙等：立刻把已挂断的 serial_fd 从 epoll 摘除，否则 epoll_wait 会 100% CPU 空转
                    ::epoll_ctl(epoll_fd.get(), EPOLL_CTL_DEL, serial_fd.get(), nullptr);
                    serial_fd.reset();
                    const DeviceState prev = m.state;
                    m.state = DeviceState::kDisconnected;
                    std::printf(
                        "[SVC] STATE %s -> DISCONNECTED (events=0x%x, serial_fd detached from epoll)\n",
                        state_name(prev), ev);
                    std::fflush(stdout);
                    if (cfg.exit_on_disconnect) {
                        g_stop = 1;
                    }
                }
            } else if (fd == timer_fd.get()) {
                uint64_t expirations = 0;
                while (::read(timer_fd.get(), &expirations, sizeof(expirations)) > 0) {
                }

                const int64_t now_ms = monotonic_ms();
                if (m.state == DeviceState::kOnline && (now_ms - m.last_valid_rx_ms) >= cfg.timeout_ms) {
                    m.state = DeviceState::kTimeout;
                    ++m.timeout_events;
                    std::printf("[SVC] STATE ONLINE -> TIMEOUT (silent=%lldms >= %lldms)\n",
                                static_cast<long long>(now_ms - m.last_valid_rx_ms),
                                static_cast<long long>(cfg.timeout_ms));
                    std::fflush(stdout);
                } else if (m.state == DeviceState::kInit && (now_ms - m.start_ms) >= cfg.timeout_ms) {
                    m.state = DeviceState::kTimeout;
                    ++m.timeout_events;
                    std::printf("[SVC] STATE INIT -> TIMEOUT (no valid frame for %lldms)\n",
                                static_cast<long long>(now_ms - m.start_ms));
                    std::fflush(stdout);
                }

                // 每秒输出一次运行指标，直观验证断连后 epoll_wakeups/s 稳定在 ~5（仅 timerfd），零 CPU 空转
                if ((now_ms - last_stats_ms) >= 1000) {
                    const uint64_t wakeups_1s = m.epoll_wakeups - last_stats_wakeups;
                    std::printf(
                        "[SVC] STATS state=%s bytes=%llu valid=%llu bad_cs=%llu malformed=%llu timeouts=%llu epoll_wakeups/s=%llu\n",
                        state_name(m.state),
                        static_cast<unsigned long long>(m.bytes_read),
                        static_cast<unsigned long long>(m.valid_frames),
                        static_cast<unsigned long long>(m.bad_checksum_frames),
                        static_cast<unsigned long long>(m.malformed_frames),
                        static_cast<unsigned long long>(m.timeout_events),
                        static_cast<unsigned long long>(wakeups_1s));
                    std::fflush(stdout);
                    last_stats_ms = now_ms;
                    last_stats_wakeups = m.epoll_wakeups;
                }

                // 清理超过 5 秒未发完命令的闲置 UDS 客户端
                std::vector<int> stale_fds;
                for (const auto& [cfd, conn] : uds_clients) {
                    if ((now_ms - conn.accepted_at_ms) > 5000) {
                        stale_fds.push_back(cfd);
                    }
                }
                for (int cfd : stale_fds) {
                    ::epoll_ctl(epoll_fd.get(), EPOLL_CTL_DEL, cfd, nullptr);
                    uds_clients.erase(cfd);
                }

                if (cfg.run_ms > 0 && (now_ms - m.start_ms) >= cfg.run_ms) {
                    g_stop = 1;
                }
            } else if (fd == uds_fd.get()) {
                for (;;) {
                    const int cfd = ::accept4(uds_fd.get(), nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
                    if (cfd < 0) {
                        if (errno == EINTR) continue;
                        break;
                    }
                    if (!epoll_add(epoll_fd.get(), cfd, EPOLLIN)) {
                        ::close(cfd);
                        continue;
                    }
                    uds_clients.emplace(cfd, ClientConn{UniqueFd(cfd), {}, monotonic_ms()});
                }
            } else {
                auto it = uds_clients.find(fd);
                if (it == uds_clients.end()) continue;

                bool done = false;
                for (;;) {
                    const ssize_t n = ::read(fd, io_buf, sizeof(io_buf));
                    if (n > 0) {
                        it->second.rx_buf.append(io_buf, static_cast<size_t>(n));
                        if (it->second.rx_buf.find('\n') != std::string::npos ||
                            it->second.rx_buf.size() >= 256) {
                            done = true;
                            break;
                        }
                    } else if (n == 0) {
                        done = true;
                        break;
                    } else {
                        if (errno == EINTR) continue;
                        if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                        done = true;
                        break;
                    }
                }

                if (done || (ev & (EPOLLHUP | EPOLLERR))) {
                    std::string cmd = it->second.rx_buf;
                    while (!cmd.empty() && (cmd.back() == '\n' || cmd.back() == '\r' || cmd.back() == ' ')) {
                        cmd.pop_back();
                    }
                    if (!cmd.empty()) {
                        ++m.uds_queries;
                        if (cmd == "STATUS") {
                            write_best_effort(fd, format_status_line(m, monotonic_ms()));
                        } else if (cmd == "PING") {
                            write_best_effort(fd, "PONG\n");
                        } else {
                            write_best_effort(fd, "ERR unknown_command\n");
                        }
                    }
                    ::epoll_ctl(epoll_fd.get(), EPOLL_CTL_DEL, fd, nullptr);
                    uds_clients.erase(it);
                }
            }
        }
    }

    uds_clients.clear();
    uds_fd.reset();
    ::unlink(cfg.sock_path.c_str());

    std::printf(
        "[SVC] SUMMARY state=%s valid=%llu bad_cs=%llu malformed=%llu overflows=%llu "
        "timeouts=%llu recoveries=%llu uds_queries=%llu bytes_read=%llu epoll_wakeups=%llu\n",
        state_name(m.state),
        static_cast<unsigned long long>(m.valid_frames),
        static_cast<unsigned long long>(m.bad_checksum_frames),
        static_cast<unsigned long long>(m.malformed_frames),
        static_cast<unsigned long long>(m.overflow_events),
        static_cast<unsigned long long>(m.timeout_events),
        static_cast<unsigned long long>(m.recovery_events),
        static_cast<unsigned long long>(m.uds_queries),
        static_cast<unsigned long long>(m.bytes_read),
        static_cast<unsigned long long>(m.epoll_wakeups));
    std::fflush(stdout);
    return 0;
}
