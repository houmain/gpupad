// Check scalar, vector and image-based dispatches against actual shader invocations.
const inspector = app.inspector
const invalid = typeof invalidDispatch !== "undefined"
for (const helper of [() => getLocalSize(), () => divLocalSize(1)]) {
  try {
    helper()
  } catch (e) {
    if (e.message.includes("workGroups")) continue
    throw e
  }
  throw new Error("Dispatch helper accepted outside a dispatch expression")
}
const output = app.session.insert({
  type: "Texture", name: "Output", target: "Target2DArray", format: "RGBA8_UNorm",
  width: "19", height: "11", layers: "3", levels: "0",
})
if (typeof $ !== "undefined" || typeof item !== "undefined")
  throw new Error("Unexpected item API")

function checkSize(size, expected) {
  if (!Array.isArray(size) || size.join() !== expected ||
      size.x !== size[0] || size.y !== size[1] || size.z !== size[2] ||
      size.r !== size.x || size.g !== size.y || size.b !== size.z || size.w !== undefined)
    throw new Error("Expected size vector " + expected)
}
checkSize(output.$size, "19,11,1")
checkSize(output.getLevelSize(1), "9,5,1")
const viewport = output.openEditor().viewportSize
if (viewport.length !== 2 || viewport.x !== viewport[0] || viewport.y !== viewport[1])
  throw new Error("Unexpected viewport size")

// A selected layer changes the image extent, not the underlying texture.
const layer = app.session.insert({
  type: "Binding", name: "slice", bindingType: "Image", textureId: output.id,
  level: "1", layer: "2",
})
checkSize(layer.$size, "9,5,1")
if (layer.$value !== undefined || layer.$values !== undefined ||
    layer.$width !== 9 || layer.$height !== 5 || layer.$depth !== 1)
  throw new Error("Unexpected image layer extent")
layer.remove()

app.session.insert({
  type: "Group", inlineScope: true, items: [
    { type: "Texture", name: "Visible", width: '$("Output").width + 1' },
  ],
})
const scope = app.session.insert({
  type: "Group", name: "Scope", items: [
    { type: "Texture", name: "Output", width: "7" },
    { type: "Texture", name: "Private", width: '$("Output").width + $("Visible").width' },
  ],
})
scope.insert({ type: "Script", executeOn: "EveryEvaluation" }).setSource(`
this.nestedWidth = () => $("Output").width
`)
if (app.session.getItem("Scope/Private").$width !== 27)
  throw new Error("Unexpected nested scope")
const script = app.session.insert({ type: "Script", executeOn: "EveryEvaluation" })
script.setSource(`
globalThis.evaluations = 0
globalThis.imageLevel = 0
if ($("Output").width !== 19 || $("Visible").width !== 20 || nestedWidth() !== 7 ||
    app.session.getItem("Later").$width !== 11 || typeof globalThis.$ !== "undefined")
  throw new Error("Unexpected Script lookup")
for (const name of ["Private", "Later"]) {
  try {
    $(name)
  } catch (e) {
    if (e.message.includes("in scope")) continue
    throw e
  }
  throw new Error("Unexpected visibility of " + name)
}
let readOnly = false
try { $("Output").width = "1" } catch (e) { readOnly = e instanceof TypeError }
if (!readOnly) throw new Error("Writable Script view")
`)
const result = app.session.insert({
  type: "Buffer", items: [{ type: "Block", items: [{ type: "Field" }] }],
})
result.setData(new Uint32Array(1))
const program = app.session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
program.items[0].setSource(`#version 450
layout(local_size_x=4, local_size_y=3, local_size_z=2) in;
layout(rgba8,binding=0) writeonly uniform image2DArray dest;
layout(std430,binding=1) buffer Result { uint count; };
void main() {
    atomicAdd(count, 1u);
    ivec3 p = ivec3(gl_GlobalInvocationID);
    if (all(lessThan(p, imageSize(dest))))
        imageStore(dest, p, vec4(1));
}
`)
const image = level => ({ name: "dest", bindingType: "Image", textureId: output.id, level })
const set = app.session.insert({ type: "BindingSet", items: [image("1")] })
app.session.insert({ type: "Binding", bindingType: "BindingSet", bindingSetId: set.id })
app.session.insert({ type: "Binding", name: "Result", bindingType: "Buffer", bufferId: result.id })
const expected = []
function dispatch(workGroups, groups, items = []) {
  app.session.insert({ type: "Call", callType: "Compute", programId: program.id, workGroups, items })
  expected.push({ workGroups, groups })
}

