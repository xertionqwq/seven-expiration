#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SRC_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_DIR="${HOME}/embedded_builds/day06"

ensure_build() {
  if [[ ! -x "${BUILD_DIR}/device_manager_svc" ]]; then
    echo ">>> Building day06-embedded-linux into ${BUILD_DIR}..."
    cmake -S "${SRC_DIR}" -B "${BUILD_DIR}" -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build "${BUILD_DIR}"
  fi
}

wait_for_file() {
  local path="$1"
  local tries=0
  while [[ ! -s "${path}" && ${tries} -lt 50 ]]; do
    sleep 0.05
    tries=$((tries + 1))
  done
  if [[ ! -s "${path}" ]]; then
    echo "ERROR: timed out waiting for ${path}" >&2
    return 1
  fi
}

run_exp_A() {
  echo "============================================================"
  echo "[EXP A] Fragmented + Sticky + Bad Checksum + Garbage Prefix"
  echo "============================================================"
  local pts_file="/tmp/day06_expA.pts"
  local sock_file="/tmp/day06_expA.sock"
  rm -f "${pts_file}" "${sock_file}"

  "${BUILD_DIR}/virtual_device_sim" \
    --rate-hz 10 --count 30 --inject-faults \
    --start-delay-ms 700 --pts-file "${pts_file}" &
  local sim_pid=$!

  wait_for_file "${pts_file}"
  "${BUILD_DIR}/device_manager_svc" \
    --pts-file "${pts_file}" --sock "${sock_file}" \
    --timeout-ms 2000 --exit-on-disconnect

  wait "${sim_pid}" || true
  rm -f "${pts_file}" "${sock_file}"
  echo ""
}

run_exp_B1() {
  echo "============================================================"
  echo "[EXP B1 + C] Silent Freeze Timeout -> Recovery + UDS Queries"
  echo "============================================================"
  local pts_file="/tmp/day06_expB1.pts"
  local sock_file="/tmp/day06_expB1.sock"
  rm -f "${pts_file}" "${sock_file}"

  "${BUILD_DIR}/virtual_device_sim" \
    --rate-hz 5 --start-delay-ms 600 \
    --freeze-after-ms 1500 --freeze-duration-ms 3000 \
    --pts-file "${pts_file}" &
  local sim_pid=$!

  wait_for_file "${pts_file}"
  "${BUILD_DIR}/device_manager_svc" \
    --pts-file "${pts_file}" --sock "${sock_file}" \
    --timeout-ms 1500 --run-ms 7000 &
  local svc_pid=$!

  sleep 1.4
  echo ">>> [EXP C Query #1 @ ONLINE] devctl STATUS:"
  "${BUILD_DIR}/devctl" --sock "${sock_file}" --cmd STATUS

  sleep 2.8
  echo ">>> [EXP C Query #2 @ FREEZE/TIMEOUT] devctl STATUS:"
  "${BUILD_DIR}/devctl" --sock "${sock_file}" --cmd STATUS

  sleep 2.1
  echo ">>> [EXP C Query #3 @ RECOVERED ONLINE] devctl STATUS:"
  "${BUILD_DIR}/devctl" --sock "${sock_file}" --cmd STATUS

  wait "${svc_pid}" || true
  kill -TERM "${sim_pid}" 2>/dev/null || true
  wait "${sim_pid}" 2>/dev/null || true
  rm -f "${pts_file}" "${sock_file}"
  echo ""
}

run_exp_B2() {
  echo "============================================================"
  echo "[EXP B2] Abrupt Simulator Crash -> EPOLLHUP/EIO + Zero Spin"
  echo "============================================================"
  local pts_file="/tmp/day06_expB2.pts"
  local sock_file="/tmp/day06_expB2.sock"
  rm -f "${pts_file}" "${sock_file}"

  "${BUILD_DIR}/virtual_device_sim" \
    --rate-hz 10 --start-delay-ms 400 \
    --pts-file "${pts_file}" &
  local sim_pid=$!

  wait_for_file "${pts_file}"
  "${BUILD_DIR}/device_manager_svc" \
    --pts-file "${pts_file}" --sock "${sock_file}" \
    --timeout-ms 2000 --run-ms 5200 &
  local svc_pid=$!

  sleep 1.4
  echo ">>> Killing virtual_device_sim (SIGKILL, pid=${sim_pid}) to simulate sudden disconnect..."
  kill -9 "${sim_pid}" 2>/dev/null || true
  wait "${sim_pid}" 2>/dev/null || true

  sleep 0.6
  echo ">>> [EXP C Query @ DISCONNECTED] devctl STATUS:"
  "${BUILD_DIR}/devctl" --sock "${sock_file}" --cmd STATUS

  wait "${svc_pid}" || true
  rm -f "${pts_file}" "${sock_file}"
  echo ""
}

ensure_build

TARGET="${1:-all}"
case "${TARGET}" in
  A)   run_exp_A ;;
  B1)  run_exp_B1 ;;
  B2)  run_exp_B2 ;;
  all)
    run_exp_A
    run_exp_B1
    run_exp_B2
    ;;
  *)
    echo "Usage: $0 [all|A|B1|B2]" >&2
    exit 1
    ;;
esac
