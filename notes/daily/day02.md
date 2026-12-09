# Day 2 学习与实验记录：机器人系统软件基础（ROS 2）

- **日期**：2026-12-09
- **探索方向**：机器人系统软件、ROS 2 与通信中间件
- **投入环境**：WSL2 Ubuntu 26.04.1 LTS (`resolute`, kernel `6.18.40`) + ROS 2 Lyrical Luth (`rclcpp 32.0.4`, `rmw_fastrtps_cpp 9.4.11`, Fast DDS `3.6.3`) + GCC 15.2.0 + `colcon`

---

## 1. 新认识的技术概念（含精简记忆钩子）

- **机器人软件分层**：硬件驱动层 → 通信中间件层（ROS 2 / DDS） → 感知/定位/规划/控制应用层。
- **`Node`（节点）**：机器人里独立运行的逻辑功能进程，彼此隔离，单节点挂掉不会直接连坐全机。
- **`Topic` 与 `Publisher / Subscriber`**：带名字的广播频道，发收双方只认话题名与强类型契约，无需硬编码 IP 和端口。
- **`Message`**：由 `.msg` 自动生成强类型 C++ 结构体（今天实践 `sensor_msgs/msg/Imu` 与 `nav_msgs/msg/Odometry`）。
- **`Service` vs `Action`**（认知级）：`Topic` 管持续数据流；`Service` 管短平快 RPC 问答；`Action` 管带进度反馈且可取消的长耗时任务。
- **`DDS` 与 `RMW`**：`DDS` 负责去中心化发现、序列化与传输；`RMW` 是中间件抽象转接头，可不改业务代码切换 `Fast DDS` / `Cyclone DDS` / `Zenoh`。
- **`QoS`**：通信双方约定的可靠度（`RELIABLE` / `BEST_EFFORT`）与历史队列深度（`KEEP_LAST(N)`），今天通过 CLI 观测默认值，Day 3 做深度对照实验。
- **Package / `ament_cmake` / `colcon`**：带 `package.xml` 清单的 CMake 功能包，由 `colcon` 按依赖拓扑调度编译。

---

## 2. Demo 目标、结构与核心数据流

- **源码目录**：`day02-ros2-basics/src/robot_sensor_demo/`（构建目录分离至 WSL 原生持久化目录 `~/ros2_builds/day02`）
- **节点组成**：
  - `imu_publisher_node.cpp`：发布 `sensor_msgs/msg/Imu` 至 `/sim/imu`（默认 `50 Hz`，支持 `publish_rate_hz` 参数热调频）。
  - `odom_publisher_node.cpp`：发布 `nav_msgs/msg/Odometry` 至 `/sim/odom`（默认 `10 Hz`，模拟半径 2 m 圆周运动）。
  - `sensor_monitor_node.cpp`：单线程 `rclcpp::spin()` 同时订阅 `/sim/imu` 与 `/sim/odom`，每 2 秒汇总输出实测 Hz、累计消息数、平均/最大端到端延迟及最新物理值。
- **核心数据流**：
  ```text
  imu_publisher_node (50Hz, 可热调频) ──/sim/imu (Imu)──────┐
                                                            ├──► Fast DDS (LARGE_DATA) ──► sensor_monitor_node (2s 统计)
  odom_publisher_node (10Hz) ─────────/sim/odom (Odometry)──┘
                                                            ▲
                                   ros2 CLI (node/topic/param/hz/echo)
  ```

---

## 3. 已完成功能

- [x] 按 ROS 2 Lyrical 现代 CMake 规范（`target_link_libraries` 替代废弃的 `ament_target_dependencies`）完成 `robot_sensor_demo` 零警告编译。
- [x] 实现 2 个标准传感器模拟发布节点（均支持 `ros2 param set` 不重启热调频）+ 1 个聚合监控订阅节点。
- [x] 跑通完整 ROS 2 CLI 观测（`node list`、`topic list`、`topic info -v`、`topic echo --once`、`topic hz`、`param set`）。
- [x] 验证单发布节点停机与重启时的去中心化故障隔离与自动重连恢复。

---

## 4. 实验环境、变量与实际结果

- **实测条件**：WSL2 4 个终端标签页，统一加载 `/opt/ros/lyrical/setup.bash`、`~/ros2_builds/day02/install/setup.bash` 与 `FASTDDS_BUILTIN_TRANSPORTS=LARGE_DATA`。

### 实验 A：多节点通信与 CLI 拓扑观测
- `ros2 node list` 准确发现 `/imu_publisher_node`、`/odom_publisher_node`、`/sensor_monitor_node`。
- `ros2 topic info -v /sim/imu` 显示 `Publisher count: 1`、`Subscription count: 1`，两端默认 QoS 均为 `RELIABLE / KEEP_LAST(10) / VOLATILE`。
- `ros2 topic echo --once /sim/odom` 输出完整标准 `Odometry` 载荷（`frame_id: odom`、`child_frame_id: base_link`、`linear.x = 1.0`、`angular.z = 0.5`）。

### 实验 B：热调频对比与断连恢复观测

