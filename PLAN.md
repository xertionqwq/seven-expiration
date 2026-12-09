# C++ 垂直方向探索周计划

## 周期与投入

- **周期**：2026-12-08 至 2026-12-14（7 天，原则上不延期）
- **每日总投入**：300 分钟（实践 150m / 广度 45m / 算法 45m / 八股 30m / 岗位调研 30m）
- **环境配置红线**：单日环境配置不超过 45–60 分钟，优先使用已验证环境（Day 1：Windows MSVC + Qt 6.8.3；Day 2–6：WSL2 Ubuntu 26.04）
- **个人求职边界（已确认）**：全国城市均可投递与到岗；2027 年大三下及暑期课程很少，可满足 3 个月以上、每周 4–5 天连续实习要求
- **协作流程**：已启用 Git（绑定 `https://github.com/xertionqwq/seven-expiration.git`）、精简版 OpenSpec 与 `archify` 可视化讲解

## 七天实践安排与范围控制

| 日期 | 方向 | 核心实践（必做最小闭环） | 可选扩展（不超时再做） | 重点风险提示 |
|---|---|---|---|---|
| Day 1 | Qt 客户端 | QThread+Worker 后台任务 → QueuedConnection → 自定义 `QAbstractTableModel` + `QTableView` → 验证 UI 响应与优雅退出 | 逐条刷新 vs `QTimer` 批量刷新对比 | Windows 无 Qt，建议直接用 WSL2 `qt6-base-dev` + WSLg |
| Day 2 | 机器人软件 | ROS 2 C++ 2 节点通信（发布模拟传感器消息 + 订阅统计），CLI 观察与调频 | 增加至 3 节点并使用多种标准消息 | Ubuntu 26.04 对应 **ROS 2 Lyrical**，优先装 `ros-base` 或用 Docker |
| Day 3 | 机器人性能 | 基于 Day 2 完成 2 个可重复实验（如高频积压 + 单/多线程 Executor 与 CallbackGroup 对比） | QoS Reliability/Depth 差异对比 | 多线程 Executor 需显式配置 `Reentrant` 或不同 `MutuallyExclusive` 回调组 |
| Day 4 | 音视频基础 | FFmpeg C API 解封装 + 解码本地测试视频，输出帧序号/PTS/DTS/像素格式/耗时，正确 drain 与释放 | 导出几帧 PPM 图像 | WSL apt 为 **FFmpeg 8.0.1**，需以本机头文件为准，勿照抄旧教程 |
| Day 5 | 音视频流水线 | 2 线程 + 有界 `PacketQueue`（Demux → Queue → Decode）+ 背压/队列容量/优雅退出实验 | 拆出第 3 线程与 `FrameQueue`；单/多线程吞吐对比 | 重点控制 `AVPacket`/`AVFrame` 所有权与 EOF 排空逻辑 |
| Day 6 | Linux 嵌入式 | PTY 虚拟串口 + 模拟设备周期发帧 + C++ `termios` 服务读取解析 + 断连/超时观测 | UDS 状态查询接口；ARM64 交叉编译 + QEMU 验证 | WSL `/mnt/c` 下注意 I/O 性能与 UDS 路径放在 `/tmp` |
| Day 7 | 综合复盘 | 选一个最需决策验证的方向做 90m 补充实验 + 60m 完成四方向对比与决策 | Agent 工程结合点梳理（认知级） | 结束后确定下一阶段唯一主线，不再继续发散试错 |

## 方向评价体系（Day 7 使用）

| 评价维度 | 权重 |
|---|---:|
| 有效岗位数量及学历匹配程度 | 30% |
| 个人兴趣与实际实践体验 | 20% |
| 暑期实习前的学习可行性 | 20% |
| 长期垂直深耕与技术迁移价值 | 20% |
| 现有实践资源与条件 | 10% |

> 若某方向存在学历或硬件资源的硬性门槛，单独标注，不以加权总分掩盖。

## 执行纪律

1. 先解释原理与系统层级，再动手写代码；复用到已有 Linux/C++/Reactor/多线程认知。
2. 每个 Demo 至少包含一个可观察、修改、对比的实验。
3. 冻结 `Netlib` 和 `Tiny_KV`，不强行复用或扩展。
4. 涉及 `sudo`、系统安装、大文件下载或删除前先确认。
5. 如实记录实验现象与阻塞点，不编造数据，不把仿真等同于真实硬件联调。
