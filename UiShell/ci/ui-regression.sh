#!/usr/bin/env bash
# April 真实 GUI 回归网（M1）。
# 必须使用真实窗口：显式拒绝 offscreen/minimal，缺显示环境时直接失败。
set -euo pipefail

BUILD_DIR="${1:-build}"
ROOT_DIR="$(cd "$(dirname "$0")/../.." && pwd)"

case "${QT_QPA_PLATFORM:-}" in
    offscreen|minimal)
        echo "ERROR: UiE2E requires a real GUI display, but QT_QPA_PLATFORM=${QT_QPA_PLATFORM}" >&2
        exit 2
        ;;
esac

unset QT_QPA_PLATFORM

echo "UiE2E platform: ${QT_QPA_PLATFORM:-<platform default>}"
echo "UiE2E build dir: ${ROOT_DIR}/${BUILD_DIR}"

ctest --test-dir "${ROOT_DIR}/${BUILD_DIR}" -R '^UiE2E$' --output-on-failure
