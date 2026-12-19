# ============================================================================
# DeployQt.cmake - 安装期 Qt 运行时部署
# ============================================================================
# 只有 cmake --install / CPack 会执行这里生成的脚本。日常构建仍使用 UiShell
# 的 POST_BUILD 部署，两套动作服务于不同目录，不互相复制产物。

function(apr_install_qt_runtime)
    if(NOT TARGET ${_apr_app_target})
        message(WARNING "[Release] Application target missing; skip Qt deployment")
        return()
    endif()

    find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Core)

    if(WIN32)
        set(_app_file "\${QT_DEPLOY_PREFIX}/${APR_INSTALL_BINDIR}/$<TARGET_FILE_NAME:${_apr_app_target}>")
        set(_bin_dir "${APR_INSTALL_BINDIR}")
        set(_lib_dir "${APR_INSTALL_BINDIR}")
        set(_plugins_dir "${APR_INSTALL_PLUGINDIR}")
    elseif(APPLE)
        set(_app_file "\${QT_DEPLOY_PREFIX}/$<TARGET_BUNDLE_DIR_NAME:${_apr_app_target}>")
        set(_bin_dir "${APR_INSTALL_MACOS_BINDIR}")
        set(_lib_dir "${APR_INSTALL_MACOS_FRAMEWORKS}")
        set(_plugins_dir "${APR_INSTALL_MACOS_PLUGINS}")
    else()
        set(_app_file "\${QT_DEPLOY_PREFIX}/${APR_INSTALL_BINDIR}/$<TARGET_FILE_NAME:${_apr_app_target}>")
        set(_bin_dir "${APR_INSTALL_BINDIR}")
        set(_lib_dir "${APR_INSTALL_LIBDIR}")
        set(_plugins_dir "${APR_INSTALL_PLUGINDIR}")
    endif()

    set(_content "
qt_deploy_runtime_dependencies(
    EXECUTABLE \"${_app_file}\"
    BIN_DIR \"${_bin_dir}\"
    LIB_DIR \"${_lib_dir}\"
    PLUGINS_DIR \"${_plugins_dir}\"
    NO_TRANSLATIONS
")
    if(WIN32 OR NOT APPLE)
        string(APPEND _content "    GENERATE_QT_CONF\n")
    endif()

    # 客户库可能持有 QML，必须让部署工具扫描它的导入目录。
    if(TARGET "Ui${UI_CUSTOMER}")
        get_target_property(_qml_dir "Ui${UI_CUSTOMER}" UI_QML_DIR)
        if(_qml_dir AND NOT _qml_dir MATCHES "-NOTFOUND$")
            if(WIN32)
                string(APPEND _content "    DEPLOY_TOOL_OPTIONS --qmldir \"${_qml_dir}\"\n")
            elseif(APPLE)
                # macdeployqt 只识别 attached 形式 -qmldir=<path>；且整个选项必须是一个
                # token，否则内嵌的双引号会原样传给 qmlimportscanner，报
                # "No such file or directory: ""<path>""" 并导致 cpack 失败。
                string(APPEND _content "    DEPLOY_TOOL_OPTIONS \"-qmldir=${_qml_dir}\"\n")
            endif()
        endif()
    endif()

    # 显式传入已安装的动态库，覆盖主 EXE 间接依赖扫描不到的客户插件/QML 模块。
    foreach(_lib IN LISTS APR_RUNTIME_PROJECT_LIBS)
        if(WIN32)
            set(_installed_lib "\${QT_DEPLOY_PREFIX}/${APR_INSTALL_BINDIR}/$<TARGET_FILE_NAME:${_lib}>")
        elseif(APPLE)
            set(_installed_lib "\${QT_DEPLOY_PREFIX}/${APR_INSTALL_MACOS_FRAMEWORKS}/$<TARGET_FILE_NAME:${_lib}>")
        else()
            set(_installed_lib "\${QT_DEPLOY_PREFIX}/${APR_INSTALL_LIBDIR}/$<TARGET_FILE_NAME:${_lib}>")
        endif()
        string(APPEND _content "    ADDITIONAL_LIBRARIES \"${_installed_lib}\"\n")
    endforeach()
    string(APPEND _content ")\n")

    qt_policy(SET QTP0008 NEW)
    qt_generate_deploy_script(
        TARGET ${_apr_app_target}
        NAME apr_release_qt_deploy
        OUTPUT_SCRIPT _deploy_script
        CONTENT "${_content}"
    )
    install(SCRIPT "${_deploy_script}" COMPONENT Runtime)

    set(_project_files "")
    foreach(_lib IN LISTS APR_RUNTIME_PROJECT_LIBS)
        if(WIN32)
            list(APPEND _project_files "${APR_INSTALL_BINDIR}/$<TARGET_FILE_NAME:${_lib}>")
        elseif(APPLE)
            list(APPEND _project_files "${APR_INSTALL_MACOS_FRAMEWORKS}/$<TARGET_FILE_NAME:${_lib}>")
        else()
            list(APPEND _project_files "${APR_INSTALL_LIBDIR}/$<TARGET_FILE_NAME:${_lib}>")
        endif()
    endforeach()
    list(JOIN _project_files "\;" _project_files_escaped)

    install(CODE "
        set(APR_VERIFY_PREFIX \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}\")
        set(APR_VERIFY_PLATFORM \"${CMAKE_SYSTEM_NAME}\")
        set(APR_VERIFY_APP_DIR \"${APR_INSTALL_BINDIR}\")
        set(APR_VERIFY_LIB_DIR \"${_lib_dir}\")
        set(APR_VERIFY_PLUGIN_DIR \"${_plugins_dir}\")
        set(APR_VERIFY_APP_NAME \"$<TARGET_FILE_NAME:${_apr_app_target}>\")
        set(APR_VERIFY_PROJECT_FILES \"${_project_files_escaped}\")
        set(APR_VERIFY_PROJECT_LIBRARIES \"${_project_files_escaped}\")
        include(\"${APR_ROOT}/CMake/VerifyInstall.cmake\")
    " COMPONENT Runtime)
endfunction()
