#!/usr/bin/env bash
# ============================================================================
# April CAD macOS 打包脚本
# ============================================================================
# 职责：
#   1. 构建 Release（可跳过）
#   2. 通过 cmake --install 生成完整、自包含的 .app
#   3. 校验 Bundle 依赖并按需签名、公证
#   4. 调用 CPack 产出 .dmg 和/或 .zip
#
# 约定：用户可见输出与错误信息使用英文，注释使用中文。
# 幂等：只清理输出目录内的 staging 目录，绝不删除构建目录或源码。
# ============================================================================

set -euo pipefail

source "$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/common.sh"
load_package_conf

# ----------------------------------------------------------------------------
# 参数
# ----------------------------------------------------------------------------
BUILD_DIR_ARG=""
OUT_DIR_ARG=""
VERSION_ARG=""
QT_DIR_ARG=""
SKIP_BUILD=false
NO_SIGN=false
SIGN_IDENTITY=""
PACKAGE_FORMAT="auto"      # auto | dmg | zip | both
JOBS=""
VERBOSE_LEVEL=1

usage() {
    cat <<EOF
Usage: $(basename "$0") [options]

Build and package April for macOS.

Options:
  -b, --build-dir <path>     CMake build directory (default: auto-detect)
  -o, --out-dir <path>       Output directory (default: <repo>/dist)
      --version <ver>        Package version (default: project VERSION)
      --qt-dir <path>        Qt installation prefix (default: auto-detect)
      --skip-build           Do not run cmake/ninja; use existing artifacts
      --sign <identity>      Developer ID identity; enables hardened runtime
                             and a secure timestamp. Default: ad-hoc signing.
      --no-sign              Skip codesign entirely
      --format <kind>        auto | dmg | zip | both (default: auto)
  -j, --jobs <n>             Parallel build jobs (default: CMake decides)
      --verbose <0-3>        macdeployqt verbosity (default: 1)
  -h, --help                 Show this help

Examples:
  $(basename "$0")
  $(basename "$0") --skip-build --format both
  $(basename "$0") --sign "Developer ID Application: Example Corp (TEAMID)"
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        -b|--build-dir)  BUILD_DIR_ARG="${2:-}"; shift 2 ;;
        -o|--out-dir)    OUT_DIR_ARG="${2:-}"; shift 2 ;;
        --version)       VERSION_ARG="${2:-}"; shift 2 ;;
        --qt-dir)        QT_DIR_ARG="${2:-}"; shift 2 ;;
        --skip-build)    SKIP_BUILD=true; shift ;;
        --sign)          SIGN_IDENTITY="${2:-}"; shift 2 ;;
        --no-sign)       NO_SIGN=true; shift ;;
        --format)        PACKAGE_FORMAT="${2:-}"; shift 2 ;;
        -j|--jobs)       JOBS="${2:-}"; shift 2 ;;
        --verbose)       VERBOSE_LEVEL="${2:-}"; shift 2 ;;
        -h|--help)       usage; exit 0 ;;
        *)               log_error "Unknown option: $1"; usage; exit 1 ;;
    esac
done

case "$PACKAGE_FORMAT" in
    auto|dmg|zip|both) ;;
    *) die "Invalid --format: $PACKAGE_FORMAT (expected auto|dmg|zip|both)" ;;
esac

[[ "$(uname -s)" == "Darwin" ]] || die "This script must run on macOS."

# Developer ID 也可以只通过环境变量提供（CI 场景），命令行 --sign 优先级更高。
if [[ -z "$SIGN_IDENTITY" && -n "${APPLE_SIGN_IDENTITY:-}" ]]; then
    SIGN_IDENTITY="$APPLE_SIGN_IDENTITY"
fi

# ----------------------------------------------------------------------------
# 解析构建目录 / 版本 / Qt
# ----------------------------------------------------------------------------
if [[ -n "$BUILD_DIR_ARG" ]]; then
    BUILD_DIR="$(resolve_abs "$BUILD_DIR_ARG")"
