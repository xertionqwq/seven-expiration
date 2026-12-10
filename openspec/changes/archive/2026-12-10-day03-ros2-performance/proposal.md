# Proposal

## Why

Day 2 已打通 ROS 2 多节点基础通信，但在缺乏真实硬件条件下，仍需验证纯软件系统层是否能切入机器人低延迟、队列积压与回调饥饿等核心工程问题，为最终方向决策提供实测依据。

## What Changes

- 在独立目录 `day03-ros2-performance/` 下新建 C++ ROS 2 性能实验包 `robot_perf_demo`。
- 实现参数化压测发布节点 `perf_publisher_node`（支持频率、负载字节数、QoS 策略与快流双 Topic）。
- 实现参数化订阅观测节点 `perf_subscriber_node`（支持 QoS 策略、慢回调耗时模拟、3 档 Executor/CallbackGroup 调度模式及每秒吞吐/丢包/Avg-P99-Max 延迟统计）。
- 产出可重复的实验 A（高频大包）、实验 B（慢消费 QoS 深度与兼容）、实验 C（Executor 回调隔离）脚本与步骤说明。

### 非目标（Out of Scope）

- 不修改或扩展 `day02-ros2-basics/`、`Netlib` 与 `Tiny_KV`。
- 不手写 DDS、不深入 Fast DDS 源码、不安装 Gazebo/真实硬件驱动或调优实时内核 `PREEMPT_RT`。
- 不实现跨进程共享内存零拷贝压测或自定义 `.msg` IDL（复用标准 `sensor_msgs/msg/CompressedImage`）。

## Capabilities

### New Capabilities
- `ros2-comm-perf-lab`: 基于 ROS 2 C++ 的可配置高频通信压测、QoS 队列积压验证与 Executor/CallbackGroup 回调隔离观测能力。

### Modified Capabilities
- （无）

## Impact

- 新增 `day03-ros2-performance/` 目录（代码与 README）；WSL2 编译产物存放于 `~/ros2_builds/day03/`，不污染工作区。
- 复用已有 ROS 2 Lyrical (`rclcpp`, `sensor_msgs`) 与 `FASTDDS_BUILTIN_TRANSPORTS=LARGE_DATA`，无需新增系统包或 `sudo` 操作。
