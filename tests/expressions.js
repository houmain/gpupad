// gpupad --headless --strict --verbose tests/expressions.js
function check(value, message) {
  if (!value) throw new Error(message)
}

const inspector = app.inspector
const data = app.session.insert({
  type: "Buffer", name: "Data", items: [{
    type: "Block", name: "Points", offset: "8 + 8", rowCount: "2 * 3",
    items: [{ type: "Field", dataType: "Float", count: 2 }],
  }],
})
const block = data.items[0]
check(block.offset === "8 + 8" && block.$offset === 16 && block.$rowCount === 6 &&
      block.$stride === 8 && block.$size === 48 && data.$size === 64, "Buffer layout")
const passes = app.session.insert({ type: "Group", name: "Passes", iterations: '$("Data").size / 16' })
check(passes.$iterations === 4, "Group iterations")
const rows = app.session.insert({
  type: "Binding", name: "Rows", values: ['$("Data").getItem("Points").$rowCount'],
})
check(rows.$value === 6, "Block reference from the Item selector")
const script = app.session.insert({ type: "Script", executeOn: "EveryEvaluation" })
script.setSource(`
this.step = (this.step || 0) + 1
this.counter = 0
this.reads = 0
this.baseValue = 99
const current = this.step
this.nextValue = () => current * 10 + ++this.counter
this.hasItemHelper = () => typeof $ === "function"
`)
app.session.insert({ type: "Binding", name: "baseValue", values: ["step + ++reads"] })
app.session.insert({ type: "Binding", name: "scaledValue", values: ['$("baseValue").value * 2'] })
const vector = app.session.insert({ type: "Binding", name: "vector", values: ["1", "[2, [3, 4]]"] })
const v = vector.$values
check(Array.isArray(v) && v.join() === "1,2,3,4", "Flattened array")
check([v.x, v.y, v.z, v.w].join() === "1,2,3,4" &&
      [v.r, v.g, v.b, v.a].join() === "1,2,3,4", "Uniform component aliases")
check(Object.keys(v).join() === "0,1,2,3" && JSON.stringify(v) === "[1,2,3,4]",
      "Component aliases leave array enumeration and serialization unchanged")
check(!("x" in [1]) && !("r" in vector.values), "Plain arrays and authored expressions have no aliases")
const date = app.date
check([date.x, date.y, date.z, date.w].join() === date.join(), "Date vector aliases")
for (const name of ["pos", "prevPos", "coord", "prevCoord", "fragCoord", "prevFragCoord",
                    "delta", "editorSize"]) {
  const pair = app.mouse[name]
  check(Array.isArray(pair) && pair.length === 2 && pair.x === pair[0] && pair.y === pair[1] &&
        pair.r === pair.x && pair.g === pair.y && pair.z === undefined, "Mouse aliases for " + name)
}
v[1] = 9
check(v.y === 9 && v.g === 9 && vector.$values.y === 2, "Aliases follow the local array")
check(vector.$value === 1 && vector.$value === vector.$values[0], "First vector component")
const empty = app.session.insert({ type: "Binding", name: "empty", values: ["[]"] })
check(empty.$values.length === 0 && empty.$value === undefined, "Empty Uniform")
check(vector.values[1] === "[2, [3, 4]]", "Authored expressions")
check(vector.$size === undefined && Object.keys(vector).includes("values") &&
      JSON.parse(JSON.stringify(vector)).values[0] === "1", "Enumerating a Uniform")
app.session.insert({ type: "Script", executeOn: "EveryEvaluation" }).setSource(`
if (baseValue !== 99 || typeof scaledValue !== "undefined" || typeof vector !== "undefined")
  throw new Error("Uniform changed the script globals")
const components = $("baseValue").values
if (!Array.isArray(components) || components.length !== 1 ||
    components.x !== step + 1 || components.r !== components[0] ||
    components.y !== undefined || components.g !== undefined || reads !== 1)
  throw new Error("Expected a single evaluated component")
const local = $("vector").values
let aliasReadOnly = false
try { local.x = 100 } catch (e) { aliasReadOnly = e instanceof TypeError }
if (!aliasReadOnly || local.x !== 1) throw new Error("Writable component alias")
local[0] = 100
if ($("vector").value !== 1 || $("empty").value !== undefined)
  throw new Error("Expected the first evaluated component")
this.reads = 0
`)
// An explicit Script read observes current inputs. A later edit must reach
// dependents and the rendered Call even when the Binding precedes the Script.
const input = app.session.insert({ type: "Binding", name: "input", values: ["7", "8"] })
check(input.value === input.values[0], "First authored expression")
input.value = 1
check(input.values.length === 1 && input.value === input.values[0] && input.$value === 1,
      "Scalar assignment replaces the full list")
