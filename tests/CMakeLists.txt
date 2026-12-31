set(version_dir "${CMAKE_CURRENT_BINARY_DIR}/session-version")
file(MAKE_DIRECTORY "${version_dir}")
add_test(NAME session-version
    COMMAND ${CMAKE_COMMAND}
        "-DGPUPAD=$<TARGET_FILE:gpupad>"
        "-DSESSION_VERSION=${GPUPAD_VERSION_MAJOR}.${GPUPAD_VERSION_MINOR}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/session-version.cmake"
    WORKING_DIRECTORY "${version_dir}")
set_tests_properties(session-version PROPERTIES TIMEOUT 60)

set(assets_dir "${CMAKE_CURRENT_BINARY_DIR}/assets")
file(MAKE_DIRECTORY "${assets_dir}/scenes" "${assets_dir}/sessions")
add_test(NAME assets
    COMMAND $<TARGET_FILE:gpupad> --headless --strict --verbose
        "${CMAKE_CURRENT_SOURCE_DIR}/assets.js"
    WORKING_DIRECTORY "${assets_dir}")
set_tests_properties(assets PROPERTIES TIMEOUT 60)

function(add_gpupad_test renderer test success)
    set(name "${renderer}.${test}")
    set(work_dir "${CMAKE_CURRENT_BINARY_DIR}/${name}")
    file(MAKE_DIRECTORY "${work_dir}")
    add_test(NAME ${name}
        COMMAND ${CMAKE_COMMAND}
            "-DGPUPAD=$<TARGET_FILE:gpupad>"
            "-DRENDERER=${renderer}"
            "-DTEST_NAME=${test}"
            "-DSUCCESS=${success} passed"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/run.cmake"
        WORKING_DIRECTORY "${work_dir}")
    set_tests_properties(${name} PROPERTIES LABELS ${renderer} TIMEOUT 60)
    if(renderer STREQUAL "Direct3D" AND test MATCHES "^matrices-")
        set_tests_properties(${name} PROPERTIES
            SKIP_REGULAR_EXPRESSION "Flip Viewport unsupported by this device")
    endif()
endfunction()

function(add_renderer_tests renderer)
    add_gpupad_test(${renderer} libraries Libraries)
    add_gpupad_test(${renderer} transform Transform)
    add_gpupad_test(${renderer} session-libraries "Session libraries")
    add_gpupad_test(${renderer} inspector-timings Timings)
    if(GPUPAD_ENABLE_QMLVIEW)
        add_gpupad_test(${renderer} inspector-view "Inspector view")
    endif()
    add_gpupad_test(${renderer} time-control "Time control")
    if(GPUPAD_ENABLE_MULTIMEDIA)
        add_gpupad_test(${renderer} audio-frames "Audio frames")
        add_gpupad_test(${renderer} media-startup "Media startup")
    endif()
    add_gpupad_test(${renderer} history-invalid "History validation")
    add_gpupad_test(${renderer} resource-invalid "Resource validation")
    add_gpupad_test(${renderer} buffer-copy "Buffer copy")
    add_gpupad_test(${renderer} block-rows "Block rows")
    add_gpupad_test(${renderer} expressions Expressions)
    add_gpupad_test(${renderer} binding-editors "Binding editors")
    add_gpupad_test(${renderer} dynamic-groups "Dynamic groups")
    add_gpupad_test(${renderer} indexed-invalid "Index validation")
    add_gpupad_test(${renderer} cache-key "Cache key")
    add_gpupad_test(${renderer} cache-key-invalid "Cache key validation")
    add_gpupad_test(${renderer} cache-key-failures "Cache failures")
    add_gpupad_test(${renderer} cache-key-uninspected "Uninspected cache failures")
    add_gpupad_test(${renderer} conditions Conditions)
    add_gpupad_test(${renderer} conditions-invalid "Condition validation")
    add_gpupad_test(${renderer} evaluate Evaluate)
    add_gpupad_test(${renderer} evaluate-invalid "Evaluate validation")
    # The compute tests use GLSL, compiled by the OpenGL driver or glslang.
    if(renderer STREQUAL "OpenGL" OR GPUPAD_ENABLE_GLSLANG)
        add_gpupad_test(${renderer} inspector Inspector)
        add_gpupad_test(${renderer} prefetch Prefetch)
        add_gpupad_test(${renderer} iterations Iterations)
        add_gpupad_test(${renderer} indexed-draw "Indexed draw")
        add_gpupad_test(${renderer} draw-modes "Draw modes")
        add_gpupad_test(${renderer} indirect-invalid "Indirect validation")
        add_gpupad_test(${renderer} dispatch Dispatch)
        add_gpupad_test(${renderer} invalidation Invalidation)
        add_gpupad_test(${renderer} resource-layout "Resource layout")
        add_gpupad_test(${renderer} resource-accesses "Resource accesses")
        add_gpupad_test(${renderer} dispatch-invalid "Dispatch validation")
        add_gpupad_test(${renderer} mipmaps Mipmaps)
        if(GPUPAD_ENABLE_MULTIMEDIA)
            add_gpupad_test(${renderer} video-frames "Video frames")
        endif()
        add_gpupad_test(${renderer} texture-views "Texture views")
        add_gpupad_test(${renderer} texture-history "Texture history")
        add_gpupad_test(${renderer} resource-history "Resource history")
        add_gpupad_test(${renderer} texture-views-invalid "View validation")
        add_gpupad_test(${renderer} samplers Samplers)
        add_gpupad_test(${renderer} resolution Resolution)
        add_gpupad_test(${renderer} resolution-broken Resolution)
        add_gpupad_test(${renderer} binding-sets "Binding sets")
        add_gpupad_test(${renderer} uniform-blocks "Uniform blocks")
    endif()
    if(renderer STREQUAL "OpenGL")
        add_gpupad_test(OpenGL matrices-GLSL-Driver Matrices)
    endif()
    if(GPUPAD_ENABLE_GLSLANG)
        add_gpupad_test(${renderer} matrices-GLSL-glslang Matrices)
        if(NOT renderer STREQUAL "Direct3D")
            add_gpupad_test(${renderer} matrices-HLSL-glslang Matrices)
        endif()
    endif()
    if(renderer STREQUAL "Direct3D")
        add_gpupad_test(Direct3D matrices-HLSL-D3DCompiler Matrices)
    endif()
    if(GPUPAD_ENABLE_DXC AND NOT renderer STREQUAL "OpenGL")
        add_gpupad_test(${renderer} matrices-HLSL-DXC Matrices)
        add_gpupad_test(${renderer} instance-transforms "Instance transforms")
        add_gpupad_test(${renderer} instance-invalid "Instance transform validation")
        set_tests_properties(${renderer}.instance-transforms ${renderer}.instance-invalid
            PROPERTIES SKIP_REGULAR_EXPRESSION "Raytracing not available")
    endif()
    if((renderer STREQUAL "Vulkan" AND GPUPAD_ENABLE_GLSLANG) OR
       (renderer STREQUAL "Direct3D" AND GPUPAD_ENABLE_DXC))
        add_gpupad_test(${renderer} separate-samplers Samplers)
        add_gpupad_test(${renderer} resource-arrays "Resource arrays")
        add_gpupad_test(${renderer} resource-arrays-invalid "Array validation")
        add_gpupad_test(${renderer} resource-arrays-large "Resource arrays")
        if(renderer STREQUAL "Vulkan")
            set_tests_properties(Vulkan.resource-arrays Vulkan.resource-arrays-invalid
                Vulkan.resource-arrays-large PROPERTIES SKIP_REGULAR_EXPRESSION
                "Feature not supported: (Runtime descriptor arrays|Non-uniform sampled image indexing|Sampled image descriptor limit)")
        endif()
    endif()
