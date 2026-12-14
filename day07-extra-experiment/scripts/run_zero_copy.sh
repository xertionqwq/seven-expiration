#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WS_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_ROOT="${HOME}/ros2_builds/day07"

set +u
source /opt/ros/lyrical/setup.bash
set -u

export FASTDDS_BUILTIN_TRANSPORTS=LARGE_DATA

if [[ ! -x "${BUILD_ROOT}/install/robot_day7_exp/lib/robot_day7_exp/intra_zero_copy_bench" ]]; then
  echo ">>> Building robot_day7_exp into ${BUILD_ROOT}..."
  mkdir -p "${BUILD_ROOT}"
  colcon --log-base "${BUILD_ROOT}/log" build \
    --base-paths "${WS_DIR}/src" \
    --build-base "${BUILD_ROOT}/build" \
    --install-base "${BUILD_ROOT}/install" \
    --cmake-args -DCMAKE_BUILD_TYPE=Release
fi

set +u
source "${BUILD_ROOT}/install/setup.bash"
set -u

echo ""
echo ">>> [EXP A1] Normal DDS copy path (intra_process=false, 4 MiB x 100 @ 50 Hz)"
ros2 run robot_day7_exp intra_zero_copy_bench --mode dds --payload-mb 4 --count 100 --rate-hz 50

echo ">>> [EXP A2] Intra-Process Zero-Copy path (intra_process=true + unique_ptr, 4 MiB x 100 @ 50 Hz)"
ros2 run robot_day7_exp intra_zero_copy_bench --mode zero_copy --payload-mb 4 --count 100 --rate-hz 50
