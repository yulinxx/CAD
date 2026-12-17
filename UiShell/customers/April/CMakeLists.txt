# 客户库：源文件与 qrc 递归自动收集，新增文件无需改动本文件。
msUiAddCustomerLibrary(${UI_CUSTOMER_TARGET})

# ---------------------------------------------------------------------------
# CAD 客户实现（UiCad/src/UI/**、组合根与启动接线）与共享端口层
# （UiCad/ports、UiCad/commands）统一由 UiCad 持有：客户库只链接一份，
# 不再自己编译同一批源。CadApplication 只提供领域/应用服务。
# ---------------------------------------------------------------------------
target_link_libraries(${UI_CUSTOMER_TARGET} PRIVATE UiCad)

# April 的 Widgets 面板仍直接使用 UI2D 控件与 2D 操作目录；共享层不替客户
# 决定是否启用 2D 目标，所以这里保留条件链接。
if(TARGET UI2D)
    target_link_libraries(${UI_CUSTOMER_TARGET} PRIVATE UI2D)
endif()
if(EXISTS "${CMAKE_SOURCE_DIR}/Main/resources.qrc")
    target_sources(${UI_CUSTOMER_TARGET} PRIVATE "${CMAKE_SOURCE_DIR}/Main/resources.qrc")
endif()

# 3D 视口链路（Viewport3D + SceneDocument3D/CameraController3D）跟随 BUILD_UI3D。
# UiShell 核心不依赖 UI3D；这里只给 CAD 客户库打开编译开关并补齐链接。
if(BUILD_UI3D)
    target_compile_definitions(${UI_CUSTOMER_TARGET} PRIVATE BUILD_UI3D=1)
    if(TARGET UI3D)
        target_link_libraries(${UI_CUSTOMER_TARGET} PRIVATE UI3D)
    endif()
    # 客户层现在持有 BRepModelService3D，其公开头包含 GeoModelCore 类型；
    # UI3D 对该依赖是 PRIVATE，不会传播包含路径，这里显式补齐。
    if(BUILD_GEOMODELCORE AND TARGET GeoModelCore)
        target_link_libraries(${UI_CUSTOMER_TARGET} PRIVATE GeoModelCore)
    endif()
endif()

# M6：客户命令出口通过 UiShell 发布的宿主主窗口/活动运行时访问外壳能力。
if(TARGET ${UI_SHELL_TARGET})
    target_link_libraries(${UI_CUSTOMER_TARGET} PRIVATE ${UI_SHELL_TARGET})
endif()

# 领域/应用依赖由 UiCad 传递提供（UiCad PRIVATE 链接 CadApplication）：
# UiShell -> Customer -> UiCad -> CadApplication -> Engine/CAM/FileIO。
# 客户不再直接依赖 CadApplication。

if(BUILD_CRASHHANDLER)
    target_compile_definitions(${UI_CUSTOMER_TARGET} PRIVATE BUILD_CRASHHANDLER=1)
    if(TARGET CrashHandler)
        target_link_libraries(${UI_CUSTOMER_TARGET} PRIVATE CrashHandler)
    endif()
endif()

# UiShell 原生场景树复用 Main 的 SceneTreeModel2D/3D + LanguageManager；
# 不再复用 UiCad/src/UI/Widgets 的旧 SceneTreePanel 实现。
# Main/Src 由 UiCad 的公共 include 根提供；客户不再自己拼接旧 UI 目录。
target_include_directories(${UI_CUSTOMER_TARGET} PRIVATE
    "${CMAKE_SOURCE_DIR}/Main/Src"
    "${CMAKE_SOURCE_DIR}/UiShell/customers/April"
    "${CAD_GENERATED_INCLUDE_DIR}"
  )
if(BUILD_UI3D)
    target_include_directories(${UI_CUSTOMER_TARGET} PRIVATE
        "${CMAKE_SOURCE_DIR}/UI/3D/Include"
        "${CMAKE_SOURCE_DIR}/UI/3D/Src")
else()
    target_include_directories(${UI_CUSTOMER_TARGET} PRIVATE
        "${CMAKE_SOURCE_DIR}/Main/Src/Stubs")
endif()

# 测试直接编译客户内部源时复用同一套私有依赖；生产客户 DLL 不链接此接口目标。
add_library(UiAprilTestSupport INTERFACE)
target_link_libraries(UiAprilTestSupport INTERFACE UiCad ${UI_SHELL_TARGET})
target_include_directories(UiAprilTestSupport INTERFACE
    "${CMAKE_SOURCE_DIR}/Main/Src"
    "${CMAKE_SOURCE_DIR}/UiShell/customers/April"
    "${CAD_GENERATED_INCLUDE_DIR}")
if(TARGET UI2D)
    target_link_libraries(UiAprilTestSupport INTERFACE UI2D)
endif()
if(BUILD_UI3D)
    target_compile_definitions(UiAprilTestSupport INTERFACE BUILD_UI3D=1)
    if(TARGET UI3D)
        target_link_libraries(UiAprilTestSupport INTERFACE UI3D)
    endif()
    if(TARGET GeoModelCore)
        target_link_libraries(UiAprilTestSupport INTERFACE GeoModelCore)
    endif()
    target_include_directories(UiAprilTestSupport INTERFACE
        "${CMAKE_SOURCE_DIR}/UI/3D/Include"
        "${CMAKE_SOURCE_DIR}/UI/3D/Src")
else()
    target_include_directories(UiAprilTestSupport INTERFACE
        "${CMAKE_SOURCE_DIR}/Main/Src/Stubs")
endif()
if(BUILD_CRASHHANDLER)
    target_compile_definitions(UiAprilTestSupport INTERFACE BUILD_CRASHHANDLER=1)
    if(TARGET CrashHandler)
        target_link_libraries(UiAprilTestSupport INTERFACE CrashHandler)
    endif()
endif()
