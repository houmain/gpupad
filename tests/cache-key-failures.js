// Both runs exercise repeated entries without rebuilding the command queue.
const inspector = typeof uninspected === "undefined" ? app.inspector : null
const evaluate = code => ({ type: "Call", callType: "Evaluate", code })
const dest = app.session.insert({ type: "Texture", width: "2", height: "2" })
const program = app.session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
program.items[0].setSource(`#version 450
layout(local_size_x=1) in;
void main() {}
`)

app.session.insert(evaluate("this.round = (this.round || 0) + 1; this.attempts = 0"))
const group = app.session.insert({ type: "CallGroup", items: [
  { callType: "ClearTexture", textureId: dest.id, condition: "round > 1 || missing()" },
] })
const retry = app.session.insert({ type: "Group", cacheKey: "1", items: [
  { type: "Call", callType: "Invoke", callGroupId: group.id },
] })

// Resolution reports this error before execution. Each use must still fail
// its enclosing pass, even when there is no Inspector to capture bindings.
const broken = app.session.insert({ type: "Group", iterations: "2", items: [
  { type: "Group", cacheKey: "1", items: [
    evaluate("++attempts"),
    { type: "Call", callType: "Compute", programId: program.id, workGroups: "1", items: [
      { name: "Missing", bindingType: "BindingSet" },
    ] },
  ] },
] })

// An inherited binding can fail outside the pass. Only consumers of its
// failed value must retry. An override can be cached immediately.
const image = app.session.insert({ type: "Texture", width: "1", height: "1", format: "RGBA8_UNorm" })
const write = app.session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
write.items[0].setSource(`#version 450
layout(local_size_x=1) in;
layout(rgba8,binding=0) uniform writeonly image2D dest;
layout(std140,binding=1) uniform Params { float amount; };
void main() { imageStore(dest, ivec2(0), vec4(amount)); }
`)
app.session.insert({ type: "Binding", name: "dest", bindingType: "Image", textureId: image.id })
app.session.insert({ type: "Binding", name: "Params.amount", values: ["round > 1 ? 1 : missingAmount()"] })
const dispatch = items => app.session.insert({ type: "Group", cacheKey: "1", items: [
  { type: "Call", callType: "Compute", programId: write.id, workGroups: "1", items },
] }).items[0]
const inherited = dispatch([])
const override = dispatch([{ name: "Params.amount", values: ["1"] }])

// A numeric fallback must not turn a failed Uniform read into a valid key.
const key = '$("Params.amount").value || 1'
const keyed = app.session.insert({ type: "Group", cacheKey: key, items: [evaluate("void 0")] })
const guarded = app.session.insert(Object.assign(evaluate("void 0"), { condition: key }))

if (!inspector) {
  app.session.insert(evaluate('if (attempts === 2) console.log("Uninspected cache failures passed")'))
} else {
  let round = 0
  inspector.updated.connect(() => {
    ++round
    const calls = item => inspector.findCalls(item.id)
    const expected = ["Failed", "Executed", "Skipped"][round - 1]
    const leaf = calls(group.items[0])[0]
    if (leaf.status !== expected || calls(retry.items[0])[0].status !== expected ||
        inspector.resources.some(r => r.itemId === dest.id) !== (round === 2)) {
      console.error("Incorrect retry status or resource history", round, leaf.status)
      return
    }
    const invalid = calls(broken.items[0].items[1])
    if (invalid.length !== 2 || invalid.some(call => call.status !== "Failed")) {
      console.error("Cached an invalid BindingSet")
      return
    }
    const consumer = calls(inherited)[0]
    const writer = inspector.resources.find(r => r.itemId === image.id)?.accesses || []
    if (consumer.status !== expected ||
        calls(override)[0].status !== (round === 1 ? "Executed" : "Skipped") ||
        (round === 1 && !consumer.bindings.some(b => b.name === "Params.amount" && b.status === "Invalid")) ||
        writer.length !== (round === 3 ? 0 : 1) ||
        (writer.length && writer[0].invocationId !== (round === 1 ? calls(override)[0] : consumer).id)) {
      console.error("Incorrect inherited binding status or override", round, consumer.status)
      return
    }
    const reason = calls(keyed.items[0])[0].properties.skipReason?.value
    if (reason !== ["CacheKeyError", undefined, "Cached"][round - 1] ||
        calls(guarded)[0].status !== (round === 1 ? "Failed" : "Executed")) {
      console.error("Incorrect condition or key after a Uniform error", round, reason)
      return
    }
    if (round < 3) app.evaluate()
    else console.log("Cache failures passed")
  })
}
