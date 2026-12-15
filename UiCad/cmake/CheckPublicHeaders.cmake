# 公共头纯净性门禁：UiCad/include/UiCad 下的头不得泄露引擎或组合根内部类型。
# 只在代码里检查；注释中提到这些名字（例如“不暴露 IUndoRedoManager”）不算暴露。
if(NOT DEFINED SRC_DIR)
    message(FATAL_ERROR "SRC_DIR is required")
endif()

# 直接禁止：引擎/组合根的具体类型与内部管理器。
# Eg:: 单独计数（见下），因为它有已跟踪的存量前向声明。
set(_forbidden "Engine::|IUndoRedoManager|IPersistenceService|ApplicationCompositionRoot")

# Eg:: 存量基线（只减不增）：公共端口对引擎场景类型的前向声明。
# 2026-12-15 @ bd9a4703 实测：Ports/LaserProcess.h 2 处；Ports/CompositionPorts.h 3 处（过渡期）。
# 其他任何头出现 Eg::、或这些文件超过各自 cap，立即失败。
set(_eg_allow_caps
    "Ports/LaserProcess.h=2"
    "Ports/CompositionPorts.h=3")

# 内部 UI 实现头转发基线（只减不增）：R5/R20 允许公共聚合头与 Kit 头转发
# UI/Common 窄接口，但转发面不得继续扩大。
# 2026-12-15 @ bd9a4703 实测：11 个文件、26 行。
set(_ui_forward_caps
    "Commands.h=3"
    "Document.h=1"
    "Kit/Properties.h=3"
    "Kit/Render.h=1"
    "Kit/SceneTree.h=4"
    "Kit/Widgets.h=4"
    "Properties.h=1"
    "Safety.h=2"
    "Selection.h=2"
    "Services.h=3"
    "View.h=2")
set(_ui_forward_total_cap 26)
set(_ui_forward_total 0)

set(_violations "")

file(GLOB_RECURSE _headers "${SRC_DIR}/*.h")
list(SORT _headers)
if(NOT _headers)
    message(FATAL_ERROR "No public headers found under ${SRC_DIR}")
endif()

foreach(_header IN LISTS _headers)
    file(RELATIVE_PATH _rel "${SRC_DIR}" "${_header}")
    file(READ "${_header}" _content)
    # 去掉 // 行注释与 /* ... */ 块注释，避免注释里的名字误报。
    string(REGEX REPLACE "//[^\n]*" "" _content "${_content}")
    string(REGEX REPLACE "/\\*([^*]|\\*+[^*/])*\\*+/" "" _content "${_content}")

    # Eg:: 单独判定：文件与数量都必须落在基线上。
    string(REGEX MATCHALL "Eg::" _eg_hits "${_content}")
    list(LENGTH _eg_hits _eg_count)
    if(_eg_count GREATER 0)
        set(_eg_cap -1)
        foreach(_cap IN LISTS _eg_allow_caps)
            string(REPLACE "=" ";" _cap_parts "${_cap}")
            list(GET _cap_parts 0 _cap_file)
            list(GET _cap_parts 1 _cap_count)
            if(_cap_file STREQUAL _rel)
                set(_eg_cap ${_cap_count})
            endif()
        endforeach()
        if(_eg_cap LESS 0)
            list(APPEND _violations "${_rel}: Eg:: leaked outside the frozen port headers (${_eg_count})")
        elseif(_eg_count GREATER _eg_cap)
            list(APPEND _violations
                "${_rel}: Eg:: references grew to ${_eg_count} (cap ${_eg_cap}): shrink-only")
        endif()
        # 已单独计数；从内容里移除后再跑通用禁止项。
        string(REGEX REPLACE "Eg::" "" _content "${_content}")
    endif()

    if(_content MATCHES "${_forbidden}")
        list(APPEND _violations "${_rel}: leaks internal type (${_forbidden})")
    endif()

    # UI/ 转发：只允许基线内的文件与行数。
    string(REGEX MATCHALL "#include[ \t]*\"UI/" _ui_hits "${_content}")
    list(LENGTH _ui_hits _ui_count)
    if(_ui_count GREATER 0)
        set(_ui_cap -1)
        foreach(_cap IN LISTS _ui_forward_caps)
            string(REPLACE "=" ";" _cap_parts "${_cap}")
            list(GET _cap_parts 0 _cap_file)
            list(GET _cap_parts 1 _cap_count)
            if(_cap_file STREQUAL _rel)
                set(_ui_cap ${_cap_count})
            endif()
        endforeach()
        if(_ui_cap LESS 0)
            list(APPEND _violations
                "${_rel}: includes internal UI/ header without a baseline entry (${_ui_count})")
        elseif(_ui_count GREATER _ui_cap)
            list(APPEND _violations
                "${_rel}: UI/ forwarding grew to ${_ui_count} (cap ${_ui_cap}): shrink-only")
        endif()
        math(EXPR _ui_forward_total "${_ui_forward_total} + ${_ui_count}")
    endif()
endforeach()

if(_ui_forward_total GREATER _ui_forward_total_cap)
    list(APPEND _violations
        "UiCad public headers forward ${_ui_forward_total} internal UI/ includes (cap ${_ui_forward_total_cap}): shrink-only")
endif()

if(_violations)
    string(REPLACE ";" "\n  - " _violation_text "${_violations}")
    message(FATAL_ERROR "Public header purity violation:\n  - ${_violation_text}")
endif()

list(LENGTH _headers _count)
message(STATUS "Checked ${_count} public headers for forbidden types (${_ui_forward_total} frozen UI/ forwards)")
