# 运行期 DLL 复制（构建期脚本）。
#
# 为什么需要脚本：Ninja 在 Windows 上用 cmd.exe 执行 POST_BUILD 命令，
# `$<TARGET_RUNTIME_DLLS:...>` 展开后的分号分隔列表会变成一个参数
# （"a.dll;b.dll;c.dll"），`cmake -E copy_if_different` 无法识别。
# 这里由生成器表达式 `$<JOIN:...,|>` 先把列表拼成单参数，再在脚本内拆开逐项复制。
#
# 输入：
#   UI_DEPLOY_DIR    目标目录（必填）
#   UI_RUNTIME_DLLS  以 '@' 分隔的 DLL 路径列表（可空）

if(NOT DEFINED UI_DEPLOY_DIR OR UI_DEPLOY_DIR STREQUAL "")
    message(FATAL_ERROR "UiDeployRuntimeDlls: UI_DEPLOY_DIR is required")
endif()
if(NOT DEFINED UI_RUNTIME_DLLS OR UI_RUNTIME_DLLS STREQUAL "")
    return()
endif()

# 用 '@' 而不是 '|'：Windows/Ninja 的 POST_BUILD 由 cmd.exe 解析，
# '|' 会被当成管道，即便在 CMake 里加引号也会在生成阶段被去掉。
string(REPLACE "@" ";" _ui_runtime_dlls "${UI_RUNTIME_DLLS}")

foreach(_ui_dll IN LISTS _ui_runtime_dlls)
    if(_ui_dll STREQUAL "")
        continue()
    endif()
    if(NOT EXISTS "${_ui_dll}")
        # 生成表达式偶尔会带出空项或平台不存在的可选依赖；跳过不致命。
        continue()
    endif()
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${_ui_dll}" "${UI_DEPLOY_DIR}"
        RESULT_VARIABLE _ui_copy_rc
        ERROR_VARIABLE _ui_copy_err)
    if(NOT _ui_copy_rc EQUAL 0)
        message(FATAL_ERROR
            "UiDeployRuntimeDlls: failed to copy '${_ui_dll}' to '${UI_DEPLOY_DIR}': ${_ui_copy_err}")
    endif()
endforeach()
