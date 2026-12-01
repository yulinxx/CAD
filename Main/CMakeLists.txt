cmake_minimum_required(VERSION 4.3)

function(deploy_qt_libraries target_name qt_major_version)
    if(NOT WIN32)
        return()
    endif()
    get_target_property(QT_QMAKE_EXECUTABLE Qt${qt_major_version}::qmake IMPORTED_LOCATION)
    get_filename_component(QT_WINDEPLOYQT_EXECUTABLE ${QT_QMAKE_EXECUTABLE} PATH)
    set(QT_WINDEPLOYQT_EXECUTABLE "${QT_WINDEPLOYQT_EXECUTABLE}/windeployqt.exe")
    if(EXISTS ${QT_WINDEPLOYQT_EXECUTABLE})
        add_custom_command(TARGET ${target_name} POST_BUILD
            COMMAND ${QT_WINDEPLOYQT_EXECUTABLE} --qmldir ${CMAKE_CURRENT_SOURCE_DIR}/.. $<TARGET_FILE:${target_name}>
            COMMENT "Deploying Qt${qt_major_version} libraries using windeployqt"
        )
    else()
        message(FATAL_ERROR "windeployqt not found at ${QT_WINDEPLOYQT_EXECUTABLE}")
    endif()
endfunction()

set(SRC_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/Src)
set(UI_ROOT ${SRC_ROOT}/UI)

# 项目根目录（用于相对路径缩写）
set(PROJECT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")

# ============================================================================
# 公共 Include 目录（主应用 + MainTests 共享）
# ============================================================================
set(SHARED_PROJECT_INCLUDE_DIRS
    "${CMAKE_CURRENT_BINARY_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${SRC_ROOT}"
    "${SRC_ROOT}/Common"
    "${UI_ROOT}"
    "${UI_ROOT}/Adapters"
    "${UI_ROOT}/Interaction"
    "${UI_ROOT}/Documents"
    "${UI_ROOT}/Entities"
    "${UI_ROOT}/Render"
    "${UI_ROOT}/Services"
    "${UI_ROOT}/Widgets"
    "${PROJECT_ROOT}/Utility/Utility/Include"
    "${PROJECT_ROOT}/Licensing/License/Include"
    "${PROJECT_ROOT}/Engine/Common/Include"
    "${PROJECT_ROOT}/Engine/2D/Include"
    "${PROJECT_ROOT}/Engine/3D/Include"
    "${PROJECT_ROOT}/Engine/Persistence/Include"
    "${PROJECT_ROOT}/UI/Common/Include"
    "${PROJECT_ROOT}/UI/2D/Include"
    "${PROJECT_ROOT}/UI/2D/Src"
    "${PROJECT_ROOT}/Log/Log/Include"
    "${PROJECT_ROOT}/FileIO/FileIO/Include"
    "${PROJECT_ROOT}/UiEngineAccess/Include"
)

# BUILD_RASTER 时额外加 Raster 模块 include
if(BUILD_RASTER)
    list(APPEND SHARED_PROJECT_INCLUDE_DIRS "${PROJECT_ROOT}/Raster/Raster/Include")
endif()

# 自动收集所有源文件（新增 .cpp/.mm 文件无需修改此处）
file(GLOB_RECURSE MAIN_APP_SOURCES CONFIGURE_DEPENDS
    "${SRC_ROOT}/*.cpp"
    "${SRC_ROOT}/*.mm"
)

# 排除所有测试源码（这些由测试目标独立编译，不属于应用可执行文件）
# 规则按两种形态覆盖：*/Test/ 目录与 *Tests.cpp 文件。只排除 UI/Test 会漏掉
# 其他模块的测试目录（例如 Main/Src/Hardware/Test），使 gtest 与测试所用库的
# 符号被拉进 exe 的源集合，链接期报 LNK2019 / LNK1120。
list(FILTER MAIN_APP_SOURCES EXCLUDE REGEX ".*/Test/.*\.cpp$")
list(FILTER MAIN_APP_SOURCES EXCLUDE REGEX ".*Tests\.cpp$")

if(NOT BUILD_RASTER)
    # Raster 光栅化导出依赖的文件：OFF 时不编入，避免找不到 Raster 头
    list(FILTER MAIN_APP_SOURCES EXCLUDE REGEX ".*/Export/Writers/RasterExportHelper\\.cpp")
    list(FILTER MAIN_APP_SOURCES EXCLUDE REGEX ".*/Export/Writers/BmpExportWriter\\.cpp")
    list(FILTER MAIN_APP_SOURCES EXCLUDE REGEX ".*/Export/Writers/PngExportWriter\\.cpp")
endif()

if(NOT BUILD_CAM)
    # CAM 工艺编译层桥接：OFF 时排除，避免找不到 CAM 头文件
    list(FILTER MAIN_APP_SOURCES EXCLUDE REGEX ".*/Src/CAM/CamInputBridge\\.cpp")
endif()

if(NOT BUILD_CAM OR NOT BUILD_HARDWARE)
    # CamPlan → MotionPlan 发射器同时依赖 CAM 的 CamPlan 与 Hardware 的 MotionPlanBuilder，
    # 任一模块关闭时都不编入，避免找不到对应头文件
    list(FILTER MAIN_APP_SOURCES EXCLUDE REGEX ".*/Src/CAM/CamPlanEmitter\\.cpp")
endif()

# macOS 平台专用 Objective-C++ 文件：.mm 已被上面的 glob 自动收集。
# 但需要排除非 macOS 平台的 .mm 文件
if(NOT APPLE)
    list(FILTER MAIN_APP_SOURCES EXCLUDE REGEX ".*\\.mm$")
endif()

# .mm 文件包含 Obj-C 头文件，不能与 C++ 文件混在同一个 Unity batch 中
if(APPLE)
    set(_mm_files "")
    foreach(_f ${MAIN_APP_SOURCES})
        if(_f MATCHES "\\.mm$")
            list(APPEND _mm_files "${_f}")
        endif()
    endforeach()
    if(_mm_files)
        set_source_files_properties(${_mm_files} PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON)
    endif()
endif()

# ---------------------------------------------------------------------------
# UI 源码拆分：Main/Src/UI/** 编成静态库 AprilUi（M1）
#
# 目的：让 SampleFrame 风格的新外壳（UiShell/customers/April）可以链接现有工作台，
# 而不是重写。April 可执行目标保留非 UI 源码（Bootstrap/Runtime/Composition/
# Import/Export/Persistence 等），UI 部分独立成库；MainTests 仍按原样整体编译。
#
# 注意：拆分后同一个 Q_OBJECT 头只能属于一个目标，否则 moc 产物会重复定义。
# ---------------------------------------------------------------------------
set(MAIN_ALL_SOURCES ${MAIN_APP_SOURCES})
set(APRIL_UI_SOURCES "")
set(MAIN_APP_SOURCES "")
foreach(_src IN LISTS MAIN_ALL_SOURCES)
    string(FIND "${_src}" "${UI_ROOT}/" _ui_prefix_pos)
    if(_ui_prefix_pos EQUAL 0)
        list(APPEND APRIL_UI_SOURCES "${_src}")
    else()
        list(APPEND MAIN_APP_SOURCES "${_src}")
    endif()
endforeach()
unset(_ui_prefix_pos)

set(MAIN_APP_HEADERS
    ${SRC_ROOT}/Common/VersionInfo.h.in
)

# M6：旧 ClientConfig / Workbench 已移到 UI/Test/LegacyUI，仅供 MainTests 使用；
# 生产目标不再编译这些源码，也不再收集它们的 qrc。
set(APRIL_UI_HEADERS "")

file(GLOB_RECURSE MAIN_RESOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.qrc"
)
list(FILTER MAIN_RESOURCES EXCLUDE REGEX "/Test/")

# April 的生产入口改为 UiShell/main 的 AppBootstrap 流程（M6）。
# UiShell 子目录稍后加入，这里只收集源文件与 include 路径；链接目标在生成期解析。
file(GLOB_RECURSE APRIL_SHELL_MAIN_SRC CONFIGURE_DEPENDS
    "${PROJECT_ROOT}/UiShell/main/*.cpp"
)

set(APP_NAME "April")

set(APP_ORGANIZATION_NAME "April")
set(APP_ORGANIZATION_DOMAIN "april-cad.com")

# 构建时间（用于版本信息显示）
string(TIMESTAMP APP_BUILD_TIME "%Y-%m-%d %H:%M:%S" UTC)
string(TIMESTAMP APP_BUILD_DATE "%Y-%m-%d" UTC)

file(READ "${SRC_ROOT}/Common/VersionInfo.h.in" _version_info_content)
string(CONFIGURE "${_version_info_content}" _version_info_configured @ONLY)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/VersionInfo.h" "${_version_info_configured}")

# ---------------------------------------------------------------------------
# 编译期开关的运行期镜像（BuildConfig.h）
#
# BUILD_VISION / BUILD_ENGRAVING 只以 ENABLE_* 宏加在 UI2D / UI3D 目标上，EXE 看不见，
# 于是「这个功能有没有编进来」在运行期无法回答 —— 配置写了、许可放行了、模块没编译，
# 表现就是点了没反应且无日志。启动自检要靠这份镜像做 CMake/JSON/License 三侧交叉核对。
# ---------------------------------------------------------------------------
foreach(_bc_opt
        BUILD_UI3D BUILD_NESTING BUILD_HARDWARE BUILD_VISION BUILD_ENGRAVING
        BUILD_GEOMODELCORE APR_PYTHON_HOST BUILD_PYTHON APR_ENABLE_LICENSE)
    if(${_bc_opt})
        set(_bc_${_bc_opt} "true")
    else()
        set(_bc_${_bc_opt} "false")
    endif()
endforeach()

file(READ "${SRC_ROOT}/Common/BuildConfig.h.in" _build_config_content)
string(CONFIGURE "${_build_config_content}" _build_config_configured @ONLY)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/BuildConfig.h" "${_build_config_configured}")

# macOS: 生成 Info.plist。NSHighResolutionCapable 必须为 YES：非 bundle 的裸可执行文件
# 没有 Info.plist，macOS 会以 1x（低分辨率）合成窗口，而 Qt6 按 Retina(dpr=2) 渲染，
# 导致 GL 内容错位缩放并残留在视图角落（重复台面/网格、不均匀网格线）。
if(APPLE)
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in" _info_plist_content)
    string(CONFIGURE "${_info_plist_content}" _info_plist_configured @ONLY)
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/Info.plist" "${_info_plist_configured}")
endif()

add_executable(${APP_NAME}
    ${APRIL_SHELL_MAIN_SRC}
    ${MAIN_RESOURCES}
)

set(QT_COMPONENTS Core Gui Widgets OpenGLWidgets)
find_package(Qt${QT_VERSION_MAJOR} COMPONENTS ${QT_COMPONENTS} REQUIRED)
set(QT_LIBRARIES)
foreach(comp ${QT_COMPONENTS})
    list(APPEND QT_LIBRARIES Qt${QT_VERSION_MAJOR}::${comp})
endforeach()

set_target_properties(${APP_NAME} PROPERTIES
    AUTOMOC ON
    AUTOUIC OFF
    AUTORCC ON
    CONSOLE TRUE
    CXX_VISIBILITY_PRESET default
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_BUNDLE_NAME "${APP_NAME}"
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.april.${APP_NAME}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "1.0.0"
    MACOSX_BUNDLE_BUNDLE_VERSION "1.0.0"
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_BINARY_DIR}/Info.plist"
)

