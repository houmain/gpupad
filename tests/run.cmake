set(script "${TEST_NAME}.js")
set(expected_exit 0)
if(TEST_NAME MATCHES "^matrices-([^-]+)-([^-]+)$")
    set(script matrices.js)
    set(options --set matrixLanguage "${CMAKE_MATCH_1}" --set matrixCompiler "${CMAKE_MATCH_2}")
elseif(TEST_NAME STREQUAL "media-startup")
    set(script audio-frames.js)
    set(options --set renderAudio 1)
elseif(TEST_NAME STREQUAL "separate-samplers")
    set(script samplers.js)
    set(options --set separateSamplers 1)
elseif(TEST_NAME STREQUAL "bindless-textures-invalid")
    set(script bindless-textures.js)
    set(options --set invalidArrays 1)
    set(expected_exit 1)
elseif(TEST_NAME STREQUAL "resource-arrays-large")
    set(script resource-arrays.js)
    set(options --set largeArray 1)
elseif(TEST_NAME STREQUAL "resource-arrays-invalid")
    set(script resource-arrays.js)
    set(options --set invalidArrays 1)
    set(expected_exit 1)
elseif(TEST_NAME STREQUAL "stencil-faces")
    set(script indexed-draw.js)
    set(options --set separateFaces 1)
elseif(TEST_NAME STREQUAL "instance-invalid")
    set(script instance-transforms.js)
    set(options --set invalidTransform 1)
    set(expected_exit 1)
elseif(TEST_NAME MATCHES "^(indexed-invalid|indirect-invalid|history-invalid|resource-invalid)$")
    set(expected_exit 1)
elseif(TEST_NAME STREQUAL "cache-key-failures")
    set(expected_exit 1)
elseif(TEST_NAME STREQUAL "cache-key-uninspected")
    set(script cache-key-failures.js)
    set(options --set uninspected 1)
    set(expected_exit 1)
elseif(TEST_NAME STREQUAL "cache-key-invalid")
    set(script cache-key.js)
    set(options --set invalidCacheKey 1)
    set(expected_exit 1)
elseif(TEST_NAME STREQUAL "conditions-invalid")
    set(script conditions.js)
    set(options --set invalidConditions 1)
    set(expected_exit 1)
elseif(TEST_NAME STREQUAL "evaluate-invalid")
    set(script evaluate.js)
    set(options --set invalidEvaluate 1)
    set(expected_exit 1)
elseif(TEST_NAME STREQUAL "dispatch-invalid")
    set(script dispatch.js)
    set(options --set invalidDispatch 1)
    set(expected_exit 1)
elseif(TEST_NAME MATCHES "^(texture|resource)-history$")
    # Exercise readback through a hidden editor between successive evaluations.
    set(outputs --output History history.ktx)
elseif(TEST_NAME STREQUAL "texture-views-invalid")
    set(script texture-views.js)
    set(options --set invalidViews 1)
    set(expected_exit 1)
elseif(TEST_NAME STREQUAL "resolution-broken")
    set(script resolution.js)
    set(options --set broken 1)
    set(expected_exit 1)
endif()

execute_process(
    COMMAND "${GPUPAD}" --headless --strict --verbose
        --set testRenderer "${RENDERER}" ${options}
        "${CMAKE_CURRENT_LIST_DIR}/setup.js" "${CMAKE_CURRENT_LIST_DIR}/${script}" ${outputs}
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output)
message("${output}")

if(output MATCHES "Validation Error: \\[ VUID-")
    message(FATAL_ERROR "Vulkan validation failed")
endif()

# A missing Inspector update can leave the script with a successful exit code.
if(NOT result STREQUAL "${expected_exit}" OR NOT output MATCHES "${SUCCESS}")
    message(FATAL_ERROR "Expected exit ${expected_exit} and '${SUCCESS}', got exit ${result}")
endif()
if(TEST_NAME STREQUAL "libraries")
    file(MAKE_DIRECTORY local/libs/probe)
    file(WRITE libs/probe.js "exports.value = -1")
    file(WRITE local/libs/probe/probe.js "exports.value = 42")
    file(WRITE local/check.js [[
const imported = app.loadLibrary("probe")
const fallback = app.loadLibrary("gpupad-resolution-test")
if (probe !== imported || probe.value !== 42 || fallback.origin !== "libs")
    throw new Error("Session and launch library lookup order")
if (app.resolveSessionPath("test.gpjs") !== app.sessionFileName)
    throw new Error("Session-local library or directory missing")
console.log("Local library passed")
]])
    file(WRITE local/test.gpjs
        "{\"type\":\"Session\",\"renderer\":\"${RENDERER}\",\"libraries\":[\"probe\"],\"items\":[{\"type\":\"Script\",\"fileName\":\"check.js\"}]}")
    execute_process(
        COMMAND "${GPUPAD}" --headless --strict --verbose local/test.gpjs
        RESULT_VARIABLE result OUTPUT_VARIABLE log ERROR_VARIABLE log)
    if(NOT result STREQUAL "0" OR NOT log MATCHES "Local library passed")
        message(FATAL_ERROR "Session-local library lookup failed: ${log}")
    endif()
elseif(TEST_NAME STREQUAL "session-libraries")
    file(WRITE invalid.js [=[app.session.libraries = ["transform as app", "missing-session-module"]]=])
    execute_process(
        COMMAND "${GPUPAD}" --headless --strict --verbose
            --set testRenderer "${RENDERER}" "${CMAKE_CURRENT_LIST_DIR}/setup.js" invalid.js
        RESULT_VARIABLE result OUTPUT_VARIABLE log ERROR_VARIABLE log)
    if(NOT result STREQUAL "1" OR NOT log MATCHES "Library name 'app' is already in use"
            OR NOT log MATCHES "Loading library 'missing-session-module' failed")
        message(FATAL_ERROR "Expected Session library diagnostics: ${log}")
    endif()
