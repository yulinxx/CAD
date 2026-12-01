#!/usr/bin/env bash
# 覆盖率构建与报告（M3 起）
#
# 关键前提：必须 -DBUILD_HARDWARE=ON。
#   MainTests 的 RasterMotionPlanTests.cpp 无条件包含 Hardware/Device/MotionPlan.h；
#   裁剪配置（BUILD_HARDWARE=OFF）会让 MainTests 整体编译失败，序列化契约用例
#   就进不了覆盖率统计——这不是数字低，是度量坏了。
#
# 用法：
#   UiShell/ci/coverage.sh                 # 生成覆盖率报告
#   UiShell/ci/coverage.sh --m4            # 额外执行 M4 覆盖率下限（每块 >= 70%）
#   BUILD_DIR=build-cov UiShell/ci/coverage.sh
#
# 产物：$BUILD_DIR/coverage/（profraw、profdata、各二进制 export JSON）
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BUILD_DIR="${BUILD_DIR:-$ROOT/build-cov}"
CHECK_M4=0
for arg in "$@"; do
    case "$arg" in
        --m4) CHECK_M4=1 ;;
        *) echo "unknown arg: $arg" >&2; exit 2 ;;
    esac
done

if command -v xcrun >/dev/null 2>&1; then
    LLVM_PROFDATA="${LLVM_PROFDATA:-xcrun llvm-profdata}"
    LLVM_COV="${LLVM_COV:-xcrun llvm-cov}"
else
    LLVM_PROFDATA="${LLVM_PROFDATA:-llvm-profdata}"
    LLVM_COV="${LLVM_COV:-llvm-cov}"
fi

echo "== configure $BUILD_DIR (coverage, BUILD_HARDWARE=ON) =="
cmake -S "$ROOT" -B "$BUILD_DIR" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_FLAGS="-fprofile-instr-generate -fcoverage-mapping" \
    -DCMAKE_EXE_LINKER_FLAGS="-fprofile-instr-generate" \
    -DCMAKE_SHARED_LINKER_FLAGS="-fprofile-instr-generate" \
    -DBUILD_HARDWARE=ON \
    -DVCPKG_MANIFEST_INSTALL=OFF \
    -DVCPKG_INSTALLED_DIR="${VCPKG_INSTALLED_DIR:-$HOME/vcpkg/installed}"

echo "== build MainTests + UiE2E + UI2D unit tests =="
# UI2DCoreTests/TextEditServiceTests 直接编译 DrawTools 源码，
# 不跑它们，DrawTools 分组就只剩 E2E 的少量行，度量会系统性偏低。
cmake --build "$BUILD_DIR" --target MainTests UiE2E UI2DCoreTests TextEditServiceTests

PROF_DIR="$BUILD_DIR/coverage"
rm -rf "$PROF_DIR"
mkdir -p "$PROF_DIR/profraw" "$PROF_DIR/exports"

unset QT_QPA_PLATFORM
TEST_STATUS=0

echo "== run contract tests =="
QT_QPA_PLATFORM=offscreen \
LLVM_PROFILE_FILE="$PROF_DIR/profraw/contract-%p-%m.profraw" \
    "$BUILD_DIR/bin_Qt6/Release/MainTests" \
    --gtest_filter='SceneDocument2DContractTest.*' || TEST_STATUS=1

# M4 五个分组的「相关单测套件」：视口渲染 / 输入路由 / 导航 / 选择服务 / DrawTools。
# 只跑相关套件，不跑整个 MainTests：后者含与本门禁无关且依赖环境的历史用例，
# 把它们的红/绿混进来会让门禁失去针对性。分组与 70% 下限保持不变。
RELATED_FILTER='SelectionServiceTest.*'
RELATED_FILTER+=':RenderViewport2DRegressionTest.*'
RELATED_FILTER+=':ViewportInputRegressionTest.*'
RELATED_FILTER+=':MouseDispatchRegressionTest.*'
RELATED_FILTER+=':KeyRoutingRegressionTest.*'
RELATED_FILTER+=':FrameTimerRegressionTest.*'
RELATED_FILTER+=':SelectionSyncRegressionTest.*'
RELATED_FILTER+=':SetDocumentRegressionTest.*'
RELATED_FILTER+=':ShowEventRegressionTest.*'
RELATED_FILTER+=':RefreshDirtyTrackingTest.*'
RELATED_FILTER+=':RefreshIntegrationTest.*'
RELATED_FILTER+=':ViewportRefreshRegressionTest.*'
RELATED_FILTER+=':RefreshChainRegressionTest.*'
RELATED_FILTER+=':RefreshCleanupRegressionTest.*'
RELATED_FILTER+=':RefreshPathRegressionTest.*'
RELATED_FILTER+=':RefreshSuppressionTest.*'
RELATED_FILTER+=':ToolSelectionSyncRegressionTest.*'
RELATED_FILTER+=':SelectToolRegressionTest.*'
RELATED_FILTER+=':GizmoBodyDragRegressionTest.*'
RELATED_FILTER+=':SelectionSyncExtendedTest.*'
RELATED_FILTER+=':SelectToolRectPreviewTest.*'
RELATED_FILTER+=':UndoRedoExtendedRegressionTest.*'
RELATED_FILTER+=':WorkbenchSwitchResidueTest.*'
RELATED_FILTER+=':CommandUiWiringTest.*'
RELATED_FILTER+=':AprilWorkbenchWiringTest.*'
RELATED_FILTER+=':DrawToolBarWidgetTest.*'
RELATED_FILTER+=':MixedSelectionRenderTest.*'
RELATED_FILTER+=':SceneEditIntegrationTest.*'

