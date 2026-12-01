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

# 翻译完整性闸门：中文必须 100%；其他语言的未完成条目只报告、不静默通过。
python3 "${ROOT_DIR}/UiShell/ci/check-translations.py"

# macOS 窗口服务器在紧随构建/大量 GUI 测试之后偶发延迟激活窗口，
# 首次 show() 可能超时但单独复跑必过；允许一次重试，失败两次才算回归失败。
ctest --test-dir "${ROOT_DIR}/${BUILD_DIR}" -R '^UiE2E$' --repeat until-pass:2 --output-on-failure
