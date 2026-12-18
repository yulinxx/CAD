# 分层依赖自动检查：越界 include 即失败，作为 ctest 一部分运行。
# 规则与 README 中的依赖表保持一致。
# 使用：cmake -DUI_SOURCE_DIR=<root> -P cmake/CheckLayers.cmake

# CMP0219：宏参数中反斜杠的处理方式。NEW 策略保留原始反斜杠，
# 这对正则表达式至关重要（\. 不应被解释为转义序列）。
# 该策略在 CMake 4.4 引入，项目最低版本为 4.3，需按可用性启用。
if(POLICY CMP0219)
    cmake_policy(SET CMP0219 NEW)
endif()

if(NOT UI_SOURCE_DIR)
    message(FATAL_ERROR "UI_SOURCE_DIR is not set")
endif()

set(_violations "")

# ============================================================
# 公共变量：统一层目录名与引用前缀，避免硬编码。
# ============================================================

# 公共头根目录（include 路径第一级）。
set(_pub_root "include/UiShell")

# 各层目录名：Contract 是所有层共享的最底层。
set(_layer_contract   "Contract")
set(_layer_model      "Model")
set(_layer_assembly   "Assembly")
set(_layer_titlebar   "Titlebar")
set(_layer_platform   "Platform")
set(_layer_i18n       "i18n")

# 完整层名列表（用于组装禁止正则）。
set(_all_layers "${_layer_contract}|${_layer_model}|${_layer_assembly}"
                "|${_layer_titlebar}|${_layer_platform}"
                "|${_layer_i18n}")

# 引用前缀：匹配三种形式——公共头 "UiShell/<层>/xxx.h"、内部头 "../<层>/xxx.h"、
# src 根相对写法 "<层>/xxx.h"。
set(_ref "(UiShell/|\\.\\./|#include[ \t]*\")")

# 常见禁区正则片段：Qt Widgets 类型、Win32 API、窗口基类。
set(_forbid_qtwidgets "QWidget|QMainWindow|QApplication|QtWidgets")
set(_forbid_win32     "windows\\.h|windowsx\\.h|HWND|WNDPROC")

# ============================================================
# 辅助宏
# ============================================================

# _scan_scope_except(<forbid_regex> <allow_regex> <glob> [<glob> ...])
# 与 _scan_scope 相同，但命中 allow_regex 的行视为显式放行（窄契约例外）。
macro(_scan_scope_except forbid_regex allow_regex)
    set(_files "")
    foreach(_glob ${ARGN})
        file(GLOB_RECURSE _matched "${UI_SOURCE_DIR}/${_glob}")
        list(APPEND _files ${_matched})
    endforeach()

    # 路径大小写错误或目录改名将导致 glob 匹配 0 个文件；每个 scope 至少命中一个，否则按配置错误失败。
    if(NOT _files)
        message(FATAL_ERROR "Layer check scope matched no files: ${ARGN}")
    endif()

    foreach(_file IN LISTS _files)
        file(STRINGS "${_file}" _lines REGEX "^[ \t]*#include")
        foreach(_line IN LISTS _lines)
            if(_line MATCHES "${forbid_regex}" AND NOT _line MATCHES "${allow_regex}")
                file(RELATIVE_PATH _rel "${UI_SOURCE_DIR}" "${_file}")
                list(APPEND _violations "${_rel}: ${_line}")
            endif()
        endforeach()
    endforeach()
endmacro()

# _scan_scope(<forbid_regex> <glob> [<glob> ...])
# 逐文件读取 #include 行，命中 forbid_regex 即记为越界；仅扫描显式 glob。
macro(_scan_scope forbid_regex)
    _scan_scope_except("${forbid_regex}" "^$" ${ARGN})
endmacro()

# _scan_lines(<token_regex> <glob> [<glob> ...])
# 不限于 #include 的代码级扫描，用于检测不经过头文件的越界写法。
macro(_scan_lines token_regex)
    set(_files "")
    foreach(_glob ${ARGN})
        file(GLOB_RECURSE _matched "${UI_SOURCE_DIR}/${_glob}")
        list(APPEND _files ${_matched})
    endforeach()

    if(NOT _files)
        message(FATAL_ERROR "Line scan scope matched no files: ${ARGN}")
    endif()

    foreach(_file IN LISTS _files)
        file(STRINGS "${_file}" _lines REGEX "${token_regex}")
        foreach(_line IN LISTS _lines)
            file(RELATIVE_PATH _rel "${UI_SOURCE_DIR}" "${_file}")
            list(APPEND _violations "${_rel}: ${_line}")
        endforeach()
    endforeach()
endmacro()

