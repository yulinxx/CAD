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

if(NOT BUILD_CRASHHANDLER)
    # 崩溃捕获启动文件：无条件 include CrashHandler 头，OFF 时必须排除
    # （同时 CrashHandler 目标也不会创建，链接器会报 undefined）
    list(FILTER MAIN_APP_SOURCES EXCLUDE REGEX ".*/Src/Common/CrashHandlerBootstrap\\.cpp")
endif()

# macOS 平台专用 Objective-C++ 文件：.mm 已被上面的 glob 自动收集。
# 但需要排除非 macOS 平台的 .mm 文件
if(NOT APPLE)
    list(FILTER MAIN_APP_SOURCES EXCLUDE REGEX ".*\\.mm$")
endif()

# .mm 文件包含 Obj-C 头文件，不能与 C++ 文件混在同一个 Unity batch 中

# 新增属性测试独立编译，避免改变 unity 分批边界影响其它测试文件
set_source_files_properties(
    "${CMAKE_CURRENT_SOURCE_DIR}/Src/UI/Test/EntityPolygonPropertyTests.cpp"
    PROPERTIES SKIP_UNITY_BUILD_INCLUSION ON
)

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
# 生产架构分层：Main 只提供 CAD 应用能力，宿主与客户 UI 由 UiShell 负责。
#
# Main/Src/UI 与组合/启动接线由 UiShell 客户模块持有，Main 不再生成历史 UI 库。
#
# 这样生产入口只有 UiShell/main，客户模块是唯一的 UI 组合根；
# Engine/CAM/FileIO/Render 等能力仍保留在 CadApplication 中。
# ---------------------------------------------------------------------------
set(MAIN_ALL_SOURCES ${MAIN_APP_SOURCES})
set(CAD_CUSTOMER_UI_SOURCES "")
set(CAD_APPLICATION_SOURCES "")
set(MAIN_APP_SOURCES "")
foreach(_src IN LISTS MAIN_ALL_SOURCES)
    string(FIND "${_src}" "${UI_ROOT}/" _ui_prefix_pos)
    if(_ui_prefix_pos EQUAL 0
        OR _src MATCHES "${SRC_ROOT}/Composition/"
        OR _src MATCHES "${SRC_ROOT}/Startup/"
        OR _src MATCHES "${SRC_ROOT}/Common/AppInitializer\\.cpp$"
        OR _src MATCHES "${SRC_ROOT}/Common/CrashHandlerBootstrap\\.cpp$")
        list(APPEND CAD_CUSTOMER_UI_SOURCES "${_src}")
    else()
        list(APPEND CAD_APPLICATION_SOURCES "${_src}")
    endif()
endforeach()
set(MAIN_APP_SOURCES ${CAD_APPLICATION_SOURCES})

# Main 子目录与 UiShell/customers/<客户> 是兄弟目录，使用 INTERNAL cache
# 传递客户侧实现源码清单，生产构建不再依赖历史 UI 库目标。
# 变量名保持客户无关；APRIL_CUSTOMER_UI_SOURCES 仅为历史别名的兼容保留。
set(CAD_CUSTOMER_UI_SOURCES "${CAD_CUSTOMER_UI_SOURCES}" CACHE INTERNAL
    "Main sources owned by the selected UiShell customer" FORCE)
set(APRIL_CUSTOMER_UI_SOURCES "${CAD_CUSTOMER_UI_SOURCES}" CACHE INTERNAL
    "Deprecated alias of CAD_CUSTOMER_UI_SOURCES" FORCE)
unset(_ui_prefix_pos)

set(MAIN_APP_HEADERS
    ${SRC_ROOT}/Common/VersionInfo.h.in
)

# 客户侧资源由 UiShell/customers/April 显式挂载；Main 不再创建宿主。
set(APRIL_UI_HEADERS "")

# 生成文件属于 CadApplication/客户模块公共契约，不能依附旧宿主配置。
set(APP_NAME "April")
set(APP_ORGANIZATION_NAME "April")
set(APP_ORGANIZATION_DOMAIN "april-cad.com")
string(TIMESTAMP APP_BUILD_TIME "%Y-%m-%d %H:%M:%S" UTC)
string(TIMESTAMP APP_BUILD_DATE "%Y-%m-%d" UTC)
file(READ "${SRC_ROOT}/Common/VersionInfo.h.in" _version_info_content)
string(CONFIGURE "${_version_info_content}" _version_info_configured @ONLY)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/VersionInfo.h" "${_version_info_configured}")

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
set(CAD_GENERATED_INCLUDE_DIR "${CMAKE_CURRENT_BINARY_DIR}" CACHE INTERNAL
    "Generated headers shared by CadApplication and UiShell customers" FORCE)

