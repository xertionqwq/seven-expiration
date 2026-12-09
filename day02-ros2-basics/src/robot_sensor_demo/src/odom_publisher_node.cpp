#include <nav_msgs/msg/odometry.hpp>
#include <rcl_interfaces/msg/set_parameters_result.hpp>
#include <rclcpp/rclcpp.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace {

constexpr double kMinRateHz = 0.5;
constexpr double kMaxRateHz = 500.0;
constexpr double kCircleRadiusM = 2.0;
constexpr double kAngularVelRadS = 0.5;

std::chrono::nanoseconds periodFromHz(double rate_hz) {
  const auto period_ns = static_cast<std::int64_t>(1e9 / rate_hz);
  return std::chrono::nanoseconds(period_ns > 0 ? period_ns : 1);
}

}  // namespace

class OdomPublisherNode : public rclcpp::Node {
public:
  OdomPublisherNode() : rclcpp::Node("odom_publisher_node"), start_time_(this->now()) {
    publish_rate_hz_ = this->declare_parameter<double>("publish_rate_hz", 10.0);
    if (publish_rate_hz_ < kMinRateHz || publish_rate_hz_ > kMaxRateHz) {
      RCLCPP_WARN(
        this->get_logger(),
        "Invalid initial publish_rate_hz=%.2f, clamping to [%.1f, %.1f]",
        publish_rate_hz_, kMinRateHz, kMaxRateHz);
      publish_rate_hz_ = std::clamp(publish_rate_hz_, kMinRateHz, kMaxRateHz);
    }

    publisher_ = this->create_publisher<nav_msgs::msg::Odometry>("/sim/odom", rclcpp::QoS(10));
    resetTimer(publish_rate_hz_);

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
              result.reason = "publish_rate_hz must be in [0.5, 500.0]";
              return result;
            }
            publish_rate_hz_ = new_rate;
            resetTimer(publish_rate_hz_);
            RCLCPP_INFO(
              this->get_logger(), "Updated Odom publish_rate_hz -> %.1f Hz", publish_rate_hz_);
          }
        }
        return result;
      });

    RCLCPP_INFO(
      this->get_logger(),
      "Started odom_publisher_node: topic=/sim/odom, rate=%.1f Hz",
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
    const rclcpp::Time now = this->now();
    const double t = (now - start_time_).seconds();
    const double theta = kAngularVelRadS * t;
    const double yaw = theta + 1.57079632679;  // 切线朝向

    nav_msgs::msg::Odometry msg;
    msg.header.stamp = now;
    msg.header.frame_id = "odom";
    msg.child_frame_id = "base_link";

    // 模拟机器人在半径 2m 圆弧上匀速运动
    msg.pose.pose.position.x = kCircleRadiusM * std::cos(theta);
    msg.pose.pose.position.y = kCircleRadiusM * std::sin(theta);
    msg.pose.pose.position.z = 0.0;
    msg.pose.pose.orientation.z = std::sin(yaw * 0.5);
    msg.pose.pose.orientation.w = std::cos(yaw * 0.5);

    msg.twist.twist.linear.x = kCircleRadiusM * kAngularVelRadS;
    msg.twist.twist.angular.z = kAngularVelRadS;

    publisher_->publish(msg);
  }

  rclcpp::Time start_time_;
  double publish_rate_hz_ = 10.0;
  rclcpp::Publisher<nav_msgs::msg::Odometry>::SharedPtr publisher_;
  rclcpp::TimerBase::SharedPtr timer_;
  rclcpp::node_interfaces::OnSetParametersCallbackHandle::SharedPtr param_cb_handle_;
};

int main(int argc, char * argv[]) {
  rclcpp::init(argc, argv);
  rclcpp::spin(std::make_shared<OdomPublisherNode>());
  rclcpp::shutdown();
  return 0;
}
