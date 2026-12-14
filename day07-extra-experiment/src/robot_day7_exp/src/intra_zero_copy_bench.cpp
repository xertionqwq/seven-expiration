#include <rclcpp/rclcpp.hpp>
#include <std_msgs/msg/byte_multi_array.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <sys/resource.h>
#include <utility>
#include <vector>

namespace {

int64_t steady_ns() {
    using namespace std::chrono;
    return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
}

double cpu_ms_self() {
    struct rusage ru {};
    ::getrusage(RUSAGE_SELF, &ru);
    const double user = static_cast<double>(ru.ru_utime.tv_sec) * 1000.0 +
                        static_cast<double>(ru.ru_utime.tv_usec) / 1000.0;
    const double sys = static_cast<double>(ru.ru_stime.tv_sec) * 1000.0 +
                       static_cast<double>(ru.ru_stime.tv_usec) / 1000.0;
    return user + sys;
}

struct Header {
    uint64_t seq;
    int64_t send_ns;
    uintptr_t pub_data_ptr;
};

struct BenchConfig {
    bool zero_copy = false;
    size_t payload_bytes = 4 * 1024 * 1024;  // 默认 4 MiB（模拟 1080p 图像 / 稠密点云帧）
    uint64_t count = 120;
    double rate_hz = 60.0;
};

class IntraPubNode : public rclcpp::Node {
public:
    IntraPubNode(const BenchConfig& cfg, const rclcpp::NodeOptions& opts)
        : Node("d7_intra_pub", opts), cfg_(cfg) {
        auto qos = rclcpp::QoS(rclcpp::KeepLast(10)).reliable();
        pub_ = this->create_publisher<std_msgs::msg::ByteMultiArray>("/day7/big_frame", qos);

        const auto period = std::chrono::microseconds(
            static_cast<int64_t>(1000000.0 / cfg_.rate_hz));
        timer_ = this->create_wall_timer(period, [this]() { on_timer(); });
    }

    bool finished() const noexcept { return sent_ >= cfg_.count; }
    uint64_t sent() const noexcept { return sent_; }

private:
    void on_timer() {
        if (sent_ >= cfg_.count) {
            timer_->cancel();
            return;
        }
        auto msg = std::make_unique<std_msgs::msg::ByteMultiArray>();
        msg->data.resize(cfg_.payload_bytes);
        // 写入首尾字节确保物理页已分配（避免纯惰性缺页干扰测量）
        msg->data.back() = static_cast<uint8_t>(sent_ & 0xFFu);

        Header hdr{};
        hdr.seq = ++sent_;
        hdr.pub_data_ptr = reinterpret_cast<uintptr_t>(msg->data.data());
        hdr.send_ns = steady_ns();
        std::memcpy(msg->data.data(), &hdr, sizeof(Header));

        if (cfg_.zero_copy) {
            // 关键：move(unique_ptr) 移交所有权，rclcpp 进程内零拷贝直接把同一块堆地址递给订阅回调！
            pub_->publish(std::move(msg));
        } else {
            // 常规路径：传 const ref 走 DDS 序列化 -> 传输 -> 反序列化分配新缓冲
            pub_->publish(*msg);
        }
    }

    BenchConfig cfg_;
    rclcpp::Publisher<std_msgs::msg::ByteMultiArray>::SharedPtr pub_;
    rclcpp::TimerBase::SharedPtr timer_;
    uint64_t sent_ = 0;
};

class IntraSubNode : public rclcpp::Node {
public:
    IntraSubNode(const BenchConfig& cfg, const rclcpp::NodeOptions& opts)
        : Node("d7_intra_sub", opts), cfg_(cfg) {
        latencies_us_.reserve(cfg_.count);
        auto qos = rclcpp::QoS(rclcpp::KeepLast(10)).reliable();
        // 关键：回调参数接 UniquePtr，告诉 rclcpp 可以直接接管发布端移交的独占所有权（零拷贝）
        sub_ = this->create_subscription<std_msgs::msg::ByteMultiArray>(
            "/day7/big_frame", qos,
            [this](std_msgs::msg::ByteMultiArray::UniquePtr msg) { on_msg(std::move(msg)); });
    }

