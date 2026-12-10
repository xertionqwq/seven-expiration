#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <numeric>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <rclcpp/rclcpp.hpp>
#include <sensor_msgs/msg/compressed_image.hpp>

#include "perf_common.hpp"

using namespace std::chrono_literals;

namespace {

struct Summary {
  double avg{0.0};
  double p99{0.0};
  double max{0.0};
};

Summary summarize(std::vector<double>& samples) {
  if (samples.empty()) {
    return {};
  }
  std::sort(samples.begin(), samples.end());
  const double sum = std::accumulate(samples.begin(), samples.end(), 0.0);
  const size_t n = samples.size();
  const size_t p99_idx = std::min(
      n - 1,
      static_cast<size_t>(std::ceil(0.99 * static_cast<double>(n))) - 1);
  return Summary{
      sum / static_cast<double>(n),
      samples[p99_idx],
      samples.back(),
  };
}

std::string join_tids(const std::set<std::string>& tids) {
  if (tids.empty()) {
    return "-";
  }
  std::ostringstream oss;
  bool first = true;
  for (const auto& t : tids) {
    if (!first) {
      oss << ",";
    }
    first = false;
    oss << t;
  }
  return oss.str();
}

struct StreamWindow {
  uint64_t window_recv{0};
  uint64_t window_lost{0};
  uint64_t total_lost{0};
  bool has_seq{false};
  uint64_t last_seq{0};
  size_t last_bytes{0};
  std::vector<double> latencies_ms;
  std::vector<double> gaps_ms;
  std::set<std::string> tids;
  bool has_last_tp{false};
  std::chrono::steady_clock::time_point last_tp;
};

}  // namespace

class PerfSubscriberNode : public rclcpp::Node {
 public:
  PerfSubscriberNode() : Node("perf_subscriber_node") {
    const std::string reliability_param =
        this->declare_parameter<std::string>("reliability", "reliable");
    depth_ = std::max<int64_t>(1, this->declare_parameter<int64_t>("depth", 10));
    work_ms_ = std::max<int64_t>(0, this->declare_parameter<int64_t>("work_ms", 0));
    enable_fast_tick_ = this->declare_parameter<bool>("enable_fast_tick", false);
    executor_mode_ = this->declare_parameter<std::string>("executor_mode", "single");

    if (executor_mode_ != "single" &&
        executor_mode_ != "multi_default" &&
        executor_mode_ != "multi_isolated") {
      RCLCPP_WARN(
          this->get_logger(),
          "Unknown executor_mode '%s', falling back to 'single'",
          executor_mode_.c_str());
      executor_mode_ = "single";
    }

    const rclcpp::QoS data_qos =
        robot_perf::make_qos(reliability_param, depth_, this->get_logger(), &reliability_);

    // 决定各订阅与统计定时器绑定的 CallbackGroup：
    // - single: 全部使用节点默认互斥回调组（SingleThreadedExecutor）
    // - multi_default: 故意把快/慢订阅都留在默认互斥回调组，复现“开了多线程 Executor 照样互卡”的经典坑；
    //                  仅把 1 Hz 统计 timer 放进独立 stats_group_ 以保证指标打印不被拖死
    // - multi_isolated: 快/慢订阅分别放进两个独立 MutuallyExclusive 回调组，实现跨线程并行隔离
    rclcpp::SubscriptionOptions data_opts;
    rclcpp::SubscriptionOptions fast_opts;
    rclcpp::CallbackGroup::SharedPtr stats_group = nullptr;

    if (executor_mode_ == "multi_default") {
      stats_group_ = this->create_callback_group(rclcpp::CallbackGroupType::MutuallyExclusive);
      stats_group = stats_group_;
    } else if (executor_mode_ == "multi_isolated") {
      slow_group_ = this->create_callback_group(rclcpp::CallbackGroupType::MutuallyExclusive);
      fast_group_ = this->create_callback_group(rclcpp::CallbackGroupType::MutuallyExclusive);
      stats_group_ = this->create_callback_group(rclcpp::CallbackGroupType::MutuallyExclusive);
      data_opts.callback_group = slow_group_;
      fast_opts.callback_group = fast_group_;
      stats_group = stats_group_;
    }

    data_sub_ = this->create_subscription<sensor_msgs::msg::CompressedImage>(
        "/perf/data",
        data_qos,
        std::bind(&PerfSubscriberNode::on_data_msg, this, std::placeholders::_1),
        data_opts);

    if (enable_fast_tick_) {
      rclcpp::QoS fast_qos{rclcpp::KeepLast(10)};
      fast_qos.reliable().durability_volatile();
      fast_sub_ = this->create_subscription<sensor_msgs::msg::CompressedImage>(
          "/perf/fast_tick",
          fast_qos,
          std::bind(&PerfSubscriberNode::on_fast_msg, this, std::placeholders::_1),
          fast_opts);
    }

    last_report_tp_ = std::chrono::steady_clock::now();
    stats_timer_ = this->create_wall_timer(
        1s,
        std::bind(&PerfSubscriberNode::on_stats_timer, this),
        stats_group);

    RCLCPP_INFO(
        this->get_logger(),
        "[SubConfig] executor_mode=%s qos=%s/d%ld work_ms=%ld fast_tick=%s",
        executor_mode_.c_str(),
        reliability_.c_str(),
        static_cast<long>(depth_),
        static_cast<long>(work_ms_),
        enable_fast_tick_ ? "on" : "off");
  }