# _scan_lines_except(<token_regex> <allow_path_regex> <allow_line_regex> <glob> [<glob> ...])
# 与 _scan_lines 相同，但“文件路径命中 allow_path_regex 且该行命中 allow_line_regex”
# 的行视为显式放行。路径与行必须同时命中，避免把某个写法全局豁免。
macro(_scan_lines_except token_regex allow_path_regex allow_line_regex)
    set(_files "")
    foreach(_glob ${ARGN})
        file(GLOB_RECURSE _matched "${UI_SOURCE_DIR}/${_glob}")
        list(APPEND _files ${_matched})
    endforeach()

    if(NOT _files)
        message(FATAL_ERROR "Line scan scope matched no files: ${ARGN}")
    endif()

    foreach(_file IN LISTS _files)
        file(RELATIVE_PATH _rel "${UI_SOURCE_DIR}" "${_file}")
        file(STRINGS "${_file}" _lines REGEX "${token_regex}")
        foreach(_line IN LISTS _lines)
            if(_rel MATCHES "${allow_path_regex}" AND _line MATCHES "${allow_line_regex}")
                continue()
            endif()
            list(APPEND _violations "${_rel}: ${_line}")
        endforeach()
    endforeach()
endmacro()

# _check_contract_whitelist(<layer_name> <allowed_contract_headers...>)
# 检查某层对 Contract 的引用是否仅限于白名单头文件，防止扩大依赖面。
macro(_check_contract_whitelist layer_name)
    set(_files "")
    file(GLOB_RECURSE _files
        "${UI_SOURCE_DIR}/${_pub_root}/${layer_name}/*.h"
        "${UI_SOURCE_DIR}/src/${layer_name}/*.h"
        "${UI_SOURCE_DIR}/src/${layer_name}/*.cpp")

    if(NOT _files)
        message(FATAL_ERROR "Contract whitelist scope matched no files: ${layer_name}")
    endif()

    # 组装白名单正则：允许的头文件名用 | 分隔。
    set(_whitelist_regex "")
    foreach(_h ${ARGN})
        if(_whitelist_regex)
            string(APPEND _whitelist_regex "|")
        endif()
        string(APPEND _whitelist_regex "${_h}\\.h")
    endforeach()

    foreach(_file IN LISTS _files)
        file(STRINGS "${_file}" _lines REGEX "^[ \t]*#include.*UiShell/Contract/")
        foreach(_line IN LISTS _lines)
            if(NOT _line MATCHES "(${_whitelist_regex})")
                file(RELATIVE_PATH _rel "${UI_SOURCE_DIR}" "${_file}")
                list(APPEND _violations "${_rel}: ${_line}")
            endif()
        endforeach()
    endforeach()
endmacro()

# ============================================================
# 分层检查规则
# ============================================================

# --- contract ---
# 最底层：仅允许 QtCore 与自身，禁止反向依赖上层模块或窗口类型。
# 禁止 model/Assembly/TitleBar/platform/i18n 公共头，以及 QtWidgets 与 Win32 头。
_scan_scope("${_ref}(${_layer_model}|${_layer_assembly}|${_layer_titlebar}|${_layer_platform}|${_layer_i18n})/|${_forbid_qtwidgets}|${_forbid_win32}"
    "${_pub_root}/${_layer_contract}/*.h")

# --- model ---
# 仅允许 contract + QtCore，禁止出现界面/平台类型。
_scan_scope("${_ref}(${_layer_assembly}|${_layer_titlebar}|${_layer_platform})/|${_forbid_qtwidgets}|${_forbid_win32}"
    "src/${_layer_model}/*.h" "src/${_layer_model}/*.cpp")

# --- 公开头整体 ---
# Model 有公开头，Assembly 层需要它提供的 MenuNodeInfo；其余层的公开头禁止引用内部 Model。
_scan_scope("${_ref}${_layer_model}/"
    "${_pub_root}/Contract/*.h"
    "${_pub_root}/Platform/*.h"
    "${_pub_root}/${_layer_titlebar}/*.h"
    "${_pub_root}/i18n/*.h"
    "${_pub_root}/About/*.h"
    "${_pub_root}/Export.h")

# --- TitleBar ---
# 独立类：不得依赖 model/Assembly/platform，不得直接操作 QMainWindow。
_scan_scope("${_ref}(${_layer_model}|${_layer_assembly}|${_layer_platform})/|QMainWindow|ShellRuntime|AssemblyPlanner|${_forbid_win32}"
    "${_pub_root}/${_layer_titlebar}/*.h" "src/${_layer_titlebar}/*.h" "src/${_layer_titlebar}/*.cpp")

