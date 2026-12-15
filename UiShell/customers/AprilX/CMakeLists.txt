# AprilX 客户库：QML 界面 + 窄端口，与 April（C++ Widgets）是并列实现、同一宿主契约。
#
# Phase 1 范围（见 README.md）：
#   - 多文档/2D-3D 切换/激光状态机/QML 面板全部在本客户内实现，依赖方向
#     UiShell(宿主契约) -> AprilX -> Qt Qml/Quick，不链接 CadApplication。
#   - 中间视图为占位视口槽（PlaceholderViewportFactory），真实渲染视口与
#     文件/引擎服务在 Phase 2 经同一批端口接入（见 ports/ 的接口约定）。
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Qml Quick QuickWidgets)

# 客户库：源文件与 qrc 递归自动收集，新增文件无需改动本文件。
msUiAddCustomerLibrary(${UI_CUSTOMER_TARGET}
    QML_DIR "${CMAKE_CURRENT_SOURCE_DIR}/resources/qml"
    QML_LIBS Qt${QT_VERSION_MAJOR}::Qml Qt${QT_VERSION_MAJOR}::Quick Qt${QT_VERSION_MAJOR}::QuickWidgets)

# 宿主运行时接口（IShellRuntime 虚函数在 UiShell 库内实现）。
if(TARGET ${UI_SHELL_TARGET})
    target_link_libraries(${UI_CUSTOMER_TARGET} PRIVATE ${UI_SHELL_TARGET})
endif()

# 共享图标/样式资源（:/ui/common/...）由 UICommon 持有；只取资源与图标，不引入 CAD 业务。
if(TARGET UICommon)
    target_link_libraries(${UI_CUSTOMER_TARGET} PRIVATE UICommon)
endif()

# ---------------------------------------------------------------------------
# Phase 2a：真实 CAD 视口与命令（默认开）。打开时与 April 共用 UiCad 中的
# CAD UI、组合根和端口实现，并链接 CadApplication（+ UI3D/GeoModelCore 跟随
# 总开关）；关闭时回退 Phase 1 的占位视口 + Null 端口，不链接 UiCad。
# ---------------------------------------------------------------------------
option(APRILX_WITH_CAD_APPLICATION "AprilX: wire CadApplication (real viewport and CAD commands)" ON)
if(APRILX_WITH_CAD_APPLICATION)
    target_compile_definitions(${UI_CUSTOMER_TARGET} PRIVATE APRILX_WITH_CAD_APPLICATION=1)
    # 与 April 共用同一份共享 CAD UI 与端口实现（UiCad）。
    # 过渡期 PUBLIC：客户测试仍直接 include _shared 端口头，保持既有可见性。
    target_link_libraries(${UI_CUSTOMER_TARGET} PUBLIC UiCad)
    if(EXISTS "${CMAKE_SOURCE_DIR}/Main/resources.qrc")
        target_sources(${UI_CUSTOMER_TARGET} PRIVATE "${CMAKE_SOURCE_DIR}/Main/resources.qrc")
    endif()
    if(BUILD_UI3D)
        target_compile_definitions(${UI_CUSTOMER_TARGET} PRIVATE BUILD_UI3D=1)
        if(TARGET UI3D)
            target_link_libraries(${UI_CUSTOMER_TARGET} PRIVATE UI3D)
        endif()
        if(BUILD_GEOMODELCORE AND TARGET GeoModelCore)
            target_link_libraries(${UI_CUSTOMER_TARGET} PRIVATE GeoModelCore)
        endif()
    endif()
    if(TARGET CadApplication)
        target_link_libraries(${UI_CUSTOMER_TARGET} PRIVATE CadApplication)
    endif()
    if(BUILD_CRASHHANDLER)
        target_compile_definitions(${UI_CUSTOMER_TARGET} PRIVATE BUILD_CRASHHANDLER=1)
        if(TARGET CrashHandler)
            target_link_libraries(${UI_CUSTOMER_TARGET} PRIVATE CrashHandler)
        endif()
    endif()
    target_include_directories(${UI_CUSTOMER_TARGET} PRIVATE
        "${CAD_GENERATED_INCLUDE_DIR}"
        "${CMAKE_SOURCE_DIR}/Main/Src"
        "${CMAKE_SOURCE_DIR}/Main/Src/UI"
        "${CMAKE_SOURCE_DIR}/Main/Src/UI/Documents"
        "${CMAKE_SOURCE_DIR}/Main/Src/UI/Widgets")
    if(BUILD_UI3D)
        target_include_directories(${UI_CUSTOMER_TARGET} PRIVATE
            "${CMAKE_SOURCE_DIR}/UI/3D/Include"
            "${CMAKE_SOURCE_DIR}/UI/3D/Src")
    else()
        target_include_directories(${UI_CUSTOMER_TARGET} PRIVATE
            "${CMAKE_SOURCE_DIR}/Main/Src/Stubs")
    endif()
else()
    target_compile_definitions(${UI_CUSTOMER_TARGET} PRIVATE APRILX_WITH_CAD_APPLICATION=0)
endif()

