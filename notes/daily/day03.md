# Day 3 学习与实验记录：ROS 2 通信性能、QoS 与回调调度

- **日期**：2026-12-10
- **探索方向**：机器人系统软件（中间件性能、DDS QoS 与 Executor 线程调度）
- **投入环境**：WSL2 Ubuntu 26.04.1 LTS (`resolute`, kernel `6.18.40`) + ROS 2 Lyrical Luth (`rclcpp 32.0.4`, `rmw_fastrtps_cpp 9.4.11`, Fast DDS `3.6.3`) + GCC 15.2.0 (`-Wall -Wextra -Wpedantic`) + `FASTDDS_BUILTIN_TRANSPORTS=LARGE_DATA`

---

## 1. 新认识的技术概念（含精简记忆钩子）

- **DDS QoS（通信合同层）**：发收双端建链前校验的传输与缓存约定，决定“保送达还是保最新”以及队列满了“覆盖还是等待”。
  - `Reliability`：`Reliable`（链路层重传保送达）vs `Best Effort`（发完即忘，宁丢旧帧不卡最新帧）；且 `Pub=BestEffort + Sub=Reliable` 属不兼容配对，DDS 会拒绝建链。
  - `History / Depth`：`KeepLast(N)` 仅保留最近 `N` 条，慢消费时旧帧被新帧覆盖；`KeepAll` 保留全部但受内存与资源上限约束。
- **`SingleThreadedExecutor`**：单线程事件循环（同构 `Netlib` 单 `EventLoop`），任一慢回调都会阻塞同节点其余所有回调。
- **`MultiThreadedExecutor` + `CallbackGroup`（节点内调度层）**：
  - 每个 `Node` 默认仅含 **1 个 `MutuallyExclusive`（互斥）回调组**；不显式拆分回调组时，即使开启 4 线程 `MultiThreadedExecutor`，同组内快慢回调仍串行互斥，快回调照样被饿死。
  - 只有把快/慢回调放进两个独立的 `MutuallyExclusive` 回调组（或线程安全场景用 `Reentrant`），线程池才能真正跨线程并行隔离。
- **P99 / Max 尾延迟**：高频机器人系统不仅看平均延迟，更看 P99 与最大尖峰（100 次循环里 1 次 80 ms 抖动即可破坏控制闭环）。
- **同进程零拷贝与跨进程共享内存（L1 认知）**：同进程靠 `std::unique_ptr` 免序列化，跨进程靠共享内存（SHM / Loaned Message）避开大帧反复拷贝。

---

## 2. Demo 目标、结构与核心数据流

- **源码目录**：`day03-ros2-performance/src/robot_perf_demo/`（构建产物外置至持久目录 `~/ros2_builds/day03/`）
- **核心文件**：
  - `perf_common.hpp`：统一 `QoS` 构建、小端 `uint64_t` 序号编解码、线程短标签映射（`T1..T4`）。
  - `perf_publisher_node.cpp`：复用标准消息 `sensor_msgs/msg/CompressedImage`（`header.stamp` + 前 8 字节序号 + 可配 `payload_bytes`），启动时预分配模板缓冲避免热路径堆分配；支持 `rate_hz`、`reliability`、`depth` 及实验 C 并发 `/perf/fast_tick`（50 Hz）。
  - `perf_subscriber_node.cpp`：在回调入口先测端到端排队+传输延迟再在**锁外**执行 `sleep_for(work_ms)`；1 Hz 统计定时器加锁 `swap` 样本后在**锁外**计算 `avg / P99 / max`、`lost`、`fast gap` 与 `tid`；支持 `single` / `multi_default` / `multi_isolated` 三档调度。
- **核心数据流**：
  ```text
  perf_publisher_node ──/perf/data (10/100/1000Hz, 1KB/256KB)──► DDS QoS 队列 ──► Executor ──► slow_group_ (work_ms)
                      └──/perf/fast_tick (50Hz, 64B)───────────► DDS QoS 队列 ──► (1T / 4T) ──► fast_group_ (统计 gap/lat)
  ```

---

## 3. 已完成功能