set(QT_COMPONENTS Core Gui Widgets OpenGLWidgets)
find_package(Qt${QT_VERSION_MAJOR} COMPONENTS ${QT_COMPONENTS} REQUIRED)
set(QT_LIBRARIES)
foreach(_qt_component IN LISTS QT_COMPONENTS)
    list(APPEND QT_LIBRARIES Qt${QT_VERSION_MAJOR}::${_qt_component})
endforeach()

set(_app_project_include_dirs)
if(BUILD_UI3D)
    list(APPEND _app_project_include_dirs
        "${CMAKE_CURRENT_SOURCE_DIR}/../UI/3D/Include"
        "${CMAKE_CURRENT_SOURCE_DIR}/../UI/3D/Src")
else()
    list(APPEND _app_project_include_dirs "${CMAKE_CURRENT_SOURCE_DIR}/Src/Stubs")
endif()

# ============================================================================
# 应用目标公共编译配置：只服务 CadApplication 等应用层目标。
function(april_apply_app_target_settings target)
    target_compile_features(${target} PRIVATE cxx_std_17)

    target_include_directories(${target}
        PRIVATE
            ${SHARED_PROJECT_INCLUDE_DIRS}
            ${_app_project_include_dirs}
    )
    target_link_libraries(${target}
        PRIVATE
            Utility
            License
    )
    if(BUILD_CRASHHANDLER)
        target_link_libraries(${target} PRIVATE CrashHandler)
        target_compile_definitions(${target} PRIVATE BUILD_CRASHHANDLER=1)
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
# CadApplication：CAD 领域与应用服务库。
add_library(CadApplication STATIC
    ${MAIN_APP_SOURCES}
    ${MAIN_APP_HEADERS}
)
set_target_properties(CadApplication PROPERTIES
    AUTOMOC ON
    AUTOUIC OFF
    AUTORCC OFF
    CXX_VISIBILITY_PRESET default
)
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${MAIN_APP_SOURCES} ${MAIN_APP_HEADERS})
april_apply_app_target_settings(CadApplication)

# 客户模块会直接编译客户 UI/组合源码；公开公共 include 与 CAD 依赖，
# 让客户扩展只需依赖 CadApplication + UiContract，不再拼接旧双库。
target_include_directories(CadApplication PUBLIC
    "${SRC_ROOT}"
    "${UI_ROOT}"
    "${UI_ROOT}/Services"
    "${UI_ROOT}/Render"
    "${UI_ROOT}/Widgets"
)
target_link_libraries(CadApplication PUBLIC
    UICommon
    UI2D
    EngineCommon
    Engine2D
    EnginePersistence
    Engine3D
)
set(CAD_APPLICATION_TARGET "CadApplication" CACHE INTERNAL
    "CAD application services target consumed by UiShell customers" FORCE)

# ============================================================================
# 下面是 MainTests / 专项测试目标；它们继续使用 MAIN_ALL_SOURCES，
# 不参与生产入口装配。
apr_module_tests_enabled(MAIN _main_tests)
apr_module_tests_enabled(VIEWPORT_REFRESH _viewport_tests)
apr_module_tests_enabled(SCENE_EDIT _scene_edit_tests)

