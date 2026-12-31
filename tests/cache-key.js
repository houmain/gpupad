// gpupad --headless --strict --verbose tests/cache-key.js
function check(value, message) {
  if (!value) throw new Error(message)
}

const inspector = app.inspector
const invalid = typeof invalidCacheKey !== "undefined"
const evaluate = code => ({ type: "Call", callType: "Evaluate", code })
app.session.insert(evaluate(`
  this.round = (this.round || 0) + 1
  this.key = this.key || [true, ["light", 1]]
  if (round === 4) key[1][1] = 2
  if (round === 6) key[1][1] = 1
  this.tests = this.loops = this.work = 0
  this.events = []
`))
const control = app.session.insert({ type: "Binding", name: "Light", values: ["2", "3"] })
const buffer = app.session.insert({
  type: "Buffer", items: [{ type: "Block", items: [{ type: "Field" }] }]
})
buffer.setData(new Float32Array(1))
const program = app.session.insert({ type: "Program", items: [{ shaderType: "Compute" }] })
program.items[0].setSource(`#version 450
layout(local_size_x=1) in;
layout(std430, binding=0) buffer Output { float value; };
void main() { value += 1.0; }
`)
const pass = app.session.insert({
  type: "Group", condition: "round !== 3", cacheKey: '(++tests, [key, $("Light").values])',
  iterations: "(++loops, 2)", items: [
    evaluate("++work"),
    { type: "Call", callType: "Compute", programId: program.id, workGroups: "1",
      items: [{ name: "Output", bindingType: "Buffer", bufferId: buffer.id }] }
  ]
})
const constant = app.session.insert({ type: "Group", condition: "round !== 3", cacheKey: "false",
  items: [{ type: "Group", condition: "true", items: [evaluate("void 0")] }] })
const unkeyed = app.session.insert({ type: "Group", items: [evaluate(`
  if (tests !== Number(round !== 3) || loops > 1 || work !== 2 * loops)
    throw new Error("Wrong cache evaluation order")
`)] })
const empty = app.session.insert({ type: "Group", cacheKey: "1",
  iterations: "round > 1", items: [evaluate("void 0")] })
// Both outer iterations enter the same cached Group. A hit walks its Invoke
// once for inspection, without evaluating local bindings or entering the loop.
const members = app.session.insert({ type: "CallGroup", items: [
  evaluate('events.push("member" + iteration)'),
] })
const invoke = { type: "Call", callType: "Invoke", callGroupId: members.id }
const outer = app.session.insert({ type: "Group", iterations: "2", items: [
  { type: "Group", cacheKey: "1", iterations: "2", items: [
    Object.assign({}, invoke, { condition: "iteration === 0", items: [
      { name: "Local", values: ['events.push("local" + iteration)'] },
    ] }),
  ] },
  evaluate('events.push("outer" + iteration)'),
] })
const disabled = app.session.insert(Object.assign({}, invoke, {
  checked: false, condition: "never()", items: [{ name: "Unused", values: ["never()"] }],
}))
const sequenceCheck = app.session.insert(evaluate(`
  const sequence = events.join()
  const expected = round === 1 ? "local0,member0,outer0,outer1" : "outer0,outer1"
  if (iteration !== 0 || sequence !== expected)
    throw new Error("Wrong nested execution order: " + sequence)
`))

let errors, retry, replace
if (invalid) {
  errors = ["missingKey()", "undefined", "[NaN]", "({})", "null"].map(cacheKey =>
    app.session.insert({ type: "Group", cacheKey, iterations: "never()", items: [evaluate("never()")] }))
  retry = app.session.insert({ type: "Group", cacheKey: "1", items: [
    { type: "Group", cacheKey: "''", items: [evaluate("if (round === 1) missingBody()")] }
  ] })
  replace = app.session.insert({ type: "Group", cacheKey: "round === 2 ? '1' : 1",
    items: [evaluate("if (round === 2) missingReplacement()")] })
}

app.saveSession("cache-key.gpjs")
const saved = JSON.parse(app.readTextFile("cache-key.gpjs")).items
check(saved.find(i => i.id === pass.id).cacheKey === pass.cacheKey &&
  !("cacheKey" in saved.find(i => i.id === unkeyed.id)), "Cache key serialization")

