#!/usr/bin/env bash
# April 真实 GUI 回归网（M1）。
# 必须使用真实窗口：显式拒绝 offscreen/minimal，缺显示环境时直接失败。
#
# 真实光标用例（E2E-12）依赖窗口被激活，默认不进普通门禁；定期执行用：
#   ./UiShell/ci/ui-regression.sh --with-real-cursor
# 建议挂到 nightly（cron / CI 定时任务），保证 opt-in 用例不会无人执行而失效。
set -euo pipefail

BUILD_DIR="build"
WITH_REAL_CURSOR=0
for arg in "$@"; do
    case "${arg}" in
        --with-real-cursor)
            WITH_REAL_CURSOR=1
            ;;
        -*)
            echo "ERROR: unknown option '${arg}'" >&2
            exit 2
            ;;
        *)
            BUILD_DIR="${arg}"
            ;;
    esac
done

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

# April profile 面板回归：ui.json 声明（右侧图层色块条）与客户 PanelFactory 的可创建性；
# 属性面板与双击属性对话框（空态、多选、就地编辑、Esc 取消、只读折叠）同属本回归网门禁。
# 这些用例不需要真实显示环境，但必须通过。
ctest --test-dir "${ROOT_DIR}/${BUILD_DIR}" -R '^(UiTstCustomerProfile|UiTstInteraction|UiTstPropertiesPanel|UiTstPropertiesDialog)$' --output-on-failure

# macOS 窗口服务器在紧随构建/大量 GUI 测试之后偶发延迟激活窗口，
# 首次 show() 可能超时但单独复跑必过；允许一次重试，失败两次才算回归失败。
ctest --test-dir "${ROOT_DIR}/${BUILD_DIR}" -R '^UiE2E$' --repeat until-pass:2 --output-on-failure

# 真实光标路径：QTest::mouseMove 依赖前台窗口，默认门禁不跑；这里显式单独执行。
if [[ "${WITH_REAL_CURSOR}" == "1" ]]; then
    E2E_BIN="$(find "${ROOT_DIR}/${BUILD_DIR}" -type f -name UiE2E -perm -111 -path '*/bin_Qt6/*' -print -quit)"
    if [[ -z "${E2E_BIN}" ]]; then
        echo "ERROR: UiE2E binary not found under ${ROOT_DIR}/${BUILD_DIR}" >&2
        exit 3
    fi
    echo "UiE2E real-cursor (opt-in): ${E2E_BIN}"
    UI_E2E_REAL_CURSOR=1 "${E2E_BIN}" e2e12RealCursorCoordinateMapping
fi