if(_main_tests AND GTest_FOUND)
    find_package(Qt6 COMPONENTS Test REQUIRED)
    file(GLOB MAIN_TEST_SOURCES CONFIGURE_DEPENDS
        "${UI_ROOT}/Test/*.cpp"
    )

    # ViewportRefreshTestsMain.cpp 是下方 ViewportRefreshTests 目标的专用入口
    # （自带 QApplication），进了 MainTests 会多出一个 main
    list(FILTER MAIN_TEST_SOURCES EXCLUDE REGEX ".*ViewportRefreshTestsMain\\.cpp$")

    # 下方独立目标始终构建数据库结构测试，MainTests 不再重复编译同一源码。
    list(REMOVE_ITEM MAIN_TEST_SOURCES
        "${UI_ROOT}/Test/DatabaseSchemaTests.cpp"
    )

    # 专项测试目标启用时，对应源码仅编入该目标；专项模块关闭时仍由 MainTests
    # 保留相同覆盖，避免因测试归属调整而漏跑。
    if(_viewport_tests)
        list(REMOVE_ITEM MAIN_TEST_SOURCES
            "${UI_ROOT}/Test/ViewportRefreshRegressionTests.cpp"
            "${UI_ROOT}/Test/EntityIdLabelReconcilerTests.cpp"
        )
    endif()
    if(_scene_edit_tests)
        list(REMOVE_ITEM MAIN_TEST_SOURCES
            "${UI_ROOT}/Test/SceneEditIntegrationTests.cpp"
        )
    endif()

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

        # UiCad 存在时（BUILD_UI_SHELL=ON），共享 CAD UI 只由 UiCad 编译一次，
        # 测试目标链接它而不是重编同一批源码；否则退回拆分前的完整列表。
        if(BUILD_UI_SHELL)
            set(MAIN_TEST_DEP_SOURCES ${CAD_APPLICATION_SOURCES})
        else()
            set(MAIN_TEST_DEP_SOURCES ${MAIN_ALL_SOURCES})
        endif()
        # 测试目标必须使用 gtest_main 作为入口，而不能复用应用本身的 main.cpp
        # （否则 gtest 发现阶段会真正启动 GUI 应用并卡死，导致构建超时失败）。
        list(FILTER MAIN_TEST_DEP_SOURCES EXCLUDE REGEX ".*/main\\.cpp$")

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
    )

    target_compile_features(MainTests PRIVATE cxx_std_17)

    # M3 场景模型替换：SceneDocument2D 序列化格式与 id 稳定性的存档基准。
    # 替换前后跑同一批用例，比对这份 JSON（含字节哈希与逐条 id/类型/名称）。
    target_compile_definitions(MainTests PRIVATE
        SCENE_DOC2D_CONTRACT_GOLDEN="${UI_ROOT}/Test/data/scene_document_2d_contract.json"
        # MainTests 直接编译 UiShell 客户实现（AprilWorkbench 等）与 Main UI 源码，
        # 客户类定义必须按“导出”编译，避免 UI_CUSTOMER_API 解析成 dllimport。
        UI_CUSTOMER_EXPORTS)

    target_include_directories(MainTests
        PRIVATE
            ${SHARED_PROJECT_INCLUDE_DIRS}
            "${SRC_ROOT}/Persistence"
            "${SRC_ROOT}/Persistence/Repositories"
            "${SRC_ROOT}/Import"
            "${SRC_ROOT}/Export"
            "${CMAKE_CURRENT_SOURCE_DIR}/../FileIO/FileIO/Src"
            # AprEntitySerializer / 旧档案迁移回归测试需要 AprDocument.pb.h（构建期生成）
            "${_proto_gen_dir}"
    )
# MainTests 专用补充目录（始终包含 UI3D）
set(_test_project_include_dirs
    "${CMAKE_CURRENT_SOURCE_DIR}/../UI/3D/Include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../UI/3D/Src"
    "${PROJECT_ROOT}/UiShell/include"
    "${PROJECT_ROOT}/UiShell/customers/April"
    # AprilWorkbench 等客户源直接编进 MainTests，端口实现在共享层。
    "${PROJECT_ROOT}/UiShell/customers/_shared"
    "${PROJECT_ROOT}/UiShell/customers/_shared/ports"
)

target_include_directories(MainTests PRIVATE ${_test_project_include_dirs})

    target_link_libraries(MainTests
        PRIVATE
            Utility
            License
            EngineCommon
)

    # 共享 CAD UI / 组合根 / 启动实现在 UiCad 中；由 UiShell 子目录创建。
    if(BUILD_UI_SHELL)
        target_link_libraries(MainTests PRIVATE UiCad)
    endif()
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
            GTest::gtest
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

    apr_register_gtest(MainTests)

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
    apr_register_gtest(DatabaseSchemaTests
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
# 启用后相关源码仅编入本目标；未启用时由 MAIN 模块的 MainTests 保留覆盖。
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
    apr_register_gtest(ViewportRefreshTests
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
# 启用后该源码仅编入本目标；未启用时由 MAIN 模块的 MainTests 保留覆盖。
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
    apr_register_gtest(SceneEditIntegrationTests
        WORKING_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
    )
    set_property(TARGET SceneEditIntegrationTests PROPERTY FOLDER "Tests/Main")
endif()
