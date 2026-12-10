# 从主 bin 目录补全 shell 缺失的 vcpkg 二级依赖 DLL。
#
# 背景：$<TARGET_RUNTIME_DLLS:...> 只看 CMake target_link_libraries 图，
# 能拿到 IMPORTED target（breakpad、opencv、boost）的 DLL，但拿不到这些 DLL
# 自己的传递依赖——比如 breakpad → libcurl → libcrypto-3-x64，opencv → libtiff/Lerc。
#
# 思路：主 bin/<Config>/ 目录是"真相"（April.exe 能跑说明 DLL 齐全），
# 直接把那里所有 DLL 复制到 shell/<Config>/，排除测试/工具 DLL（gtest/gmoc 等）。
# 比 dumpbin 递归导入表更简单也更可靠。
#
# 输入：
#   DEPLOY_DIR  部署目标目录（shell/<Config>/）
#   SRC_DIR     参考目录（主 bin/<Config>/）
#   EXCLUDE     排除的 DLL 名（可选，分号分隔）

if(NOT DEFINED DEPLOY_DIR OR DEPLOY_DIR STREQUAL "")
    message(FATAL_ERROR "UiDeployVcpkgDeps: DEPLOY_DIR is required")
endif()
if(NOT DEFINED SRC_DIR OR SRC_DIR STREQUAL "")
    return()
endif()
if(NOT EXISTS "${SRC_DIR}")
    return()
endif()

set(_ui_excludes "gtest.dll;gtest_main.dll;gmock.dll;gmock_main.dll;gtestd.dll;gtest_maind.dll")
if(DEFINED EXCLUDE AND NOT EXCLUDE STREQUAL "")
    list(APPEND _ui_excludes ${EXCLUDE})
endif()

file(GLOB _ui_src_dlls "${SRC_DIR}/*.dll")
if(NOT _ui_src_dlls)
    return()
endif()

set(_ui_copied 0)
set(_ui_skipped 0)
foreach(_ui_dll ${_ui_src_dlls})
    get_filename_component(_ui_name "${_ui_dll}" NAME)
    list(FIND _ui_excludes "${_ui_name}" _ui_excluded)
    if(_ui_excluded GREATER -1)
        math(EXPR _ui_skipped "${_ui_skipped} + 1")
        continue()
    endif()
    set(_ui_dst "${DEPLOY_DIR}/${_ui_name}")
    if(EXISTS "${_ui_dst}")
        math(EXPR _ui_skipped "${_ui_skipped} + 1")
        continue()
    endif()
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${_ui_dll}" "${DEPLOY_DIR}"
        RESULT_VARIABLE _ui_rc
        ERROR_VARIABLE _ui_err)
    if(_ui_rc EQUAL 0)
        math(EXPR _ui_copied "${_ui_copied} + 1")
    else()
        message(WARNING "UiDeployVcpkgDeps: failed to copy ${_ui_name}: ${_ui_err}")
    endif()
endforeach()

if(_ui_copied GREATER 0)
    message(STATUS "[UiDeployVcpkgDeps] copied ${_ui_copied} missing DLL(s) from ${SRC_DIR}")
else()
    message(STATUS "[UiDeployVcpkgDeps] all DLLs already present (skipped ${_ui_skipped})")
endif()
