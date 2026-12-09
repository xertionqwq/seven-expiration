# Day 2 ROS 2 核心架构与多节点通信图解 {#day02-ros2-concepts}

ROS 2 不是传统操作系统，而是跑在 Linux 之上的**去中心化分布式通信中间件**，把机器人软件拆成独立节点进程。

- 传感器、定位、规划与控制拆为独立 `Node`，单模块异常不会直接拖垮整台机器人。
- 节点只面向 `Topic` 名字收发强类型 `Message`，无需硬编码对端 IP 与端口。
- 底层靠 `RMW` 接口对接 `DDS`（本机默认 `Fast DDS`），自动完成节点发现、序列化与传输控制。

@answer scope="Day 2 ROS 2 Lyrical · WSL2 Ubuntu 26.04 · C++ 多节点"
@meta locale=zh-CN

## ROS 2 在机器人软件栈中处于哪一层？ {#ros2-stack}

上层业务代码只调用 `rclcpp`，底层发现协议、序列化和跨进程传输由 `RMW` 与 `DDS` 托管。

@architecture id=ros2-layers title="ROS 2 分层架构与 Day 2 节点拓扑"
| role frontend | 机器人功能节点 |
| role backend | ROS 2 客户端与抽象层 |
| role messagebus | DDS 通信中间件 |
| role external | Linux 传输底层 |
| imu | IMU 模拟发布节点 | frontend |
| odom | 里程计模拟发布节点 | frontend |
| monitor | 传感器监控订阅节点 | frontend |
| rclcpp | rclcpp 客户端库 | backend |
| rmw | RMW 抽象接口 | backend |
| dds | Fast DDS 中间件 | messagebus |
| os | Linux UDP 与共享内存 | external |
| imu > rclcpp | 发布 /sim/imu | emphasis |
| odom > rclcpp | 发布 /sim/odom |
| rclcpp > monitor | 触发订阅回调 |
| rclcpp > rmw | 统一 C 接口 |
| rmw > dds | 序列化与 QoS | emphasis |
| dds > os | 本地与网络收发 |

@steps id=stack-steps
| st-imu | IMU 模拟发布节点 | 独立 C++ 进程，按可配置频率往 `/sim/imu` 发标准消息 `sensor_msgs/msg/Imu`。 | ros2-layers | imu |
| st-odom | 里程计模拟发布节点 | 独立 C++ 进程，按低频往 `/sim/odom` 发标准消息 `nav_msgs/msg/Odometry`。 | ros2-layers | odom |
| st-mon | 传感器监控订阅节点 | 同时订阅双话题，统计实测频率与消息头延迟，改发布者频率无需重启它。 | ros2-layers | monitor |
| st-rmw | RMW 抽象接口 | 隔离上层代码与底层通信库，不改源码即可切换 `Fast DDS`、`Cyclone DDS` 或 `Zenoh`。 | ros2-layers | rmw |
| st-dds | Fast DDS 中间件 | 去中心化自动发现同域节点，按 `QoS` 策略选共享内存或 UDP 投递数据。 | ros2-layers | dds |

## Topic、Service、Action 三种通信怎么选？ {#comm-modes}

ROS 2 提供三种高层通信原语，Day 2 聚焦 `Topic` 发布订阅，另外两种先建立认知边界。

| 通信模式 | 交互模型与直觉 | 典型机器人场景 |
| --- | --- | --- |
| `Topic` | 单向异步发布订阅，多对多解耦广播 {good:Day 2 实践} | IMU、雷达、里程计等持续传感器数据流 |
| `Service` | 请求-响应问答模型，类似 RPC | 开关传感器、触发标定、查询或重置状态 |
| `Action` | 长耗时任务：下发目标、进度反馈、可中途取消 | 导航去目标点、机械臂规划并执行轨迹 |

## 从 C++ 源码到可运行节点：ament_cmake 与 colcon {#build-flow}

ROS 2 功能包本质是带元信息清单的 CMake 工程，由外层总管工具 `colcon` 统一调度编译。

@workflow id=ros2-build title="ROS 2 C++ 包构建与观测流程"
| lane pkg | 功能包清单 |
| lane compile | colcon 构建 |
| lane run | 环境加载与观测 |
| manifest | package.xml 与 CMakeLists.txt | external | pkg |
| colcon | colcon build 调用 ament_cmake | backend | compile |
| setup | source install/setup.bash | backend | run |
| cli | ros2 run 与 CLI 工具观测 | frontend | run |
| manifest > colcon | 声明依赖与目标 |
| colcon > setup | 产出可执行文件 |
| setup > cli | 注册功能包路径 | emphasis |

@steps id=build-steps
| st-manifest | package.xml 与 CMakeLists.txt | `package.xml` 写包名与依赖清单，`CMakeLists.txt` 用 `ament_cmake` 宏编译并安装目标。 | ros2-build | manifest |
| st-colcon | colcon build 调用 ament_cmake | `colcon` 按依赖拓扑依次调各包 CMake；构建目录放 `/tmp` 可避开 WSL 跨盘慢 I/O。 | ros2-build | colcon |
| st-setup | source install/setup.bash | 把新编译的包路径注入当前终端环境变量，随后 `ros2 run` 才能按包名找到节点。 | ros2-build | setup |
| st-cli | ros2 run 与 CLI 工具观测 | 用 `ros2 node list`、`ros2 topic hz` 与 `ros2 topic info -v` 实时检查拓扑和 QoS。 | ros2-build | cli |

## ROS 2 与你已有的 Linux 网络编程如何对应？ {#netlib-map}

ROS 2 底层依然是事件循环与网络/进程间通信，区别在于把发现、序列化与传输策略标准化。

| 核心能力 | ROS 2 (`rclcpp` + `DDS`) | Linux / Netlib 已有经验 |
| --- | --- | --- |
| 节点发现 | DDS 自动发现同域节点 {good:去中心化} | 手动约定服务端 IP 与监听端口 |
| 消息契约 | `.msg` 文件自动生成强类型 C++ 结构体 | 手写文本/RESP 解析与 `Buffer` 编解码 |
| 事件循环 | `rclcpp::spin(node)` 分派定时器与回调 | `EventLoop::loop()` 分派 timerfd 与通道 |
| 传输策略 | `QoS` 声明可靠度与历史队列深度 | 手动选 TCP/UDP 并配置 Socket 缓冲 |

## Day 2 动手前的对齐清单 {#day2-checklist}

确认以下四点后，我们按 OpenSpec 清单在 WSL2 构建 `robot_sensor_demo` 并跑通实验。

- [ ] 区分 `Node`（逻辑进程单元）、`Topic`（命名数据通道）与 `Message`（强类型数据结构）。
- [ ] 理解 `RMW` 为何存在：解耦业务代码与底层 `DDS` 供应商。
- [ ] 区分 `Topic`（持续流）、`Service`（短问答）与 `Action`（可取消长任务）。
- [ ] 审阅 `openspec/changes/day02-ros2-multi-node/` 方案，确认范围精简后再开工写代码。
