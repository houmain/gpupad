// Cross view, sampler and upload page boundaries in a single command list.
// Each dispatch needs its own constants and the two Calls use different samplers.
const inspector = app.inspector
const count = 600
app.session.insert({ type: "Script", executeOn: "EveryEvaluation" }).setSource(`
  globalThis.step = (globalThis.step || 0) + 1
`)
const pixels = app.session.insert({
  type: "Texture", format: "RGBA8_UNorm", width: "2", height: "1",
})
pixels.setData(new Uint8Array([255, 0, 0, 255, 0, 255, 0, 255]))
const clamp = app.session.insert({ type: "Sampler", wrapModeX: "ClampToEdge" })
const result = app.session.insert({
  type: "Buffer", items: [{ type: "Block", items: [{ type: "Field", count: 4 }] }],
})
result.setData(new Float32Array(count * 2 * 4))
const program = app.session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
program.items[0].setSource(`#version 450
layout(local_size_x=1) in;
layout(binding=0) uniform sampler2D pixels;
layout(std140,binding=1) uniform Params { int slot; int marker; };
layout(std430,binding=2) buffer Result { vec4 values[]; };
layout(std140,binding=3) uniform Extra { int bias; };
void main() {
    vec2 sampleColor = textureLod(pixels, vec2(1.125, 0.5), 0).rg;
    values[slot] = vec4(sampleColor, float(slot), float(marker + bias));
}
`)

// The initial upload needs an oversized page. Moving the block to the start
// and back forces two consecutive rebuilds with a smaller and a larger buffer.
const input = app.session.insert({
  type: "Buffer", items: [{ type: "Block", items: [{ type: "Field", count: 4 }] }],
})
const blockOffset = 256 * 1024
const data = new Int32Array(blockOffset / 4 + 4)
data[0] = 10
data[blockOffset / 4] = 20
input.setData(data)
input.items[0].offset = "step === 3 ? 0 : " + blockOffset
input.items[0].rowCount = "1"
app.session.insert({
  type: "Binding", name: "Extra", bindingType: "BufferBlock", blockId: input.items[0].id,
})
app.session.insert({ type: "Call", callType: "ClearBuffer", bufferId: result.id })
app.session.insert({
  type: "Group", iterations: String(count), items: [0, clamp.id].map((samplerId, i) => ({
    type: "Call", callType: "Compute", programId: program.id, items: [
      { name: "pixels", bindingType: "Texture", textureId: pixels.id, samplerId },
      { name: "Params.slot", values: ["2 * iteration + " + i] },
      { name: "Params.marker", values: ["step"] },
      { name: "Result", bindingType: "Buffer", bufferId: result.id },
    ],
  })),
})

let updates = 0
inspector.updated.connect(() => {
  try {
    ++updates
    const marker = updates + (updates === 3 ? 10 : 20)
    const values = new Float32Array(result.getData())
    for (let i = 0; i < count * 2; ++i) {
      const offset = i * 4
      if (values[offset] !== 1 - i % 2 || values[offset + 1] !== i % 2 ||
          values[offset + 2] !== i || values[offset + 3] !== marker)
        throw new Error("Frame " + updates + ", slot " + i + ": " + values.slice(offset, offset + 4))
    }
    if (updates === 4) console.log("Frame resources passed")
    else app.evaluate()
  } catch (e) {
    console.error(e.message, e.stack)
  }
})
