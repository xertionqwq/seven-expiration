# Day 2：ROS 2 虚拟多传感器多节点通信 Demo

- **功能包**：`robot_sensor_demo`（位于 `src/robot_sensor_demo/`）
- **节点组成**：
  - `imu_publisher_node`：向 `/sim/imu` 发布 `sensor_msgs/msg/Imu`（默认 `50.0 Hz`，支持 `publish_rate_hz` 参数热调频）
  - `odom_publisher_node`：向 `/sim/odom` 发布 `nav_msgs/msg/Odometry`（默认 `10.0 Hz`，支持 `publish_rate_hz` 参数热调频）
  - `sensor_monitor_node`：同时订阅 `/sim/imu` 与 `/sim/odom`，每 2 秒打印实测速率、延迟与最新数值

## WSL2 构建命令（输出至 WSL 原生目录 `~/ros2_builds/day02`）

```bash
source /opt/ros/lyrical/setup.bash
colcon --log-base ~/ros2_builds/day02/log build \
  --base-paths /mnt/c/Users/xertion/Desktop/expiration/day02-ros2-basics/src \
  --build-base ~/ros2_builds/day02/build \
  --install-base ~/ros2_builds/day02/install \
  --cmake-args -DCMAKE_BUILD_TYPE=Release
```

## 运行与观测前的环境加载（每个 WSL 终端先执行）

> 本机 WSL2 启用了 `networkingMode=mirrored` 且存在多块虚拟网卡，需导出 `FASTDDS_BUILTIN_TRANSPORTS=LARGE_DATA`（SPDP 仍走 UDP 组播发现，SEDP 与用户数据改走 TCPv4/SHM）以稳定跨进程通信。

```bash
source /opt/ros/lyrical/setup.bash
source ~/ros2_builds/day02/install/setup.bash
export FASTDDS_BUILTIN_TRANSPORTS=LARGE_DATA
```
*(若此前曾未设置该环境变量跑过 `ros2` 命令，先执行一次 `ros2 daemon stop && ros2 daemon start` 让 CLI 守护进程继承新传输配置。)*

## 启动节点（建议开 3–4 个 WSL 标签页）

```bash
# 终端 1：IMU 模拟发布者（默认 50Hz）
ros2 run robot_sensor_demo imu_publisher_node

# 终端 2：里程计模拟发布者（默认 10Hz）
ros2 run robot_sensor_demo odom_publisher_node

# 终端 3：聚合监控订阅者
ros2 run robot_sensor_demo sensor_monitor_node

# 终端 4：CLI 拓扑观测与热调频实验
ros2 node list
ros2 topic list
ros2 topic info -v /sim/imu
ros2 topic echo --once /sim/odom
ros2 topic hz /sim/imu
ros2 param set /imu_publisher_node publish_rate_hz 10.0
ros2 param set /imu_publisher_node publish_rate_hz 200.0
```