# TitleBar 仅允许 contract 的 TitleBarSpec 与 IApiObject；其余 contract 头视为越界。
# 单独扫描是因为上面的 forbid_regex 只拦整层目录。
_check_contract_whitelist("${_layer_titlebar}" TitleBarSpec IApiObject)

# --- platform ---
# 接口头 src/Platform/WindowFrame.h 不得出现平台类型；Win32 仅限 WindowsWindowFrame.cpp。
# 非 Windows 实现同样不能引用 Win32 头，否则跨平台配置无法编译。
_scan_scope("${_forbid_win32}|QAbstractNativeEventFilter"
    "src/${_layer_platform}/WindowFrame.h")
_scan_scope("windows\\.h|windowsx\\.h|HWND"
    "src/${_layer_platform}/WindowFrameFactory.cpp" "src/${_layer_platform}/QtWindowFrame.cpp")

# --- assembly ---
# 公共头只暴露接口/前向声明；实现文件不得直接使用 Win32。
# 禁止公共头反向依赖 TitleBar/platform/i18n。
_scan_scope("${_forbid_win32}"
    "${_pub_root}/${_layer_assembly}/*.h" "src/${_layer_assembly}/*.h" "src/${_layer_assembly}/*.cpp")
_scan_scope("${_ref}(${_layer_titlebar}|${_layer_platform}|${_layer_i18n})/"
    "${_pub_root}/${_layer_assembly}/*.h")

# --- i18n ---
# 纯 QtCore：不得出现界面/平台类型，也不得依赖 model/Assembly/TitleBar/platform。
_scan_scope("${_ref}(${_layer_model}|${_layer_assembly}|${_layer_titlebar}|${_layer_platform})/|${_forbid_qtwidgets}|${_forbid_win32}"
    "${_pub_root}/${_layer_i18n}/*.h" "src/${_layer_i18n}/*.h" "src/${_layer_i18n}/*.cpp")

# --- customers（客户模块） ---
# 仅允许 contract：不得接触 model/Assembly/TitleBar/platform 内部。
# 例外：客户可见 AA::IShellRuntime / AA::ICommand* 这类 Assembly 窄契约，
# 宿主通过 IRuntimeBinding 显式回绑运行时；只放行 IShellRuntime.h，
# 其余 Assembly 内部头由下方逐文件白名单检查。
_scan_scope_except(
    "${_ref}(${_layer_model}|${_layer_assembly}|${_layer_titlebar}|${_layer_platform})/|QMainWindow|${_forbid_win32}"
    "#include[ \t]*\"UiShell/Assembly/IShellRuntime\\.h\""
    "customers/*/CustomerModule.cpp")

# 客户模块对 Assembly 的唯一例外：窄运行时/命令契约（见 MIGRATION §3 已知例外）。
# 其他 Assembly 头（ShellRuntime、ProfilePipeline、ShellView 等）仍视为越界。
file(GLOB _UI_customer_modules "${UI_SOURCE_DIR}/customers/*/CustomerModule.cpp")
foreach(_file IN LISTS _UI_customer_modules)
    file(STRINGS "${_file}" _assembly_includes
        REGEX "^[ \t]*#include[ \t]*\"UiShell/Assembly/")
    foreach(_line IN LISTS _assembly_includes)
        if(NOT _line MATCHES "UiShell/Assembly/(IShellRuntime|ICommand[A-Za-z0-9_]*)\\.h")
            file(RELATIVE_PATH _rel "${UI_SOURCE_DIR}" "${_file}")
            list(APPEND _violations "${_rel}: ${_line}")
        endif()
    endforeach()
endforeach()

# ============================================================
# UiShell（宿主）/ UiCad（共享 CAD UI）/ customers（客户 UI）三层边界
# 设计：Docs/superpowers/specs/2026-12-14-uicad-shared-ui-layer-design.md §3/§6
# 依赖方向 customers -> UiCad -> UiShell(Contract)；反向引用一律违规。
# UiCad 是 UiShell 的兄弟目录，因此用 ../UiCad 相对 UI_SOURCE_DIR 访问
# （报告里的路径也以 ../UiCad 开头）。
# ============================================================