    uint64_t received() const noexcept { return received_; }
    uint64_t same_addr_hits() const noexcept { return same_addr_hits_; }
    const std::vector<double>& latencies_us() const noexcept { return latencies_us_; }

private:
    void on_msg(std_msgs::msg::ByteMultiArray::UniquePtr msg) {
        const int64_t recv_ns = steady_ns();
        if (msg->data.size() < sizeof(Header)) return;

        Header hdr{};
        std::memcpy(&hdr, msg->data.data(), sizeof(Header));
        const uintptr_t sub_ptr = reinterpret_cast<uintptr_t>(msg->data.data());
        const bool same = (sub_ptr == hdr.pub_data_ptr);
        if (same) {
            ++same_addr_hits_;
        }

        const double lat_us = static_cast<double>(recv_ns - hdr.send_ns) / 1000.0;
        latencies_us_.push_back(lat_us);
        ++received_;

        if (received_ <= 3) {
            std::printf("  [Sample #%llu] pub_ptr=0x%llx sub_ptr=0x%llx same_addr=%s lat=%.1f us\n",
                        static_cast<unsigned long long>(hdr.seq),
                        static_cast<unsigned long long>(hdr.pub_data_ptr),
                        static_cast<unsigned long long>(sub_ptr),
                        same ? "YES(ZERO-COPY)" : "NO(COPIED)",
                        lat_us);
            std::fflush(stdout);
        }
    }

    BenchConfig cfg_;
    rclcpp::Subscription<std_msgs::msg::ByteMultiArray>::SharedPtr sub_;
    uint64_t received_ = 0;
    uint64_t same_addr_hits_ = 0;
    std::vector<double> latencies_us_;
};

}  // namespace

int main(int argc, char** argv) {
    rclcpp::init(argc, argv);

    BenchConfig cfg;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--mode" && i + 1 < argc) {
            const std::string m = argv[++i];
            cfg.zero_copy = (m == "zero_copy");
        } else if (arg == "--payload-mb" && i + 1 < argc) {
            cfg.payload_bytes = static_cast<size_t>(std::stoul(argv[++i])) * 1024 * 1024;
        } else if (arg == "--count" && i + 1 < argc) {
            cfg.count = std::stoull(argv[++i]);
        } else if (arg == "--rate-hz" && i + 1 < argc) {
            cfg.rate_hz = std::stod(argv[++i]);
        }
    }

    std::printf(
        "=== Day 7 ROS 2 Intra-Process Benchmark: mode=%s payload=%.1f MiB count=%llu rate=%.1f Hz ===\n",
        cfg.zero_copy ? "zero_copy(intra=true)" : "dds_copy(intra=false)",
        static_cast<double>(cfg.payload_bytes) / (1024.0 * 1024.0),
        static_cast<unsigned long long>(cfg.count),
        cfg.rate_hz);
    std::fflush(stdout);

    rclcpp::NodeOptions opts;
    opts.use_intra_process_comms(cfg.zero_copy);

    auto sub_node = std::make_shared<IntraSubNode>(cfg, opts);
    auto pub_node = std::make_shared<IntraPubNode>(cfg, opts);

    rclcpp::executors::SingleThreadedExecutor exec;
    exec.add_node(sub_node);
    exec.add_node(pub_node);

    const double cpu_start = cpu_ms_self();
    const int64_t wall_start_ns = steady_ns();

    // 等发布完成且订阅收齐（或超时 3 秒防卡死）
    int64_t pub_done_ns = 0;
    while (rclcpp::ok()) {
        exec.spin_some(std::chrono::milliseconds(5));
        if (pub_node->finished()) {
            if (pub_done_ns == 0) pub_done_ns = steady_ns();
            if (sub_node->received() >= cfg.count ||
                (steady_ns() - pub_done_ns) > 2000000000LL) {
                break;
            }
        }
        std::this_thread::sleep_for(std::chrono::microseconds(200));
    }

    const double wall_ms = static_cast<double>(steady_ns() - wall_start_ns) / 1e6;
    const double cpu_ms = cpu_ms_self() - cpu_start;

    auto lats = sub_node->latencies_us();
    std::sort(lats.begin(), lats.end());
    double avg = 0.0;
    for (double v : lats) avg += v;
    if (!lats.empty()) avg /= static_cast<double>(lats.size());
    const double p50 = lats.empty() ? 0.0 : lats[lats.size() / 2];
    const double p99 = lats.empty() ? 0.0 : lats[(lats.size() * 99) / 100];
    const double max_v = lats.empty() ? 0.0 : lats.back();
    const double same_pct =
        sub_node->received() == 0
            ? 0.0
            : (100.0 * static_cast<double>(sub_node->same_addr_hits()) /
               static_cast<double>(sub_node->received()));

    std::printf(
        "[SUMMARY] mode=%s | recv=%llu/%llu | same_ptr=%.1f%% | "
        "lat(us) avg=%.1f p50=%.1f p99=%.1f max=%.1f | wall=%.1fms cpu=%.1fms\n\n",
        cfg.zero_copy ? "zero_copy" : "dds_copy",
        static_cast<unsigned long long>(sub_node->received()),
        static_cast<unsigned long long>(cfg.count),
        same_pct, avg, p50, p99, max_v, wall_ms, cpu_ms);
    std::fflush(stdout);

    rclcpp::shutdown();
    return 0;
}