input.value = "1 + 1"
check(input.value === "1 + 1" && input.$value === 2, "Authored and evaluated scalar")
const scalar = input.$values
check(Array.isArray(scalar) && scalar.length === 1 && scalar[0] === 2, "Scalar array")
scalar[0] = 100
check(input.$value === 2 && input.$values[0] === 2 && input.values[0] === "1 + 1",
      "Independent scalar array")
app.session.insert({ type: "Binding", name: "product", values: ['$("input").values[0] * multiplier'] })
app.session.insert({ type: "Script", executeOn: "ResetEvaluation" }).setSource(`
this.multiplier = 10
if ($("product").value !== 20) throw new Error("Initial value")
const input = app.session.getItem("input")
input.value = 5
if (input.values.length !== 1 || input.value !== input.values[0] || $("product").value !== 50)
  throw new Error("Edited value")
let readOnly = false
try { $("input").value = 7 } catch (e) { readOnly = e instanceof TypeError }
if (!readOnly || $("input").value !== 5) throw new Error("Writable expression view")
this.multiplier = 11
`)
const group = app.session.insert({ type: "CallGroup" })
const expression = "[nextValue(), [this.step, app.frame]]"
// Cross two batch boundaries. Compiling must not execute any increments.
const series = Array.from({ length: 68 }, (_, i) => "++counter + " + i)
// Revisit the original expression after several evaluations with other sources.
const factors = [4, 5, 6, 7, 4, 4]
const edited = index => ["step * " + factors[index], "step - " + factors[index]]
// Inspecting skipped descendants must never run their local expressions.
const nested = app.session.insert({ type: "CallGroup", items: [{
  callType: "Invoke", callGroupId: group.id,
  items: [{ name: "Once", values: ["step === 1 ? 1 : unreachable()"] }],
}] })
app.session.insert({ type: "Group", iterations: "3", items: [{
  type: "Call", callType: "Invoke", callGroupId: nested.id,
  executeOn: "ResetEvaluation",
}] })
const call = app.session.insert({
  type: "Call", callType: "Invoke", callGroupId: group.id,
  items: [
    { name: "First", values: [expression] },
    { name: "Second", values: [expression] },
    { name: "Vector", values: ['$("vector").values'] },
    { name: "Edited", values: edited(0) },
    { name: "Series", values: series },
    { name: "Comment", values: ['$("scaledValue").values[0] // trailing', "step +\n1"] },
    { name: "Lookup", values: [
      '$("baseValue").id',
      '$("baseValue").values',
      'Number(!hasItemHelper() || typeof globalThis.$ !== "undefined" || typeof item !== "undefined")',
      '$("Passes").iterations',
    ] },
    { name: "Condition", values: ["step ? step + 3 : 0"] },
    { name: "FirstComponent", values: ['$("vector").value'] },
    { name: "Aliases", values: ['$("vector").values.z', '$("vector").values.a'] },
    { name: "Mouse", values: ["app.mouse.pos", "app.mouse.pos.x", "app.mouse.pos.y"] },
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
    check(values("product")[0] === 55, "Final Script inputs")
    check(values("Vector").join() === "1,2,3,4", "Uniform array copy")
    check(values("FirstComponent").join() === "1", "First component in an expression")
    check(values("Aliases").join() === "3,4", "Component aliases in expressions")
    const mouse = values("Mouse")
    check(mouse.length === 4 && mouse[0] === mouse[2] && mouse[1] === mouse[3],
      "Mouse vector and component aliases in expressions")
    const id = app.session.getItem("baseValue").id
    check(values("Lookup").join() === [id, count + 1, 0, 4].join(), "Expression-local item lookup")
    const factor = factors[count - 1]
    check(values("Edited").join() === [count * factor, count - factor].join(), "Edited sources")
    const result = values("Series")
    check(result.length === series.length && result.every((x, i) => x === 3 + 2 * i),
      "Expression order across batches")
    check(values("Comment").join() === [2 * (count + 1), count + 1].join(),
      "Explicit binding reads and multiline expressions")
    check(values("Condition")[0] === count + 3, "Conditional expression")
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