# --- 客户目录：不得直接 include 引擎 / IO / CAM / 硬件 ---
# 客户只经 UiCad 的端口/服务使用 CAD 能力（设计 §6 规则 3）。
# Engine/FileIO/CAM/Hardware 为零容忍；Engine2D/Engine3D 的存量依赖是已跟踪
# 债务（R19：UI2D/UI3D 控件依赖保留，不在本批清零），以文件白名单冻结：
# 白名单里的文件仍被扫描，但 Engine2D/3D 命中放行；新文件出现任何 Engine
# include 立即失败。清单只减不增：条目不再被命中时失败，长度超过当前债务数
# （13）时也失败，新增条目必须先删旧条目并经 review。
#
# 文件级白名单本身只冻结“哪些文件可以碰 Engine2D/3D”，不冻结“碰多少次”：
# 同一文件再加十条 include 仍会被放行。因此另立逐文件计数上限（实测基线
# 2026-12-15 @ bd9a4703）：总量 52 行（不含 tests；含 tests 为 62 行，见 R19）。
# 任一文件超过自己的上限、或总量超过 52，立即失败。要调整上限必须先删除等量
# 旧 include 并经 review。
# 测试目录不计入（与 Task 19 的结构验收口径一致：rg -v '/tests/'）。
set(_customer_engine_debt
    "customers/April/CompositionRoot.cpp"
    "customers/April/algorithm/ArrayAlgorithmSlice.cpp"
    "customers/April/algorithm/ArrayAlgorithmSlice.h"
    "customers/April/algorithm/ArrayRevisionSource.h"
    "customers/April/ports/CommandStateBridge.cpp"
    "customers/April/ports/CompositionRootAdapter.cpp"
    "customers/April/ports/FileDropHandler.cpp"
    "customers/April/ports/SceneTreeBinding.cpp"
    "customers/April/ports/SceneTreeDataSource.cpp"
    "customers/AprilX/ports/CadSceneBindingPort.cpp"
    "customers/AprilX/ports/DocumentOperationBindings.cpp"
    "customers/AprilX/ports/DocumentSceneStore.cpp")

# 逐文件计数基线（与上面的白名单一一对应，见文件头说明）。格式：路径=上限。
set(_customer_engine_debt_caps
    "customers/April/CompositionRoot.cpp=6"
    "customers/April/algorithm/ArrayAlgorithmSlice.cpp=4"
    "customers/April/algorithm/ArrayAlgorithmSlice.h=3"
    "customers/April/algorithm/ArrayRevisionSource.h=1"
    "customers/April/ports/CommandStateBridge.cpp=1"
    "customers/April/ports/CompositionRootAdapter.cpp=6"
    "customers/April/ports/FileDropHandler.cpp=4"
    "customers/April/ports/SceneTreeBinding.cpp=5"
    "customers/April/ports/SceneTreeDataSource.cpp=5"
    "customers/AprilX/ports/CadSceneBindingPort.cpp=6"
    "customers/AprilX/ports/DocumentOperationBindings.cpp=2"
    "customers/AprilX/ports/DocumentSceneStore.cpp=8")

# 只减不增的硬上限：当前 13 条。新增债务必须同时删除旧条目（review 把关）。
list(LENGTH _customer_engine_debt _customer_engine_debt_count)
if(_customer_engine_debt_count GREATER 13)
    list(APPEND _violations
        "customers Engine2D/3D debt list grew to ${_customer_engine_debt_count} entries (cap 13): it is shrink-only")
endif()

# 逐文件/总量计数上限：文件白名单不能阻止同一文件内继续加 include。
set(_customer_engine_debt_total 0)
set(_customer_engine_debt_total_cap 52)

file(GLOB_RECURSE _UI_customer_files "${UI_SOURCE_DIR}/customers/*")
list(FILTER _UI_customer_files EXCLUDE REGEX "[/\\\\][Tt]ests?[/\\\\]")
if(NOT _UI_customer_files)
    message(FATAL_ERROR "Customer engine check scope matched no files: customers/*")
endif()

set(_customer_engine_debt_hit "")
foreach(_file IN LISTS _UI_customer_files)
    file(STRINGS "${_file}" _lines REGEX "^[ \t]*#include")
    set(_file_debt_hits 0)
    foreach(_line IN LISTS _lines)
        if(NOT _line MATCHES "#include[ \t]*\"(Engine|Engine2D|Engine3D|FileIO|CAM|Hardware)/")
            continue()
        endif()
        file(RELATIVE_PATH _rel "${UI_SOURCE_DIR}" "${_file}")
        if(_line MATCHES "#include[ \t]*\"Engine(2D|3D)/" AND _rel IN_LIST _customer_engine_debt)
            list(APPEND _customer_engine_debt_hit "${_rel}")
            math(EXPR _file_debt_hits "${_file_debt_hits} + 1")
            continue()
        endif()
        list(APPEND _violations "${_rel}: ${_line}")
    endforeach()
    if(_file_debt_hits GREATER 0)
        set(_file_cap_found FALSE)
        foreach(_cap IN LISTS _customer_engine_debt_caps)
            string(REPLACE "=" ";" _cap_parts "${_cap}")
            list(GET _cap_parts 0 _cap_path)
            list(GET _cap_parts 1 _cap_count)
            if(_cap_path STREQUAL _rel)
                set(_file_cap_found TRUE)
                math(EXPR _customer_engine_debt_total
                    "${_customer_engine_debt_total} + ${_file_debt_hits}")
                if(_file_debt_hits GREATER _cap_count)
                    list(APPEND _violations
                        "${_rel}: Engine2D/3D includes grew to ${_file_debt_hits} (cap ${_cap_count}): debt is shrink-only")
                endif()
            endif()
        endforeach()
        if(NOT _file_cap_found)
            list(APPEND _violations
                "${_rel}: Engine2D/3D debt file has no count cap (add it only by removing another entry)")
        endif()
    endif()
