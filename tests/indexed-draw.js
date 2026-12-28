// Two draws select different triangles in one index block. Both the vertices
// and the indices live in the same buffer, as in an imported glTF mesh.
const inspector = app.inspector
const mesh = app.session.insert({
  type: "Buffer", items: [
    { name: "Vertices", rowCount: "6", items: [{ name: "position", count: 2 }] },
    { name: "Indices", offset: "48", rowCount: "6", items: [{ dataType: "Uint32" }] },
  ],
})
const data = new ArrayBuffer(72)
new Float32Array(data, 0, 12).set([-1, -1, 0, -1, 0, -1, 1, -1, -0.5, 1, 0.5, 1])
new Uint32Array(data, 48).set([0, 2, 4, 1, 3, 5])
mesh.setData(data)
const stream = app.session.insert({
  type: "Stream", items: [{ name: "position", fieldId: mesh.items[0].items[0].id }],
})
const color = app.session.insert({
  type: "Texture", format: "RGBA8_UNorm", width: "2", height: "1",
})
// Draw only where the clear wrote a positive depth and nonzero stencil.
const depthStencil = app.session.insert({
  type: "Texture", format: "D24S8", width: "2", height: "1",
})
app.session.insert({
  type: "Call", callType: "ClearTexture", textureId: depthStencil.id,
  clearDepth: 0.75, clearStencil: 42,
})
const target = app.session.insert({ type: "Target", items: [
  { textureId: color.id },
  {
    textureId: depthStencil.id, depthComparisonFunc: "Less", depthWrite: false,
    stencilFrontComparisonFunc: "NotEqual",
    stencilBackComparisonFunc: "NotEqual",
  },
] })
const draw = app.session.insert({
  type: "Program", items: [{ shaderType: "Vertex" }, { shaderType: "Fragment" }],
})
draw.items[0].setSource(`#version 450
layout(location=0) in vec2 position;
void main() { gl_Position = vec4(position, 0, 1); }
`)
draw.items[1].setSource(`#version 450
layout(location=0) out vec4 color;
void main() { color = vec4(1); }
`)
app.session.insert({
  type: "Call", callType: "ClearTexture", textureId: color.id, clearColor: "#ff000000",
})
const draws = [0, 3].map(first => app.session.insert({
  type: "Call", callType: "DrawIndexed", programId: draw.id, targetId: target.id,
  vertexStreamId: stream.id, indexBufferBlockId: mesh.items[1].id, first: String(first), count: "3",
}))

const result = app.session.insert({
  type: "Buffer", items: [{ type: "Block", items: [{ type: "Field" }] }],
})
result.setData(new Float32Array(2))
const read = app.session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
read.items[0].setSource(`#version 450
layout(local_size_x=1) in;
layout(binding=0) uniform sampler2D pixels;
layout(std430,binding=1) buffer Result { float values[]; };
void main() {
    values[0] = texelFetch(pixels, ivec2(0, 0), 0).r;
    values[1] = texelFetch(pixels, ivec2(1, 0), 0).r;
}
`)
app.session.insert({
  type: "Call", callType: "Compute", programId: read.id, items: [
    { name: "pixels", bindingType: "Texture", textureId: color.id },
    { name: "Result", bindingType: "Buffer", bufferId: result.id },
  ],
})

// Reuse the queue, then move the second draw to the left pixel.
const expected = ["1,1", "1,1", "1,0", "0,1"]
let frame = 0
inspector.updated.connect(() => {
  const actual = new Float32Array(result.getData()).join()
  if (actual !== expected[frame]) {
    console.error("Expected " + expected[frame] + ", got " + actual)
    return
  }
  ++frame
  if (frame === 2) draws[1].first = "0"
  if (frame === 3) {
    // An indexed draw using only the vertex ID needs no vertex stream.
    draws[0].checked = false
    draws[1].vertexStreamId = 0
    draws[1].first = "3"
    draw.items[0].setSource(`#version 450
void main() {
#ifdef VULKAN
    int i = gl_VertexIndex;
#else
    int i = gl_VertexID;
#endif
    gl_Position = vec4(i == 1 ? 0 : i == 3 ? 1 : 0.5, i == 5 ? 1 : -1, 0, 1);
}
`)
  }
  if (frame === expected.length) console.log("Indexed draw passed")
  else app.evaluate()
})