endif()
if(TEST_NAME STREQUAL "evaluate-invalid")
    if(NOT output MATCHES "Session is read-only during rendering" OR NOT output MATCHES "pass failed")
        message(FATAL_ERROR "Missing Evaluate diagnostics")
    endif()
endif()
if(TEST_NAME STREQUAL "instance-invalid" AND NOT output MATCHES "Instance transform requires a 4x4 matrix [(]got 12 values[)]")
    message(FATAL_ERROR "Missing Instance transform diagnostic")
endif()
if(TEST_NAME STREQUAL "history-invalid" AND (NOT output MATCHES "History index outside" OR NOT output MATCHES "History length must"))
    message(FATAL_ERROR "Missing history diagnostics")
endif()
if(TEST_NAME STREQUAL "indirect-invalid")
    if(NOT output MATCHES "Maximum count exceeded [(]3 > 2[)]" OR
       NOT output MATCHES "Indirect command offset must be a multiple of 4 bytes" OR
       NOT output MATCHES "Invalid indirect stride [(]20/16 bytes[)]")
        message(FATAL_ERROR "Missing indirect command diagnostics")
    endif()
endif()
if(TEST_NAME STREQUAL "indexed-invalid" AND NOT output MATCHES "Invalid index type [(]0 bytes[)]")
    message(FATAL_ERROR "Missing empty index Block diagnostic")
endif()
if(TEST_NAME STREQUAL "dynamic-groups")
    file(WRITE invalid.gpjs [[{"type":"Session","items":[{"type":"Buffer","items":[{"type":"Texture"}]}]}]])
    execute_process(
        COMMAND "${GPUPAD}" --headless --strict --verbose invalid.gpjs
        RESULT_VARIABLE invalid_exit
        OUTPUT_VARIABLE invalid_output
        ERROR_VARIABLE invalid_output)
    if(NOT invalid_exit STREQUAL "1" OR NOT invalid_output MATCHES "Buffer cannot contain Texture")
        message(FATAL_ERROR "Expected an invalid Buffer child diagnostic: ${invalid_output}")
    endif()
    # An open editor must not seed the renderer with the pre-reset dimensions.
    file(WRITE open-output.js "app.session.getItem('Output').openEditor()\n")
    execute_process(
        COMMAND "${GPUPAD}" --headless --strict --verbose generated.gpjs open-output.js
            --output Output resized.png --output Scene/Color generated.png
            --output Scene/Mesh vertices.bin
        RESULT_VARIABLE reopened_exit
        OUTPUT_VARIABLE reopened
        ERROR_VARIABLE reopened)
    if(NOT reopened_exit STREQUAL "0" OR NOT reopened MATCHES "Generated IDs restored")
        message(FATAL_ERROR "Failed to regenerate saved references: ${reopened}")
    endif()
    # PNG stores the width and height as two big-endian integers in IHDR.
    file(READ resized.png resized OFFSET 16 LIMIT 8 HEX)
    file(READ generated.png generated OFFSET 16 LIMIT 8 HEX)
    if(NOT resized STREQUAL "0000000d00000007" OR NOT generated STREQUAL "0000001000000010")
        message(FATAL_ERROR "Expected 13x7 and 16x16 outputs, got ${resized} and ${generated}")
    endif()
    file(READ vertices.bin vertices HEX)
    if(NOT vertices STREQUAL "000000000000000000000000")
        message(FATAL_ERROR "Expected one cleared float3 in the regenerated Buffer")
    endif()
endif()
if(TEST_NAME STREQUAL "dispatch-invalid")
    if(NOT output MATCHES "unsigned 32-bit integer dispatch dimensions" OR
       NOT output MATCHES "No item named 'missing' in scope" OR
       NOT output MATCHES "Cannot modify an item through" OR
       NOT output MATCHES "Circular uniform dependency: Cycle")
        message(FATAL_ERROR "Missing dispatch diagnostics")
    endif()
endif()
if(TEST_NAME STREQUAL "resolution-broken")
    string(REGEX MATCHALL "ERROR[^\r\n]*" errors "${output}")
    set(error "ERROR Material: Binding set must refer to an earlier set in scope")
    list(SORT errors)
    if(NOT errors STREQUAL "ERROR Compute: Image 'absent' not set;${error};${error}")
        message(FATAL_ERROR "Expected a missing Image and two invalid BindingSet references")
    endif()
endif()
if(TEST_NAME STREQUAL "texture-views-invalid")
    if(NOT output MATCHES "overlaps a writable view" OR NOT output MATCHES "Invalid mip level or array layer range")
        message(FATAL_ERROR "Missing texture view diagnostics")
    endif()
endif()
if(TEST_NAME STREQUAL "resource-arrays-invalid")
    if(NOT output MATCHES "Texture 'textures\\[0\\]' not set" OR
       NOT output MATCHES "Texture 'textures\\[1\\]' not set" OR
       NOT output MATCHES "Descriptor count mismatch for textures")
        message(FATAL_ERROR "Missing resource array diagnostics")
    endif()
endif()
if(TEST_NAME STREQUAL "bindless-textures-invalid")
    if(NOT output MATCHES "Texture 'textures\\[1\\]' not set" OR
       NOT output MATCHES "Cannot create a bindless sampler3D" OR
       NOT output MATCHES "Buffer 'Mixed' not set")
        message(FATAL_ERROR "Missing bindless texture diagnostics")
    endif()
endif()
