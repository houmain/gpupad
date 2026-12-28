// A later invocation must not replace the record of an earlier DispatchRays.
const inspector = app.inspector
app.session.shaderLanguage = "HLSL"
app.session.shaderCompiler = "DXC"
app.session.shaderCompilerSettings = { shaderModel: "6.5" }
const output = app.session.insert({
  type: "Buffer", items: [{ type: "Block", items: [{ type: "Field" }] }],
})
output.setData(new Uint32Array(4))
const program = app.session.insert({
  type: "Program", items: [{ shaderType: "RayGeneration", entryPoint: "main" }],
})
program.items[0].setSource(`
cbuffer Local : register(b0) { uint slot; };
RWStructuredBuffer<uint> Result : register(u0);
[shader("raygeneration")]
void main() { Result[slot] = 100 + slot; }
`)
const table = app.session.insert({
  type: "ShaderTable", programId: program.id, items: [{
    type: "Record", recordType: "RayGeneration", shaderId: program.items[0].id,
    items: [{ type: "Binding", name: "Local", values: ["iteration"] }],
  }],
})
app.session.insert({
  type: "Group", iterations: "4", items: [{
    type: "Call", callType: "TraceRays", shaderTableId: table.id, launchSize: "1",
    items: [{ name: "Result", bindingType: "Buffer", bufferId: output.id }],
  }],
})
inspector.updated.connect(() => {
  const actual = new Uint32Array(output.getData())
  if (actual.join() !== "100,101,102,103")
    console.error("Unexpected ray results " + actual.join())
  else
    console.log("Ray records passed")
})