endfunction()

if(GPUPAD_ENABLE_OPENGL)
    add_renderer_tests(OpenGL)
    add_gpupad_test(OpenGL bindless-textures "Bindless textures")
    add_gpupad_test(OpenGL bindless-textures-invalid "Bindless validation")
    set_tests_properties(OpenGL.bindless-textures OpenGL.bindless-textures-invalid
        PROPERTIES SKIP_REGULAR_EXPRESSION "extension .*GL_ARB_bindless_texture.*(not supported|unsupported)")
    # Exercise the shared renderer wait once, since this test takes ten seconds.
    add_gpupad_test(OpenGL renderer-finish "Renderer finish")
endif()
if(GPUPAD_ENABLE_VULKAN)
    add_renderer_tests(Vulkan)
    if(GPUPAD_ENABLE_GLSLANG)
        add_gpupad_test(Vulkan push-constants "Push constants")
        add_gpupad_test(Vulkan ray-records "Ray records")
        set_tests_properties(Vulkan.ray-records PROPERTIES
            SKIP_REGULAR_EXPRESSION "Raytracing not available")
    endif()
    if(GPUPAD_ENABLE_SLANG)
        add_gpupad_test(Vulkan matrices-Slang-Slang Matrices)
    endif()
    if(GPUPAD_ENABLE_DXC)
        add_gpupad_test(Vulkan hlsl-matrices "HLSL matrices")
    endif()
endif()
if(GPUPAD_ENABLE_D3D)
    add_renderer_tests(Direct3D)
    if(GPUPAD_ENABLE_GLSLANG)
        add_gpupad_test(Direct3D frame-resources "Frame resources")
        add_gpupad_test(Direct3D stencil-faces "Indexed draw")
        set_tests_properties(Direct3D.stencil-faces PROPERTIES
            SKIP_REGULAR_EXPRESSION "independent stencil references( or masks)? unsupported")
    endif()
    if(GPUPAD_ENABLE_DXC)
        add_gpupad_test(Direct3D hlsl-matrices "HLSL matrices")
        add_gpupad_test(Direct3D ray-records "Ray records")
        add_gpupad_test(Direct3D ray-constants "Ray constants")
        set_tests_properties(Direct3D.ray-records Direct3D.ray-constants PROPERTIES
            SKIP_REGULAR_EXPRESSION "Raytracing not available")
    endif()
endif()

add_executable(function-editor-test function-editor.cpp
    ../src/widgets/FunctionDescription.cpp
    ../src/widgets/FunctionEditor.cpp
    ../src/widgets/ItemPropertySelector.cpp
    ../src/widgets/UniformEditor.h
    ../src/widgets/ExpressionLineEdit.cpp)
set_target_properties(function-editor-test PROPERTIES AUTOMOC ON)
target_include_directories(function-editor-test PRIVATE ../src)
target_link_libraries(function-editor-test PRIVATE Qt6::Widgets)
add_test(NAME function-editor COMMAND function-editor-test -platform offscreen
    "${PROJECT_SOURCE_DIR}/extra/libs/transform/transform.js")
if(WIN32)
    set_tests_properties(function-editor PROPERTIES
        ENVIRONMENT "QT_PLUGIN_PATH=$<TARGET_FILE_DIR:Qt6::Core>/../plugins"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
endif()