if (invalid) {
  app.session.insert({ type: "Binding", name: "Cycle",
    values: ['app.session.getItem("Cycle").$values'] })
  dispatch('var n = 2; n * 3')
  dispatch('if (true) 3')
  dispatch('$("Output").width = 2')
  dispatch('$("dest").values')
  dispatch('$("Private").width')
  dispatch('$("Later").width')
  for (const expression of ["[]", "[1,2,3,4]", "-1", "1.5", "NaN", "Infinity",
                            "4294967296", "[1,null]", "divLocalSize(-1)", '$("missing").size'])
    dispatch(expression)
} else {
  dispatch('divLocalSize($("dest").size)', [3, 2, 2])
  dispatch('divLocalSize($("dest").size)', [1, 1, 2], [image("2")])
  // The expression must read the already resolved Image view exactly once.
  dispatch('$("dest").size', [9, 5, 3], [image("++imageLevel")])
  dispatch('$("dest").size', [9, 5, 3])
  dispatch('divLocalSize($("Output").getLevelSize(1))', [3, 2, 1])
  dispatch('$("Output").getLevelSize(2)', [4, 2, 1])
  dispatch('[$("Output").size.x, $("Output").getLevelSize(1).y, $("dest").size.z]', [19, 5, 3])
  dispatch('[$("dest").width, $("dest").height, $("dest").depth]', [9, 5, 3])
  dispatch('$("Output").layers', [3, 1, 1])
  dispatch('$("Output") === $("Output") && $("Output").name === "Output" ? 1 : 0', [1, 1, 1])
  dispatch('$("Visible").width', [20, 1, 1])
  dispatch("nestedWidth()", [7, 1, 1])
  dispatch("divLocalSize(9)", [3, 1, 1])
  dispatch("divLocalSize([8, 7])", [2, 3, 1])
  dispatch("divLocalSize(8, 7, 5)", [2, 3, 3])
  dispatch("[getLocalSize().y, divLocalSize(9).x, divLocalSize(8, 7, 5).z]", [3, 3, 3])
  dispatch("++evaluations", [1, 1, 1])
  dispatch("0", [0, 1, 1])
}
app.session.insert({ type: "Texture", name: "Later", width: "11" })
inspector.updated.connect(() => {
  try {
    const calls = inspector.calls
    if (calls.length !== expected.length) throw new Error("Missing dispatches")
    let count = 0
    calls.forEach((call, i) => {
      const p = call.properties
      const { workGroups, groups } = expected[i]
      if (p.workGroups.expression !== workGroups) throw new Error("Unexpected expression")
      if (invalid) {
        if ("value" in p.workGroups) throw new Error("Accepted " + workGroups)
        return
      }
      const invocations = [groups[0] * 4, groups[1] * 3, groups[2] * 2]
      count += invocations[0] * invocations[1] * invocations[2]
      if (p.workGroups.value.join() !== groups.join() || p.localSize.value.join() !== "4,3,2" ||
          p.invocationCount.value.join() !== invocations.join())
        throw new Error("Unexpected dispatch " + JSON.stringify(p))
    })
    const actual = new Uint32Array(result.getData())[0]
    if (actual !== count) throw new Error("Expected " + count + " invocations, got " + actual)
    console.log(invalid ? "Dispatch validation passed" : "Dispatch passed")
  } catch (e) {
    console.error(e.message, e.stack)
  }
})
