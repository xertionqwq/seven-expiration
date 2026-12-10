# Design

## Context

参见 `proposal.md - Why`。本实验在 WSL2 Ubuntu 26.04 LTS + ROS 2 Lyrical (`rclcpp 32.0.4`, Fast DDS `3.6.3`) 上运行，沿用 Day 2 验证通过的 `FASTDDS_BUILTIN_TRANSPORTS=LARGE_DATA` 与持久外置构建目录 `~/ros2_builds/day03/`。

## Goals / Non-Goals

**Goals:**
- 用 2 个轻量 C++ 节点（`perf_publisher_node`、`perf_subscriber_node`）覆盖实验 A（频率/大包）、实验 B（慢消费 QoS 深度与兼容）、实验 C（Executor + CallbackGroup 隔离）。
- 指标输出精确、无额外噪声：每秒统计周期自身不被慢回调阻塞，可清晰展示 `recv/s`、`lost`、`lat_avg/p99/max`、`fast_gap_max` 与回调执行线程 ID。
- 编译零告警（`-Wall -Wextra -Wpedantic`），所有资源遵循 RAII，Ctrl+C 优雅退出。

**Non-Goals:**
- 不引入自定义 `.msg` 包或第三方压测框架。
- 不在多节点间混用复杂生命周期状态机，也不在订阅回调中引入复杂锁竞争（统计区仅在收集标量样本时做极短临界区保护）。

## Decisions

### 1. 消息类型选择：`sensor_msgs/msg/CompressedImage`
- **选择理由**：标准内置消息（零 rosidl 额外依赖），自带 `std_msgs/Header header`（`stamp` 精确承载发布时间）和 `std::vector<uint8_t> data`（前 8 字节按小端写入 `uint64_t seq`，其余按 `payload_bytes` 填充，支持 `>= 8` 字节任意尺寸且无字符串解析开销）。
- **备选方案**：`std_msgs/msg/ByteMultiArray`（缺少 `header.stamp`，需手动塞时间戳进字节数组）；自定义 `.msg`（增加 `rosidl_generate_interfaces` 构建复杂度，超出 150 分钟性价比）。

### 2. 数据流与线程模型
- **`perf_publisher_node`**：单线程 `SingleThreadedExecutor`，启动时按参数预分配固定大小 `payload` 模板缓冲，定时更新 `header.stamp` 与前 8 字节 `seq` 后发布 `/perf/data`；当 `enable_fast_tick=true` 时另建一个定时器发布 64 字节的 `/perf/fast_tick`。
- **`perf_subscriber_node`**：支持 3 档 `executor_mode`：
  - `single`：`SingleThreadedExecutor`，所有订阅与统计定时器共享默认回调组。
  - `multi_default`：`MultiThreadedExecutor(4)`，`/perf/data` 与 `/perf/fast_tick` 故意保留在节点默认 `MutuallyExclusive` 回调组（复现经典踩坑），仅 1 Hz 指标打印定时器放在独立 `stats_group_` 以确保观测准确。
  - `multi_isolated`：`MultiThreadedExecutor(4)`，为 `/perf/data` 创建 `slow_group_`（`MutuallyExclusive`）、为 `/perf/fast_tick` 创建 `fast_group_`（`MutuallyExclusive`）、为统计定时器创建 `stats_group_`（`MutuallyExclusive`）。
- **临界区与统计精度**：快/慢回调仅将延迟（`double ms`）、间隔和线程 ID 哈希写入轻量 `std::mutex` 保护的 `WindowStats` 结构，**绝不把 `sleep_for(work_ms)` 放进锁内**！1 Hz 定时器加锁 `std::swap` 出本秒样本后立即解锁，在锁外排序计算 `avg / P99 / max`，保证统计线程与业务回调互不干扰。

### 3. 时钟与丢包统计
- 使用 `node->get_clock()->now()`（同机同系统时钟），端到端延迟 `lat_ms = (recv_time - msg.header.stamp).nanoseconds() / 1e6`。
- 丢包判定：记录上一条 `last_seq`，若 `seq > last_seq + 1`，则 `lost += (seq - last_seq - 1)`；若发布端重启导致 `seq <= last_seq`，重置基准并打印 `[RESET]` 日志，避免误算超大丢包。

### 4. QoS 参数映射
- 通过 `reliability`（`reliable` / `best_effort`）与 `depth`（`int >= 1`）构造 `rclcpp::QoS(rclcpp::KeepLast(depth))` 并调用 `.reliable()` 或 `.best_effort()`，明确设置 `.durability_volatile()`。

## Risks / Trade-offs

- **[Risk] WSL2 `LARGE_DATA` 走本地 TCPv4/SHM 掩盖了真实无线链路丢包** → **Mitigation**：在文档与实验 B 中明确区分“网络丢包”与“慢消费导致的接收端 `KeepLast(depth)` 队列覆盖”，实事求是记录 `reliable` 与 `best_effort` 在本机上的实际表现差异（若无明显丢包差异则如实记录），并必测 `BestEffort → Reliable` 建链不兼容验证 QoS 契约生效。
- **[Risk] WSL2 非实时内核在 `1000 Hz` 下存在定时器抖动与宿主调度长尾** → **Mitigation**：同时输出 `avg`、`P99` 与 `max`，让用户直观看到“平均很低、尾延迟偏高”的非实时 Linux 真实特征。
- **[Risk] `single` 模式下 1 Hz 统计定时器也被 80 ms 慢回调轻微顺延** → **Mitigation**：按实际经过时间 `elapsed_s` 归一化 `recv/s`，并在 `multi_default` / `multi_isolated` 下把统计定时器放到独立组，避免指标失真。
