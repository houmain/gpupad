// Reduce a single layer of an array into a disjoint level of the same texture.
const inspector = app.inspector
const invalid = typeof invalidViews !== "undefined"
const textureId = app.session.insert({
  type: "Texture", target: "Target2DArray", format: "RGBA8_UNorm",
  width: "8", height: "4", layers: "3", levels: "0",
}).id
const samplerId = app.session.insert({ type: "Sampler", mipFilter: "Nearest" }).id
// The first allocation of a separate image must preserve the sampled view.
const outputId = app.session.insert({
  type: "Texture", target: "Target2DArray", format: "RGBA8_UNorm",
  width: "2", height: "1", layers: "2",
}).id
const result = app.session.insert({
  type: "Buffer", items: [{ type: "Block", items: [{ type: "Field" }] }],
})
result.setData(new Float32Array(4))

function dispatch(source, items) {
  const p = app.session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
  p.items[0].setSource("#version 450\nlayout(local_size_x=1) in;\n" + source)
  app.session.insert({ type: "Call", callType: "Compute", programId: p.id, items })
}
const image = level => ({ name: "dest", bindingType: "Image", textureId, level })
const pixels = baseLevel => ({
  name: "pixels", bindingType: "Texture", textureId, samplerId, baseLevel,
  levelCount: "1", baseLayer: "1", layerCount: "1",
})
dispatch(`
layout(rgba8,binding=0) writeonly uniform image2DArray dest;
void main() { imageStore(dest, ivec3(0,0,1), vec4(1,0,0,1)); }
`, [image("1")])
dispatch(`
layout(binding=0) uniform sampler2DArray pixels;
layout(rgba8,binding=1) writeonly uniform image2DArray dest;
void main() {
    vec4 c = texelFetch(pixels, ivec3(0), 0);
    imageStore(dest, ivec3(0,0,1), c.grba);
}
`, [pixels("1"), image(invalid ? "1" : "1+1")])
dispatch(`
layout(binding=0) uniform sampler2DArray pixels;
layout(rgba8,binding=2) writeonly uniform image2DArray writtenImage;
layout(std430,binding=1) buffer Result { vec4 value; };
void main() {
    value = vec4(texelFetch(pixels, ivec3(0), 0).g, textureSize(pixels, 0));
    imageStore(writtenImage, ivec3(0), value);
}
`, [pixels(invalid ? "4" : "2"),
    { name: "Result", bindingType: "Buffer", bufferId: result.id },
    { name: "writtenImage", bindingType: "Image", textureId: outputId }])
inspector.updated.connect(() => {
  if (invalid) {
    if (inspector.resources.some(r => r.accesses.some(a =>
      inspector.calls[a.invocationId - 1].status !== "Executed"))) {
      console.error("Failed invocation recorded an access")
      return
    }
    console.log("View validation passed")
    return
  }
  const data = new Float32Array(result.getData())
  const resources = inspector.resources
  const texture = resources.find(r => r.itemId === textureId)
  const accesses = texture.accesses
  const imageAccess = testRenderer === "OpenGL" ? "ReadWrite" : "Write"
  if (texture.type !== "Texture" || texture.target !== "Target2DArray" ||
      texture.format !== "RGBA8_UNorm" || texture.width !== 8 || texture.height !== 4 ||
      texture.layers !== 3 || texture.levels !== 4 || texture.samples !== 1 ||
      texture.byteSize !== (32 + 8 + 2 + 1) * 3 * 4 ||
      accesses.length !== 4 || accesses[1].invocationId !== inspector.calls[1].id ||
      accesses[1].access !== "Read" || accesses[1].baseLayer !== 1 || accesses[1].layerCount !== 1 ||
      accesses[1].baseLevel !== 1 || accesses[1].levelCount !== 1 ||
      accesses[2].baseLevel !== 2 || accesses[2].layerCount !== 3 || accesses[2].access !== imageAccess) {
    console.error("Unexpected texture metadata or ranges " + JSON.stringify(texture))
    return
  }
  const buffer = resources.find(r => r.itemId === result.id)
  const storage = buffer.accesses[0]
  if (buffer.type !== "Buffer" || buffer.byteSize !== 16 || storage.usage !== "StorageBuffer" ||
      storage.offset !== 0 || storage.size !== 16 || storage.access !== "ReadWrite") {
    console.error("Unexpected storage range " + JSON.stringify(buffer))
    return
  }
  const b = inspector.calls[1].bindings.find(b => b.name === "pixels")
  if (data.join() !== "1,2,1,1" || !b || b.baseLevel !== 1 || b.levelCount !== 1 ||
      b.baseLayer !== 1 || b.layerCount !== 1)
    console.error("Unexpected view " + data.join() + " " + JSON.stringify(b))
  else
    console.log("Texture views passed")
})
