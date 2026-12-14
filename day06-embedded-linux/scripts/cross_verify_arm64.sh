#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SRC_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
OUT_DIR="${HOME}/embedded_builds/day06-arm64"

mkdir -p "${OUT_DIR}"

echo "============================================================"
echo "[EXP D] ARM64 Cross-Compilation + ELF Inspection + QEMU Run"
echo "============================================================"

echo ">>> 1. Cross-compiling protocol_selftest & device_manager_svc for aarch64..."
aarch64-linux-gnu-g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic \
  -I"${SRC_DIR}/src" "${SRC_DIR}/src/protocol_selftest.cpp" \
  -o "${OUT_DIR}/protocol_selftest"

aarch64-linux-gnu-g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic \
  -I"${SRC_DIR}/src" "${SRC_DIR}/src/device_manager_svc.cpp" \
  -o "${OUT_DIR}/device_manager_svc"

echo ""
echo ">>> 2. Verifying target ELF architecture (file & readelf):"
file "${OUT_DIR}/protocol_selftest" "${OUT_DIR}/device_manager_svc"
readelf -h "${OUT_DIR}/protocol_selftest" | grep -E "Class:|Data:|Machine:"

echo ""
echo ">>> 3. Running ARM64 protocol_selftest under qemu-aarch64:"
qemu-aarch64 -L /usr/aarch64-linux-gnu "${OUT_DIR}/protocol_selftest"

echo ""
echo ">>> 4. Smoke-testing ARM64 device_manager_svc --help under qemu-aarch64:"
qemu-aarch64 -L /usr/aarch64-linux-gnu "${OUT_DIR}/device_manager_svc" --help | head -n 5
echo ""
echo "[EXP D] DONE"
