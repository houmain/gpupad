// Invoke the same Draw with and without an Index Block. Indirect commands
// must match the effective draw mode, including inherited indices.
const inspector = app.inspector
function block(data) {
  const buffer = app.session.insert({ type: "Buffer", items: [
    { type: "Block", items: [{ dataType: "Uint32", count: data.length }] },
  ] })
  buffer.setData(new Uint32Array(data))
  return buffer.items[0]
}
// Only the middle three indices form a triangle. Direct first is relative
// to the Block, indirect firstIndex to the Buffer, both measured in indices.
const mesh = app.session.insert({ type: "Buffer", items: [
  { name: "Header", items: [{ dataType: "Uint32", count: 3 }] },
  { name: "Indices", offset: "12", rowCount: "6", items: [{ dataType: "Uint32" }] },
] })
mesh.setData(new Uint32Array([3, 3, 3, 3, 4, 5, 3, 3, 3]))
const indices = mesh.items[1]
const plain = block([3, 1, 6, 0])
const indexed = block([3, 1, 3, 6, 0])
const program = app.session.insert({
  type: "Program", items: [{ shaderType: "Vertex" }, { shaderType: "Fragment" }],
})
program.items[0].setSource(`#version 450
layout(std140,binding=0) uniform Params { float x; };
void main() {
#ifdef VULKAN
    int i = gl_VertexIndex;
#else
    int i = gl_VertexID;
#endif
    gl_Position = vec4(x + 0.25 * float(i % 3 - 1), i % 3 == 1 ? 1 : -1, 0, 1);
}
`)
program.items[1].setSource(`#version 450
layout(location=0) out vec4 color;
void main() { color = vec4(1); }
`)
const color = app.session.insert({ type: "Texture", format: "RGBA8_UNorm", width: "4", height: "1" })
const target = app.session.insert({ type: "Target", items: [{ textureId: color.id }] })
app.session.insert({ type: "Call", callType: "Clear", resourceId: color.id, clearColor: "#ff000000" })
// Use a uniform for the destination pixel so this works with both relative
// and absolute vertex IDs. All vertex offsets are multiples of three.
const pixel = x => [{ name: "Params.x", values: [String(x)] }]
const direct = app.session.insert({
  type: "CallGroup", programId: program.id, targetId: target.id,
  items: [{ callType: "Draw", count: "3", baseVertex: "-3" }],
})
app.session.insert({ type: "Call", callType: "Invoke", callGroupId: direct.id, items: pixel(-0.75) })
const invoke = app.session.insert({
  type: "Call", callType: "Invoke", callGroupId: direct.id, indexBufferBlockId: indices.id,
  items: pixel(-0.25),
})
app.session.insert({
  type: "Call", callType: "DrawIndirect", programId: program.id, targetId: target.id,
  indirectBufferBlockId: plain.id, items: pixel(0.25),
})
const indirect = app.session.insert({
  type: "CallGroup", programId: program.id, targetId: target.id, indexBufferBlockId: indices.id,
  items: [{ callType: "DrawIndirect", indirectBufferBlockId: indexed.id }],
})
app.session.insert({ type: "Call", callType: "Invoke", callGroupId: indirect.id, items: pixel(0.75) })

const result = block([0, 0, 0, 0])
const read = app.session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
read.items[0].setSource(`#version 450
layout(local_size_x=4) in;
layout(binding=0) uniform sampler2D pixels;
layout(std430,binding=1) buffer Result { uint values[]; };
void main() {
    int x = int(gl_LocalInvocationIndex);
    values[x] = uint(texelFetch(pixels, ivec2(x, 0), 0).r);
}
`)
app.session.insert({
  type: "Call", callType: "Compute", programId: read.id, items: [
    { name: "pixels", bindingType: "Texture", textureId: color.id },
    { name: "Result", bindingType: "Buffer", bufferId: result.parent().id },
  ],
})

inspector.updated.connect(() => {
  const draws = inspector.calls.filter(c => c.callType === "Draw" || c.callType === "DrawIndirect")
  const [a, b, c, d] = draws.map(draw => draw.properties)
  if (draws.length !== 4 || draws.some(draw => draw.status !== "Executed") ||
      a.indexBufferBlockId || a.baseVertex || b.indexBufferBlockId.sourceId !== invoke.id ||
      b.baseVertex.value !== -3 || c.indexBufferBlockId ||
      d.indexBufferBlockId.sourceId !== indirect.id || d.baseVertex)
    return console.error("Incorrect draw mode")
  const accesses = block => inspector.resources.find(r => r.itemId === block.parent().id).accesses
  const reads = accesses(indices).filter(a => a.usage === "IndexBuffer")
  if (reads.length !== 2 || reads[0].offset !== 12 || reads[0].size !== 12 ||
      reads[1].offset !== 0 || reads[1].size !== 36 ||
      accesses(plain)[0].size !== 16 || accesses(indexed)[0].size !== 20)
    return console.error("Incorrect draw buffer ranges")
  const actual = new Uint32Array(result.parent().getData()).join()
  if (actual !== "1,1,1,1")
    return console.error("Missing draws: " + actual)
  console.log("Draw modes passed")
})