endforeach()
if(_customer_engine_debt_total GREATER _customer_engine_debt_total_cap)
    list(APPEND _violations
        "customers Engine2D/3D include total grew to ${_customer_engine_debt_total} (cap ${_customer_engine_debt_total_cap}): debt is shrink-only")
endif()
foreach(_debt IN LISTS _customer_engine_debt)
    if(NOT _debt IN_LIST _customer_engine_debt_hit)
        list(APPEND _violations "${_debt}: stale Engine2D/3D debt entry (delete it)")
    endif()
endforeach()

# --- 客户目录：不得 include UI/ 内部路径 ---
# 客户只能走 UiCad 公共头；需要 Kit 时由 UiCad/Kit/ 转发（设计 §6 规则 3）。
_scan_scope("#include[ \t]*\"UI/" "customers/*")

# --- UiCad：不得反向依赖客户或 UiShell 内部实现 ---
# 共享 CAD UI 在客户与宿主之下，只能依赖 UiShell 的 Contract/公共头（设计 §6 规则 2）。
_scan_scope("#include[ \t]*\"(customers/|UiShell/src/)" "../UiCad/*.h" "../UiCad/*.cpp")

# --- UiCad：不得出现 April/AprilX 产品分支或运行期字符串 ---
# 产品差异由客户注入 ProductInfo（设计 §6 规则 6）；注释里的 April 不算，
# 规则只匹配字符串字面量。例外同时限定文件与行：
#   - 只有 EmergencyStopController 的旧 QSettings 身份迁移调用放行
#     （历史命名，见该文件注释；两行分别是调用首行与续行）。
# `if (product == QStringLiteral("April"))` 这类品牌分支在任何文件都违规。
# UiCad/Test 断言品牌行为，不属于产品分支，故只扫 include/src/ports/commands
# （src 内的回归测试仍被扫描，保持保守）。
_scan_lines_except(
    "\"[^\"]*AprilX?[^\"]*\""
    "UiCad/src/UI/Safety/EmergencyStopController\\.cpp$"
    "QSettings legacy\\(.*QStringLiteral\\(\"April\"\\),$|^[ \t]*QStringLiteral\\(\"April\"\\)\\);$"
    "../UiCad/include/*.h"
    "../UiCad/src/*.h" "../UiCad/src/*.cpp"
    "../UiCad/ports/*.h" "../UiCad/ports/*.cpp"
    "../UiCad/commands/*.h" "../UiCad/commands/*.cpp")

# --- UiShell 宿主：不得 include 共享 CAD UI ---
# 宿主只定义 Contract，由客户把 UiCad 能力注入。
# customers 例外（它们就是 UiCad 的使用者）；tests 例外（链接 UiCad 验证端口契约）。
_scan_scope("#include[ \t]*\"UiCad/"
    "include/UiShell/**" "src/**" "dialogs/**" "main/**")

# --- dialogs（共享对话框库 UiDialogs） ---
# 链进客户库：仅允许 contract 与 Qt Widgets，不得接触 shell 内部或直接操作主窗口。
_scan_scope("${_ref}(${_layer_model}|${_layer_assembly}|${_layer_titlebar}|${_layer_platform}|${_layer_i18n})/|QMainWindow|ShellRuntime|${_forbid_win32}"
    "dialogs/*.h" "dialogs/*.cpp")

# --- shell 不认识具体对话框 ---
# 关于框等对话框在 UiDialogs / 客户库里，由客户模块按 id 注册。
_scan_scope("UiDialogs/"
    "src/*.h" "src/*.cpp" "${_pub_root}/*.h")

# --- entry app（入口） ---
# 不直接依赖 model/TitleBar/platform 内部。
# 覆盖 main/*.cpp 与 main/*/*.cpp。
_scan_scope("${_ref}(${_layer_model}|${_layer_titlebar}|${_layer_platform})/|windows\\.h|windowsx\\.h|HWND"
    "main/*.cpp" "main/*/*.cpp")

# ============================================================
# 代码级补充扫描（include 检查抓不到的口子）
# ============================================================

