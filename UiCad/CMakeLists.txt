# ============================================================
# UiCad：共享 CAD UI（场景/选择/属性/命令/撤销/导入导出/
# 视口适配/标准组合根）。
#
# 本阶段只换 owner，不移动源码：源码仍由 Main 提供的
# CAD_CUSTOMER_UI_SOURCES 与 customers/_shared 收集，客户库改为
# 链接本目标，而不是各自重复编译同一批实现。
# ============================================================
add_library(UiCad STATIC)

set(_uicad_shared_dir "${UI_SHELL_SOURCE_DIR}/customers/_shared")
file(GLOB_RECURSE _uicad_shared_sources CONFIGURE_DEPENDS
    "${_uicad_shared_dir}/ports/*.cpp"
    "${_uicad_shared_dir}/ports/*.h"
    "${_uicad_shared_dir}/commands/*.cpp"
    "${_uicad_shared_dir}/commands/*.h")

target_sources(UiCad PRIVATE
    ${CAD_CUSTOMER_UI_SOURCES}
    ${_uicad_shared_sources})

set_target_properties(UiCad PROPERTIES
    AUTOMOC ON
    AUTOUIC OFF
    AUTORCC OFF
    UNITY_BUILD OFF
    CXX_VISIBILITY_PRESET default)

# 这批源码里定义了 UI_CUSTOMER_API 类；与客户库的编译方式一致，
# 必须按“导出”编译，否则 Windows 上解析成 dllimport。
target_compile_definitions(UiCad PRIVATE UI_CUSTOMER_EXPORTS)

target_include_directories(UiCad
    PUBLIC
        "${CMAKE_SOURCE_DIR}/Main/Src"
        "${CMAKE_SOURCE_DIR}/Main/Src/UI"
        "${CMAKE_SOURCE_DIR}/Main/Src/UI/Documents"
        "${CMAKE_SOURCE_DIR}/Main/Src/UI/Services"
        "${CMAKE_SOURCE_DIR}/Main/Src/UI/Render"
        "${CAD_GENERATED_INCLUDE_DIR}"
        # 客户层仍直接 include 共享端口头（过渡期，见 UiCad 迁移计划）。
        "${_uicad_shared_dir}"
        "${_uicad_shared_dir}/ports"
        "${_uicad_shared_dir}/commands"
    PRIVATE
        "${CMAKE_SOURCE_DIR}/Main/Src/UI/Adapters"
        "${CMAKE_SOURCE_DIR}/Main/Src/UI/Interaction"
        "${CMAKE_SOURCE_DIR}/Main/Src/UI/Entities")

target_link_libraries(UiCad
    PUBLIC
        UiContract
        UiDialogs
        UICommon
        Qt${QT_VERSION_MAJOR}::Widgets
    PRIVATE
        CadApplication
        UI2D)

if(BUILD_UI3D)
    target_compile_definitions(UiCad PRIVATE BUILD_UI3D=1)
    target_include_directories(UiCad PRIVATE
        "${CMAKE_SOURCE_DIR}/UI/3D/Include"
        "${CMAKE_SOURCE_DIR}/UI/3D/Src")
    if(TARGET UI3D)
        target_link_libraries(UiCad PRIVATE UI3D)
    endif()
    if(BUILD_GEOMODELCORE AND TARGET GeoModelCore)
        target_link_libraries(UiCad PRIVATE GeoModelCore)
    endif()
else()
    target_include_directories(UiCad PRIVATE "${CMAKE_SOURCE_DIR}/Main/Src/Stubs")
endif()

if(BUILD_CRASHHANDLER AND TARGET CrashHandler)
    target_compile_definitions(UiCad PRIVATE BUILD_CRASHHANDLER=1)
    target_link_libraries(UiCad PRIVATE CrashHandler)
endif()

UiVsSourceGroup(UiCad)
