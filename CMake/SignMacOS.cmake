# CPack 预构建签名钩子：此时文件已安装到 CPack 自己的临时目录。
# 通过环境变量传入签名脚本和身份，避免把开发机路径写入 CPack 配置。
if(NOT DEFINED CPACK_TEMPORARY_DIRECTORY OR CPACK_TEMPORARY_DIRECTORY STREQUAL "")
    message(FATAL_ERROR "[Sign] CPACK_TEMPORARY_DIRECTORY is not set")
endif()

set(_sign_script "$ENV{APR_MACOS_SIGN_SCRIPT}")
set(_sign_identity "$ENV{APR_MACOS_SIGN_IDENTITY}")
if(_sign_script STREQUAL "" OR _sign_identity STREQUAL "")
    message(FATAL_ERROR "[Sign] APR_MACOS_SIGN_SCRIPT/APR_MACOS_SIGN_IDENTITY is missing")
endif()

file(GLOB _app_bundles "${CPACK_TEMPORARY_DIRECTORY}/*.app")
list(LENGTH _app_bundles _app_count)
if(NOT _app_count EQUAL 1)
    message(FATAL_ERROR "[Sign] Expected one .app in CPack staging, found ${_app_count}")
endif()

execute_process(
    COMMAND bash "${_sign_script}"
        --app "${_app_bundles}"
        --identity "${_sign_identity}"
        --skip-notarize
    RESULT_VARIABLE _sign_result
    OUTPUT_VARIABLE _sign_output
    ERROR_VARIABLE _sign_error
)
if(NOT _sign_result EQUAL 0)
    message(FATAL_ERROR "[Sign] codesign failed (${_sign_result}):\n${_sign_output}\n${_sign_error}")
endif()
message(STATUS "[Sign] Signed CPack application bundle: ${_app_bundles}")
