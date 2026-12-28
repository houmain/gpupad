// gpupad --headless --strict --verbose tests/evaluate.js
function check(value, message) {
  if (!value) throw new Error(message)
}

const inspector = app.inspector
const invalid = typeof invalidEvaluate !== "undefined"
const evaluate = (code, options) => Object.assign({ type: "Call", callType: "Evaluate", code }, options)
const invoke = group => ({ type: "Call", callType: "Invoke", callGroupId: group.id })
const source = app.session.insert({ type: "Texture", name: "Source", width: "7" })
app.session.insert({ type: "Script", executeOn: "EveryEvaluation" }).setSource(`
this.value = 0
this.updatePass = width => { this.value += width + iteration }
`)

const code = `const width = $("Source").size.x
updatePass(width) // local to this invocation`
const step = app.session.insert({ type: "CallGroup", items: [
  evaluate(code),
  evaluate("throw new Error('disabled')", { checked: false }),
] })
const empty = app.session.insert({ type: "CallGroup" })
const reset = app.session.insert(evaluate("this.value = 100", { executeOn: "ResetEvaluation" }))
app.session.insert({ type: "Group", iterations: "0", items: [evaluate("never()")] })
const loop = app.session.insert({ type: "Group", iterations: "3", items: [
  { type: "Binding", name: "Before", values: ["value"] },
  invoke(step), invoke(step),
  evaluate("if (typeof width !== 'undefined') throw new Error('leaked local')"),
  { type: "Binding", name: "After", values: ["value"] },
  invoke(empty),
] })
const report = loop.items[5]
check(step.items[0].code === code && step.items[0].properties().some(
  p => p.name === "code" && p.type === "string"),
      "Multiline code property")

let failure
if (invalid) {
  failure = app.session.insert({ type: "CallGroup", items: [
    evaluate('if (iteration === 1) app.session.getItem("Source").width = "99"'),
    evaluate(`if (iteration === 0) throw new Error("pass failed")
      const source = app.session.getItem("Source")
      if (source.width !== "7" || source.$width !== 7) throw new Error("Rejected write leaked")`),
  ] })
  app.session.insert({ type: "Group", iterations: "2", items: [invoke(failure)] })
}

let frame = 0
inspector.updated.connect(() => {
  try {
    ++frame
    const calls = item => inspector.findCalls(item.id)
    check(calls(reset)[0].status === (frame === 1 ? "Executed" : "Skipped"), "Execute On")
    const steps = calls(step.items[0])
    check(steps.length === 6 && steps.every((c, i) => c.status === "Executed" &&
      c.callType === "Evaluate" && c.properties.code.value === code &&
      Object.keys(c.properties).length === 1 && c.duration === undefined &&
      c.iterations[0].index === Math.floor(i / 2)), "Evaluate invocations")
    check(calls(step.items[1]).every(c => c.status === "Skipped"), "Disabled Evaluate")
    const reports = calls(report)
    check(reports.length === 3, "Missing passes")
    let expected = frame === 1 ? 100 : 0
    reports.forEach((call, i) => {
      const read = name => call.bindings.find(b => b.name === name).values[0]
      check(read("Before") === expected, "Earlier Uniform changed")
      expected += 2 * (7 + i)
      check(read("After") === expected, "Wrong value after pass " + i)
    })
    if (invalid) {
      for (const [i, item] of failure.items.entries()) {
        const pair = calls(item)
        check(pair[i].status === "Executed" && pair[1 - i].status === "Failed",
              "Incorrect error attribution")
        check(pair[1 - i].messages.some(m => m.itemId === item.id), "Missing Evaluate error")
      }
      check(source.width === "7", "Session changed during rendering")
      console.log("Evaluate validation passed")
    } else if (frame === 1) {
      app.evaluate()
    } else {
      console.log("Evaluate passed")
    }
  } catch (e) {
    console.error(e.message, e.stack)
  }
})