- [x] `robot_perf_demo` 零警告编译通过，5 秒端到端冒烟与 Ctrl+C 优雅退出验证通过。
- [x] 完成 **实验 A**（10 / 100 / 1000 Hz 及 256 KB 大包吞吐与尾延迟对照）。
- [x] 完成 **实验 B**（40 ms 慢消费下 `KeepLast(1)` vs `KeepLast(100)`、`best_effort` vs `reliable` 及 QoS 不兼容建链失败验证）。
- [x] 完成 **实验 C**（50 Hz 快流 + 80 ms 慢流并发下 `single` / `multi_default` / `multi_isolated` 三档饥饿与隔离实测）。

---

## 4. 实验环境、变量与实际结果（仅沉淀关键定量数据与核心日志片段）

### 实验 A：发布频率与大包负载对照（`qos=reliable/d100`, `work_ms=0`）

| 档位 | 发布端实测 | 订阅端稳态 `recv/s` | `lost` | 稳态 `lat_avg` | 稳态 `p99` | 稳态 `max`（尾尖峰） |
|---|---:|---:|---:|---:|---:|---:|
| A1: `10 Hz` / `1 KB` | `10.0 Hz` | `10.0/s` | `0` | `0.33–0.41 ms` | `0.35–0.63 ms` | `0.35–0.63 ms` |
| A2: `100 Hz` / `1 KB` | `100.0 Hz` | `100.0/s` | `0` | `0.29–0.39 ms` | `0.39–0.67 ms` | `0.41–0.79 ms` |
| A3: `1000 Hz` / `1 KB` | `999.0–999.6 Hz` | `997–1000/s` | `0` | **`0.12–0.17 ms`** | **`0.19–0.44 ms`** | `0.27–3.10 ms` |
| A4: `100 Hz` / `256 KB`（~25.6 MB/s） | `100.0 Hz` | `100.0/s` | `0` | `0.36–0.49 ms` | `0.50–0.81 ms` | `0.51–3.30 ms` |

- **关键现象与原因**：
  1. **频率升高时 `avg/p99` 反而降低**（10 Hz `0.37 ms` → 1000 Hz `0.13 ms`）：高频发送让 CPU 核心与 L1/L2 Cache 持续处于唤醒热态；而 `1000 Hz` 下偶现 `2.0–3.1 ms` `max` 尖峰源于 100 倍样本更易撞上非实时 WSL2/宿主调度切换。
  2. **负载放大 256 倍**（`1 KB → 256 KB`）后 `avg` 上涨约 `+0.1 ms`、`p99` 上涨约 `+0.2 ms`，体现大包序列化与拷贝开销；重启发布端时均观察到 `[RESET] /perf/data sequence restarted` 自动重连与首秒缓存冲刷。

### 实验 B：慢消费 QoS 深度与不兼容验证（发端 `100 Hz`，收端 `work_ms=40`）

> **环境边界说明**：WSL2 `LARGE_DATA` 数据面走本地 TCPv4/SHM，无真实无线链路丢包；本实验重点验证**慢消费引发的接收端队列覆盖与积压延迟**以及 **DDS QoS 契约不兼容**，不把本机结果外推为弱网丢包表现。

| 场景 | 稳态 `recv/s` | 稳态 `lost/s` | 稳态 `lat_avg` | 稳态 `p99 / max` | 停发后尾声表现 |
|---|---:|---:|---:|---:|---|
| B1 (`best_effort`, `depth=1`) | `24.8/s` | `73–76` | `3.30–6.54 ms` | `6.46–10.27 ms` | 立即归零 |
| B2 (`best_effort`, `depth=100`) | `24.8/s` | `73–76` | **`993–997 ms`** | **`996–1000.2 ms`** | 持续泄洪 4 秒，飙至 **`4026.09 ms`** 后归零 |
| B3 (`reliable`, `depth=100`) | `24.8/s` | `73–76` | **`993–997 ms`** | **`996–1000.3 ms`** | 持续泄洪 4 秒，飙至 **`4007.28 ms`** 后归零 |
| B4 (`Pub=best_effort`, `Sub=reliable`) | **`0.0/s`** | `0` | — | — | 双端均报 `RELIABILITY_QOS_POLICY` 告警 |

