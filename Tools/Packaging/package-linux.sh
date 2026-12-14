#!/usr/bin/env bash
# ============================================================================
# April CAD Linux 打包脚本
# ============================================================================
# 职责：
#   1. 构建 Release（可跳过）
#   2. 通过 cmake --install 生成唯一发布树并执行安装期 Qt 部署
#   3. 调用 CPack 生成 TGZ/DEB/RPM；AppImage 可选复用同一安装树
#   4. 保留 staging 供安装内容和依赖检查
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
PACKAGE_FORMAT="auto"      # auto | tgz | deb | rpm | appimage | both（targz 为旧别名）
JOBS=""
ARCH_OVERRIDE=""
TRIPLET=""
ICON_PATH=""

usage() {
    cat <<EOF
Usage: $(basename "$0") [options]

Build and package April for Linux.

Options:
  -b, --build-dir <path>     CMake build directory (default: auto-detect)
  -o, --out-dir <path>       Output directory (default: <repo>/dist)
      --version <ver>        Package version (default: project VERSION)
      --qt-dir <path>        Qt installation prefix (default: auto-detect)
      --skip-build           Do not run cmake/ninja; use existing artifacts
      --format <kind>        auto | tgz | deb | rpm | appimage | both (default: auto)
  -j, --jobs <n>             Parallel build jobs (default: CMake decides)
      --arch <name>          Override artifact architecture name (e.g. x86_64)
      --triplet <name>       vcpkg triplet, for logging only (e.g. x64-linux)
      --icon <path>          PNG icon for AppImage / desktop entry (optional)
  -h, --help                 Show this help

Examples:
  $(basename "$0")
  $(basename "$0") --skip-build --format targz
  $(basename "$0") --format appimage --qt-dir /opt/Qt/6.11.1/gcc_64
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        -b|--build-dir)  BUILD_DIR_ARG="${2:-}"; shift 2 ;;
        -o|--out-dir)    OUT_DIR_ARG="${2:-}"; shift 2 ;;
        --version)       VERSION_ARG="${2:-}"; shift 2 ;;
        --qt-dir)        QT_DIR_ARG="${2:-}"; shift 2 ;;
        --skip-build)    SKIP_BUILD=true; shift ;;
        --format)        PACKAGE_FORMAT="${2:-}"; shift 2 ;;
        -j|--jobs)       JOBS="${2:-}"; shift 2 ;;
        --arch)          ARCH_OVERRIDE="${2:-}"; shift 2 ;;
        --triplet)       TRIPLET="${2:-}"; shift 2 ;;
        --icon)          ICON_PATH="${2:-}"; shift 2 ;;
        -h|--help)       usage; exit 0 ;;
        *)               log_error "Unknown option: $1"; usage; exit 1 ;;
    esac
done

if [[ "$PACKAGE_FORMAT" == "targz" ]]; then
    PACKAGE_FORMAT="tgz"
fi
case "$PACKAGE_FORMAT" in
    auto|tgz|deb|rpm|appimage|both) ;;
    *) die "Invalid --format: $PACKAGE_FORMAT (expected auto|tgz|deb|rpm|appimage|both)" ;;
esac

[[ "$(uname -s)" == "Linux" ]] || die "This script must run on Linux."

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

if [[ -n "$ARCH_OVERRIDE" ]]; then
    ARCH="$ARCH_OVERRIDE"
else
    ARCH="$(uname -m)"
fi
BASE_NAME="$APP_NAME-$VERSION-linux-$ARCH"

# ----------------------------------------------------------------------------
# 1. 构建
# ----------------------------------------------------------------------------
if [[ "$SKIP_BUILD" == true ]]; then
    log_info "Skipping build (--skip-build)"
else
    require_cmd cmake "Install CMake 4.3+ (sudo apt install cmake)"
    log_step "Building Release target: $APP_NAME"
    if [[ ! -f "$BUILD_DIR/CMakeCache.txt" ]]; then
        require_cmd ninja "Install Ninja (sudo apt install ninja-build)"
        cmake -S "$REPO_ROOT" -B "$BUILD_DIR" -G Ninja -DCMAKE_BUILD_TYPE=Release
    fi
    build_args=(--build "$BUILD_DIR" --config Release --target "$EXE_NAME")
    if [[ -n "$JOBS" ]]; then
        build_args+=(--parallel "$JOBS")
    fi
    if ! cmake "${build_args[@]}"; then
        log_error "Build failed."
        log_error "Ensure Qt 6, vcpkg dependencies and all enabled submodules are available."
        die "Cannot package without a successful build (use --skip-build to reuse artifacts)."
    fi
fi

QT_DIR="$(resolve_qt_dir "$QT_DIR_ARG")" || true
if [[ -n "$QT_DIR" ]]; then
    export QTDIR="$QT_DIR"
    export PATH="$QT_DIR/bin:$PATH"
fi

WORK_DIR="$OUT_DIR/linux"
STAGE_DIR="$WORK_DIR/install"
APPIMAGE_STAGE="$WORK_DIR/AppDir"

log_info "Repository : $REPO_ROOT"
log_info "Build dir  : $BUILD_DIR"
log_info "Version    : $VERSION"
log_info "Arch       : $ARCH"
if [[ -n "$TRIPLET" ]]; then
    log_info "Triplet    : $TRIPLET"
fi
log_info "Output     : $OUT_DIR"

