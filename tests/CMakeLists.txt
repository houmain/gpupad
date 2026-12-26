function(add_gpupad_test renderer test success)
    set(name "${renderer}.${test}")
    add_test(NAME ${name}
        COMMAND ${CMAKE_COMMAND}
            "-DGPUPAD=$<TARGET_FILE:gpupad>"
            "-DRENDERER=${renderer}"
            "-DTEST_NAME=${test}"
            "-DSUCCESS=${success} passed"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/run.cmake"
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    set_tests_properties(${name} PROPERTIES LABELS ${renderer} TIMEOUT 60)
endfunction()

function(add_renderer_tests renderer)
    add_gpupad_test(${renderer} inspector-timings Timings)
    # The compute tests use GLSL, compiled by the OpenGL driver or glslang.
    if(renderer STREQUAL "OpenGL" OR GPUPAD_ENABLE_GLSLANG)
        add_gpupad_test(${renderer} inspector Inspector)
        add_gpupad_test(${renderer} resolution Resolution)
        add_gpupad_test(${renderer} resolution-broken Resolution)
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
endif()
