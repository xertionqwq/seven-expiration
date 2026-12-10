#include <algorithm>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>

#include <rclcpp/rclcpp.hpp>
#include <sensor_msgs/msg/compressed_image.hpp>

#include "perf_common.hpp"

using namespace std::chrono_literals;

class PerfPublisherNode : public rclcpp::Node {
 public:
  PerfPublisherNode() : Node("perf_publisher_node") {
    rate_hz_ = std::max(0.1, this->declare_parameter<double>("rate_hz", 100.0));
    payload_bytes_ = std::max<int64_t>(8, this->declare_parameter<int64_t>("payload_bytes", 1024));
    const std::string reliability_param =
        this->declare_parameter<std::string>("reliability", "reliable");
    depth_ = std::max<int64_t>(1, this->declare_parameter<int64_t>("depth", 10));
    enable_fast_tick_ = this->declare_parameter<bool>("enable_fast_tick", false);
    fast_rate_hz_ = std::max(1.0, this->declare_parameter<double>("fast_rate_hz", 50.0));

    const rclcpp::QoS data_qos =
        robot_perf::make_qos(reliability_param, depth_, this->get_logger(), &reliability_);

    data_pub_ = this->create_publisher<sensor_msgs::msg::CompressedImage>("/perf/data", data_qos);

    // 启动时预分配消息缓冲，热路径仅改时间戳与前 8 字节 seq，避免每次发布反复堆分配
    data_msg_.header.frame_id = "perf_data";
    data_msg_.format = "raw_perf";
    data_msg_.data.assign(static_cast<size_t>(payload_bytes_), 0x5A);

    const auto data_period = std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::duration<double>(1.0 / rate_hz_));
    data_timer_ = this->create_wall_timer(
        data_period,
        std::bind(&PerfPublisherNode::on_data_timer, this));

    if (enable_fast_tick_) {
      rclcpp::QoS fast_qos{rclcpp::KeepLast(10)};
      fast_qos.reliable().durability_volatile();
      fast_pub_ =
          this->create_publisher<sensor_msgs::msg::CompressedImage>("/perf/fast_tick", fast_qos);

      fast_msg_.header.frame_id = "perf_fast_tick";
      fast_msg_.format = "raw_fast_tick";
      fast_msg_.data.assign(64, 0x3C);

      const auto fast_period = std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::duration<double>(1.0 / fast_rate_hz_));
      fast_timer_ = this->create_wall_timer(
          fast_period,
          std::bind(&PerfPublisherNode::on_fast_timer, this));
    }

    last_report_tp_ = std::chrono::steady_clock::now();
    report_timer_ = this->create_wall_timer(
        5s,
        std::bind(&PerfPublisherNode::on_report_timer, this));

    RCLCPP_INFO(
        this->get_logger(),
        "[PubConfig] rate=%.1fHz payload=%ldB qos=%s/d%ld fast_tick=%s(%.1fHz)",
        rate_hz_,
        static_cast<long>(payload_bytes_),
        reliability_.c_str(),
        static_cast<long>(depth_),
        enable_fast_tick_ ? "on" : "off",
        fast_rate_hz_);
  }

 private:
  void on_data_timer() {
    ++data_seq_;
    data_msg_.header.stamp = this->get_clock()->now();
    robot_perf::encode_seq(data_msg_.data, data_seq_);
    data_pub_->publish(data_msg_);
  }

  void on_fast_timer() {
    ++fast_seq_;
    fast_msg_.header.stamp = this->get_clock()->now();
    robot_perf::encode_seq(fast_msg_.data, fast_seq_);
    fast_pub_->publish(fast_msg_);
  }

  void on_report_timer() {
    const auto now = std::chrono::steady_clock::now();
    const double elapsed = std::chrono::duration<double>(now - last_report_tp_).count();
    last_report_tp_ = now;

    const uint64_t delta_data = data_seq_ - last_reported_data_seq_;
    const uint64_t delta_fast = fast_seq_ - last_reported_fast_seq_;
    last_reported_data_seq_ = data_seq_;
    last_reported_fast_seq_ = fast_seq_;

    const double actual_data_hz = elapsed > 0.0 ? static_cast<double>(delta_data) / elapsed : 0.0;
    const double actual_fast_hz = elapsed > 0.0 ? static_cast<double>(delta_fast) / elapsed : 0.0;

    if (enable_fast_tick_) {
      RCLCPP_INFO(
          this->get_logger(),
          "[PubStats] data_sent=%lu (actual=%.1fHz) | fast_sent=%lu (actual=%.1fHz)",
          static_cast<unsigned long>(data_seq_),
          actual_data_hz,
          static_cast<unsigned long>(fast_seq_),
          actual_fast_hz);
    } else {
      RCLCPP_INFO(
          this->get_logger(),
          "[PubStats] data_sent=%lu (actual=%.1fHz, payload=%ldB)",
          static_cast<unsigned long>(data_seq_),
          actual_data_hz,
          static_cast<long>(payload_bytes_));
    }
  }

  double rate_hz_{100.0};
  int64_t payload_bytes_{1024};
  std::string reliability_{"reliable"};
  int64_t depth_{10};
  bool enable_fast_tick_{false};
  double fast_rate_hz_{50.0};

  uint64_t data_seq_{0};
  uint64_t fast_seq_{0};
  uint64_t last_reported_data_seq_{0};
  uint64_t last_reported_fast_seq_{0};
  std::chrono::steady_clock::time_point last_report_tp_;

  sensor_msgs::msg::CompressedImage data_msg_;
  sensor_msgs::msg::CompressedImage fast_msg_;

  rclcpp::Publisher<sensor_msgs::msg::CompressedImage>::SharedPtr data_pub_;
  rclcpp::Publisher<sensor_msgs::msg::CompressedImage>::SharedPtr fast_pub_;
  rclcpp::TimerBase::SharedPtr data_timer_;
  rclcpp::TimerBase::SharedPtr fast_timer_;
  rclcpp::TimerBase::SharedPtr report_timer_;
};

int main(int argc, char** argv) {
  rclcpp::init(argc, argv);
  auto node = std::make_shared<PerfPublisherNode>();
  rclcpp::spin(node);
  rclcpp::shutdown();
  return 0;
}