| 目标 IMU 频率 | `sensor_monitor_node` 实测 | `ros2 topic hz` 实测 | 稳态平均延迟 (`avg_lat`) | 偶发最大延迟 (`max_lat`) | `/sim/odom` 同步状态 |
|---|---:|---:|---:|---:|---|
| `10 Hz` | `10.0 Hz` | `9.998–10.000 Hz` (`std 0.18 ms`) | `0.30–0.36 ms` | `0.44–0.59 ms` | 稳定 `10.0 Hz` |
| `50 Hz` | `50.0 Hz` | `49.996–49.999 Hz` (`std 0.16 ms`) | `0.26–0.31 ms` | 常规 `0.4–0.8 ms`（偶见 `3.15 / 31.25 / 74.41 ms`） | 稳定 `10.0 Hz` |
| `200 Hz` | `200.0 Hz`（偶落 `197.5–198.0 Hz`） | `200.021–200.074 Hz` (`std 0.20 ms`) | `0.17–0.22 ms` | 常规 `0.4–2.9 ms`（偶见 `27.73 / 29.97 ms`） | 稳定 `10.0 Hz` |

- **故障隔离与自动重连实测**：
  - 手动 `Ctrl+C` 停止 `imu_publisher_node` 后，监控节点不崩不报错，`/sim/imu` 平滑归零至 `0.0 Hz`，同时 `/sim/odom` 保持 `10.0 Hz` 完全不受影响。
  - 重新启动 `imu_publisher_node` 后，约 2 秒内 DDS 自动重新发现并恢复稳态 `50.0 Hz`（首恢复窗口出现 `max_lat = 190.64 ms`，为建连前 `KEEP_LAST(10)` 缓冲首帧冲刷所致，下一窗口即回落至 `0.48 ms`）。
- **现象分析**：
  - `200 Hz` 稳态 `avg_lat`（`0.18 ms`）低于 `10 Hz`（`0.34 ms`），源于高频下进程唤醒与 CPU 缓存更温热；
  - 非实时 Linux + WSL2 下出现 `27–74 ms` 尾延迟毛刺，直观印证了真实硬实时控制环为何不能只靠普通非实时内核。

---

## 5. 遇到的问题与解决方法

1. **WSL2 镜像网络下 Fast DDS 默认跨进程数据不通（高价值排障）**：
   - **现象**：同进程内收发正常、原始 Python UDP 单播与组播（`ros2 multicast`、`239.255.0.1:7400`）均通，但本机 `.wslconfig` 启用 `networkingMode=mirrored` 且存在 `eth0`、`br-*`、`10.255.255.254` 多网卡时，Fast DDS 默认 UDP/SHM 跨进程收不到用户数据。
   - **解决**：导出官方内置传输 **`export FASTDDS_BUILTIN_TRANSPORTS=LARGE_DATA`**（SPDP 仍走 UDP 组播发现，SEDP 与用户数据改走 TCPv4/SHM），并重启 `ros2 daemon` 继承环境变量，零 `sudo` 彻底打通。
2. **WSL `/tmp` 重启丢失构建产物 + 根目录残留 `log/`**：
   - 将 `colcon` 的 `--log-base`、`--build-base`、`--install-base` 统一迁至 WSL 原生持久化目录 `~/ros2_builds/day02`，并清理了早先误生成的根目录 `log/`。
3. **ROS 2 Lyrical API 差异**：
   - `ament_target_dependencies()` 在 Lyrical 已废弃，改用现代 CMake `target_link_libraries(... PRIVATE rclcpp::rclcpp ${sensor_msgs_TARGETS})`；`ros2 topic echo` 需把 `--once` 放在 topic 名前。

---

## 6. 与已有知识体系的关联

- `rclcpp::spin()` 与 `Netlib` 的 `EventLoop::loop()` 高度同构：都是**注册回调 → 循环阻塞等待事件 → 事件通知到来 → 串行执行回调 → 重复**，上手几乎无思维切换成本。
- DDS 的去中心化发现、`.msg` 强类型序列化与 QoS 策略，相当于把原本手写的 Socket 地址配置、文本/RESP 协议解析和缓冲策略上升为标准中间件基础设施。

---

## 7. 尚未理解的问题

- Day 2 聚焦单线程 `spin()` 与默认 QoS，尚未验证高频拥塞下 QoS 策略（`Reliable` vs `Best Effort`、`Depth`）与 `SingleThreadedExecutor` / `MultiThreadedExecutor` / `CallbackGroup` 的调度隔离行为（留待 Day 3 实测）。

---

## 8. 真实兴趣与学习难度感受（如实记录）

- **对比 Qt 的心智负担**：相比 Day 1 Qt 庞大的 UI 类库与定制 API，ROS 2 的业务代码聚焦在节点通信逻辑上，结构干净易懂，心智负担小得多；且 `spin()` 与事件循环高度相似，产生明显亲切感。
- **关注的核心顾虑（非常务实）**：
  1. 关心机器人系统软件是否像后端一样重视低延迟与稳定性（结论：头部中间件/Runtime 岗极度卷单机 P99 确定性延迟、大载荷零拷贝与 7×24 稳定性，但中小厂应用集成岗偏调参/现场，需靠真实 JD 调研分辨）。
  2. 对“无硬件”的主要担忧在**求职简历与面试竞争力**（怕缺少真实硬件验证与工程化说服力，不确定纯软件/仿真能否弥补差距）。将在 Day 3 的系统调度/性能实验与后续 JD 调研中继续验证这一判断。

---

## 9. 后续若深耕该方向需补充的知识

- Day 3 将直接体验的 Executor / CallbackGroup 并发调度、QoS 策略与共享内存零拷贝（Loaned Message / ICEoryx / Zenoh）。
- Linux 实时调度基础（`PREEMPT_RT`、`SCHED_FIFO`、CPU 绑核、尾延迟 `perf` / 火焰图剖析）。
- `rosbag2` 公开数据集（KITTI / EuRoC）回放压测、Lifecycle Node 故障恢复与监控工具链。
