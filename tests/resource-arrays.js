// Two runtime texture arrays and a buffer array share one Vulkan descriptor set.
const inspector = app.inspector
const session = app.session
const invalid = typeof invalidArrays !== "undefined"
const count = invalid ? 3 : typeof largeArray !== "undefined" ? 129 : 33
const hlsl = testRenderer === "Direct3D"
if (hlsl) {
  session.shaderLanguage = "HLSL"
  session.shaderCompiler = "DXC"
}
const program = session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
program.items[0].setSource(hlsl ? `
Texture2D<float4> textures[] : register(t0, space0);
Texture2D<float4> singleTexture[] : register(t0, space1);
StructuredBuffer<uint> indices[] : register(t0, space2);
Texture2D<float4> fixedTexture[1] : register(t0, space3);
SamplerState state[1] : register(s0);
RWStructuredBuffer<float> Result : register(u0);
[numthreads(32,1,1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (id.x >= ${count}) return;
    uint i = indices[id.y][id.x];
    Result[id.x] = textures[NonUniformResourceIndex(i)].SampleLevel(state[0], float2(.5,.5), 0).r
        + singleTexture[id.y].SampleLevel(state[0], float2(.5,.5), 0).r
        + fixedTexture[0].SampleLevel(state[0], float2(.5,.5), 0).r;
}
` : `#version 450
#extension GL_EXT_nonuniform_qualifier : require
layout(local_size_x=32) in;
layout(binding=0) uniform texture2D textures[];
layout(binding=1) uniform texture2D singleTexture[];
layout(binding=2) uniform sampler state[1];
layout(binding=5) uniform texture2D fixedTexture[1];
layout(std430,binding=3) readonly buffer Indices { uint index[]; } indices[];
layout(std430,binding=4) buffer Result { float values[]; };
void main() {
    uvec3 id = gl_GlobalInvocationID;
    if (id.x >= ${count}) return;
    uint i = indices[id.y].index[id.x];
    values[id.x] = textureLod(nonuniformEXT(sampler2D(textures[i], state[0])), vec2(.5), 0).r
        + textureLod(sampler2D(singleTexture[id.y], state[0]), vec2(.5), 0).r
        + textureLod(sampler2D(fixedTexture[0], state[0]), vec2(.5), 0).r;
}`)

function buffer(name, dataType, data) {
  const b = session.insert({ type: "Buffer", name, items: [
    { type: "Block", rowCount: String(count), items: [{ type: "Field", dataType }] },
  ] })
  b.setData(data)
  return b
}
const order = Uint32Array.from({ length: count }, (_, i) => count - 1 - i)
const indices = buffer("Order", "Uint32", order)
const result = buffer("Result", "Float", new Float32Array(count))
const items = [
  { name: "Result", bindingType: "Buffer", bufferId: result.id },
  { name: "indices[0]", bindingType: "Buffer", bufferId: indices.id },
  { name: "state[0]", bindingType: "Sampler" },
]
for (let i = 0; i < count; ++i) {
  const texture = session.insert({ type: "Texture", name: "T" + i,
    format: "RGBA8_UNorm", width: String(i + 1), height: "1" })
  texture.setData(new Uint8Array(4 * (i + 1)).fill(i + 1))
  items.push({ name: "textures[" + i + "]", bindingType: "Texture", textureId: texture.id })
  if (i === 0)
    for (const name of ["singleTexture[0]", "fixedTexture[0]"])
      items.push({ name, bindingType: "Texture", textureId: texture.id })
}
const compute = inputs => ({ type: "Call", callType: "Compute", programId: program.id,
  workGroups: String(Math.ceil(count / 32)), items: inputs.map(b => Object.assign({}, b)) })
const extra = () => ({ type: "Binding", name: "textures[" + count + "]",
  bindingType: "Texture", textureId: session.getItem("T0").id })
if (invalid) {
  session.insert(compute(items.filter(b => !b.name.startsWith("textures["))))
  session.insert(compute(items.filter(b => b.name !== "textures[1]")))
}
// Changing the descriptor count between invocations must fail before dispatch.
const group = session.insert({ type: "Group", iterations: "2" })
if (invalid)
  group.insert({ type: "Group", inlineScope: true, condition: "iteration === 1", items: [extra()] })
const call = group.insert(compute(items))

let updates = 0
inspector.updated.connect(() => {
  if (invalid) {
    if (inspector.calls.map(c => c.status).join() === "Failed,Failed,Executed,Failed")
      console.log("Array validation passed")
    return
  }
  const values = new Float32Array(result.getData())
  if (values.length !== count || !values.every((v, i) => Math.round(v * 255) === order[i] % count + 3))
    throw new Error("Unexpected samples " + values.join())
  if (++updates === 2) {
    // Rebuild the layout with an additional element and sample it.
    call.insert(extra())
    order[0] = count
    indices.setData(order)
  }
  if (updates < 3)
    app.evaluate()
  else
    console.log("Resource arrays passed")
})
