# C++ 垂直方向探索周（2026-12-08 ~ 2026-12-14）

本项目用于记录为期七天的 C++ 垂直方向低成本技术实践、实验数据、技术知识地图、岗位调研与方向决策。

## 探索方向

1. **Qt 客户端**：事件循环、线程模型、信号槽与 Model/View
2. **机器人系统软件（ROS 2）**：多节点通信、DDS QoS、Executor 调度与性能实验
3. **音视频（FFmpeg）**：解封装、解码与多线程媒体处理流水线
4. **Linux 嵌入式应用层**：PTY 虚拟串口、设备管理服务与交叉编译体验

## 探索周成果与最终决策（已收官）

- **最终确认主线**：**路线 A —— Linux 嵌入式应用层（端侧 C++ 系统软件，主投保底） + ROS 2 通信中间件（高价值差异化亮点）**；保留 Linux C++ 系统编程长期底座，Qt 定位为按需辅助展示能力，Agent 工程（MCP / Harness / Evals）作为横向融合能力。
- **核心汇总文档**：
  - [PROGRESS.md](PROGRESS.md)：7 天全部交付物与进度总览
  - [notes/technology-map.md](notes/technology-map.md)：7 天技术广度知识地图（Qt / ROS 2 / FFmpeg & RTC / Embedded Linux / Agent 融合）
  - [notes/job-research.md](notes/job-research.md)：28 家真实代表企业校招/实习岗位调研
  - [notes/direction-comparison.md](notes/direction-comparison.md)：四方向综合对比与 5 维加权评分（硬约束单列）
  - [notes/final-review.md](notes/final-review.md)：探索周复盘与面向 2027.03 暑期实习的 3 个月行动计划

## 目录结构（7 天全部落地）

```text
.
├── README.md
├── PLAN.md
├── PROGRESS.md
├── day01-qt/                  # Day 1：Qt 6 异步任务与 Model/View 批量刷新对比
├── day02-ros2-basics/         # Day 2：ROS 2 多节点传感器通信与 WSL2 Fast DDS 排障
├── day03-ros2-performance/    # Day 3：ROS 2 QoS 积压泄洪与多回调组并行隔离实验
├── day04-ffmpeg/              # Day 4：FFmpeg 8.0.1 RAII 解封装解码与 B 帧 Drain 实验
├── day05-media-pipeline/      # Day 5：三级多线程媒体流水线、有界背压与异常逆向传播
├── day06-embedded-linux/      # Day 6：PTY/双 CH340G 真串口 epoll 服务 + UDS + ARM64 QEMU
├── day07-extra-experiment/    # Day 7：ROS 2 进程内零拷贝（145×）与 tc netem 弱网 HoL 实验
└── notes/
    ├── daily/                 # day01.md ~ day07.md
    ├── technology-map.md
    ├── job-research.md
    ├── direction-comparison.md
    └── final-review.md
```

## 当前开发环境快照（2026-12-07 实测验证）

- **宿主机（Windows 11 家庭中文版 x64）**：
  - CMake 4.2.0、VS 2022 Community（MSVC 14.44 + Windows SDK 10.0.26100.0）、Ninja、Git、Node v26.13.1、Chrome/Edge
  - **Qt 6.8.3 (MSVC 2022 64-bit) + Qt Creator 21.0.0**：已安装至 `D:\App\Runtime\Qt`（CMake 前缀 `D:\App\Runtime\Qt\6.8.3\msvc2022_64`），已通过 `CMake + VS 2022 MSVC + AUTOMOC + Qt6::Widgets` 真实编译链接烟雾测试
  - **协作工具**：`archify` v3.3（原生 Skill + Node + Chrome 就绪）；`openspec` CLI v2.2.0 + 7 个本地 Skills（位于 `C:\Users\xertion\.agents\skills\`）
- **WSL2 Ubuntu 26.04.1 LTS (`resolute`)（已全部验证通过）**：
  - 基础工具：g++ 15.2.0、clang++、CMake 4.2.3、Ninja 1.13.2、GDB、pkg-config、Docker、WSLg、`/dev/ptmx`
  - **ROS 2**：Lyrical Luth（`ros-lyrical-ros-base` + `ros-dev-tools`），已验 `rclcpp`、`sensor_msgs`、`nav_msgs`、`rmw_fastrtps_cpp`、`colcon`、`ros2 topic list` 正常
  - **FFmpeg**：8.0.1（`libavformat 62.3` / `libavcodec 62.11` / `libavutil 60.8` / `libswscale 9.1`，含 `libx264` 编码器），已通过 C++17 编译链接运行测试
  - **ARM64 交叉编译与仿真**：`aarch64-linux-gnu-g++` 15.2.0 + `qemu-aarch64` 10.2.1，已通过 ELF aarch64 交叉编译与 QEMU 运行测试
  - **Linux Qt6（跨平台对照）**：`qt6-base-dev` 6.10.2、`qt6-wayland`、`libgl-dev` 已安装