else
    BUILD_DIR="$(detect_build_dir)" || die "No CMake build directory found. Pass --build-dir <path>."
fi
[[ -d "$BUILD_DIR" ]] || die "Build directory does not exist: $BUILD_DIR"

if [[ -n "$VERSION_ARG" ]]; then
    VERSION="$VERSION_ARG"
else
    VERSION="$(repo_version)"
    [[ -n "$VERSION" ]] || VERSION="$DEFAULT_VERSION"
fi

if [[ -n "$OUT_DIR_ARG" ]]; then
    OUT_DIR="$(resolve_abs "$OUT_DIR_ARG")"
else
    OUT_DIR="$REPO_ROOT/dist"
fi
mkdir -p "$OUT_DIR"

# ----------------------------------------------------------------------------
# 1. 构建
# ----------------------------------------------------------------------------
if [[ "$SKIP_BUILD" == true ]]; then
    log_info "Skipping build (--skip-build)"
else
    require_cmd cmake "Install CMake 4.3+ (brew install cmake)"
    log_step "Building Release target: $APP_NAME"
    if [[ ! -f "$BUILD_DIR/CMakeCache.txt" ]]; then
        require_cmd ninja "Install Ninja (brew install ninja)"
        cmake -S "$REPO_ROOT" -B "$BUILD_DIR" -G Ninja -DCMAKE_BUILD_TYPE=Release
    fi
    build_args=(--build "$BUILD_DIR" --config Release --target "$EXE_NAME")
    if [[ -n "$JOBS" ]]; then
        build_args+=(--parallel "$JOBS")
    fi
    if ! cmake "${build_args[@]}"; then
        log_error "Build failed."
        log_error "Known macOS environment prerequisites for this project:"
        log_error "  - Xcode command line tools and the Metal toolchain must be installed"
        log_error "  - CAM / Python / Raster submodules must be initialized for those features"
        die "Cannot package without a successful build (use --skip-build to reuse artifacts)."
    fi
fi

QT_DIR="$(resolve_qt_dir "$QT_DIR_ARG")" || true
ARCH="$(uname -m)"
BASE_NAME="$APP_NAME-$VERSION-macos-$ARCH"
WORK_DIR="$OUT_DIR/macos"
STAGE_DIR="$WORK_DIR/install"
APP_DST="$STAGE_DIR/$APP_NAME.app"

log_info "Repository : $REPO_ROOT"
log_info "Build dir  : $BUILD_DIR"
if [[ -n "$QT_DIR" ]]; then
    log_info "Qt prefix  : $QT_DIR"
fi
log_info "Version    : $VERSION"
log_info "Arch       : $ARCH"
log_info "Output     : $OUT_DIR"

# ----------------------------------------------------------------------------
# 2. 统一安装树：Qt 部署、RPATH 和资源均由 CMake 完成
# ----------------------------------------------------------------------------
log_step "Installing self-contained application bundle"
safe_remove_dir "$WORK_DIR" "$OUT_DIR"
mkdir -p "$WORK_DIR"
cmake --install "$BUILD_DIR" --config Release --component Runtime --prefix "$STAGE_DIR"

APP_BIN="$APP_DST/Contents/MacOS/$EXE_NAME"
[[ -x "$APP_BIN" ]] || die "Bundle executable missing: $APP_BIN"
FRAMEWORKS="$APP_DST/Contents/Frameworks"
[[ -d "$FRAMEWORKS" ]] || die "Bundle Frameworks directory missing: $FRAMEWORKS"

# ----------------------------------------------------------------------------
# 5. 签名
# ----------------------------------------------------------------------------
if [[ "$NO_SIGN" == true ]]; then
    log_warn "Code signing skipped (--no-sign); the .app will only run on this Mac."
