// Compare the allocation seen by a shader with the size used for dispatch.
const inspector = app.inspector
const width = app.session.insert({ type: "Binding", name: "Width", values: ["13"] })
const source = app.session.insert({ type: "Texture", name: "Source", height: "7" })
const unused = app.session.insert({ type: "Texture", name: "Unused", width: "1" })
const pair = app.session.insert({ type: "Group", name: "Pair", items: [
  { type: "Texture", name: "First" }, { type: "Texture", name: "Second" },
] })
const pixels = app.session.insert({
  type: "Texture", name: "Pixels", width: '$("Width").value', height: '$("Source").height',
})
app.session.insert({ type: "Script", executeOn: "EveryEvaluation" }).setSource(`
  globalThis.step = (globalThis.step || 0) + 1
  if (step === 1) globalThis.saved = app.session.getItem("Unused")
  if (step === 2) app.session.getItem("Pixels").width = "23"
  if (step === 3) app.session.getItem("Pixels").width = '$("Width").value'
  if (step === 6 && (saved.width !== "37" || saved.$width !== 37))
    throw new Error("Manual evaluation used an outdated session snapshot")
  if (step === 7 && app.session.getItem("Pair").items[0].name !== "Second")
    throw new Error("Reordered children did not reach the Script")
`)
const result = app.session.insert({
  type: "Buffer", items: [{ type: "Block", items: [{ type: "Field" }] }],
})
result.setData(new Int32Array(2))
const program = app.session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
program.items[0].setSource(`#version 450
layout(local_size_x=1) in;
layout(binding=0) uniform sampler2D pixels;
layout(std430,binding=1) buffer Result { ivec2 size; };
void main() {
    if (all(equal(gl_GlobalInvocationID, uvec3(0))))
        size = textureSize(pixels, 0);
}
`)
app.session.insert({
  type: "Call", callType: "Compute", programId: program.id, workGroups: '$("Pixels").size',
  items: [
    { name: "pixels", bindingType: "Texture", textureId: pixels.id },
    { name: "Result", bindingType: "Buffer", bufferId: result.id },
  ],
})

const expected = ["13,7", "23,7", "13,7", "29,7", "29,11", "29,11", "29,11"]
let index = 0
inspector.updated.connect(() => {
  const actual = new Int32Array(result.getData()).join()
  const groups = inspector.calls[0].properties.workGroups.value.join()
  if (actual !== expected[index] || groups !== expected[index] + ",1") {
    console.error("Evaluation " + index + " expected " + expected[index] +
                  ", got " + actual + " with dispatch " + groups)
    return
  }
  switch (++index) {
    case 3: width.value = "29"; break
    case 4: source.height = "11"; break
    case 5: unused.width = "37"; break
    case 6: pair.replaceItems([pair.items[1], pair.items[0]]); break
    case 7: console.log("Invalidation passed"); return
  }
  app.evaluate()
})
