## 1. 工程骨架与纯帧协议模块（25 分钟）

- [x] 1.1 创建 `day06-embedded-linux/CMakeLists.txt` 与 `README.md`，配置 `-Wall -Wextra -Wpedantic`，构建输出指向 `~/embedded_builds/day06/`
- [x] 1.2 实现 `src/unique_fd.hpp`（POSIX `fd` RAII 封装）与 `src/frame_parser.hpp`（NMEA 风格帧编码、XOR 校验、增量缓冲拆帧与状态快照格式）
- [x] 1.3 实现 `src/protocol_selftest.cpp`（覆盖正常帧、逐字节半包、多帧粘包、坏校验、垃圾前缀重同步与超长脏行保护）

## 2. 虚拟设备模拟器与设备管理服务（55 分钟）

- [x] 2.1 实现 `src/virtual_device_sim.cpp`：打开 `/dev/ptmx`、设置 Raw `termios`、打印并可选写入 `/tmp/day06_sim.pts`、支持 `--rate-hz`、`--inject-faults`（半包/粘包/坏校验）及 `--freeze-after-ms` / `--resume-after-ms`
- [x] 2.2 实现 `src/device_manager_svc.cpp`：非阻塞 Raw 模式打开 `/dev/pts/N`，以单线程 `epoll` 同时驱动串口、`timerfd` 看门狗与 `/tmp` UDS 监听，处理 `ONLINE`/`TIMEOUT`/`DISCONNECTED` 状态跃迁与 `EPOLLHUP` 防忙等移除
- [x] 2.3 实现 `src/devctl.cpp`：连接 `/tmp/day06_devmgr.sock` 发送 `STATUS\n` 并打印服务返回的实时遥测与统计信息
- [x] 2.4 在 WSL2 编译全部 4 个目标，确保零警告并通过 `protocol_selftest`

## 3. 实验脚本与可观察对比实验（45 分钟）

- [x] 3.1 编写 `scripts/run_experiments.sh`（一键复现实验 A/B/C）与 `scripts/cross_verify_arm64.sh`（实验 D：ARM64 交叉编译、`file`/`readelf` 检查与 `qemu-aarch64` 运行验证）
- [x] 3.2 执行实验 A（正常 + 故障注入拆包/粘包/坏帧），验证零丢合法帧且准确过滤坏校验帧
- [x] 3.3 执行实验 B（静默冻结触发 `TIMEOUT → ONLINE` 恢复 + 强杀模拟器触发 `EPOLLHUP → DISCONNECTED`），核验状态跃迁时延与零 CPU 空转
- [x] 3.4 执行实验 C（运行中通过 `devctl` 查询 UDS 实时状态）与实验 D（ARM64 交叉编译 + `qemu-aarch64` 跑通）

## 4. 复盘记录与归档收尾（25 分钟）

- [x] 4.1 与用户确认 Day 6 真实体验、硬件边界认知与嵌入式应用层兴趣度
- [x] 4.2 编写 `notes/daily/day06.md`，补充 `notes/technology-map.md` Day 6 嵌入式广度卡片，更新 `PROGRESS.md`
- [x] 4.3 归档 OpenSpec 变更 `day06-embedded-device-service` 并提交推送至 GitHub