# 祖先窗口强转属于越界依赖：标题栏与客户模块不得向上查找主窗口。
# 用代码级扫描补住 include 检查抓不到的口子。
# ============================================================
# 低耦合守卫：UiShell 核心（Contract/Model/Assembly/TitleBar/Platform/i18n + UiDialogs + main）
# 不得 include / 引用 Main 框架、CadApplication、Main::AppBootstrapper、ApplicationCompositionRoot、UiWorkbench。
# customers/<X> 是唯一允许耦合 CadApplication 与客户组合根的层，不在此扫描范围内。
# ============================================================
set(_forbid_main_coupling
    "Main/Src|Main/|Composition/|ApplicationCompositionRoot|AppBootstrapper|CadApplication|UiWorkbench|MainApp")

_scan_scope("${_forbid_main_coupling}"
    "include/UiShell/**"
    "src/**"
    "dialogs/**"
    "main/**"
)

_scan_lines("${_forbid_main_coupling}"
    "include/UiShell/**"
    "src/**"
    "dialogs/**"
    "main/*.cpp" "main/*/*.cpp" "main/*/*.h"
)

_scan_lines("parentWidget\\s*\\(\\s*\\)\\s*->"
    "${_pub_root}/${_layer_titlebar}/*.h" "src/${_layer_titlebar}/*.h" "src/${_layer_titlebar}/*.cpp"
    "customers/*/CustomerModule.cpp")

# 公开头不得出现标准库类型：std::string、vector、function、unique_ptr 等的布局随编译器、
# CRT 与 _ITERATOR_DEBUG_LEVEL 变化，跨 DLL 传递即内存问题（规则见 include/UiShell/Export.h）。
# 例外：Retranslatable.h / CommandTable.h（仅在客户模块内实例化），
# FeatureFlag.h / WindowSpec.h / WindowFrame.h / Export.h（仅传递函数对象、智能指针、optional）。
# IAlgorithmService.h 同属“仅传递函数对象/智能指针”类别：std::function 回调与
# shared_ptr 任务句柄由客户注入、线程池实现消费；外壳只前向声明指针，不跨 shell 边界调用 std 回调。
# AlgorithmSchema.h / AlgorithmTypes.h 与 IAlgorithmService.h 同类：只传递 std::function
# 回调（跨字段校验器）与 std::shared_ptr 任务句柄（算法输入/输出快照），由客户模块和
# 线程池实现持有并消费；外壳只前向声明指针，不跨 shell 边界持有标准库对象。
file(GLOB_RECURSE _UI_pub_headers "${UI_SOURCE_DIR}/${_pub_root}/*.h")
list(FILTER _UI_pub_headers EXCLUDE REGEX "/(Retranslatable|CommandTable|FeatureFlag|WindowSpec|WindowFrame|Export|IAlgorithmService|AlgorithmSchema|AlgorithmTypes)\\.h$")
if(NOT _UI_pub_headers)
    message(FATAL_ERROR "Std-type check scope matched no files: ${_pub_root}")
endif()
foreach(_file IN LISTS _UI_pub_headers)
    file(STRINGS "${_file}" _lines REGEX "std::|#include[ \t]*<(string|string_view|vector|map|unordered_map|set|unordered_set|list|deque|array|memory|functional|optional|variant|any|tuple|exception|stdexcept)>")
    foreach(_line IN LISTS _lines)
        # 注释中的 std:: 不算。
        if(_line MATCHES "^[ \t]*//")
            continue()
        endif()
        file(RELATIVE_PATH _rel "${UI_SOURCE_DIR}" "${_file}")
        list(APPEND _violations "${_rel}: std type in public header: ${_line}")
    endforeach()
endforeach()

# ============================================================
# P3 WP1：客户边界棘轮（不改变代码，只冻结存量）
# ============================================================

# 客户生产代码不得新增 include UiCad 内部源码目录（UiCad/src|ports|commands 小写路径）。
# 公共头 UiCad/Ports/*（大写 P）属于 include/UiCad，P3 WP3 再下线。
# 2026-12-17 P3 相对转发清理后，存量客户实现暂以根相对/相对路径引用内部头；
# 冻结为 shrink-only 债务，待 P1 WP2/WP3 迁到公共接口后逐条删除（只减不增）。
set(_customer_uicad_internal_caps
    "customers/April/CompositionRoot.cpp=3"
    "customers/April/CustomerModule.cpp=1"
    "customers/April/commands/OperationCommandSink.cpp=1"
    "customers/April/ports/CompositionRootAdapter.h=1"
    "customers/April/ports/EmergencyStopOverlay.cpp=1"
    "customers/April/ports/EmergencyStopShellBinding.cpp=2"
    "customers/April/ports/SceneTreeDataSource.cpp=2"
    "customers/AprilX/commands/AprilXCommandSink.cpp=1"
    "customers/AprilX/composition/CadComposition.h=1"
    "customers/AprilX/ports/CadCommandPort.cpp=2"
    "customers/AprilX/ports/CadDocumentViewportFactory.cpp=3"
    "customers/AprilX/ports/CadDocumentViewportFactory.h=1"
    "customers/AprilX/ports/CadLaserProcessPort.cpp=1"
    "customers/AprilX/ports/CadSceneBindingPort.cpp=4"
    "customers/AprilX/ports/DocumentOperationBindings.cpp=5"
    "customers/AprilX/ports/DocumentSceneStore.cpp=4")
