// Trace twice against the same Instance. A rejected update must not reuse
// the previous transform for the second dispatch.
const inspector = app.inspector
const invalid = typeof invalidTransform !== "undefined"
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
app.session.libraries = ["transform as tr"]
// Scale X, rotate 90 degrees about Z and translate to (4, 1, 0).
const transform = invalid ? "[1,0,0,4, 0,1,0,1, 0,0,1,0]"
  : "new Float32Array(tr.compose([4, 1, 0], [0, 0, Math.PI / 2], [2, 1, 1]))"
const scene = app.session.insert({
  type: "AccelerationStructure", items: [{
    type: "Instance", transform: "iteration === 0 ? [] : " + transform,
    items: [{ type: "Geometry", geometryType: "Triangles",
      vertexBufferBlockId: vertices.items[0].id }],
  }],
})
const program = app.session.insert({
  type: "Program", items: [
    { shaderType: "RayGeneration", entryPoint: "generate" },
    { shaderType: "RayMiss", entryPoint: "miss" },
    { shaderType: "RayClosestHit", entryPoint: "hit" },
  ],
})
const payload = "struct Payload { uint value; };\n"
program.items[0].setSource(payload + `
RaytracingAccelerationStructure Scene : register(t0);
RWStructuredBuffer<uint> Result : register(u1);
cbuffer Step : register(b2) { uint slot; };
[shader("raygeneration")]
void generate() {
    uint i = DispatchRaysIndex().x;
    float3 origin = i == 0 ? float3(0.25, 0.25, 0) : float3(3.875, 2.25, 0);
    RayDesc ray = { origin, 0.01, float3(0,0,1), 10.0 };
    Payload payload = { 0 };
    TraceRay(Scene, RAY_FLAG_NONE, 0xff, 0, 0, 0, ray, payload);
    Result[2 * slot + i] = payload.value;
}
`)
program.items[1].setSource(payload + `
[shader("miss")]
void miss(inout Payload payload) { payload.value = 1; }
`)
program.items[2].setSource(payload + `
[shader("closesthit")]
void hit(inout Payload payload, in BuiltInTriangleIntersectionAttributes attributes) {
    payload.value = 2;
}
`)
const table = app.session.insert({
  type: "ShaderTable", programId: program.id, items: [
    { type: "Record", recordType: "RayGeneration", shaderId: program.items[0].id },
    { type: "Record", recordType: "Miss", shaderId: program.items[1].id },
    { type: "Record", recordType: "Hit", closestHitShaderId: program.items[2].id },
  ],
})
app.session.insert({
  type: "Group", iterations: "2", items: [{
    type: "Call", callType: "TraceRays", shaderTableId: table.id, launchSize: "2",
    items: [
      { name: "Result", bindingType: "Buffer", bufferId: output.id },
      { name: "Scene", bindingType: "AccelerationStructure", accelerationStructureId: scene.id },
      { name: "Step.slot", values: ["iteration"] },
    ],
  }],
})
inspector.updated.connect(() => {
  const values = new Uint32Array(output.getData())
  if (values.join() !== (invalid ? "2,1,0,0" : "2,1,1,2"))
    console.error("Unexpected instance hits " + values.join())
  else
    console.log(invalid ? "Instance transform validation passed" : "Instance transforms passed")
})
