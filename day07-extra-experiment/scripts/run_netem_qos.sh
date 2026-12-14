#!/usr/bin/env bash
set -euo pipefail

if [[ "${EUID}" -ne 0 ]]; then
  echo "ERROR: Please run with sudo: sudo bash $0" >&2
  exit 1
fi

REAL_USER="${SUDO_USER:-$USER}"
REAL_HOME="$(eval echo "~${REAL_USER}")"
DAY3_INSTALL="${REAL_HOME}/ros2_builds/day03/install"

if [[ ! -f "${DAY3_INSTALL}/setup.bash" ]]; then
  echo "ERROR: Day 3 ROS 2 build not found at ${DAY3_INSTALL}" >&2
  exit 1
fi

NS_PUB="day7_pub"
NS_SUB="day7_sub"

cleanup() {
  ip netns del "${NS_PUB}" 2>/dev/null || true
  ip netns del "${NS_SUB}" 2>/dev/null || true
}
trap cleanup EXIT INT TERM

cleanup

echo "============================================================"
echo "[EXP B] Isolated veth + tc netem (20% UDP loss + 5ms delay)"
echo "        Fast DDS pure UDPv4: Best Effort vs Reliable"
echo "============================================================"

# 1. 创建两个完全隔离的临时网络命名空间 + 虚拟网线（不触碰宿主机网卡）
ip netns add "${NS_PUB}"
ip netns add "${NS_SUB}"
ip link add veth_pub type veth peer name veth_sub
ip link set veth_pub netns "${NS_PUB}"
ip link set veth_sub netns "${NS_SUB}"

ip netns exec "${NS_PUB}" ip link set lo up
ip netns exec "${NS_PUB}" ip addr add 10.99.0.1/24 dev veth_pub
ip netns exec "${NS_PUB}" ip link set veth_pub up
ip netns exec "${NS_PUB}" ip route add 224.0.0.0/4 dev veth_pub

ip netns exec "${NS_SUB}" ip link set lo up
ip netns exec "${NS_SUB}" ip addr add 10.99.0.2/24 dev veth_sub
ip netns exec "${NS_SUB}" ip link set veth_sub up
ip netns exec "${NS_SUB}" ip route add 224.0.0.0/4 dev veth_sub

run_case() {
  local label="$1"
  local rel="$2"
  local depth="$3"

  echo ""
  echo "------------------------------------------------------------"
  echo ">>> [${label}] reliability=${rel} depth=${depth} (50Hz, 512B UDP)"
  echo "    Phase 1 (0~2.5s): 5ms delay, 0% loss (DDS discovery + baseline)"
  echo "    Phase 2 (2.5~9.5s): 5ms delay, 20% random UDP packet loss"
  echo "------------------------------------------------------------"

  ip netns exec "${NS_PUB}" tc qdisc replace dev veth_pub root netem delay 5ms
  ip netns exec "${NS_SUB}" tc qdisc replace dev veth_sub root netem delay 5ms

  ip netns exec "${NS_SUB}" bash -c "
    set +u
    source /opt/ros/lyrical/setup.bash
    source '${DAY3_INSTALL}/setup.bash'
    export FASTDDS_BUILTIN_TRANSPORTS=UDPv4
    export ROS_DOMAIN_ID=77
    exec timeout 10s ros2 run robot_perf_demo perf_subscriber_node \
      --ros-args -p reliability:=${rel} -p depth:=${depth}
  " &
  local sub_pid=$!

  sleep 0.5
  ip netns exec "${NS_PUB}" bash -c "
    set +u
    source /opt/ros/lyrical/setup.bash
    source '${DAY3_INSTALL}/setup.bash'
    export FASTDDS_BUILTIN_TRANSPORTS=UDPv4
    export ROS_DOMAIN_ID=77
    exec timeout 9s ros2 run robot_perf_demo perf_publisher_node \
      --ros-args -p rate_hz:=50.0 -p payload_bytes:=512 -p reliability:=${rel} -p depth:=${depth}
  " >/dev/null 2>&1 &
  local pub_pid=$!

  sleep 2.5
  echo ">>> [t=2.5s] Injecting tc netem: delay 5ms loss 20% on veth_pub!"
  ip netns exec "${NS_PUB}" tc qdisc change dev veth_pub root netem delay 5ms loss 20%

  wait "${pub_pid}" 2>/dev/null || true
  wait "${sub_pid}" 2>/dev/null || true
}

run_case "B1: Best Effort under 20% UDP loss" "best_effort" 10
run_case "B2: Reliable under 20% UDP loss" "reliable" 50

echo ""
echo "[EXP B] DONE (temporary namespaces day7_pub/day7_sub cleaned up automatically)"
