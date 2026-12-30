// Sample the same two texels with two independent sampler states in one dispatch.
const inspector = app.inspector
const separate = typeof separateSamplers !== "undefined"
const hlsl = separate && testRenderer === "Direct3D"
if (hlsl) {
  app.session.shaderLanguage = "HLSL"
  app.session.shaderCompiler = "DXC"
}
const program = app.session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
program.items[0].setSource(hlsl ? `
Texture2D<float4> pixels : register(t0);
SamplerState _pixels_sampler : register(s0);
SamplerState smoothClamp : register(s1);
RWStructuredBuffer<float4> Result : register(u0);
[numthreads(1,1,1)]
void main() {
    Result[0] = float4(
        pixels.SampleLevel(_pixels_sampler, float2(1.125, 0.5), 0).rg,
        pixels.SampleLevel(smoothClamp, float2(0.5, 0.5), 0).r,
        pixels.SampleLevel(smoothClamp, float2(-0.5, 0.5), 0).g);
}
` : `#version 450
layout(local_size_x=1) in;
${separate ? `
layout(binding=0) uniform texture2D pixels;
layout(binding=1) uniform sampler _pixels_sampler;
layout(binding=2) uniform sampler smoothClamp;
#define pointSource sampler2D(pixels, _pixels_sampler)
#define linearSource sampler2D(pixels, smoothClamp)
` : `
layout(binding=0) uniform sampler2D pointSource;
layout(binding=1) uniform sampler2D linearSource;
`}
layout(std430,binding=3) buffer Result { vec4 value; };
void main() {
    value = vec4(textureLod(pointSource, vec2(1.125, 0.5), 0).rg,
                 textureLod(linearSource, vec2(0.5, 0.5), 0).r,
                 textureLod(linearSource, vec2(-0.5, 0.5), 0).g);
}
`)

const texture = app.session.insert({
  type: "Texture", format: "RGBA8_UNorm", width: "2", height: "1",
})
texture.setData(new Uint8Array([255, 0, 0, 255, 0, 255, 0, 255]))
const linear = app.session.insert({
  type: "Sampler", name: "Linear clamp", minFilter: "Linear", magFilter: "Linear",
  wrapModeX: "ClampToEdge", borderColor: "#ffffffff",
})
const result = app.session.insert({
  type: "Buffer", items: [{ type: "Block", items: [{ type: "Field" }] }],
})
result.setData(new Float32Array(4))

const textureId = texture.id
const samplerId = linear.id
const inputs = separate ? [
  { name: "pixels", bindingType: "Texture", textureId, samplerId },
  { name: "_pixels_sampler", bindingType: "Sampler" },
  { name: "smoothClamp", bindingType: "Sampler", samplerId },
] : [
  { name: "pointSource", bindingType: "Texture", textureId },
  { name: "linearSource", bindingType: "Texture", textureId, samplerId },
]
app.session.insert({
  type: "Call", callType: "Compute", programId: program.id, items: [
    ...inputs, { name: "Result", bindingType: "Buffer", bufferId: result.id },
  ],
})

let updates = 0
inspector.updated.connect(() => {
  try {
    const values = new Float32Array(result.getData())
    const expected = [1, 0, 0.5, updates === 2 ? 1 : 0]
    if (values.length !== 4 || !expected.every((v, i) => Math.abs(values[i] - v) < 0.005))
      throw new Error("Unexpected samples " + values.join())
    const bindings = inspector.calls[0].bindings
    const buffer = bindings.find(b => b.name === "Result")
    if (!buffer.variables?.[0].type)
      throw new Error("Missing buffer type " + JSON.stringify(buffer))
    for (const input of inputs) {
      const b = bindings.find(b => b.name === input.name)
      const type = input.bindingType === "Sampler" ? "sampler" : separate || testRenderer === "Direct3D"
        ? "texture2D" : "sampler2D"
      if (!b?.variables?.some(v => v.type === type && v.binding >= 0))
        throw new Error("Missing " + type + " for " + JSON.stringify(b))
      if (b.status !== "Bound" || b.bindingType !== input.bindingType ||
          b.textureId !== input.textureId || b.samplerId !== (input.samplerId || 0) ||
          b.samplerUsed !== (input.name !== "pixels"))
        throw new Error("Unexpected binding " + JSON.stringify(b))
    }
    if (++updates === 2)
      linear.wrapModeX = "ClampToBorder"
    if (updates < 3)
      app.evaluate()
    else
      console.log("Samplers passed")
  } catch (e) {
    console.error(e.message, e.stack)
  }
})