# 纯逻辑单测：直接编译 model/laser/bridge/commands 源文件（端口分离的收益之一：
# 文档与状态机不链接宿主/引擎即可独立验证）。客户内部类未导出符号，故不链接 UiAprilX.dll。
if(BUILD_TESTS)
    find_package(Qt${QT_VERSION_MAJOR} COMPONENTS Test QUIET)
    if(Qt${QT_VERSION_MAJOR}Test_FOUND)
        add_executable(AprilXLogicTests
            tests/tstAprilXLogic.cpp
            model/DocumentManager.cpp
            model/DocumentSession.cpp
            model/DocumentLifecycle.h
            laser/LaserJobController.cpp
            ports/NullLaserProcessPort.cpp
            ports/NullCadCommandPort.cpp
            commands/Commands.cpp
            bridge/AprilXBridge.cpp)
        target_include_directories(AprilXLogicTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
        target_link_libraries(AprilXLogicTests PRIVATE
            Qt${QT_VERSION_MAJOR}::Core Qt${QT_VERSION_MAJOR}::Gui Qt${QT_VERSION_MAJOR}::Test)
        if(TARGET ${UI_CONTRACT_TARGET})
            target_link_libraries(AprilXLogicTests PRIVATE ${UI_CONTRACT_TARGET})
        endif()
        set_target_properties(AprilXLogicTests PROPERTIES UNITY_BUILD OFF)
        add_test(NAME AprilXLogic COMMAND AprilXLogicTests)
        if(WIN32 AND UI_QT_BIN_DIR)
            set_tests_properties(AprilXLogic PROPERTIES ENVIRONMENT "PATH=${UI_QT_BIN_DIR};$ENV{PATH}")
        endif()
    endif()

    if(APRILX_WITH_CAD_APPLICATION AND TARGET CadApplication)
        # 真实引擎集成测试与纯状态机分开，避免 AprilXLogic 被迫链接 CAD/OpenGL。
        add_executable(AprilXSceneDomainTests
            tests/tstSceneDomainIntegration.cpp
            model/DocumentLifecycle.h
            ports/DocumentSceneStore.cpp
            ports/DocumentExportBinding.cpp
            ports/CadCommandPort.cpp
            ports/CadSceneBindingPort.cpp
            ports/CadLaserProcessPort.cpp
            laser/LaserJobController.cpp
            "${CMAKE_CURRENT_SOURCE_DIR}/../_shared/commands/CadCommandExecution.cpp"
            "${CMAKE_SOURCE_DIR}/Main/Src/UI/Services/UiFeatureGate.cpp"
            "${CMAKE_SOURCE_DIR}/Main/Src/UI/Services/SelectionService.cpp"
            "${CMAKE_SOURCE_DIR}/Main/Src/UI/Safety/EmergencyStopController.cpp"
            "${CMAKE_SOURCE_DIR}/Main/Src/UI/Documents/SceneDocument2D.cpp"
            "${CMAKE_SOURCE_DIR}/Main/Src/UI/Documents/SceneTreeBuilder2D.cpp"
            "$<$<BOOL:${BUILD_UI3D}>:${CMAKE_SOURCE_DIR}/Main/Src/UI/Documents/SceneTreeBuilder3D.cpp>"
            "${CMAKE_CURRENT_SOURCE_DIR}/../_shared/ports/Viewport3DServices.cpp"
            "${CMAKE_CURRENT_SOURCE_DIR}/../_shared/ports/DrawnEntity2DResultApplier.cpp"
            "${CMAKE_CURRENT_SOURCE_DIR}/../_shared/ports/SceneCommand3DResultApplier.cpp"
            "${CMAKE_CURRENT_SOURCE_DIR}/../_shared/ports/DeleteSelected3DResultApplier.cpp"
            "${CMAKE_CURRENT_SOURCE_DIR}/../_shared/ports/ApplyingAlgorithmService.cpp")
        target_compile_definitions(AprilXSceneDomainTests PRIVATE
            APRILX_WITH_CAD_APPLICATION=1
            UI_CUSTOMER_EXPORTS=1
            BUILD_UI3D=$<IF:$<BOOL:${BUILD_UI3D}>,1,0>)
        target_include_directories(AprilXSceneDomainTests PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}"
            "${CMAKE_CURRENT_SOURCE_DIR}/../_shared"
            "${CMAKE_CURRENT_SOURCE_DIR}/../_shared/ports"
            "${CMAKE_CURRENT_SOURCE_DIR}/../_shared/commands"
            "${CMAKE_SOURCE_DIR}/UI/3D/Include"
            "${CMAKE_SOURCE_DIR}/UI/3D/Src"
            "${CMAKE_SOURCE_DIR}/Main/Src"
            "${CMAKE_SOURCE_DIR}/Main/Src/UI"
            "${CMAKE_SOURCE_DIR}/Main/Src/UI/Documents"
            "${CMAKE_SOURCE_DIR}/Main/Src/UI/Widgets")
        target_link_libraries(AprilXSceneDomainTests PRIVATE
            Qt${QT_VERSION_MAJOR}::Core
            Qt${QT_VERSION_MAJOR}::Gui
            Qt${QT_VERSION_MAJOR}::Test
            CadApplication
            $<$<BOOL:${BUILD_UI3D}>:UI3D>)
        set_target_properties(AprilXSceneDomainTests PROPERTIES AUTOMOC ON UNITY_BUILD OFF)
        add_test(NAME AprilXSceneDomain COMMAND AprilXSceneDomainTests)
        if(WIN32 AND UI_QT_BIN_DIR)
            set_tests_properties(AprilXSceneDomain PROPERTIES ENVIRONMENT "PATH=${UI_QT_BIN_DIR};$ENV{PATH}")
            # 真实引擎 DLL 与 UI 库位于统一运行目录，不能只依赖 Qt 的 PATH。
            set_property(TEST AprilXSceneDomain APPEND PROPERTY ENVIRONMENT_MODIFICATION
                "PATH=path_list_prepend:$<TARGET_FILE_DIR:UI2D>")
            if(TARGET UI3D)
                set_property(TEST AprilXSceneDomain APPEND PROPERTY ENVIRONMENT_MODIFICATION
                    "PATH=path_list_prepend:$<TARGET_FILE_DIR:UI3D>")
            endif()
        endif()
    endif()
endif()
