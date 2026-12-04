# 客户库：源文件与 qrc 递归自动收集，新增文件无需改动本文件。
msUiAddCustomerLibrary(${UI_CUSTOMER_TARGET})

# ---------------------------------------------------------------------------
# M1/M2：复用现有 CAD UI 静态库 AprilUi（Main/Src/UI/**）。
# M3：AprilWorkbench 把现有 RenderViewport2D / Viewport3D 框架移植到
#     ICenterViewProvider::createCenterView；视口服务由本客户持有并注入。
#
# 资源注册由宿主（April 或 AprilShell）负责；本库不在此引入 qrc。
# ---------------------------------------------------------------------------
if(TARGET AprilUi)
    target_link_libraries(${UI_CUSTOMER_TARGET} PRIVATE AprilUi)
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

# M3.5：AprilUi 引用非 UI 符号；链接 AprilCore 让 UiApril / AprilShell 独立链接。
if(TARGET AprilCore)
    target_link_libraries(${UI_CUSTOMER_TARGET} PRIVATE AprilCore)
endif()

# UiShell 原生场景树复用 Main 的 SceneTreeModel2D/3D + LanguageManager；
# 不再复用 Main/Src/UI/Widgets 的旧 SceneTreePanel 实现。
target_include_directories(${UI_CUSTOMER_TARGET} PRIVATE
    "${CMAKE_SOURCE_DIR}/Main/Src"
    "${CMAKE_SOURCE_DIR}/Main/Src/UI"
    "${CMAKE_SOURCE_DIR}/Main/Src/UI/Documents"
    "${CMAKE_SOURCE_DIR}/Main/Src/UI/Widgets")