  const std::string& executor_mode() const { return executor_mode_; }

 private:
  void record_sample(
      StreamWindow& win,
      const sensor_msgs::msg::CompressedImage& msg,
      const rclcpp::Time& recv_time,
      const std::chrono::steady_clock::time_point& steady_now,
      const std::string& tid,
      const char* stream_name) {
    uint64_t seq = 0;
    const bool has_valid_seq = robot_perf::decode_seq(msg.data, seq);
    const double lat_ms = (recv_time - rclcpp::Time(msg.header.stamp)).nanoseconds() / 1e6;

    bool reset_detected = false;
    {
      std::lock_guard<std::mutex> lock(stats_mu_);
      ++win.window_recv;
      win.last_bytes = msg.data.size();
      win.latencies_ms.push_back(lat_ms);
      win.tids.insert(tid);

      if (win.has_last_tp) {
        const double gap_ms =
            std::chrono::duration<double, std::milli>(steady_now - win.last_tp).count();
        win.gaps_ms.push_back(gap_ms);
      }
      win.has_last_tp = true;
      win.last_tp = steady_now;

      if (has_valid_seq) {
        if (!win.has_seq) {
          win.has_seq = true;
          win.last_seq = seq;
        } else if (seq > win.last_seq + 1) {
          const uint64_t gap = seq - win.last_seq - 1;
          win.window_lost += gap;
          win.total_lost += gap;
          win.last_seq = seq;
        } else if (seq <= win.last_seq) {
          // 发布端重启导致序号回绕，重置基准避免误报超大丢包
          win.last_seq = seq;
          win.total_lost = 0;
          win.has_last_tp = false;
          reset_detected = true;
        } else {
          win.last_seq = seq;
        }
      }
    }

    if (reset_detected) {
      RCLCPP_INFO(
          this->get_logger(),
          "[RESET] %s sequence restarted at seq=%lu, baseline reset",
          stream_name,
          static_cast<unsigned long>(seq));
    }
  }

  void on_data_msg(const sensor_msgs::msg::CompressedImage::ConstSharedPtr msg) {
    // 在模拟耗时之前测量入回调时的端到端排队+传输延迟
    const auto recv_time = this->get_clock()->now();
    const auto steady_now = std::chrono::steady_clock::now();
    const std::string tid = robot_perf::short_thread_label(std::this_thread::get_id());

    record_sample(data_win_, *msg, recv_time, steady_now, tid, "/perf/data");

    // 关键：模拟计算/IO 耗时必须在锁外执行，绝不阻塞其他回调记录统计
    if (work_ms_ > 0) {
      std::this_thread::sleep_for(std::chrono::milliseconds(work_ms_));
    }
  }

  void on_fast_msg(const sensor_msgs::msg::CompressedImage::ConstSharedPtr msg) {
    const auto recv_time = this->get_clock()->now();
    const auto steady_now = std::chrono::steady_clock::now();
    const std::string tid = robot_perf::short_thread_label(std::this_thread::get_id());

    record_sample(fast_win_, *msg, recv_time, steady_now, tid, "/perf/fast_tick");
  }