elif [[ -n "$SIGN_IDENTITY" ]]; then
    # Developer ID 路径统一交给 sign-macos.sh：此处只签 staging；最终归档在
    # CPack 完成后统一公证和 staple，避免票据被重新安装覆盖。
    log_step "Signing with Developer ID: $SIGN_IDENTITY"
    "$PACKAGING_DIR/sign-macos.sh" --app "$APP_DST" --identity "$SIGN_IDENTITY" --skip-notarize
else
    log_step "Ad-hoc signing (no Developer ID supplied)"
    log_warn "APPLE_SIGN_IDENTITY is not set; notarization is skipped."
    sign_args=(--force --sign -)

    # Qt frameworks 必须以 bundle 为单位签名
    for fw in "$FRAMEWORKS"/*.framework; do
        [[ -d "$fw" ]] || continue
        codesign "${sign_args[@]}" "$fw"
    done

    # 工程 dylib
    while IFS= read -r -d '' file; do
        codesign "${sign_args[@]}" "$file"
    done < <(find "$FRAMEWORKS" -type f -name "*.dylib" -print0)

    # Bundle 内自带的外部可执行文件（例如 poppler / ghostscript）
    for helper in "$APP_DST/Contents/Resources/bin"/*; do
        [[ -f "$helper" && -x "$helper" ]] || continue
        codesign "${sign_args[@]}" "$helper"
    done

    # 必须带 --deep：本工程的着色器 / 字体 / 翻译文件位于 Contents/MacOS
    # （运行期按 applicationDirPath 读取），codesign 不带 --deep 时会把这些
    # 非 Mach-O 资源当成「未签名的子组件」而直接拒绝签名。
    codesign "${sign_args[@]}" --deep "$APP_DST"
fi

# ----------------------------------------------------------------------------
# 6. 验证（失败即停，避免产出不可用的包）
# ----------------------------------------------------------------------------
log_step "Verifying bundle"

if [[ "$NO_SIGN" != true ]]; then
    # 不能使用 --deep：Bundle 的 Contents/MacOS 里还有着色器等非代码资源，
    # --deep --strict 会把它们当成未签名的子组件而误报失败。
    codesign --verify --strict "$APP_DST" || die "codesign verification failed (app bundle)"
    for fw in "$FRAMEWORKS"/*.framework; do
        [[ -d "$fw" ]] || continue
        codesign --verify --strict "$fw" || die "codesign verification failed: $(basename "$fw")"
    done
    while IFS= read -r -d '' file; do
        codesign --verify --strict "$file" || die "codesign verification failed: $file"
    done < <(find "$FRAMEWORKS" -type f -name "*.dylib" -print0)
fi

# 不允许残留构建机绝对路径依赖（否则换机后 dyld 找不到库）
check_no_machine_paths() {
    local file="$1"
    local bad
    local path_pattern="$BUILD_DIR"
    if [[ -n "$QT_DIR" ]]; then
        path_pattern="$path_pattern|$QT_DIR"
    fi
    bad="$(otool -L "$file" 2>/dev/null | tail -n +2 | awk '{print $1}' \
        | grep -E "^($path_pattern)/" || true)"
    if [[ -n "$bad" ]]; then
        log_error "Machine-specific dependency found in $file:"
        printf '%s\n' "$bad" >&2
        die "Bundle still references build-machine paths."
    fi
}

check_no_machine_paths "$APP_BIN"
while IFS= read -r -d '' file; do
    check_no_machine_paths "$file"
done < <(find "$APP_DST/Contents" -type f \( -name "*.dylib" -o -path "*.framework/Versions/*" \) -print0)

# 检查可执行文件的 @rpath 依赖在 Frameworks 内可解析
missing="$(otool -L "$APP_BIN" | tail -n +2 | awk '{print $1}' \
    | grep "^@rpath/" | sed 's|^@rpath/||' \
    | while IFS= read -r rel; do
        [[ -e "$FRAMEWORKS/$rel" ]] || printf '%s\n' "$rel"
      done || true)"
if [[ -n "$missing" ]]; then
    log_error "Unresolved @rpath dependencies:"
    printf '%s\n' "$missing" >&2
    die "Bundle is missing runtime libraries."
fi

# ----------------------------------------------------------------------------
# 7. 归档
# ----------------------------------------------------------------------------
log_step "Creating distribution archives with CPack"
ARCHIVES=()

if [[ "$PACKAGE_FORMAT" == "auto" || "$PACKAGE_FORMAT" == "dmg" ]]; then
    GENERATORS="DragNDrop"
elif [[ "$PACKAGE_FORMAT" == "zip" ]]; then
    GENERATORS="ZIP"
else
    GENERATORS="DragNDrop;ZIP"
fi
# CPack 会重新安装到自己的临时目录；必须在预构建阶段对该副本再次签名，
# 否则前面签署的 STAGE_DIR 不会进入最终 DMG/ZIP。
cpack_args=(--config "$BUILD_DIR/CPackConfig.cmake" -C Release -G "$GENERATORS" -B "$OUT_DIR")
if [[ "$NO_SIGN" != true ]]; then
    export APR_MACOS_SIGN_SCRIPT="$PACKAGING_DIR/sign-macos.sh"
    if [[ -n "$SIGN_IDENTITY" ]]; then
        export APR_MACOS_SIGN_IDENTITY="$SIGN_IDENTITY"
    else
        export APR_MACOS_SIGN_IDENTITY="-"
    fi
    cpack_args+=(-D "CPACK_PRE_BUILD_SCRIPTS=$REPO_ROOT/CMake/SignMacOS.cmake")
fi
cpack "${cpack_args[@]}"

if [[ "$GENERATORS" == *"DragNDrop"* ]]; then
    DMG_PATH="$OUT_DIR/$APP_NAME-$VERSION-macos-$ARCH.dmg"
    ARCHIVES+=("$DMG_PATH")
fi
if [[ "$GENERATORS" == *"ZIP"* ]]; then
    ZIP_PATH="$OUT_DIR/$APP_NAME-$VERSION-macos-$ARCH.zip"
    ARCHIVES+=("$ZIP_PATH")
fi

# ----------------------------------------------------------------------------
# 7.1 DMG 补签名 + 公证 + staple
# ----------------------------------------------------------------------------
# 对 CPack 实际产出的归档签名和公证。DMG 会 staple；ZIP 由 notarytool 受理，
# 不对压缩包内的 .app 假装已经写入票据。
if [[ "$NO_SIGN" != true && -n "$SIGN_IDENTITY" ]]; then
    if [[ ${#ARCHIVES[@]} -gt 0 ]]; then
        artifact_args=()
        for archive in "${ARCHIVES[@]}"; do
            artifact_args+=(--artifact "$archive")
        done
        "$PACKAGING_DIR/sign-macos.sh" "${artifact_args[@]}" --identity "$SIGN_IDENTITY"
    fi
fi

# -----------------------------------------------------------------------------
# 8. 结果
# -----------------------------------------------------------------------------
log_info "Staged bundle kept for inspection: $APP_DST"

echo
log_info "macOS package completed"
print_artifact "App bundle:" "$APP_DST"
for archive in "${ARCHIVES[@]}"; do
    print_artifact "Archive:" "$archive"
done
print_artifact "Version:" "$VERSION"
print_artifact "Qt:" "$QT_DIR"
if [[ "$NO_SIGN" == true ]]; then
    print_artifact "Signing:" "skipped"
elif [[ -n "$SIGN_IDENTITY" ]]; then
    if [[ -n "${NOTARYTOOL_PROFILE:-}" || ( -n "${APPLE_ID:-}" && -n "${APPLE_APP_PASSWORD:-}" && -n "${APPLE_TEAM_ID:-}" ) ]]; then
        print_artifact "Signing:" "Developer ID + notarized"
    else
        print_artifact "Signing:" "Developer ID (notarization skipped)"
    fi
else
    print_artifact "Signing:" "ad-hoc"
fi
