// gpupad --headless --strict --verbose tests/resolution.js
// Also run with --set broken 1 before the filename. Expect two BindingSet
// errors, a missing Image binding and "Resolution passed" in that run.
function check(ok, message) {
  if (!ok) throw new Error(message)
}

const inspector = app.inspector
const invalid = typeof broken !== "undefined"
const dest = app.session.insert({ type: "Texture", format: "RGBA8_UNorm", width: "1", height: "1" })
const program = app.session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
program.items[0].setSource(`#version 450
layout(local_size_x=1) in;
layout(rgba8,binding=0) uniform writeonly image2D dest;
layout(std140,binding=1) uniform Params { float amount; };
void main() { imageStore(dest, ivec2(0), vec4(amount)); }
`)
app.session.insert({ type: "Binding", name: "dest", bindingType: "Image", textureId: dest.id })

function reference(id) {
  return { name: "Material", bindingType: "BindingSet", bindingSetId: id }
}

const base = app.session.insert({
  type: "BindingSet", items: [{ name: "Params.amount", values: ["0.25"] }],
})
const material = app.session.insert({
  type: "BindingSet", items: [reference(base.id), reference(base.id)],
})
// An uninvoked group must neither evaluate its uniforms nor validate references.
// Resolving its members must still allow the later active use of Material.
const unused = app.session.insert({
  type: "CallGroup", programId: program.id, items: [
    { callType: "Compute", items: [
      reference(material.id), reference(8000), { name: "Unused", values: ["unreachable()"] },
    ] },
  ],
})
const empty = app.session.insert({ type: "CallGroup" })
const loop = app.session.insert({
  type: "Group", inlineScope: true, iterations: "5", items: [
    // Inspect the previous iteration before reapplying these same sources.
    { type: "Call", callType: "Invoke", callGroupId: empty.id },
    Object.assign({ type: "Binding" }, reference(material.id)),
    { type: "Binding", name: "Params.amount", values: ["iteration / 8"] },
    { type: "Call", callType: "Compute", programId: program.id },
  ],
})
const target = app.session.insert({ type: "Target" })
const stream = app.session.insert({ type: "Stream" })
const indices = app.session.insert({ type: "Buffer", items: [{ type: "Block" }] }).items[0]
const inner = app.session.insert({
  type: "CallGroup", programId: program.id, vertexStreamId: stream.id, items: [
    { callType: "Compute", workGroups: '$("Params.amount").values[0] * 2' },
    { callType: "DrawIndexed", programId: program.id, checked: false },
  ],
})
const outer = app.session.insert({
  type: "CallGroup", programId: program.id, targetId: target.id, items: [
    { callType: "Invoke", callGroupId: inner.id, indexBufferBlockId: indices.id },
  ],
})
const invoke = { type: "Call", callType: "Invoke", callGroupId: outer.id }
app.session.insert(Object.assign({}, invoke))
const second = app.session.insert(Object.assign({ programId: program.id }, invoke))

let bad, shared, hidden, missing
if (invalid) {
  hidden = app.session.insert({
    type: "Group", inlineScope: false, items: [{ type: "BindingSet" }],
  }).items[0]
  shared = app.session.insert({ type: "BindingSet", items: [reference(8001)] })
  bad = app.session.insert({
    type: "Call", callType: "Compute", programId: program.id,
    items: [reference(hidden.id), reference(shared.id)],
  })
  const write = app.session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
  write.items[0].setSource(`#version 450
layout(local_size_x=1) in;
layout(rgba8,binding=0) uniform writeonly image2D absent;
void main() { imageStore(absent, ivec2(0), vec4(1)); }
`)
  missing = app.session.insert({
    type: "Call", callType: "Compute", programId: write.id,
    items: [{ name: "absent", bindingType: "Uniform", values: ["1"] }],
  })
}

inspector.updated.connect(() => {
  try {
    check(!inspector.findCalls(unused.items[0].id).length, "Uninvoked group")
    const before = inspector.findCalls(loop.items[0].id)
    for (let i = 1; i < before.length; ++i) {
      const previous = before[i].bindings.find(b => b.name === "Params.amount")
      check(previous.values[0] === (i - 1) / 8, "Previous inline value")
    }
    const repeated = inspector.findCalls(loop.items[3].id)
    const leaves = inspector.findCalls(inner.items[0].id)
    check(repeated.length === 5 && leaves.length === 2, "Expansion")
    for (const call of repeated.concat(leaves)) {
      const amount = call.bindings.find(b => b.name === "Params.amount")
      const expected = call.iterations.length ? call.iterations[0].index / 8 : 0.5
      check(amount.status === "Bound" && amount.values[0] === expected, "Effective uniform")
      if (!call.iterations.length)
        check(call.properties.workGroups.value[0] === 1, "Final inline uniform")
      check(amount.overridden.length === 1, "Duplicate override after inline iteration")
      const previous = amount.overridden[0]
      check(previous.bindingId === base.items[0].id, "Overridden member")
      check(previous.referenceIds.join() === [loop.items[1].id, material.items[1].id].join(),
        "Last reference to shared subset wins")
      check(!call.messages.length, "Unrelated diagnostics")
    }
    const nested = inspector.findCalls(outer.items[0].id)
    for (const pair of [leaves, nested]) {
      check(pair[0].properties.programId.sourceId === inner.id, "Inner default")
      check(pair[1].properties.programId.sourceId === second.id, "Outer override")
    }
    const skipped = inner.items[1]
    const draws = inspector.findCalls(skipped.id)
    check(draws.length === 2, "Skipped draws")
    for (const call of draws) {
      const p = call.properties
      check(call.status === "Skipped" && p.programId.sourceId === skipped.id, "Explicit leaf")
      check(p.targetId.sourceId === outer.id && p.targetId.value === target.id, "Outer target")
      check(p.vertexStreamId.sourceId === inner.id && p.vertexStreamId.value === stream.id,
        "Inner stream")
      check(p.indexBufferBlockId.sourceId === outer.items[0].id &&
        p.indexBufferBlockId.value === indices.id, "Invocation index buffer")
    }
    if (invalid) {
      const sameName = inspector.findCalls(missing.id)[0].bindings.filter(b => b.name === "absent")
      const image = sameName.find(b => b.bindingType === "Image")
      const uniform = sameName.find(b => b.bindingType === "Uniform")
      check(sameName.length === 2 && image?.status === "Missing" &&
        image.variables?.[0].type === "image2D" && uniform?.status === "Additional" &&
        !uniform.variables, "Separate namespaces " + JSON.stringify(sameName))
      const call = inspector.findCalls(bad.id)[0]
      const errors = call.bindings.filter(b => b.status === "Invalid")
      check(call.status === "Failed" && errors.length === 2, "Broken references")
      check(errors.some(b => b.bindingId === bad.items[0].id && b.bindingSetId === hidden.id),
        "Out-of-scope reference")
      const nestedError = errors.find(b => b.bindingId === shared.items[0].id)
      check(nestedError.bindingSetIds[0] === shared.id &&
        nestedError.referenceIds[0] === bad.items[1].id, "Nested reference")
      check(call.messages.length === 2 &&
        errors.every(b => call.messages.some(m => m.itemId === b.bindingId)), "Diagnostics")
    }
    console.log("Resolution passed")
  } catch (e) {
    console.error(e.message, e.stack)
  }
})
