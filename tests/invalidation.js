// Compare the allocation seen by a shader with the size used for dispatch.
const inspector = app.inspector
const width = app.session.insert({ type: "Binding", name: "Width", values: ["13"] })
const gain = app.session.insert({ type: "Binding", name: "Gain", values: ["2"] })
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
  if (step === 1) {
    globalThis.saved = app.session.getItem("Unused")
    globalThis.savedGain = app.session.getItem("Gain")
  }
  if (step === 8 && (savedGain.value !== "3 + 4" || savedGain.$value !== 7))
    throw new Error("Retained Uniform did not receive the new expression")
  if (step === 10 && savedGain.custom.scale !== 2)
    throw new Error("Retained Binding did not receive custom properties")
  if (step === 11 && app.session.custom.extra !== 4)
    throw new Error("Session custom properties did not reach the Script")
  if (step === 2) app.session.getItem("Pixels").width = "23"
  if (step === 3) app.session.getItem("Pixels").width =
    '$("Width").value + (app.session.custom.extra || 0)'
  if (step === 6 && (saved.width !== "37" || saved.$width !== 37))
    throw new Error("Manual evaluation used an outdated session snapshot")
  if (step === 7 && app.session.getItem("Pair").items[0].name !== "Second")
    throw new Error("Reordered children did not reach the Script")
`)
const result = app.session.insert({
  type: "Buffer", items: [{ type: "Block", items: [{ type: "Field" }] }],
})
result.setData(new Int32Array(3))
const program = app.session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
program.items[0].setSource(`#version 450
layout(local_size_x=1) in;
layout(binding=0) uniform sampler2D pixels;
layout(std430,binding=1) buffer Result { ivec2 size; int gain; };
layout(std140,binding=2) uniform Params { int amount; };
void main() {
    if (all(equal(gl_GlobalInvocationID, uvec3(0)))) {
        size = textureSize(pixels, 0);
        gain = amount;
    }
}
`)
app.session.insert({
  type: "Call", callType: "Compute", programId: program.id, workGroups: '$("Pixels").size',
  items: [
    { name: "pixels", bindingType: "Texture", textureId: pixels.id },
    { name: "Result", bindingType: "Buffer", bufferId: result.id },
    { name: "Params.amount", values: ['$("Gain").value * ($("Gain").custom.scale || 1)'] },
  ],
})

const cached = app.session.insert({ type: "Group", cacheKey: "1", items: [
  { type: "Call", callType: "Evaluate", code: "void 0" },
] })
const keyed = app.session.insert({ type: "Group", cacheKey: '$("Gain").custom.scale || 1', items: [
  { type: "Call", callType: "Evaluate", code: "void 0" },
] })
const expected = ["13,7", "23,7", "13,7", "29,7", "29,11", "29,11", "29,11", "29,11",
                  "31,11", "31,11", "35,11", "35,11"]
let index = 0
inspector.updated.connect(() => {
  const [x, y, amount] = new Int32Array(result.getData())
  const actual = [x, y].join()
  const status = inspector.findCalls(cached.items[0].id)[0].status
  const keyedStatus = inspector.findCalls(keyed.items[0].id)[0].status
  const cachedHit = [7, 9, 11].includes(index)
  const keyedHit = (index === 7 || index === 11)
  if (amount !== (index < 7 ? 2 : index < 9 ? 7 : 14)
      || status !== (cachedHit ? "Skipped" : "Executed")
      || keyedStatus !== (keyedHit ? "Skipped" : "Executed")) {
    console.error("Uniform or layout invalidation", index, amount, status, keyedStatus)
    return
  }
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
    case 7: gain.value = "3 + 4"; break
    case 8: width.value = "31"; break
    case 9: gain.custom = { scale: 2 }; break
    case 10: app.session.custom = { extra: 4 }; break
    case 11: app.session.custom = { extra: 4, title: "Test" }; break
    case 12: console.log("Invalidation passed"); return
  }
  app.evaluate()
})
