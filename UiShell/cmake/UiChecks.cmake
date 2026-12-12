# 源码级检查：分层依赖、导出面与 UI 门禁（M7–M10）。由 tests/CMakeLists.txt 调用注册为 ctest。
# 脚本本体在 cmake/CheckLayers.cmake、cmake/CheckExports.cmake 与仓库根部 Tools/*.py。

set(UI_LAYER_CHECK_TARGET  "UiLayerCheck")
set(UI_EXPORT_CHECK_TARGET "UiExportCheck")

# M7–M10 门禁：边界扫描与 ui.json profile 校验。纯 Python，配置期即可确定命令。
set(UI_BOUNDARY_CHECK_TARGET         "UiBoundaryCheck")
set(UI_PROFILE_CHECK_TARGET          "UiProfileCheck")
set(UI_PROFILE_DEPLOYED_CHECK_TARGET "UiProfileDeployedCheck")

set(_UI_check_script_dir "${CMAKE_CURRENT_LIST_DIR}")
set(_UI_tools_dir "${CMAKE_SOURCE_DIR}/Tools")

function(UiAddCheckTests)
    add_test(NAME ${UI_LAYER_CHECK_TARGET}
        COMMAND ${CMAKE_COMMAND}
            -DUI_SOURCE_DIR=${UI_SHELL_SOURCE_DIR}
            -P "${_UI_check_script_dir}/CheckLayers.cmake")

    _UiAddPythonChecks()

    if(WIN32 AND UI_BUILD_SHARED)
        # dumpbin 与 link.exe 同目录；优先用 dumpbin，缺失时退回 link /dump。
        get_filename_component(_linker_dir "${CMAKE_LINKER}" DIRECTORY)
        if(EXISTS "${_linker_dir}/dumpbin.exe")
            set(_dumpbin "${_linker_dir}/dumpbin.exe")
        else()
            set(_dumpbin "${CMAKE_LINKER}")
        endif()

        add_test(NAME ${UI_EXPORT_CHECK_TARGET}
            COMMAND ${CMAKE_COMMAND}
                -DUI_DLL=$<TARGET_FILE:${UI_SHELL_TARGET}>
                -DUI_DUMPBIN=${_dumpbin}
                -P "${_UI_check_script_dir}/CheckExports.cmake")
        set_tests_properties(${UI_EXPORT_CHECK_TARGET} PROPERTIES LABELS "unit")

        # 客户 DLL：必须导出 ABI 校验、模块入口和指纹；禁止导出具体工厂类。
        add_test(NAME UiCustomerExportCheck
            COMMAND ${CMAKE_COMMAND}
                -DUI_DLL=$<TARGET_FILE:${UI_CUSTOMER_TARGET}>
                -DUI_DUMPBIN=${_dumpbin}
                -DUI_EXPECT_CUSTOMER=ON
                -P "${_UI_check_script_dir}/CheckExports.cmake")
        set_tests_properties(UiCustomerExportCheck PROPERTIES LABELS "unit")
    endif()
endfunction()

# ------------------------------------------------------------
# M7–M10 门禁 A/B：边界扫描 + profile 校验。
# 两个脚本都是仓库级工具，输入只依赖源码树；部署副本一致性检查依赖已构建的
# <exe>/profile/ui.json，因此只在当前客户确有 ui.json 时注册。
# ------------------------------------------------------------
function(_UiAddPythonChecks)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(NOT Python3_Interpreter_FOUND)
        message(WARNING "Python3 interpreter not found: UiBoundaryCheck / UiProfileCheck skipped")
        return()
    endif()
    set(_py "${Python3_EXECUTABLE}")

    if(EXISTS "${_UI_tools_dir}/check_ui_boundaries.py")
        add_test(NAME ${UI_BOUNDARY_CHECK_TARGET}
            COMMAND "${_py}" "${_UI_tools_dir}/check_ui_boundaries.py"
                --root "${CMAKE_SOURCE_DIR}" --strict)
        set_tests_properties(${UI_BOUNDARY_CHECK_TARGET} PROPERTIES
            LABELS "gate" WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
    endif()

    if(EXISTS "${_UI_tools_dir}/check_ui_profile.py")
        add_test(NAME ${UI_PROFILE_CHECK_TARGET}
            COMMAND "${_py}" "${_UI_tools_dir}/check_ui_profile.py"
                --root "${CMAKE_SOURCE_DIR}" --strict)
        set_tests_properties(${UI_PROFILE_CHECK_TARGET} PROPERTIES
            LABELS "gate" WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")

        set(_profile_src "${UI_SHELL_SOURCE_DIR}/customers/${UI_CUSTOMER}/ui.json")
        if(EXISTS "${_profile_src}" AND TARGET ${APP_TARGET})
            add_test(NAME ${UI_PROFILE_DEPLOYED_CHECK_TARGET}
                COMMAND "${_py}" "${_UI_tools_dir}/check_ui_profile.py"
                    --root "${CMAKE_SOURCE_DIR}" --strict
                    --profile "${_profile_src}"
                    --deployed "$<TARGET_FILE_DIR:${APP_TARGET}>/profile/ui.json")
            set_tests_properties(${UI_PROFILE_DEPLOYED_CHECK_TARGET} PROPERTIES
                LABELS "gate" WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
        endif()
    endif()
endfunction()
