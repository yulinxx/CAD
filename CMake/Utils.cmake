# --------------------------------------------------------------------
# 公司 / 产品信息（从 Config.cmake 读取，未定义时使用默认值）
# --------------------------------------------------------------------
if(NOT DEFINED APR_COMPANY_NAME)
    set(APR_COMPANY_NAME "April Technology")
endif()

if(NOT DEFINED APR_PRODUCT_NAME)
    set(APR_PRODUCT_NAME "April CAD")
endif()

if(NOT DEFINED APR_LEGAL_COPYRIGHT)
    set(APR_LEGAL_COPYRIGHT "Copyright (C) 2026 April Technology. All rights reserved.")
endif()

set(APR_UTILS_DIR "${CMAKE_CURRENT_LIST_DIR}" CACHE INTERNAL "Directory containing April utility modules")

function(apr_add_version_info target target_name description)
    if(MSVC)
        set(_FILE_DESCRIPTION "${description}")
        set(_INTERNAL_NAME "${target_name}")
        set(_ORIGINAL_FILENAME "${target_name}.dll")
        get_target_property(_target_type ${target} TYPE)
        if(_target_type STREQUAL "EXECUTABLE")
            set(_ORIGINAL_FILENAME "${target_name}.exe")
        endif()
        set(_version_rc_in "${APR_UTILS_DIR}/version.rc.in")
        set(_version_rc_out "${CMAKE_CURRENT_BINARY_DIR}/${target_name}_version.rc")
        if(NOT EXISTS "${_version_rc_in}")
            message(FATAL_ERROR "[apr_add_version_info] version.rc.in NOT FOUND: ${_version_rc_in}")
        endif()
        file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
        # CMake 4.3 configure_file 对带 BOM 的文件可能存在问题，
        # 改用 file(READ) + string(CONFIGURE) + file(WRITE) 替代
        file(READ "${_version_rc_in}" _version_rc_content)
        string(CONFIGURE "${_version_rc_content}" _version_rc_configured @ONLY)
        file(WRITE "${_version_rc_out}" "${_version_rc_configured}")
        target_sources(${target} PRIVATE
            "${CMAKE_CURRENT_BINARY_DIR}/${target_name}_version.rc"
        )
    endif()
endfunction()

function(apr_deploy_qt_dlls target)
    if(WIN32 AND QT_VERSION_MAJOR)
        find_package(Qt${QT_VERSION_MAJOR} QUIET COMPONENTS Core)
        if(Qt${QT_VERSION_MAJOR}_FOUND)
            get_target_property(_qt_core_location Qt${QT_VERSION_MAJOR}::Core LOCATION)
            get_filename_component(_qt_bin_dir "${_qt_core_location}" DIRECTORY)
            get_filename_component(_qt_bin_dir "${_qt_bin_dir}" DIRECTORY)
            set(_qt_bin_dir "${_qt_bin_dir}/bin")

            get_target_property(_target_type ${target} TYPE)
            if(_target_type STREQUAL "EXECUTABLE")
                set(_output_dir "$<TARGET_FILE_DIR:${target}>")
            else()
                set(_output_dir "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
            endif()

            set(_windeployqt "${_qt_bin_dir}/windeployqt.exe")
            if(NOT EXISTS "${_windeployqt}")
                message(WARNING "windeployqt not found at ${_windeployqt}")
                set(_windeployqt "")
            endif()

            # 无头测试需要 offscreen 平台插件：windeployqt 默认只部署 qwindows，
            # 而部分测试（如 CursorThemeTests）会设 QT_QPA_PLATFORM=offscreen；
            # 缺插件时 Qt 直接 abort（退出码 3），表现为测试静默失败。
            set(_qt_platforms_dir "${_qt_bin_dir}/../plugins/platforms")

            # 所有目标共用同一输出目录：并行构建时多个 POST_BUILD 同时覆盖同一批 Qt DLL
            # 会触发共享冲突（MSB3073 / 退出码 32）。改由 AprDeployQt.cmake 在
            # 跨进程文件锁内串行执行 windeployqt 与 offscreen 插件复制。
            add_custom_command(TARGET ${target} POST_BUILD
                COMMAND ${CMAKE_COMMAND}
                    "-DWINDEPLOYQT=${_windeployqt}"
                    "-DTARGET_FILE=$<TARGET_FILE:${target}>"
                    "-DOUTPUT_DIR=${_output_dir}"
                    "-DOFFSCREEN_PLUGIN=$<IF:$<CONFIG:Debug>,${_qt_platforms_dir}/qoffscreend.dll,${_qt_platforms_dir}/qoffscreen.dll>"
                    "-DLOCK_FILE=${CMAKE_BINARY_DIR}/apr_qt_deploy.lock"
                    -P "${APR_UTILS_DIR}/AprDeployQt.cmake"
                COMMENT "Deploying Qt runtime for ${target}"
                VERBATIM
            )
        endif()
    endif()
endfunction()

function(apr_add_debug_symbols target)
    if(MSVC)
        # MSVC: 仅设置调试符号选项，不尝试在configure时复制PDB文件
        # PDB文件在build时间生成，configure时引用会失败
        target_compile_options(${target} PRIVATE
            $<$<CONFIG:Release>:/Zi>
            $<$<CONFIG:RelWithDebInfo>:/Zi>
        )
        target_link_options(${target} PRIVATE
            $<$<CONFIG:Release>:/DEBUG>
            $<$<CONFIG:Release>:/OPT:REF>
            $<$<CONFIG:Release>:/OPT:ICF>
            $<$<CONFIG:RelWithDebInfo>:/DEBUG>
        )
        message(STATUS "MSVC debug symbols enabled for ${target} (PDB copy deferred to build time)")
    elseif(APPLE)
        target_compile_options(${target} PRIVATE -g)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND dsymutil "$<TARGET_FILE:${target}>" -o "$<TARGET_FILE_DIR:${target}>/symbols/${target}.dSYM"
            COMMENT "Generating dSYM symbols for ${target}"
        )
    elseif(UNIX)
        target_compile_options(${target} PRIVATE -g)
        set(_debug_output "$<TARGET_FILE_DIR:${target}>/symbols/${target}.debug")
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${target}>/symbols"
            COMMAND objcopy --only-keep-debug "$<TARGET_FILE:${target}>" "${_debug_output}"
            COMMAND strip --strip-debug "$<TARGET_FILE:${target}>"
            COMMAND objcopy --add-gnu-debuglink="${_debug_output}" "$<TARGET_FILE:${target}>"
            COMMENT "Separating debug symbols for ${target}"
        )
    endif()
