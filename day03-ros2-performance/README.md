# Day 3：ROS 2 通信性能、QoS 与回调调度实验（`robot_perf_demo`）

本目录通过 2 个参数化 C++ 节点，在纯软件环境（WSL2 Ubuntu 26.04 LTS + ROS 2 Lyrical）下完成高频压测、慢消费 QoS 取舍、以及 `SingleThreadedExecutor` / `MultiThreadedExecutor` + `CallbackGroup` 隔离对比实验。

## 目录结构

```text
day03-ros2-performance/
├── README.md
└── src/
    └── robot_perf_demo/
        ├── CMakeLists.txt
        ├── package.xml
        └── src/
            ├── perf_common.hpp          # QoS 构建、小端序号编解码、Linux 内核 TID
            ├── perf_publisher_node.cpp  # 参数化压测发布节点（/perf/data + 可选 /perf/fast_tick）
            └── perf_subscriber_node.cpp # 参数化统计订阅节点（3 档 Executor/CallbackGroup 模式）
```

## 1. 环境初始化（每个 WSL 终端先执行一次）

> **注意**：在当前 WSL2 镜像多网卡环境下，必须启用 `FASTDDS_BUILTIN_TRANSPORTS=LARGE_DATA`，否则跨进程默认 UDP 发现后数据面不通。

```bash
source /opt/ros/lyrical/setup.bash
export FASTDDS_BUILTIN_TRANSPORTS=LARGE_DATA
```

## 2. 构建（外置到持久 ext4 目录 `~/ros2_builds/day03`）

```bash
mkdir -p ~/ros2_builds/day03
colcon --log-base ~/ros2_builds/day03/log build \
  --base-paths /mnt/c/Users/xertion/Desktop/expiration/day03-ros2-performance/src \
  --build-base ~/ros2_builds/day03/build \
  --install-base ~/ros2_builds/day03/install
```

运行节点前加载安装目录：

```bash
source ~/ros2_builds/day03/install/setup.bash
```

---

## 3. 节点参数速查

### `perf_publisher_node`
- `rate_hz`（double，默认 `100.0`）：`/perf/data` 发布频率
- `payload_bytes`（int，默认 `1024`，最小 `8`）：每条消息负载字节数（前 8 字节为小端 `uint64_t` 序号）
- `reliability`（string，默认 `reliable`）：`reliable` 或 `best_effort`
- `depth`（int，默认 `10`）：`KeepLast(depth)` 队列深度
- `enable_fast_tick`（bool，默认 `false`）：是否并发发布 `/perf/fast_tick`
- `fast_rate_hz`（double，默认 `50.0`）：`/perf/fast_tick` 发布频率

### `perf_subscriber_node`
- `reliability`（string，默认 `reliable`）：`reliable` 或 `best_effort`
- `depth`（int，默认 `10`）：`KeepLast(depth)` 队列深度
- `work_ms`（int，默认 `0`）：`/perf/data` 回调内模拟业务耗时（ms，锁外睡眠）
- `enable_fast_tick`（bool，默认 `false`）：是否订阅 `/perf/fast_tick` 并统计触发间隔
- `executor_mode`（string，默认 `single`）：
  - `single`：`SingleThreadedExecutor`
  - `multi_default`：`MultiThreadedExecutor(4)` + 快/慢回调共用默认 `MutuallyExclusive` 组（复现经典踩坑）
  - `multi_isolated`：`MultiThreadedExecutor(4)` + 快/慢回调分属独立 `MutuallyExclusive` 组

---

## 4. 三组对比实验命令（双终端运行）

> **观察提示**：WSL2 `LARGE_DATA` 首次跨进程建链约需 **4–5 秒**（期间 `recv=0` 属正常发现期）；建链后的第 1–2 秒会把 `KeepLast` 历史缓冲一次性泄洪出来，请**跳过前 1–2 行非零日志，再看后续稳态数据**。

以下每组实验开两个 WSL 终端（Tab 1 跑发布端，Tab 2 跑订阅端），两个终端都先执行：

```bash
source /opt/ros/lyrical/setup.bash
export FASTDDS_BUILTIN_TRANSPORTS=LARGE_DATA
source ~/ros2_builds/day03/install/setup.bash
```

### 实验 A：发布频率与大包负载（吞吐、丢帧与 P99 尾延迟）

订阅端（Tab 2，保持运行，每档观察 6–8 秒）：

```bash
ros2 run robot_perf_demo perf_subscriber_node --ros-args -p depth:=100
```

发布端（Tab 1，依次切换 4 档）：