- **关键原始日志片段（B2 停发后 4 秒队列泄洪 & B4 双端不兼容告警）**：
  ```text
  # B2 稳态与发端 Ctrl+C 后残余 100 帧慢慢泄洪（100 × 40 ms ≈ 4000 ms）
  [SubMetrics] ... qos=best_effort/d100 work=40ms | data: recv=25 (24.8/s) lost=75 lat(ms) avg=994.30 p99=997.52 max=997.52
  [SubMetrics] ... qos=best_effort/d100 work=40ms | data: recv=25 (24.8/s) lost=12 lat(ms) avg=1278.41 p99=1634.42 max=1634.42
  [SubMetrics] ... qos=best_effort/d100 work=40ms | data: recv=25 (24.8/s) lost=0  lat(ms) avg=2028.14 p99=2391.42 max=2391.42
  [SubMetrics] ... qos=best_effort/d100 work=40ms | data: recv=25 (24.8/s) lost=0  lat(ms) avg=3511.42 p99=3874.65 max=3874.65
  [SubMetrics] ... qos=best_effort/d100 work=40ms | data: recv=5  (5.1/s)  lost=0  lat(ms) avg=3965.54 p99=4026.09 max=4026.09

  # B4 双端 QoS 不兼容告警（持续 25 秒 recv=0）
  [WARN] [perf_subscriber_node]: New publisher discovered on topic '/perf/data', offering incompatible QoS. No messages will be sent to it. Last incompatible policy: RELIABILITY_QOS_POLICY
  [WARN] [perf_publisher_node]: New subscription discovered on topic '/perf/data', requesting incompatible QoS. No messages will be sent to it. Last incompatible policy: RELIABILITY_QOS_POLICY
  ```
- **定量原理解析**：
  1. `depth=1` 时发端每 10 ms 覆盖唯一槽位，消费端醒来读到的帧年龄均匀落在 `0–10 ms`（实测 `avg ≈ 5 ms, max ≈ 10 ms`）。
  2. `depth=100` 队列满后，发端每 10 ms 踢掉队头最老帧，队内始终维持最近 100 帧（时间跨度 `100 × 10 ms = 1000 ms`），故稳态延迟精准锁定 `1000 ms`；**一旦停发，无人覆盖队头，慢消费者只能按 `40 ms/帧` 啃完残余 100 帧，延迟飙升至 `4000+ ms`**。
  3. B3 证明 `Reliable` 仅保传输层重传，配合 `KeepLast(100)` 遇到慢消费者时接收端依然因队满覆盖丢弃 75 帧/秒；且因本机 `LARGE_DATA` 无网络丢包，B3 与 B2 在本机实测几乎一致。

### 实验 C：Executor 与 CallbackGroup 回调隔离（`data=10 Hz, work=80 ms` + `fast=50 Hz`）

| 模式 | `data` 执行线程 | `fast` 执行线程 | `fast: gap p99 / max`（期望 20 ms） | `fast: lat_max` | 现象结论 |
|---|---|---|---|---|---|
| C1 (`single`) | `[T1]` | `[T1]` | **`100.0–100.3 ms`** | **`80.33–80.65 ms`** | 单线程串行，快流周期性饿死 |
| C2 (`multi_default`) | `[T1,T2,T3,T4]` | `[T1,T2,T3,T4]` | **`99.6–100.1 ms`** | **`80.35–80.53 ms`** | 4 线程全参与但共用默认互斥组，照样饿死 |
| C3 (`multi_isolated`) | `[T1,T2,T3,T4]` | `[T1,T2,T3,T4]` | **`20.2–21.4 ms`** | **`0.45–1.85 ms`** | 双独立互斥组隔离，`lat_max` 暴降 100 倍 |

- **典型稳态行对比**：
  ```text
  # C1 single
  [SubMetrics] mode=single         work=80ms | data: recv=10(10.0/s) tid=[T1]          | fast: recv=50(50.0/s) gap(ms) avg=20.0 p99=100.1 max=100.1 lat_max=80.42ms tid=[T1]
  # C2 multi_default（经典踩坑：开了 4 线程仍卡死）
  [SubMetrics] mode=multi_default  work=80ms | data: recv=10(10.0/s) tid=[T1,T2,T3,T4] | fast: recv=50(50.0/s) gap(ms) avg=20.0 p99=99.9  max=99.9  lat_max=80.45ms tid=[T1,T2,T3,T4]
  # C3 multi_isolated（彻底隔离）
  [SubMetrics] mode=multi_isolated work=80ms | data: recv=10(10.0/s) tid=[T1,T2,T3,T4] | fast: recv=50(50.0/s) gap(ms) avg=20.0 p99=20.3  max=20.3  lat_max=0.48ms  tid=[T1,T2,T3,T4]
  ```
