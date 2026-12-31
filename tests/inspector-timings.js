// gpupad --headless --strict --verbose tests/inspector-timings.js
const inspector = app.inspector
function check(value, message) {
  if (!value)
    throw new Error(message)
}
check(inspector.duration === undefined, "Duration before evaluation")

const texture = app.session.insert({ type: "Texture", width: "64", height: "64" })
function clear(checked = true) {
  return { type: "Call", callType: "Clear", resourceId: texture.id, checked }
}
function invoke(group) {
  return { type: "Call", callType: "Invoke", callGroupId: group.id }
}

const unused = app.session.insert({ type: "Texture", width: "1", height: "1" })
app.session.insert({ type: "Binding", name: "Unused", bindingType: "Texture", textureId: unused.id })
const child = app.session.insert({ type: "CallGroup", items: [clear(), clear(false)] })
const parent = app.session.insert({
  type: "CallGroup", items: [invoke(child), { callType: "Evaluate", code: "this.pass = iteration" }, clear()],
})
// Cross both the old 128-call limit and 1024 Vulkan timestamps.
const loop = app.session.insert({ type: "Group", iterations: "257", items: [invoke(parent)] })
app.session.insert(clear())

let evaluations = 0
let previous
inspector.updated.connect(() => {
  try {
    const calls = inspector.calls
    const iterations = evaluations === 1 ? 1 : 257
    check(calls.length === iterations * 6 + 1, "Invocation count " + calls.length)
    const resources = inspector.resources
    check(resources.length === 1 && resources[0].itemId === texture.id, "Unexpected resource binding")
    const clears = calls.filter(c => c.callType === "Clear" && c.status === "Executed")
    const accesses = resources[0].accesses
    check(clears.length === iterations * 2 + 1 && accesses.length === clears.length &&
      accesses.every((a, i) => a.invocationId === clears[i].id && a.usage === "Clear"),
      "Only executed clears should record accesses, in invocation order")
    check(!clears[0].bindings.length && !clears[0].properties.programId, "Shader state on Clear")
    let total = 0
    for (const call of calls) {
      if (call.status === "Skipped" || call.callType === "Evaluate") {
        check(call.duration === undefined, "Skipped or JavaScript call timed")
        continue
      }
      check(call.status === "Executed" && Number.isFinite(call.duration) && call.duration >= 0,
        "Missing or invalid timing for invocation " + call.id)
      if (call.children.length) {
        const sum = call.children.reduce((t, id) => t + (calls[id - 1].duration || 0), 0)
        check(Math.abs(call.duration - sum) < 1e-12, "Group duration " + call.id)
      } else {
        total += call.duration
      }
    }
    check(Math.abs(total - inspector.duration) < 1e-12, "Session duration")
    check(!app.messages.some(m => /Call took|Total duration/.test(m.text)), "Timing message")
    if (previous)
      check(previous.call.duration === previous.duration, "Earlier snapshot changed")
    previous = { call: calls[0], duration: calls[0].duration }
    ++evaluations
    if (evaluations < 3) {
      loop.iterations = evaluations === 1 ? "1" : "257"
      app.evaluate()
    } else {
      console.log("Timings passed", evaluations, total)
    }
  } catch (e) {
    console.error(e.message, e.stack)
  }
})
