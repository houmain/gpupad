const inspector = app.inspector
const texture = app.session.insert({
  type: "Texture", name: "History", format: "R32F", width: "1", height: "1",
})
function buffer(name, count) {
  return app.session.insert({
    type: "Buffer", name, items: [{ type: "Block", rowCount: String(count), items: [{ type: "Field" }] }],
  })
}
const state = buffer("State", 1)
state.setData(new Float32Array(1))
const result = buffer("Result", 2)
result.setData(new Float32Array(2))
const program = app.session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
program.items[0].setSource(`#version 450
layout(local_size_x=1) in;
layout(binding=0) uniform sampler2D previous;
layout(r32f, binding=1) writeonly uniform image2D dest;
layout(std430, binding=2) readonly buffer Prior { float oldValue; };
layout(std430, binding=3) writeonly buffer StateOut { float newValue; };
layout(std430, binding=4) buffer Result { float data[]; };
layout(r32f, binding=5) readonly uniform imageBuffer priorTexels;
void main() {
    float x = texelFetch(previous, ivec2(0), 0).r + 1.0;
    float y = oldValue == imageLoad(priorTexels, 0).r ? oldValue + 2.0 : -1.0;
    imageStore(dest, ivec2(0), vec4(x));
    newValue = y;
    data[0] = x;
    data[1] = y;
}
`)
app.session.insert({
  type: "Call", callType: "Clear", resourceId: texture.id,
  executeOn: "ResetEvaluation", clearColor: "#ff000000",
})
app.session.insert({
  type: "Call", callType: "Clear", resourceId: state.id, executeOn: "ResetEvaluation",
})
// Neither disabled calls nor unused definitions contribute to the layout.
const unused = { type: "Call", callType: "AdvanceHistory", resourceId: texture.id, historyLength: 3 }
app.session.insert(Object.assign({}, unused, { checked: false }))
app.session.insert({ type: "CallGroup", items: [unused] })
// Resolve both dimensions before either advance is encountered.
const dependent = app.session.insert({
  type: "Texture", width: '1 + $("History").historyLength', height: '1 + $("State").historyLength',
})
app.session.insert({ type: "Call", callType: "Clear", resourceId: dependent.id })

const pass = app.session.insert({
  type: "Group", condition: "app.frame !== 1", iterations: "app.frame === 0 ? 2 : 1",
})
const advance = pass.insert({
  type: "Call", callType: "AdvanceHistory", resourceId: texture.id, historyLength: 2,
})
const advanceState = pass.insert({ type: "CallGroup", items: [
  { type: "Call", callType: "AdvanceHistory", resourceId: state.id, historyLength: 2 },
] })
pass.insert({ type: "Call", callType: "Invoke", callGroupId: advanceState.id })
const historyIndex = 'app.frame === 2 ? $("History").historyLength : 1'
const compute = pass.insert({
  type: "Call", callType: "Compute", programId: program.id, workGroups: "1",
  items: [
    { name: "previous", bindingType: "Texture", textureId: texture.id, historyIndex },
    { name: "dest", bindingType: "Image", textureId: texture.id },
    { name: "Prior", bindingType: "BufferBlock", blockId: state.items[0].id, historyIndex },
    { name: "priorTexels", bindingType: "TextureBuffer", bufferId: state.id, imageFormat: "r32f", historyIndex },
    { name: "StateOut", bindingType: "Buffer", bufferId: state.id },
    { name: "Result", bindingType: "Buffer", bufferId: result.id },
  ],
})

// Two advances, skip, read the older version, read the newest, reset.
const expected = [
  [2, 1, 0, 0, -1],
  [2, 1, 1, 1, -1],
  [2, 2, 0, 2, 2],
  [3, 3, 0, 1, 3],
  [2, 1, 0, 0, -1],
]
let index = 0
function check(value, what) {
  if (!value)
    throw new Error("Evaluation " + index + ": " + what)
}
inspector.updated.connect(() => {
  try {
    const [x, updates, ...ages] = expected[index]
    if (index === 0) {
      const clear = inspector.calls.find(c => c.callType === "Clear").properties
      check(clear.resourceId.value === texture.id && clear.clearColor.value === "#ff000000",
            "texture clear properties")
    }
    const layout = inspector.resources.find(r => r.itemId === dependent.id)
    check(layout.width === 3 && layout.height === 3, "dependent texture " + layout.width + "x" + layout.height)
    const data = new Float32Array(result.getData())
    check(data[0] === x && data[1] === x * 2, "GPU results " + data.join())
    for (const item of [texture, state]) {
      check(item.$historyLength === 2 && item.$historyUpdates === updates,
            "history length and updates " + item.$historyLength + ", " + item.$historyUpdates)
      const actual = ages.map((_, i) => item.getHistoryAge(i))
      check(actual.join() === ages.join(), "ages " + actual)
      const resource = inspector.resources.find(r => r.itemId === item.id)
      if (index === 1) {
        check(!resource, "skipped history")
        continue
      }
      const version = index === 2 ? 2 : 1
      check(resource.historyLength === 2 && resource.accesses.some(a => a.usage === "AdvanceHistory")
            && resource.accesses.some(a => a.historyIndex === version), "resource accesses " + JSON.stringify(resource.accesses))
      if (item === state)
        check(resource.accesses.some(a => a.usage === "Image" && a.historyIndex === version && a.size === 4),
              "typed buffer history")
      const bindings = inspector.findCalls(compute.id)[0].bindings
      check(bindings.find(b => b.name === (item === texture ? "previous" : "Prior")).historyIndex === version,
            "binding history index")
      check(inspector.findCalls(advance.id)[0].properties.historyLength.value === 2, "advance properties")
    }
    // Saving and deleting a preset must preserve the accumulated GPU data.
    if (index === 0)
      app.session.custom = { controlPresets: [{ name: "Test", controls: {} }] }
    if (index === 2)
      app.session.custom = {}
    if (++index === expected.length)
      console.log("Resource history passed")
    else
      app.evaluate(index === 4)
  } catch (error) {
    console.error(error.message, error.stack)
  }
})
