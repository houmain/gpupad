cmake_minimum_required(VERSION 3.22)
project(gpupad LANGUAGES CXX C)
if(APPLE)
  enable_language(OBJCXX)
endif()

set(CMAKE_MODULE_PATH ${CMAKE_SOURCE_DIR}/cmake)
set(QT_CREATOR_SKIP_MAINTENANCE_TOOL_PROVIDER ON)
include(FetchSparse)

set(BUILD_TYPES "Debug" "Release")
get_property(multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(multi_config)
    set(CMAKE_CONFIGURATION_TYPES "${BUILD_TYPES}" CACHE STRING "list of supported configuration types" FORCE)
elseif(NOT CMAKE_BUILD_TYPE OR NOT CMAKE_BUILD_TYPE IN_LIST BUILD_TYPES)
    set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Build type" FORCE)
endif()
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Build type" FORCE)
endif()

# obtain version -------------------------
set(GPUPAD_VERSION "${VERSION}" CACHE STRING "Override the GPUpad version from git describe")
find_package(Git)
if(NOT GPUPAD_VERSION AND GIT_FOUND)
    execute_process(COMMAND ${GIT_EXECUTABLE} describe --tags
                  WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
                  OUTPUT_VARIABLE GPUPAD_VERSION
                  OUTPUT_STRIP_TRAILING_WHITESPACE)
endif()

set(GPUPAD_VERSION_MAJOR 0)
set(GPUPAD_VERSION_MINOR 0)
set(GPUPAD_VERSION_PATCH 0)
if(GPUPAD_VERSION MATCHES "^v?([0-9]+)[.]([0-9]+)([.]([0-9]+))?")
    set(GPUPAD_VERSION_MAJOR ${CMAKE_MATCH_1})
    set(GPUPAD_VERSION_MINOR ${CMAKE_MATCH_2})
    if(CMAKE_MATCH_4)
        set(GPUPAD_VERSION_PATCH ${CMAKE_MATCH_4})
    endif()
elseif(GPUPAD_VERSION)
    message(FATAL_ERROR "Expected a GPUpad version such as 5.0.0, got '${GPUPAD_VERSION}'")
endif()

configure_file("src/version.h.in" "${CMAKE_SOURCE_DIR}/src/_version.h")
configure_file("src/resources.rc.in"
    "${CMAKE_CURRENT_BINARY_DIR}/resources.rc" @ONLY)

# source files -------------------------
set(SOURCES
  libs/SingleApplication/singleapplication.cpp
  libs/SingleApplication/singleapplication_p.cpp
  libs/Qt-RangeSlider/RangeSlider.cpp
  src/FileDialog.cpp
  src/FileCache.cpp
  src/JSON.cpp
  src/message/Message.cpp
  src/message/MessageList.cpp
  src/message/MessageLocationIndex.cpp
  src/Settings.cpp
  src/Singletons.cpp
  src/SynchronizeLogic.cpp
  src/TextureData.cpp
  src/TextureData_DDS.cpp
  src/media/Camera.cpp
  src/media/AudioSamples.cpp
  src/media/AudioSamples.h
  src/media/AudioStream.cpp
  src/media/AudioStream.h
  src/media/DecodedAudio.cpp
  src/media/DecodedAudio.h
  src/media/MediaManager.cpp
  src/media/MediaSource.h
  src/media/MediaStream.cpp
  src/media/MediaStream.h
  src/media/AudioSpectrum.cpp
  src/media/MediaFrameWriter.cpp
  src/media/SoundOutput.cpp
  src/media/VideoPlayer.cpp
  src/InputState.cpp
  src/Mcp.cpp
  src/SourceType.cpp
  src/Style.cpp
  src/Theme.cpp
  src/windows/AboutDialog.cpp
  src/windows/FileBrowserWindow.cpp
  src/windows/MainWindow.cpp
  src/windows/MainWindow.ui
  src/windows/MessageWindow.cpp
  src/windows/OutputWindow.cpp
  src/windows/WindowTitle.cpp
  src/editors/DockWindow.cpp
  src/editors/DockTitle.cpp
  src/editors/EditorManager.cpp
  src/editors/binary/BinaryEditor.cpp
  src/editors/binary/BinaryEditorToolBar.cpp
  src/editors/binary/BinaryEditorToolBar.ui
  src/editors/source/Completer.cpp
  src/editors/source/FindReplaceBar.cpp
  src/editors/source/FindReplaceBar.ui
  src/editors/source/MultiTextCursors.cpp
  src/editors/source/SourceEditor.cpp
  src/editors/source/SourceEditorToolBar.cpp
  src/editors/source/SourceEditorToolBar.ui
  src/editors/source/SyntaxGeneric.cpp
  src/editors/source/SyntaxGLSL.cpp
  src/editors/source/SyntaxHighlighter.cpp
  src/editors/source/SyntaxHLSL.cpp
  src/editors/source/SyntaxSlang.cpp
  src/editors/source/SyntaxJavaScript.cpp
  src/editors/texture/TextureEditor.cpp
  src/editors/texture/TextureEditorToolBar.cpp
  src/editors/texture/TextureEditorToolBar.ui
  src/editors/texture/TextureInfoBar.cpp
  src/editors/texture/TextureInfoBar.ui
  src/editors/texture/TextureEditorBackground.cpp
  src/editors/texture/TextureEditorItem.cpp
  src/editors/qml/QmlView.cpp
  src/main.cpp
  src/headless.cpp
  src/render/RenderWidget.cpp
  src/render/Renderer.cpp
  src/render/ProcessSource.cpp
  src/render/RenderTask.cpp
  src/render/CallPlan.cpp
  src/render/Inspector.cpp
  src/render/RenderSessionBase.cpp
  src/render/RenderSessionBase_Commands.cpp
  src/render/ShaderBase.cpp
  src/render/BufferBase.cpp
  src/render/PipelineBase.cpp
  src/render/TextureBase.cpp
  src/render/PrintfBase.cpp
  src/render/ShaderCompiler.cpp
  src/render/ShaderCompiler_glslang.cpp
  src/render/ShaderCompiler_Slang.cpp
  src/render/Reflection.cpp
  src/render/Reflection_Builder.cpp
  src/render/Reflection_JSON.cpp
  src/scripting/ScriptEngine.cpp
  src/scripting/ScriptValue64.cpp
  src/scripting/ScriptEngine.js
  src/scripting/ScriptSession.cpp
  src/scripting/ScriptTimeout.cpp
  src/scripting/CustomActions.cpp
  src/scripting/objects/AppScriptObject.cpp
  src/scripting/objects/AppScriptObject_Assets.cpp
  src/scripting/objects/AppScriptObject_Session.cpp
  src/scripting/objects/ArchiveScriptObject.cpp
  src/scripting/objects/ConsoleScriptObject.cpp
  src/scripting/objects/EditorScriptObject.cpp
  src/scripting/objects/LibraryScriptObject.cpp
  src/scripting/objects/MouseScriptObject.cpp
  src/scripting/objects/KeyboardScriptObject.cpp
  src/scripting/objects/InspectorScriptObject.cpp
  src/scripting/objects/ItemScriptObject.cpp
  src/scripting/objects/ItemScriptObject_Data.cpp
  src/scripting/objects/MediaEncoderScriptObject.cpp
  src/scripting/objects/SessionRendererScriptObject.cpp
  src/scripting/objects/WebScriptObject.cpp
  src/session/Item.cpp
  src/resources.qrc
  src/session/properties/AccelerationStructureProperties.ui
  src/session/properties/AttachmentProperties.cpp
  src/session/properties/AttachmentProperties.ui
  src/session/properties/AttributeProperties.ui
  src/session/properties/BindingProperties.cpp
  src/session/properties/BindingProperties.ui
  src/session/properties/BlockProperties.ui
  src/session/properties/BufferProperties.ui
  src/session/properties/CallProperties.cpp
  src/session/properties/CallProperties.ui
  src/session/properties/FieldProperties.ui
  src/session/properties/GeometryProperties.ui
  src/session/properties/SamplerProperties.ui
  src/session/properties/SetProperties.ui
  src/session/properties/GroupProperties.ui
  src/session/properties/InstanceProperties.ui
  src/session/properties/ProgramProperties.ui
  src/session/properties/RecordProperties.ui
  src/session/properties/PropertiesEditor.cpp
  src/session/properties/ScriptProperties.ui
  src/session/properties/SessionProperties.cpp
  src/session/properties/SessionProperties.ui
  src/session/properties/ShaderProperties.ui
  src/session/properties/ShaderTableProperties.ui
  src/session/properties/StreamProperties.ui
  src/session/properties/TargetProperties.ui
  src/session/properties/TextureProperties.cpp
  src/session/properties/TextureProperties.ui
  src/session/SessionEditor.cpp
  src/session/SessionConversion.cpp
  src/session/SessionModel.cpp
  src/session/SessionModelCore.cpp
  src/widgets/ColorMask.cpp
  src/widgets/ColorPicker.cpp
  src/widgets/DataComboBox.cpp
  src/widgets/ExpressionEditor.cpp
  src/widgets/ExpressionLineEdit.cpp
  src/widgets/ExpressionMatrix.cpp
  src/widgets/FunctionDescription.cpp
  src/widgets/FunctionEditor.cpp
  src/widgets/ItemPropertySelector.cpp
  src/widgets/UniformEditor.h
  src/widgets/WindowWidget.cpp
  src/widgets/ReferenceComboBox.cpp)

if(WIN32)
  set(SOURCES ${SOURCES}
  src/windows/setWindowBorderTheme.cpp
  src/render/ShaderCompiler_Microsoft.cpp)
endif()

# OpenGL -------------------------
if (NOT APPLE)
   set(ENABLE_OPENGL_DEFAULT TRUE)
endif()
option(GPUPAD_ENABLE_OPENGL "Enable OpenGL" ${ENABLE_OPENGL_DEFAULT})
if (GPUPAD_ENABLE_OPENGL)
  set(SOURCES ${SOURCES}
  src/render/opengl/GLBuffer.cpp
  src/render/opengl/GLCall.cpp
  src/render/opengl/GLTextureEditorBackground.cpp
  src/render/opengl/GLTextureEditorItem.cpp
  src/render/opengl/GLProgram.cpp
  src/render/opengl/GLProgram_Reflection.cpp
  src/render/opengl/GLShader.cpp
  src/render/opengl/GLStream.cpp
  src/render/opengl/GLTarget.cpp
  src/render/opengl/GLTexture.cpp
  src/render/opengl/GLContext.cpp
  src/render/opengl/GLDevice.cpp
  src/render/opengl/GLPrintf.cpp
  src/render/opengl/GLRenderSession.cpp
  src/render/opengl/GLWindow.cpp)
endif()

# Vulkan -------------------------
find_package(Vulkan)
if (Vulkan_FOUND)
   set(ENABLE_VULKAN_DEFAULT TRUE)
endif()
option(GPUPAD_ENABLE_VULKAN "Enable Vulkan" ${ENABLE_VULKAN_DEFAULT})
if (GPUPAD_ENABLE_VULKAN)
  set(SOURCES ${SOURCES}
  src/render/vulkan/KDGpuEnums.cpp
  src/render/vulkan/VKBuffer.cpp
  src/render/vulkan/VKCall.cpp
  src/render/vulkan/VKPipeline.cpp
  src/render/vulkan/VKProgram.cpp
  src/render/vulkan/VKPrintf.cpp
  src/render/vulkan/VKShader.cpp
  src/render/vulkan/VKStream.cpp
  src/render/vulkan/VKTarget.cpp
  src/render/vulkan/VKTexture.cpp
  src/render/vulkan/VKDevice.cpp
  src/render/vulkan/VKTextureEditorBackground.cpp
  src/render/vulkan/VKTextureEditorItem.cpp
  src/render/vulkan/VKTextureEditorItem_GL.cpp
  src/render/vulkan/VKTextureEditorItem_Share.cpp
  src/render/vulkan/VKRenderSession.cpp
  src/render/vulkan/VKAccelerationStructure.cpp
  src/render/vulkan/VKGeometrySet.cpp
  src/render/vulkan/VKWindow.cpp)
  if(APPLE)
      set(SOURCES ${SOURCES} src/render/vulkan/VKWindow_MacOS.mm)
  endif()
endif()

# D3D -------------------------
if (WIN32)
   set(ENABLE_D3D_DEFAULT TRUE)
endif()
option(GPUPAD_ENABLE_D3D "Enable D3D12" ${ENABLE_D3D_DEFAULT})
if (GPUPAD_ENABLE_D3D)
  set(SOURCES ${SOURCES}
  src/render/direct3d/D3DAccelerationStructure.cpp
  src/render/direct3d/D3DGeometrySet.cpp
  src/render/direct3d/D3DBuffer.cpp
  src/render/direct3d/D3DCall.cpp
  src/render/direct3d/D3DEnums.cpp
  src/render/direct3d/D3DFrameResources.cpp
  src/render/direct3d/D3DPipeline.cpp
  src/render/direct3d/D3DPipeline_Raytrace.cpp
  src/render/direct3d/D3DProgram.cpp
  src/render/direct3d/D3DPrintf.cpp
  src/render/direct3d/D3DShader.cpp
  src/render/direct3d/D3DShader_Reflection.cpp
  src/render/direct3d/D3DStream.cpp
  src/render/direct3d/D3DTarget.cpp
  src/render/direct3d/D3DTexture.cpp
  src/render/direct3d/D3DTexture_updateMipmaps.cpp
  src/render/direct3d/D3DDevice.cpp
  src/render/direct3d/D3DRenderSession.cpp
  libs/d3d12/RenderTargetHelper.cpp)
endif()

# header files -------------------------
file(GLOB_RECURSE HEADERS include src/*.h)

source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} FILES ${SOURCES} ${HEADERS})

# build options -------------------------
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(APPLE)
    set(CMAKE_OBJCXX_STANDARD 20)
    set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
endif()

if (MSVC)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
    add_compile_options(/W3 /MP)
    add_compile_options($<$<CONFIG:Release>:/GL>)
    add_compile_options($<$<CONFIG:Release>:/GR->)
    add_link_options($<$<CONFIG:Release>:/LTCG>)
    
    set(HEADERS ${HEADERS} ${CMAKE_CURRENT_BINARY_DIR}/resources.rc src/qt6.natvis)
    
    # build binaries in bin directory
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_DEBUG ${CMAKE_BINARY_DIR}/Debug/bin)
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY_DEBUG ${CMAKE_BINARY_DIR}/Debug/bin)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_DEBUG ${CMAKE_BINARY_DIR}/Debug/bin)
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_RELEASE ${CMAKE_BINARY_DIR}/Release/bin)
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY_RELEASE ${CMAKE_BINARY_DIR}/Release/bin)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE ${CMAKE_BINARY_DIR}/Release/bin)
    
    # make GPUpad the startup project
    set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT ${PROJECT_NAME})
else()
    add_compile_options(-Wall)
    add_compile_options($<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:CXX>>:-fno-rtti>)

    # use mold linker when available
    find_program(MOLD_PATH NAMES mold)
    if(MOLD_PATH)
        message(NOTICE "Using mold linker")
        add_link_options(-fuse-ld=mold)
    endif()

    # use ccache when available
    find_program(CCACHE_PATH NAMES ccache)
    if(CCACHE_PATH)
        message(NOTICE "Using ccache")
        set(CMAKE_C_COMPILER_LAUNCHER "ccache")
        set(CMAKE_CXX_COMPILER_LAUNCHER "ccache")
    endif()
endif()

find_package(Qt6 REQUIRED COMPONENTS Core)
if(Qt6_VERSION VERSION_GREATER_EQUAL 6.3)
    qt_standard_project_setup()
else()
    set_property(GLOBAL PROPERTY USE_FOLDERS ON)
    set(CMAKE_AUTOMOC ON)
    set(CMAKE_AUTOUIC ON)
    include(GNUInstallDirs)
endif()
set(CMAKE_AUTORCC ON)

option(GPUPAD_UNITY_BUILD "Unity Build GPUpad" OFF)
if (GPUPAD_UNITY_BUILD)
    set(CMAKE_UNITY_BUILD TRUE)
endif()

qt_add_executable(${PROJECT_NAME} ${SOURCES} ${HEADERS})
set_target_properties(${PROJECT_NAME} PROPERTIES
    WIN32_EXECUTABLE TRUE
    MACOSX_BUNDLE TRUE
)

if (WIN32 AND GPUPAD_UNITY_BUILD)
    set_target_properties(${PROJECT_NAME} PROPERTIES UNITY_BUILD_CODE_BEFORE_INCLUDE [[
#if !defined(NOMINMAX)
#define NOMINMAX
#endif
    ]])
endif()

target_include_directories(${PROJECT_NAME} PRIVATE src libs)

target_compile_definitions(${PROJECT_NAME} PRIVATE 
    -DQT_NO_CAST_TO_ASCII
    #-DQT_NO_CAST_FROM_ASCII
    -DQT_NO_URL_CAST_FROM_STRING
    -DQT_NO_CAST_FROM_BYTEARRAY
    -DQT_NO_SIGNALS_SLOTS_KEYWORDS
    -DQT_USE_QSTRINGBUILDER
    -DQT_NO_NARROWING_CONVERSIONS_IN_CONNECT
    #-DQT_STRICT_ITERATORS
    -DQT_NO_KEYWORDS
    -DQT_DISABLE_DEPRECATED_BEFORE=0x060500
    -DQT_NO_FOREACH)

set(CMAKE_AUTOMOC OFF)
set(CMAKE_AUTOUIC OFF)
set(CMAKE_AUTORCC OFF)
# Keep dependency tests disabled independently of GPUpad's BUILD_TESTING option.
set(BUILD_TESTING OFF)
set(CMAKE_SHARED_LIBRARY_PREFIX "")

# Native library assets use this header in both build and install trees.
file(GENERATE OUTPUT "$<TARGET_FILE_DIR:${PROJECT_NAME}>/include/dllreflect.h"
    INPUT "${CMAKE_CURRENT_SOURCE_DIR}/libs/dllreflect/include/dllreflect.h")
install(FILES libs/dllreflect/include/dllreflect.h DESTINATION include COMPONENT Application)

# Prevent unconditional installation of development files
install(CODE [[
if(POLICY CMP0219)
    cmake_policy(SET CMP0219 NEW)
endif()
cmake_path(CONVERT "${CMAKE_INSTALL_PREFIX}" TO_CMAKE_PATH_LIST CMAKE_INSTALL_PREFIX NORMALIZE)

macro(file)
    set(_install_blocked FALSE)
    if("${ARGV0}" STREQUAL "INSTALL")
        set(_install_args ${ARGV})
        list(FIND _install_args "DESTINATION" _destination_index)
        if(NOT _destination_index EQUAL -1)
            math(EXPR _destination_index "${_destination_index} + 1")
            list(GET _install_args ${_destination_index} _destination)
            cmake_path(NORMAL_PATH _destination)
            cmake_path(RELATIVE_PATH _destination
                BASE_DIRECTORY "${CMAKE_INSTALL_PREFIX}"
                OUTPUT_VARIABLE _relative_destination)
            string(TOLOWER "${_relative_destination}" _relative_destination)

            if(_relative_destination MATCHES "^(include|lib|share/cmake)(/|$)|^share/directx")
                set(_install_blocked TRUE)
            endif()
        endif()
    endif()

    if(NOT _install_blocked)
        _file(${ARGV})
    endif()
endmacro()
]] COMPONENT Application)

# build options of third party libraries ------------------
if (MSVC)
    add_compile_options(
        /wd4005 # macro redefinition
        /wd4701 # potentially uninitialized local variable '...' used
        /wd4244 # conversion from 'int64_t' to 'int', possible loss of data
        /wd4267 # conversion from 'size_t' to 'int', possible loss of data
    )
endif()

option(GPUPAD_BUILD_SHARED "Dynamically Link Shared Libraries" OFF)
set(BUILD_SHARED_LIBS ${GPUPAD_BUILD_SHARED})
if (NOT GPUPAD_BUILD_SHARED)
    set(GPUPAD_BUILD_STATIC TRUE)
else()
    set(GPUPAD_BUILD_STATIC FALSE)
endif()

option(GPUPAD_UNITY_BUILD_LIBRARIES "Unity Build Libraries" OFF)
if (GPUPAD_UNITY_BUILD_LIBRARIES)
    set(CMAKE_UNITY_BUILD TRUE)
else()
    set(CMAKE_UNITY_BUILD FALSE)
endif()

# Qt6 -------------------------
find_package(Qt6 REQUIRED COMPONENTS Widgets Qml Network)
target_link_libraries(${PROJECT_NAME} PRIVATE
    Qt6::Widgets Qt6::Qml Qt6::Network)

# miniz -------------------------
set(GPUPAD_MINIZ_GIT_REPOSITORY
    "https://github.com/richgel999/miniz.git" CACHE STRING
    "miniz Git repository")
set(GPUPAD_MINIZ_GIT_REVISION
    "77d0dce8627735138c51770d1799a1ef48f2117d" CACHE STRING
    "miniz Git revision")
FetchSparse(miniz
    GIT_REPOSITORY ${GPUPAD_MINIZ_GIT_REPOSITORY}
    GIT_TAG ${GPUPAD_MINIZ_GIT_REVISION}
    CACHE_OPTIONS
        BUILD_EXAMPLES:BOOL=OFF
        BUILD_TESTS:BOOL=OFF
        INSTALL_PROJECT:BOOL=OFF
    SPARSE_EXCLUDE
        .github
        examples
        tests
)
target_link_libraries(${PROJECT_NAME} PRIVATE miniz)

# nlohmann JSON -------------------------
set(GPUPAD_NLOHMANN_JSON_GIT_REPOSITORY
    "https://github.com/nlohmann/json.git" CACHE STRING
    "nlohmann_json Git repository")
set(GPUPAD_NLOHMANN_JSON_GIT_REVISION
    "55f93686c01528224f448c19128836e7df245f72" CACHE STRING
    "nlohmann_json Git revision")
FetchSparse(nlohmann_json
    FIND_PACKAGE ${GPUPAD_NLOHMANN_JSON_FIND_PACKAGE}
    GIT_REPOSITORY ${GPUPAD_NLOHMANN_JSON_GIT_REPOSITORY}
    GIT_TAG ${GPUPAD_NLOHMANN_JSON_GIT_REVISION}
    CACHE_OPTIONS
        JSON_BuildTests:BOOL=OFF
    SPARSE_EXCLUDE
        .github
        benchmarks
        docs
        tests
        tools
)
target_link_libraries(${PROJECT_NAME} PRIVATE nlohmann_json::nlohmann_json)

# KTX -------------------------
set(PROJECT_VERSION "0.0.0")
set(CMAKE_FOLDER KTX)
set(GPUPAD_KTX_GIT_REPOSITORY "https://github.com/KhronosGroup/KTX-Software.git" CACHE STRING "KTX-Software Git repository")
set(GPUPAD_KTX_GIT_REVISION "26cddc8d99386eb4120b8416956d54661fef15c5" CACHE STRING "KTX-Software Git revision")
FetchSparse(KTXSoftware
    GIT_REPOSITORY ${GPUPAD_KTX_GIT_REPOSITORY}
    GIT_TAG ${GPUPAD_KTX_GIT_REVISION}
    SOURCE_SUBDIR lib
    CACHE_OPTIONS
        LIBKTX_FEATURE_ETC_UNPACK:BOOL=OFF
        LIBKTX_VERSION_READ_ONLY:BOOL=OFF
        KTX_GIT_VERSION_FULL:STRING=v0.0.0-noversion
    SPARSE_EXCLUDE
        tests
        external/basis_universal/bin
        external/basis_universal/test_files
        external/basis_universal/python
        external/basis_universal/shader_deblocking
        external/basis_universal/webgl
        external/astc-encoder/Test
)
target_link_libraries(${PROJECT_NAME} PRIVATE ktx)

# TODO: unity build does not work yet
set_target_properties(basisu_encoder PROPERTIES UNITY_BUILD OFF)
set_target_properties(ktx PROPERTIES UNITY_BUILD OFF)

# DirectXTex -------------------------
set(CMAKE_FOLDER DirectXTex)
if (NOT MSVC)
    include_directories(libs/WindowsSDK)

    set(GPUPAD_DIRECTXMATH_GIT_REPOSITORY "https://github.com/microsoft/DirectXMath.git" CACHE STRING "DirectXMath Git repository")
    set(GPUPAD_DIRECTXMATH_GIT_REVISION "5618277fa077ab65c60bb677c0275bbccd95914d" CACHE STRING "DirectXMath Git revision")
    FetchSparse(DirectXMath
        GIT_REPOSITORY ${GPUPAD_DIRECTXMATH_GIT_REPOSITORY}
        GIT_TAG ${GPUPAD_DIRECTXMATH_GIT_REVISION}
        CACHE_OPTIONS
            BUILD_XDSP:BOOL=OFF
            BUILD_SHMATH:BOOL=OFF
        SPARSE_EXCLUDE
            Tests
            XDSP
            SHMath
    )
    if (NOT TARGET Microsoft::DirectXMath)
        add_library(Microsoft::DirectXMath ALIAS DirectXMath)
    endif()

    set(GPUPAD_DIRECTX_HEADERS_GIT_REPOSITORY "https://github.com/microsoft/DirectX-Headers.git" CACHE STRING "DirectX-Headers Git repository")
    set(GPUPAD_DIRECTX_HEADERS_GIT_REVISION "5c0f4bace522a37fda02421a97ccaa8a0d6a739a" CACHE STRING "DirectX-Headers Git revision")
    FetchSparse(DirectX-Headers
        GIT_REPOSITORY ${GPUPAD_DIRECTX_HEADERS_GIT_REPOSITORY}
        GIT_TAG ${GPUPAD_DIRECTX_HEADERS_GIT_REVISION}
        CACHE_OPTIONS
            DXHEADERS_BUILD_TEST:BOOL=OFF
            DXHEADERS_INSTALL:BOOL=ON
            DXHEADERS_BUILD_GOOGLE_TEST:BOOL=OFF
        SPARSE_EXCLUDE
            googletest
            test
    )

    # DirectXTex requires find_package(CONFIG)
    set(DIRECTXTEX_DEPENDENCY_CONFIG_DIR
        "${CMAKE_CURRENT_BINARY_DIR}/directxtex-dependencies")
    file(MAKE_DIRECTORY "${DIRECTXTEX_DEPENDENCY_CONFIG_DIR}")
    file(WRITE "${DIRECTXTEX_DEPENDENCY_CONFIG_DIR}/directxmath-config.cmake"
        "set(directxmath_FOUND TRUE)\n")
    file(WRITE "${DIRECTXTEX_DEPENDENCY_CONFIG_DIR}/directx-headers-config.cmake"
        "set(directx-headers_FOUND TRUE)\n")
    set(SAVED_PREFIX_PATH "${CMAKE_PREFIX_PATH}")
    list(PREPEND CMAKE_PREFIX_PATH "${DIRECTXTEX_DEPENDENCY_CONFIG_DIR}")
endif()

set(GPUPAD_DIRECTXTEX_GIT_REPOSITORY "https://github.com/microsoft/DirectXTex.git" CACHE STRING "DirectXTex Git repository")
set(GPUPAD_DIRECTXTEX_GIT_REVISION "4feb3e11a020f35b796fc769a74216a555d4f5ef" CACHE STRING "DirectXTex Git revision")
FetchSparse(DirectXTex
    GIT_REPOSITORY ${GPUPAD_DIRECTXTEX_GIT_REPOSITORY}
    GIT_TAG ${GPUPAD_DIRECTXTEX_GIT_REVISION}
    CACHE_OPTIONS
        BUILD_TOOLS:BOOL=OFF
        BUILD_SAMPLE:BOOL=OFF
        BUILD_DX11:BOOL=OFF
        BUILD_DX12:BOOL=OFF
        BC_USE_OPENMP:BOOL=OFF
        BUILD_SHARED_LIBS:BOOL=${GPUPAD_BUILD_SHARED}
    SPARSE_EXCLUDE
        .azuredevops
        .github
        .nuget
        Auxiliary
        DDSTextureLoader
        DDSView
        ScreenGrab
        Texassemble
        Texconv
        Texdiag
        WICTextureLoader
)
target_link_libraries(${PROJECT_NAME} PRIVATE DirectXTex)

if (NOT MSVC)
    set(CMAKE_PREFIX_PATH "${SAVED_PREFIX_PATH}")
    unset(SAVED_PREFIX_PATH)
endif()

# SPIRV-Reflect -------------------------
set(CMAKE_FOLDER spirv-reflect)
option(GPUPAD_SPIRV_REFLECT_FIND_PACKAGE "Find spirv-reflect package" ON)
set(GPUPAD_SPIRV_REFLECT_GIT_REPOSITORY "https://github.com/KhronosGroup/SPIRV-Reflect.git" CACHE STRING "spirv-reflect Git repository")
set(GPUPAD_SPIRV_REFLECT_GIT_REVISION "c90b7b781cdcff63cf1b409ffc7ca0a714e0425e" CACHE STRING "spirv-reflect Git revision")
FetchSparse(spirv-reflect
    GIT_REPOSITORY ${GPUPAD_SPIRV_REFLECT_GIT_REPOSITORY}
    GIT_TAG ${GPUPAD_SPIRV_REFLECT_GIT_REVISION}
    CACHE_OPTIONS
        SPIRV_REFLECT_EXECUTABLE:BOOL=OFF
        SPIRV_REFLECT_INSTALL:BOOL=OFF
        SPIRV_REFLECT_STATIC_LIB:BOOL=ON
    SPARSE_EXCLUDE
        tests
        examples
)
target_link_libraries(${PROJECT_NAME} PRIVATE spirv-reflect-static)

# OpenGL -------------------------
if (GPUPAD_ENABLE_OPENGL)
    target_compile_definitions(${PROJECT_NAME} PRIVATE OPENGL_ENABLED)
    find_package(Qt6 REQUIRED COMPONENTS OpenGL)
    target_link_libraries(${PROJECT_NAME} PRIVATE Qt6::OpenGL)

    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_link_libraries(${PROJECT_NAME} PRIVATE GL)
    elseif(WIN32)
        target_link_libraries(${PROJECT_NAME} PRIVATE opengl32)
    elseif(APPLE)
        find_package(OpenGL REQUIRED)
        target_include_directories(${PROJECT_NAME} PRIVATE ${OPENGL_INCLUDE_DIR})
        target_link_libraries(${PROJECT_NAME} PRIVATE ${OPENGL_LIBRARIES})
    endif()
endif()

# KDGpu -------------------------
if (GPUPAD_ENABLE_VULKAN)
    target_compile_definitions(${PROJECT_NAME} PRIVATE VULKAN_ENABLED)
    set(CMAKE_FOLDER KDGpu)

    option(GPUPAD_VMA_FIND_PACKAGE "Find vulkan-memory-allocator package" ON)
    set(GPUPAD_VMA_GIT_REPOSITORY "https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator.git" CACHE STRING "vulkan-memory-allocator Git repository")
    set(GPUPAD_VMA_GIT_REVISION "3aa921224c154a0d2c43912bc88e1c42ce1f7607" CACHE STRING "vulkan-memory-allocator Git revision")
    FetchSparse(vulkan-memory-allocator
        FIND_PACKAGE ${GPUPAD_VMA_FIND_PACKAGE}
        GIT_REPOSITORY ${GPUPAD_VMA_GIT_REPOSITORY}
        GIT_TAG ${GPUPAD_VMA_GIT_REVISION}
        CACHE_OPTIONS
            VMA_ENABLE_INSTALL:BOOL=ON
        SPARSE_EXCLUDE
            docs
    )
    add_library(vulkan-memory-allocator::vulkan-memory-allocator ALIAS VulkanMemoryAllocator)

    option(GPUPAD_SPDLOG_FIND_PACKAGE "Find spdlog package" ON)
    set(GPUPAD_SPDLOG_GIT_REPOSITORY "https://github.com/gabime/spdlog.git" CACHE STRING "spdlog Git repository")
    set(GPUPAD_SPDLOG_GIT_REVISION "f544fce006850a58063277068948dcda5681a27c" CACHE STRING "spdlog Git revision")
    FetchSparse(spdlog
        FIND_PACKAGE ${GPUPAD_SPDLOG_FIND_PACKAGE}
        GIT_REPOSITORY ${GPUPAD_SPDLOG_GIT_REPOSITORY}
        GIT_TAG ${GPUPAD_SPDLOG_GIT_REVISION}
        CACHE_OPTIONS
            SPDLOG_INSTALL:BOOL=ON
            SPDLOG_BUILD_EXAMPLE:BOOL=OFF
            SPDLOG_BUILD_TESTS:BOOL=OFF
            SPDLOG_BUILD_BENCH:BOOL=OFF
            SPDLOG_FMT_EXTERNAL:BOOL=OFF
        SPARSE_EXCLUDE
            tests
    )

    include(FeatureSummary)
    add_subdirectory(libs/KDGpu/src/KDGpu EXCLUDE_FROM_ALL)
    if(DEFINED spdlog_SOURCE_DIR)
        target_include_directories(KDGpu PUBLIC "$<BUILD_INTERFACE:${spdlog_SOURCE_DIR}/include/spdlog>")
    endif()
    target_link_libraries(${PROJECT_NAME} PRIVATE KDGpu spdlog::spdlog)
    if(APPLE)
        target_link_libraries(${PROJECT_NAME} PRIVATE
            "-framework AppKit"
            "-framework QuartzCore")
    endif()

    # added for fallback in VKWindow to allow building on Ubuntu 22.04
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND Qt6_VERSION VERSION_LESS "6.5.0")
        target_include_directories(${PROJECT_NAME} PRIVATE
            "/usr/include/${CMAKE_LIBRARY_ARCHITECTURE}/qt6/QtGui/${Qt6_VERSION}/QtGui")
    endif()
endif()

# D3D -------------------------
if (GPUPAD_ENABLE_D3D)
    target_compile_definitions(${PROJECT_NAME} PRIVATE D3D_ENABLED)
    target_link_libraries(${PROJECT_NAME} PRIVATE 
        d3d11
        dxgi)
endif()

# DXC -------------------------
if (WIN32)
    target_link_libraries(${PROJECT_NAME} PRIVATE d3dcompiler)

    find_package(directx-dxc CONFIG)
    option(GPUPAD_ENABLE_DXC "Enable DXC" ${directx-dxc_FOUND})
    if(GPUPAD_ENABLE_DXC)
        target_compile_definitions(${PROJECT_NAME} PRIVATE DXC_ENABLED)
        target_link_libraries(${PROJECT_NAME} PRIVATE 
            Microsoft::DirectXShaderCompiler)      
    endif()
endif()

# QtMultimedia -------------------------
if(Qt6_VERSION VERSION_GREATER_EQUAL 6.8)
    find_package(Qt6Multimedia CONFIG)
endif()
option(GPUPAD_ENABLE_MULTIMEDIA "Enable Multimedia" ${Qt6Multimedia_FOUND})
if(GPUPAD_ENABLE_MULTIMEDIA)
    target_compile_definitions(${PROJECT_NAME} PRIVATE MULTIMEDIA_ENABLED)
    target_link_libraries(${PROJECT_NAME} PRIVATE Qt6::Multimedia)

    set(CMAKE_FOLDER kissfft)
    set(GPUPAD_KISSFFT_GIT_REPOSITORY
        "https://github.com/mborgerding/kissfft.git" CACHE STRING "kissfft Git repository")
    set(GPUPAD_KISSFFT_GIT_REVISION
        "8f47a67f595a6641c566087bf5277034be64f24d" CACHE STRING "kissfft Git revision")
    FetchSparse(kissfft
        GIT_REPOSITORY ${GPUPAD_KISSFFT_GIT_REPOSITORY}
        GIT_TAG ${GPUPAD_KISSFFT_GIT_REVISION}
        CACHE_OPTIONS
            KISSFFT_DATATYPE:STRING=float
            KISSFFT_OPENMP:BOOL=OFF
            KISSFFT_PKGCONFIG:BOOL=OFF
            KISSFFT_STATIC:BOOL=${GPUPAD_BUILD_STATIC}
            KISSFFT_TEST:BOOL=OFF
            KISSFFT_TOOLS:BOOL=OFF
        SPARSE_EXCLUDE
            .github
            test
            tools
    )
    target_link_libraries(${PROJECT_NAME} PRIVATE kissfft)
endif()

# Qt6Quick -------------------------
find_package(Qt6Quick CONFIG)
find_package(Qt6QuickWidgets CONFIG)
option(GPUPAD_ENABLE_QMLVIEW "Enable QML-View" ${Qt6QuickWidgets_FOUND})
if(GPUPAD_ENABLE_QMLVIEW)
    target_compile_definitions(${PROJECT_NAME} PRIVATE QMLVIEW_ENABLED)
    target_link_libraries(${PROJECT_NAME} PRIVATE Qt6::Quick Qt6::QuickWidgets)

    find_package(Qt6QuickControls2 CONFIG)
    if(Qt6QuickControls2_FOUND)
        target_link_libraries(${PROJECT_NAME} PRIVATE Qt6::QuickControls2)
    endif()
endif()

# SPIRV-Tools, glslang, SPIRV-Cross -------------------------
option(GPUPAD_ENABLE_GLSLANG "Enable glslang" ${ENABLE_VULKAN_DEFAULT})
if (GPUPAD_ENABLE_GLSLANG)
    target_compile_definitions(${PROJECT_NAME} PRIVATE GLSLANG_ENABLED)
    set(CMAKE_FOLDER glslang)

    # SPIRV-Headers
    option(GPUPAD_SPIRV_HEADERS_FIND_PACKAGE "Find spirv-headers package" ON)
    set(GPUPAD_SPIRV_HEADERS_GIT_REPOSITORY "https://github.com/KhronosGroup/SPIRV-Headers.git" CACHE STRING "spirv-headers Git repository")
    set(GPUPAD_SPIRV_HEADERS_GIT_REVISION "c63848ecf2200425511319fd8bf2c17b751e501e" CACHE STRING "spirv-headers Git revision")
    FetchSparse(spirv-headers
        FIND_PACKAGE ${GPUPAD_SPIRV_HEADERS_FIND_PACKAGE} SPIRV-Headers
        GIT_REPOSITORY ${GPUPAD_SPIRV_HEADERS_GIT_REPOSITORY}
        GIT_TAG ${GPUPAD_SPIRV_HEADERS_GIT_REVISION}
        CACHE_OPTIONS
            SPIRV_HEADERS_ENABLE_TESTS:BOOL=OFF
            SPIRV_HEADERS_ENABLE_INSTALL:BOOL=OFF
    )
    FetchContent_GetProperties(SPIRV-Headers SOURCE_DIR GPUPAD_SPIRV_HEADERS_SOURCE_DIR)

    # SPIRV-Tools
    option(GPUPAD_SPIRV_TOOLS_FIND_PACKAGE "Find spirv-tools package" ON)
    set(GPUPAD_SPIRV_TOOLS_GIT_REPOSITORY "https://github.com/KhronosGroup/SPIRV-Tools.git" CACHE STRING "spirv-tools Git repository")
    set(GPUPAD_SPIRV_TOOLS_GIT_REVISION "ee4f6beddb14cf6e9259288b86625405b4cdc4e1" CACHE STRING "spirv-tools Git revision")
    FetchSparse(spirv-tools
        FIND_PACKAGE ${GPUPAD_SPIRV_TOOLS_FIND_PACKAGE} SPIRV-Tools
        GIT_REPOSITORY ${GPUPAD_SPIRV_TOOLS_GIT_REPOSITORY}
        GIT_TAG ${GPUPAD_SPIRV_TOOLS_GIT_REVISION}
        CACHE_OPTIONS
            SPIRV-Headers_SOURCE_DIR:PATH=${GPUPAD_SPIRV_HEADERS_SOURCE_DIR}
            SKIP_SPIRV_TOOLS_INSTALL:BOOL=OFF
            SPIRV_SKIP_EXECUTABLES:BOOL=ON
            SPIRV_SKIP_TESTS:BOOL=ON
            SPIRV_WERROR:BOOL=OFF
            SPIRV_TOOLS_USE_MIMALLOC:BOOL=OFF
            SPIRV_TOOLS_BUILD_STATIC:BOOL=${GPUPAD_BUILD_STATIC}
    )
    if(NOT TARGET SPIRV-Tools-opt)
        find_package(SPIRV-Tools-opt REQUIRED)
        target_link_libraries(${PROJECT_NAME} PRIVATE SPIRV-Tools-opt)
    endif()

    # TODO: linking static because of LiveTraverser
    set(BUILD_SHARED_LIBS OFF)
    option(GPUPAD_GLSLANG_FIND_PACKAGE "Find glslang package" ON)
    set(GPUPAD_GLSLANG_GIT_REPOSITORY "https://github.com/KhronosGroup/glslang.git" CACHE STRING "glslang Git repository")
    set(GPUPAD_GLSLANG_GIT_REVISION "7801882058ce876e7708f941f0825a58eb94351a" CACHE STRING "glslang Git revision")
    FetchSparse(glslang
        FIND_PACKAGE ${GPUPAD_GLSLANG_FIND_PACKAGE}
        GIT_REPOSITORY ${GPUPAD_GLSLANG_GIT_REPOSITORY}
        GIT_TAG ${GPUPAD_GLSLANG_GIT_REVISION}
        CACHE_OPTIONS
            GLSLANG_TESTS:BOOL=OFF
            GLSLANG_ENABLE_INSTALL:BOOL=ON
            ENABLE_GLSLANG_BINARIES:BOOL=OFF
            ENABLE_GLSLANG_JS:BOOL=OFF
            ENABLE_OPT:BOOL=ON
            ENABLE_EXCEPTIONS:BOOL=ON
        SPARSE_EXCLUDE
            Test
    )
    target_link_libraries(${PROJECT_NAME} PRIVATE glslang::glslang
        glslang::glslang-default-resource-limits glslang::SPIRV)
    set(BUILD_SHARED_LIBS ${GPUPAD_BUILD_SHARED})

    # SPIRV-Cross
    set(CMAKE_FOLDER spirv-cross)
    option(GPUPAD_SPIRV_CROSS_FIND_PACKAGE "Find spirv-cross package" ON)
    set(GPUPAD_SPIRV_CROSS_GIT_REPOSITORY "https://github.com/KhronosGroup/SPIRV-Cross.git" CACHE STRING "spirv-cross Git repository")
    set(GPUPAD_SPIRV_CROSS_GIT_REVISION "146679ff8255a6068518685599d7fb8761d1b570" CACHE STRING "spirv-cross Git revision")
    FetchSparse(spirv-cross
        FIND_PACKAGE ${GPUPAD_SPIRV_CROSS_FIND_PACKAGE}
        GIT_REPOSITORY ${GPUPAD_SPIRV_CROSS_GIT_REPOSITORY}
        GIT_TAG ${GPUPAD_SPIRV_CROSS_GIT_REVISION}
        CACHE_OPTIONS
            SPIRV_CROSS_CLI:BOOL=OFF
            SPIRV_CROSS_SHARED:BOOL=OFF
            SPIRV_CROSS_STATIC:BOOL=ON
            SPIRV_CROSS_ENABLE_TESTS:BOOL=OFF
            SPIRV_CROSS_SKIP_INSTALL:BOOL=ON
            SPIRV_CROSS_ENABLE_CPP:BOOL=OFF
            SPIRV_CROSS_ENABLE_MSL:BOOL=OFF
            SPIRV_CROSS_ENABLE_C_API:BOOL=OFF
            SPIRV_CROSS_ENABLE_UTIL:BOOL=OFF
        SPARSE_EXCLUDE
            reference
            shaders*
    )
    target_link_libraries(${PROJECT_NAME} PRIVATE
        spirv-cross-core
        spirv-cross-glsl
        spirv-cross-hlsl
        spirv-cross-reflect
    )

    # TODO: unity build does not work yet
    foreach(TARGET IN LISTS 
            SPIRV-Tools-shared
            SPIRV-Tools-static
            SPIRV-Tools-opt
            SPIRV-Tools-reduce
            glslang)
        if(TARGET ${TARGET})
            set_target_properties(${TARGET} PROPERTIES UNITY_BUILD OFF)
        endif()
    endforeach()
endif()

# OpenImageIO -------------------------
find_package(OpenImageIO QUIET)
if (OpenImageIO_FOUND)
    set(ENABLE_OPENIMEAGEIO_DEFAULT TRUE)
endif()
option(GPUPAD_ENABLE_OPENIMEAGEIO "Enable OpenImageIO" ${ENABLE_OPENIMEAGEIO_DEFAULT})
if (GPUPAD_ENABLE_OPENIMEAGEIO)
    target_compile_definitions(${PROJECT_NAME} PRIVATE OPENIMAGEIO_ENABLED)
    target_link_libraries(${PROJECT_NAME} PRIVATE OpenImageIO::OpenImageIO)
endif()

# Slang -------------------------
find_package(Slang QUIET)
if (Slang_FOUND)
    set(ENABLE_SLANG_DEFAULT TRUE)
endif()
option(GPUPAD_ENABLE_SLANG "Enable Slang" ${ENABLE_SLANG_DEFAULT})
if (GPUPAD_ENABLE_SLANG)
    target_compile_definitions(${PROJECT_NAME} PRIVATE SLANG_ENABLED)
    target_link_libraries(${PROJECT_NAME} PRIVATE Slang::Slang)

    # Slang loads this SPIR-V optimization backend dynamically, so ordinary
    # runtime dependency deployment cannot discover it.
    if(WIN32)
        set(Slang_GLSLANG_DLL "${Slang_GLSLANG_DLL_RELEASE}")
        if(Slang_GLSLANG_DLL_DEBUG)
            set(Slang_GLSLANG_DLL
                "$<IF:$<CONFIG:Debug>,${Slang_GLSLANG_DLL_DEBUG},${Slang_GLSLANG_DLL_RELEASE}>")
        endif()
        if(Slang_GLSLANG_DLL)
            add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${Slang_GLSLANG_DLL}"
                    "$<TARGET_FILE_DIR:${PROJECT_NAME}>"
                VERBATIM)
        endif()
        if(Slang_GLSLANG_DLL_RELEASE)
            install(FILES "${Slang_GLSLANG_DLL_RELEASE}"
                DESTINATION ${CMAKE_INSTALL_BINDIR}
                CONFIGURATIONS Release)
        endif()
        if(Slang_GLSLANG_DLL_DEBUG)
            install(FILES "${Slang_GLSLANG_DLL_DEBUG}"
                DESTINATION ${CMAKE_INSTALL_BINDIR}
                CONFIGURATIONS Debug)
        endif()
    endif()
endif()

# tests -------------------------
unset(BUILD_TESTING)
include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

# install -------------------------
set(DOC_FILES LICENSE CHANGELOG.md THIRD-PARTY.md
  docs/assets.md
  docs/mcp.md
  docs/headless.md
  docs/scripting-reference.md
  docs/session-reference.md
)
set(CMAKE_INSTALL_DEFAULT_COMPONENT_NAME Application)

if(NOT CMAKE_SYSTEM_NAME MATCHES "Windows")
    install(TARGETS ${PROJECT_NAME} DESTINATION "bin")
    install(FILES extra/bin/gpupad-headless DESTINATION "bin")
    install(FILES ${DOC_FILES} DESTINATION "share/gpupad")
    install(DIRECTORY extra/share DESTINATION .)
    install(DIRECTORY extra/themes DESTINATION "share/gpupad" COMPONENT Themes)
    install(DIRECTORY extra/actions DESTINATION "share/gpupad" COMPONENT Actions)
    install(DIRECTORY extra/libs DESTINATION "share/gpupad" COMPONENT Actions)
    install(DIRECTORY extra/qml DESTINATION "share/gpupad" COMPONENT Actions)

else()
    install(TARGETS ${PROJECT_NAME} DESTINATION "bin")
    install(FILES extra/bin/gpupad-headless.cmd DESTINATION "bin")
    install(FILES ${DOC_FILES} DESTINATION .)
    install(DIRECTORY extra/themes DESTINATION . COMPONENT Themes)
    install(DIRECTORY extra/actions DESTINATION . COMPONENT Actions)
    install(DIRECTORY extra/libs DESTINATION . COMPONENT Actions)
    install(DIRECTORY extra/qml DESTINATION . COMPONENT Actions)

    # install Qt dependencies
    set(DEPLOY_TOOL_OPTIONS "--qmldir ${CMAKE_CURRENT_SOURCE_DIR}/extra/qml")
    set(DEPLOY_TOOL_OPTIONS ${DEPLOY_TOOL_OPTIONS} --no-opengl-sw --no-system-d3d-compiler --no-system-dxc-compiler)
    qt_generate_deploy_app_script(
        TARGET ${PROJECT_NAME}
        OUTPUT_SCRIPT deploy_script
        NO_TRANSLATIONS
        NO_COMPILER_RUNTIME
        DEPLOY_TOOL_OPTIONS ${DEPLOY_TOOL_OPTIONS}
    )
    install(SCRIPT ${deploy_script})

    # install other dependencies
    set(QT_BIN_DIR "${Qt6_DIR}/../../../bin")
    install(TARGETS ${PROJECT_NAME} RUNTIME_DEPENDENCIES
        DIRECTORIES ${QT_BIN_DIR}
        PRE_INCLUDE_REGEXES dep
        PRE_EXCLUDE_REGEXES "api-ms-" "ext-ms-"
        POST_EXCLUDE_REGEXES ".*system32/.*\\.dll"
        DESTINATION ${CMAKE_INSTALL_BINDIR}
    )
endif()

# package -------------------------
set(CPACK_PACKAGE_NAME "GPUpad")
set(CPACK_PACKAGE_DESCRIPTION "A flexible GLSL and HLSL shader editor and IDE")
set(CPACK_PACKAGE_VENDOR "Albert Kalchmair")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "GPUpad")
set(CPACK_PACKAGE_EXECUTABLES "gpupad;GPUpad")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/houmain/gpupad")
set(CPACK_PACKAGE_CONTACT ${CPACK_PACKAGE_HOMEPAGE_URL})
set(CPACK_PACKAGE_ICON "${CMAKE_SOURCE_DIR}/src/images/icon.ico")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_SOURCE_DIR}/LICENSE")
set(CPACK_STRIP_FILES TRUE)
set(CPACK_COMPONENT_APPLICATION_HIDDEN TRUE)
set(CPACK_COMPONENT_APPLICATION_REQUIRED TRUE)

# added because of KTX (which has a dev and a library component)
set(CPACK_COMPONENTS_ALL Application Themes Actions)

set(CPACK_PACKAGE_VERSION_MAJOR ${GPUPAD_VERSION_MAJOR})
set(CPACK_PACKAGE_VERSION_MINOR ${GPUPAD_VERSION_MINOR})
set(CPACK_PACKAGE_VERSION_PATCH ${GPUPAD_VERSION_PATCH})

if(CMAKE_SYSTEM_NAME MATCHES "Linux")
    set(CPACK_GENERATOR TGZ)
    
elseif(CMAKE_SYSTEM_NAME MATCHES "Windows")
    # TODO: automatically set CPACK_WIX_VERSION 4 if candle is not found
    set(CPACK_GENERATOR WIX)

    file(READ  "${CMAKE_SOURCE_DIR}/LICENSE" LICENSE_RTF)
    string(REPLACE "\n" "\\par" LICENSE_RTF "${LICENSE_RTF}")
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/LICENSE.rtf" "{\\rtf1\\ansi\\deff0\\nouicompat{\\fonttbl{\\f0\\fnil\\fcharset0 Sans Serif;}}\\fs18 ${LICENSE_RTF} }")
    set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_BINARY_DIR}/LICENSE.rtf")

    set(CPACK_WIX_UPGRADE_GUID "13B245EB-E587-444F-95AA-D1AD22C22A26")
    set(CPACK_WIX_PRODUCT_ICON "${CMAKE_SOURCE_DIR}/src/images/icon.ico")
    set(CPACK_WIX_UI_DIALOG "${CMAKE_SOURCE_DIR}/extra/wix/dialog.png")
    set(CPACK_WIX_UI_BANNER "${CMAKE_SOURCE_DIR}/extra/wix/banner.png")

elseif(CMAKE_SYSTEM_NAME MATCHES "Darwin")
    set(CPACK_GENERATOR "DragNDrop")
    set(CPACK_DMG_VOLUME_NAME "${PROJECT_NAME}")
endif()

include(CPack)
