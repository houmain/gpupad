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
    console.log("View validation passed")
    return
  }
  const data = new Float32Array(result.getData())
  const b = inspector.calls[1].bindings.find(b => b.name === "pixels")
  if (data.join() !== "1,2,1,1" || !b || b.baseLevel !== 1 || b.levelCount !== 1 ||
      b.baseLayer !== 1 || b.layerCount !== 1)
    console.error("Unexpected view " + data.join() + " " + JSON.stringify(b))
  else
    console.log("Texture views passed")
})