- **时间轴机制**：快流在 `t=20 ms` 到达时撞上慢回调休眠 `80 ms`（`t=20~100 ms`），导致该帧排队等待 `80 ms`（`lat_max ≈ 80.4 ms`）、与上一帧执行间隔 `20 + 80 = 100 ms`（`gap max ≈ 100 ms`）；拆分为独立 `CallbackGroup` 后彻底消除互锁。

---

## 5. 遇到的问题与解决方法

1. **WSL2 `LARGE_DATA` 首次跨进程建链约 4–5 秒**：初次 3.5 秒冒烟脚本因时间过短误测 `recv=0`；延长至 6 秒后确认 4–5 秒后稳定连通，并在 `README.md` 明确标注跳过建链期与首行缓存泄洪。
2. **日志分析的直觉纠偏（高价值收获）**：最初凭直觉认为“频率越低延迟越低”“B2 停发后延迟立刻下降”，逐行对照原始数据算时间轴后发现两处均与直觉相反（CPU 热态 vs 长尾尖峰；停发后停止覆盖导致残余 100 帧泄洪至 4026 ms），切身体会到性能定位必须以定量数据为准。

---

## 6. 与已有知识体系的关联

- `KeepLast(100)` 慢消费后的 4 秒积压泄洪，与 Day 1 Qt 无界信号队列点 Stop 后继续泄洪、`Netlib` 慢读端导致发送缓冲积压属于同一套排队论问题。
- `SingleThreadedExecutor` 对应 `Netlib` 单 `EventLoop`；`MultiThreadedExecutor` + 独立 `CallbackGroup` 类似把耗时的计算/IO 隔离到独立工作线程池而不占主 Reactor 循环，且统计锁外计算、热路径预分配与 `Netlib`/`Tiny_KV` 的低抖动工程习惯完全一脉相承。

---

## 7. 尚未理解 / 待确认的问题

- 在真实多机/弱网（如借助 Linux `tc netem` 注入丢包）与完整仿真器（Gazebo / MuJoCo）环境下，多节点高带宽拓扑与真机硬件联调之间的简历说服力差距到底有多大，仍需结合后续岗位 JD 调研做综合评估。

---

## 8. 真实兴趣与学习难度感受（如实记录）

- **真实兴趣与难度**：
  - 看日志找规律、揪出“性能杀手”（P99 尾延迟、队列积压、回调饥饿）的过程很有意思；如果机器人系统软件的核心正是优化节点通信、调度、延迟与稳定性，该方向有明显吸引力。
  - 同时**难度体感不小**：真正做性能优化不仅要懂中间件机制，还要避免观测/内存分配/日志打印等模块间相互干扰（如今天代码提前规避了热路径堆分配和锁内计算），且从原始日志里准确发现反直觉规律本身就需要很强的定量分析功底。
- **对“无硬件”的清醒顾虑（两面并存）**：
  - 一方面，今天纯软件压测确实能切入系统底层问题；
  - 另一方面，缺少多设备与真实硬件导致部分模拟存在天然局限（如本机 `LARGE_DATA` 测不出 `reliable` vs `best_effort` 的真实丢包差异），不如后端网络项目部署到云服务器直接压测那样令人踏实。仿真软件能否在求职中弥补这一差距，将在 Day 7 结合真实 JD 进一步权衡。

---

## 9. 后续若深耕该方向需补充的知识

- **可控网络/负载实验**：使用 Linux `tc netem` 或多容器虚拟网卡复现弱网丢包下的 `Reliable` 队头阻塞 vs `Best Effort`；实测跨进程共享内存零拷贝（Fast DDS SHM / Loaned Message / Iceoryx）与 `rmw_zenoh_cpp`。
- **低开销可观测性**：掌握 `ros2_tracing` (LTTng)、`perf` / 火焰图、内存池与异步日志（避免 `RCLCPP_INFO` 拖慢控制环）。
- **机器人系统工程全貌**：`rosbag2` (MCAP) 高吞吐录包回放、Lifecycle Node 生命周期与看门狗容错、以及结合 Gazebo/公开数据集做端到端系统级基准测试。