# 安装后的运行期查找路径（与 install() 布局一致：可执行文件在 bin/，
# 动态库也在 bin/；macOS 把 .app 放在安装前缀根目录，所以从
# Contents/MacOS 往上三级到前缀，再进 bin/）。
# 不设 INSTALL_RPATH 时，CMake 安装阶段会剥掉构建期的 rpath，装出来的
# April.app 因为找不到 libEngine2D/libEngineCommon 等 DLL 而启动失败。
if(APPLE)
    set_target_properties(${APP_NAME} PROPERTIES INSTALL_RPATH "@loader_path/../../../bin")
elseif(UNIX)
    set_target_properties(${APP_NAME} PROPERTIES INSTALL_RPATH "$ORIGIN")
endif()

# 运行时翻译文件部署：macOS 放进 bundle 的 Resources/translations（与 install 规则一致），
# 其它平台放在可执行文件旁 translations/。缺少这一步时发布版永远回退英文。
if(APR_TRANSLATIONS_QM_FILES)
    if(APPLE)
        add_custom_command(TARGET ${APP_NAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory
                "$<TARGET_BUNDLE_CONTENT_DIR:${APP_NAME}>/Resources/translations"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${APR_TRANSLATIONS_QM_FILES}
                "$<TARGET_BUNDLE_CONTENT_DIR:${APP_NAME}>/Resources/translations"
            COMMENT "Deploying translations into app bundle"
            VERBATIM
        )
    else()
        add_custom_command(TARGET ${APP_NAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory
                "$<TARGET_FILE_DIR:${APP_NAME}>/translations"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${APR_TRANSLATIONS_QM_FILES}
                "$<TARGET_FILE_DIR:${APP_NAME}>/translations"
            COMMENT "Deploying translations next to executable"
            VERBATIM
        )
    endif()
endif()

target_compile_features(${APP_NAME} PRIVATE cxx_std_17)

# Renderx 运行时资源：目录由 Renderx 自己导出，应用层不再拼渲染模块的
# 源码树路径。macOS bundle 化后应用二进制位于 Contents/MacOS，需要在该目录
# 再放一份。
if(RENDERX_RUNTIME_SHADER_DIR AND RENDERX_RUNTIME_FONT_DIR)
    file(GLOB _renderx_shader_files CONFIGURE_DEPENDS
        "${RENDERX_RUNTIME_SHADER_DIR}/*.vert"
        "${RENDERX_RUNTIME_SHADER_DIR}/*.frag"
        "${RENDERX_RUNTIME_SHADER_DIR}/*.comp")
    file(GLOB _renderx_font_files CONFIGURE_DEPENDS "${RENDERX_RUNTIME_FONT_DIR}/*.ttf")
    add_custom_command(TARGET ${APP_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${APP_NAME}>"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_renderx_shader_files} "$<TARGET_FILE_DIR:${APP_NAME}>/"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_renderx_font_files} "$<TARGET_FILE_DIR:${APP_NAME}>/"
        COMMENT "Copying Renderx shaders and fonts to app directory"
        VERBATIM
    )
endif()

target_include_directories(${APP_NAME}
    PRIVATE
        ${SHARED_PROJECT_INCLUDE_DIRS}
)
if(BUILD_CRASHHANDLER)
    target_include_directories(${APP_NAME} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/../CrashHandler"
    )
endif()

# UI3D 条件分支：构建目录列表后再统一应用
set(_app_project_include_dirs)
if(BUILD_UI3D)
    list(APPEND _app_project_include_dirs
        "${CMAKE_CURRENT_SOURCE_DIR}/../UI/3D/Include"
        "${CMAKE_CURRENT_SOURCE_DIR}/../UI/3D/Src"
    )
else()
    # UI3D 禁用时，使用预创建的桩头文件使 Main 模块可编译。
    # 桩文件位于 Main/Src/Stubs/ — 仅前向声明，无 Engine3D/Qt 依赖。
    list(APPEND _app_project_include_dirs "${CMAKE_CURRENT_SOURCE_DIR}/Src/Stubs")
endif()
if(BUILD_CRASHHANDLER)
    list(APPEND _app_project_include_dirs
        "${CMAKE_CURRENT_SOURCE_DIR}/../CrashHandler"
    )
endif()

# ============================================================================
# 应用目标公共编译配置
#
# April 与 AprilUi 必须使用完全相同的 include、宏与链接依赖：UI 代码依赖的
# 模块开关（BUILD_UI3D / BUILD_CAM / BUILD_RASTER / APR_PYTHON_HOST ...）
# 若两个目标不一致，会编出 ABI 不一致的实现。
# ============================================================================
function(april_apply_app_target_settings target)
    target_compile_features(${target} PRIVATE cxx_std_17)

    target_include_directories(${target}
        PRIVATE
            ${SHARED_PROJECT_INCLUDE_DIRS}
            ${_app_project_include_dirs}
    )
    if(BUILD_CRASHHANDLER)
        target_include_directories(${target} PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/../CrashHandler"
        )
    endif()

    target_link_libraries(${target}
        PRIVATE
            Utility
            License
    )
    if(BUILD_CRASHHANDLER)
        target_link_libraries(${target} PRIVATE CrashHandler)
    endif()

    target_link_libraries(${target}
        PRIVATE
            EngineCommon
            Engine2D
            EnginePersistence
            # 应用退出时要显式销毁 Metal 的进程级共享 Runtime
            # （AppBootstrapper::shutdown → RenderSessionHost::shutdownSharedRuntime）。
            # 此前只是经由 UI2D/UI3D 传递进来，属「用了但没声明」。
            RenderBridge
            UICommon
            UI2D
            Log
            FileIO
            ${QT_LIBRARIES}
    )

    # 客户化 UI 配置
    # 注意：APR_CLIENT_ID 已不再作为编译期宏注入。
    # 客户 ID 现由 UiClientContext 在运行时解析（环境变量 / QSettings / 默认值），
    # 同一份二进制可服务多个客户。这里只把默认客户 ID 传给安装包脚本使用。
    target_compile_definitions(${target} PRIVATE APR_DEFAULT_CLIENT_ID="${APR_DEFAULT_CLIENT_ID}")

    # 可选模块宏传播:通过 UI2D/UI3D 的 PUBLIC INTERFACE_COMPILE_DEFINITIONS 自动传播
    # Main 不再手工重复 ENABLE_NESTING / ENABLE_HARDWARE / ENABLE_GEOMODELCORE,
    # 这些宏影响公共头类型布局(SENE 必须让所有消费者看到一致的值)
    if(BUILD_NESTING)
        target_link_libraries(${target} PRIVATE Nesting)
    endif()

    # 位图导出（PNG/BMP）需要 Raster 光栅化库
    if(BUILD_RASTER)
        target_link_libraries(${target} PRIVATE Raster)
        target_compile_definitions(${target} PRIVATE ENABLE_RASTER_EXPORT_MAIN=1 BUILD_RASTER)
    endif()

    # CAM 工艺编译层：桥接 Engine2D → Cam::ToolpathJobInput → Cam::compile
    if(BUILD_CAM)
        target_link_libraries(${target} PRIVATE CAM)
        target_compile_definitions(${target} PRIVATE BUILD_CAM)
    endif()

    # 硬件抽象层:DeviceHost / MachineProfile 需要直接使用 Hw:: 接口装配设备。
    # ENABLE_HARDWARE 宏已通过 UI2D PUBLIC 自动传播,此处不再手工定义
    if(BUILD_HARDWARE)
        target_include_directories(${target}
            PRIVATE
                "${CMAKE_CURRENT_SOURCE_DIR}/../Hardware/Hardware/Include"
        )
        target_link_libraries(${target} PRIVATE Hardware)
    endif()

    # 视觉模块:宿主桥接层（VisionHostBridges）实现 Vis:: 的四个宿主接口，
    # 因此 Main 源码要直接 include Vision 头并链接 Vision.dll。
    # ENABLE_VISION 宏已通过 UI2D PUBLIC 自动传播,此处不再手工定义
    if(BUILD_VISION)
        target_include_directories(${target}
            PRIVATE
                "${CMAKE_CURRENT_SOURCE_DIR}/../Vision/Vision/Include"
        )
        target_link_libraries(${target} PRIVATE Vision)
    endif()

    if(BUILD_UI3D)
        target_link_libraries(${target} PRIVATE UI3D)
        # BUILD_UI3D 是顶层构建开关,UI2D/UI3D 都未 PUBLIC 传播此宏
        # (它们只是消费它来条件编译内部代码),Main 源码直接用 #if BUILD_UI3D,
        # 因此必须在 Main 这里手工定义
        target_compile_definitions(${target} PRIVATE BUILD_UI3D=1)
        # ENABLE_GEOMODELCORE 已通过 UI3D PUBLIC 自动传播(Main link UI3D PRIVATE),
        # 此处不再手工重复定义宏,但仍需 link GeoModelCore 因为 Workbench3D.cpp
        # 里直接 include 了 GeoModelCore 头文件
        if(BUILD_GEOMODELCORE)
            target_link_libraries(${target} PRIVATE GeoModelCore)
        endif()
    endif()
    # Engine3D 始终链接：Main 模块的 ImportService / SceneBuilder3D 等核心
    # 代码无条件依赖 Engine3D（SceneManager3D、AprMeshEntity），与 BUILD_UI3D 无关
    target_link_libraries(${target} PRIVATE Engine3D)

    if(APR_PYTHON_HOST)
        target_compile_definitions(${target} PRIVATE APR_PYTHON_HOST=1)
        target_compile_definitions(${target} PRIVATE "CMAKE_SOURCE_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/..\"")
        target_include_directories(${target}
            PRIVATE
                "${CMAKE_CURRENT_SOURCE_DIR}/../PythonHost/PythonHost/Include"
        )
        target_link_libraries(${target} PRIVATE PythonHost)
        add_dependencies(${target} PythonHost)
    endif()

    if(APR_PYBIND_CORE AND APR_PYTHON_HOST)
        add_dependencies(${target} AprPyBindCore)
    endif()

    if(MSVC)
        target_compile_options(${target} PRIVATE /utf-8 /FS)
        # dbghelp：崩溃回调中符号化调用栈（CrashHandlerBootstrap.cpp）。
        # 现场机器普遍没有 WinDbg/cdb，只留 .dmp 等于没有线索，
        # 因此崩溃时直接把带函数名与行号的调用栈打到 stderr。
        target_link_libraries(${target} PRIVATE dbghelp)
    endif()
endfunction()

# ---------------------------------------------------------------------------
# AprilCore：Main/Src/** 非 UI 静态库（Main/Src/Composition / Import / Export /
# Persistence / Hardware / Runtime / Bootstrap / Common / Platform / CAM /
# License / Vision ...），即 `Main/Src/UI` 之外的部分，且不含 main.cpp。
#
# 动机：AprilUi（UI）会引用非 UI 符号；把非 UI 也拆成库，
# customers/April / UiShell 的 AprilShell 才能独立链接，
# ApplicationCompositionRoot（在 AprilCore）才能装配 UiServices 等。
# 与 AprilUi 互相引用：组合根用 UI，UI 用非 UI；由最终 EXE 一起链接。
# ---------------------------------------------------------------------------
set(APRIL_CORE_SOURCES ${MAIN_APP_SOURCES})
list(FILTER APRIL_CORE_SOURCES EXCLUDE REGEX ".*/main\\.cpp$")

add_library(AprilCore STATIC
    ${APRIL_CORE_SOURCES}
    ${MAIN_APP_HEADERS}
)
set_target_properties(AprilCore PROPERTIES
    AUTOMOC ON
    AUTOUIC OFF
    AUTORCC OFF
    CXX_VISIBILITY_PRESET default
)
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${APRIL_CORE_SOURCES} ${MAIN_APP_HEADERS})
april_apply_app_target_settings(AprilCore)

# ---------------------------------------------------------------------------
# AprilUi：Main/Src/UI/** 静态库（M1）
#
# 新外壳（UiShell/customers/April）链接它即可复用现有工作台；April 仍是
# 完整可运行应用，只是 UI 源码改由静态库提供。
# ---------------------------------------------------------------------------
add_library(AprilUi STATIC
    ${APRIL_UI_SOURCES}
    ${APRIL_UI_HEADERS}
)
set_target_properties(AprilUi PROPERTIES
    AUTOMOC ON
    AUTOUIC OFF
    AUTORCC OFF
    CXX_VISIBILITY_PRESET default
)
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${APRIL_UI_SOURCES} ${APRIL_UI_HEADERS})
april_apply_app_target_settings(AprilUi)

# 对外暴露头文件目录与关键链接依赖，让 customers/April 等消费者能
# #include "UI/..." 并直接用 RenderViewport2D / Viewport3D / UiServices 等类型。
# （M3 框架移植；当前不保证编译，待 Engine 子模块处理后一并验证。）
target_include_directories(AprilUi
    PUBLIC
        "${SRC_ROOT}"
        "${UI_ROOT}"
        "${UI_ROOT}/Services"
        "${UI_ROOT}/Render"
        "${UI_ROOT}/Widgets"
)
target_link_libraries(AprilUi
    PUBLIC
        UICommon
        UI2D
        EngineCommon
        Engine2D
        EnginePersistence
        Engine3D
)
# 互相引用；最终 EXE 同时链接 AprilUi + AprilCore。
target_link_libraries(AprilUi PRIVATE AprilCore)
target_link_libraries(AprilCore PRIVATE AprilUi)

april_apply_app_target_settings(${APP_NAME})
target_include_directories(${APP_NAME} PRIVATE
    "${PROJECT_ROOT}/UiShell/main"
    "${PROJECT_BINARY_DIR}/UiShell/generated"
)
target_compile_definitions(${APP_NAME} PRIVATE
    UI_CUSTOMER_NAME="April"
    UI_APP_VERSION="${PROJECT_VERSION}"
    APR_PRODUCT_STARTUP=1
)
target_link_libraries(${APP_NAME} PRIVATE
    AprilUi AprilCore UiShell UiApril UiDialogs
)

if(APR_PYTHON_HOST)
    add_custom_command(TARGET ${APP_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/../Python"
            "$<TARGET_FILE_DIR:${APP_NAME}>/Python"
        COMMENT "Deploying Python package to output directory"
    )
endif()

# ============================================================================
# macOS App Bundle: 打包 pdftocairo + Ghostscript 依赖
# ============================================================================
if(APPLE AND NOT CMAKE_CROSSCOMPILING)
    # 查找 Homebrew 安装的工具
    find_program(PDTOCAIRO pdftocairo PATHS /opt/homebrew/bin /usr/local/bin)
    find_program(GHOSTSCRIPT gs PATHS /opt/homebrew/bin /usr/local/bin)

    if(PDTOCAIRO AND GHOSTSCRIPT)
        message(STATUS "Found pdftocairo: ${PDTOCAIRO}")
        message(STATUS "Found ghostscript: ${GHOSTSCRIPT}")

        # 配置 helper 脚本
        configure_file(
            ${CMAKE_CURRENT_SOURCE_DIR}/macOSBundleHelper.sh.in
            ${CMAKE_CURRENT_BINARY_DIR}/macOSBundleHelper.sh
        )
        file(COPY ${CMAKE_CURRENT_BINARY_DIR}/macOSBundleHelper.sh
            DESTINATION ${CMAKE_CURRENT_BINARY_DIR}
            FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE
        )

        set(RESOURCES_DIR $<TARGET_FILE_DIR:${APP_NAME}>/../Resources)
        set(BUNDLE_HELPER ${CMAKE_CURRENT_BINARY_DIR}/macOSBundleHelper.sh)

        add_custom_command(TARGET ${APP_NAME} POST_BUILD
            # 创建目录
            COMMAND ${CMAKE_COMMAND} -E make_directory ${RESOURCES_DIR}/bin
            COMMAND ${CMAKE_COMMAND} -E make_directory ${RESOURCES_DIR}/lib
            COMMAND ${CMAKE_COMMAND} -E make_directory ${RESOURCES_DIR}/share/ghostscript

            # 复制可执行文件
            COMMAND ${CMAKE_COMMAND} -E copy ${PDTOCAIRO} ${RESOURCES_DIR}/bin/pdftocairo
            COMMAND ${CMAKE_COMMAND} -E copy ${GHOSTSCRIPT} ${RESOURCES_DIR}/bin/gs

            # 执行 bundle helper 脚本
            COMMAND bash ${BUNDLE_HELPER} ${RESOURCES_DIR} ${PDTOCAIRO} ${GHOSTSCRIPT}

            COMMENT "Bundling pdftocairo + Ghostscript + deps into App Bundle"
        )
    else()
        message(WARNING "pdftocairo/gs not found - AI/PDF import will not work on other Macs. Install with: brew install poppler ghostscript")
    endif()
endif()

set(TRANSLATIONS_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../UI/Common/Translations")
set(TRANSLATIONS_DST_DIR "$<TARGET_FILE_DIR:${APP_NAME}>/translations")

if(TARGET UICommon_translations)
    add_dependencies(${APP_NAME} UICommon_translations)
endif()

file(GLOB TRANSLATION_QM_FILES CONFIGURE_DEPENDS "${TRANSLATIONS_SRC_DIR}/*.qm")

if(TRANSLATION_QM_FILES)
    # 翻译拷贝独立成目标，避免 exe 未重新链接时 POST_BUILD 不执行导致 bin 下 qm 陈旧
    set(TRANSLATIONS_COPY_STAMP "${CMAKE_CURRENT_BINARY_DIR}/translations_copy.stamp")
    add_custom_command(
        OUTPUT ${TRANSLATIONS_COPY_STAMP}
        COMMAND ${CMAKE_COMMAND} -E make_directory "${TRANSLATIONS_DST_DIR}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${TRANSLATION_QM_FILES}
            "${TRANSLATIONS_DST_DIR}/"
        COMMAND ${CMAKE_COMMAND} -E touch ${TRANSLATIONS_COPY_STAMP}
        DEPENDS ${TRANSLATION_QM_FILES} ${TRANSLATIONS_SRC_DIR}/.lupdate.stamp
        COMMENT "Copying translation .qm files to ${TRANSLATIONS_DST_DIR}"
    )
    add_custom_target(${APP_NAME}_translations_copy ALL DEPENDS ${TRANSLATIONS_COPY_STAMP})
    add_dependencies(${APP_NAME} ${APP_NAME}_translations_copy)
endif()

set(RESOURCES_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/resources")
set(RESOURCES_DST_DIR "$<TARGET_FILE_DIR:${APP_NAME}>/resources")

# Only copy resources if the source directory exists
if(EXISTS "${RESOURCES_SRC_DIR}")
    add_custom_command(TARGET ${APP_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${RESOURCES_DST_DIR}"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${RESOURCES_SRC_DIR}"
            "${RESOURCES_DST_DIR}"
        COMMENT "Copying resource files to ${RESOURCES_DST_DIR}"
    )
else()
    message(STATUS "Resources directory not found: ${RESOURCES_SRC_DIR}, skipping copy")
endif()

# ============ 部署第三方外部工具 (poppler / ghostscript) ============
# 从 ThirdParty/<tool>/<platform>/<arch>/ 下的 bin/ 和 lib/ 复制到输出目录
# 支持格式:
#   Windows: ThirdParty/poppler/windows/x64/bin/
#   Linux:   ThirdParty/poppler/linux/x86_64/{bin,lib}/
#   macOS:   ThirdParty/poppler/macos/arm64/{bin,lib}/ 或 macos/x86_64/
#
# 工作原理:
#   - Windows: dll 和 exe 都在 bin/，直接全部复制到输出目录
#   - Linux/macOS: bin/ 放可执行文件，lib/ 放依赖库；
#                  调用 PdfToSvgConverter 运行时会自动设置 LD_LIBRARY_PATH / DYLD_LIBRARY_PATH
set(APR_THIRDPARTY_TOOLS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../ThirdParty")

if(WIN32)
    set(_tools_platform "windows")
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(_tools_arch "x64")
    else()
        set(_tools_arch "x86")
    endif()
elseif(APPLE)
    set(_tools_platform "macos")
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64")
        set(_tools_arch "arm64")
    else()
        set(_tools_arch "x86_64")
    endif()
elseif(UNIX)
    set(_tools_platform "linux")
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|amd64")
        set(_tools_arch "x86_64")
    elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64")
        set(_tools_arch "arm64")
    else()
        set(_tools_arch "${CMAKE_SYSTEM_PROCESSOR}")
    endif()
endif()

# 要部署的工具列表（按优先级/依赖顺序）
set(_deploy_tools "poppler" "ghostscript")

foreach(_tool ${_deploy_tools})
    set(_tool_root_dir "${APR_THIRDPARTY_TOOLS_DIR}/${_tool}/${_tools_platform}/${_tools_arch}")
    set(_tool_bin_dir "${_tool_root_dir}/bin")
    set(_tool_lib_dir "${_tool_root_dir}/lib")

    set(_tool_deployed FALSE)

    # 部署 bin/ 目录
    if(EXISTS "${_tool_bin_dir}")
        file(GLOB _tool_bin_files CONFIGURE_DEPENDS "${_tool_bin_dir}/*")
        list(LENGTH _tool_bin_files _tool_bin_file_count)
        if(_tool_bin_file_count GREATER 0)
            # Windows: 直接复制到输出目录（dll + exe 在一起）
            if(WIN32)
                add_custom_command(TARGET ${APP_NAME} POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_directory
                        "${_tool_bin_dir}"
                        "$<TARGET_FILE_DIR:${APP_NAME}>"
                    COMMENT "Deploying ${_tool} binaries to output directory"
                )
            else()
                # Linux/macOS: 复制 bin/ 到输出目录的 bin/ 子目录，保持结构
                add_custom_command(TARGET ${APP_NAME} POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${APP_NAME}>/tools/${_tool}/bin"
                    COMMAND ${CMAKE_COMMAND} -E copy_directory
                        "${_tool_bin_dir}"
                        "$<TARGET_FILE_DIR:${APP_NAME}>/tools/${_tool}/bin"
                    COMMENT "Deploying ${_tool} bin/ to tools/${_tool}/bin"
                )
            endif()
            set(_tool_deployed TRUE)
            message(STATUS "  [Main] ${_tool} bin: ${_tool_bin_dir} (${_tool_bin_file_count} files)")
        else()
            message(STATUS "  [Main] ${_tool}: bin/ exists but empty (${_tool_bin_dir})")
        endif()
    else()
        message(STATUS "  [Main] ${_tool}: no bin/ directory at ${_tool_bin_dir}")
    endif()

    # 部署 lib/ 目录（仅 Linux/macOS）
    if(NOT WIN32 AND EXISTS "${_tool_lib_dir}")
        file(GLOB _tool_lib_files CONFIGURE_DEPENDS "${_tool_lib_dir}/*.so*" "${_tool_lib_dir}/*.dylib")
        list(LENGTH _tool_lib_files _tool_lib_file_count)
        if(_tool_lib_file_count GREATER 0)
            add_custom_command(TARGET ${APP_NAME} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${APP_NAME}>/tools/${_tool}/lib"
                COMMAND ${CMAKE_COMMAND} -E copy_directory
                    "${_tool_lib_dir}"
                    "$<TARGET_FILE_DIR:${APP_NAME}>/tools/${_tool}/lib"
                COMMENT "Deploying ${_tool} lib/ to tools/${_tool}/lib"
            )
            set(_tool_deployed TRUE)
            message(STATUS "  [Main] ${_tool} lib: ${_tool_lib_dir} (${_tool_lib_file_count} files)")
        endif()
    endif()

    if(NOT _tool_deployed)
        message(STATUS "  [Main] ${_tool}: nothing to deploy (will use system PATH if available)")
    endif()
endforeach()

deploy_qt_libraries(${APP_NAME} ${QT_VERSION_MAJOR})

apr_add_version_info(${APP_NAME} "${APP_NAME}" "April CAD Application")

option(APR_GENERATE_SYMBOLS "Generate debug symbols for crash analysis" ON)
if(APR_GENERATE_SYMBOLS)
    apr_add_debug_symbols(${APP_NAME})
endif()

message(STATUS "[Main]")
message(STATUS "  Application: ${APP_NAME}")
message(STATUS "  Version: ${PROJECT_VERSION}")
message(STATUS "  Platform: ${CMAKE_SYSTEM_NAME}(${CMAKE_SYSTEM_PROCESSOR})")
message(STATUS "  Build Type: ${CMAKE_BUILD_TYPE}")
message(STATUS "")
message(STATUS "----------------------------------------")

# 由唯一总开关 BUILD_TESTS 与 MAIN 模块键控制
apr_module_tests_enabled(MAIN _main_tests)
if(_main_tests AND GTest_FOUND)
    find_package(Qt6 COMPONENTS Test REQUIRED)
    file(GLOB MAIN_TEST_SOURCES CONFIGURE_DEPENDS
        "${UI_ROOT}/Test/*.cpp"
    )

    # ViewportRefreshTestsMain.cpp 是下方 ViewportRefreshTests 目标的专用入口
    # （自带 QApplication），进了 MainTests 会多出一个 main
    list(FILTER MAIN_TEST_SOURCES EXCLUDE REGEX ".*ViewportRefreshTestsMain\\.cpp$")

    # 排除使用过时 API 的测试文件
    # （历史遗留：这两个文件曾因 API 变更不再编译而被排除，实际等于测试被悄悄关掉。
    #   已改为适配当前 API 并重新纳入构建。）

    if(NOT BUILD_CAM)
        # 桥接层测试依赖 CAM/CamInputBridge，关闭 CAM 时同步排除
        list(FILTER MAIN_TEST_SOURCES EXCLUDE REGEX ".*CamBridgeTests\\.cpp$")
    endif()

    if(NOT BUILD_RASTER)
        # RasterExportDpiTests 调用 RasterExportHelper::rasterizeExport，而该实现
        # 在 BUILD_RASTER=OFF 时已从 MAIN_APP_SOURCES 里排除（见文件开头）。
        # 测试文件却由上面的 GLOB 无条件收进来，链接期必然报未解析符号，
        # MainTests 根本产不出来 —— 等于整套 Main 单测在 Raster 关闭的配置下全废。
        list(FILTER MAIN_TEST_SOURCES EXCLUDE REGEX ".*RasterExportDpiTests\\.cpp$")
    endif()

    if(BUILD_CAM AND BUILD_HARDWARE)
        # CamPlan → MotionPlan 发射器：纯数据翻译的单测，不依赖整机与设备
        list(APPEND MAIN_TEST_SOURCES
            "${SRC_ROOT}/CAM/Test/CamPlanEmitterTests.cpp"
        )
    endif()

    # Customer wiring under test: compile the production April workbench port and
    # left-toolbar registry directly so their regression tests exercise shipped code.
    list(APPEND MAIN_TEST_SOURCES
        "${PROJECT_ROOT}/UiShell/customers/April/panels/AprilWorkbench.cpp"
        "${PROJECT_ROOT}/UiShell/customers/April/ports/DrawToolSwitchRegistry.cpp"
    )

    if(NOT BUILD_UI3D)
        list(FILTER MAIN_TEST_SOURCES EXCLUDE REGEX ".*RenderWidget3DAdapterTests\\.cpp$")
        list(FILTER MAIN_TEST_SOURCES EXCLUDE REGEX ".*Scene3DRegressionTests\\.cpp$")
        list(FILTER MAIN_TEST_SOURCES EXCLUDE REGEX ".*FrameworkLifecycleTests\\.cpp$")
        list(FILTER MAIN_TEST_SOURCES EXCLUDE REGEX ".*TransformGizmo3DHitTests\\.cpp$")
        # 跨镜像 RTTI 守卫用 Engine3D 的图元做样本，没有 UI3D 时 Engine3D 不参与链接
        list(FILTER MAIN_TEST_SOURCES EXCLUDE REGEX ".*CrossImageRttiTests\\.cpp$")
    endif()

        # 测试目标编译全部源码（含 UI），因此使用拆分前的完整列表；
        # 它不链接 AprilUi，避免同一批 UI 符号在同一个可执行文件里出现两份。
        set(MAIN_TEST_DEP_SOURCES ${MAIN_ALL_SOURCES})
        # 测试目标必须使用 gtest_main 作为入口，而不能复用应用本身的 main.cpp
        # （否则 gtest 发现阶段会真正启动 GUI 应用并卡死，导致构建超时失败）。
        list(FILTER MAIN_TEST_DEP_SOURCES EXCLUDE REGEX ".*/main\\.cpp$")

        # M6：旧 UI 生产源码整体移到测试专用目录，覆盖由 MainTests 继续承担。
        # 这些文件不进入 AprilUi / April，只作为测试依赖源码参与编译。
        file(GLOB_RECURSE LEGACY_UI_TEST_SOURCES CONFIGURE_DEPENDS
            "${SRC_ROOT}/UI/Test/LegacyUI/*.cpp"
        )
        if(NOT BUILD_UI3D)
            list(FILTER LEGACY_UI_TEST_SOURCES EXCLUDE REGEX ".*Workbench3D\\.cpp$")
        endif()
        list(APPEND MAIN_TEST_DEP_SOURCES ${LEGACY_UI_TEST_SOURCES})

    # P2 测试扩展: 添加 protobuf 生成的源文件以支持 AprEntitySerializer 测试
    # 生成目录由 FileIO target 通过 INTERFACE_APR_PROTO_GEN_DIR 属性暴露，位于构建树中
    get_target_property(_proto_gen_dir FileIO INTERFACE_APR_PROTO_GEN_DIR)
    if(NOT _proto_gen_dir)
        message(FATAL_ERROR "FileIO target does not expose INTERFACE_APR_PROTO_GEN_DIR property, cannot locate protobuf generated sources")
    endif()
    set(PROTO_GEN_SRC "${_proto_gen_dir}/AprDocument.pb.cc")
    # 标记为生成文件，避免 CMake 配置阶段检查文件是否存在（实际由 FileIO 的 protobuf_generate 在构建期产出）
    set_source_files_properties(${PROTO_GEN_SRC} PROPERTIES GENERATED TRUE)

    # 原「P5 测试扩展: 添加 BaseTool.cpp」已撤销：BaseTool 现为 UI2D_API 导出类
    # （UI2D/Include/UI2D/DrawTools/BaseTool.h），UI2D.lib 已含其全部非内联符号。
    # 测试目标再编一份会与 UI2D.lib 撞符号，链接报 LNK2005（BaseTool::onMouseMove）。

    find_package(protobuf CONFIG REQUIRED)

    add_executable(MainTests
        ${MAIN_TEST_SOURCES}
        ${MAIN_TEST_DEP_SOURCES}
        ${PROTO_GEN_SRC}
        ${SRC_ROOT}/UI/Test/LegacyUI/UI/ClientConfig/ExampleCustomPanel.h
        ${SRC_ROOT}/UI/Test/LegacyUI/UI/ClientConfig/configs.qrc
        ${SRC_ROOT}/UI/Test/LegacyUI/UI/ClientConfig/branding/branding.qrc
    )

    target_compile_features(MainTests PRIVATE cxx_std_17)

    # M3 场景模型替换：SceneDocument2D 序列化格式与 id 稳定性的存档基准。
    # 替换前后跑同一批用例，比对这份 JSON（含字节哈希与逐条 id/类型/名称）。
    target_compile_definitions(MainTests PRIVATE
        SCENE_DOC2D_CONTRACT_GOLDEN="${UI_ROOT}/Test/data/scene_document_2d_contract.json")

    target_include_directories(MainTests
        PRIVATE
            ${SHARED_PROJECT_INCLUDE_DIRS}
            "${SRC_ROOT}/UI/Test/LegacyUI"
            "${SRC_ROOT}/UI/Test/LegacyUI/UI"
            "${SRC_ROOT}/UI/Test/LegacyUI/UI/ClientConfig"
            "${SRC_ROOT}/UI/Test/LegacyUI/UI/Workbench"
            "${SRC_ROOT}/UI/Test/LegacyUI/UI/Services"
            "${SRC_ROOT}/Persistence"
            "${SRC_ROOT}/Persistence/Repositories"
            "${SRC_ROOT}/Import"
            "${SRC_ROOT}/Export"
            "${CMAKE_CURRENT_SOURCE_DIR}/../FileIO/FileIO/Src"
            # AprEntitySerializer / 旧档案迁移回归测试需要 AprDocument.pb.h（构建期生成）
            "${_proto_gen_dir}"
    )
if(BUILD_CRASHHANDLER)
    target_include_directories(MainTests
        PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/../CrashHandler"
    )
endif()

# MainTests 专用补充目录（始终包含 UI3D）
set(_test_project_include_dirs
    "${CMAKE_CURRENT_SOURCE_DIR}/../UI/3D/Include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../UI/3D/Src"
    "${PROJECT_ROOT}/UiShell/include"
    "${PROJECT_ROOT}/UiShell/customers/April"
)
if(BUILD_CRASHHANDLER)
    list(APPEND _test_project_include_dirs
        "${CMAKE_CURRENT_SOURCE_DIR}/../CrashHandler"
    )
endif()

target_include_directories(MainTests PRIVATE ${_test_project_include_dirs})

    target_link_libraries(MainTests
        PRIVATE
            Utility
            License
            EngineCommon
)
if(BUILD_CRASHHANDLER)
    target_link_libraries(MainTests PRIVATE CrashHandler)
endif()

if(BUILD_VISION)
    # MainTests 编译 Main 的全部源码，其中 VisionHostBridges 需要 Vision 的头与
    # DLL；主应用目标已加过同一路径，测试目标此前缺失，导致开启 Vision 时链接失败
    target_include_directories(MainTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../Vision/Vision/Include")
    target_link_libraries(MainTests PRIVATE Vision)
endif()

target_link_libraries(MainTests
        PRIVATE
            Engine2D
            EnginePersistence
            UICommon
            UI2D
            Log
            # 合成 ID 号段隔离回归测试用 RenderBridge 的中性离屏工厂建 Null 设备 + 假场景
            RenderBridge
            FileIO
            protobuf::libprotobuf-lite
            ${QT_LIBRARIES}
            Qt6::Test
            GTest::gtest
            GTest::gtest_main
            GTest::gmock
    )

    if(WIN32)
        # MainTests 编译了全部 MAIN_APP_SOURCES，其中 CrashHandlerBootstrap.cpp 的
        # printSymbolizedBacktrace 依赖 dbghelp。主程序在上面已单独链接，测试目标必须同步，
        # 否则出现 LNK2019 __imp_SymInitialize。
        target_link_libraries(MainTests PRIVATE dbghelp)
    endif()

    if(BUILD_RASTER)
        # MainTests 同样编入 RasterExportHelper.cpp 等位图导出源文件，
        # 必须与主应用一样链接 Raster，否则出现 LNK2019 Raster_CreateImage 等未解析外部符号
        target_link_libraries(MainTests PRIVATE Raster)
        # 位图 → 扫描线刀路装配在 CamInputBridge 里按 BUILD_RASTER 条件编译，
        # 测试目标必须拿到同一开关，否则与主应用 ABI/行为不一致
        target_compile_definitions(MainTests PRIVATE BUILD_RASTER)
    endif()

    if(BUILD_CAM)
        # MainTests 编入全部 MAIN_APP_SOURCES（含 CamInputBridge.cpp），必须同步链接 CAM
        target_link_libraries(MainTests PRIVATE CAM)
        target_compile_definitions(MainTests PRIVATE BUILD_CAM)
    endif()


    if(BUILD_UI3D)
        target_link_libraries(MainTests PRIVATE Engine3D UI3D)
        target_compile_definitions(MainTests PRIVATE BUILD_UI3D=1)
        if(BUILD_GEOMODELCORE)
            target_compile_definitions(MainTests PRIVATE ENABLE_GEOMODELCORE)
            target_link_libraries(MainTests PRIVATE GeoModelCore)
        endif()
    endif()

    if(BUILD_NESTING)
        target_compile_definitions(MainTests PRIVATE ENABLE_NESTING)
        target_link_libraries(MainTests PRIVATE Nesting)
    endif()

    # 硬件抽象层：必须与应用目标用同一套宏，否则 DeviceHost.cpp 在两个目标里
    # 编出来的是不同实现（一个真装配、一个空壳），测试就测不到真实行为。
    if(BUILD_HARDWARE)
        target_compile_definitions(MainTests PRIVATE ENABLE_HARDWARE)
        target_include_directories(MainTests
            PRIVATE
                "${CMAKE_CURRENT_SOURCE_DIR}/../Hardware/Hardware/Include"
        )
        target_link_libraries(MainTests PRIVATE Hardware)
    endif()


    # 客户化 UI 配置（测试目标同样需要访问资源）
    # 客户 ID 在运行时解析，测试可通过 UiClientContext::setClientIdOverride() 指定
    target_compile_definitions(MainTests PRIVATE APR_DEFAULT_CLIENT_ID="${APR_DEFAULT_CLIENT_ID}")

    set_target_properties(MainTests PROPERTIES
        AUTOMOC ON
        AUTOUIC OFF
        AUTORCC ON
    )

    deploy_qt_libraries(MainTests ${QT_VERSION_MAJOR})

    if(MSVC)
        set_target_properties(MainTests PROPERTIES
            LINK_FLAGS "/OPT:NOREF /OPT:NOICF"
        )
        target_compile_options(MainTests PRIVATE /utf-8 /FS)
    endif()

    gtest_discover_tests(MainTests DISCOVERY_TIMEOUT 120)

    message(STATUS "[Main Tests]")
    message(STATUS "")
endif()

# ============================================================================
# 数据库表结构引导测试（与 MainTests 共用 MAIN 模块键的独立目标）
# ============================================================================
# 单独开一个目标的原因：这批用例只依赖 DatabaseBootstrapper 与 EnginePersistence，
# 而 MainTests 会把整个 Main 应用源码拖进 unity 编译，容易被无关测试文件的
# 匿名命名空间同名类型冲突阻塞。独立目标可快速、稳定地验证建表逻辑。
if(_main_tests AND GTest_FOUND)
    add_executable(DatabaseSchemaTests
        "${UI_ROOT}/Test/DatabaseSchemaTests.cpp"
        "${SRC_ROOT}/Persistence/DatabaseBootstrapper.cpp"
    )
    target_compile_features(DatabaseSchemaTests PRIVATE cxx_std_17)
    target_include_directories(DatabaseSchemaTests PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}"   # 配置期生成的 VersionInfo.h
        "${SRC_ROOT}"
        "${SRC_ROOT}/Persistence"
        "${PROJECT_ROOT}/Engine/Persistence/Include"
        "${PROJECT_ROOT}/Log/Log/Include"
        "${PROJECT_ROOT}/Utility/Utility/Include"
    )
    target_link_libraries(DatabaseSchemaTests PRIVATE
        EnginePersistence
        Log
        Utility
        GTest::gtest
        GTest::gtest_main
    )
    if(MSVC)
        target_compile_options(DatabaseSchemaTests PRIVATE /utf-8 /FS)
    endif()
    gtest_discover_tests(DatabaseSchemaTests
        DISCOVERY_MODE PRE_TEST
        WORKING_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
    )
    set_property(TARGET DatabaseSchemaTests PROPERTY FOLDER "Tests/Main")
endif()

# 位图导出用例由 MAIN_TEST_SOURCES 的 GLOB 自动收录，不再单独开目标

# ============================================================================
# 视口刷新契约测试（使用 VIEWPORT_REFRESH 模块键的独立目标）
# ============================================================================
# 单独开一个目标的原因：MainTests 会把整个 Main 应用源码拖进编译，而这批刷新
# 契约用例只依赖 SceneRefreshCoordinator 等几个实现文件。
# 由唯一总开关 BUILD_TESTS 与 VIEWPORT_REFRESH 模块键控制。
apr_module_tests_enabled(VIEWPORT_REFRESH _viewport_tests)
if(_viewport_tests AND GTest_FOUND)
    add_executable(ViewportRefreshTests
        "${UI_ROOT}/Test/ViewportRefreshRegressionTests.cpp"
        "${UI_ROOT}/Test/ViewportRefreshTestsMain.cpp"   # 自带 QApplication 的入口
        "${UI_ROOT}/Render/SceneRefreshCoordinator.cpp"
        "${UI_ROOT}/Render/BitmapReconciler.cpp"
        "${UI_ROOT}/Render/TextReconciler.cpp"
        "${UI_ROOT}/Render/EntityIdLabelReconciler.cpp"
        "${UI_ROOT}/Test/EntityIdLabelReconcilerTests.cpp"
        "${UI_ROOT}/Render/RenderSubmitScheduler.cpp"
    )
    target_compile_features(ViewportRefreshTests PRIVATE cxx_std_17)
    # SceneRefreshCoordinator 有 Q_OBJECT：moc 产物必须为这个目标单独生成一次
    set_target_properties(ViewportRefreshTests PROPERTIES AUTOMOC ON)
    target_include_directories(ViewportRefreshTests PRIVATE
        "${SRC_ROOT}"                    # "UI/Render/SceneRefreshCoordinator.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/../UI/2D/Include"    # "RenderWidget.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/../UI/Common/Include"
        "${CMAKE_CURRENT_SOURCE_DIR}/../Engine/Common/Include"
        "${CMAKE_CURRENT_SOURCE_DIR}/../Engine/2D/Include"
        "${CMAKE_CURRENT_SOURCE_DIR}/../Log/Log/Include"
        "${CMAKE_CURRENT_SOURCE_DIR}/../Utility/Utility/Include"
    )
    target_link_libraries(ViewportRefreshTests PRIVATE
        UI2D
        Engine2D
        EngineCommon
        UICommon
        Log
        Utility
        GTest::gtest
        Qt${QT_VERSION_MAJOR}::Core Qt${QT_VERSION_MAJOR}::Gui Qt${QT_VERSION_MAJOR}::Widgets
    )
    if(MSVC)
        target_compile_options(ViewportRefreshTests PRIVATE /utf-8 /FS)
    endif()
    apr_deploy_qt_dlls(ViewportRefreshTests)
    gtest_discover_tests(ViewportRefreshTests
        DISCOVERY_MODE PRE_TEST
        WORKING_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
    )
    set_property(TARGET ViewportRefreshTests PROPERTY FOLDER "Tests/Main")
endif()

# ============================================================================
# 场景编辑集成回归测试（使用 SCENE_EDIT 模块键的独立目标）
# ============================================================================
# 单独开一个目标的原因：这批用例只走 Engine2D 的公开接口（SceneEditService /
# UndoRedoManager / DocumentTransaction），完全不依赖 Qt，而 MainTests 会把整个
# Main 应用源码拖进编译。独立目标既能秒级迭代，又不引入 Qt 依赖。
# 由唯一总开关 BUILD_TESTS 与 SCENE_EDIT 模块键控制。
# 注：本文件同样会被 MainTests 的 Test/*.cpp 通配收录，MAIN 模块键放行时
#     两处都会跑到，这是本工程既有约定（ViewportRefreshRegressionTests.cpp 亦然）。
apr_module_tests_enabled(SCENE_EDIT _scene_edit_tests)
if(_scene_edit_tests AND GTest_FOUND)
    add_executable(SceneEditIntegrationTests
        "${UI_ROOT}/Test/SceneEditIntegrationTests.cpp"
    )
    target_compile_features(SceneEditIntegrationTests PRIVATE cxx_std_17)
    target_include_directories(SceneEditIntegrationTests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/../Engine/2D/Include"
        "${CMAKE_CURRENT_SOURCE_DIR}/../Engine/Common/Include"
        "${CMAKE_CURRENT_SOURCE_DIR}/../Log/Log/Include"
        "${CMAKE_CURRENT_SOURCE_DIR}/../Utility/Utility/Include"
    )
    target_link_libraries(SceneEditIntegrationTests PRIVATE
        Engine2D
        EngineCommon
        Log
        Utility
        GTest::gtest
        GTest::gtest_main
    )
    if(MSVC)
        target_compile_options(SceneEditIntegrationTests PRIVATE /utf-8 /FS)
    endif()
    apr_deploy_qt_dlls(SceneEditIntegrationTests)
    gtest_discover_tests(SceneEditIntegrationTests
        DISCOVERY_MODE PRE_TEST
        WORKING_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
    )
    set_property(TARGET SceneEditIntegrationTests PROPERTY FOLDER "Tests/Main")
endif()