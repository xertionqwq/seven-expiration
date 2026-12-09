# Proposal

## Why

Day 2 需要在 150 分钟实践预算内验证无真实机器人硬件条件下的 ROS 2 系统软件开发体验，掌握多节点发布/订阅、标准传感器消息、`ament_cmake`/`colcon` 构建及 ROS 2 CLI 观测方法。

## What Changes

- 在 `day02-ros2-basics/` 下新增 C++ ROS 2 功能包 `robot_sensor_demo`（面向 WSL2 Ubuntu 26.04 + ROS 2 Lyrical + `rmw_fastrtps_cpp`）。
- 实现 2 个模拟传感器发布节点（`imu_publisher_node` 发布 `sensor_msgs/msg/Imu` 至 `/sim/imu`；`odom_publisher_node` 发布 `nav_msgs/msg/Odometry` 至 `/sim/odom`），均支持通过 ROS 2 参数动态/启动配置发布频率。
- 实现 1 个聚合订阅监控节点（`sensor_monitor_node`），订阅上述两个 Topic 并周期打印接收计数、实测频率与消息头时间戳延迟。
- 提供简洁的 WSL 构建/运行命令，配合 ROS 2 CLI 完成拓扑观测与调频实验。

## Capabilities

### New Capabilities

- `ros2-virtual-sensor-comm`: 基于 ROS 2 C++ (`rclcpp`) 的虚拟多传感器多节点发布/订阅通信、参数调频与 CLI 观测能力。

### Modified Capabilities

## Non-Goals (Out of Scope)

- 不安装或启动 Gazebo、RViz 等仿真/可视化工具，不涉及 URDF、TF2、SLAM、Nav2 或真实硬件驱动。
- 不提前实现 Day 3 的 `MultiThreadedExecutor`、Callback Group 阻塞实验或 QoS 可靠性压测。
- 不实现自定义 `.msg`/`.srv`/`.action` 接口，不改动旧项目 `Netlib`/`Tiny_KV`。

## Impact

- 新增 `day02-ros2-basics/src/robot_sensor_demo/` 源码与 `notes/daily/day02.md` 实验记录。
- 构建产物默认放于 WSL 原生持久化目录 `~/ros2_builds/day02/` 以避免 `/mnt/c` 跨盘编译缓慢且保持仓库干净。