```bash
# A1: 10 Hz, 1 KB
ros2 run robot_perf_demo perf_publisher_node --ros-args -p rate_hz:=10.0 -p payload_bytes:=1024 -p depth:=100

# A2: 100 Hz, 1 KB
ros2 run robot_perf_demo perf_publisher_node --ros-args -p rate_hz:=100.0 -p payload_bytes:=1024 -p depth:=100

# A3: 1000 Hz, 1 KB
ros2 run robot_perf_demo perf_publisher_node --ros-args -p rate_hz:=1000.0 -p payload_bytes:=1024 -p depth:=100

# A4: 100 Hz, 256 KB（模拟视觉/点云大帧，约 25 MB/s）
ros2 run robot_perf_demo perf_publisher_node --ros-args -p rate_hz:=100.0 -p payload_bytes:=262144 -p depth:=100
```

### 实验 B：慢消费下的 QoS 深度（`KeepLast`）与可靠性不兼容

> **诚实边界**：本机 `LARGE_DATA` 走本地 TCPv4/SHM，无真实无线丢包；本实验重点观察**慢消费者下 `depth=1` vs `depth=100` 的实时性与积压延迟取舍**，并验证 `BestEffort → Reliable` 建链不兼容。

**B1（`depth=1`：宁丢旧帧，保最新实时）：**
- Tab 1（100 Hz）：
  ```bash
  ros2 run robot_perf_demo perf_publisher_node --ros-args -p rate_hz:=100.0 -p reliability:=best_effort -p depth:=1
  ```
- Tab 2（每次回调睡 40 ms，最多消化 25 Hz）：
  ```bash
  ros2 run robot_perf_demo perf_subscriber_node --ros-args -p reliability:=best_effort -p depth:=1 -p work_ms:=40
  ```

**B2（`depth=100`：大队列攒延迟）：**
- Tab 1（100 Hz）：
  ```bash
  ros2 run robot_perf_demo perf_publisher_node --ros-args -p rate_hz:=100.0 -p reliability:=best_effort -p depth:=100
  ```
- Tab 2（40 ms 慢消费，观察 10 秒内 `lat_avg` 如何持续爬升至数秒）：
  ```bash
  ros2 run robot_perf_demo perf_subscriber_node --ros-args -p reliability:=best_effort -p depth:=100 -p work_ms:=40
  ```

**B3（对照 `reliable` + `depth=1` / `depth=100` 与本机差异）：**
- 将上述 B1/B2 中两端的 `reliability:=best_effort` 改为 `reliability:=reliable` 运行对比，实事求是记录本机 `LARGE_DATA` 下的异同。

**B4（QoS 不兼容静默失联验证）：**
- Tab 1（`best_effort`）：
  ```bash
  ros2 run robot_perf_demo perf_publisher_node --ros-args -p rate_hz:=50.0 -p reliability:=best_effort -p depth:=10
  ```
- Tab 2（`reliable`）：
  ```bash
  ros2 run robot_perf_demo perf_subscriber_node --ros-args -p reliability:=reliable -p depth:=10
  ```
- （可选 Tab 3）：执行 `ros2 topic info -v /perf/data` 查看两端的 Reliability 差异。

### 实验 C：Executor 与 CallbackGroup 隔离（今日最核心对比）

发布端（Tab 1，保持运行：10 Hz 慢流 `/perf/data` + 50 Hz 快流 `/perf/fast_tick`）：

```bash
ros2 run robot_perf_demo perf_publisher_node --ros-args -p rate_hz:=10.0 -p enable_fast_tick:=true -p fast_rate_hz:=50.0
```

订阅端（Tab 2，依次运行 3 种模式，各观察 8 秒，重点盯 `fast: gap max` 和 `tid`）：

```bash
# C1: 单线程 Executor（快流被 80 ms 慢回调饿死）
ros2 run robot_perf_demo perf_subscriber_node --ros-args -p work_ms:=80 -p enable_fast_tick:=true -p executor_mode:=single

# C2: 4 线程 Executor + 默认单互斥回调组（经典踩坑：照样饿死！）
ros2 run robot_perf_demo perf_subscriber_node --ros-args -p work_ms:=80 -p enable_fast_tick:=true -p executor_mode:=multi_default

# C3: 4 线程 Executor + 快/慢独立回调组（真正并行隔离，快流恢复 ~20 ms！）
ros2 run robot_perf_demo perf_subscriber_node --ros-args -p work_ms:=80 -p enable_fast_tick:=true -p executor_mode:=multi_isolated
```
