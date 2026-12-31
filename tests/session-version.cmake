file(WRITE old.gpjs [=[
{
  "type": "Session",
  "version": "4.10",
  "items": [
    { "type": "Group", "items": [
      { "type": "Call", "checked": false, "callType": "CopyTexture",
        "textureId": 10, "fromTextureId": 11 },
      { "type": "Call", "checked": false, "callType": "TraceRaysIndirect",
        "indirectBufferBlockId": 15, "workGroupsX": "4", "workGroupsY": "1", "workGroupsZ": "1" },
      { "type": "Call", "checked": false, "callType": "Compute",
        "workGroupsX": "Math.ceil(512 / 8)", "workGroupsY": "2", "workGroupsZ": "1" }
    ] }
  ]
}
]=])
execute_process(COMMAND "${GPUPAD}" --headless --strict --verbose
    --set sessionVersion "${SESSION_VERSION}" old.gpjs "${CMAKE_CURRENT_LIST_DIR}/session-version.js"
    RESULT_VARIABLE result OUTPUT_VARIABLE log ERROR_VARIABLE log)
if(NOT result EQUAL 0 OR NOT log MATCHES "Session version passed")
    message(FATAL_ERROR "${log}")
endif()

# A current file must pass validation without converting obsolete keys.
file(WRITE invalid.gpjs [=[
{ "type": "Session", "version": "5.0", "items": [
    { "type": "Call", "checked": false, "callType": "Compute", "workGroupsX": "2" }
] }
]=])
execute_process(COMMAND "${GPUPAD}" --headless --strict invalid.gpjs
    RESULT_VARIABLE result OUTPUT_VARIABLE log ERROR_VARIABLE log)
if(NOT result EQUAL 1 OR NOT log MATCHES "workGroupsX")
    message(FATAL_ERROR "Expected strict validation to reject workGroupsX in 5.0: ${log}")
endif()
