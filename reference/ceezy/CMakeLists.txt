# =============================================================================
# CMakeLists.txt
# =============================================================================

cmake_minimum_required (VERSION 3.31)

# =============================================================================
# PROJECT UTILITIES
# =============================================================================
include (${CMAKE_CURRENT_SOURCE_DIR}/cmake/utilities.cmake)
include (${CMAKE_CURRENT_SOURCE_DIR}/cmake/yup_bootstrap.cmake)
project_setup_deployment_target ()

# =============================================================================
# PROJECT CONFIGURATION - THE VALUES ARE THE ONES OF yup.yaml
# =============================================================================
set (PROJECT_NAME "${YUP_PROJECT_NAME}")
set (PRODUCT_NAME "${YUP_CUSTOM_PRODUCT_NAME}")
set (PRODUCT_DESCRIPTION "${YUP_PROJECT_DESCRIPTION}")
set (COMPANY_NAME "${YUP_PROJECT_COMPANY}")
set (BUNDLE_ID "${YUP_PROJECT_BUNDLE_ID}")
set (PRODUCT_URL "${YUP_PROJECT_URL}")
set (PRODUCT_EMAIL "${YUP_PROJECT_EMAIL}")
set (APPLICATION_ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/app-icon.png")

# --- Audio plugin ------------------------------------------------------------

set (PLUGIN_PRODUCT_NAME "${YUP_PLUGIN_NAME}")
set (PLUGIN_BUNDLE_ID "${YUP_PLUGIN_BUNDLE_ID}")
set (PLUGIN_DESCRIPTION "${YUP_PLUGIN_DESCRIPTION}")
set (PLUGIN_CODE "${YUP_PLUGIN_CODE}")
set (PLUGIN_MANUFACTURER_CODE "${YUP_PLUGIN_MANUFACTURER_CODE}")
set (PLUGIN_AAX_NATIVE_CODE "${YUP_PLUGIN_AAX_NATIVE_CODE}")
set (PLUGIN_AAX_AUDIOSUITE_CODE "${YUP_PLUGIN_AAX_AUDIOSUITE_CODE}")
set (PLUGIN_AAX_CATEGORY "${YUP_PLUGIN_AAX_CATEGORY}")

# --- Packaging ---------------------------------------------------------------

set (INSTALLER_GUID "${YUP_CUSTOM_INSTALLER_GUID}")
set (RELEASE_PLATFORMS "${YUP_CUSTOM_RELEASE_PLATFORMS}")
set (TARGET_VERSION "${YUP_PROJECT_VERSION}" CACHE STRING "Product version")

# =============================================================================
# BUILD OPTIONS & FEATURES
# =============================================================================

set (has_app OFF)
set (has_plugin OFF)

if (DEFINED YUP_APP_NAME)
    set (has_app ON)
endif()

if (DEFINED YUP_PLUGIN_NAME)
    set (has_plugin ON)
endif()

option (BUILD_TESTS "Build test suite" ON)
option (BUILD_BENCHMARKS "Build the DSP micro-benchmarks (google/benchmark)" ON)
option (ENABLE_COVERAGE "Enable code coverage analysis (requires lcov/gcov)" OFF)
option (ENABLE_CODE_SIGNING "Enable code signing (macOS/iOS)" OFF)
option (ENABLE_LTO "Enable link time optimisation of the Release configuration" OFF)

option (PLUGIN_BUILD_CLAP "Build the CLAP format" ON)
option (PLUGIN_BUILD_VST3 "Build the VST3 format" ON)
option (PLUGIN_BUILD_AU "Build the Audio Unit format (macOS)" ON)
option (PLUGIN_BUILD_AUV3 "Build the Audio Unit v3 app extension" ON)
option (PLUGIN_BUILD_LV2 "Build the LV2 format" ON)
option (PLUGIN_BUILD_STANDALONE "Build the Standalone application of the plugin" ON)

option (PLUGIN_COPY_AFTER_BUILD "Copy the plugins into the user plugin folders after building" ON)

set (MACOS_SIGNING_IDENTITY "" CACHE STRING "macOS code signing identity")
set (DEVELOPMENT_TEAM_ID "" CACHE STRING "Apple Developer Team ID")

project_check_product_names ()

# =============================================================================
# PROJECT DECLARATION
# =============================================================================

project (${PROJECT_NAME} VERSION ${TARGET_VERSION} LANGUAGES C CXX)

if (APPLE)
  enable_language (OBJC OBJCXX)
endif()

set (PLUGIN_TARGET "${PROJECT_NAME}")

# =============================================================================
# YUP FRAMEWORK SETUP
# =============================================================================

set (YUP_BUILD_EXAMPLES OFF)
set (YUP_BUILD_PLUGINS OFF)
set (YUP_BUILD_TESTS OFF)
set (YUP_ENABLE_VST3_VALIDATOR ON)
set (YUP_ENABLE_CLAP_VALIDATOR ON)
set (YUP_ENABLE_AUVAL_VALIDATOR ON)
set (YUP_ENABLE_PLUGINVAL ON)
yup_bootstrap_dependencies()

# =============================================================================
# EMBEDDED RESOURCES
# =============================================================================
# Shaders, presets, fonts or images compiled into the plugin. Create the bundles
# here with yup_add_embedded_binary_resources or yup_add_shader_bundle and list
# their targets in PLUGIN_RESOURCE_TARGETS: they are OBJECT libraries, so their
# objects have to be forwarded to every plugin format binary (and to the tests
# and benchmarks), which the plugin section below does once for the whole list.
#
#   yup_add_embedded_binary_resources (${PROJECT_NAME}_binary_data
#       OUT_DIR BinaryData
#       HEADER BinaryData.h
#       NAMESPACE BinaryData
#       RESOURCE_NAMES AppIcon_png
#       RESOURCES "${APPLICATION_ICON}")
#
#   list (APPEND PLUGIN_RESOURCE_TARGETS ${PROJECT_NAME}_binary_data)
#
# and then, from the plugin sources: #include <BinaryData/BinaryData.h>

set (PLUGIN_RESOURCE_TARGETS "")

# =============================================================================
# SOURCE FILES
# =============================================================================

file (GLOB_RECURSE PLUGIN_SOURCES
  CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/source/*.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/source/*.h"
)

source_group (TREE ${CMAKE_CURRENT_SOURCE_DIR}/source PREFIX "Source Files"
  FILES ${APP_SOURCES} ${PLUGIN_SOURCES} ${SHARED_SOURCES})

# =============================================================================
# AUDIO PLUGIN TARGET
# =============================================================================

cmajor_add_patch (${PLUGIN_TARGET}_patch
    PATCH "${CMAKE_CURRENT_SOURCE_DIR}/patch/Ceezy.cmajorpatch")

set (ui_dir "${CMAKE_CURRENT_SOURCE_DIR}/ui")
file (GLOB hardware_assets CONFIGURE_DEPENDS
    "${ui_dir}/hardware/*.png" "${ui_dir}/hardware/*.glb")
yup_add_yui_resources (ceezy_ui
    BASE_DIR "${ui_dir}"
    FILES "${ui_dir}/ceezy.yui"
    ASSETS ${hardware_assets} "${ui_dir}/studio.png" "${ui_dir}/title.ttf")
list (APPEND PLUGIN_RESOURCE_TARGETS ceezy_ui)

# ==== AAX (optional, auto-detected)
set (plugin_create_aax OFF)
if (DEFINED YUP_AAX_SDK_ROOT OR DEFINED ENV{YUP_AAX_SDK_ROOT})
    if (DEFINED ENV{YUP_AAX_SDK_ROOT} AND NOT DEFINED YUP_AAX_SDK_ROOT)
        set (YUP_AAX_SDK_ROOT "$ENV{YUP_AAX_SDK_ROOT}" CACHE PATH "Path to the AAX SDK")
    endif()
    message (STATUS "AAX SDK using YUP_AAX_SDK_ROOT: ${YUP_AAX_SDK_ROOT}")
    set (plugin_create_aax ON)
endif()

yup_audio_plugin (
    TARGET_NAME ${PLUGIN_TARGET}
    TARGET_VERSION ${TARGET_VERSION}
    TARGET_APP_ID "${PLUGIN_BUNDLE_ID}"
    TARGET_APP_NAMESPACE "${PLUGIN_BUNDLE_ID}"
    TARGET_CXX_STANDARD 20
    TARGET_IDE_GROUP "Plugin"
    TARGET_ICON "${APPLICATION_ICON}"

    PLUGIN_ID "${PLUGIN_BUNDLE_ID}"
    PLUGIN_NAME "${PLUGIN_PRODUCT_NAME}"
    PLUGIN_VENDOR "${COMPANY_NAME}"
    PLUGIN_EMAIL "${PRODUCT_EMAIL}"
    PLUGIN_VERSION "${TARGET_VERSION}"
    PLUGIN_DESCRIPTION "${PLUGIN_DESCRIPTION}"
    PLUGIN_URL "${PRODUCT_URL}"

    PLUGIN_IS_SYNTH ON
    PLUGIN_IS_MONO OFF

    PLUGIN_CREATE_CLAP ${PLUGIN_BUILD_CLAP}
    PLUGIN_CREATE_VST3 ${PLUGIN_BUILD_VST3}
    PLUGIN_CREATE_AU ${PLUGIN_BUILD_AU}
    PLUGIN_CREATE_AUv3 ${PLUGIN_BUILD_AUV3}
    PLUGIN_CREATE_LV2 ${PLUGIN_BUILD_LV2}
    PLUGIN_CREATE_STANDALONE ${PLUGIN_BUILD_STANDALONE}
    PLUGIN_CREATE_AAX ${plugin_create_aax}

    PLUGIN_AU_MANUFACTURER "${PLUGIN_MANUFACTURER_CODE}"
    PLUGIN_AU_SUBTYPE "${PLUGIN_CODE}"
    PLUGIN_AAX_MANUFACTURER_ID "${PLUGIN_MANUFACTURER_CODE}"
    PLUGIN_AAX_PRODUCT_ID "${PLUGIN_CODE}"
    PLUGIN_AAX_PLUGIN_ID_NATIVE "${PLUGIN_AAX_NATIVE_CODE}"
    PLUGIN_AAX_PLUGIN_ID_AUDIOSUITE "${PLUGIN_AAX_AUDIOSUITE_CODE}"
    PLUGIN_AAX_CATEGORY "${PLUGIN_AAX_CATEGORY}"

    PLUGIN_COPY_AFTER_BUILD ${PLUGIN_COPY_AFTER_BUILD}

    MODULES
        yup::yup_audio_processors
        yup::yup_gui
        yup::yup_gui_theme
        yup::yup_gui_widgets
        yup::yup_gui_markup
        yup::yup_renderer
        yup::yup_audio_gui
        cmajor
        libpng
)

target_sources (${PLUGIN_TARGET}_shared PRIVATE ${PLUGIN_SOURCES})
target_link_libraries (${PLUGIN_TARGET}_shared PRIVATE ${PLUGIN_TARGET}_patch)
target_compile_definitions (${PLUGIN_TARGET}_shared PRIVATE Ceezy_UiSourceDir="${ui_dir}")
target_include_directories (${PLUGIN_TARGET}_shared PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/source/")

foreach (resource_target ${PLUGIN_RESOURCE_TARGETS})
    target_link_libraries (${PLUGIN_TARGET}_shared PUBLIC ${resource_target})
    target_sources (${PLUGIN_TARGET}_shared INTERFACE $<TARGET_OBJECTS:${resource_target}>)
endforeach()

# =============================================================================
# AGGREGATE TARGET
# =============================================================================

set (_template_all_targets "")
if (TARGET ${PLUGIN_TARGET})
    list (APPEND _template_all_targets ${PLUGIN_TARGET})
endif()

if (_template_all_targets)
    add_custom_target (${PROJECT_NAME}_all DEPENDS ${_template_all_targets})
    set_target_properties (${PROJECT_NAME}_all PROPERTIES XCODE_GENERATE_SCHEME ON)
endif()

# =============================================================================
# LINK TIME OPTIMISATION
# =============================================================================

if (ENABLE_LTO)
    set (lto_targets "")
    foreach (plugin_format clap vst3 au auv3 lv2 standalone aax)
        list (APPEND lto_targets ${PLUGIN_TARGET}_${plugin_format}_plugin)
    endforeach()

    project_enable_lto (${lto_targets})
endif()

# =============================================================================
# CODE SIGNING (macOS)
# =============================================================================

if (APPLE AND ENABLE_CODE_SIGNING AND MACOS_SIGNING_IDENTITY)
    set (signable_targets "")
    foreach (plugin_format clap vst3 au auv3 lv2 standalone aax)
        list (APPEND signable_targets ${PLUGIN_TARGET}_${plugin_format}_plugin)
    endforeach()

    foreach (signable_target ${signable_targets})
        if (TARGET ${signable_target})
            set_target_properties (${signable_target} PROPERTIES
                XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY "${MACOS_SIGNING_IDENTITY}"
                XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "${DEVELOPMENT_TEAM_ID}"
                XCODE_ATTRIBUTE_CODE_SIGN_STYLE "Manual")
        endif()
    endforeach()
    message (STATUS "macOS Code Signing: ${MACOS_SIGNING_IDENTITY}")
endif()

# =============================================================================
# TESTING
# =============================================================================

if (BUILD_TESTS AND NOT YUP_PLATFORM_MOBILE)
    enable_testing()
    add_subdirectory (tests)
    message (STATUS "Building test suite")
endif()

if (BUILD_BENCHMARKS AND BUILD_PLUGIN AND NOT YUP_PLATFORM_MOBILE AND NOT YUP_PLATFORM_EMSCRIPTEN)
    add_subdirectory (benchmarks)
    message (STATUS "Building DSP benchmarks")
endif()
