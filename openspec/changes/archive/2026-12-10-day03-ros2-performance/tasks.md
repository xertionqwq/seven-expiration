# Tasks

## 1. 工程骨架与编译基线（约 15 分钟）

- [x] 1.1 创建 `day03-ros2-performance/src/robot_perf_demo/` 包目录、`package.xml` 和现代 CMake `CMakeLists.txt`（使用 `target_link_libraries` + `-Wall -Wextra -Wpedantic`），确认包结构完整
- [x] 1.2 编写 `day03-ros2-performance/README.md`，记录环境设置（`FASTDDS_BUILTIN_TRANSPORTS=LARGE_DATA`）、外置构建命令（`~/ros2_builds/day03`）以及实验 A/B/C 的一键可复制命令，验证文档命令与实现参数完全一致

## 2. 核心节点实现与冒烟验证（约 45 分钟）

- [x] 2.1 实现 `perf_publisher_node.cpp`（参数化 `rate_hz`、`payload_bytes`、`reliability`、`depth`、`enable_fast_tick`、`fast_rate_hz`，使用 `sensor_msgs/msg/CompressedImage` 写入 `header.stamp` 与 8 字节小端 `seq`），并使用 `colcon --log-base ~/ros2_builds/day03/log build` 编译零告警通过
- [x] 2.2 实现 `perf_subscriber_node.cpp`（支持 `reliability`、`depth`、`work_ms`、`enable_fast_tick`、`executor_mode`=`single`/`multi_default`/`multi_isolated`，在锁外计算每秒 `recv/s`、`lost`、`lat_avg/p99/max`、`fast_gap_max` 与执行线程 ID），编译零告警通过
- [x] 2.3 在 WSL2 下启动发布端与订阅端做 5 秒冒烟验证，确认端到端连通、序号连续无丢包且 Ctrl+C 优雅退出

## 3. 可重复性能与调度对比实验（约 60 分钟，由用户实操观察）

- [x] 3.1 **实验 A（高频与大包压测）**：依次运行 `10 Hz`、`100 Hz`、`1000 Hz`（1 KB）及 `100 Hz + 256 KB` 负载，记录实测 `recv/s`、`lost`、`lat_avg/p99/max`
- [x] 3.2 **实验 B（慢消费 QoS 与兼容）**：发布 `100 Hz`、订阅 `work_ms:=40`，对比 `depth:=1` 与 `depth:=100` 及 `reliable`/`best_effort` 实测数据；再验证 `Pub=best_effort` + `Sub=reliable` 建链不兼容现象（`recv/s=0`）
- [x] 3.3 **实验 C（Executor 与 CallbackGroup 隔离）**：开启 50 Hz `/perf/fast_tick` + 10 Hz `/perf/data`（`work_ms:=80`），依次运行 `single`、`multi_default`、`multi_isolated`，验证 `fast_gap_max` 饥饿与恢复以及独立回调组多线程 ID 证据

## 4. 复盘记录与归档（约 30 分钟）

- [x] 4.1 收集用户对纯软件机器人系统实验的真实体验与难度反馈，撰写 `notes/daily/day03.md`，并在 `notes/technology-map.md` 追加 Day 3 机器人中间件/实时系统广度卡片
- [x] 4.2 更新 `PROGRESS.md`，校验所有文档与实验记录无误

## Workflow follow-up

- 用户确认收尾后，执行 `openspec archive day03-ros2-performance` 归档变更并同步主规范。
- 提交并推送至 `origin/main`。