let frame = 0
inspector.updated.connect(() => {
  try {
    ++frame
    const calls = item => inspector.findCalls(item.id)
    const reason = call => call.properties.skipReason?.value
    const round = frame >= 9 ? frame - 8 : frame
    // Only the pass whose key includes Light should rerun on the Uniform edit.
    const rebuilt = round === 1
    const run = rebuilt || round === 4 || round === 6 || frame === 7
    check(calls(sequenceCheck)[0].status === "Executed", "Nested execution order")
    const membersRun = calls(members.items[0])
    const parents = calls(outer.items[0].items[0])
    const expected = rebuilt ? [undefined, "ConditionFalse", "Cached"] : ["Cached", "Cached"]
    check(membersRun.length === expected.length && parents.length === expected.length &&
      membersRun.every((call, i) => call.parentId === parents[i].id &&
        reason(call) === expected[i] && reason(parents[i]) === expected[i] &&
        parents[i].bindings.some(b => b.name === "Local") === !expected[i]),
      "Skipped Invoke descendants or cache lifetime")
    check(reason(calls(disabled)[0]) === "Disabled", "Disabled Invoke expanded")
    const after = calls(outer.items[1])
    check(after.length === 2 && after.every((call, i) => call.status === "Executed" &&
      !call.properties.cacheKey && call.iterations.length === 1 && call.iterations[0].index === i),
      "Group state leaked to sibling")
    const compute = calls(pass.items[1])
    check(compute.length === (run ? 2 : 1), "Iteration count")
    for (const call of compute) {
      const props = call.properties
      check(props.condition.value === (round !== 3), "Condition before key")
      if (round === 3) {
        check(!props.cacheKey && reason(call) === "ConditionFalse", "No key for false condition")
        continue
      }
      const key = props.cacheKey
      check(key.sourceId === pass.id && key.expression === pass.cacheKey &&
        key.value[0][1][1] === (round === 4 || round === 5 ? 2 : 1) &&
        key.value[1][0] === 2, "Evaluated key")
      if (run)
        check(call.status === "Executed", "Cache miss")
      else
        check(call.status === "Skipped" && reason(call) === "Cached" &&
          props.skipReason.sourceId === pass.id && call.duration === undefined, "Cache hit")
    }
    const accesses = inspector.resources.find(r => r.itemId === buffer.id)?.accesses || []
    check(accesses.length === (run ? 2 : 0), "Buffer accesses")
    const value = new Float32Array(buffer.getData())[0]
    check(value === [2, 2, 2, 4, 4, 6, 8, 8, 10, 10][frame - 1], "GPU output " + value)
    const fixed = calls(constant.items[0].items[0])[0]
    if (round !== 3)
      check(fixed.properties.cacheKey.value === false &&
        (rebuilt ? fixed.status === "Executed" : reason(fixed) === "Cached"), "Constant key")
    check(!calls(unkeyed.items[0])[0].properties.cacheKey, "Key leaked to sibling")
    if (round === 2)
      check(calls(empty.items[0])[0].status === "Executed", "Zero iterations cached")
    if (invalid) {
      for (const group of errors) {
        const child = calls(group.items[0])[0]
        check(reason(child) === "CacheKeyError" && child.properties.cacheKey.value === undefined &&
          app.messages.some(m => m.itemId === group.id), "Invalid key " + group.cacheKey)
      }
      const nested = calls(retry.items[0].items[0])[0]
      check(nested.status === ["Failed", "Executed", "Skipped", "Skipped"][frame - 1] &&
        (frame < 3 || nested.properties.cacheKey.sourceId === retry.id), "Nested retry")
      check(calls(replace.items[0])[0].status === ["Executed", "Failed", "Executed", "Skipped"][frame - 1],
        "Failed replacement")
    }
    if (frame === (invalid ? 4 : 10)) {
      console.log(invalid ? "Cache key validation passed" : "Cache key passed")
    } else {
      if (frame === 6) control.values = ["2", "4"]
      if (frame === 7) control.values = ["2", "2 + 2"]
      app.evaluate(frame === 8)
    }
  } catch (e) {
    console.error("Evaluation " + frame, e.message, e.stack)
  }
})