  void on_stats_timer() {
    const auto now = std::chrono::steady_clock::now();
    const double elapsed = std::chrono::duration<double>(now - last_report_tp_).count();
    last_report_tp_ = now;

    uint64_t data_recv = 0;
    uint64_t data_lost = 0;
    uint64_t data_tot_lost = 0;
    size_t data_bytes = 0;
    std::vector<double> data_lats;
    std::set<std::string> data_tids;

    uint64_t fast_recv = 0;
    uint64_t fast_lost = 0;
    std::vector<double> fast_lats;
    std::vector<double> fast_gaps;
    std::set<std::string> fast_tids;

    {
      std::lock_guard<std::mutex> lock(stats_mu_);
      data_recv = data_win_.window_recv;
      data_lost = data_win_.window_lost;
      data_tot_lost = data_win_.total_lost;
      data_bytes = data_win_.last_bytes;
      data_lats.swap(data_win_.latencies_ms);
      data_tids.swap(data_win_.tids);
      data_win_.window_recv = 0;
      data_win_.window_lost = 0;
      data_win_.gaps_ms.clear();

      if (enable_fast_tick_) {
        fast_recv = fast_win_.window_recv;
        fast_lost = fast_win_.window_lost;
        fast_lats.swap(fast_win_.latencies_ms);
        fast_gaps.swap(fast_win_.gaps_ms);
        fast_tids.swap(fast_win_.tids);
        fast_win_.window_recv = 0;
        fast_win_.window_lost = 0;
      }
    }

    // 锁外完成排序与 P99 计算
    const Summary data_lat = summarize(data_lats);
    const double data_rate = elapsed > 0.0 ? static_cast<double>(data_recv) / elapsed : 0.0;

    if (!enable_fast_tick_) {
      RCLCPP_INFO(
          this->get_logger(),
          "[SubMetrics] mode=%s qos=%s/d%ld work=%ldms | data: recv=%lu (%.1f/s) bytes=%zu lost=%lu(tot=%lu) lat(ms) avg=%.2f p99=%.2f max=%.2f tid=[%s]",
          executor_mode_.c_str(),
          reliability_.c_str(),
          static_cast<long>(depth_),
          static_cast<long>(work_ms_),
          static_cast<unsigned long>(data_recv),
          data_rate,
          data_bytes,
          static_cast<unsigned long>(data_lost),
          static_cast<unsigned long>(data_tot_lost),
          data_lat.avg,
          data_lat.p99,
          data_lat.max,
          join_tids(data_tids).c_str());
    } else {
      const Summary fast_lat = summarize(fast_lats);
      const Summary fast_gap = summarize(fast_gaps);
      const double fast_rate = elapsed > 0.0 ? static_cast<double>(fast_recv) / elapsed : 0.0;
      RCLCPP_INFO(
          this->get_logger(),
          "[SubMetrics] mode=%s work=%ldms | data: recv=%lu(%.1f/s) lost=%lu lat_avg=%.2fms tid=[%s] | fast: recv=%lu(%.1f/s) lost=%lu gap(ms) avg=%.1f p99=%.1f max=%.1f lat_max=%.2fms tid=[%s]",
          executor_mode_.c_str(),
          static_cast<long>(work_ms_),
          static_cast<unsigned long>(data_recv),
          data_rate,
          static_cast<unsigned long>(data_lost),
          data_lat.avg,
          join_tids(data_tids).c_str(),
          static_cast<unsigned long>(fast_recv),
          fast_rate,
          static_cast<unsigned long>(fast_lost),
          fast_gap.avg,
          fast_gap.p99,
          fast_gap.max,
          fast_lat.max,
          join_tids(fast_tids).c_str());
    }
  }

  std::string reliability_{"reliable"};
  int64_t depth_{10};
  int64_t work_ms_{0};
  bool enable_fast_tick_{false};
  std::string executor_mode_{"single"};

  rclcpp::CallbackGroup::SharedPtr slow_group_;
  rclcpp::CallbackGroup::SharedPtr fast_group_;
  rclcpp::CallbackGroup::SharedPtr stats_group_;

  rclcpp::Subscription<sensor_msgs::msg::CompressedImage>::SharedPtr data_sub_;
  rclcpp::Subscription<sensor_msgs::msg::CompressedImage>::SharedPtr fast_sub_;
  rclcpp::TimerBase::SharedPtr stats_timer_;

  std::mutex stats_mu_;
  StreamWindow data_win_;
  StreamWindow fast_win_;
  std::chrono::steady_clock::time_point last_report_tp_;
};

int main(int argc, char** argv) {
  rclcpp::init(argc, argv);
  auto node = std::make_shared<PerfSubscriberNode>();

  if (node->executor_mode() == "single") {
    rclcpp::executors::SingleThreadedExecutor executor;
    executor.add_node(node);
    executor.spin();
  } else {
    // 4 线程工作池：配合 multi_default / multi_isolated 对比回调组隔离效果
    rclcpp::executors::MultiThreadedExecutor executor(rclcpp::ExecutorOptions(), 4);
    executor.add_node(node);
    executor.spin();
  }

  rclcpp::shutdown();
  return 0;
}
