# ROS 2 通信性能与回调调度怎么管？ {#day03-ros2-perf}

ROS 2 通信是否低延迟、不卡死，取决于**两道独立闸门**。链路层由 QoS 决定丢帧还是积压，节点内由 Executor 与 CallbackGroup 决定快慢回调是否互卡。

- `KeepLast(depth)` 控制环形队列深度，慢消费时小深度保实时，大深度攒延迟。
- `Reliable` 追求送达而 `Best Effort` 追求最新，且发布端弱于订阅端会直接建链失败。
- `MultiThreadedExecutor` 默认把所有回调塞进同一互斥组，不拆分 `CallbackGroup` 照样串行饥饿。
- 类比 `Netlib`：QoS 管的是读写缓冲区与传输策略，Executor 管的是事件循环线程模型。

@answer scope="Day 3 · ROS 2 Lyrical · WSL2 `LARGE_DATA` 环境"
@meta locale=zh-CN style=clean
@source ros2-qos title="ROS 2 官方文档：About Quality of Service settings" url=https://docs.ros.org/en/rolling/Concepts/Intermediate/About-Quality-of-Service-Settings.html
@source ros2-exec title="ROS 2 官方文档：Executors and Callback Groups" url=https://docs.ros.org/en/rolling/Concepts/Intermediate/About-Executors.html
@source rclcpp-headers title="本机 WSL2 rclcpp 32.0.4 头文件核验（qos.hpp / callback_group.hpp / multi_threaded_executor.hpp）"

## 一条消息从发布到回调经过哪两道闸门？ {#two-gates}

@architecture id=perf-pipeline title="ROS 2 通信与回调调度两层模型"
| role frontend | 发送端 |
| role messagebus | DDS 通信合同层（QoS） |
| role backend | 节点调度层（Executor 与回调组） |
| role external | 业务回调执行 |
| pub | 高频发布节点 | frontend |
| dds_q | DDS 队列与 QoS | messagebus | source:ros2-qos |
| exec | Executor 线程池 | backend | source:ros2-exec |
| grp_fast | 快回调互斥组 | backend | source:rclcpp-headers |
| grp_slow | 慢回调互斥组 | backend | source:rclcpp-headers |
| cb_fast | 50Hz 控制回调 | external |
| cb_slow | 80ms 感知回调 | external |
| pub > dds_q | 序列化与发送 |
| dds_q > exec | 就绪唤醒 |
| exec > grp_fast | 取走快任务 | emphasis |
| exec > grp_slow | 取走慢任务 |
| grp_fast > cb_fast | 线程 A 执行 | emphasis |
| grp_slow > cb_slow | 线程 B 执行 |

@steps id=pipeline-steps
| s1 | 高频发布节点 | 按设定频率和字节数发出带时间戳与序号的标准消息。 | perf-pipeline | pub |
| s2 | DDS 队列与 QoS | 先校验双端策略是否兼容，再按 `Reliability` 与 `KeepLast(depth)` 决定保留或覆盖旧帧。 | perf-pipeline | dds_q |
| s3 | Executor 线程池 | 类似 `Netlib` 的事件循环，阻塞等待就绪事件，再把回调派发给空闲工作线程。 | perf-pipeline | exec |
| s4 | 快回调互斥组 | 独立 `MutuallyExclusive` 锁域保护高频控制流，不和耗时任务争抢同一把执行许可。 | perf-pipeline | grp_fast |
| s5 | 慢回调互斥组 | 耗时 80 ms 的模拟计算被关在独立回调组里，占用工作线程 B 但不阻塞线程 A。 | perf-pipeline | grp_slow |

## 慢消费者遇到 QoS：丢旧帧还是攒延迟？ {#qos-tradeoff}

| 策略项 | 取值对比 | 慢消费下的结果 |
| --- | --- | --- |
| `History` 深度 | `KeepLast(1)` vs `KeepLast(100)` | 深度 1 丢旧帧保低延迟 {good:实时优先}；深度 100 队列越攒越长，延迟飙升 {bad:积压雪崩} |
| `Reliability` | `Best Effort` vs `Reliable` | `Best Effort` 丢包不重传 {good:适合高频传感器}；`Reliable` 重传保送达 {caution:适合关键指令} |
| 双端匹配规则 | 发布端 vs 订阅端 | 发布 `Best Effort` + 订阅 `Reliable` 无法建链，接收数为 0 {bad:静默失联} |

@callout level=warning title="WSL2 本地实验的诚实边界"
| 本机 WSL2 为绕过镜像多网卡问题启用了 `FASTDDS_BUILTIN_TRANSPORTS=LARGE_DATA`，数据面走本地 TCPv4 或共享内存。 |
| 这种可靠回环信道不会产生真实 Wi-Fi 丢包，所以实验 B 重点观察队列深度覆盖与兼容性，不强行编造丢包结论。 |

## 为什么开了多线程 Executor 还是会卡死？ {#executor-trap}

同一个 `Node` 默认只自带一个 `MutuallyExclusive` 回调组。[](source:ros2-exec) 如果不显式新建并绑定第二个回调组，多线程 `Executor` 在派发时仍会锁住整组，快回调必须等慢回调跑完。

| 调度模式 | 线程与分组配置 | 快回调预期表现（期望间隔 20 ms） |
| --- | --- | --- |
| `SingleThreadedExecutor` | 1 条线程 + 默认组 | 被 80 ms 慢回调拖死，最大间隔跳到约 80 ms 附近 {bad:严重饥饿} |
| `MultiThreadedExecutor`（默认组） | 4 条线程 + 1 个默认互斥组 | 虽有多线程仍串行排队，最大间隔照样约 80 ms {bad:经典踩坑} |
| `MultiThreadedExecutor`（双组隔离） | 4 条线程 + 快/慢独立互斥组 | 快慢并行落到不同线程，快回调稳守约 20 ms {good:彻底隔离} |

@facts
| `MutuallyExclusive` | 组内任意时刻最多 1 条回调在跑，适合保护有共享状态的同组逻辑 |
| `Reentrant` | 同一回调自己就能被多线程同时重入，要求回调代码完全线程安全 |
| 同进程零拷贝与 SHM | 同进程传 `unique_ptr` 免序列化，跨进程靠共享内存绕开大包反复拷贝 |

## Day 3 需要亲手验证的三个实验 {#day3-checklist}

- [ ] **实验 A（高频与大包压测）**：对比 `10 Hz`、`100 Hz`、`1000 Hz` 及大包负载下的吞吐、序号跳变和 Avg / P99 / Max 延迟。
- [ ] **实验 B（慢消费 QoS 与兼容）**：订阅端模拟 40 ms 阻塞，对比 `KeepLast(1)` 与 `KeepLast(100)`，再验证 `BestEffort` 发给 `Reliable` 静默失联。
- [ ] **实验 C（Executor 回调隔离）**：保持 50 Hz 快流与 80 ms 慢流并发，依次切换 `single`、`multi_default`、`multi_isolated` 对比饥饿与恢复。
