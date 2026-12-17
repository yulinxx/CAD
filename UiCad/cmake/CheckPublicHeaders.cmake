# 公共头纯净性门禁：UiCad/include/UiCad 下的头不得泄露引擎/组合根/内部实现。
# 只在代码里检查；注释中提到这些名字（例如“不暴露 IUndoRedoManager”）不算暴露。
if(NOT DEFINED SRC_DIR)
    message(FATAL_ERROR "SRC_DIR is required")
endif()

# 直接禁止（0 容忍）：引擎/组合根的具体类型与内部管理器。
# Eg:: 单独计数（见下），因为它有已跟踪的存量前向声明。
set(_forbidden "Engine::|IUndoRedoManager|IPersistenceService|ApplicationCompositionRoot")

# 扩充禁用词（P3 WP1）：内部实现/引擎类型不得进入公共头。
# 存量按文件+计数冻结（只减不增）；新文件出现即失败。
# 2026-12-17 基线（去注释后，已移除 Eg:: 再计数）：
#   Document.h=1, Safety.h=1, Services.h=1, Ports/CompositionPorts.h=14, Ports/LaserProcess.h=6
set(_internal_type_caps
    "Document.h=1"
    "Safety.h=1"
    "Services.h=1"
    "Layers.h=1"  # false positive: method name openLayerManager contains LayerManager
    "Ports/CompositionPorts.h=14"
    "Ports/LaserProcess.h=6")
set(_internal_type_regex
    "Engine2D|Engine3D|SceneDocument2D|SceneManager|OperationBus|LayerManager|QtLayerManagerBridge|FileDialogService|EmergencyStopController")

# Eg:: 存量基线（只减不增）：公共端口对引擎场景类型的前向声明。
# 2026-12-15 @ bd9a4703 实测：Ports/LaserProcess.h 2 处；Ports/CompositionPorts.h 3 处（过渡期）。
# 其他任何头出现 Eg::、或这些文件超过各自 cap，立即失败。
set(_eg_allow_caps
    "Ports/LaserProcess.h=2"
    "Ports/CompositionPorts.h=3")

# 相对转发基线（只减不增，P3 WP1 冻结）：公共头不得用 ../ 转发内部实现。
# 2026-12-17 实测：23 个文件、27 行。每清理一个文件/一行就同步下调/删除。
set(_relative_forward_caps
    "CadCommandExecution.h=1"
    "Document.h=1"
    "Safety.h=2"
    "Selection.h=1"
    "Services.h=1"
    "View.h=1"
    "Kit/Render.h=1"
    "Kit/SceneTree.h=4"
    "Composition/AlgorithmOperationRegistry.h=1"
    "Composition/EditOperationRegistry.h=1"
    "Composition/ImportExportServiceSetup.h=1"
    "Composition/OpRegistryTypes.h=1"
    "Composition/ViewOperationRegistry.h=1"
    "Ports/ApplyingAlgorithmService.h=1"
    "Ports/DefaultViewportFactory.h=1"
    "Ports/DeleteSelected3DResultApplier.h=1"
    "Ports/DrawnEntity2DResultApplier.h=1"
    "Ports/ICadViewport.h=1"
    "Ports/RenderViewport2DAdapter.h=1"
    "Ports/SceneCommand3DResultApplier.h=1"
    "Ports/ViewDisplayState3D.h=1"
    "Ports/Viewport3DAdapter.h=1"
    "Ports/Viewport3DServices.h=1")
set(_relative_forward_total_cap 27)

# 内部 UI 实现头转发基线（只减不增）：允许公共聚合头与 Kit 头转发
# UI/Common 窄接口，但转发面不得继续扩大。
# 2026-12-17 真实值（去注释口径）：7 个文件、14 行。
# （历史 cap 曾为 11 文件/26 行，含陈旧条目；本次按真实值重设。）
set(_ui_forward_caps
    "Commands.h=4"
    "Properties.h=1"
    "Selection.h=1"
    "Services.h=1"
    "View.h=1"
    "Kit/Properties.h=3"
    "Kit/Widgets.h=4")
set(_ui_forward_total_cap 15)
set(_ui_forward_total 0)
set(_relative_forward_total 0)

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

    # 相对转发（../）：冻结存量，0 新增。
    string(REGEX MATCHALL "#include[ \t]*\"\\.\\./[^\"]*\"" _rel_hits "${_content}")
    list(LENGTH _rel_hits _rel_count)
    if(_rel_count GREATER 0)
        set(_rel_cap -1)
        foreach(_cap IN LISTS _relative_forward_caps)
            string(REPLACE "=" ";" _cap_parts "${_cap}")
            list(GET _cap_parts 0 _cap_file)
            list(GET _cap_parts 1 _cap_count)
            if(_cap_file STREQUAL _rel)
                set(_rel_cap ${_cap_count})
            endif()
        endforeach()
        if(_rel_cap LESS 0)
            list(APPEND _violations
                "${_rel}: relative ../ include is forbidden in public headers (${_rel_count}; add only by removing another entry)")
        elseif(_rel_count GREATER _rel_cap)
            list(APPEND _violations
                "${_rel}: relative ../ forwards grew to ${_rel_count} (cap ${_rel_cap}): shrink-only")
        endif()
        math(EXPR _relative_forward_total "${_relative_forward_total} + ${_rel_count}")
    endif()

    # 内部目录字面路径：0 容忍（当前无命中，作为棘轮）。
    if(_content MATCHES "#include[ \t]*\"(UiCad/src|UiCad/ports|UiCad/commands|Main/|UiShell/src)")
        list(APPEND _violations "${_rel}: includes internal directory path (forbidden)")
    endif()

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

    # 扩充禁用词：冻结存量，0 新增。
    string(REGEX MATCHALL "${_internal_type_regex}" _internal_hits "${_content}")
    list(LENGTH _internal_hits _internal_count)
    if(_internal_count GREATER 0)
        set(_internal_cap -1)
        foreach(_cap IN LISTS _internal_type_caps)
            string(REPLACE "=" ";" _cap_parts "${_cap}")
            list(GET _cap_parts 0 _cap_file)
            list(GET _cap_parts 1 _cap_count)
            if(_cap_file STREQUAL _rel)
                set(_internal_cap ${_cap_count})
            endif()
        endforeach()
        if(_internal_cap LESS 0)
            list(APPEND _violations
                "${_rel}: leaks internal implementation type outside baseline (${_internal_count})")
        elseif(_internal_count GREATER _internal_cap)
            list(APPEND _violations
                "${_rel}: internal implementation type refs grew to ${_internal_count} (cap ${_internal_cap}): shrink-only")
        endif()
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

if(_relative_forward_total GREATER _relative_forward_total_cap)
    list(APPEND _violations
        "UiCad public headers have ${_relative_forward_total} relative ../ forwards (cap ${_relative_forward_total_cap}): shrink-only")
endif()

if(_ui_forward_total GREATER _ui_forward_total_cap)
    list(APPEND _violations
        "UiCad public headers forward ${_ui_forward_total} internal UI/ includes (cap ${_ui_forward_total_cap}): shrink-only")
endif()

if(_violations)
    string(REPLACE ";" "\n  - " _violation_text "${_violations}")
    message(FATAL_ERROR "Public header purity violation:\n  - ${_violation_text}")
endif()

list(LENGTH _headers _count)
message(STATUS "Checked ${_count} public headers for forbidden types (${_relative_forward_total} frozen ../ forwards, ${_ui_forward_total} frozen UI/ forwards)")
