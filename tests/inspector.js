// gpupad --headless --strict --verbose tests/inspector.js
// Run in a new session. Change the renderer before creating the program
// to exercise other backends.
function check(value, message) {
  if (!value)
    throw new Error(message)
}

const inspector = app.inspector
check(app.inspector === inspector, "Unstable inspector")
check(!inspector.available && !inspector.outdated && !inspector.calls.length && !inspector.resources.length,
  "Reading the inspector started an evaluation")

const dest = app.session.insert({
  type: "Texture", name: "Dest", width: "2", height: "1", format: "RGBA8_UNorm",
})
const program = app.session.insert({
  type: "Program", items: [{ shaderType: "Compute" }],
})
program.items[0].setSource(`#version 450
layout(local_size_x=1) in;
layout(rgba8,binding=0) uniform writeonly image2D dest;
layout(std140,binding=1) uniform Params { float amount; };
void main() {
  imageStore(dest, ivec2(gl_GlobalInvocationID.xy), vec4(amount, 1, 1, 1));
}
`)
app.session.insert({
  type: "Binding", bindingType: "Image", name: "dest", textureId: dest.id,
})

function reference(set) {
  return { name: "Parameters", bindingType: "BindingSet", bindingSetId: set.id }
}
const inner = app.session.insert({
  type: "BindingSet", items: [{ name: "Params.amount", values: ["1/4"] }],
})
const outer = app.session.insert({ type: "BindingSet", items: [reference(inner)] })
const group = app.session.insert({
  type: "CallGroup", name: "Compute Group", programId: program.id,
  items: [
    { callType: "Compute", name: "Compute", workGroups: "1+1", items: [reference(outer)] },
    { callType: "Compute", checked: false },
  ],
})
const loop = app.session.insert({
  type: "Group", name: "Loop", iterations: "2", items: [
    { type: "Group", iterations: "2", items: [
      { type: "Call", callType: "Invoke", callGroupId: group.id,
        items: [{ name: "Params.amount", values: ["1"] }] },
      // An empty final group must still close both enclosing loops.
      { type: "Group", name: "Empty" },
    ] },
  ],
})
for (const iterations of ["0", "1 - 1"]) app.session.insert({
  type: "Group", iterations, items: [
    { type: "Binding", name: "Unused", values: ["unreachable()"] },
    { type: "Call", callType: "Invoke", callGroupId: group.id,
      items: [{ name: "Local", values: ["unreachable()"] }] },
  ],
})
const innerLoop = loop.items[0]
const node = innerLoop.items[0]
const leaf = group.items[0]
let currentChanges = 0, selectionChanges = 0
app.currentItemChanged.connect(() => ++currentChanges)
app.selectionChanged.connect(() => ++selectionChanges)
leaf.select()
check(app.currentItem.id === leaf.id && app.selection[0].id === leaf.id, "Selection")
check(currentChanges && selectionChanges, "Missing selection signal")
node.activate()
check(app.currentItem.id === group.id, "CallGroup activation")
leaf.items[0].activate()
check(app.currentItem.id === outer.id, "BindingSet activation")