set(_customer_uicad_internal_total_cap 33)
set(_customer_uicad_internal_total 0)
file(GLOB_RECURSE _cust_src_files "${UI_SOURCE_DIR}/customers/*.h" "${UI_SOURCE_DIR}/customers/*.cpp")
list(FILTER _cust_src_files EXCLUDE REGEX "[/\\\\][Tt]ests?[/\\\\]")
foreach(_file IN LISTS _cust_src_files)
    file(STRINGS "${_file}" _lines REGEX "^[ \t]*#include")
    set(_file_internal_hits 0)
    foreach(_line IN LISTS _lines)
        if(_line MATCHES "#include[ \t]*\"((\\.\\./)+)?UiCad/(src|ports|commands)/")
            math(EXPR _file_internal_hits "${_file_internal_hits} + 1")
        endif()
    endforeach()
    if(_file_internal_hits GREATER 0)
        file(RELATIVE_PATH _rel "${UI_SOURCE_DIR}" "${_file}")
        set(_cap_found FALSE)
        foreach(_cap IN LISTS _customer_uicad_internal_caps)
            string(REPLACE "=" ";" _cap_parts "${_cap}")
            list(GET _cap_parts 0 _cap_path)
            list(GET _cap_parts 1 _cap_count)
            if(_cap_path STREQUAL _rel)
                set(_cap_found TRUE)
                math(EXPR _customer_uicad_internal_total "${_customer_uicad_internal_total} + ${_file_internal_hits}")
                if(_file_internal_hits GREATER _cap_count)
                    list(APPEND _violations
                        "${_rel}: UiCad internal includes grew to ${_file_internal_hits} (cap ${_cap_count}, P1 WP2/WP3 shrink-only)")
                endif()
            endif()
        endforeach()
        if(NOT _cap_found)
            list(APPEND _violations
                "${_rel}: includes UiCad internal source dir (forbidden, P1 WP2/WP3): ${_file_internal_hits}")
        endif()
    endif()
endforeach()
if(_customer_uicad_internal_total GREATER _customer_uicad_internal_total_cap)
    list(APPEND _violations
        "customer UiCad internal includes total ${_customer_uicad_internal_total} (cap ${_customer_uicad_internal_total_cap}, P1 WP2/WP3 shrink-only)")
endif()

# 客户 CMakeLists 不得把 UiCad/src|ports|commands、Main/Src、UI/3D/Include|Src、Stubs
# 加进 target_include_directories（P3 WP5 清零）。存量冻结：只减不增。
# 注意：file(STRINGS REGEX) 在含 CJK/; 的行上可能返回片段，故不做注释过滤，
# 直接按匹配行数冻结（含注释行）；P3 WP5 清理时一并下调。
set(_customer_cmake_private_include_caps
    "customers/April/CMakeLists.txt=13"
    "customers/AprilX/CMakeLists.txt=14")
set(_customer_cmake_private_include_total_cap 27)
set(_customer_cmake_private_include_total 0)
file(GLOB_RECURSE _cust_cmake_files "${UI_SOURCE_DIR}/customers/*/CMakeLists.txt" "${UI_SOURCE_DIR}/customers/*/*/CMakeLists.txt")
list(FILTER _cust_cmake_files EXCLUDE REGEX "[/\\\\][Tt]ests?[/\\\\]")
foreach(_file IN LISTS _cust_cmake_files)
    file(RELATIVE_PATH _rel "${UI_SOURCE_DIR}" "${_file}")
    file(STRINGS "${_file}" _lines REGEX "UiCad/(ports|commands|src)|Main/Src|UI/3D/(Include|Src)|Main/Src/Stubs")
    list(LENGTH _lines _file_hits)
    if(_file_hits GREATER 0)
        set(_cap_found FALSE)
        foreach(_cap IN LISTS _customer_cmake_private_include_caps)
            string(REPLACE "=" ";" _cap_parts "${_cap}")
            list(GET _cap_parts 0 _cap_path)
            list(GET _cap_parts 1 _cap_count)
            if(_cap_path STREQUAL _rel)
                set(_cap_found TRUE)
                math(EXPR _customer_cmake_private_include_total "${_customer_cmake_private_include_total} + ${_file_hits}")
                if(_file_hits GREATER _cap_count)
                    list(APPEND _violations
                        "${_rel}: private include-dir refs grew to ${_file_hits} (cap ${_cap_count}, P3 WP5 shrink-only)")
                endif()
            endif()
        endforeach()
        if(NOT _cap_found)
            list(APPEND _violations
                "${_rel}: customer CMake has private include-dir refs (${_file_hits}) with no baseline cap (P3 WP5)")
        endif()
    endif()
