// Sampling and copying must preserve lower levels until GenerateMipmaps runs.
const inspector = app.inspector
function compute(source) {
  const program = app.session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
  program.items[0].setSource("#version 450\nlayout(local_size_x=1) in;\n" + source)
  return program.id
}
function texture(levels = "", fileName = "") {
  return app.session.insert({
    type: "Texture", width: "4", height: "4", format: "RGBA8_UNorm", levels, fileName,
  }).id
}
const samplerId = app.session.insert({ type: "Sampler", mipFilter: "Nearest" }).id
const write = compute(`
layout(rgba8,binding=0) writeonly uniform image2D dest;
void main() { imageStore(dest, ivec2(0), vec4(0, 1, 0, 1)); }
`)
const read = compute(`
layout(binding=0) uniform sampler2D pixels;
layout(std430,binding=1) buffer Result { vec4 value; };
void main() {
    int n = textureQueryLevels(pixels);
    value = vec4(texelFetch(pixels, ivec2(0), n - 1).rgb, n);
}
`)
const checks = []
function check(textureId, expected) {
  const result = app.session.insert({
    type: "Buffer", items: [{ type: "Block", items: [{ type: "Field" }] }],
  })
  result.setData(new Float32Array(4))
  app.session.insert({
    type: "Call", callType: "Compute", programId: read, items: [
      { name: "pixels", bindingType: "Texture", textureId, samplerId },
      { name: "Result", bindingType: "Buffer", bufferId: result.id },
    ],
  })
  checks.push({ result, expected })
}
const textureId = texture("0")
app.session.insert({
  type: "Call", callType: "Compute", programId: write,
  items: [{ name: "dest", bindingType: "Image", textureId, level: "2" }],
})
app.session.insert({ type: "Call", callType: "Clear", resourceId: textureId, clearColor: "#ffff0000" })
const copy = texture("1 + 2")
app.session.insert({ type: "Call", callType: "Copy", fromResourceId: textureId, resourceId: copy })
check(copy, [0, 1, 0, 3])
app.session.insert({ type: "Call", callType: "GenerateMipmaps", resourceId: textureId })
check(textureId, [1, 0, 0, 3])
// The two mipmap passes on the same item must target different resources.
app.session.insert({ type: "Call", callType: "Swap", resourceId: textureId, fromResourceId: copy })
app.session.insert({ type: "Call", callType: "Clear", resourceId: textureId, clearColor: "#ff0000ff" })
app.session.insert({ type: "Call", callType: "GenerateMipmaps", resourceId: textureId })
check(textureId, [0, 0, 1, 3])
check(copy, [1, 0, 0, 3])
const single = texture()
app.session.insert({ type: "Call", callType: "Clear", resourceId: single, clearColor: "#ff000000" })
app.session.insert({ type: "Call", callType: "GenerateMipmaps", resourceId: single })
check(single, [0, 0, 0, 1])
app.writeTextFile("blue.ppm", "P3\n4 4\n255\n" + "0 0 255\n".repeat(16))
check(texture("", "blue.ppm"), [0, 0, 1, 3])
check(texture("2", "blue.ppm"), [0, 0, 1, 2])

// Single-level containers are authored textures too. The smaller levels
// of the full KTX are deliberately different from a filtered red base.
function ktx(name, levels) {
  const words = [
    0x58544bab, 0xbb313120, 0x0a1a0a0d, 0x04030201,
    0x1401, 1, 0x1908, 0x8058, 0x1908, 4, 4, 0, 0, 1, levels, 0,
    64, ...Array(16).fill(0xff0000ff),
  ]
  if (levels === 3) words.push(16, ...Array(4).fill(0xff00ff00), 4, 0xffff0000)
  if (!app.writeBinaryFile(name, new Uint32Array(words))) throw new Error("Write KTX")
}
ktx("single.ktx", 1)
ktx("authored.ktx", 3)
check(texture("", "single.ktx"), [1, 0, 0, 1])
check(texture("", "authored.ktx"), [0, 0, 1, 3])
check(texture("2", "authored.ktx"), [0, 1, 0, 2])

inspector.updated.connect(() => {
  const accesses = inspector.resources.find(r => r.itemId === textureId).accesses
  const generated = accesses.filter(a => a.usage === "GenerateMipmaps")
  if (accesses[1].usage !== "Clear" || accesses[1].levelCount !== 1 ||
      accesses[2].usage !== "Copy" || accesses[2].otherResourceId !== copy ||
      accesses[2].levelCount !== 3 || generated.length !== 4 ||
      generated[0].access !== "Read" || generated[0].baseLevel !== 0 || generated[0].levelCount !== 1 ||
      generated[1].access !== "Write" || generated[1].baseLevel !== 1 || generated[1].levelCount !== 2 ||
      generated[0].invocationId !== generated[1].invocationId) {
    console.error("Unexpected mip access history " + JSON.stringify(accesses))
    return
  }
  for (const { result, expected } of checks) {
    const actual = new Float32Array(result.getData())
    if (!expected.every((v, i) => v === actual[i])) {
      console.error("Expected " + expected + ", got " + actual.join())
      return
    }
  }
  console.log("Mipmaps passed")
})
