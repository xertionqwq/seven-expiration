# Tasks

## 1. ROS 2 功能包骨架与编译验证

- [x] 1.1 创建 `day02-ros2-basics/src/robot_sensor_demo/` 的 `package.xml` 与 `CMakeLists.txt`（声明 `ament_cmake`、`rclcpp`、`sensor_msgs`、`nav_msgs` 依赖），并编写最小 `imu_publisher_node.cpp`，验证 `colcon build`（输出到 `~/ros2_builds/day02`）零警告编译通过
- [x] 1.2 实现 `odom_publisher_node.cpp`（支持 `publish_rate_hz` 启动与热调参）和 `sensor_monitor_node.cpp`（订阅 `/sim/imu` 与 `/sim/odom`，每 2 秒打印实测速率、延迟与最新数值），验证 3 个节点编译通过并可独立运行

## 2. 多节点通信与调频实验

- [x] 2.1 执行实验 A（同时启动 3 个节点，使用 `ros2 node list`、`ros2 topic list`、`ros2 topic info -v /sim/imu`、`ros2 topic echo /sim/odom --once`、`ros2 topic hz /sim/imu` 观测拓扑、QoS 与载荷）并记录实测输出
- [x] 2.2 执行实验 B（保持监控节点不重启，通过 `ros2 param set` 或重启发布参数将 IMU 频率在 `10 Hz` / `50 Hz` / `200 Hz` 间切换，对比监控节点与 `ros2 topic hz` 的实测接收速率和延迟变化）并记录数据

## 3. 当日复盘、广度卡片与归档提交

- [x] 3.1 撰写 `notes/daily/day02.md`（概念、架构数据流、实测结果、问题排查、与已有知识关联、无硬件体验的真实体感），补充 `notes/technology-map.md` Day 2 机器人广度拓展章节
- [x] 3.2 更新 `PROGRESS.md`，归档 OpenSpec 变更 `day02-ros2-multi-node` 并提交推送至 GitHub

## Workflow follow-up

- Day 2 验收通过后，归档 `day02-ros2-multi-node` 并为 Day 3（QoS 与 Executor 性能实验）复用同套环境基础。
