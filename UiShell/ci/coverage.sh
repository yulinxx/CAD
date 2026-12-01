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

echo "== build MainTests + UiE2E =="
cmake --build "$BUILD_DIR" --target MainTests UiE2E

PROF_DIR="$BUILD_DIR/coverage"
rm -rf "$PROF_DIR"
mkdir -p "$PROF_DIR/profraw" "$PROF_DIR/exports"

unset QT_QPA_PLATFORM
TEST_STATUS=0

echo "== run contract tests =="
LLVM_PROFILE_FILE="$PROF_DIR/profraw/contract-%p-%m.profraw" \
    "$BUILD_DIR/bin_Qt6/Release/MainTests" \
    --gtest_filter='SceneDocument2DContractTest.*' || TEST_STATUS=1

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
)
for bin in "${BINARIES[@]}"; do
    [ -f "$bin" ] || continue
    name="$(basename "$bin")"
    $LLVM_COV export "$bin" -instr-profile="$PROF_DIR/all.profdata" \
        > "$PROF_DIR/exports/$name.json" 2>/dev/null || true
done

echo "== coverage summary =="
M4="$CHECK_M4" python3 - "$PROF_DIR/exports" <<'PY'
import glob, json, os, sys

export_dir = sys.argv[1]
m4 = os.environ.get("M4") == "1"

# basename -> (covered, count)，同一文件出现在多个二进制时取覆盖行数的最大值。
files = {}
for path in glob.glob(os.path.join(export_dir, "*.json")):
    try:
        data = json.load(open(path))
    except Exception:
        continue
    for f in data.get("data", [{}])[0].get("files", []):
        name = os.path.basename(f["filename"])
        s = f["summary"]["lines"]
        cov, cnt = s["covered"], s["count"]
        if name not in files or cov > files[name][0]:
            files[name] = (cov, cnt)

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
for label, match in groups.items():
    cov = cnt = 0
    found = 0
    for path in glob.glob(os.path.join(export_dir, "*.json")):
        try:
            data = json.load(open(path))
        except Exception:
            continue
        for f in data.get("data", [{}])[0].get("files", []):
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
