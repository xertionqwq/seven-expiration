#include <nav_msgs/msg/odometry.hpp>
#include <rclcpp/rclcpp.hpp>
#include <sensor_msgs/msg/imu.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <memory>

namespace {

struct TopicWindowStats {
  std::uint64_t total_count = 0;
  std::uint64_t window_count = 0;
  double latency_sum_ms = 0.0;
  double latency_max_ms = 0.0;

  void record(double latency_ms) {
    ++total_count;
    ++window_count;
    latency_sum_ms += latency_ms;
    latency_max_ms = std::max(latency_max_ms, latency_ms);
  }

  void resetWindow() {
    window_count = 0;
    latency_sum_ms = 0.0;
    latency_max_ms = 0.0;
  }
};

}  // namespace

// 聚合订阅监控节点：
// - 单线程 rclcpp::spin() 串行派发两个订阅回调与统计定时器，无需手写互斥锁；
// - 通过消息头 stamp 与当前接收时间差观测跨进程通信延迟，改发布者频率无需重启本节点。
class SensorMonitorNode : public rclcpp::Node {
public:
  SensorMonitorNode() : rclcpp::Node("sensor_monitor_node"), last_report_time_(this->now()) {
    imu_sub_ = this->create_subscription<sensor_msgs::msg::Imu>(
      "/sim/imu", rclcpp::QoS(10),
      [this](const sensor_msgs::msg::Imu::ConstSharedPtr msg) { this->onImu(msg); });

    odom_sub_ = this->create_subscription<nav_msgs::msg::Odometry>(
      "/sim/odom", rclcpp::QoS(10),
      [this](const nav_msgs::msg::Odometry::ConstSharedPtr msg) { this->onOdom(msg); });

    report_timer_ = this->create_wall_timer(
      std::chrono::seconds(2),
      [this]() { this->onReportTimer(); });

    RCLCPP_INFO(
      this->get_logger(),
      "Started sensor_monitor_node: subscribing /sim/imu and /sim/odom (report every 2s)");
  }

private:
  void onImu(const sensor_msgs::msg::Imu::ConstSharedPtr & msg) {
    const double latency_ms = (this->now() - rclcpp::Time(msg->header.stamp)).seconds() * 1000.0;
    imu_stats_.record(std::max(0.0, latency_ms));
    last_imu_wz_ = msg->angular_velocity.z;
    last_imu_az_ = msg->linear_acceleration.z;
  }

  void onOdom(const nav_msgs::msg::Odometry::ConstSharedPtr & msg) {
    const double latency_ms = (this->now() - rclcpp::Time(msg->header.stamp)).seconds() * 1000.0;
    odom_stats_.record(std::max(0.0, latency_ms));
    last_odom_x_ = msg->pose.pose.position.x;
    last_odom_y_ = msg->pose.pose.position.y;
    last_odom_vx_ = msg->twist.twist.linear.x;
  }

  void onReportTimer() {
    const rclcpp::Time now = this->now();
    const double elapsed_s = std::max(1e-3, (now - last_report_time_).seconds());
    last_report_time_ = now;

    const double imu_hz = static_cast<double>(imu_stats_.window_count) / elapsed_s;
    const double imu_avg_lat =
      imu_stats_.window_count > 0
        ? (imu_stats_.latency_sum_ms / static_cast<double>(imu_stats_.window_count))
        : 0.0;

    const double odom_hz = static_cast<double>(odom_stats_.window_count) / elapsed_s;
    const double odom_avg_lat =
      odom_stats_.window_count > 0
        ? (odom_stats_.latency_sum_ms / static_cast<double>(odom_stats_.window_count))
        : 0.0;

    RCLCPP_INFO(
      this->get_logger(),
      "[Monitor] /sim/imu  | rate=%6.1f Hz | total=%6lu | avg_lat=%5.2f ms | max_lat=%5.2f ms | wz=%+5.2f rad/s, az=%.2f",
      imu_hz,
      static_cast<unsigned long>(imu_stats_.total_count),
      imu_avg_lat,
      imu_stats_.latency_max_ms,
      last_imu_wz_,
      last_imu_az_);

    RCLCPP_INFO(
      this->get_logger(),
      "[Monitor] /sim/odom | rate=%6.1f Hz | total=%6lu | avg_lat=%5.2f ms | max_lat=%5.2f ms | pos=(%+5.2f, %+5.2f) m, vx=%.2f",
      odom_hz,
      static_cast<unsigned long>(odom_stats_.total_count),
      odom_avg_lat,
      odom_stats_.latency_max_ms,
      last_odom_x_,
      last_odom_y_,
      last_odom_vx_);

    imu_stats_.resetWindow();
    odom_stats_.resetWindow();
  }

  rclcpp::Time last_report_time_;
  TopicWindowStats imu_stats_;
  TopicWindowStats odom_stats_;
  double last_imu_wz_ = 0.0;
  double last_imu_az_ = 0.0;
  double last_odom_x_ = 0.0;
  double last_odom_y_ = 0.0;
  double last_odom_vx_ = 0.0;

  rclcpp::Subscription<sensor_msgs::msg::Imu>::SharedPtr imu_sub_;
  rclcpp::Subscription<nav_msgs::msg::Odometry>::SharedPtr odom_sub_;
  rclcpp::TimerBase::SharedPtr report_timer_;
};

int main(int argc, char * argv[]) {
  rclcpp::init(argc, argv);
  rclcpp::spin(std::make_shared<SensorMonitorNode>());
  rclcpp::shutdown();
  return 0;
}