echo "== run related unit suites (M4 modules) =="
QT_QPA_PLATFORM=offscreen \
LLVM_PROFILE_FILE="$PROF_DIR/profraw/units-%p-%m.profraw" \
    "$BUILD_DIR/bin_Qt6/Release/MainTests" \
    --gtest_filter="$RELATED_FILTER" || TEST_STATUS=1

echo "== run UI2D unit suites (DrawTools) =="
QT_QPA_PLATFORM=offscreen \
LLVM_PROFILE_FILE="$PROF_DIR/profraw/ui2dcore-%p-%m.profraw" \
    "$BUILD_DIR/bin_Qt6/Release/UI2DCoreTests" || TEST_STATUS=1
QT_QPA_PLATFORM=offscreen \
LLVM_PROFILE_FILE="$PROF_DIR/profraw/textedit-%p-%m.profraw" \
    "$BUILD_DIR/bin_Qt6/Release/TextEditServiceTests" || TEST_STATUS=1

echo "== run UiE2E =="
LLVM_PROFILE_FILE="$PROF_DIR/profraw/e2e-%p-%m.profraw" \
    "$BUILD_DIR/bin_Qt6/shell/Release/UiE2E" || TEST_STATUS=1

LLVM_PROFDATA_BIN="$LLVM_PROFDATA"
$LLVM_PROFDATA_BIN merge -sparse "$PROF_DIR"/profraw/*.profraw -o "$PROF_DIR/all.profdata"

BINARIES=(
    "$BUILD_DIR/bin_Qt6/Release/MainTests"
    "$BUILD_DIR/bin_Qt6/shell/Release/UiE2E"
    "$BUILD_DIR/bin_Qt6/shell/Release/libUiApril.dylib"
    # UI2D 是普通库，产物在 bin_Qt6/Release，不在 shell/Release。
    # 路径写错会让 DrawTools 分组整组 MISSING（度量失效，不是覆盖率低）。
    "$BUILD_DIR/bin_Qt6/Release/libUI2D.dylib"
    # 这两个单测直接编译 DrawTools 源码，必须作为独立 object 一起导出。
    "$BUILD_DIR/bin_Qt6/Release/UI2DCoreTests"
    "$BUILD_DIR/bin_Qt6/Release/TextEditServiceTests"
)
OBJECT_ARGS=()
for bin in "${BINARIES[@]}"; do
    [ -f "$bin" ] || continue
    OBJECT_ARGS+=(-object "$bin")
done

# 一次导出合并所有二进制：同一源文件在多个产物里各有一份计数器。
# 逐产物导出后「取最大值」或「逐份求和」都不是并集——各跑一半的分支会被误判为未覆盖。
$LLVM_COV export "${OBJECT_ARGS[@]}" -instr-profile="$PROF_DIR/all.profdata" \
    > "$PROF_DIR/combined.json" 2>/dev/null

echo "== coverage summary =="
M4="$CHECK_M4" python3 - "$PROF_DIR/combined.json" <<'PY'
import json, os, sys

export_path = sys.argv[1]
m4 = os.environ.get("M4") == "1"

data = json.load(open(export_path))
files = {}
for f in data.get("data", [{}])[0].get("files", []):
    name = os.path.basename(f["filename"])
    s = f["summary"]["lines"]
    files[name] = (s["covered"], s["count"])

def pct(cov, cnt):
    return 100.0 * cov / cnt if cnt else 0.0

for name in sorted(files):
    cov, cnt = files[name]
    print(f"  {name:34} {cov:5}/{cnt:<5} {pct(cov, cnt):5.1f}%")

if not m4:
    sys.exit(0)

FLOOR = 70.0
groups = {
    "Viewport RenderViewport2D": lambda n, p: n == "RenderViewport2D.cpp",
    "InputRouter ViewportInputRouter": lambda n, p: n == "ViewportInputRouter.cpp",
    "Navigation ViewportNavigation2D": lambda n, p: n == "ViewportNavigation2D.cpp",
    "Selection SelectionService": lambda n, p: n == "SelectionService.cpp",
    "DrawTools": lambda n, p: "/DrawTools/" in p and n.endswith(".cpp"),
}

print("\n== M4 coverage floor (%0.0f%%) ==" % FLOOR)
failed = False
all_files = data.get("data", [{}])[0].get("files", [])
for label, match in groups.items():
    cov = cnt = 0
    found = 0
    for f in all_files:
        name = os.path.basename(f["filename"])
        if match(name, f["filename"]):
            s = f["summary"]["lines"]
            cov += s["covered"]
            cnt += s["count"]
            found += 1
    if not found or cnt == 0:
        print(f"  MISSING {label}: module not found in coverage data")
        failed = True
        continue
    value = pct(cov, cnt)
    status = "OK" if value >= FLOOR else "FAIL"
    print(f"  {status:4} {label:30} {cov}/{cnt} {value:5.1f}%")
    if value < FLOOR:
        failed = True

sys.exit(1 if failed else 0)
PY
COVERAGE_STATUS=$?

if [ "$TEST_STATUS" -ne 0 ]; then
    echo "tests failed; see output above" >&2
    exit 1
fi
exit "$COVERAGE_STATUS"
