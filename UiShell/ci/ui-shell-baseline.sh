#!/usr/bin/env bash
# UiShell 迁移的固定 Step 0 基线：configure -> build -> 分层/门禁/QtTest -> 外壳冒烟。
#
# 用法：
#   BUILD_DIR=build bash UiShell/ci/ui-shell-baseline.sh
#   UI_CUSTOMER=AprilX BUILD_DIR=build-aprilx bash UiShell/ci/ui-shell-baseline.sh
#   UI_SHELL_RUN_E2E=1 BUILD_DIR=build bash UiShell/ci/ui-shell-baseline.sh  # 需真实 GUI
#
# 关键参数不可省略：
#   -DUI_CUSTOMER=<客户>  默认 April；显式传可避免沿用旧缓存（AprilX 用 AprilX）
#   -DBUILD_TESTS=ON      UiLayerCheck 与 UiTst* 才会注册进 ctest
#
# 每个迁移里程碑提交前都必须跑通本脚本。SampleFrame/ 是只读参考，既不参与
# 构建也不应被改动；本地用 SHA-256 快照核对（见 UiShell/MIGRATION.md §0.5）。
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BUILD_DIR="${BUILD_DIR:-${ROOT}/build}"
BUILD_TYPE="${BUILD_TYPE:-Release}"
UI_CUSTOMER="${UI_CUSTOMER:-April}"
export UI_CUSTOMER

cmake -S "${ROOT}" -B "${BUILD_DIR}" -G Ninja \
    -DBUILD_UI_SHELL=ON \
    -DUI_CUSTOMER="${UI_CUSTOMER}" \
    -DBUILD_TESTS=ON \
    -DCMAKE_BUILD_TYPE="${BUILD_TYPE}"

# 唯一宿主 + 客户模块 + CAD 应用服务必须同时可构建；顺序即交付边界。
cmake --build "${BUILD_DIR}" --target "${UI_CUSTOMER}" "Ui${UI_CUSTOMER}" CadApplication

# 测试目标也要重编：切换 UI_CUSTOMER 后若只重编主目标，
# 集成测试仍链接旧宿主，会误报 buildFingerprintsMatchHost 失败。
cmake --build "${BUILD_DIR}"

ctest --test-dir "${BUILD_DIR}" -R "UiTst|UiLayerCheck|UiBoundaryCheck|UiProfile.*Check" --output-on-failure

# 真实 GUI 回归网（25 场景）：默认跳过，因为 CI/offscreen 没有原生窗口。
# 本机或带显示器的 runner 显式设 UI_SHELL_RUN_E2E=1 才执行。
if [[ "${UI_SHELL_RUN_E2E:-0}" == "1" ]]; then
    ctest --test-dir "${BUILD_DIR}" -R "^UiE2E$" --output-on-failure
else
    echo "UiE2E skipped (set UI_SHELL_RUN_E2E=1 on a real display)."
fi

# 外壳冒烟：最小 profile（无 CenterView）下客户 EXE 必须进入事件循环。
# 完整 profile 会创建 Metal 视口，offscreen 平台没有原生窗口，不能用冒烟判定。
# 冒烟默认 QT_QPA_PLATFORM=offscreen；真实窗口环境可 `SMOKE_QT_QPA_PLATFORM=cocoa` 覆盖。
python3 "${ROOT}/UiShell/ci/ui-shell-smoke.py"

echo "UiShell Step 0 baseline OK (customer=${UI_CUSTOMER})."
