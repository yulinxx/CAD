# ============================================================================
# VerifyInstall.cmake - 安装树完整性检查（install(CODE) 脚本）
# ============================================================================
# 缺少关键运行期文件时立即终止安装，避免 CPack 打出表面成功但无法启动的包。

if(NOT DEFINED APR_VERIFY_PREFIX OR APR_VERIFY_PREFIX STREQUAL "")
    message(FATAL_ERROR "[Release] Install prefix is empty")
endif()
get_filename_component(_prefix "${APR_VERIFY_PREFIX}" ABSOLUTE)

if(APR_VERIFY_PLATFORM STREQUAL "Windows")
    set(_app "${_prefix}/${APR_VERIFY_APP_DIR}/${APR_VERIFY_APP_NAME}")
    set(_qt_core "${_prefix}/${APR_VERIFY_LIB_DIR}/Qt6Core.dll")
    set(_platform_plugin "${_prefix}/${APR_VERIFY_PLUGIN_DIR}/platforms/qwindows.dll")
    set(_project_suffix ".dll")
elseif(APR_VERIFY_PLATFORM STREQUAL "Darwin")
    # CPack 可能把 Bundle 放在根目录或 Applications/ 下，两种前缀都接受。
    file(GLOB _apps "${_prefix}/*.app" "${_prefix}/Applications/*.app")
    list(LENGTH _apps _app_count)
    if(NOT _app_count EQUAL 1)
        message(FATAL_ERROR "[Release] Expected one application bundle, found ${_app_count}")
    endif()
    list(GET _apps 0 _app_bundle)
    set(_app "${_app_bundle}/Contents/MacOS/${APR_VERIFY_APP_NAME}")
    set(_qt_core "${_app_bundle}/Contents/Frameworks/QtCore.framework")
    set(_platform_plugin "${_app_bundle}/Contents/PlugIns/platforms/libqcocoa.dylib")
    set(_project_suffix ".dylib")
else()
    set(_app "${_prefix}/${APR_VERIFY_APP_DIR}/${APR_VERIFY_APP_NAME}")
    set(_qt_core "${_prefix}/${APR_VERIFY_LIB_DIR}/libQt6Core.so.6")
    set(_platform_plugin "${_prefix}/${APR_VERIFY_PLUGIN_DIR}/platforms/libqxcb.so")
    set(_project_suffix ".so")
endif()

foreach(_required "${_app}" "${_qt_core}" "${_platform_plugin}")
    if(NOT EXISTS "${_required}")
        message(FATAL_ERROR "[Release] Missing required runtime file: ${_required}")
    endif()
endforeach()

set(_missing_libs "")
set(_project_library_paths "")
# install(CODE) 会对生成器表达式产生的分号保留反斜杠，先还原成普通列表。
string(REPLACE "\\;" ";" APR_VERIFY_PROJECT_FILES "${APR_VERIFY_PROJECT_FILES}")
# 目标文件名已在配置阶段转换成相对安装前缀的路径。
foreach(_file IN LISTS APR_VERIFY_PROJECT_FILES)
    if(NOT EXISTS "${_prefix}/${_file}")
        list(APPEND _missing_libs "${_file}")
    else()
        list(APPEND _project_library_paths "${_prefix}/${_file}")
    endif()
endforeach()
if(_missing_libs)
    list(JOIN _missing_libs "\n  " _missing_text)
    message(FATAL_ERROR "[Release] Missing project libraries:\n  ${_missing_text}")
endif()

if(NOT APR_VERIFY_PLATFORM STREQUAL "Darwin")
    if(POLICY CMP0207)
        cmake_policy(SET CMP0207 NEW)
    endif()
    set(_runtime_search_dirs "${_prefix}/${APR_VERIFY_LIB_DIR}")
    set(_runtime_library_args "")
    if(_project_library_paths)
        set(_runtime_library_args LIBRARIES ${_project_library_paths})
    endif()
    file(GET_RUNTIME_DEPENDENCIES
        EXECUTABLES "${_app}"
        ${_runtime_library_args}
        RESOLVED_DEPENDENCIES_VAR _resolved_deps
        UNRESOLVED_DEPENDENCIES_VAR _unresolved_deps
        CONFLICTING_DEPENDENCIES_PREFIX _conflicting_deps
        DIRECTORIES "${_runtime_search_dirs}"
    )
    if(WIN32 AND _unresolved_deps)
        set(_real_missing "")
        foreach(_dep IN LISTS _unresolved_deps)
            get_filename_component(_dep_name "${_dep}" NAME)
            string(TOLOWER "${_dep_name}" _dep_lower)
            # Windows API-set 与系统按需加载的证明/信任组件不属于应用分发范围。
            if(_dep_lower MATCHES "^(api-ms-|ext-ms-)" OR
               _dep_lower MATCHES "^azureattest.*\\.dll$" OR
               _dep_lower MATCHES "^(hvsifiletrust|pdmutilities|wpaxholder)\\.dll$")
                continue()
            endif()
            list(APPEND _real_missing "${_dep}")
        endforeach()
        set(_unresolved_deps ${_real_missing})
    endif()
    if(_unresolved_deps)
        list(JOIN _unresolved_deps "\n  " _unresolved_text)
        message(FATAL_ERROR "[Release] Unresolved runtime dependencies:\n  ${_unresolved_text}")
    endif()
endif()

message(STATUS "[Release] Install verification passed: ${_prefix}")
