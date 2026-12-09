#include <rcl_interfaces/msg/set_parameters_result.hpp>
#include <rclcpp/rclcpp.hpp>
#include <sensor_msgs/msg/imu.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace {

constexpr double kMinRateHz = 0.5;
constexpr double kMaxRateHz = 1000.0;

std::chrono::nanoseconds periodFromHz(double rate_hz) {
  const auto period_ns = static_cast<std::int64_t>(1e9 / rate_hz);
  return std::chrono::nanoseconds(period_ns > 0 ? period_ns : 1);
}

}  // namespace

class ImuPublisherNode : public rclcpp::Node {
public:
  ImuPublisherNode() : rclcpp::Node("imu_publisher_node") {
    publish_rate_hz_ = this->declare_parameter<double>("publish_rate_hz", 50.0);
    if (publish_rate_hz_ < kMinRateHz || publish_rate_hz_ > kMaxRateHz) {
      RCLCPP_WARN(
        this->get_logger(),
        "Invalid initial publish_rate_hz=%.2f, clamping to [%.1f, %.1f]",
        publish_rate_hz_, kMinRateHz, kMaxRateHz);
      publish_rate_hz_ = std::clamp(publish_rate_hz_, kMinRateHz, kMaxRateHz);
    }

    // 默认 QoS(10)：Reliable + KeepLast(10) + Volatile（Day 3 会专门做 QoS 对照实验）
    publisher_ = this->create_publisher<sensor_msgs::msg::Imu>("/sim/imu", rclcpp::QoS(10));

    resetTimer(publish_rate_hz_);

    // 注册参数变更回调：支持运行时通过 `ros2 param set` 热调整发布频率，无需重启节点
    param_cb_handle_ = this->add_on_set_parameters_callback(
      [this](const std::vector<rclcpp::Parameter> & params) {
        rcl_interfaces::msg::SetParametersResult result;
        result.successful = true;

        for (const auto & param : params) {
          if (param.get_name() == "publish_rate_hz") {
            if (param.get_type() != rclcpp::ParameterType::PARAMETER_DOUBLE &&
                param.get_type() != rclcpp::ParameterType::PARAMETER_INTEGER) {
              result.successful = false;
              result.reason = "publish_rate_hz must be numeric";
              return result;
            }
            const double new_rate =
              (param.get_type() == rclcpp::ParameterType::PARAMETER_INTEGER)
                ? static_cast<double>(param.as_int())
                : param.as_double();
            if (new_rate < kMinRateHz || new_rate > kMaxRateHz) {
              result.successful = false;
              result.reason = "publish_rate_hz must be in [0.5, 1000.0]";
              return result;
            }
            publish_rate_hz_ = new_rate;
            resetTimer(publish_rate_hz_);
            RCLCPP_INFO(
              this->get_logger(), "Updated IMU publish_rate_hz -> %.1f Hz", publish_rate_hz_);
          }
        }
        return result;
      });

    RCLCPP_INFO(
      this->get_logger(),
      "Started imu_publisher_node: topic=/sim/imu, rate=%.1f Hz",
      publish_rate_hz_);
  }

private:
  void resetTimer(double rate_hz) {
    if (timer_) {
      timer_->cancel();
    }
    timer_ = this->create_wall_timer(
      periodFromHz(rate_hz),
      [this]() { this->publishSample(); });
  }

  void publishSample() {
    sensor_msgs::msg::Imu msg;
    msg.header.stamp = this->now();
    msg.header.frame_id = "imu_link";

    // 按 sensor_msgs/msg/Imu 规范：未提供姿态四元数估计时将协方差首元素置为 -1
    msg.orientation_covariance[0] = -1.0;

    const double phase = static_cast<double>(seq_) * 0.05;
    msg.angular_velocity.x = 0.01 * std::sin(phase);
    msg.angular_velocity.y = 0.01 * std::cos(phase);
    msg.angular_velocity.z = 0.25 * std::sin(phase);

    msg.linear_acceleration.x = 0.15 * std::cos(phase);
    msg.linear_acceleration.y = 0.05 * std::sin(phase);
    msg.linear_acceleration.z = 9.81;

    publisher_->publish(msg);
    ++seq_;
  }

  double publish_rate_hz_ = 50.0;
  std::uint64_t seq_ = 0;
  rclcpp::Publisher<sensor_msgs::msg::Imu>::SharedPtr publisher_;
  rclcpp::TimerBase::SharedPtr timer_;
  rclcpp::node_interfaces::OnSetParametersCallbackHandle::SharedPtr param_cb_handle_;
};

int main(int argc, char * argv[]) {
  rclcpp::init(argc, argv);
  auto node = std::make_shared<ImuPublisherNode>();
  // 单线程事件循环：类似 Netlib 的 EventLoop::loop()，持续派发定时器与参数服务回调
  rclcpp::spin(node);
  rclcpp::shutdown();
  return 0;
}