endfunction()

function(apr_glob_sources OUT_VAR)
    set(options INCLUDE_MM)
    set(oneValueArgs BASE_DIR)
    set(multiValueArgs DIRS EXCLUDE_PATTERNS)
    cmake_parse_arguments(APR_GLOB "${options}" "${oneValueArgs}" "${multiValueArgs}" ${ARGN})

    if(NOT APR_GLOB_BASE_DIR)
        set(APR_GLOB_BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
    endif()

    set(_sources "")
    foreach(dir ${APR_GLOB_DIRS})
        file(GLOB _dir_files CONFIGURE_DEPENDS "${APR_GLOB_BASE_DIR}/${dir}/*.cpp")
        list(APPEND _sources ${_dir_files})
        if(APR_GLOB_INCLUDE_MM)
            file(GLOB _dir_mm_files CONFIGURE_DEPENDS "${APR_GLOB_BASE_DIR}/${dir}/*.mm")
            list(APPEND _sources ${_dir_mm_files})
        endif()
    endforeach()

    if(APR_GLOB_EXCLUDE_PATTERNS)
        foreach(pattern ${APR_GLOB_EXCLUDE_PATTERNS})
            list(FILTER _sources EXCLUDE REGEX "${pattern}")
        endforeach()
    endif()

    if(DEFINED APR_SOURCE_EXCLUDE_REGEX)
        list(FILTER _sources EXCLUDE REGEX "${APR_SOURCE_EXCLUDE_REGEX}")
    endif()

    set(${OUT_VAR} "${_sources}" PARENT_SCOPE)
endfunction()

function(apr_glob_headers OUT_VAR)
    set(options)
    set(oneValueArgs BASE_DIR)
    set(multiValueArgs DIRS EXCLUDE_PATTERNS)
    cmake_parse_arguments(APR_GLOB "${options}" "${oneValueArgs}" "${multiValueArgs}" ${ARGN})

    if(NOT APR_GLOB_BASE_DIR)
        set(APR_GLOB_BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
    endif()

    set(_headers "")
    foreach(dir ${APR_GLOB_DIRS})
        file(GLOB _dir_files CONFIGURE_DEPENDS "${APR_GLOB_BASE_DIR}/${dir}/*.h")
        list(APPEND _headers ${_dir_files})
    endforeach()

    if(APR_GLOB_EXCLUDE_PATTERNS)
        foreach(pattern ${APR_GLOB_EXCLUDE_PATTERNS})
            list(FILTER _headers EXCLUDE REGEX "${pattern}")
        endforeach()
    endif()

    if(DEFINED APR_HEADER_EXCLUDE_REGEX)
        list(FILTER _headers EXCLUDE REGEX "${APR_HEADER_EXCLUDE_REGEX}")
    endif()

    set(${OUT_VAR} "${_headers}" PARENT_SCOPE)
endfunction()

function(apr_find_qt)
    if(Qt_INSTALL_DIR)
        list(INSERT CMAKE_PREFIX_PATH 0 "${Qt_INSTALL_DIR}")
    endif()
    find_package(Qt6 REQUIRED COMPONENTS ${ARGN})
    foreach(comp ${ARGN})
        list(APPEND QT_LIBRARIES Qt6::${comp})
    endforeach()
    set(QT_LIBRARIES "${QT_LIBRARIES}" PARENT_SCOPE)
endfunction()

function(apr_add_shared_library target)
    set(options AUTOMOC AUTOUIC AUTORCC UNITY_BUILD NO_UNITY_BUILD)
    set(oneValueArgs FOLDER DESCRIPTION EXPORT_MACRO VERSION_MAJOR VERSION_MINOR VERSION_PATCH)
# 可见性分离：新关键字显式控制链接依赖的 PUBLIC / PRIVATE / INTERFACE 传递。
    # 同时向后兼容旧关键字：LINK_LIBRARIES（列表内可内嵌 PUBLIC/PRIVATE 作用域）
    # 与 QT_COMPONENTS（历史默认按 PUBLIC 传递），保证存量模块无需改动即可构建。
    set(multiValueArgs SOURCES HEADERS PUBLIC_INCLUDE_DIRS PRIVATE_INCLUDE_DIRS
                       COMPILE_DEFINITIONS COMPILE_OPTIONS LINK_LIBRARIES QT_COMPONENTS
                       PUBLIC_LINK_LIBRARIES PRIVATE_LINK_LIBRARIES INTERFACE_LINK_LIBRARIES
                       PUBLIC_QT_COMPONENTS PRIVATE_QT_COMPONENTS)
    cmake_parse_arguments(APR_SHLIB "${options}" "${oneValueArgs}" "${multiValueArgs}" ${ARGN})

    if(APR_SHLIB_VERSION_MAJOR)
        set(_version "${APR_SHLIB_VERSION_MAJOR}")
        if(DEFINED APR_SHLIB_VERSION_MINOR)
            set(_version "${_version}.${APR_SHLIB_VERSION_MINOR}")
            if(DEFINED APR_SHLIB_VERSION_PATCH)
                set(_version "${_version}.${APR_SHLIB_VERSION_PATCH}")
            endif()
        endif()
        set(PROJECT_VERSION "${_version}")
        # version.rc.in 使用 @PROJECT_VERSION_MAJOR@ 等分量变量，
        # 必须同步设置，否则 FILEVERSION 会生成空的 ,,,0
        set(PROJECT_VERSION_MAJOR "${APR_SHLIB_VERSION_MAJOR}")
        set(PROJECT_VERSION_MINOR "${APR_SHLIB_VERSION_MINOR}")
        set(PROJECT_VERSION_PATCH "${APR_SHLIB_VERSION_PATCH}")
    endif()

    add_library(${target} SHARED
        ${APR_SHLIB_SOURCES}
        ${APR_SHLIB_HEADERS}
    )

    set(_internal_files "")
    set(_external_files "")
    foreach(file ${APR_SHLIB_SOURCES} ${APR_SHLIB_HEADERS})
        # CMake 4.x 下 file(RELATIVE_PATH) 要求 file 为绝对路径；
        # 归一化相对路径（如 Renderx 内联源列表）避免 configure 失败
        if(NOT IS_ABSOLUTE "${file}")
            get_filename_component(file "${CMAKE_CURRENT_SOURCE_DIR}/${file}" ABSOLUTE)
        endif()
        file(RELATIVE_PATH rel_path "${CMAKE_CURRENT_SOURCE_DIR}" "${file}")
        if(rel_path MATCHES "^\\.\\.")
            list(APPEND _external_files "${file}")
        else()
            list(APPEND _internal_files "${file}")
        endif()
    endforeach()

    if(_internal_files)
        source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${_internal_files})
    endif()
    if(_external_files)
        source_group("External" FILES ${_external_files})
    endif()

    if(APR_SHLIB_PUBLIC_INCLUDE_DIRS)
        target_include_directories(${target} PUBLIC ${APR_SHLIB_PUBLIC_INCLUDE_DIRS})
    endif()
    if(APR_SHLIB_PRIVATE_INCLUDE_DIRS)
        target_include_directories(${target} PRIVATE ${APR_SHLIB_PRIVATE_INCLUDE_DIRS})
    endif()

    target_compile_features(${target} PUBLIC cxx_std_17)

    # Qt 6.12 源码中无任何 QT_NO_P0846 引用（全量扫描 0 命中），本定义不改变编译结果，
    # 保留仅为不改变既有目标级编译定义；待构建基座统一评估后再决定去留。
    # 不得再注入 QT_COMPILER_HAS_P0846：Qt 自身已在 qcompilerdetection.h 按
    # __cplusplus >= 202002L && MSVC >= 19.39 判定，重复判定只会引入门槛漂移；
    # 且在 /std:c++17 下强置 1 会让 qvariant.h:1047 报 C2760/C3878。
    target_compile_definitions(${target} PRIVATE QT_NO_P0846)

    if(APR_SHLIB_EXPORT_MACRO)
        # CMake 标准做法：<target>_EXPORTS 用于 DLL 导出/导入
        # 例如 LIB_EXPORT_MACRO="UICORE_API" 产生 UICORE_EXPORTS
        # LIB_EXPORT_MACRO="LOG_EXPORTS" 直接使用 LOG_EXPORTS
        if(APR_SHLIB_EXPORT_MACRO MATCHES "_API$")
            string(REPLACE "_API" "" _exports_target "${APR_SHLIB_EXPORT_MACRO}")
            set(_exports_macro "${_exports_target}_EXPORTS")
        else()
            set(_exports_macro "${APR_SHLIB_EXPORT_MACRO}")
        endif()
        target_compile_definitions(${target} PRIVATE ${_exports_macro})
    endif()
    if(APR_SHLIB_COMPILE_DEFINITIONS)
        target_compile_definitions(${target} PRIVATE ${APR_SHLIB_COMPILE_DEFINITIONS})
    endif()

    if(MSVC)
        target_compile_options(${target} PRIVATE /utf-8 /FS)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    if(APR_SHLIB_COMPILE_OPTIONS)
        target_compile_options(${target} PRIVATE ${APR_SHLIB_COMPILE_OPTIONS})
    endif()

    set(_target_properties
        FOLDER "${APR_SHLIB_FOLDER}"
        DEBUG_POSTFIX "_d"
        VERSION "${PROJECT_VERSION}"
    )
    # 未显式指定版本分量时留空，避免 SOVERSION 展开为空值导致参数奇偶错位
    if(APR_SHLIB_VERSION_MAJOR)
        list(APPEND _target_properties SOVERSION "${APR_SHLIB_VERSION_MAJOR}")
    endif()

    # MSVC 运行库：统一动态链接 CRT（/MD 发布, /MDd 调试）。
    # 注意：不能在 configure 阶段依赖父作用域 CMAKE_MSVC_RUNTIME_LIBRARY，
    # 子目录内的 project() 会重置该变量导致 RuntimeLibrary 为空，
    # 从而出现 LNK2001: unresolved external symbol _DllMainCRTStartup。
    # 这里按目标显式设置 MSVC_RUNTIME_LIBRARY 属性，确保所有模块一致。
    if(MSVC)
        list(APPEND _target_properties MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
    endif()

    if(APR_SHLIB_AUTOMOC)
        list(APPEND _target_properties AUTOMOC ON)
    endif()
    if(APR_SHLIB_AUTOUIC)
        list(APPEND _target_properties AUTOUIC ON)
    endif()
    if(APR_SHLIB_AUTORCC)
        list(APPEND _target_properties AUTORCC ON)
    endif()
    # UnityBuild：默认遵循全局 option APR_UNITY_BUILD（开启时每个 target 设
    # UNITY_BUILD ON）；显式 UNITY_BUILD 强制开启，NO_UNITY_BUILD 供个别模块
    # （如存在命名空间泄漏/符号冲突）单独关闭。
    if(APR_SHLIB_NO_UNITY_BUILD)
        list(APPEND _target_properties UNITY_BUILD OFF)
    elseif(APR_SHLIB_UNITY_BUILD OR APR_UNITY_BUILD)
        list(APPEND _target_properties UNITY_BUILD ON)
    endif()

    set_target_properties(${target} PROPERTIES ${_target_properties})

# 旧关键字 QT_COMPONENTS 向后兼容：历史默认按 PUBLIC 传递。
    # 新关键字 PUBLIC_QT_COMPONENTS / PRIVATE_QT_COMPONENTS 显式控制可见性，
    # 两者针对不同场景（公共头暴露 vs 实现内部）可并存。
    if(APR_SHLIB_QT_COMPONENTS AND NOT APR_SHLIB_PUBLIC_QT_COMPONENTS)
        set(APR_SHLIB_PUBLIC_QT_COMPONENTS "${APR_SHLIB_QT_COMPONENTS}")
    endif()

    if(APR_SHLIB_PUBLIC_QT_COMPONENTS)
        apr_find_qt(${APR_SHLIB_PUBLIC_QT_COMPONENTS})
        # 公共头里出现 Qt 类型（如 QObject/QWidget/QString）时必须 PUBLIC 传递
        target_link_libraries(${target} PUBLIC ${QT_LIBRARIES})
    endif()
    if(APR_SHLIB_PRIVATE_QT_COMPONENTS)
        apr_find_qt(${APR_SHLIB_PRIVATE_QT_COMPONENTS})
        # 实现内部用的 Qt 组件一律 PRIVATE，不污染下游
        target_link_libraries(${target} PRIVATE ${QT_LIBRARIES})
    endif()

    # 旧关键字 LINK_LIBRARIES 向后兼容：列表内可内嵌 PUBLIC/PRIVATE 作用域关键字
    # （如 LINK_LIBRARIES PUBLIC A PRIVATE B），由 target_link_libraries 原生解析。
    if(APR_SHLIB_LINK_LIBRARIES)
        target_link_libraries(${target} PUBLIC ${APR_SHLIB_LINK_LIBRARIES})
    endif()
    if(APR_SHLIB_PUBLIC_LINK_LIBRARIES)
        target_link_libraries(${target} PUBLIC ${APR_SHLIB_PUBLIC_LINK_LIBRARIES})
    endif()
    if(APR_SHLIB_PRIVATE_LINK_LIBRARIES)
        target_link_libraries(${target} PRIVATE ${APR_SHLIB_PRIVATE_LINK_LIBRARIES})
    endif()
    if(APR_SHLIB_INTERFACE_LINK_LIBRARIES)
        target_link_libraries(${target} INTERFACE ${APR_SHLIB_INTERFACE_LINK_LIBRARIES})
    endif()

    apr_add_version_info(${target} "${target}" "${APR_SHLIB_DESCRIPTION}")

    apr_add_debug_symbols(${target})

    message(STATUS "[${target}]")
    message(STATUS "  Version: ${PROJECT_VERSION}")
    message(STATUS "  Platform: ${CMAKE_SYSTEM_NAME}(${CMAKE_SYSTEM_PROCESSOR})")
    message(STATUS "  Build Type: ${CMAKE_BUILD_TYPE}")
    message(STATUS "----------------------------------------")
endfunction()

function(apr_export_imported_target target)
    set(options)
    set(oneValueArgs LIB_NAME)
    set(multiValueArgs PUBLIC_INCLUDE_DIRS INTERFACE_LINK_LIBRARIES)
    cmake_parse_arguments(APR_EIT "${options}" "${oneValueArgs}" "${multiValueArgs}" ${ARGN})

    if(NOT APR_EIT_LIB_NAME)
        message(FATAL_ERROR "[apr_export_imported_target] LIB_NAME required")
    endif()

    set(_config_dir "${CMAKE_BINARY_DIR}/cmake")
    file(MAKE_DIRECTORY "${_config_dir}")

    set(_lib_name "${APR_EIT_LIB_NAME}")
    set(_target_name "${_lib_name}::${_lib_name}")

    set(_includes "")
    if(APR_EIT_PUBLIC_INCLUDE_DIRS)
        foreach(inc IN LISTS APR_EIT_PUBLIC_INCLUDE_DIRS)
            # 仅相对化项目树内的 include：生成的 Config.cmake 用
            # ${CMAKE_CURRENT_LIST_DIR}/<rel> 还原，避免把本机绝对路径
            # 烤进仓库里的生成物。项目外依赖（vcpkg/Qt 等）保持原样。
            if(IS_ABSOLUTE "${inc}")
                file(RELATIVE_PATH _rel "${CMAKE_SOURCE_DIR}" "${inc}")
                if(NOT _rel MATCHES "^\\.\\.")
                    file(RELATIVE_PATH _rel_config "${_config_dir}" "${inc}")
                    string(REPLACE "\\" "/" _rel_config "${_rel_config}")
                    list(APPEND _includes "\${CMAKE_CURRENT_LIST_DIR}/${_rel_config}")
                else()
                    list(APPEND _includes "${inc}")
                endif()
            else()
                list(APPEND _includes "${inc}")
            endif()
        endforeach()
    endif()

    set(_deps "")
    if(APR_EIT_INTERFACE_LINK_LIBRARIES)
        foreach(dep IN LISTS APR_EIT_INTERFACE_LINK_LIBRARIES)
            list(APPEND _deps "${dep}")
        endforeach()
    endif()

    # 使用生成器表达式，构建时才解析路径
    if(WIN32)
        set(_implib_genex "\$<TARGET_FILE:${_lib_name}>")
        set(_location_genex "\$<TARGET_FILE:${_lib_name}>")
    elseif(APPLE)
        set(_implib_genex "\$<TARGET_FILE:${_lib_name}>")
        set(_location_genex "\$<TARGET_FILE:${_lib_name}>")
    else()
        set(_implib_genex "\$<TARGET_FILE:${_lib_name}>")
        set(_location_genex "\$<TARGET_FILE:${_lib_name}>")
    endif()

    set(_config_content "# Generated by apr_export_imported_target for ${_lib_name}
# DO NOT EDIT

if(NOT TARGET ${_target_name})
    add_library(${_target_name} SHARED IMPORTED)
    set_target_properties(${_target_name} PROPERTIES
        INTERFACE_INCLUDE_DIRECTORIES \"${_includes}\"
        IMPORTED_IMPLIB \"${_implib_genex}\"
        IMPORTED_LOCATION \"${_location_genex}\"
        INTERFACE_LINK_LIBRARIES \"${_deps}\"
    )
endif()

# Also provide an alias without namespace for backward compatibility
# (e.g., Engine3D -> Engine3D::Engine3D) so both parent build and
# standalone find_package() can use the same target name.
if(NOT TARGET ${_lib_name} AND TARGET ${_target_name})
    add_library(${_lib_name} ALIAS ${_target_name})
endif()
")
    file(WRITE "${_config_dir}/${_lib_name}Config.cmake" "${_config_content}")

    message(STATUS "[Export] ${_lib_name}Config.cmake -> ${_config_dir}")
endfunction()

# 客户 UI 插件：每个客户一个共享库，输出到 <bin>/plugins/clients/<clientId>，
# 并把客户仓库里的 configs/ 与 branding/ 复制到运行目录，便于本地直接调试。
function(apr_add_client_plugin target)
    cmake_parse_arguments(ARG "" "CLIENT_ID" "SOURCES;INCLUDE_DIRS;LINK_LIBRARIES" ${ARGN})

    if(NOT ARG_CLIENT_ID)
        message(FATAL_ERROR "apr_add_client_plugin(${target}) requires CLIENT_ID")
    endif()
    if(NOT ARG_SOURCES)
        message(FATAL_ERROR "apr_add_client_plugin(${target}) requires SOURCES")
    endif()

    add_library(${target} SHARED ${ARG_SOURCES})
    set_target_properties(${target} PROPERTIES
        AUTOMOC ON
        AUTOUIC ON
        AUTORCC ON
        CXX_VISIBILITY_PRESET default
    )

    target_include_directories(${target} PRIVATE
        "${APR_ROOT}/Main/Src"
        "${APR_ROOT}/UI/Common/Include"
        ${ARG_INCLUDE_DIRS}
    )
    target_link_libraries(${target} PRIVATE
        UICommon
        Qt6::Core
        Qt6::Gui
        Qt6::Widgets
        ${ARG_LINK_LIBRARIES}
    )
    target_compile_definitions(${target} PRIVATE
        APR_CLIENT_ID="${ARG_CLIENT_ID}"
        APR_CLIENT_PLUGIN_ABI=1
    )

    set(_plugin_bin "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/plugins/clients/${ARG_CLIENT_ID}")
    set(_plugin_lib "${CMAKE_ARCHIVE_OUTPUT_DIRECTORY}/plugins/clients/${ARG_CLIENT_ID}")
    set_target_properties(${target} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${_plugin_bin}"
        LIBRARY_OUTPUT_DIRECTORY "${_plugin_bin}"
        ARCHIVE_OUTPUT_DIRECTORY "${_plugin_lib}"
    )
    foreach(_cfg DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
        if(DEFINED CMAKE_RUNTIME_OUTPUT_DIRECTORY_${_cfg})
            set(_bin "${CMAKE_RUNTIME_OUTPUT_DIRECTORY_${_cfg}}")
        else()
            set(_bin "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
        endif()
        if(DEFINED CMAKE_ARCHIVE_OUTPUT_DIRECTORY_${_cfg})
            set(_lib "${CMAKE_ARCHIVE_OUTPUT_DIRECTORY_${_cfg}}")
        else()
            set(_lib "${CMAKE_ARCHIVE_OUTPUT_DIRECTORY}")
        endif()
        set_target_properties(${target} PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY_${_cfg} "${_bin}/plugins/clients/${ARG_CLIENT_ID}"
            LIBRARY_OUTPUT_DIRECTORY_${_cfg} "${_bin}/plugins/clients/${ARG_CLIENT_ID}"
            ARCHIVE_OUTPUT_DIRECTORY_${_cfg} "${_lib}/plugins/clients/${ARG_CLIENT_ID}"
        )
    endforeach()

    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/configs")
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CMAKE_CURRENT_SOURCE_DIR}/configs"
                "$<TARGET_FILE_DIR:${target}>/../../../configs"
            COMMENT "Copy ${ARG_CLIENT_ID} configs to runtime")
    endif()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/branding")
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CMAKE_CURRENT_SOURCE_DIR}/branding"
                "$<TARGET_FILE_DIR:${target}>/../../../branding/${ARG_CLIENT_ID}"
            COMMENT "Copy ${ARG_CLIENT_ID} branding to runtime")
    endif()

    file(GENERATE OUTPUT "$<TARGET_FILE_DIR:${target}>/abi.txt"
        CONTENT "abi=1\nqt=${Qt6_VERSION}\ncompiler=${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}\narch=${CMAKE_SYSTEM_PROCESSOR}\n")
endfunction()

# 第一方告警 / sanitizer 门禁（定义 APR_WERROR、APR_SANITIZE）
include("${CMAKE_CURRENT_LIST_DIR}/QualityGates.cmake")

# ============================================================================
# apr_register_gtest —— 将一个 GoogleTest 可执行文件注册为单个 CTest 测试
#
# 用法兼容现有 gtest_discover_tests 调用中的以下子集：
#   apr_register_gtest(Target
#       [WORKING_DIRECTORY dir]
#       [DISCOVERY_MODE PRE_TEST]       # 兼容参数，不改变注册方式
#       [DISCOVERY_TIMEOUT seconds]     # 兼容参数，不限制整个测试程序
#       [PROPERTIES
#           [LABELS "core engine2d"]
#           [ENVIRONMENT "QT_QPA_PLATFORM=offscreen"]
#           [ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:/qt/bin"]
#           [TIMEOUT seconds]])
#
# PATH 等使用平台路径分隔符的变量应通过 ENVIRONMENT_MODIFICATION 修改，
# 不要把 Windows 的分号 PATH 放进 ENVIRONMENT 列表。
#
# CTest 条目名与目标名一致。需要运行单个 GoogleTest 用例时，直接执行：
#   <Target> --gtest_filter=Suite.Case
# 或使用 ctest -R '^Target$' 运行该程序的全部用例。
# ============================================================================
function(apr_register_gtest _tgt)
    cmake_parse_arguments(APR_GT
        ""
        "WORKING_DIRECTORY;DISCOVERY_MODE;DISCOVERY_TIMEOUT"
        "PROPERTIES"
        ${ARGN})

    if(APR_GT_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR
            "apr_register_gtest(${_tgt}): unsupported arguments: "
            "${APR_GT_UNPARSED_ARGUMENTS}")
    endif()
    if(NOT TARGET ${_tgt})
        message(FATAL_ERROR "apr_register_gtest: unknown target ${_tgt}")
    endif()

    add_test(NAME ${_tgt} COMMAND "$<TARGET_FILE:${_tgt}>")
    if(APR_GT_WORKING_DIRECTORY)
        set_tests_properties(${_tgt} PROPERTIES
            WORKING_DIRECTORY "${APR_GT_WORKING_DIRECTORY}")
    endif()

    set(_labels "")
    set(_environment "")
    set(_environment_modification "")
    set(_timeout "")
    set(_property_name "")
    foreach(_arg IN LISTS APR_GT_PROPERTIES)
        if(_arg MATCHES "^(LABELS|ENVIRONMENT|ENVIRONMENT_MODIFICATION|TIMEOUT)$")
            set(_property_name "${_arg}")
        elseif(_property_name STREQUAL "LABELS")
            if(_labels STREQUAL "")
                set(_labels "${_arg}")
            else()
                string(APPEND _labels " ${_arg}")
            endif()
        elseif(_property_name STREQUAL "ENVIRONMENT")
            if(_environment STREQUAL "")
                set(_environment "${_arg}")
            else()
                string(APPEND _environment ";${_arg}")
            endif()
        elseif(_property_name STREQUAL "ENVIRONMENT_MODIFICATION")
            if(_environment_modification STREQUAL "")
                set(_environment_modification "${_arg}")
            else()
                string(APPEND _environment_modification ";${_arg}")
            endif()
        elseif(_property_name STREQUAL "TIMEOUT")
            if(NOT _timeout STREQUAL "")
                message(FATAL_ERROR
                    "apr_register_gtest(${_tgt}): duplicate TIMEOUT")
            endif()
            set(_timeout "${_arg}")
        else()
            message(FATAL_ERROR
                "apr_register_gtest(${_tgt}): unsupported PROPERTIES token "
                "'${_arg}' (expected LABELS, ENVIRONMENT, "
                "ENVIRONMENT_MODIFICATION or TIMEOUT)")
        endif()
    endforeach()

    if(_labels)
        set_tests_properties(${_tgt} PROPERTIES LABELS "${_labels}")
    endif()
    if(_environment)
        set_tests_properties(${_tgt} PROPERTIES ENVIRONMENT "${_environment}")
    endif()
    if(_environment_modification)
        set_tests_properties(${_tgt} PROPERTIES
            ENVIRONMENT_MODIFICATION "${_environment_modification}")
    endif()
    if(_timeout)
        set_tests_properties(${_tgt} PROPERTIES TIMEOUT "${_timeout}")
    endif()
endfunction()

# ============================================================================
# apr_add_test —— 一行注册一个测试目标
#
# 用法：
#   apr_add_test(NAME XxxTests
#       SOURCES xxx_test.cpp ...
#       LIBS Engine2D Utility
#       LABELS core engine2d          # CTest ctest -L <label> 筛选
#       FOLDER Tests/Engine/2D
#       MOCK                          # 需要 gmock
#       GUI                           # 需要 QApplication，自动 offscreen
#       TIMEOUT 30                    # 整个测试程序的 CTest 超时（秒）
#       EXTRA_COMPILE_DEFS UI2D_EXPORTS
#       EXTRA_INCLUDE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/Stub")
#
# 设计原则：
#   - 吸收 80% 重复样板：gtest 注入、MSVC /OPT:NOREF、程序级 CTest 注册、FOLDER
#   - 不强行统一 include 路径 / compile defs —— 各模块差异过大（Stub 拦截、
#     非导出源码直接编译、条件宏），留给调用方自己 target_include_directories
#   - GUI 模式只注入 offscreen + Qt DLL 部署；macOS/Linux CI 上 QT_QPA_PLATFORM
#     可在 workflow 层全局设，本函数只保证本地 ctest 也能无头跑
#   - 只在 BUILD_TESTS=ON 且 GTest_FOUND 时真正 add_executable；否则静默跳过
#     （与 APR_STANDALONE_OWN_MODULES 独立构建机制兼容）
# ============================================================================
function(apr_add_test)
    cmake_parse_arguments(APR_AT
        "GUI;MOCK"                                   # options
        "TIMEOUT;WORKING_DIR"                        # one-value
        "NAME;SOURCES;LIBS;LABELS;FOLDER;EXTRA_COMPILE_DEFS;EXTRA_INCLUDE_DIRS"
        ${ARGN})

    # cmake_parse_arguments 把 multiValueArgs 存成 CMake list（元素用 ; 分隔）。
    # 但函数调用传参时 CMake 会把 ; 当作参数分隔符 —— 导致 LABELS "core;utility"
    # 传进子函数后又变回两个参数。
    #
    # 只把 PROPERTIES-LABELS 强制转回空格分隔的标量字符串 —— 因为它要经过子函数
    # 参数传递，必须作为一个完整参数到达。
    # SOURCES / LIBS / EXTRA_COMPILE_DEFS / EXTRA_INCLUDE_DIRS 保持原生 CMake list
    # —— 下游 add_executable / target_link_libraries / target_compile_definitions
    # 都需要能展开成多个参数。
    if(APR_AT_LABELS)
        string(REPLACE ";" " " APR_AT_LABELS "${APR_AT_LABELS}")
    endif()

    if(NOT APR_AT_NAME OR NOT APR_AT_SOURCES)
        message(FATAL_ERROR "apr_add_test: NAME and SOURCES required")
    endif()

    # 守卫：与 Config.cmake 的 BUILD_TESTS + apr_module_tests_enabled 两层判定对齐
    if(NOT DEFINED BUILD_TESTS OR NOT BUILD_TESTS)
        return()
    endif()
    if(NOT GTest_FOUND)
        return()
    endif()

    # --- 目标名 ---
    set(_tgt "${APR_AT_NAME}")

    # --- 创建可执行 ---
    add_executable(${_tgt} ${APR_AT_SOURCES})
    target_compile_features(${_tgt} PRIVATE cxx_std_17)

    # --- GTest 自动注入 ---
    target_link_libraries(${_tgt} PRIVATE GTest::gtest GTest::gtest_main)
    if(APR_AT_MOCK)
        target_link_libraries(${_tgt} PRIVATE GTest::gmock GTest::gmock_main)
    endif()

    # --- 业务库 ---
    if(APR_AT_LIBS)
        target_link_libraries(${_tgt} PRIVATE ${APR_AT_LIBS})
    endif()

    # --- 扩展点 ---
    if(APR_AT_EXTRA_COMPILE_DEFS)
        target_compile_definitions(${_tgt} PRIVATE ${APR_AT_EXTRA_COMPILE_DEFS})
    endif()
    if(APR_AT_EXTRA_INCLUDE_DIRS)
        target_include_directories(${_tgt} PRIVATE ${APR_AT_EXTRA_INCLUDE_DIRS})
    endif()

    # --- MSVC 统一处理 ---
    # gtest TEST() 宏的静态注册成员无显式 odr-use，/OPT:REF 会剥掉 → 0 tests
    # /OPT:NOICF 避免相同函数被合并导致 test class 身份丢失
    if(MSVC)
        set_target_properties(${_tgt} PROPERTIES
            LINK_FLAGS "/OPT:NOREF /OPT:NOICF")
        target_compile_options(${_tgt} PRIVATE /utf-8)
    endif()

    # --- FOLDER ---
    if(APR_AT_FOLDER)
        set_target_properties(${_tgt} PROPERTIES FOLDER "${APR_AT_FOLDER}")
    endif()

    # --- CTest registration ---
    # 每个测试可执行文件只注册一个 CTest 入口，避免逐用例启动 CTest/CMake
    # 造成数千个注册项和额外进程开销。GoogleTest 用例仍可用 --gtest_filter
    # 或 ctest -R <Target> 后配合测试程序参数进行筛选。

    # WORKING_DIR 兜底
    if(APR_AT_WORKING_DIR)
        set(_wd "${APR_AT_WORKING_DIR}")
    else()
        set(_wd "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
    endif()

    set(_env_val "")
    if(APR_AT_GUI)
        find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Core Gui Widgets)
        # QT_QPA_PLATFORM 强制 offscreen；QT_QUICK_BACKEND 在无 GPU 环境走软件渲染
        set(_env_val "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
    endif()

    apr_register_gtest(${_tgt}
        WORKING_DIRECTORY "${_wd}"
        PROPERTIES
            LABELS "${APR_AT_LABELS}"
            TIMEOUT "${APR_AT_TIMEOUT}"
            ENVIRONMENT "${_env_val}"
    )

endfunction()

