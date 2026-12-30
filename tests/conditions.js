// gpupad --headless --strict --verbose tests/conditions.js
function check(value, message) {
  if (!value) throw new Error(message)
}

const inspector = app.inspector
const invalid = typeof invalidConditions !== "undefined"
const evaluate = (code, condition = "") => ({ type: "Call", callType: "Evaluate", code, condition })
const invoke = (group, condition = "") => ({
  type: "Call", callType: "Invoke", callGroupId: group.id, condition
})
const texture = app.session.insert({ type: "Texture", width: "4", height: "4" })
const control = app.session.insert({ type: "Binding", name: "Enabled", values: ["1"] })
const init = app.session.insert(evaluate(`
  this.groupTests = this.invokeTests = this.memberTests = this.localReads = this.work = 0
  this.round = (this.round || 0) + 1
`))
const disabled = app.session.insert(Object.assign(evaluate("never()", "never()"), { checked: false }))
const reset = app.session.insert(Object.assign(evaluate("this.onReset = true", "round === 1 || never()"),
  { executeOn: "ResetEvaluation" }))
const step = app.session.insert({ type: "CallGroup", items: [
  evaluate("this.work += 1", "(++memberTests, iteration === 2)"),
  { type: "Call", callType: "ClearTexture", textureId: texture.id, condition: "iteration === 2" }
] })
const nested = app.session.insert({ type: "CallGroup", items: [invoke(step)] })
const loop = app.session.insert({ type: "Group", iterations: "3", items: [
  evaluate("this.allow = iteration !== 1"),
  { type: "Group", condition: '(++groupTests, allow && $("Enabled").value)',
    iterations: "allow || never()", items: [
      { type: "Binding", name: "Local", values: ["allow ? 1 : never()"] },
      Object.assign(invoke(nested, "(++invokeTests, iteration > 0)"), { items: [
        { type: "Binding", name: "LocalOverride", values: ["iteration === 2 ? ++localReads : never()"] }
      ] }),
    ] },
] })
const pass = loop.items[1]
const outer = pass.items[1]
const skipped = app.session.insert({ type: "Group", condition: "false",
  iterations: "never()", inlineScope: true, items: [
    { type: "Script", executeOn: "EveryEvaluation" },
    { type: "Group", condition: "never()", items: [evaluate("never()", "never()")] },
  ] })
skipped.items[0].setSource("this.configured = true")
const fraction = app.session.insert(evaluate(`
  const enabled = $("Enabled").value
  if (!configured || !onReset || groupTests !== 3 || invokeTests !== 2 * enabled ||
      memberTests !== enabled || localReads !== enabled || work !== enabled)
    throw new Error("Incorrect condition evaluation order or side effects")
`, "0.25"))
let broken
if (invalid) {
  broken = app.session.insert({ type: "Group", iterations: "2", items: [
    evaluate("if (iteration !== 1) never()", "iteration === 1 || missingPredicate()"),
    { type: "Group", condition: "iteration === 0 || missingGroup()", items: [
      evaluate("if (iteration !== 0) never()")
    ] }
  ] })
}
app.saveSession("conditions.gpjs")
const saved = JSON.parse(app.readTextFile("conditions.gpjs")).items
const savedPass = saved.find(i => i.id === loop.id).items[1]
check(savedPass.condition === pass.condition && savedPass.items[1].condition === outer.condition &&
      !("condition" in saved.find(i => i.id === init.id)), "Condition serialization")

let frame = 0
inspector.updated.connect(() => {
  try {
    ++frame
    const calls = item => inspector.findCalls(item.id)
    const reason = call => call.properties.skipReason?.value
    check(reason(calls(disabled)[0]) === "Disabled", "Disabled before condition")
    check(frame === 1 ? calls(reset)[0].properties.condition.value :
      reason(calls(reset)[0]) === "ExecuteOn", "Schedule before condition")
    check(calls(fraction)[0].properties.condition.value === true, "JavaScript truthiness")
    const hidden = calls(skipped.items[1].items[0])
    check(hidden.length === 1 && hidden[0].properties.condition.sourceId === skipped.id &&
      hidden[0].properties.condition.value === false, "Report skipped subtree without entering it")
    const count = frame < 3 ? 1 : 0
    const leaves = calls(step.items[1])
    check(leaves.length === 3 && calls(outer).length === 3, "Missing nested invocations")
    for (const [i, leaf] of leaves.entries()) {
      if (count && i === 2) {
        check(leaf.status === "Executed" && leaf.properties.condition.value &&
          leaf.properties.condition.sourceId === leaf.callId, "Active leaf")
      } else {
        const source = count && i === 0 ? outer : pass
        check(leaf.status === "Skipped" && reason(leaf) === "ConditionFalse" &&
          leaf.properties.skipReason.sourceId === source.id &&
          leaf.properties.condition.expression === source.condition &&
          leaf.properties.condition.value === false && leaf.duration === undefined,
          "Nested skip reason and source")
      }
    }
    const accesses = inspector.resources.find(r => r.itemId === texture.id)?.accesses || []
    check(accesses.length === count, "Skipped calls accessed the texture")
    if (invalid) {
      const pair = calls(broken.items[0])
      check(pair[0].status === "Failed" && reason(pair[0]) === "ConditionError" &&
        pair[0].properties.condition.value === undefined && pair[1].status === "Executed",
        "Condition error attribution across iterations")
      const child = calls(broken.items[1].items[0])
      check(child[0].status === "Executed" && child[1].status === "Skipped" &&
        reason(child[1]) === "ConditionError", "Group condition error")
      for (const item of broken.items)
        check(app.messages.some(m => m.itemId === item.id), "Missing condition diagnostic")
      console.log("Condition validation passed")
    } else if (frame < 3) {
      if (frame === 2)
        control.value = 0
      app.evaluate()
    } else {
      console.log("Conditions passed")
    }
  } catch (e) {
    console.error(e.message, e.stack)
  }
})
