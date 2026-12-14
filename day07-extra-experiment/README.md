# Day 7 补充实验：ROS 2 进程内零拷贝 & 弱网 `tc netem` 真实丢包 QoS 对照

本实验专攻 Day 3 留下的两个核心决策问号：
1. **实验 A（零 `sudo`）**：在同一进程中对比 **普通 DDS 序列化传输** vs **ROS 2 进程内零拷贝（`use_intra_process_comms(true)` + `std::unique_ptr` 移交）** 在 `4 MiB` 大帧（模拟相机/点云）下的指针地址、端到端延迟与 CPU 消耗。
2. **实验 B（需 `sudo`，退出自动清理）**：用两个临时隔离的 Linux Network Namespace（`day7_pub` ↔ `day7_sub` + `veth` 虚拟网线）屏蔽 WSL2 多网卡镜像干扰，强制 Fast DDS 走纯 `UDPv4`，并用 `tc netem` 注入 **真实 20% 内核级 UDP 丢包 + 5 ms 延迟**，直观对比 `Best Effort` 与 `Reliable` 的真实行为差异。

## 运行方式（WSL2）

```bash
# 实验 A：进程内零拷贝 vs 普通 DDS 拷贝（无需 sudo，约 10 秒）
bash /mnt/c/Users/xertion/Desktop/expiration/day07-extra-experiment/scripts/run_zero_copy.sh

# 实验 B：弱网 20% 丢包下 Best Effort vs Reliable（需要 sudo 创建临时 netns/veth/tc，脚本退出自动清理）
sudo bash /mnt/c/Users/xertion/Desktop/expiration/day07-extra-experiment/scripts/run_netem_qos.sh
```