endforeach()
if(_customer_cmake_private_include_total GREATER _customer_cmake_private_include_total_cap)
    list(APPEND _violations
        "customer CMake private include-dir refs total ${_customer_cmake_private_include_total} (cap ${_customer_cmake_private_include_total_cap}): shrink-only")
endif()

# UiCad 生产代码不得调用 ApplicationCompositionRoot::instance()（P3 WP4 去单例）。
# 仅 src/Composition/** 允许（定义/兜底）；其余命中需冻结并迁移。
# 注意：file(STRINGS REGEX) 在含 CJK 行上可能返回片段，故不做注释过滤，
# 按匹配行数冻结（Runtime.cpp: 1 调用 + 1 注释 = 2）。
set(_uicad_instance_caps
    "UiCad/src/Runtime.cpp=2")
set(_uicad_instance_total_cap 2)
set(_uicad_instance_total 0)
file(GLOB_RECURSE _uicad_prod_files
    "${UI_SOURCE_DIR}/../UiCad/src/*.h" "${UI_SOURCE_DIR}/../UiCad/src/*.cpp"
    "${UI_SOURCE_DIR}/../UiCad/ports/*.h" "${UI_SOURCE_DIR}/../UiCad/ports/*.cpp"
    "${UI_SOURCE_DIR}/../UiCad/commands/*.h" "${UI_SOURCE_DIR}/../UiCad/commands/*.cpp"
    "${UI_SOURCE_DIR}/../UiCad/include/*.h")
list(FILTER _uicad_prod_files EXCLUDE REGEX "[/\\\\][Tt]ests?[/\\\\]")
list(FILTER _uicad_prod_files EXCLUDE REGEX "/UiCad/src/Composition/")
foreach(_file IN LISTS _uicad_prod_files)
    file(STRINGS "${_file}" _lines REGEX "ApplicationCompositionRoot::instance[ ]*\\(")
    list(LENGTH _lines _file_hits)
    if(_file_hits GREATER 0)
        file(RELATIVE_PATH _rel "${UI_SOURCE_DIR}" "${_file}")
        # normalize ../UiCad prefix for cap matching
        string(REPLACE "../UiCad/" "UiCad/" _rel_norm "${_rel}")
        set(_cap_found FALSE)
        foreach(_cap IN LISTS _uicad_instance_caps)
            string(REPLACE "=" ";" _cap_parts "${_cap}")
            list(GET _cap_parts 0 _cap_path)
            list(GET _cap_parts 1 _cap_count)
            if(_cap_path STREQUAL _rel_norm)
                set(_cap_found TRUE)
                math(EXPR _uicad_instance_total "${_uicad_instance_total} + ${_file_hits}")
                if(_file_hits GREATER _cap_count)
                    list(APPEND _violations
                        "${_rel_norm}: ApplicationCompositionRoot::instance() grew to ${_file_hits} (cap ${_cap_count}, P3 WP4 shrink-only)")
                endif()
            endif()
        endforeach()
        if(NOT _cap_found)
            list(APPEND _violations
                "${_rel_norm}: ApplicationCompositionRoot::instance() forbidden outside src/Composition (${_file_hits}, P3 WP4)")
        endif()
    endif()
endforeach()
if(_uicad_instance_total GREATER _uicad_instance_total_cap)
    list(APPEND _violations
        "UiCad ApplicationCompositionRoot::instance() total ${_uicad_instance_total} (cap ${_uicad_instance_total_cap}): shrink-only")
endif()

# ============================================================
# 汇总输出
# ============================================================

list(LENGTH _violations _count)
if(_count GREATER 0)
    message(STATUS "Layered dependency check failed with ${_count} violation(s):")
    foreach(_v IN LISTS _violations)
        message(STATUS "  ${_v}")
    endforeach()
    message(FATAL_ERROR "Cross-layer dependency violation found")
endif()

message(STATUS "Layered dependency check passed")
