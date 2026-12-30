// Both stages use b0 in space1, but each reads a different member.
const inspector = app.inspector
app.session.shaderLanguage = "HLSL"
app.session.shaderCompiler = "DXC"
app.session.shaderCompilerSettings = { shaderModel: "6.5" }

const output = app.session.insert({
  type: "Buffer", items: [{ type: "Block", items: [{ type: "Field" }] }],
})
output.setData(new Uint32Array(4))
const vertices = app.session.insert({
  type: "Buffer", items: [{ type: "Block", rowCount: "3",
    items: [{ type: "Field", dataType: "Float", count: 3 }] }],
})
vertices.setData(new Float32Array([0,0,1, 1,0,1, 0,1,1]))
const scene = app.session.insert({
  type: "AccelerationStructure", items: [{ type: "Instance", items: [
    { type: "Geometry", geometryType: "Triangles", vertexBufferBlockId: vertices.items[0].id },
  ] }],
})

const program = app.session.insert({
  type: "Program", items: [
    { shaderType: "RayGeneration", entryPoint: "generate" },
    { shaderType: "RayMiss", entryPoint: "miss" },
  ],
})
const common = `
cbuffer Camera : register(b0, space1) { uint scale; uint bias; };
struct Payload { uint value; };
`
program.items[0].setSource(common + `
cbuffer Step : register(b0) { uint slot; };
RaytracingAccelerationStructure Scene : register(t0);
RWStructuredBuffer<uint> Result : register(u0);
[shader("raygeneration")]
void generate() {
    RayDesc ray = { float3(0,0,0), 0.01, float3(0,0,-1), 10.0 };
    Payload payload = { scale };
    TraceRay(Scene, RAY_FLAG_NONE, 0xff, 0, 0, 0, ray, payload);
    Result[slot] = payload.value;
}
`)
program.items[1].setSource(common + `
[shader("miss")]
void miss(inout Payload payload) { payload.value += bias; }
`)
const table = app.session.insert({
  type: "ShaderTable", programId: program.id, items: [
    { type: "Record", recordType: "RayGeneration", shaderId: program.items[0].id },
    { type: "Record", recordType: "Miss", shaderId: program.items[1].id },
  ],
})
app.session.insert({
  type: "Group", iterations: "4", items: [{
    type: "Call", callType: "TraceRays", shaderTableId: table.id, launchSize: "1",
    items: [
      { name: "Result", bindingType: "Buffer", bufferId: output.id },
      { name: "Scene", bindingType: "AccelerationStructure", accelerationStructureId: scene.id },
      { name: "Step.slot", values: ["iteration"] },
      { name: "Camera.scale", values: ["100 * (iteration + 1)"] },
      { name: "Camera.bias", values: ["iteration + 1"] },
    ],
  }],
})
inspector.updated.connect(() => {
  const values = new Uint32Array(output.getData())
  const bindings = inspector.calls[0].bindings
  const scale = bindings.find(b => b.name === "Camera.scale").variables
  const bias = bindings.find(b => b.name === "Camera.bias").variables
  if (scale.length !== 1 || scale[0].stage !== "RayGeneration" || scale[0].offset !== 0 ||
      bias.length !== 1 || bias[0].stage !== "RayMiss" || bias[0].offset !== 4)
    console.error("Unexpected shared constant reflection " + JSON.stringify(bindings))
  else if (values.join() !== "101,202,303,404")
    console.error("Unexpected shared constants " + values.join())
  else
    console.log("Ray constants passed")
})