let retained, retainedResource
inspector.updated.connect(() => {
  try {
    check(inspector.available && !inspector.outdated, "Expected current snapshot")
    const calls = inspector.findCalls(leaf.id)
    if (retained) {
      check(retainedResource.name === "Dest" && retainedResource.item.name === "Renamed" &&
        retainedResource.accesses.length === 4 && inspector.resources[0].name === "Renamed",
        "Retained resource metadata and accesses")
      // Read the retained invocation's details for the first time after the edit.
      const before = retained.properties.workGroups
      const after = calls[0].properties.workGroups
      check(before.expression === "1+1" && before.value.join() === "2,1,1" && before.sourceId === leaf.id,
        "Retained dispatch parameters")
      check(after.expression === "1" && after.value.join() === "1,1,1", "Updated dispatch parameters")
      const old = retained.bindings.find(b => b.name === "Params.amount")
      const current = calls[0].bindings.find(b => b.name === "Params.amount")
      check(old.values[0] === 0.25 && current.values[0] === 0.75, "Snapshot uniform values")
      check(old.status === "Bound" && old.overridden[0].values[0] === 1,
        "Retained binding history")
      check(old.variables[0].type === "float", "Retained shader metadata")
      // Change selection while the render thread is alive, then leave an
      // item selected when the session is cleared during shutdown.
      const previous = selectionChanges
      for (let i = 0; i < 200; ++i) {
        leaf.select()
        outer.select()
      }
      check(selectionChanges === previous + 400 && app.currentItem.id === outer.id,
        "Selection updates after evaluation")
      console.log("Inspector passed")
      return
    }
    const all = inspector.calls
    const resources = inspector.resources
    check(resources.length === 1 && resources[0].itemId === dest.id, "Unexpected resources")
    retainedResource = resources[0]
    const accesses = inspector.resources[0].accesses
    check(accesses.length === calls.length && accesses.every((a, i) =>
      a.invocationId === calls[i].id && a.usage === "Image" &&
      a.sourceId === calls[i].bindings.find(b => b.name === "dest").bindingId),
      "Only executed leaf invocations should access Dest")
    check(calls.length === 4 && all.length === 12, "Expansion")
    let selected
    inspector.callRevealRequested.connect(invocation => selected = invocation)
    calls[2].reveal()
    check(selected.callId === leaf.id && selected.invocations[0] === node.id &&
      selected.iterations.map(it => it.index).join() === "1,0" &&
      app.currentItem.id === outer.id, "Invocation reveal")
    check(!inspector.findCalls(program.id).length, "Unexpected call")
    for (let i = 0; i < calls.length; ++i) {
      const call = calls[i]
      const parent = all[call.parentId - 1]
      check(parent.children[0] === call.id && parent.callId === node.id, "Hierarchy")
      check(call.item.id === leaf.id && call.invocations[0] === node.id, "Source")
      const iterations = call.iterations
      check(iterations.length === 2 &&
        iterations[0].groupId === loop.id && iterations[0].index === Math.floor(i / 2) &&
        iterations[1].groupId === innerLoop.id && iterations[1].index === i % 2, "Iterations")
      check(parent.properties.callGroupId.value === group.id, "Group reference")
      const skipped = all[call.id].properties.workGroups
      check(skipped.expression === "1" && !("value" in skipped), "Skipped dispatch parameters")
      check(call.interface.stages.length === 1, "Compute interface")
      check(!("messages" in call), "Diagnostics belong to app.messages")
      check(call.status === "Executed" && all[call.id].status === "Skipped", "Status")
      if (i === calls.length - 1) {
        retained = call
        continue
      }
      check(call.properties.programId.value === program.id, "Inherited program")
      check(call.properties.programId.sourceId === group.id, "Resource origin")
      check(call.properties.workGroups.value.join() === "2,1,1", "Dispatch dimensions")
      check(call.bindings.length === 2, "Binding count")
      const parentImage = parent.bindings.find(b => b.name === "dest")
      check(parentImage.status === "Additional" &&
        call.bindings.find(b => b.name === "dest").status === "Bound",
        "Shared image has invocation-specific status")
      const stage = app.session.renderer === "OpenGL" ? "Linked" : "Compute"
      const image = call.bindings.find(b => b.name === "dest").variables
      check(!parentImage.variables && image.length === 1 && image[0].stage === stage &&
        image[0].type === "image2D" && image[0].binding === 0, "Image reflection " + JSON.stringify(image))
      const uniform = call.bindings.find(b => b.name === "Params.amount")
      check(uniform.status === "Bound" && uniform.values[0] === 0.25, "Evaluated uniform")
      const variable = uniform.variables[0]
      check(variable.stage === stage && variable.type === "float" && variable.offset === 0 &&
        variable.binding >= 0 && !uniform.overridden[0].variables, "Uniform reflection")
      check(uniform.bindingSetIds.join() === [outer.id, inner.id].join(), "Nested sets")
      check(uniform.referenceIds.join() === [leaf.items[0].id, outer.items[0].id].join(),
        "References")
      check(uniform.overridden[0].bindingId === node.items[0].id, "Overrides")
    }
    leaf.name = "Changed"
    dest.name = "Renamed"
    leaf.workGroups = "1"
    check(inspector.outdated && calls[0].name === "Compute", "Snapshot stability")
    inner.items[0].values = ["0.75"]
    app.evaluate()
  } catch (e) {
    console.error(e.message, e.stack)
  }
})
