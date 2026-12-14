# Day 7 学习与实验记录：ROS 2 零拷贝与弱网 QoS 补充实验 + 综合决策

- **日期**：2026-12-14
- **探索主题**：定向补充实验（ROS 2 进程内零拷贝 + Linux `netns/veth/tc netem` 真实 20% 弱网丢包对照）+ Agent 工程融合广度 + 28 家企业岗位调研汇总 + 四方向综合评估
- **投入环境**：WSL2 Ubuntu 26.04.1 LTS (`Linux 6.18.40-WSL2`，内核含 `CONFIG_NET_NS=y`、`CONFIG_VETH=y`、`CONFIG_NET_SCH_NETEM=m`) + ROS 2 Lyrical Luth (`rmw_fastrtps_cpp`) + GCC 15.2.0

---

## 1. 为什么选这个补充实验？

Day 3 结束时对机器人系统软件方向留下了两个直接影响决策的问号：
1. 纯软件环境下除了调 Executor 和 Depth，**高带宽传感器帧（4 MiB 图像/点云）能不能做真正有深度的系统优化（零拷贝）**？
2. Day 3 在本机因 Fast DDS `LARGE_DATA` 走共享内存/TCP，没能测出 `Best Effort` 与 `Reliable` 在真实丢包网络下的差异——**无多台真机时，能否用纯 Linux 网络机制复现真实弱网压测**？

---

## 2. 实验设计与结构（`day07-extra-experiment/`）

- **实验 A（零 `sudo`，`src/robot_day7_exp/src/intra_zero_copy_bench.cpp`）**：
  - 同进程单 `SingleThreadedExecutor` 内挂载发布与订阅节点，以 `50 Hz` 发送 `100` 帧 `4 MiB` 模拟大帧（约 `200 MB/s`）。
  - 对比 `dds_copy`（`use_intra_process_comms(false)` + 传 `const Msg&`）与 `zero_copy`（`use_intra_process_comms(true)` + `std::move(unique_ptr)` + 回调收 `UniquePtr`），直接打印发布端与订阅端 `msg->data.data()` 内存地址、端到端微秒延迟与 `getrusage` CPU 耗时。
- **实验 B（需 `sudo`，`scripts/run_netem_qos.sh`，退出自动 `trap` 删净命名空间）**：
  - 创建两个完全隔离的临时 Linux 网络命名空间 `day7_pub (10.99.0.1/24)` 与 `day7_sub (10.99.0.2/24)`，通过虚拟网线 `veth_pub ↔ veth_sub` 互联，屏蔽 WSL2 宿主机镜像多网卡干扰，强制 Fast DDS 走纯 `UDPv4`（禁用 SHM）。
  - 前 `2.5 s` 仅加 `5 ms` 延迟完成 DDS 发现与基线建立；`t=2.5 s` 在 `veth_pub` 动态注入 **`tc netem delay 5ms loss 20%`**，直接对比 `best_effort/d10` 与 `reliable/d50` 在 50 Hz 512B UDP 流下的真实丢包与延迟曲线。

---

## 3. 实验定量结果与根因分析

### 3.1 实验 A：ROS 2 进程内零拷贝 vs 普通 DDS 拷贝（`4 MiB × 100 @ 50 Hz`）

| 指标 | `dds_copy` (`intra=false`) | `zero_copy` (`intra=true` + `unique_ptr`) | 对比差异 |
|---|---:|---:|---:|
| 首地址一致率 (`same_ptr`) | **`0.0%`**（`pub=0x5aa551483f50` ≠ `sub=0x5aa551883f60`） | **`100.0%`**（`pub=0x62a219ecf9c0` == `sub=0x62a219ecf9c0`） | 真·零字节拷贝 |
| 平均延迟 `avg` | `3425.0 us` (`3.43 ms`) | **`23.6 us`** | **提速 145×** |
| 中位延迟 `p50` | `3258.8 us` | **`23.3 us`** | **提速 140×** |
| 尾延迟 `p99 / max` | `6917.2 us` (`6.92 ms`) | **`60.1 us`** | **压低 115×** |
| 进程 CPU 耗时 | `714.8 ms` | **`337.7 ms`** | **节省 53% CPU** |

- **核心机制**：普通路径即使在同一进程内，也会经历 CDR 序列化 → DDS 传输拷贝 → 订阅端重新分配 `4 MiB` 堆缓冲反序列化；开启 `use_intra_process_comms(true)` 并使用 `std::unique_ptr` 移交独占所有权后，`rclcpp` 绕过 DDS 序列化直接把堆指针递给订阅回调（与 C++ 移动语义及 Day 5 `FramePtr` 零拷贝移交完全同构）。

### 3.2 实验 B：`veth + tc netem` 真实 20% UDP 丢包下 `Best Effort` vs `Reliable`（50 Hz, 512 B）

| 阶段 / 配置 | 接收速率 `recv/s` | 累计丢包 `tot_lost` | 平均延迟 `avg` | 尾延迟 `p99 / max` | 物理/协议层现象 |
|---|---|---:|---:|---:|---|
| **基线（`0~2.5s`, `0%` 丢包）** | `50/s` | `0` | `5.62–5.76 ms` | `5.97–7.14 ms` | 两者完全一致（`5 ms` 网卡延迟 + `~0.7 ms` 协议栈） |
| **B1: `Best Effort` (`20%` 丢包)** | `38–46/s` | **`56`**（约 `16%` 丢包） | **`5.54–6.15 ms`** | **`5.90–9.06 ms`**（偶发 `22 ms`） | 丢包不重传，无队头阻塞，新帧始终以 ~5.7 ms 鲜活到达 |
| **B2: `Reliable/d50` (`20%` 丢包)** | 先暴跌至 **`4/s`**，后泄洪至 **`63–74/s`** | **`7`**（RTPS 重传挽回绝大多数丢包） | **`357–956 ms`** | 钉死 **`985.8–986.2 ms`** | **教科书级队头阻塞（HoL Blocking）**：RTPS `HEARTBEAT`/`ACKNACK` 重传被 20% 丢包反复拖住，按序交付卡住后续新帧，延迟被 `50 帧 × 20ms = 1000ms` 历史窗口顶满（放大 **160 倍**）；超过窗口的最老未确认包才形成那 7 次不可恢复丢包 |

- **一针见血的结论**：
  1. 彻底补齐了 Day 3 的实验空白：没有多台实体机器人，仅凭 Linux `ip netns + veth + tc netem` 就能在单机做出完全真实、可复现的弱网中间件压测。
  2. 实证了分布式实时系统（机器人传感 / RTC 音视频）的核心取舍：**高频实时流绝不能无脑开 `Reliable`**（用 160 倍尾延迟换取少丢包对控制环和实时画面是灾难），低频关键状态/控制指令才适合 `Reliable`。

---

## 4. 今日同步完成的收官产出

- **Agent 工程广度**：已追加至 [notes/technology-map.md](../technology-map.md)（跳过知识库已掌握部分，专补 `Sandbox`、`Agent Harness`、`Agent Evals`、`Agent Memory` 及 Agent 编排 × 四个 C++ 垂直底座的接口与安全护栏）。
- **招聘岗位调研**：已整理 4 方向共 28 家真实企业校招/实习画像至 [notes/job-research.md](../job-research.md)。
- **四方向综合对比与最终复盘**：已产出 [notes/direction-comparison.md](../direction-comparison.md) 与 [notes/final-review.md](../final-review.md)，等待本人确认最终下一阶段主线。
