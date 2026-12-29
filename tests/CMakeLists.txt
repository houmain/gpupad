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
endfunction()

function(add_renderer_tests renderer)
    set(library_dir "${CMAKE_CURRENT_BINARY_DIR}/${renderer}.libraries")
    file(MAKE_DIRECTORY "${library_dir}")
    add_test(NAME ${renderer}.libraries
        COMMAND $<TARGET_FILE:gpupad> --headless --strict --verbose
            --set testRenderer "${renderer}" "${CMAKE_CURRENT_SOURCE_DIR}/libraries.js"
        WORKING_DIRECTORY "${library_dir}")
    set_tests_properties(${renderer}.libraries PROPERTIES LABELS ${renderer} TIMEOUT 60)

    add_gpupad_test(${renderer} inspector-timings Timings)
    add_gpupad_test(${renderer} buffer-copy "Buffer copy")
    add_gpupad_test(${renderer} expressions Expressions)
    add_gpupad_test(${renderer} dynamic-groups "Dynamic groups")
    add_gpupad_test(${renderer} indexed-invalid "Index validation")
    add_gpupad_test(${renderer} evaluate Evaluate)
    add_gpupad_test(${renderer} evaluate-invalid "Evaluate validation")
    # The compute tests use GLSL, compiled by the OpenGL driver or glslang.
    if(renderer STREQUAL "OpenGL" OR GPUPAD_ENABLE_GLSLANG)
        add_gpupad_test(${renderer} inspector Inspector)
        add_gpupad_test(${renderer} prefetch Prefetch)
        add_gpupad_test(${renderer} iterations Iterations)
        add_gpupad_test(${renderer} indexed-draw "Indexed draw")
        add_gpupad_test(${renderer} dispatch Dispatch)
        add_gpupad_test(${renderer} invalidation Invalidation)
        add_gpupad_test(${renderer} resource-layout "Resource layout")
        add_gpupad_test(${renderer} dispatch-invalid "Dispatch validation")
        add_gpupad_test(${renderer} mipmaps Mipmaps)
        add_gpupad_test(${renderer} texture-views "Texture views")
        add_gpupad_test(${renderer} texture-history "Texture history")
        add_gpupad_test(${renderer} texture-views-invalid "View validation")
        add_gpupad_test(${renderer} samplers Samplers)
        add_gpupad_test(${renderer} resolution Resolution)
        add_gpupad_test(${renderer} resolution-broken Resolution)
        add_gpupad_test(${renderer} binding-sets "Binding sets")
        add_gpupad_test(${renderer} uniform-blocks "Uniform blocks")
    endif()
    if((renderer STREQUAL "Vulkan" AND GPUPAD_ENABLE_GLSLANG) OR
       (renderer STREQUAL "Direct3D" AND GPUPAD_ENABLE_DXC))
        add_gpupad_test(${renderer} separate-samplers Samplers)
    endif()
endfunction()

if(GPUPAD_ENABLE_OPENGL)
    add_renderer_tests(OpenGL)
endif()
if(GPUPAD_ENABLE_VULKAN)
    add_renderer_tests(Vulkan)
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
        add_gpupad_test(Direct3D ray-records "Ray records")
        set_tests_properties(Direct3D.ray-records PROPERTIES
            SKIP_REGULAR_EXPRESSION "Raytracing not available")
    endif()
endif()
