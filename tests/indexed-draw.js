// Two draws select different triangles in one index block. Both the vertices
// and the indices live in the same buffer, as in an imported glTF mesh.
const inspector = app.inspector
const perFace = typeof separateFaces !== "undefined"
const mesh = app.session.insert({
  type: "Buffer", items: [
    { name: "Vertices", rowCount: "6", items: [{ name: "position", count: 2 }] },
    { name: "Indices", offset: "48", rowCount: "6", items: [{ dataType: "Uint32" }] },
  ],
})
const data = new ArrayBuffer(72)
new Float32Array(data, 0, 12).set([-1, -1, 0, -1, 0, -1, 1, -1, -0.5, 1, 0.5, 1])
// Reverse the right triangle to exercise the back-face stencil reference.
new Uint32Array(data, 48).set([0, 2, 4, 1, 5, 3])
mesh.setData(data)
const stream = app.session.insert({
  type: "Stream", items: [{ name: "position", fieldId: mesh.items[0].items[0].id }],
})
const color = app.session.insert({
  type: "Texture", format: "RGBA8_UNorm", width: "2", height: "1",
})
const depthStencil = app.session.insert({
  type: "Texture", format: "D24S8", width: "2", height: "1",
})
app.session.insert({
  type: "Call", callType: "Clear", resourceId: depthStencil.id,
  clearDepth: 0.75, clearStencil: 0x2a,
})
const target = app.session.insert({ type: "Target", items: [
  { textureId: color.id },
  {
    textureId: depthStencil.id, depthComparisonFunc: "Less", depthWrite: false,
    stencilFrontComparisonFunc: "Equal", stencilFrontReference: perFace ? 0xda : 0x2a,
    stencilBackComparisonFunc: "Equal", stencilBackReference: perFace ? 7 : 0x2a,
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
if (perFace) {
  // Replace opposite nibbles of 0x2a, producing 0xda on the left and 0x25 on the right.
  const write = app.session.insert({ type: "Target", items: [
    { textureId: color.id },
    {
      textureId: depthStencil.id, depthWrite: false,
      stencilFrontDepthPassOp: "Replace", stencilFrontReference: 0xd5, stencilFrontWriteMask: 0xf0,
      stencilBackDepthPassOp: "Replace", stencilBackReference: 0xd5, stencilBackWriteMask: 0x0f,
    },
  ] })
  app.session.insert({
    type: "Call", callType: "Draw", programId: draw.id, targetId: write.id,
    vertexStreamId: stream.id, indexBufferBlockId: mesh.items[1].id, count: "6",
  })
}
app.session.insert({
  type: "Call", callType: "Clear", resourceId: color.id, clearColor: "#ff000000",
})
const draws = [0, 3].map(first => app.session.insert({
  type: "Call", callType: "Draw", programId: draw.id, targetId: target.id,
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

const expected = perFace ? ["1,0", "0,1", "1,1", "0,0"] : ["1,1", "1,1", "1,0", "0,1"]
let frame = 0
inspector.updated.connect(() => {
  if (frame === 0 && !perFace) {
    const resources = inspector.resources
    const meshAccesses = resources.find(r => r.itemId === mesh.id).accesses
    const vertices = meshAccesses.filter(a => a.usage === "VertexBuffer")
    const indices = meshAccesses.filter(a => a.usage === "IndexBuffer")
    const output = resources.find(r => r.itemId === color.id).accesses[1]
    const depth = resources.find(r => r.itemId === depthStencil.id).accesses[1]
    if (vertices.length !== 2 || vertices[0].sourceId !== stream.items[0].id ||
        vertices[0].offset !== 0 || vertices[0].size !== 48 ||
        indices.length !== 2 || indices[0].offset !== 48 || indices[1].offset !== 60 ||
        indices[1].size !== 12 || indices[1].sourceId !== mesh.items[1].id ||
        output.usage !== "ColorAttachment" || output.access !== "Write" ||
        output.sourceId !== target.items[0].id || depth.usage !== "DepthStencilAttachment" ||
        depth.access !== "Read" || depth.sourceId !== target.items[1].id) {
      console.error("Unexpected draw access history " + JSON.stringify(resources))
      return
    }
  }
  const actual = new Float32Array(result.getData()).join()
  if (actual !== expected[frame]) {
    console.error("Expected " + expected[frame] + ", got " + actual)
    return
  }
  ++frame
  if (perFace) {
    const stencil = target.items[1]
    if (frame === 1) {
      stencil.stencilFrontReference = 7
      stencil.stencilBackReference = 0x25
    } else if (frame === 2) {
      // Only the preserved nibbles still match the clear value.
      stencil.stencilFrontReference = 0x2a
      stencil.stencilBackReference = 0x2a
      stencil.stencilFrontReadMask = 0x0f
      stencil.stencilBackReadMask = 0xf0
    } else if (frame === 3) {
      stencil.stencilFrontReadMask = 0xf0
      stencil.stencilBackReadMask = 0x0f
    }
  } else if (frame === 2) {
    // Shift the right triangle's indices onto the interleaved left vertices.
    draws[1].baseVertex = "-1"
  } else if (frame === 3) {
    // An indexed draw using only the vertex ID needs no vertex stream.
    draws[0].checked = false
    draws[1].vertexStreamId = 0
    draws[1].baseVertex = "0"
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
