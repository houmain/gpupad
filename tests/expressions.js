// gpupad --headless --strict --verbose tests/expressions.js
function check(value, message) {
  if (!value) throw new Error(message)
}

const inspector = app.inspector
const script = app.session.insert({ type: "Script", executeOn: "EveryEvaluation" })
script.setSource(`
this.step = (this.step || 0) + 1
this.counter = 0
const current = this.step
this.nextValue = () => current * 10 + ++this.counter
`)
app.session.insert({ type: "Binding", name: "baseValue", values: ["step + 1"] })
app.session.insert({ type: "Binding", name: "scaledValue", values: ["baseValue * 2"] })
const group = app.session.insert({ type: "CallGroup" })
const expression = "[nextValue(), [this.step, app.frame]]"
// Cross two batch boundaries. Compiling must not execute any increments.
const series = Array.from({ length: 68 }, (_, i) => "++counter + " + i)
// Revisit the original expression after several evaluations with other sources.
const factors = [4, 5, 6, 7, 4, 4]
const edited = index => ["step * " + factors[index], "step - " + factors[index]]
const call = app.session.insert({
  type: "Call", callType: "ExecuteCallGroup", callGroupId: group.id,
  items: [
    { name: "First", values: [expression] },
    { name: "Second", values: [expression] },
    { name: "Statements", values: ["var x = step + 2; x * 3"] },
    { name: "Edited", values: edited(0) },
    { name: "Series", values: series },
    { name: "Comment", values: ["scaledValue // trailing", "step +\n1"] },
    // Valid as a script, but forces individual compilation of the last batch.
    { name: "Condition", values: ["if (true) step + 3"] },
  ],
})

let count = 0
inspector.updated.connect(() => {
  try {
    ++count
    const bindings = inspector.findCalls(call.id)[0].bindings
    const values = name => bindings.find(b => b.name === name).values
    for (const [i, name] of ["First", "Second"].entries()) {
      const expected = [count * 10 + i + 1, count, app.frame]
      check(values(name).join() === expected.join(), name + " returned " + values(name))
    }
    check(values("Statements")[0] === (count + 2) * 3, "Script completion value")
    const factor = factors[count - 1]
    check(values("Edited").join() === [count * factor, count - factor].join(), "Edited sources")
    const result = values("Series")
    check(result.length === series.length && result.every((x, i) => x === 3 + 2 * i),
      "Expression order across batches")
    check(values("Comment").join() === [2 * (count + 1), count + 1].join(),
      "Global bindings and multiline expressions")
    check(values("Condition")[0] === count + 3, "Individual compilation fallback")
    if (count < factors.length) {
      call.items[3].values = edited(count)
      app.evaluate()
    } else {
      console.log("Expressions passed")
    }
  } catch (e) {
    console.error(e.message, e.stack)
  }
})
