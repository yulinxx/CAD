find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Core Gui Widgets Test)

# 共享 CAD UI 已迁入 UiCad：测试统一可见其公共头（UiCad/...）与内部 UI 头
# （UI/...）。过渡期集中在这里，避免每个测试目标重复拼接旧 Main/Src 路径。
include_directories(
    "${CMAKE_SOURCE_DIR}/UiCad/include"
    "${CMAKE_SOURCE_DIR}/UiCad/src")

# ------------------------------------------------------------
# 目标名：测试目标一律由"前缀 + 短名"生成，改名只动前缀。
# 调用处只写短名（如 Jsonc），完整目标名用 msUiTestTargetName 取。
# ------------------------------------------------------------
set(UI_TEST_TARGET_PREFIX "UiTst")
set(UI_TESTHELPERS_TARGET "UiTestHelpers")

function(msUiTestTargetName out name)
    set(${out} "${UI_TEST_TARGET_PREFIX}${name}" PARENT_SCOPE)
endfunction()

# ------------------------------------------------------------
# 测试替身：交互与标题栏测试共用，只暴露 public 头。
# ------------------------------------------------------------
# TestHelpers 仅供测试用，硬编码 STATIC，不需要导出符号或 UI_BUILD_SHARED 判断。
add_library(${UI_TESTHELPERS_TARGET} STATIC
    testHelpers/TestHelpers.cpp
)
target_include_directories(${UI_TESTHELPERS_TARGET} PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/testHelpers")
target_compile_definitions(${UI_TESTHELPERS_TARGET} PRIVATE
    UI_TEST_TRANSLATIONS_DIR="${UI_QM_DIR}")
target_link_libraries(${UI_TESTHELPERS_TARGET} PUBLIC
    ${UI_SHELL_TARGET}
    Qt${QT_VERSION_MAJOR}::Widgets)
add_dependencies(${UI_TESTHELPERS_TARGET} ${UI_TRANSLATIONS_TARGET})

# 测试夹具客户的翻译：Interaction 用 MantiSoft 的品牌/命令键验证
# TranslationService 会自动装载同目录下所有 <模块>_<语言>.qm，
# 因此把夹具 .ts 也编进 UI_QM_DIR，避免把客户键塞回 Shell 翻译。
file(GLOB _UI_test_fixture_ts CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/customers/*/translations/*.ts")
if(_UI_test_fixture_ts)
    set_source_files_properties(${_UI_test_fixture_ts} PROPERTIES OUTPUT_LOCATION "${UI_QM_DIR}")
    if(QT_VERSION_MAJOR EQUAL 6)
        qt_add_translation(_UI_TEST_FIXTURE_QM ${_UI_test_fixture_ts})
    else()
        qt5_add_translation(_UI_TEST_FIXTURE_QM ${_UI_test_fixture_ts})
    endif()
    add_custom_target(UiTestFixtureTranslations ALL DEPENDS ${_UI_TEST_FIXTURE_QM})
    add_dependencies(${UI_TESTHELPERS_TARGET} UiTestFixtureTranslations)
endif()

# ------------------------------------------------------------
# 统一测试目标：一个可执行文件对应一个 ctest 条目。
#   NAME    短名（实际目标名为 <前缀><短名>）
#   SOURCES 源文件
#   LIBS    额外链接库（Qt::Test 由函数自动链接）
#   LABELS  ctest 标签：unit / integration
#   GUI     需要 QApplication：额外链接 Widgets 并强制 offscreen
# ------------------------------------------------------------
function(msUiAddTest)
    cmake_parse_arguments(ARG "GUI" "" "NAME;SOURCES;LIBS;LABELS" ${ARGN})
    if(NOT ARG_NAME OR NOT ARG_SOURCES)
        message(FATAL_ERROR "msUiAddTest requires NAME and SOURCES")
    endif()
    if(NOT ARG_LABELS)
        set(ARG_LABELS "unit")
    endif()

    msUiTestTargetName(_tst ${ARG_NAME})

    add_executable(${_tst} ${ARG_SOURCES})
    target_link_libraries(${_tst} PRIVATE
        Qt${QT_VERSION_MAJOR}::Test
        ${ARG_LIBS})
    target_include_directories(${_tst} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/testHelpers")

    add_test(NAME ${_tst} COMMAND ${_tst})
    set_tests_properties(${_tst} PROPERTIES LABELS "${ARG_LABELS}")

    if(ARG_GUI)
        target_link_libraries(${_tst} PRIVATE
            Qt${QT_VERSION_MAJOR}::Widgets)
        # QT_PLUGIN_PATH 指向 <Qt>/plugins（UiProjectDefaults.cmake 从 qmake 推导）。
        # Qt6::Gui 没有 PLUGIN_DIR 目标属性，原生成表达式求值为空，会导致 offscreen 等插件找不到。
        set_tests_properties(${_tst} PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_PLUGIN_PATH=${UI_QT_PLUGIN_DIR}")
    endif()

    # Qt DLL 位于 <Qt>/bin，加入测试进程 PATH 后可一条命令跑完 ctest。
    if(UI_QT_BIN_DIR)
        set_tests_properties(${_tst} PROPERTIES
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${UI_QT_BIN_DIR}")
    endif()
    # 多配置生成器把 shell 与根模块 DLL 放在各配置子目录，ctest 也必须能找到它们。
    set(_ui_test_runtime_dirs "$<TARGET_FILE_DIR:${UI_SHELL_TARGET}>")
    if(TARGET FileIO)
        list(APPEND _ui_test_runtime_dirs "$<TARGET_FILE_DIR:FileIO>")
    endif()
    foreach(_runtime_dir IN LISTS _ui_test_runtime_dirs)
        set_property(TEST ${_tst} APPEND PROPERTY ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:${_runtime_dir}")
    endforeach()
endfunction()

# ------------------------------------------------------------
# 模型层测试：纯 QtCore，不需要 QApplication / QtWidgets。
# Model 不导出，测试直接链接内部静态库 UiShellModel。
# ------------------------------------------------------------
msUiAddTest(NAME Jsonc
    SOURCES unit/Model/tstJsonc.cpp
    LIBS ${UI_SHELL_TARGET} ${UI_MODEL_TARGET}
    LABELS unit)

msUiAddTest(NAME ProfileLoader
    SOURCES unit/Model/tstProfileLoader.cpp
    LIBS ${UI_SHELL_TARGET} ${UI_MODEL_TARGET}
    LABELS unit)
msUiTestTargetName(_tstProfileLoader ProfileLoader)
# ProfileSchema.h 是 src/Model/ 下的内部头：测试显式加 src 包含路径。
target_include_directories(${_tstProfileLoader} PRIVATE "${UI_SHELL_SOURCE_DIR}/src")

# profile 模型跨字段一致性校验（id 唯一、子区域引用、必备字段等）
msUiAddTest(NAME ProfileValidator
    SOURCES unit/Model/tstProfileValidator.cpp
    LIBS ${UI_SHELL_TARGET} ${UI_MODEL_TARGET}
    LABELS unit)
msUiTestTargetName(_tstProfileValidator ProfileValidator)
target_include_directories(${_tstProfileValidator} PRIVATE "${UI_SHELL_SOURCE_DIR}/src")

# 区域类型字符串解析 + 分组谓词（header-only）
msUiAddTest(NAME RegionType
    SOURCES unit/Model/tstRegionType.cpp
    LIBS ${UI_SHELL_TARGET} ${UI_MODEL_TARGET}
    LABELS unit)
msUiTestTargetName(_tstRegionType RegionType)
target_include_directories(${_tstRegionType} PRIVATE "${UI_SHELL_SOURCE_DIR}/src")

# profile 加载期的命令登记钩子：外置 ui.json 的菜单命令也能进入客户目录。
msUiAddTest(NAME ProfileCommands
    SOURCES unit/Model/tstProfileCommands.cpp
    LIBS ${UI_SHELL_TARGET} ${UI_MODEL_TARGET}
    LABELS unit)
msUiTestTargetName(_tstProfileCommands ProfileCommands)
target_include_directories(${_tstProfileCommands} PRIVATE "${UI_SHELL_SOURCE_DIR}/src")

msUiAddTest(NAME AssemblyPlanner
    SOURCES unit/Model/tstAssemblyPlanner.cpp
    LIBS ${UI_SHELL_TARGET} ${UI_MODEL_TARGET}
    LABELS unit)

msUiAddTest(NAME CustomerProfile
    SOURCES unit/Model/tstCustomerProfile.cpp
    LIBS ${UI_SHELL_TARGET} ${UI_MODEL_TARGET}
    LABELS unit)
msUiTestTargetName(_tstCustomerProfile CustomerProfile)
target_compile_definitions(${_tstCustomerProfile} PRIVATE
    UI_CUSTOMERS_DIR="${UI_SHELL_SOURCE_DIR}/customers"
    UI_CUSTOMER_FIXTURES_DIR="${UI_SHELL_SOURCE_DIR}/tests/fixtures/customers")

# ------------------------------------------------------------
# profile 定位：--profile → <exe>/profile/ui.json → 内嵌资源的优先级与报错。
# ProfileLocator 属于入口（main/），仅依赖 QtCore，直接编进测试目标。
# ------------------------------------------------------------
msUiAddTest(NAME ProfileLocator
    SOURCES unit/Launcher/tstProfileLocator.cpp
        "${UI_SHELL_SOURCE_DIR}/main/Launcher/ProfileLocator.cpp"
    LIBS Qt${QT_VERSION_MAJOR}::Core
    LABELS unit)
msUiTestTargetName(_tstProfileLocator ProfileLocator)
target_include_directories(${_tstProfileLocator} PRIVATE "${UI_SHELL_SOURCE_DIR}/main")

# 主窗口：窗口状态保存与恢复（临时 ini，不碰注册表）。MainWindow 属于入口（main/），直接编进测试目标；
# 头文件列进 SOURCES，保证 AUTOMOC 处理其中的 Q_OBJECT。
msUiAddTest(NAME MainWindow
    SOURCES unit/Window/tstMainWindow.cpp
        "${UI_SHELL_SOURCE_DIR}/main/Window/MainWindow.cpp"
        "${UI_SHELL_SOURCE_DIR}/main/Window/MainWindow.h"
    LABELS unit
    GUI)
msUiTestTargetName(_tstMainWindow MainWindow)
target_include_directories(${_tstMainWindow} PRIVATE "${UI_SHELL_SOURCE_DIR}/main")

# 测试夹具：示例算法（纯函数）、参数 JSON 往返、参数对话框。
# 原位于生产库 UiDialogs，现仅由本测试编译，避免样例算法进入产品二进制。
set(_UI_sample_dialogs_dir "${UI_SHELL_SOURCE_DIR}/tests/fixtures/SampleDialogs")
msUiAddTest(NAME SampleDialogs
    SOURCES unit/Dialogs/tstSampleDialogs.cpp
        "${_UI_sample_dialogs_dir}/src/SampleDialogs.cpp"
        "${_UI_sample_dialogs_dir}/src/SampleParamsDialog.cpp"
        "${_UI_sample_dialogs_dir}/src/SampleSolver.cpp"
    LIBS ${UI_CONTRACT_TARGET}
    LABELS unit
    GUI)
msUiTestTargetName(_tstSampleDialogs SampleDialogs)
target_include_directories(${_tstSampleDialogs} PRIVATE
    "${_UI_sample_dialogs_dir}/include"
    "${_UI_sample_dialogs_dir}/src")

# ------------------------------------------------------------
# 翻译测试：纯 QtCore；自定义 main 先建 QCoreApplication 再跑 Qt Test。
# ------------------------------------------------------------
# textContextForKey 是 shell 内部函数（不导出）：把它的源文件直接编进测试。
msUiAddTest(NAME Translation
    SOURCES unit/i18n/tstTranslation.cpp
        "${UI_SHELL_SOURCE_DIR}/src/i18n/TextContext.cpp"
    LIBS ${UI_SHELL_TARGET}
    LABELS unit)
msUiTestTargetName(_tstTranslation Translation)
target_include_directories(${_tstTranslation} PRIVATE "${UI_SHELL_SOURCE_DIR}/src")
target_compile_definitions(${_tstTranslation} PRIVATE
    UI_TEST_TRANSLATIONS_DIR="${UI_QM_DIR}")
add_dependencies(${_tstTranslation} ${UI_TRANSLATIONS_TARGET})

# ------------------------------------------------------------
# 关于对话框测试：offscreen 下断言控件文本，不需要真实窗口。
# ------------------------------------------------------------
# 默认关于框在共享对话框库 UiDialogs 里（shell 不认识它），视图类是库内部头。
msUiAddTest(NAME AboutDialog
    SOURCES unit/Dialogs/tstAboutDialog.cpp
    LIBS ${UI_DIALOGS_TARGET}
    LABELS unit
    GUI)
msUiTestTargetName(_tstAboutDialog AboutDialog)
target_include_directories(${_tstAboutDialog} PRIVATE "${UI_SHELL_SOURCE_DIR}/dialogs/src")

# 默认文件打开对话框（UiDialogs）：offscreen 下经 QTimer 驱动 QFileDialog 断言参数映射与结果三态。
msUiAddTest(NAME FileDialog
    SOURCES unit/Dialogs/tstFileDialog.cpp
    LIBS ${UI_DIALOGS_TARGET}
    LABELS unit
    GUI)

# 对话框打开方式（契约层 runModalDialog）：所有对话框工厂共用，验证确定、取消、父窗口被销毁场景。
msUiAddTest(NAME ModalDialog
    SOURCES unit/Dialogs/tstModalDialog.cpp
    LIBS ${UI_CONTRACT_TARGET}
    LABELS unit
    GUI)

# 拖放路由器（shell 内部类，直接编源码）：无 handler 透传、有 handler 消费、撤下后停止转发。
msUiAddTest(NAME DropEventRouter
    SOURCES unit/Assembly/tstDropEventRouter.cpp
        "${UI_SHELL_SOURCE_DIR}/src/Assembly/Runtime/DropEventRouter.cpp"
    LIBS ${UI_SHELL_TARGET}
    LABELS unit
    GUI)
msUiTestTargetName(_tstDropEventRouter DropEventRouter)
target_include_directories(${_tstDropEventRouter} PRIVATE "${UI_SHELL_SOURCE_DIR}/src")

# ------------------------------------------------------------
# 客户自定义关于框：样例客户源码已移入 tests/fixtures/customers，仅作为测试夹具编译。
# 仅依赖契约、UiDialogs 与 Qt（GoodLaser 另需 Qt Quick），不链接 shell 与客户库。
# ------------------------------------------------------------
# April 菜单目录：直接编译客户的 Commands.cpp，验证 ui.json 菜单节点都能被登记。
set(_UI_April_dir "${UI_SHELL_SOURCE_DIR}/customers/April")
msUiAddTest(NAME AprilMenuCatalog
    SOURCES unit/Customers/tstAprilMenuCatalog.cpp
            "${_UI_April_dir}/commands/Commands.cpp"
    LIBS ${UI_CONTRACT_TARGET} ${UI_SHELL_TARGET} UiCad UI2D UICommon EngineCommon Engine2D
    LABELS unit)
msUiTestTargetName(_tstAprilMenuCatalog AprilMenuCatalog)
target_include_directories(${_tstAprilMenuCatalog} PRIVATE
    "${_UI_April_dir}"
    "${CMAKE_SOURCE_DIR}/UiCad"
    "${CMAKE_SOURCE_DIR}/Main/Src")
target_compile_definitions(${_tstAprilMenuCatalog} PRIVATE
    APRIL_PROFILE_PATH="${_UI_April_dir}/ui.json")

# April 3D 顶部工具栏 profile 契约（S4）：命令全部可在 CommandCatalog3D 解析、
# 覆盖 Toolbar 表面、不含 2D-only、分隔符不悬空、勾选命令声明 checkable。
# profile 中的 model.* 命令只存在于启用 GeoModelCore 的 3D 目录；
# 关闭该特性时目录没有这些条目，测试随之不注册（避免把构建特性误报为契约失败）。
if(BUILD_UI3D AND TARGET UI3D AND TARGET UI2D AND BUILD_GEOMODELCORE)
    msUiAddTest(NAME 3DToolbarProfile
        SOURCES unit/Customers/tst3DToolbarProfile.cpp
        LIBS UI3D UI2D
        LABELS unit)
    msUiTestTargetName(_tst3DToolbarProfile 3DToolbarProfile)
    target_compile_definitions(${_tst3DToolbarProfile} PRIVATE
        APRIL_PROFILE_PATH="${_UI_April_dir}/ui.json")
endif()

set(_UI_TyvokStudio_dir "${UI_SHELL_SOURCE_DIR}/tests/fixtures/customers/TyvokStudio")
msUiAddTest(NAME TyvokStudioAboutDialog
    SOURCES unit/Customers/tstTyvokStudioAboutDialog.cpp
        "${_UI_TyvokStudio_dir}/dialogs/AboutDialog.cpp"
        "${_UI_TyvokStudio_dir}/dialogs/AboutDialogFactory.cpp"
    LIBS ${UI_DIALOGS_TARGET}
    LABELS unit
    GUI)
msUiTestTargetName(_tstTyvokStudioAbout TyvokStudioAboutDialog)
target_include_directories(${_tstTyvokStudioAbout} PRIVATE "${_UI_TyvokStudio_dir}")

# GoodLaser 的 QML 关于框：没有 Qt Quick 组件时跳过。
find_package(Qt${QT_VERSION_MAJOR} QUIET COMPONENTS Qml Quick QuickWidgets)
if(TARGET Qt${QT_VERSION_MAJOR}::QuickWidgets)
    set(_UI_GoodLaser_dir "${UI_SHELL_SOURCE_DIR}/tests/fixtures/customers/GoodLaser")
    # AboutDialog.h 带 Q_OBJECT，列进 SOURCES 让 AUTOMOC 处理；qml.qrc 经 AUTORCC 编进测试。
    msUiAddTest(NAME GoodLaserAboutDialog
        SOURCES unit/Customers/tstGoodLaserAboutDialog.cpp
            "${_UI_GoodLaser_dir}/dialogs/AboutDialog.cpp"
            "${_UI_GoodLaser_dir}/dialogs/AboutDialog.h"
            "${_UI_GoodLaser_dir}/dialogs/AboutDialogFactory.cpp"
            "${_UI_GoodLaser_dir}/qml/qml.qrc"
        LIBS ${UI_DIALOGS_TARGET}
            Qt${QT_VERSION_MAJOR}::Qml
            Qt${QT_VERSION_MAJOR}::Quick
            Qt${QT_VERSION_MAJOR}::QuickWidgets
        LABELS unit
        GUI)
    msUiTestTargetName(_tstGoodLaserAbout GoodLaserAboutDialog)
    target_include_directories(${_tstGoodLaserAbout} PRIVATE "${_UI_GoodLaser_dir}")
    # offscreen 下没有 GPU：Qt Quick 用软件渲染；同时给出 QML 导入路径，
    # 否则 qrc 里的 QML 找不到 QtQuick.Layouts / QtQuick.Effects 等模块。
    set_property(TEST ${_tstGoodLaserAbout} APPEND PROPERTY ENVIRONMENT
        "QT_QUICK_BACKEND=software"
        "QML_IMPORT_PATH=${UI_QT_QML_DIR}")

    # GoodLaser 的 QML 面板：验证 qrc 资源路径与皮肤跟随。QmlPanelWidget.h 带 Q_OBJECT，列进 SOURCES 让 AUTOMOC 处理。
    msUiAddTest(NAME GoodLaserQmlPanel
        SOURCES unit/Customers/tstGoodLaserQmlPanel.cpp
            "${_UI_GoodLaser_dir}/qml/QmlPanelWidget.cpp"
            "${_UI_GoodLaser_dir}/qml/QmlPanelWidget.h"
            "${_UI_GoodLaser_dir}/qml/qml.qrc"
        LIBS ${UI_CONTRACT_TARGET}
            Qt${QT_VERSION_MAJOR}::Qml
            Qt${QT_VERSION_MAJOR}::Quick
            Qt${QT_VERSION_MAJOR}::QuickWidgets
        LABELS unit
        GUI)
    msUiTestTargetName(_tstGoodLaserQmlPanel GoodLaserQmlPanel)
    target_include_directories(${_tstGoodLaserQmlPanel} PRIVATE "${_UI_GoodLaser_dir}")
    set_property(TEST ${_tstGoodLaserQmlPanel} APPEND PROPERTY ENVIRONMENT
        "QT_QUICK_BACKEND=software"
        "QML_IMPORT_PATH=${UI_QT_QML_DIR}")
else()
    message(STATUS "UI tests    : Qt Quick not found, skip GoodLaserAboutDialog / GoodLaserQmlPanel")
endif()

# ------------------------------------------------------------
# 平台层可构造性测试：QTEST_MAIN + offscreen，不拉起真实窗口。
# ------------------------------------------------------------
# 平台层不导出符号：把 UI_PLATFORM_SOURCES（见 src/CMakeLists.txt）直接编进测试，不链接 UiShell。
msUiAddTest(NAME WindowFrame
    SOURCES unit/Platform/tstWindowFrame.cpp ${UI_PLATFORM_SOURCES}
    LIBS ${UI_CONTRACT_TARGET}
    LABELS unit
    GUI)
msUiTestTargetName(_tstWindowFrame WindowFrame)
# WindowFrame.h / HitTest.h 是 src/Platform/ 下的内部头：测试显式加 src 包含路径。
target_include_directories(${_tstWindowFrame} PRIVATE "${UI_SHELL_SOURCE_DIR}/src")

# 边缘缩放过滤器：Linux/macOS 的拖拽缩放全靠 onStartResize 回调，
# 单元测试验证“边缘按下 → 调用回调”的行为。
msUiAddTest(NAME ResizeBorderFilter
    SOURCES unit/Platform/tstResizeBorderFilter.cpp
    LIBS ${UI_SHELL_TARGET}
    LABELS unit
    GUI)
msUiTestTargetName(_tstResizeBorderFilter ResizeBorderFilter)
target_include_directories(${_tstResizeBorderFilter} PRIVATE "${UI_SHELL_SOURCE_DIR}/src")

# 文案刷新模板与面板语义标记：三个客户共用同一份公共实现。
msUiAddTest(NAME Retranslatable
    SOURCES unit/Assembly/tstRetranslatable.cpp
    LIBS ${UI_SHELL_TARGET}
    LABELS unit
    GUI)

# ------------------------------------------------------------
# 标题栏与装配运行期：真实鼠标事件与运行期装配结果。
# ------------------------------------------------------------
msUiAddTest(NAME TitleBar
    SOURCES unit/Titlebar/tstTitleBar.cpp
    LIBS ${UI_TESTHELPERS_TARGET}
    LABELS unit
    GUI)

# tstRuntime.cpp needs to be restored — PowerShell Set-Content corrupted it.
# msUiAddTest(NAME Runtime
#     SOURCES unit/Assembly/tstRuntime.cpp
#     LIBS ${UI_TESTHELPERS_TARGET}
#     LABELS unit
#     GUI)
# msUiTestTargetName(_tstRuntime Runtime)
# target_compile_definitions(${_tstRuntime} PRIVATE
#     UI_TEST_TRANSLATIONS_DIR="${UI_QM_DIR}")
# add_dependencies(${_tstRuntime} ${UI_TRANSLATIONS_TARGET})

# 命令表（契约层辅助类 CommandTable）：目录、执行、状态，纯 QtCore。
msUiAddTest(NAME CommandTable
    SOURCES unit/Assembly/tstCommandTable.cpp
    LIBS ${UI_CONTRACT_TARGET}
    LABELS unit)

# 对话框注册表：纯 QtCore 接口，验证稳定类型键与按接口注册的语义。
msUiAddTest(NAME DialogRegistry
    SOURCES unit/Assembly/tstDialogRegistry.cpp
    LIBS ${UI_SHELL_TARGET}
    LABELS unit)

# 功能开关 store：验证订阅回调在所属线程投递、重复启用/禁用与退订语义。
msUiAddTest(NAME FeatureFlagStore
    SOURCES unit/Assembly/tstFeatureFlagStore.cpp
    LIBS ${UI_SHELL_TARGET}
    LABELS unit)
msUiTestTargetName(_tstFeatureFlagStore FeatureFlagStore)
# FeatureFlagStore.h 是 src/Assembly/Host/ 下的内部头：测试显式加 src 包含路径。
target_include_directories(${_tstFeatureFlagStore} PRIVATE "${UI_SHELL_SOURCE_DIR}/src")

# ApiPtr：验证自重置、替换、析构与移动语义，防止跨 DLL 释放出现双重销毁。
msUiAddTest(NAME ApiPtr
    SOURCES unit/Assembly/tstApiPtr.cpp
    LIBS ${UI_SHELL_TARGET}
    LABELS unit)

# 面板工作台过滤：切换 2D/3D 只改变可见性，不重建控件树，切回后恢复。
msUiAddTest(NAME WorkbenchPanels
    SOURCES unit/Assembly/tstWorkbenchPanels.cpp
    LIBS ${UI_TESTHELPERS_TARGET}
    LABELS unit
    GUI)

# ------------------------------------------------------------
# 集成交互：菜单点击、模态关于对话框、面板激活、语言切换。
# ------------------------------------------------------------
msUiAddTest(NAME Interaction
    SOURCES Integration/tstInteraction.cpp
        resources/tstCustomerStyle.qrc
    LIBS ${UI_TESTHELPERS_TARGET} ${UI_CUSTOMER_TARGET} ${UI_DIALOGS_TARGET}
    LABELS integration
    GUI)
msUiTestTargetName(_tstInteraction Interaction)
target_include_directories(${_tstInteraction} PRIVATE "${UI_SHELL_SOURCE_DIR}/src")
target_compile_definitions(${_tstInteraction} PRIVATE
    UI_TEST_TRANSLATIONS_DIR="${UI_QM_DIR}")
add_dependencies(${_tstInteraction} ${UI_TRANSLATIONS_TARGET})
if(TARGET UiTestFixtureTranslations)
    add_dependencies(${_tstInteraction} UiTestFixtureTranslations)
endif()

# April 生产客户的图层面板接线：直接构造客户 PanelFactory，断言
# profile 声明的 layers 面板会被建成旧 UI2D 的 RightToolBar 色块条。
if(UI_CUSTOMER STREQUAL "April" AND TARGET UiApril AND TARGET UI2D)
    target_compile_definitions(${_tstInteraction} PRIVATE UI_CUSTOMER_IS_APRIL=1)
    target_include_directories(${_tstInteraction} PRIVATE
        "${UI_SHELL_SOURCE_DIR}/customers/April")
    target_link_libraries(${_tstInteraction} PRIVATE UiApril UiAprilTestSupport)
    target_sources(${_tstInteraction} PRIVATE
        "${_UI_April_dir}/panels/PanelFactory.cpp"
        "${_UI_April_dir}/panels/AprilWorkbench.cpp"
        "${_UI_April_dir}/panels/DrawToolBarWidget.cpp"
        "${_UI_April_dir}/panels/PropertiesPanelWidget.cpp")
endif()

# 视口契约（S2）：真实 adapter 的能力查询 + workbench 在 2D/3D 重建间的回调重挂与清理。
if(UI_CUSTOMER STREQUAL "April" AND TARGET UiApril AND TARGET UiCad AND TARGET UI2D)
    # 测试直接构造 April 面板与适配器，因此把这两个客户源编入测试；
    # UiCad 只链接一次，不能同时链接 UiApril 的导入库，否则 MSVC 会得到两份实现。
    msUiAddTest(NAME ViewportContract
        SOURCES unit/Customers/tstViewportContract.cpp
            "${UI_SHELL_SOURCE_DIR}/customers/April/panels/AprilWorkbench.cpp"
        LIBS UiCad UiAprilTestSupport CadApplication UI2D UICommon EngineCommon Engine2D Log
        LABELS unit
        GUI)
    msUiTestTargetName(_tstViewportContract ViewportContract)
    target_compile_definitions(${_tstViewportContract} PRIVATE UI_CUSTOMER_EXPORTS)
    target_include_directories(${_tstViewportContract} PRIVATE
        "${UI_SHELL_SOURCE_DIR}/customers/April"
        "${CMAKE_SOURCE_DIR}/Main/Src")
    if(BUILD_UI3D)
        target_compile_definitions(${_tstViewportContract} PRIVATE BUILD_UI3D=1)
        target_link_libraries(${_tstViewportContract} PRIVATE UI3D)
    endif()
endif()

# 场景树按工作台解耦（S3）：无 2D 文档也可 attach、2D/3D 切换不重复订阅、
# 3D 监视器销毁后树仍安全存活。
if(UI_CUSTOMER STREQUAL "April" AND TARGET UiApril AND TARGET UI2D)
    msUiAddTest(NAME SceneTreeBindingWorkbench
        SOURCES unit/Customers/tstSceneTreeBindingWorkbench.cpp
        LIBS ${UI_TESTHELPERS_TARGET} ${UI_CUSTOMER_TARGET} UiApril UiAprilTestSupport CadApplication UI2D UICommon EngineCommon Engine2D Log
        LABELS unit
        GUI)
    msUiTestTargetName(_tstSceneTreeBindingWorkbench SceneTreeBindingWorkbench)
    target_include_directories(${_tstSceneTreeBindingWorkbench} PRIVATE
        "${UI_SHELL_SOURCE_DIR}/customers/April"
        "${CMAKE_SOURCE_DIR}/Main/Src")
    if(BUILD_UI3D)
        target_compile_definitions(${_tstSceneTreeBindingWorkbench} PRIVATE BUILD_UI3D=1)
        target_link_libraries(${_tstSceneTreeBindingWorkbench} PRIVATE UI3D Engine3D)
    endif()
endif()

# 急停浮层迁移到 UiShell 宿主窗口（S6）：2D/3D 切换、resize、z-order、只读态与 latch 复位。
if(TARGET UiApril AND TARGET UI2D)
    msUiAddTest(NAME EmergencyStopShell
        SOURCES unit/Customers/tstEmergencyStopShell.cpp
        LIBS ${UI_TESTHELPERS_TARGET} ${UI_CUSTOMER_TARGET} UiCad UiApril UiAprilTestSupport CadApplication UI2D UICommon EngineCommon Engine2D Log
        LABELS unit
        GUI)
    msUiTestTargetName(_tstEmergencyStopShell EmergencyStopShell)
    target_include_directories(${_tstEmergencyStopShell} PRIVATE
        "${UI_SHELL_SOURCE_DIR}/customers/April"
        "${CMAKE_SOURCE_DIR}/Main/Src")
endif()

# 4a：IAlgorithmService 最小实现 + submit→纯计算→IResultApplier::apply 闭环。
if(TARGET UiApril AND TARGET UI2D)
    msUiAddTest(NAME ApplyingAlgorithmService
        SOURCES unit/Customers/tstApplyingAlgorithmService.cpp
        LIBS ${UI_TESTHELPERS_TARGET} ${UI_CUSTOMER_TARGET} UiApril CadApplication UiCad UI2D UICommon EngineCommon Engine2D Log
        LABELS unit
        GUI)
    msUiTestTargetName(_tstApplyingAlgorithmService ApplyingAlgorithmService)
    target_include_directories(${_tstApplyingAlgorithmService} PRIVATE
        "${UI_SHELL_SOURCE_DIR}/customers/April"
        "${CMAKE_SOURCE_DIR}/Main/Src")
endif()

# 阵列纵切片：Schema/通用表单、命令拦截、真实场景计算与落库。
if(UI_CUSTOMER STREQUAL "April" AND TARGET UiApril AND TARGET UI2D)
    msUiAddTest(NAME AlgorithmSchema
        SOURCES unit/Customers/tstAlgorithmSchema.cpp
        LIBS ${UI_SHELL_TARGET} ${UI_DIALOGS_TARGET} UiCad UI2D UICommon EngineCommon Engine2D
        LABELS unit
        GUI)
    msUiTestTargetName(_tstAlgorithmSchema AlgorithmSchema)
    target_include_directories(${_tstAlgorithmSchema} PRIVATE
        "${_UI_April_dir}"
        "${CMAKE_SOURCE_DIR}/UiCad"
        "${CMAKE_SOURCE_DIR}/UiCad/src"
        "${UI_SHELL_SOURCE_DIR}/dialogs/include")

    msUiAddTest(NAME ArrayCommandInterceptor
        SOURCES unit/Customers/tstArrayCommandInterceptor.cpp
            "${_UI_April_dir}/commands/Commands.cpp"
        LIBS ${UI_SHELL_TARGET} UiCad UI2D UICommon EngineCommon Engine2D
        LABELS unit)
    msUiTestTargetName(_tstArrayCommandInterceptor ArrayCommandInterceptor)
    target_include_directories(${_tstArrayCommandInterceptor} PRIVATE
        "${_UI_April_dir}"
        "${CMAKE_SOURCE_DIR}/UiCad"
        "${CMAKE_SOURCE_DIR}/UiCad/src")

    msUiAddTest(NAME ArrayAlgorithmSlice
        SOURCES unit/Customers/tstArrayAlgorithmSlice.cpp
            "${_UI_April_dir}/commands/Commands.cpp"
        LIBS ${UI_TESTHELPERS_TARGET} ${UI_CUSTOMER_TARGET} UiCad UiApril CadApplication UI2D UICommon EngineCommon Engine2D Log
        LABELS unit
        GUI)
    msUiTestTargetName(_tstArrayAlgorithmSlice ArrayAlgorithmSlice)
    target_include_directories(${_tstArrayAlgorithmSlice} PRIVATE
        "${_UI_April_dir}"
        "${CMAKE_SOURCE_DIR}/UiCad"
        "${CMAKE_SOURCE_DIR}/UiCad/src"
        "${CMAKE_SOURCE_DIR}/Main/Src")
endif()

# 单次命令执行：真实 2D/3D bus 覆盖富化、结果分类、未映射和导入描述。
if(TARGET UI2D)
    msUiAddTest(NAME CadCommandExecution
        SOURCES unit/Customers/tstCadCommandExecution.cpp
            "${CMAKE_SOURCE_DIR}/UiCad/commands/CadCommandExecution.cpp"
        LIBS UI2D UICommon EngineCommon Engine2D Log
        LABELS unit
        GUI)
    msUiTestTargetName(_tstCadCommandExecution CadCommandExecution)
    target_include_directories(${_tstCadCommandExecution} PRIVATE
        "${CMAKE_SOURCE_DIR}/UiCad/commands")
    if(BUILD_UI3D AND TARGET UI3D)
        target_compile_definitions(${_tstCadCommandExecution} PRIVATE BUILD_UI3D=1)
        target_link_libraries(${_tstCadCommandExecution} PRIVATE UI3D Engine3D)
    else()
        target_compile_definitions(${_tstCadCommandExecution} PRIVATE BUILD_UI3D=0)
    endif()
    set_property(TEST ${_tstCadCommandExecution} APPEND PROPERTY ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:$<TARGET_FILE_DIR:UI2D>")
    if(TARGET UI3D)
        set_property(TEST ${_tstCadCommandExecution} APPEND PROPERTY ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:$<TARGET_FILE_DIR:UI3D>")
    endif()
endif()

# April 命令出口：直接编译生产 sink，锁住菜单优先、3D 命中/回退和缺 handler 的旧控制流。
if(UI_CUSTOMER STREQUAL "April" AND TARGET UI2D)
    set(_april_command_sink_dir "${UI_SHELL_SOURCE_DIR}/customers/April/commands")
    msUiAddTest(NAME OperationCommandSink
        SOURCES unit/Customers/tstOperationCommandSink.cpp
            "${_april_command_sink_dir}/OperationCommandSink.cpp"
            "${CMAKE_SOURCE_DIR}/UiCad/commands/CadCommandExecution.cpp"
        LIBS ${UI_SHELL_TARGET} UiCadCommandIds UI2D UICommon EngineCommon Engine2D Log
        LABELS unit
        GUI)
    msUiTestTargetName(_tstOperationCommandSink OperationCommandSink)
    target_include_directories(${_tstOperationCommandSink} PRIVATE
        "${_april_command_sink_dir}"
        "${CMAKE_SOURCE_DIR}/UiCad/commands"
        "${UI_SHELL_SOURCE_DIR}/dialogs/include"
        "${CMAKE_SOURCE_DIR}/Main/Src")
    if(BUILD_UI3D AND TARGET UI3D)
        target_compile_definitions(${_tstOperationCommandSink} PRIVATE BUILD_UI3D=1)
        target_link_libraries(${_tstOperationCommandSink} PRIVATE UI3D Engine3D)
    else()
        target_compile_definitions(${_tstOperationCommandSink} PRIVATE BUILD_UI3D=0)
    endif()
    set_property(TEST ${_tstOperationCommandSink} APPEND PROPERTY ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:$<TARGET_FILE_DIR:UI2D>"
        "PATH=path_list_prepend:$<TARGET_FILE_DIR:UiShell>")
    if(TARGET UI3D)
        set_property(TEST ${_tstOperationCommandSink} APPEND PROPERTY ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:$<TARGET_FILE_DIR:UI3D>")
    endif()
endif()

# 4e：算法结果落库的原子事务/回滚（2D 多图元一条撤销、3D 删除整批校验）。
if(TARGET UiApril AND TARGET UI2D)
    msUiAddTest(NAME ResultApplierTransaction
        SOURCES unit/Customers/tstResultApplierTransaction.cpp
        LIBS ${UI_TESTHELPERS_TARGET} ${UI_CUSTOMER_TARGET} UiApril CadApplication UI2D UICommon EngineCommon Engine2D Log
        LABELS unit
        GUI)
    msUiTestTargetName(_tstResultApplierTransaction ResultApplierTransaction)
    target_include_directories(${_tstResultApplierTransaction} PRIVATE
        "${UI_SHELL_SOURCE_DIR}/customers/April"
        "${CMAKE_SOURCE_DIR}/Main/Src")
    if(BUILD_UI3D)
        target_compile_definitions(${_tstResultApplierTransaction} PRIVATE BUILD_UI3D=1)
        target_link_libraries(${_tstResultApplierTransaction} PRIVATE UI3D Engine3D)
    endif()
endif()

# 左侧绘图工具栏迁为 UiShell 原生控件：按钮重建、Select/Pan 高亮、回调。
if(TARGET UiApril AND TARGET UI2D)
    msUiAddTest(NAME DrawToolBarWidget
        SOURCES unit/Customers/tstDrawToolBarWidget.cpp
            "${_UI_April_dir}/panels/DrawToolBarWidget.cpp"
        LIBS ${UI_TESTHELPERS_TARGET} ${UI_CUSTOMER_TARGET} UiApril UiAprilTestSupport CadApplication UI2D UICommon EngineCommon Engine2D Log
        LABELS unit
        GUI)
    msUiTestTargetName(_tstDrawToolBarWidget DrawToolBarWidget)
    target_include_directories(${_tstDrawToolBarWidget} PRIVATE
        "${UI_SHELL_SOURCE_DIR}/customers/April"
        "${CMAKE_SOURCE_DIR}/Main/Src")
endif()

# 编辑状态 → 命令启用态：撤销/重做、选择、图层、操作完成都要刷新共享命令动作。
if(TARGET UiApril AND TARGET UI2D)
    msUiAddTest(NAME CommandStateBridge
        SOURCES unit/Customers/tstCommandStateBridge.cpp
        LIBS ${UI_CUSTOMER_TARGET} UiCad UiAprilTestSupport UI2D UICommon EngineCommon Engine2D Log
        LABELS unit
        GUI)
    msUiTestTargetName(_tstCommandStateBridge CommandStateBridge)
    target_include_directories(${_tstCommandStateBridge} PRIVATE
        "${UI_SHELL_SOURCE_DIR}/customers/April"
        "${CMAKE_SOURCE_DIR}/Main/Src")
    if(BUILD_UI3D)
        target_compile_definitions(${_tstCommandStateBridge} PRIVATE BUILD_UI3D=1)
        target_link_libraries(${_tstCommandStateBridge} PRIVATE UI3D Engine3D)
    endif()
endif()

# ------------------------------------------------------------
# 源码级检查（分层依赖、导出面）：实现集中在 cmake/UiChecks.cmake。
# ------------------------------------------------------------
include("${CMAKE_CURRENT_SOURCE_DIR}/../cmake/UiChecks.cmake")
UiAddCheckTests()

# ------------------------------------------------------------
# 测试汇总报告：自定义 target，运行所有测试并输出醒目汇总。
# 运行方式：cmake --build build --target ui-shell-test-summary
# ------------------------------------------------------------
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/ui_shell_ctest_summary.sh" "
#!/bin/bash
echo ''
echo '================================================'
echo '               TEST SUMMARY REPORT'
echo '================================================'
${CMAKE_CTEST_COMMAND} --output-on-failure
_EXITCODE=\\$?
echo ''
echo '================================================'
echo 'Build: ${CTEST_PROJECT_NAME} | Time: \\$(date \"+%Y-%m-%d %H:%M:%S\")'
echo '================================================'
exit \\$_EXITCODE
")

add_custom_target(ui-shell-test-summary
    COMMAND chmod +x "${CMAKE_CURRENT_BINARY_DIR}/ui_shell_ctest_summary.sh"
            "${CMAKE_CURRENT_BINARY_DIR}/ui_shell_ctest_summary.sh"
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    COMMENT "Running all tests with summary report"
)

# ------------------------------------------------------------
# 场景树面板 Vis 列：可见状态呈现、勾选切换与渲染证据。
# 直接编译面板源码 + 链接 UICommon，不依赖 UI2D，避免被无关子系统阻塞。
# ------------------------------------------------------------
msUiAddTest(NAME SceneTreePanel
    SOURCES unit/SceneTree/tstSceneTreePanel.cpp
    LIBS UiCad UICommon
    LABELS unit
    GUI)
msUiTestTargetName(_tstSceneTreePanel SceneTreePanel)
# 本测试把客户面板源码直接编进 EXE：定义导出宏，避免 UI_CUSTOMER_API 在定义处
# 解析成 dllimport（MSVC C4273，项目按 /WX 处理）。
target_compile_definitions(${_tstSceneTreePanel} PRIVATE UI_CUSTOMER_EXPORTS)
target_include_directories(${_tstSceneTreePanel} PRIVATE
    "${UI_SHELL_SOURCE_DIR}/include"
    "${CMAKE_SOURCE_DIR}/Main/Src"
    "${CMAKE_SOURCE_DIR}/UiCad/src/UI/Documents"
    "${UI_SHELL_SOURCE_DIR}/customers/April/panels")

# 属性面板：侧栏宿主复用 UICommon 的统一属性清单。
msUiAddTest(NAME PropertiesPanel
    SOURCES unit/Properties/tstPropertiesPanel.cpp
            "${UI_SHELL_SOURCE_DIR}/customers/April/panels/PropertiesPanelWidget.cpp"
    LIBS UICommon
    LABELS unit
    GUI)
msUiTestTargetName(_tstPropertiesPanel PropertiesPanel)
set_target_properties(${_tstPropertiesPanel} PROPERTIES AUTOMOC ON)
target_include_directories(${_tstPropertiesPanel} PRIVATE
    "${CMAKE_SOURCE_DIR}/Main/Src"
    "${UI_SHELL_SOURCE_DIR}/customers/April/panels")

# 双击属性对话框：单栏清单 + 就地编辑；不再保留批量 Apply。
msUiAddTest(NAME PropertiesDialog
    SOURCES unit/Properties/tstPropertiesDialog.cpp
    LIBS UICommon
    LABELS unit
    GUI)
msUiTestTargetName(_tstPropertiesDialog PropertiesDialog)
set_target_properties(${_tstPropertiesDialog} PROPERTIES AUTOMOC ON)

# ------------------------------------------------------------
# M1 真实 GUI 回归网：真实拉起 April 客户窗口，禁止 offscreen。
# 不使用 msUiAddTest(GUI)，避免继承 offscreen 环境；缺显示环境时测试自身失败。
# April 客户专属：其他客户（如 AprilX）预设下不构建 UiApril，整块跳过。
# ------------------------------------------------------------
if(TARGET UiApril AND TARGET CadApplication)
add_executable(UiE2E e2e/tstE2E.cpp)
target_link_libraries(UiE2E PRIVATE
    Qt::Test
    Qt::Widgets
    UiApril
    CadApplication
    UiShell
    ${UI_DIALOGS_TARGET}
    ${UI_CUSTOMER_TARGET}
    UICommon
    UI2D
    EngineCommon
    Engine2D
    Log)
target_include_directories(UiE2E PRIVATE
    "${UI_SHELL_SOURCE_DIR}/customers/April")
target_compile_definitions(UiE2E PRIVATE
    UI_E2E_BASELINE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/e2e/baselines"
    UI_E2E_ACTUAL_DIR="${CMAKE_CURRENT_BINARY_DIR}/e2e")
if(BUILD_UI3D)
    target_compile_definitions(UiE2E PRIVATE BUILD_UI3D=1)
endif()
add_test(NAME UiE2E COMMAND UiE2E)
set_tests_properties(UiE2E PROPERTIES
    LABELS "e2e"
    TIMEOUT 300
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
set_property(TEST UiE2E APPEND PROPERTY ENVIRONMENT_MODIFICATION
    "PATH=path_list_prepend:$<TARGET_FILE_DIR:${UI_SHELL_TARGET}>")
if(TARGET FileIO)
    set_property(TEST UiE2E APPEND PROPERTY ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:$<TARGET_FILE_DIR:FileIO>")
endif()
if(UI_QT_BIN_DIR)
    set_property(TEST UiE2E APPEND PROPERTY ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:${UI_QT_BIN_DIR}")
endif()
endif()

# ------------------------------------------------------------
# AprilX 客户 E2E（真实窗口）：仅 AprilX 预设构建（UiAprilX 存在）。
# AprilX 无 RenderViewport2DAdapter 诊断口，测试按对象名 "aprilx.viewport.<id>"
# 在控件树中寻址真实视口。
# ------------------------------------------------------------
if(TARGET UiAprilX)
add_executable(AprilXUiE2E e2e/tstAprilXE2E.cpp)
target_link_libraries(AprilXUiE2E PRIVATE
    Qt::Test
    Qt::Widgets
    ${UI_CUSTOMER_TARGET}
    ${UI_SHELL_TARGET}
    ${UI_DIALOGS_TARGET}
    UICommon
    UI2D
    Log)
add_test(NAME AprilXUiE2E COMMAND AprilXUiE2E)
set_tests_properties(AprilXUiE2E PROPERTIES
    LABELS "e2e"
    TIMEOUT 300
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
set_property(TEST AprilXUiE2E APPEND PROPERTY ENVIRONMENT_MODIFICATION
    "PATH=path_list_prepend:$<TARGET_FILE_DIR:${UI_SHELL_TARGET}>")
if(UI_QT_BIN_DIR)
    set_property(TEST AprilXUiE2E APPEND PROPERTY ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:${UI_QT_BIN_DIR}")
endif()
endif()

# CommandToolBarFactory：props 校验 + QToolBar 构建（GUI，offscreen）
msUiAddTest(NAME CommandToolBar
    SOURCES unit/Assembly/tstCommandToolBar.cpp
    GUI
    LIBS ${UI_SHELL_TARGET}
    LABELS unit)
msUiTestTargetName(_tstCommandToolBar CommandToolBar)
target_include_directories(${_tstCommandToolBar} PRIVATE "${UI_SHELL_SOURCE_DIR}/src")
