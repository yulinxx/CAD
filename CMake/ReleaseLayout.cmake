# ============================================================================
# ReleaseLayout.cmake - 应用发布布局与安装期运行时路径
# ============================================================================
# 开发构建目录继续使用 Config.cmake 的 bin_Qt*/lib_Qt* 布局；本模块只定义
# cmake --install 和 CPack 使用的发布布局，不改变日常调试产物位置。

include(GNUInstallDirs)

if(WIN32)
    set(APR_INSTALL_BINDIR "bin")
    set(APR_INSTALL_LIBDIR "bin")
    # Qt 插件根目录就是 bin，部署后形成 bin/platforms；应用自有插件另放 bin/plugins。
    set(APR_INSTALL_PLUGINDIR "bin")
    set(APR_INSTALL_COMMAND_PLUGINDIR "bin/plugins")
    set(APR_INSTALL_DATADIR "bin")
    set(APR_INSTALL_LICENSEDIR "licenses")
    set(APR_INSTALL_QT_CONF "bin/qt.conf")
elseif(APPLE)
    set(APR_INSTALL_BINDIR "bin")
    set(APR_INSTALL_LIBDIR "lib")
    set(APR_INSTALL_PLUGINDIR "plugins")
    set(APR_INSTALL_COMMAND_PLUGINDIR "plugins")
    set(APR_INSTALL_DATADIR "share/april")
    set(APR_INSTALL_LICENSEDIR "share/licenses/april")
    set(APR_INSTALL_QT_CONF "")
else()
    set(APR_INSTALL_BINDIR "${CMAKE_INSTALL_BINDIR}")
    set(APR_INSTALL_LIBDIR "${CMAKE_INSTALL_LIBDIR}")
    set(APR_INSTALL_PLUGINDIR "${APR_INSTALL_LIBDIR}/plugins")
    # 命令插件与 Qt 平台插件共用 lib/plugins 根目录，靠 commands2d/3d 子目录区分。
    set(APR_INSTALL_COMMAND_PLUGINDIR "${APR_INSTALL_PLUGINDIR}")
    set(APR_INSTALL_DATADIR "${CMAKE_INSTALL_DATADIR}/april")
    set(APR_INSTALL_LICENSEDIR "${CMAKE_INSTALL_DATADIR}/licenses/april")
    set(APR_INSTALL_QT_CONF "${APR_INSTALL_BINDIR}/qt.conf")
    set(APR_LINUX_PACKAGE_PREFIX "/opt/April")
endif()

# macOS 的应用资源必须位于 Bundle 内；生成器表达式在 install() 时展开。
if(APPLE AND BUILD_UI_SHELL AND TARGET ${_apr_app_target})
    # install(DESTINATION) 必须相对于 staging 前缀；不能使用构建树的绝对 Bundle 路径。
    set(APR_APP_BUNDLE_DIR "$<TARGET_BUNDLE_DIR_NAME:${_apr_app_target}>")
    set(APR_APP_CONTENTS_DIR "${APR_APP_BUNDLE_DIR}/Contents")
    set(APR_INSTALL_MACOS_BINDIR "${APR_APP_CONTENTS_DIR}/MacOS")
    set(APR_INSTALL_MACOS_FRAMEWORKS "${APR_APP_CONTENTS_DIR}/Frameworks")
    set(APR_INSTALL_MACOS_PLUGINS "${APR_APP_CONTENTS_DIR}/PlugIns")
    set(APR_INSTALL_MACOS_RESOURCES "${APR_APP_CONTENTS_DIR}/Resources")
    set(APR_INSTALL_DATADIR "${APR_INSTALL_MACOS_RESOURCES}")
endif()

# 为目标设置可重定位的安装 RPATH；构建树 RPATH 保持不变。
function(apr_configure_release_target target)
    if(NOT TARGET ${target})
        return()
    endif()

    if(APPLE)
        set_property(TARGET ${target} APPEND PROPERTY INSTALL_RPATH
            "@executable_path/../Frameworks")
    elseif(UNIX)
        set_property(TARGET ${target} APPEND PROPERTY INSTALL_RPATH
            "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}")
    endif()
endfunction()

# 安装运行期数据目录。源目录不存在时跳过；存在但为空时由调用方决定是否报错。
function(apr_install_runtime_directory source_dir destination)
    if(NOT EXISTS "${source_dir}")
        return()
    endif()

    install(DIRECTORY "${source_dir}/"
        DESTINATION "${destination}"
        COMPONENT Runtime
        PATTERN "__pycache__" EXCLUDE
        PATTERN "*.pyc" EXCLUDE
        PATTERN "*.pdb" EXCLUDE
    )
endfunction()

# 安装由 UiShell 客户配置产生的 profile，而不是从不存在的全局 resources 目录复制。
function(apr_install_customer_profile)
    if(NOT BUILD_UI_SHELL OR NOT TARGET ${_apr_app_target})
        return()
    endif()

    get_target_property(_profile_dir "Ui${UI_CUSTOMER}" UI_PROFILE_DIR)
    if(NOT _profile_dir OR _profile_dir MATCHES "-NOTFOUND$")
        message(WARNING "[Release] Customer ${UI_CUSTOMER} has no UI_PROFILE_DIR; external profile not installed")
        return()
    endif()

    if(APPLE)
        set(_destination "${APR_INSTALL_MACOS_RESOURCES}/profile")
    else()
        set(_destination "${APR_INSTALL_DATADIR}/profile")
    endif()

    install(FILES "${_profile_dir}/ui.json"
        DESTINATION "${_destination}"
        COMPONENT Runtime
    )
    foreach(_subdir assets styles translations)
        if(IS_DIRECTORY "${_profile_dir}/${_subdir}")
            install(DIRECTORY "${_profile_dir}/${_subdir}/"
                DESTINATION "${_destination}/${_subdir}"
                COMPONENT Runtime
            )
        endif()
    endforeach()
endfunction()