# ----------------------------------------------------------------------------
# 2. 统一安装树：Qt 部署、RPATH 和资源均由 CMake 安装规则负责
# ----------------------------------------------------------------------------
log_step "Installing release runtime with CMake"
safe_remove_dir "$WORK_DIR" "$OUT_DIR"
mkdir -p "$WORK_DIR"
cmake --install "$BUILD_DIR" --config Release --component Runtime --prefix "$STAGE_DIR"
[[ -x "$STAGE_DIR/bin/$EXE_NAME" ]] || die "Installed application not found: $STAGE_DIR/bin/$EXE_NAME"
log_info "Staged: $STAGE_DIR"

# run_cpack <generators>
run_cpack() {
    local generators="$1"
    require_cmd cpack "Install CMake/CPack 4.3+"
    log_step "Running CPack: $generators"
    cpack --config "$BUILD_DIR/CPackConfig.cmake" -C Release -G "$generators" -B "$OUT_DIR"
}

# prepare_appimage 使用 GNU 安装树构造 AppDir，不再从构建目录复制文件。
prepare_appimage() {
    local stage="$1"
    local appdir="$2"
    safe_remove_dir "$appdir" "$OUT_DIR"
    mkdir -p "$appdir/usr"
    cp -a "$stage/bin" "$appdir/usr/bin"
    cp -a "$stage/lib" "$appdir/usr/lib"
    cp -a "$stage/share" "$appdir/usr/share"
}

# ----------------------------------------------------------------------------
# 4. AppImage（linuxdeploy 方案）
# ----------------------------------------------------------------------------
build_appimage() {
    local linuxdeploy
    linuxdeploy="$(command -v linuxdeploy || true)"
    if [[ -z "$linuxdeploy" && -x "$QT_DIR/bin/linuxdeploy" ]]; then
        linuxdeploy="$QT_DIR/bin/linuxdeploy"
    fi
    if [[ -z "$linuxdeploy" ]]; then
        return 1
    fi
    if ! command -v linuxdeploy-plugin-qt >/dev/null 2>&1 \
       && [[ ! -x "$QT_DIR/bin/linuxdeploy-plugin-qt" ]]; then
        log_warn "linuxdeploy-plugin-qt not found; cannot build an AppImage"
        return 1
    fi

    log_step "Building AppImage from installed staging tree"
    prepare_appimage "$STAGE_DIR" "$APPIMAGE_STAGE"
    mkdir -p "$APPIMAGE_STAGE/usr/share/applications" \
             "$APPIMAGE_STAGE/usr/share/icons/hicolor/256x256/apps"

    local desktop="$APPIMAGE_STAGE/usr/share/applications/april.desktop"
    [[ -f "$desktop" ]] || die "Installed desktop entry not found: $desktop"

    local icon_arg=()
    if [[ -n "$ICON_PATH" ]]; then
        [[ -f "$ICON_PATH" ]] || die "Icon file not found: $ICON_PATH"
        cp "$ICON_PATH" "$APPIMAGE_STAGE/usr/share/icons/hicolor/256x256/apps/$APP_NAME.png"
        icon_arg=(--icon-file "$APPIMAGE_STAGE/usr/share/icons/hicolor/256x256/apps/$APP_NAME.png")
    fi

    (
        cd "$WORK_DIR"
        "$linuxdeploy" \
            --appdir "$APPIMAGE_STAGE" \
            --executable "$APPIMAGE_STAGE/usr/bin/$EXE_NAME" \
            --desktop-file "$desktop" \
            "${icon_arg[@]}" \
            --plugin qt \
            --output appimage
    ) || return 1

    local produced
    produced="$(find "$WORK_DIR" -maxdepth 1 -name '*.AppImage' -type f | head -n 1)"
    [[ -n "$produced" ]] || return 1
    local target="$OUT_DIR/$BASE_NAME.AppImage"
    mv "$produced" "$target"
    chmod +x "$target"
    APPIMAGE_PATH="$target"
    log_info "Created: $target"
    return 0
}

# ----------------------------------------------------------------------------
# 5. 按 format 产出
# ----------------------------------------------------------------------------
ARCHIVES=()

case "$PACKAGE_FORMAT" in
    auto|tgz)
        run_cpack "TGZ"
        ARCHIVES+=("$OUT_DIR/$BASE_NAME.tar.gz")
        ;;
    deb)
        run_cpack "DEB"
        ;;
    rpm)
        run_cpack "RPM"
        ;;
    appimage)
        if ! build_appimage; then
            log_error "AppImage toolchain is missing."
            die "Install linuxdeploy and linuxdeploy-plugin-qt, or use --format tgz."
        fi
        ARCHIVES+=("$APPIMAGE_PATH")
        ;;
    both)
        run_cpack "TGZ;DEB;RPM"
        if ! build_appimage; then
            die "CPack packages were produced, but AppImage toolchain is missing."
        fi
        ARCHIVES+=("$APPIMAGE_PATH")
        ;;
esac

# -----------------------------------------------------------------------------
# 6. 结果
# -----------------------------------------------------------------------------
echo
log_info "Linux package completed"
print_artifact "Version:" "$VERSION"
if [[ -n "$QT_DIR" ]]; then
    print_artifact "Qt:" "$QT_DIR"
fi
for archive in "${ARCHIVES[@]}"; do
    print_artifact "Archive:" "$archive"
done
log_info "Portable staging directory kept for inspection: $STAGE_DIR"
log_warn "Linux packaging was authored and syntax-checked, but NOT executed on a Linux host."
