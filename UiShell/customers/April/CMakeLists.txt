# 客户库：源文件与 qrc 递归自动收集，新增文件无需改动本文件。
msUiAddCustomerLibrary(${UI_CUSTOMER_TARGET})

# 共享 CAD UI（场景/选择/属性/命令/撤销/导入导出/视口适配/标准组合根）
# 与共享端口由 UiCad 单一持有；客户库只保留本客户的 UI 差异并链接它。
# 过渡期 PUBLIC：客户测试仍直接 include _shared 端口头，保持既有可见性。
target_link_libraries(${UI_CUSTOMER_TARGET} PUBLIC UiCad)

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

# 领域/应用依赖由单一 CadApplication 提供，新的依赖方向是：
# UiShell -> Customer -> CadApplication -> Engine/CAM/FileIO。
if(TARGET CadApplication)
    target_link_libraries(${UI_CUSTOMER_TARGET} PRIVATE CadApplication)
endif()

if(BUILD_CRASHHANDLER)
    target_compile_definitions(${UI_CUSTOMER_TARGET} PRIVATE BUILD_CRASHHANDLER=1)
    if(TARGET CrashHandler)
        target_link_libraries(${UI_CUSTOMER_TARGET} PRIVATE CrashHandler)
    endif()
endif()

# UiShell 原生场景树复用 Main 的 SceneTreeModel2D/3D + LanguageManager；
# 不再复用 Main/Src/UI/Widgets 的旧 SceneTreePanel 实现。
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
