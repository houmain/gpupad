// A later invocation must not replace the record of an earlier DispatchRays.
const inspector = app.inspector
const vulkan = testRenderer === "Vulkan"
if (vulkan) {
  app.session.apiVersion = "1.2"
  app.session.shaderCompilerSettings = { spirvVersion: "1.4" }
} else {
  app.session.shaderLanguage = "HLSL"
  app.session.shaderCompiler = "DXC"
  app.session.shaderCompilerSettings = { shaderModel: "6.5" }
}
const output = app.session.insert({
  type: "Buffer", items: [{ type: "Block", items: [{ type: "Field" }] }],
})
output.setData(new Uint32Array(4))
const program = app.session.insert({
  type: "Program", items: [{ shaderType: "RayGeneration", entryPoint: "main" }],
})
// The record crosses a padded scalar and two nested, strided matrices.
program.items[0].setSource(vulkan ? `#version 460
#extension GL_EXT_ray_tracing : require
struct Entry { mat2 localMatrix; };
layout(shaderRecordEXT, std430, row_major) buffer Local { uint slot; Entry entries[2]; };
layout(binding=0, std140, row_major) uniform Camera { mat2 transform; };
layout(binding=1, std430) buffer Result { uint result[]; };
void main() {
    result[slot] = uint(transform[1][0] + entries[0].localMatrix[1][0]
        + entries[1].localMatrix[0][1]) + slot;
}
` : `
struct Entry { row_major float2x2 localMatrix; };
cbuffer Local : register(b0) { uint slot; Entry entries[2]; };
cbuffer Camera : register(b1) { row_major float2x2 transform; };
RWStructuredBuffer<uint> Result : register(u0);
[shader("raygeneration")]
void main() {
    Result[slot] = uint(transform[0][1] + entries[0].localMatrix[0][1]
        + entries[1].localMatrix[1][0]) + slot;
}
`)
app.session.insert({
  type: "Call", callType: "Evaluate", code: "this.recordBias = (this.recordBias ?? -10) + 10",
})
const table = app.session.insert({
  type: "ShaderTable", programId: program.id, items: [{
    type: "Record", recordType: "RayGeneration", shaderId: program.items[0].id,
    items: [{ type: "Binding", name: "Local", values: [
      "iteration", "1", "2", "30 + recordBias", "4", "5", "6", "7", "8",
    ] }],
  }],
})
app.session.insert({
  type: "Group", iterations: "4", items: [{
    type: "Call", callType: "TraceRays", shaderTableId: table.id, launchSize: "1",
    items: [
      { name: "Result", bindingType: "Buffer", bufferId: output.id },
      { name: "Camera.transform", values: ["1", "2", "100", "4"] },
    ],
  }],
})
let frame = 0
inspector.updated.connect(() => {
  const actual = new Uint32Array(output.getData())
  const expected = frame === 0 ? "136,137,138,139" : "146,147,148,149"
  if (actual.join() !== expected)
    console.error("Unexpected ray results " + actual.join())
  else if (++frame === 1)
    app.evaluate()
  else
    console.log("Ray records passed")
})
