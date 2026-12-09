# Design

## Context

见 `proposal.md`。运行环境为 WSL2 Ubuntu 26.04.1 LTS + ROS 2 Lyrical Luth（已实测默认中间件为 `rmw_fastrtps_cpp`，`rclcpp`、`sensor_msgs`、`nav_msgs`、`colcon` 均就绪）。

## Goals / Non-Goals

**Goals:**
- 用 1 个极简 C++ ROS 2 功能包 `robot_sensor_demo` 跑通 3 个独立可执行节点（2 发布 + 1 订阅），零冗余抽象。
- 全部使用标准消息类型（`sensor_msgs/msg/Imu`、`nav_msgs/msg/Odometry`），只填充有物理意义的核心字段。
- 支持标准 ROS 2 参数（`--ros-args -p publish_rate_hz:=...` 及 `ros2 param set` 运行时热调频），让实验 B 操作直观。

**Non-Goals:**
- 不使用自定义 `.msg`、不引入 launch 复杂编排或 Gazebo/RViz。
- Day 2 全部节点保持默认单线程 `rclcpp::spin()` 与默认 `QoS(10)`，把多线程 Executor / CallbackGroup / QoS 调优留给 Day 3。

## Decisions

### 1. 目录与构建目录分离（适配 WSL2 性能）
- **决策**：源码放在仓库 `day02-ros2-basics/src/robot_sensor_demo/`（便于 Git 管理与 Windows 侧阅读），`colcon` 构建时显式指定 `colcon --log-base ~/ros2_builds/day02/log build --build-base ~/ros2_builds/day02/build --install-base ~/ros2_builds/day02/install`。
- **原因**：在 `/mnt/c/...` 跨盘路径编译 C++ 和 ROS 2 产物 I/O 较慢，而 `/tmp` 在 WSL2 中可能因 `tmpfs`/重启被清空；放在 WSL 原生 ext4 的 `~/ros2_builds/day02` 兼具持久化、快编译和仓库零污染。

### 2. 三个独立节点与核心字段
- **`imu_publisher_node`**（默认 `50.0 Hz`，话题 `/sim/imu`，类型 `sensor_msgs::msg::Imu`）：
  - 填充 `header.stamp = this->now()`、`header.frame_id = "imu_link"`、`angular_velocity.z`（模拟周期偏航角速度）、`linear_acceleration.z = 9.81`（模拟重力加速度），其余协方差按标准约定保留默认。
  - 注册参数 `publish_rate_hz` 并挂载 `add_on_set_parameters_callback`，支持用 `ros2 param set` 运行时重建定时器实现**不重启热调频**。
- **`odom_publisher_node`**（默认 `10.0 Hz`，话题 `/sim/odom`，类型 `nav_msgs::msg::Odometry`）：
  - 填充 `header.stamp = this->now()`、`header.frame_id = "odom"`、`child_frame_id = "base_link"`，模拟匀速圆周运动的 `pose.pose.position.{x,y}` 与 `twist.twist.linear.x` / `angular.z`，同样支持 `publish_rate_hz` 参数。
- **`sensor_monitor_node`**（订阅 `/sim/imu` 与 `/sim/odom`，默认 `rclcpp::QoS(10)`）：
  - 在各自订阅回调中仅做轻量计数、保存最新样本、用 `(this->now() - msg->header.stamp).seconds() * 1000.0` 统计窗口内平均/最大传输延迟。
  - 每 2 秒通过一个 `create_wall_timer` 汇总输出两个话题的实测 Hz、总条数、最新物理值与延迟，避免高频回调刷屏。

### 3. 节点时间基准一致性
- **决策**：所有节点运行在同一台 WSL2 Linux 主机内，统一使用 `this->now()`（`RCL_ROS_TIME`，未启用仿真时钟时即系统挂钟）打 `header.stamp`，因此端到端延迟在同一主机下可直接相减观测（毫秒级）。

## Risks / Trade-offs

- [WSL2 `networkingMode=mirrored` + 多虚拟网卡下 Fast DDS 默认 UDPv4/SHM 跨进程数据不通] → 实测已确认启用官方内置传输 `export FASTDDS_BUILTIN_TRANSPORTS=LARGE_DATA`（SPDP 仍走 UDP 组播发现，SEDP 与用户数据改走 TCPv4/SHM）可零改动、零 `sudo` 稳定打通多节点通信与 CLI 观测。
- [ROS 2 Lyrical API 细微变化（如 `ament_target_dependencies` 废弃）] → 使用现代 CMake `target_link_libraries(... PRIVATE rclcpp::rclcpp ${sensor_msgs_TARGETS})` 编译，GCC 15 `-Wall -Wextra -Wpedantic` 零警告通过。
- [同一主机下 `ros2 topic hz` 自身有一定采样启动窗口] → 实验中同时用 `sensor_monitor_node` 自己的 2 秒窗口统计和 `ros2 topic hz` 互相印证，避免单一观测误判。
