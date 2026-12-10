# ros2-comm-perf-lab Specification

## Purpose

提供基于 ROS 2 C++ 的可配置高频通信压测、QoS 深度与可靠性对比、以及单/多线程 Executor 与 CallbackGroup 回调隔离观测能力，用于纯软件环境下验证机器人中间件层的性能与调度问题。

## Requirements

### Requirement: Configurable high-rate and variable-payload publisher
The system SHALL provide a configurable ROS 2 publisher node that publishes timestamped, sequentially numbered binary messages on `/perf/data` at a configurable frequency and payload size, with configurable QoS reliability and history depth, plus an optional high-rate `/perf/fast_tick` stream.

#### Scenario: Publish high-rate messages with custom payload size
- **WHEN** the publisher starts with `rate_hz:=1000.0` and `payload_bytes:=1024`
- **THEN** it publishes sequential `sensor_msgs/msg/CompressedImage` messages whose `header.stamp` records send time, whose first 8 data bytes encode a monotonically increasing `uint64_t` sequence number, and whose payload length equals `1024` bytes

#### Scenario: Enable concurrent fast-tick stream for scheduling experiments
- **WHEN** the publisher starts with `enable_fast_tick:=true` and `fast_rate_hz:=50.0`
- **THEN** it publishes `/perf/fast_tick` at approximately 50 Hz concurrently alongside `/perf/data`

### Requirement: Metrics-reporting subscriber with sequence gap and latency statistics
The system SHALL provide a subscriber node that receives `/perf/data` (and optionally `/perf/fast_tick`), simulates configurable callback processing time (`work_ms`), detects dropped or overwritten messages via sequence gaps, and prints per-second structured metrics including receive rate, lost count, and avg/P99/max latency.

#### Scenario: Observe throughput and latency across publish rates
- **WHEN** the publisher runs at 10 Hz, 100 Hz, and 1000 Hz while the subscriber runs with `work_ms:=0`
- **THEN** the subscriber prints once per second the actual `recv/s`, cumulative and interval `lost` count, and end-to-end `lat_avg`, `lat_p99`, and `lat_max` in milliseconds

### Requirement: Configurable QoS behavior and incompatibility observation
The system SHALL support configuring `reliability` (`reliable` or `best_effort`) and `depth` (`KeepLast(depth)`) independently on both publisher and subscriber so slow-consumer queue depth trade-offs and QoS incompatibility can be observed.

#### Scenario: Compare small vs large KeepLast depth under slow consumer
- **WHEN** the publisher emits `/perf/data` at 100 Hz and the subscriber simulates `work_ms:=40` under `depth:=1` versus `depth:=100`
- **THEN** `depth:=1` drops older frames while keeping end-to-end latency bounded near one processing cycle, whereas `depth:=100` queues frames and exhibits visibly growing end-to-end latency before saturating

#### Scenario: Verify incompatible QoS pairing fails to match
- **WHEN** the publisher uses `reliability:=best_effort` and the subscriber uses `reliability:=reliable`
- **THEN** DDS refuses to match the endpoints and the subscriber reports `recv/s=0` while `ros2 topic info -v /perf/data` exposes the QoS mismatch

### Requirement: Executor and CallbackGroup scheduling modes
The system SHALL support selecting `executor_mode` among `single`, `multi_default`, and `multi_isolated` on the subscriber node to compare callback starvation and parallel isolation when a slow `/perf/data` callback coexists with a 50 Hz `/perf/fast_tick` callback.

#### Scenario: Starvation under SingleThreadedExecutor and MultiThreadedExecutor with default group
- **WHEN** `/perf/fast_tick` arrives at 50 Hz (20 ms period) while `/perf/data` runs with `work_ms:=80` under `executor_mode:=single` or `executor_mode:=multi_default`
- **THEN** the fast callback experiences periodic starvation with `fast_gap_max` rising to roughly 80 ms or higher

#### Scenario: Isolation under MultiThreadedExecutor with separate CallbackGroups
- **WHEN** the same workload runs under `executor_mode:=multi_isolated`
- **THEN** `/perf/fast_tick` and `/perf/data` execute in separate `MutuallyExclusive` callback groups across distinct worker threads (verifiable via logged thread IDs) and `fast_gap_max` recovers to near the 20 ms period
