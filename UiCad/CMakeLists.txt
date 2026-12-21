# ============================================================
# UiCad：共享 CAD UI（场景/选择/属性/命令/撤销/导入导出/
# 视口适配/标准组合根/产品启动策略）。
#
# 源码归 UiCad 所有；客户库只链接本目标并保留本客户的 UI 差异。
# 公共 include 根只有 UiCad/include（UiCad/... 公共窄接口与 Kit 头）；
# 内部实现目录与 Main/Src 不会作为 PUBLIC 路径传播给客户。
# ============================================================
add_library(UiCad STATIC)

file(GLOB_RECURSE _uicad_ui_sources CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/UI/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/UI/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Composition/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Composition/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Startup/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Startup/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Common/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Common/*.h")
# 测试源码由各自测试目标编译，不进生产库。
list(FILTER _uicad_ui_sources EXCLUDE REGEX "/src/UI/Test/")
list(FILTER _uicad_ui_sources EXCLUDE REGEX "Tests\\.cpp$")

# 顶层入口（Runtime.cpp 等）：非递归 glob，避免与上面的目录收集重复。
file(GLOB _uicad_runtime_sources CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h")

file(GLOB_RECURSE _uicad_shared_sources CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/ports/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/ports/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/commands/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/commands/*.h")
# CommandIds.cpp 由 UiCadCommandIds 单独编译（供 AprilX OFF 轻量链接），避免重复符号。
list(FILTER _uicad_shared_sources EXCLUDE REGEX "/commands/CommandIds\.cpp$")

file(GLOB_RECURSE _uicad_services_sources CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Services/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Services/*.h")

# 客户迁移进 UiCad 的标准客户端适配（P1 WP2）：场景树/拖放/命令状态/面板适配/急停。
file(GLOB_RECURSE _uicad_client_sources CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Client/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Client/*.h")

# 阵列算法纵切片（P1 WP2）：从 April/algorithm 迁入，内部可依赖 Engine。
file(GLOB_RECURSE _uicad_algorithms_sources CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Algorithms/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Algorithms/*.h")

# 多文档引擎核心（P1 WP3）：从 AprilX/ports 迁入，内部可依赖 Engine。
file(GLOB_RECURSE _uicad_multidoc_sources CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/MultiDoc/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/MultiDoc/*.h")

target_sources(UiCad PRIVATE
    ${_uicad_ui_sources}
    ${_uicad_shared_sources}
    ${_uicad_services_sources}
    ${_uicad_client_sources}
    ${_uicad_algorithms_sources}
    ${_uicad_multidoc_sources}
    ${_uicad_runtime_sources}
    # 公共头中的 Q_OBJECT 类需纳入 AUTOMOC 扫描。
    "${CMAKE_CURRENT_SOURCE_DIR}/include/UiCad/Ports/ApplyingAlgorithmService.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/UiCad/Kit/SceneTreePanel.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/UiCad/Client/SceneTreeBinding.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/UiCad/Client/FileDropHandler.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/UiCad/Client/CommandStateBridge.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/UiCad/Client/EmergencyStopOverlay.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/UiCad/Client/EmergencyStopShellBinding.h")

set_target_properties(UiCad PROPERTIES
    AUTOMOC ON
    AUTOUIC OFF
    AUTORCC OFF
    UNITY_BUILD OFF
    CXX_VISIBILITY_PRESET default
    POSITION_INDEPENDENT_CODE ON)

# 这批源码里定义了 UI_CUSTOMER_API 类；与客户库的编译方式一致，
# 必须按“导出”编译，否则 Windows 上解析成 dllimport。
target_compile_definitions(UiCad PRIVATE UI_CUSTOMER_EXPORTS)

# 公共 include 只导出 UiCad 自己的公共接口目录。
target_include_directories(UiCad
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/UI/Documents"
        "${CMAKE_CURRENT_SOURCE_DIR}/commands"
        "${CMAKE_SOURCE_DIR}/Main/Src"
        "${CAD_GENERATED_INCLUDE_DIR}")

# 轻量命令 ID 映射目标：AprilX OFF 分支只链接它，不拉入完整 UiCad/CadApplication。
add_library(UiCadCommandIds STATIC
    "${CMAKE_CURRENT_SOURCE_DIR}/commands/CommandIds.cpp")
set_target_properties(UiCadCommandIds PROPERTIES
    AUTOMOC OFF
    AUTOUIC OFF
    AUTORCC OFF
    UNITY_BUILD OFF
    POSITION_INDEPENDENT_CODE ON)
target_include_directories(UiCadCommandIds
    PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(UiCadCommandIds
    PUBLIC Qt${QT_VERSION_MAJOR}::Core
    PRIVATE UI2D)

target_link_libraries(UiCad
    PUBLIC
        UiContract
        UiDialogs
        UICommon
        Qt${QT_VERSION_MAJOR}::Widgets
        UiCadCommandIds
    PRIVATE
        CadApplication
        UiShell
        UI2D)

if(BUILD_UI3D)
    target_compile_definitions(UiCad PRIVATE BUILD_UI3D=1)
    target_include_directories(UiCad PRIVATE
        "${CMAKE_SOURCE_DIR}/UI/3D/Include"
        "${CMAKE_SOURCE_DIR}/UI/3D/Src")
    if(TARGET UI3D)
        target_link_libraries(UiCad PRIVATE UI3D)
    endif()
    if(BUILD_GEOMODELCORE AND TARGET GeoModelCore)
        target_link_libraries(UiCad PRIVATE GeoModelCore)
    endif()
else()
    # 真实 UI 公共头必须排在桩之前，否则 Stubs/UI/Settings 会遮蔽 UICommon 的实现。
    target_include_directories(UiCad PRIVATE
        "${CMAKE_SOURCE_DIR}/UI/Common/Include"
        "${CMAKE_SOURCE_DIR}/Main/Src/Stubs")
endif()

if(BUILD_CAM)
    target_compile_definitions(UiCad PRIVATE BUILD_CAM=1)
    target_link_libraries(UiCad PRIVATE CAM)
endif()

if(BUILD_CRASHHANDLER AND TARGET CrashHandler)
    target_compile_definitions(UiCad PRIVATE BUILD_CRASHHANDLER=1)
    target_link_libraries(UiCad PRIVATE CrashHandler)
endif()

# 每个 Test/tst*.cpp 生成独立的 UiCad_tst* 可执行文件并注册为 ctest。
if(BUILD_TESTS)
    find_package(Qt${QT_VERSION_MAJOR} COMPONENTS Test REQUIRED)
    file(GLOB _uicad_tests CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Test/tst*.cpp")
    foreach(_test_src IN LISTS _uicad_tests)
        get_filename_component(_test_name "${_test_src}" NAME_WE)
        add_executable(UiCad_${_test_name} "${_test_src}")
        target_link_libraries(UiCad_${_test_name} PRIVATE UiCad Qt${QT_VERSION_MAJOR}::Test)
        # 内部测试与库使用一致的维度编译宏：3D 快照/场景树测试需要 BUILD_UI3D。
        if(BUILD_UI3D)
            target_compile_definitions(UiCad_${_test_name} PRIVATE BUILD_UI3D=1)
        endif()
        # 测试在 UiCad 内部可见实现头（生产库自身仍是 PRIVATE include）。
        target_include_directories(UiCad_${_test_name} PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}"
            "${CMAKE_CURRENT_SOURCE_DIR}/src"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/UI"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/UI/Documents"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/UI/Render"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/UI/Services"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/UI/Widgets"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/UI/Safety"
            "${CMAKE_CURRENT_SOURCE_DIR}/ports"
            "${CMAKE_CURRENT_SOURCE_DIR}/commands"
            "${CMAKE_SOURCE_DIR}/Main/Src"
            "${CMAKE_SOURCE_DIR}/UI/2D/Include"
            "${CMAKE_SOURCE_DIR}/FileIO/FileIO/Include"
            "${CMAKE_SOURCE_DIR}/UI/3D/Include"
            "${CAD_GENERATED_INCLUDE_DIR}")
        # 文档服务端口测试需要 UnitManager（UI2D）与 Import/Export dispatcher（Main → FileIO）
        # 的完整类型；只给这一个测试补依赖，不放宽 UiCad 的公共依赖。
        if(_test_name STREQUAL "tstDocumentOperations")
            if(TARGET UI2D)
                target_link_libraries(UiCad_${_test_name} PRIVATE UI2D)
            endif()
            if(TARGET FileIO)
                target_link_libraries(UiCad_${_test_name} PRIVATE FileIO)
            endif()
        endif()
        set_target_properties(UiCad_${_test_name} PROPERTIES AUTOMOC ON UNITY_BUILD OFF)
        add_test(NAME UiCad_${_test_name} COMMAND UiCad_${_test_name})
    endforeach()

    # 公共头纯净性：扫描 include/UiCad，禁止泄露引擎/组合根内部类型。
    add_test(NAME UiCadPublicHeaders
        COMMAND ${CMAKE_COMMAND}
                -DSRC_DIR=${CMAKE_CURRENT_SOURCE_DIR}/include/UiCad
                -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckPublicHeaders.cmake)

    # 每个公共头单独成一个 TU：聚合头互相 include 会掩盖“缺自己的
    # include 就编不过”的缺陷，单头探针才能真正验证 self-contained。
    # P3 WP1：全量遍历（不再手写 8 个）。若某头当前不自包含，先登记到
    # 豁免清单（只减不增）并注明 owner/迁移任务；新增公共头自动纳入。
    set(_public_header_probe_exemptions
        # P3 WP1：所有公共头均已自包含；此清单保持为空（只减不增）。
    )
    file(GLOB_RECURSE _public_headers_all
        RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}/include/UiCad"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/UiCad/*.h")
    list(SORT _public_headers_all)
    set(_public_header_probes "")
    foreach(_public_header IN LISTS _public_headers_all)
        if(_public_header IN_LIST _public_header_probe_exemptions)
            continue()
        endif()
        string(MAKE_C_IDENTIFIER "${_public_header}" _probe_id)
        set(_probe "${CMAKE_CURRENT_BINARY_DIR}/public_header_probe_${_probe_id}.cpp")
        file(WRITE "${_probe}" "#include \"UiCad/${_public_header}\"\n")
        list(APPEND _public_header_probes "${_probe}")
    endforeach()
    add_library(UiCadPublicHeaderProbes OBJECT ${_public_header_probes})
    set_target_properties(UiCadPublicHeaderProbes PROPERTIES UNITY_BUILD OFF)
    target_link_libraries(UiCadPublicHeaderProbes PRIVATE UiCad)
endif()

UiVsSourceGroup(UiCad)
