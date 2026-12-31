// Bindless storage blocks use indexed Texture Bindings unless a Buffer is supplied.
const inspector = app.inspector
const session = app.session
const invalid = typeof invalidArrays !== "undefined"
const pixels = session.insert({ type: "Texture", name: "Pixels", format: "RGBA8_UNorm",
  width: "2", height: "1", levels: "2" })
pixels.setData(new Uint8Array([255, 0, 0, 255, 0, 255, 0, 255]))
const clamp = session.insert({ type: "Sampler", wrapModeX: "ClampToEdge" })

function program(block, body) {
  const p = session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
  p.items[0].setSource(`#version 450
#extension GL_ARB_bindless_texture : require
layout(local_size_x=1) in;
layout(std430) readonly buffer ${block};
layout(std430) buffer Result { vec4 value; };
void main() { ${body} }
`)
  return p.id
}
const table = program("Table { sampler2D textures[]; } source", `
    int last = source.textures.length() - 1;
    value = vec4(source.textures.length(), textureSize(source.textures[0], 0).x,
        textureLod(source.textures[0], vec2(1.125, .5), 0).r,
        textureLod(source.textures[last], vec2(1.125, .5), 0).r);`)

function dispatch(programId, items) {
  const result = session.insert({ type: "Buffer", items: [
    { type: "Block", items: [{ type: "Field", count: 4, dataType: "Float" }] },
  ] })
  result.setData(new Float32Array(4))
  session.insert({ type: "Call", callType: "Compute", programId, items: [
    ...items, { name: "Result", bindingType: "Buffer", bufferId: result.id },
  ] })
  return result
}
function texture(i, samplerId = 0, level = 0) {
  return { name: "textures[" + i + "]", bindingType: "Texture",
    textureId: pixels.id, samplerId, baseLevel: String(level), levelCount: "1" }
}

if (invalid) {
  dispatch(table, [texture(0), texture(2)])
  const mixed = program("Mixed { float scale; sampler2D textures[]; }",
    "value = scale * textureLod(textures[0], vec2(.5), 0);")
  dispatch(mixed, [texture(0)])
  const wrongType = program("Wrong { sampler3D textures[]; }",
    "value = textureLod(textures[0], vec3(.5), 0);")
  dispatch(wrongType, [texture(0)])
  inspector.updated.connect(() => {
    if (inspector.calls.map(c => c.status).join() === "Failed,Failed,Failed")
      console.log("Bindless validation passed")
  })
} else {
  const count = 33
  const inputs = Array.from({ length: count }, (_, i) => texture(i, i === count - 1 ? clamp.id : 0))
  const many = dispatch(table, inputs)
  const one = dispatch(table, [texture(0, 0, 1)])

  const manual = session.insert({ type: "Buffer", name: "Handles", items: [
    { type: "Block", items: [{ type: "Field", dataType: "Uint64" }] },
  ] })
  session.insert({ type: "Script", executeOn: "EveryEvaluation" }).setSource(`
    const handle = app.session.getItem("Pixels").getDeviceHandle()
    app.session.getItem("Handles").setData(new Uint64Array([handle]))
  `)
  const override = dispatch(table, [texture(2),
    { name: "Table", bindingType: "Buffer", bufferId: manual.id }])

  let updates = 0
  function checkResults() {
    const actual = b => new Float32Array(b.getData())
    const values = actual(many)
    if (values.join() !== [count, 2, 1, updates === 2 ? 1 : 0].join() ||
        actual(one)[0] !== 1 || actual(one)[1] !== 1 ||
        actual(override)[0] !== 1 || actual(override)[1] !== 2)
      throw new Error("Unexpected samples " + [values, actual(one), actual(override)].join(" / "))
    const bindings = inspector.calls[0].bindings
    for (const input of inputs) {
      const b = bindings.find(b => b.name === input.name)
      if (b?.status !== "Bound" || !b.samplerUsed || b.samplerId !== input.samplerId ||
          b.variables?.[0]?.type !== "sampler2D")
        throw new Error("Missing texture binding " + JSON.stringify(b))
    }
  }
  inspector.updated.connect(() => {
    try {
      checkResults()
    } catch (e) {
      console.error(e.message, e.stack)
      return
    }
    if (++updates === 2)
      clamp.wrapModeX = "Repeat"
    if (updates < 3)
      app.evaluate()
    else
      console.log("Bindless textures passed")
  })
}
