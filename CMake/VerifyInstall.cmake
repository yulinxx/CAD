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
    file(GLOB _apps "${_prefix}/*.app")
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
# 目标文件名已在配置阶段转换成相对安装前缀的路径。
foreach(_file IN LISTS APR_VERIFY_PROJECT_FILES)
    if(NOT EXISTS "${_prefix}/${_file}")
        list(APPEND _missing_libs "${_file}")
    endif()
endforeach()
if(_missing_libs)
    list(JOIN _missing_libs "\n  " _missing_text)
    message(FATAL_ERROR "[Release] Missing project libraries:\n  ${_missing_text}")
endif()

message(STATUS "[Release] Install verification passed: ${_prefix}")
